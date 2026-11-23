// 공유 DataTable 의 행 삭제 · 셀 한 칸 수정 (에디터 전용 콘솔 명령).
//
// 왜 파이썬이 아닌가: 파이썬에는 행 삭제가 없고, JSON/CSV 왕복(fill_from_*)은 전체 교체라
// 이름이 폐기된 raw enum 행과 남이 라이브로 넣은 행이 같이 죽는다. 대상만 고치고 나머지 행은 텍스트 비교로 불변을 증명한다.
//
//   CGR.Table.RemoveRows <TableObjectPath> <Row> [Row ...]
//   CGR.Table.SetCell    <TableObjectPath> <Row> <Property> <Value ...>   (FText 는 기존 네임스페이스·키 유지)
//
// 백업 = Saved/TableRowEdits/<테이블>_<시각>.uasset. 실패하면 디스크를 백업으로 되돌리고 패키지를 디스크에서 다시 읽어
// 메모리도 원래대로 맞춘다. 저장 후 확인은 메모리 재비교 + 저장 파일 바이트가 백업과 달라졌는지까지다(별도 패키지 재로드는 안 한다).

#include "Editor/DataTableRowEditCommands.h"

#if WITH_EDITOR

#include "DataTableEditorUtils.h"
#include "Editor.h"
#include "Engine/DataTable.h"
#include "HAL/FileManager.h"
#include "HAL/IConsoleManager.h"
#include "Misc/FileHelper.h"
#include "Misc/PackageName.h"
#include "Misc/Paths.h"
#include "PackageTools.h"
#include "UObject/Package.h"
#include "UObject/SavePackage.h"
#include "UObject/TextProperty.h"

namespace DataTableRowEditCommands
{
	using EChange = FDataTableEditorUtils::EDataTableChangeInfo;

	struct FTableSnapshot
	{
		TArray<FName> Order;
		TMap<FName, FString> Rows;
	};

	static FString ExportRow(const UScriptStruct& RowStruct, const uint8* RowData)
	{
		FString Text;
		RowStruct.ExportText(Text, RowData, nullptr, nullptr, PPF_None, nullptr);
		return Text;
	}

	static FTableSnapshot Snapshot(const UDataTable& Table)
	{
		FTableSnapshot Out;
		Out.Order = Table.GetRowNames();
		for (const TPair<FName, uint8*>& Pair : Table.GetRowMap())
		{
			Out.Rows.Add(Pair.Key, Pair.Value ? ExportRow(*Table.GetRowStruct(), Pair.Value) : FString());
		}
		return Out;
	}

	/** Before 에서 Changed 를 뺀 행이 순서·값 그대로인지. RemovedRows 는 After 에 없어야 한다. */
	static bool OthersPreserved(const FTableSnapshot& Before, const FTableSnapshot& After,
		const TSet<FName>& Changed, const TSet<FName>& RemovedRows, FString& OutWhy)
	{
		TArray<FName> ExpectedOrder;
		for (const FName& Row : Before.Order)
		{
			if (!RemovedRows.Contains(Row)) ExpectedOrder.Add(Row);
		}
		if (ExpectedOrder != After.Order)
		{
			OutWhy = FString::Printf(TEXT("row order/count differs (%d expected, %d now)"), ExpectedOrder.Num(), After.Order.Num());
			return false;
		}
		for (const FName& Row : ExpectedOrder)
		{
			if (Changed.Contains(Row)) continue;
			if (Before.Rows.FindRef(Row) != After.Rows.FindRef(Row))
			{
				OutWhy = FString::Printf(TEXT("untouched row %s changed"), *Row.ToString());
				return false;
			}
		}
		return true;
	}

	static bool FileBytesEqual(const FString& A, const FString& B)
	{
		TArray<uint8> ABytes;
		TArray<uint8> BBytes;
		return FFileHelper::LoadFileToArray(ABytes, *A) && FFileHelper::LoadFileToArray(BBytes, *B) && ABytes == BBytes;
	}

