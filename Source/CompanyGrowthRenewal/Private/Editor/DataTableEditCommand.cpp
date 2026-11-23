#include "Editor/DataTableEditCommand.h"

#if WITH_EDITOR

#include "DataTableEditorUtils.h"
#include "Dom/JsonObject.h"
#include "Editor.h"
#include "Engine/DataTable.h"
#include "HAL/FileManager.h"
#include "HAL/IConsoleManager.h"
#include "Misc/FileHelper.h"
#include "Misc/PackageName.h"
#include "Misc/Paths.h"
#include "PackageTools.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"
#include "UObject/Package.h"
#include "UObject/SavePackage.h"
#include "UObject/TextProperty.h"
#include <cerrno>

namespace CGRDataTableEdit
{
	bool ParseEdits(const FString& Json, FEditSet& Out, FString& OutError)
	{
		Out = FEditSet();
		TSharedPtr<FJsonObject> Root;
		if (!FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Json), Root) || !Root.IsValid())
		{
			OutError = TEXT("edit file is not a JSON object");
			return false;
		}
		const TArray<TSharedPtr<FJsonValue>>* Renames = nullptr;
		if (Root->TryGetArrayField(TEXT("rename"), Renames))
		{
			for (const TSharedPtr<FJsonValue>& Item : *Renames)
			{
				const TArray<TSharedPtr<FJsonValue>>* Pair = nullptr;
				FString Old;
				FString New;
				if (!Item->TryGetArray(Pair) || Pair->Num() != 2 || !(*Pair)[0]->TryGetString(Old) || !(*Pair)[1]->TryGetString(New))
				{
					OutError = TEXT("rename entries must be [\"Old\",\"New\"]");
					return false;
				}
				Out.Renames.Emplace(FName(*Old), FName(*New));
			}
		}
		const TArray<TSharedPtr<FJsonValue>>* Cells = nullptr;
		if (Root->TryGetArrayField(TEXT("set"), Cells))
		{
			for (const TSharedPtr<FJsonValue>& Item : *Cells)
			{
				const TSharedPtr<FJsonObject>* Cell = nullptr;
				FString Row;
				FString Column;
				FString Value;
				if (!Item->TryGetObject(Cell) || !(*Cell)->TryGetStringField(TEXT("row"), Row)
					|| !(*Cell)->TryGetStringField(TEXT("column"), Column) || !(*Cell)->TryGetStringField(TEXT("value"), Value))
				{
					OutError = TEXT("set entries must be {\"row\",\"column\",\"value\"} strings");
					return false;
				}
				Out.Cells.Add({ FName(*Row), FName(*Column), Value });
			}
		}
		if (Out.Renames.IsEmpty() && Out.Cells.IsEmpty())
		{
			OutError = TEXT("edit file has no rename or set entries");
			return false;
		}
		return true;
	}

	namespace
	{
		struct FRowCopy
		{
			FName Name;
			uint8* Data = nullptr;
		};

		struct FRowCopies
		{
			const UScriptStruct& RowStruct;
			TArray<FRowCopy> Rows;

			explicit FRowCopies(const UScriptStruct& InRowStruct) : RowStruct(InRowStruct) {}

			~FRowCopies()
			{
				for (FRowCopy& Row : Rows)
				{
					RowStruct.DestroyStruct(Row.Data);
					FMemory::Free(Row.Data);
				}
			}

			void Add(FName Name, const uint8* Source)
			{
				uint8* Data = static_cast<uint8*>(FMemory::Malloc(RowStruct.GetStructureSize(), RowStruct.GetMinAlignment()));
				RowStruct.InitializeStruct(Data);
				RowStruct.CopyScriptStruct(Data, Source);
				Rows.Add({ Name, Data });
			}

			FRowCopy* Find(FName Name)
			{
				return Rows.FindByPredicate([Name](const FRowCopy& Row) { return Row.Name == Name; });
			}
		};
	}

	bool ApplyEdits(UDataTable& Table, const FEditSet& Edits, FString& OutError)
	{
		const UScriptStruct* RowStruct = Table.GetRowStruct();
		if (!RowStruct)
		{
			OutError = TEXT("table has no row struct");
			return false;
		}

		TMap<FName, FName> NewNameOf;
		TSet<FName> NewNames;
		for (const TPair<FName, FName>& Rename : Edits.Renames)
		{
			if (!Table.GetRowMap().Contains(Rename.Key) || NewNameOf.Contains(Rename.Key))
			{
				OutError = FString::Printf(TEXT("rename source %s is missing or repeated"), *Rename.Key.ToString());
				return false;
			}
			if (Rename.Value.IsNone() || Table.GetRowMap().Contains(Rename.Value) || NewNames.Contains(Rename.Value))
			{
				OutError = FString::Printf(TEXT("rename target %s is empty, already a row, or repeated"), *Rename.Value.ToString());
				return false;
			}
			NewNameOf.Add(Rename.Key, Rename.Value);
			NewNames.Add(Rename.Value);
		}

		// 사본에 먼저 다 적용해 보고, 하나라도 틀리면 원본 표는 건드리지 않는다
		FRowCopies Copies(*RowStruct);
		for (const TPair<FName, uint8*>& Pair : Table.GetRowMap())
		{
			const FName* NewName = NewNameOf.Find(Pair.Key);
			Copies.Add(NewName ? *NewName : Pair.Key, Pair.Value);
		}
		for (const FCellEdit& Cell : Edits.Cells)
		{
			FRowCopy* Row = Copies.Find(Cell.Row);
			FProperty* Property = RowStruct->FindPropertyByName(Cell.Column);
			if (!Row || !Property)
			{
				OutError = FString::Printf(TEXT("row %s or column %s not found"), *Cell.Row.ToString(), *Cell.Column.ToString());
				return false;
			}
			if (Property->IsA<FTextProperty>())
			{
				OutError = FString::Printf(TEXT("%s is FText; use CGR.Table.SetCell to keep its key"), *Cell.Column.ToString());
				return false;
			}
			void* ValuePtr = Property->ContainerPtrToValuePtr<void>(Row->Data);
			const TCHAR* End = Property->ImportText_Direct(*Cell.Value, ValuePtr, &Table, PPF_None);
			while (End && FChar::IsWhitespace(*End)) ++End;
			if (!End || *End != TCHAR('\0'))
			{
				OutError = FString::Printf(TEXT("cannot import '%s' into %s.%s"), *Cell.Value, *Cell.Row.ToString(), *Cell.Column.ToString());
				return false;
			}
			// ImportText의 성공은 정수 범위 보존을 보장하지 않으므로 원래 수와 저장된 수를 대조한다.
			const FNumericProperty* Numeric = CastField<FNumericProperty>(Property);
			const FString Trimmed = Cell.Value.TrimStartAndEnd();
			if (Numeric && Numeric->IsInteger() && !Numeric->IsEnum()
				&& !Trimmed.IsEmpty() && !FChar::IsAlpha(Trimmed[0]))
			{
				TCHAR* ParseEnd = nullptr;
				FString Expected;
				bool bRangeError = false;
				errno = 0;
				if (Trimmed.StartsWith(TEXT("-")))
				{
					const int64 Parsed = FCString::Strtoi64(*Trimmed, &ParseEnd, 10);
					bRangeError = errno == ERANGE;
					Expected = FString::Printf(TEXT("%lld"), Parsed);
				}
				else
				{
					const uint64 Parsed = FCString::Strtoui64(*Trimmed, &ParseEnd, Trimmed.StartsWith(TEXT("0x")) ? 16 : 10);
					bRangeError = errno == ERANGE;
					Expected = FString::Printf(TEXT("%llu"), Parsed);
				}
				if (bRangeError || ParseEnd == *Trimmed || *ParseEnd != TCHAR('\0')
					|| Numeric->GetNumericPropertyValueToString(ValuePtr) != Expected)
				{
					OutError = FString::Printf(TEXT("'%s' cannot be stored exactly in %s.%s"), *Cell.Value, *Cell.Row.ToString(), *Cell.Column.ToString());
					return false;
				}
			}
		}

		Table.Modify();
		Table.EmptyTable();
		for (const FRowCopy& Row : Copies.Rows)
		{
			Table.AddRow(Row.Name, *reinterpret_cast<const FTableRowBase*>(Row.Data));
		}
		Table.HandleDataTableChanged();
		return true;
	}

	namespace
	{
		using EChange = FDataTableEditorUtils::EDataTableChangeInfo;
		const TCHAR* const Tag = TEXT("DataTableEdit");

		TArray<FString> ExportRows(const UDataTable& Table)
		{
			TArray<FString> Out;
			for (const TPair<FName, uint8*>& Pair : Table.GetRowMap())
			{
				FString Text;
				Table.GetRowStruct()->ExportText(Text, Pair.Value, nullptr, nullptr, PPF_None, nullptr);
				Out.Add(Pair.Key.ToString() + TEXT("=") + Text);
			}
			return Out;
		}

		bool FileBytesEqual(const FString& A, const FString& B)
		{
			TArray<uint8> ABytes;
			TArray<uint8> BBytes;
			return FFileHelper::LoadFileToArray(ABytes, *A) && FFileHelper::LoadFileToArray(BBytes, *B) && ABytes == BBytes;
		}

		// 이름만 바뀌고 칸은 안 바뀐 행, 아예 안 건드린 행은 바이트 그대로여야 한다
		bool UntouchedRowsPreserved(const TArray<FString>& Before, const TArray<FString>& After, const FEditSet& Edits, FString& OutWhy)
		{
			if (Before.Num() != After.Num())
			{
				OutWhy = FString::Printf(TEXT("row count %d -> %d"), Before.Num(), After.Num());
				return false;
			}
			TSet<FName> SetRows;
			for (const FCellEdit& Cell : Edits.Cells) SetRows.Add(Cell.Row);
			TMap<FString, FString> NewNameOf;
			for (const TPair<FName, FName>& Rename : Edits.Renames) NewNameOf.Add(Rename.Key.ToString(), Rename.Value.ToString());
			auto Renamed = [&NewNameOf](const FString& Old) { const FString* New = NewNameOf.Find(Old); return New ? *New : Old; };
			for (int32 Index = 0; Index < Before.Num(); ++Index)
			{
				FString OldName;
				FString OldText;
				FString NewName;
				FString NewText;
				Before[Index].Split(TEXT("="), &OldName, &OldText);
				After[Index].Split(TEXT("="), &NewName, &NewText);
				if (NewName != Renamed(OldName))
				{
					OutWhy = FString::Printf(TEXT("row %d is %s, expected %s"), Index, *NewName, *Renamed(OldName));
					return false;
				}
				if (!SetRows.Contains(FName(*NewName)) && NewText != OldText)
				{
					OutWhy = FString::Printf(TEXT("untouched row %s changed"), *NewName);
					return false;
				}
			}
			return true;
		}

		void Restore(UDataTable& Table, const FString& AssetFile, const FString& BackupFile, const TArray<FString>& Before, const FString& Why)
		{
			UPackage* Package = Table.GetOutermost();
			const FString ObjectPath = Table.GetPathName();
			const bool bDisk = FileBytesEqual(AssetFile, BackupFile)
				|| (IFileManager::Get().Copy(*AssetFile, *BackupFile, true, true) == COPY_OK && FileBytesEqual(AssetFile, BackupFile));
			bool bMemory = false;
			if (bDisk)
			{
				Package->SetDirtyFlag(false);
				FText ReloadError;
				UPackageTools::ReloadPackages(TArray<UPackage*>{ Package }, ReloadError, EReloadPackagesInteractionMode::AssumePositive);
				if (UDataTable* Reloaded = FindObject<UDataTable>(nullptr, *ObjectPath))
				{
					bMemory = ExportRows(*Reloaded) == Before;
					FDataTableEditorUtils::BroadcastPostChange(Reloaded, EChange::RowList);
				}
			}
			UE_LOG(LogTemp, Error, TEXT("[%s] FAILED (%s); disk restored=%d, memory restored=%d, backup=%s"),
				Tag, *Why, bDisk, bMemory, *BackupFile);
		}

		void RunApplyEdits(const TArray<FString>& Arguments)
		{
			if (Arguments.Num() < 2)
			{
				UE_LOG(LogTemp, Error, TEXT("[%s] Usage: CGR.DataTable.ApplyEdits <TableObjectPath> <JsonAbsPath>"), Tag);
				return;
			}
			if (!IsInGameThread() || !GEditor || GEditor->PlayWorld || GEditor->bIsSimulatingInEditor)
			{
				UE_LOG(LogTemp, Error, TEXT("[%s] Run in the editor with PIE stopped."), Tag);
				return;
			}
			UDataTable* Table = LoadObject<UDataTable>(nullptr, *Arguments[0]);
			if (!Table || !Table->GetRowStruct() || Table->GetOutermost()->IsDirty())
			{
				UE_LOG(LogTemp, Error, TEXT("[%s] %s is missing, has no row struct, or has unsaved edits."), Tag, *Arguments[0]);
				return;
			}
			// 콘솔 인자는 공백으로 쪼개진다 ― 경로는 남은 인자를 다시 잇는다
			const FString JsonPath = FString::Join(TArray<FString>(Arguments.GetData() + 1, Arguments.Num() - 1), TEXT(" "));
			FString Json;
			FEditSet Edits;
			FString Error;
			if (!FFileHelper::LoadFileToString(Json, *JsonPath) || !ParseEdits(Json, Edits, Error))
			{
				UE_LOG(LogTemp, Error, TEXT("[%s] cannot read edits from %s (%s); nothing changed."), Tag, *JsonPath, *Error);
				return;
			}

			const FString AssetFile = FPackageName::LongPackageNameToFilename(
				Table->GetOutermost()->GetName(), FPackageName::GetAssetPackageExtension());
			const FString BackupDir = FPaths::ProjectSavedDir() / TEXT("DataTableEdits");
			const FString BackupFile = BackupDir / FString::Printf(TEXT("%s_%s.uasset"),
				*Table->GetName(), *FDateTime::Now().ToString(TEXT("%Y%m%d_%H%M%S")));
			if (!IFileManager::Get().FileExists(*AssetFile) || !IFileManager::Get().MakeDirectory(*BackupDir, true)
				|| IFileManager::Get().Copy(*BackupFile, *AssetFile, false, true) != COPY_OK || !FileBytesEqual(BackupFile, AssetFile))
			{
				UE_LOG(LogTemp, Error, TEXT("[%s] Backup of %s failed; nothing changed."), Tag, *Table->GetName());
				return;
			}

			const TArray<FString> Before = ExportRows(*Table);
			FDataTableEditorUtils::BroadcastPreChange(Table, EChange::RowList);
			if (!ApplyEdits(*Table, Edits, Error))
			{
				FDataTableEditorUtils::BroadcastPostChange(Table, EChange::RowList);
				UE_LOG(LogTemp, Error, TEXT("[%s] %s: %s; nothing changed."), Tag, *Table->GetName(), *Error);
				return;
			}
			const TArray<FString> Expected = ExportRows(*Table);
			FString Why;
			if (!UntouchedRowsPreserved(Before, Expected, Edits, Why))
			{
				Restore(*Table, AssetFile, BackupFile, Before, TEXT("pre-save check: ") + Why);
				return;
			}
			UPackage* Package = Table->GetOutermost();
			Table->MarkPackageDirty();
			FSavePackageArgs SaveArgs;
			SaveArgs.TopLevelFlags = RF_Public | RF_Standalone;
			SaveArgs.Error = GWarn;
			if (!UPackage::SavePackage(Package, Table, *AssetFile, SaveArgs) || Package->IsDirty())
			{
				Restore(*Table, AssetFile, BackupFile, Before, TEXT("save failed or package still dirty"));
				return;
			}
			if (ExportRows(*Table) != Expected || FileBytesEqual(AssetFile, BackupFile))
			{
				Restore(*Table, AssetFile, BackupFile, Before, TEXT("post-save rows differ or file bytes equal the backup"));
				return;
			}
			FDataTableEditorUtils::BroadcastPostChange(Table, EChange::RowList);
			UE_LOG(LogTemp, Display, TEXT("[%s] PASS %s: renamed=%d cells=%d rows=%d backup=%s"),
				Tag, *Table->GetName(), Edits.Renames.Num(), Edits.Cells.Num(), Expected.Num(), *BackupFile);
		}

		FAutoConsoleCommand ApplyEditsCommand(TEXT("CGR.DataTable.ApplyEdits"),
			TEXT("Rename rows and set cells of a DataTable in place from a JSON file (all or nothing, backup, restore on failure)."),
			FConsoleCommandWithArgsDelegate::CreateStatic(&RunApplyEdits));
	}
}

#endif
