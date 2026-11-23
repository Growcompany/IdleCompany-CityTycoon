#if WITH_EDITOR
#include "CoreMinimal.h"
#include "Editor.h"
#include "Engine/DataTable.h"
#include "HAL/FileManager.h"
#include "HAL/IConsoleManager.h"
#include "Internationalization/TextNamespaceUtil.h"
#include "Internationalization/TextPackageNamespaceUtil.h"
#include "Misc/FileHelper.h"
#include "Misc/PackageName.h"
#include "Misc/Paths.h"
#include "Manager/MissionGuidePhases.h"
#include "Table/MissionTable.h"
#include "UObject/Package.h"
#include "UObject/SavePackage.h"

// DT_Mission 을 CSV 와 맞춘다 — 바뀐 행만 덮고 없는 행은 추가하며 지우지는 않는다. 기존 문구 키는 유지한다
namespace TutorialMissionRowAuthoring
{
	static FText Rekey(const FText& Source, const FText* Existing, const FString& TextNamespace, const FString& FallbackKey)
	{
		if (Source.IsEmpty()) return FText::GetEmpty();
		FString Key = FallbackKey;
		if (const TOptional<FString> SourceKey = FTextInspector::GetKey(Source); SourceKey.IsSet() && !SourceKey.GetValue().IsEmpty())
			Key = SourceKey.GetValue();
		if (Existing)
		{
			const TOptional<FString> OldNamespace = FTextInspector::GetNamespace(*Existing);
			const TOptional<FString> OldKey = FTextInspector::GetKey(*Existing);
			if (OldNamespace.IsSet() && OldNamespace.GetValue() == TextNamespace && OldKey.IsSet() && !OldKey.GetValue().IsEmpty())
				Key = OldKey.GetValue();
		}
		return FText::ChangeKey(TextNamespace, Key, Source);
	}

	static void RekeyLines(TArray<FText>& Lines, const TArray<FText>* Existing, const FString& TextNamespace,
		FName Row, const TCHAR* Field)
	{
		for (int32 Index = 0; Index < Lines.Num(); ++Index)
		{
			const FText* Old = Existing && Existing->IsValidIndex(Index) ? &(*Existing)[Index] : nullptr;
			Lines[Index] = Rekey(Lines[Index], Old, TextNamespace, FString::Printf(TEXT("%s_%s_Index%d"), *Row.ToString(), Field, Index));
		}
	}

	static FMissionTable MakeExpected(const FMissionTable& Source, const FMissionTable* Current, const FString& TextNamespace, FName Row)
	{
		FMissionTable Next = Source;
		const FString RowName = Row.ToString();
		Next.Title = Rekey(Source.Title, Current ? &Current->Title : nullptr, TextNamespace, RowName + TEXT("_Title"));
		Next.ShortfallLine = Rekey(Source.ShortfallLine, Current ? &Current->ShortfallLine : nullptr, TextNamespace, RowName + TEXT("_ShortfallLine"));
		RekeyLines(Next.MentorLines, Current ? &Current->MentorLines : nullptr, TextNamespace, Row, TEXT("MentorLines"));
		RekeyLines(Next.GuideLines, Current ? &Current->GuideLines : nullptr, TextNamespace, Row, TEXT("GuideLines"));
		RekeyLines(Next.ExplainLines, Current ? &Current->ExplainLines : nullptr, TextNamespace, Row, TEXT("ExplainLines"));
		return Next;
	}

	// 문구 키까지 포함한 내보내기 문자열로 비교한다 — 표시 글자만 같고 키가 다른 경우도 잡는다
	static FString Export(const FMissionTable& Row)
	{
		FString Out;
		FMissionTable::StaticStruct()->ExportText(Out, &Row, nullptr, nullptr, PPF_None, nullptr);
		return Out;
	}