	static UDataTable* LoadCleanTable(const FString& Path, const TCHAR* Tag)
	{
		if (!IsInGameThread() || !GEditor || GEditor->PlayWorld || GEditor->bIsSimulatingInEditor)
		{
			UE_LOG(LogTemp, Error, TEXT("[%s] Run in the editor with PIE stopped."), Tag);
			return nullptr;
		}
		UDataTable* Table = LoadObject<UDataTable>(nullptr, *Path);
		if (!Table || !Table->GetRowStruct() || Table->GetOutermost()->IsDirty())
		{
			UE_LOG(LogTemp, Error, TEXT("[%s] %s is missing, has no row struct, or has unsaved edits."), Tag, *Path);
			return nullptr;
		}
		return Table;
	}

	static bool Backup(UDataTable& Table, const TCHAR* Tag, FString& OutAssetFile, FString& OutBackupFile)
	{
		OutAssetFile = FPackageName::LongPackageNameToFilename(
			Table.GetOutermost()->GetName(), FPackageName::GetAssetPackageExtension());
		const FDateTime Now = FDateTime::Now();
		const FString BackupDir = FPaths::ProjectSavedDir() / TEXT("TableRowEdits");
		OutBackupFile = BackupDir / FString::Printf(TEXT("%s_%s_%lld.uasset"),
			*Table.GetName(), *Now.ToString(TEXT("%Y%m%d_%H%M%S")), Now.GetTicks());
		const bool bOk = IFileManager::Get().FileExists(*OutAssetFile)
			&& IFileManager::Get().MakeDirectory(*BackupDir, true)
			&& IFileManager::Get().Copy(*OutBackupFile, *OutAssetFile, false, true) == COPY_OK
			&& FileBytesEqual(OutBackupFile, OutAssetFile);
		if (!bOk)
		{
			UE_LOG(LogTemp, Error, TEXT("[%s] Backup of %s failed; nothing changed."), Tag, *Table.GetName());
		}
		return bOk;
	}

	/**
	 * 실패 경로 공통: 디스크를 백업 바이트로 맞춘 뒤 패키지를 디스크에서 다시 읽는다 ― 공유 DT 가
	 * 「메모리만 바뀌고 더티도 아닌」 상태로 남지 않게 한다. 다시 읽은 뒤에는 옛 Table 포인터를 쓰지 않는다.
	 */
	static void RestoreFromBackup(UDataTable& Table, const FString& AssetFile, const FString& BackupFile,
		const FTableSnapshot& Before, const TCHAR* Tag, const FString& Why)
	{
		UPackage* Package = Table.GetOutermost();
		const bool bDiskRestored = FileBytesEqual(AssetFile, BackupFile)
			|| (IFileManager::Get().Copy(*AssetFile, *BackupFile, true, true) == COPY_OK && FileBytesEqual(AssetFile, BackupFile));
		bool bMemoryRestored = false;
		if (bDiskRestored)
		{
			const FString ObjectPath = Table.GetPathName();
			Package->SetDirtyFlag(false);
			FText ReloadError;
			UPackageTools::ReloadPackages(TArray<UPackage*>{ Package }, ReloadError, EReloadPackagesInteractionMode::AssumePositive);
			if (UDataTable* Reloaded = FindObject<UDataTable>(nullptr, *ObjectPath))
			{
				FString Ignored;
				bMemoryRestored = OthersPreserved(Before, Snapshot(*Reloaded), TSet<FName>(), TSet<FName>(), Ignored);
				FDataTableEditorUtils::BroadcastPostChange(Reloaded, EChange::RowList);
			}
		}
		UE_LOG(LogTemp, Error, TEXT("[%s] FAILED (%s); disk restored=%d, memory restored=%d, backup=%s"),
			Tag, *Why, bDiskRestored, bMemoryRestored, *BackupFile);
	}

