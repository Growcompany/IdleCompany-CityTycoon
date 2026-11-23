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

namespace TutorialMapGuideAuthoring
{
	static bool SameText(const FText& A, const FText& B)
	{
		if (A.ToString() != B.ToString()) return false;
		if (B.IsEmpty()) return A.IsEmpty();
		const auto AN = FTextInspector::GetNamespace(A), BN = FTextInspector::GetNamespace(B);
		const auto AK = FTextInspector::GetKey(A), BK = FTextInspector::GetKey(B);
		return AN.IsSet() && BN.IsSet() && AK.IsSet() && BK.IsSet()
			&& AN.GetValue() == BN.GetValue() && AK.GetValue() == BK.GetValue();
	}

	static bool MergeLines(TArray<FText>& Target, const TArray<FText>& Source,
		const FString& TextNamespace, FName Row, const TCHAR* Field)
	{
		bool bMatches = Target.Num() == Source.Num();
		TArray<FText> Next;
		Next.Reserve(Source.Num());
		for (int32 Index = 0; Index < Source.Num(); ++Index)
		{
			FText Value;
			if (!Source[Index].IsEmpty())
			{
				FString Key = FString::Printf(TEXT("%s_%s_Index%d"), *Row.ToString(), Field, Index);
				if (Target.IsValidIndex(Index))
				{
					const auto OldNamespace = FTextInspector::GetNamespace(Target[Index]);
					const auto OldKey = FTextInspector::GetKey(Target[Index]);
					if (OldNamespace.IsSet() && OldNamespace.GetValue() == TextNamespace && OldKey.IsSet())
						Key = OldKey.GetValue();
				}
				Value = FText::ChangeKey(TextNamespace, Key, Source[Index]);
			}
			bMatches &= Target.IsValidIndex(Index) && SameText(Target[Index], Value);
			Next.Add(MoveTemp(Value));
		}
		Target = MoveTemp(Next);
		return bMatches;
	}

	static bool Matches(const FMissionTable& Actual, const FMissionTable& Expected)
	{
		if (Actual.MentorLines.Num() != Expected.MentorLines.Num()
			|| Actual.GuideLines.Num() != Expected.GuideLines.Num()) return false;
		for (int32 Index = 0; Index < Actual.MentorLines.Num(); ++Index)
			if (!SameText(Actual.MentorLines[Index], Expected.MentorLines[Index])) return false;
		for (int32 Index = 0; Index < Actual.GuideLines.Num(); ++Index)
			if (!SameText(Actual.GuideLines[Index], Expected.GuideLines[Index])) return false;
		return true;
	}