	static void Sync(const TArray<FString>& Args)
	{
		if (Args.Num() != 1 || (Args[0] != TEXT("check") && Args[0] != TEXT("apply")) || !GEditor || GEditor->PlayWorld)
		{
			UE_LOG(LogTemp, Error, TEXT("[TutorialMissionRows] Usage: CGR.Tutorial.SyncMissionRows check|apply; stop PIE first"));
			return;
		}
		UDataTable* Table = LoadObject<UDataTable>(nullptr, TEXT("/Game/CompanyGrowth/Table/Mission/DT_Mission.DT_Mission"));
		if (!Table || Table->GetRowStruct() != FMissionTable::StaticStruct() || Table->GetOutermost()->IsDirty())
		{
			UE_LOG(LogTemp, Error, TEXT("[TutorialMissionRows] Missing, wrong, or dirty DT_Mission"));
			return;
		}
		FString Csv;
		const FString CsvPath = FPaths::ProjectDir() / TEXT("DataImport/DT_Mission_Import.csv");
		if (!FFileHelper::LoadFileToString(Csv, *CsvPath))
		{
			UE_LOG(LogTemp, Error, TEXT("[TutorialMissionRows] Missing CSV: %s"), *CsvPath);
			return;
		}
		UDataTable* Incoming = NewObject<UDataTable>(GetTransientPackage(), NAME_None, RF_Transient);
		Incoming->RowStruct = FMissionTable::StaticStruct();
		const TArray<FString> Problems = Incoming->CreateTableFromCSVString(Csv);
		if (!Problems.IsEmpty())
		{
			for (const FString& Problem : Problems) UE_LOG(LogTemp, Error, TEXT("[TutorialMissionRows] CSV: %s"), *Problem);
			return;
		}
		if (Incoming->GetRowMap().Num() != TutorialMissionChainLength)
		{
			UE_LOG(LogTemp, Error, TEXT("[TutorialMissionRows] CSV must have %d rows (has %d)"),
				TutorialMissionChainLength, Incoming->GetRowMap().Num());
			return;
		}
		for (const TPair<FName, uint8*>& Pair : Table->GetRowMap())
		{
			if (!Incoming->GetRowMap().Contains(Pair.Key))
			{
				UE_LOG(LogTemp, Error, TEXT("[TutorialMissionRows] Asset row missing from CSV (never deleted here): %s"), *Pair.Key.ToString());
				return;
			}
		}
		for (const TPair<FName, uint8*>& Pair : Incoming->GetRowMap())
		{
			const FMissionTable* Source = reinterpret_cast<const FMissionTable*>(Pair.Value);
			const int32 StepCount = GetDerivedStepCount(Source->ConditionType);
			if (Source->bDerivedGuide && (Source->MentorLines.Num() != StepCount || Source->GuideLines.Num() != StepCount))
			{
				UE_LOG(LogTemp, Error, TEXT("[TutorialMissionRows] %s lines %d/%d != step count %d"), *Pair.Key.ToString(),
					Source->MentorLines.Num(), Source->GuideLines.Num(), StepCount);
				return;
			}
		}

		const FString TextNamespace = TextNamespaceUtil::BuildFullNamespace(
			Table->GetName(), TextNamespaceUtil::GetPackageNamespace(Table), true);
		TMap<FName, FMissionTable> Expected;
		TMap<FName, FMissionTable> Before;
		TArray<FName> Added;
		for (const TPair<FName, uint8*>& Pair : Incoming->GetRowMap())
		{
			const FMissionTable* Source = reinterpret_cast<const FMissionTable*>(Pair.Value);
			const FMissionTable* Current = Table->FindRow<FMissionTable>(Pair.Key, TEXT("SyncMissionRows"), false);
			const FMissionTable Next = MakeExpected(*Source, Current, TextNamespace, Pair.Key);
			if (Current && Export(*Current) == Export(Next)) continue;
			if (Current) Before.Add(Pair.Key, *Current);
			else Added.Add(Pair.Key);
			Expected.Add(Pair.Key, Next);
		}
		for (const TPair<FName, FMissionTable>& Pair : Expected)
		{
			UE_LOG(LogTemp, Display, TEXT("[TutorialMissionRows] %s %s"), Added.Contains(Pair.Key) ? TEXT("ADD") : TEXT("UPDATE"),
				*Pair.Key.ToString());
		}
		if (Args[0] == TEXT("check") || Expected.IsEmpty())
		{
			if (Expected.IsEmpty())
			{
				UE_LOG(LogTemp, Display, TEXT("[TutorialMissionRows] %s PASS (%d rows match)"), *Args[0].ToUpper(), Table->GetRowMap().Num());
			}
			else
			{
				UE_LOG(LogTemp, Error, TEXT("[TutorialMissionRows] CHECK FAIL (%d rows differ)"), Expected.Num());
			}
			return;
		}

		UPackage* Package = Table->GetOutermost();
		const FString Filename = FPackageName::LongPackageNameToFilename(Package->GetName(), FPackageName::GetAssetPackageExtension());
		const FString BackupDir = FPaths::ProjectSavedDir() / TEXT("TutorialMissionRows/Backups")
			/ (FDateTime::Now().ToString(TEXT("%Y%m%d_%H%M%S")) + TEXT("_") + FGuid::NewGuid().ToString(EGuidFormats::Digits));
		const FString BackupPath = BackupDir / TEXT("DT_Mission.uasset");
		if (!IFileManager::Get().MakeDirectory(*BackupDir, true) || IFileManager::Get().Copy(*BackupPath, *Filename) != COPY_OK)
		{
			UE_LOG(LogTemp, Error, TEXT("[TutorialMissionRows] Backup failed: %s"), *BackupPath);
			return;
		}
		auto RestoreMemory = [Table, &Before, &Added]()
		{
			for (const TPair<FName, FMissionTable>& Pair : Before) Table->AddRow(Pair.Key, Pair.Value);
			for (const FName& Row : Added) Table->RemoveRow(Row);
			Table->HandleDataTableChanged();
		};
		for (const TPair<FName, FMissionTable>& Pair : Expected) Table->AddRow(Pair.Key, Pair.Value);
		Table->HandleDataTableChanged();
		Package->MarkPackageDirty();
		FSavePackageArgs SaveArgs;
		SaveArgs.TopLevelFlags = RF_Public | RF_Standalone;
		SaveArgs.Error = GWarn;
		if (!UPackage::SavePackage(Package, Table, *Filename, SaveArgs))
		{
			RestoreMemory();
			const bool bDiskRestored = IFileManager::Get().Copy(*Filename, *BackupPath) == COPY_OK;
			Package->SetDirtyFlag(!bDiskRestored);
			UE_LOG(LogTemp, Error, TEXT("[TutorialMissionRows] Save failed; memory restored; disk rollback=%s; backup %s"),
				bDiskRestored ? TEXT("ok") : TEXT("failed"), *BackupPath);
			return;
		}
		for (const TPair<FName, FMissionTable>& Pair : Expected)
		{
			const FMissionTable* Saved = Table->FindRow<FMissionTable>(Pair.Key, TEXT("SyncMissionRowsReadback"), false);
			if (!Saved || Export(*Saved) != Export(Pair.Value))
			{
				UE_LOG(LogTemp, Error, TEXT("[TutorialMissionRows] Readback mismatch: %s; backup %s"), *Pair.Key.ToString(), *BackupPath);
				return;
			}
		}
		UE_LOG(LogTemp, Display, TEXT("[TutorialMissionRows] APPLY PASS (%d changed, %d added); backup %s"),
			Expected.Num() - Added.Num(), Added.Num(), *BackupPath);
	}

	static FAutoConsoleCommand SyncCommand(TEXT("CGR.Tutorial.SyncMissionRows"),
		TEXT("Merge every DT_Mission row from DataImport CSV (update + add, never delete, keep text keys): check|apply."),
		FConsoleCommandWithArgsDelegate::CreateStatic(&Sync));
}
#endif