	/**
	 * 저장 전 메모리 비교 → 저장 → 저장 후 메모리 재비교 + 저장 파일이 백업과 다른 바이트인지.
	 * 어느 단계든 어긋나면 RestoreFromBackup. 성공 여부만 돌려준다(실패 뒤 Table 은 다시 읽혀 무효).
	 */
	static bool SaveAndVerify(UDataTable& Table, const FString& AssetFile, const FString& BackupFile,
		const FTableSnapshot& Before, const TSet<FName>& Changed, const TSet<FName>& Removed, const TCHAR* Tag)
	{
		FString Why;
		if (!OthersPreserved(Before, Snapshot(Table), Changed, Removed, Why))
		{
			RestoreFromBackup(Table, AssetFile, BackupFile, Before, Tag, TEXT("pre-save memory check: ") + Why);
			return false;
		}
		UPackage* Package = Table.GetOutermost();
		Table.MarkPackageDirty();
		FSavePackageArgs SaveArgs;
		SaveArgs.TopLevelFlags = RF_Public | RF_Standalone;
		SaveArgs.Error = GWarn;
		const bool bSaved = UPackage::SavePackage(Package, &Table, *AssetFile, SaveArgs);
		if (!bSaved || Package->IsDirty())
		{
			RestoreFromBackup(Table, AssetFile, BackupFile, Before, Tag, TEXT("save failed or package still dirty"));
			return false;
		}
		if (!OthersPreserved(Before, Snapshot(Table), Changed, Removed, Why))
		{
			RestoreFromBackup(Table, AssetFile, BackupFile, Before, Tag, TEXT("post-save memory recheck: ") + Why);
			return false;
		}
		if (FileBytesEqual(AssetFile, BackupFile))
		{
			RestoreFromBackup(Table, AssetFile, BackupFile, Before, Tag, TEXT("saved file bytes equal the backup"));
			return false;
		}
		return true;
	}

	static void RemoveRows(const TArray<FString>& Arguments)
	{
		static const TCHAR* Tag = TEXT("TableRemoveRows");
		if (Arguments.Num() < 2)
		{
			UE_LOG(LogTemp, Error, TEXT("[%s] Usage: CGR.Table.RemoveRows <TableObjectPath> <Row> [Row ...]"), Tag);
			return;
		}
		UDataTable* Table = LoadCleanTable(Arguments[0], Tag);
		if (!Table) return;
		TSet<FName> Targets;
		for (int32 Index = 1; Index < Arguments.Num(); ++Index)
		{
			const FName Row(*Arguments[Index]);
			if (!Table->GetRowMap().Contains(Row))
			{
				UE_LOG(LogTemp, Error, TEXT("[%s] %s has no row %s; nothing changed."), Tag, *Table->GetName(), *Row.ToString());
				return;
			}
			Targets.Add(Row);
		}
		const FTableSnapshot Before = Snapshot(*Table);
		FString AssetFile;
		FString BackupFile;
		if (!Backup(*Table, Tag, AssetFile, BackupFile)) return;
		const FString TableName = Table->GetName();
		FDataTableEditorUtils::BroadcastPreChange(Table, EChange::RowList);
		Table->Modify(false);
		for (const FName& Row : Targets)
		{
			Table->RemoveRow(Row);
		}
		if (!SaveAndVerify(*Table, AssetFile, BackupFile, Before, TSet<FName>(), Targets, Tag)) return;
		FDataTableEditorUtils::BroadcastPostChange(Table, EChange::RowList);
		TArray<FString> Names;
		for (const FName& Row : Targets) Names.Add(Row.ToString());
		UE_LOG(LogTemp, Display, TEXT("[%s] PASS %s: removed [%s]; %d -> %d rows; other rows' order/values unchanged (memory, before and after save); backup=%s"),
			Tag, *TableName, *FString::Join(Names, TEXT(",")), Before.Order.Num(), Table->GetRowMap().Num(), *BackupFile);
	}