	static void Sync(const TArray<FString>& Args)
	{
		if (Args.Num() != 1 || (Args[0] != TEXT("check") && Args[0] != TEXT("apply"))
			|| !GEditor || GEditor->PlayWorld)
		{
			UE_LOG(LogTemp, Error, TEXT("[TutorialMapGuide] Usage: CGR.Tutorial.SyncMapGuide check|apply; stop PIE first"));
			return;
		}
		UDataTable* Table = LoadObject<UDataTable>(nullptr,
			TEXT("/Game/CompanyGrowth/Table/Mission/DT_Mission.DT_Mission"));
		if (!Table || Table->GetRowStruct() != FMissionTable::StaticStruct() || Table->GetOutermost()->IsDirty())
		{
			UE_LOG(LogTemp, Error, TEXT("[TutorialMapGuide] Missing, wrong, or dirty DT_Mission"));
			return;
		}
		FString Csv;
		const FString CsvPath = FPaths::ProjectDir() / TEXT("DataImport/DT_Mission_Import.csv");
		if (!FFileHelper::LoadFileToString(Csv, *CsvPath))
		{
			UE_LOG(LogTemp, Error, TEXT("[TutorialMapGuide] Missing CSV: %s"), *CsvPath);
			return;
		}
		UDataTable* Incoming = NewObject<UDataTable>(GetTransientPackage(), NAME_None, RF_Transient);
		Incoming->RowStruct = FMissionTable::StaticStruct();
		const TArray<FString> Problems = Incoming->CreateTableFromCSVString(Csv);
		if (!Problems.IsEmpty())
		{
			for (const FString& Problem : Problems) UE_LOG(LogTemp, Error, TEXT("[TutorialMapGuide] CSV: %s"), *Problem);
			return;
		}
		if (Table->GetRowMap().Num() != TutorialMissionChainLength || Incoming->GetRowMap().Num() != TutorialMissionChainLength)
		{
			UE_LOG(LogTemp, Error, TEXT("[TutorialMapGuide] Expected %d mission rows (asset=%d CSV=%d)"),
				TutorialMissionChainLength, Table->GetRowMap().Num(), Incoming->GetRowMap().Num());
			return;
		}
		const FString TextNamespace = TextNamespaceUtil::BuildFullNamespace(
			Table->GetName(), TextNamespaceUtil::GetPackageNamespace(Table), true);
		const FName Rows[] = { TEXT("M27_AcquireCompany") };
		const int32 Counts[] = { AcquireGuide::StepCount };
		TMap<FName, FMissionTable> Before, Expected;
		bool bMatches = true;
		for (int32 RowIndex = 0; RowIndex < static_cast<int32>(UE_ARRAY_COUNT(Rows)); ++RowIndex)
		{
			const FMissionTable* Current = Table->FindRow<FMissionTable>(Rows[RowIndex], TEXT("SyncMapGuide"), false);
			const FMissionTable* Source = Incoming->FindRow<FMissionTable>(Rows[RowIndex], TEXT("SyncMapGuide"), false);
			if (!Current || !Source || Source->MentorLines.Num() != Counts[RowIndex]
				|| Source->GuideLines.Num() != Counts[RowIndex])
			{
				UE_LOG(LogTemp, Error, TEXT("[TutorialMapGuide] Missing or wrong phase count: %s"), *Rows[RowIndex].ToString());
				return;
			}
			FMissionTable Next = *Current;
			bMatches &= MergeLines(Next.MentorLines, Source->MentorLines, TextNamespace, Rows[RowIndex], TEXT("MentorLines"));
			bMatches &= MergeLines(Next.GuideLines, Source->GuideLines, TextNamespace, Rows[RowIndex], TEXT("GuideLines"));
			Before.Add(Rows[RowIndex], *Current);
			Expected.Add(Rows[RowIndex], MoveTemp(Next));
		}
		const bool bApply = Args[0] == TEXT("apply");
		if (!bApply || bMatches)
		{
			if (bMatches)
			{
				UE_LOG(LogTemp, Display, TEXT("[TutorialMapGuide] %s PASS"), bApply ? TEXT("APPLY") : TEXT("CHECK"));
			}
			else
			{
				UE_LOG(LogTemp, Error, TEXT("[TutorialMapGuide] CHECK FAIL"));
			}
			return;
		}
		UPackage* Package = Table->GetOutermost();
		const FString Filename = FPackageName::LongPackageNameToFilename(
			Package->GetName(), FPackageName::GetAssetPackageExtension());
		const FString BackupDir = FPaths::ProjectSavedDir() / TEXT("TutorialMapGuide/Backups")
			/ (FDateTime::Now().ToString(TEXT("%Y%m%d_%H%M%S")) + TEXT("_") + FGuid::NewGuid().ToString(EGuidFormats::Digits));
		const FString BackupPath = BackupDir / TEXT("DT_Mission.uasset");
		if (!IFileManager::Get().MakeDirectory(*BackupDir, true)
			|| IFileManager::Get().Copy(*BackupPath, *Filename) != COPY_OK)
		{
			UE_LOG(LogTemp, Error, TEXT("[TutorialMapGuide] Backup failed: %s"), *BackupPath);
			return;
		}
		for (const auto& Pair : Expected) Table->AddRow(Pair.Key, Pair.Value);
		Table->HandleDataTableChanged();
		Package->MarkPackageDirty();
		FSavePackageArgs SaveArgs;
		SaveArgs.TopLevelFlags = RF_Public | RF_Standalone;
		SaveArgs.Error = GWarn;
		if (!UPackage::SavePackage(Package, Table, *Filename, SaveArgs))
		{
			for (const auto& Pair : Before) Table->AddRow(Pair.Key, Pair.Value);
			Table->HandleDataTableChanged();
			const bool bDiskRestored = IFileManager::Get().Copy(*Filename, *BackupPath) == COPY_OK;
			Package->SetDirtyFlag(!bDiskRestored);
			UE_LOG(LogTemp, Error, TEXT("[TutorialMapGuide] Save failed; memory restored; disk rollback=%s; backup %s"),
				bDiskRestored ? TEXT("ok") : TEXT("failed"), *BackupPath);
			return;
		}
		for (const auto& Pair : Expected)
		{
			const FMissionTable* Saved = Table->FindRow<FMissionTable>(Pair.Key, TEXT("SyncMapGuideReadback"), false);
			if (!Saved || !Matches(*Saved, Pair.Value))
			{
				UE_LOG(LogTemp, Error, TEXT("[TutorialMapGuide] Readback mismatch: %s; backup %s"),
					*Pair.Key.ToString(), *BackupPath);
				return;
			}
		}
		UE_LOG(LogTemp, Display, TEXT("[TutorialMapGuide] APPLY PASS; backup %s"), *BackupPath);
	}

	static FAutoConsoleCommand SyncCommand(TEXT("CGR.Tutorial.SyncMapGuide"),
		TEXT("Merge M27 map guide text cells from CSV into DT_Mission: check|apply."),
		FConsoleCommandWithArgsDelegate::CreateStatic(&Sync));
}
#endif