	static void SetCell(const TArray<FString>& Arguments)
	{
		static const TCHAR* Tag = TEXT("TableSetCell");
		if (Arguments.Num() < 4)
		{
			UE_LOG(LogTemp, Error, TEXT("[%s] Usage: CGR.Table.SetCell <TableObjectPath> <Row> <Property> <Value ...>"), Tag);
			return;
		}
		UDataTable* Table = LoadCleanTable(Arguments[0], Tag);
		if (!Table) return;
		const FName RowName(*Arguments[1]);
		uint8* RowData = Table->FindRowUnchecked(RowName);
		FProperty* Property = Table->GetRowStruct()->FindPropertyByName(FName(*Arguments[2]));
		if (!RowData || !Property)
		{
			UE_LOG(LogTemp, Error, TEXT("[%s] Row %s or property %s not found; nothing changed."), Tag, *Arguments[1], *Arguments[2]);
			return;
		}
		// 콘솔 인자는 공백으로 쪼개진다 ― 값은 남은 인자를 다시 잇는다
		TArray<FString> ValueParts(Arguments.GetData() + 3, Arguments.Num() - 3);
		const FString Value = FString::Join(ValueParts, TEXT(" "));
		const FTableSnapshot Before = Snapshot(*Table);
		FString AssetFile;
		FString BackupFile;
		if (!Backup(*Table, Tag, AssetFile, BackupFile)) return;
		FDataTableEditorUtils::BroadcastPreChange(Table, EChange::RowData);
		Table->Modify(false);
		void* ValuePtr = Property->ContainerPtrToValuePtr<void>(RowData);
		if (FTextProperty* TextProperty = CastField<FTextProperty>(Property))
		{
			const FText Old = TextProperty->GetPropertyValue(ValuePtr);
			TextProperty->SetPropertyValue(ValuePtr, CGRTableSetCell::MakeTextValue(Old, Value));
		}
		else
		{
			// ImportText 는 앞부분만 읽고도 성공을 돌려준다("1,500" → 1) ― 읽고 남은 글자가 있으면 실패로 본다
			const TCHAR* End = Property->ImportText_Direct(*Value, ValuePtr, Table, PPF_None);
			while (End && FChar::IsWhitespace(*End)) ++End;
			if (!End || *End != TCHAR('\0'))
			{
				RestoreFromBackup(*Table, AssetFile, BackupFile, Before, Tag,
					FString::Printf(TEXT("cannot import '%s' into %s"), *Value, *Property->GetName()));
				return;
			}
		}
		TSet<FName> Changed;
		Changed.Add(RowName);
		const FString TableName = Table->GetName();
		if (!SaveAndVerify(*Table, AssetFile, BackupFile, Before, Changed, TSet<FName>(), Tag)) return;
		FDataTableEditorUtils::BroadcastPostChange(Table, EChange::RowData);
		FString NewText;
		Property->ExportTextItem_Direct(NewText, ValuePtr, nullptr, nullptr, PPF_None);
		UE_LOG(LogTemp, Display, TEXT("[%s] PASS %s.%s.%s = %s; other rows unchanged (memory, before and after save); backup=%s"),
			Tag, *TableName, *RowName.ToString(), *Property->GetName(), *NewText, *BackupFile);
	}

	static FAutoConsoleCommand RemoveRowsCommand(TEXT("CGR.Table.RemoveRows"),
		TEXT("Remove rows from a DataTable without replacing the others (backup + unchanged-row proof, restore on failure)."),
		FConsoleCommandWithArgsDelegate::CreateStatic(&RemoveRows));

	static FAutoConsoleCommand SetCellCommand(TEXT("CGR.Table.SetCell"),
		TEXT("Set one cell of one DataTable row without replacing the others (backup + unchanged-row proof, restore on failure)."),
		FConsoleCommandWithArgsDelegate::CreateStatic(&SetCell));
}

#endif
