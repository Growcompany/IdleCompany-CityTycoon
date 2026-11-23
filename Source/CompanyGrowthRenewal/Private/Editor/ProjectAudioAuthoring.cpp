#if WITH_EDITOR

#include "CoreMinimal.h"
#include "Editor.h"
#include "Engine/DataTable.h"
#include "HAL/IConsoleManager.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "ScopedTransaction.h"
#include "Sound/SoundBase.h"
#include "Table/SoundTable.h"
#include "UObject/Package.h"
#include "UObject/SoftObjectPath.h"

namespace CGRProjectAudioAuthoring
{
	static const TSoftObjectPtr<USoundBase>& GetSound(const FMusicTable& Row) { return Row.Music; }
	static const TSoftObjectPtr<USoundBase>& GetSound(const FGameSFXTable& Row) { return Row.Sound; }
	static const TSoftObjectPtr<USoundBase>& GetSound(const FUISoundTable& Row) { return Row.Sound; }

	template <typename RowType>
	static bool HasValidSoundTag(const RowType&) { return true; }
	static bool HasValidSoundTag(const FUISoundTable& Row) { return Row.SoundTag.IsValid(); }

	template <typename RowType>
	static bool MergeRows(UDataTable* Table, const FString& CsvText, const TArray<FName>& RequestedRows)
	{
		UDataTable* Incoming = NewObject<UDataTable>(GetTransientPackage(), NAME_None, RF_Transient);
		Incoming->RowStruct = RowType::StaticStruct();
		const TArray<FString> Problems = Incoming->CreateTableFromCSVString(CsvText);
		if (!Problems.IsEmpty())
		{
			for (const FString& Problem : Problems)
			{
				UE_LOG(LogTemp, Error, TEXT("[ProjectAudio] CSV: %s"), *Problem);
			}
			return false;
		}

		TArray<TPair<FName, RowType>> Changes;
		for (const FName RowName : RequestedRows)
		{
			const RowType* NewRow = Incoming->FindRow<RowType>(RowName, TEXT("CGR.Audio.MergeRows"), false);
			if (!NewRow)
			{
				UE_LOG(LogTemp, Error, TEXT("[ProjectAudio] Requested row absent from CSV: %s"), *RowName.ToString());
				return false;
			}
			if (!HasValidSoundTag(*NewRow))
			{
				UE_LOG(LogTemp, Error, TEXT("[ProjectAudio] Invalid UI sound tag: %s"), *RowName.ToString());
				return false;
			}
			const TSoftObjectPtr<USoundBase>& Sound = GetSound(*NewRow);
			const FSoftObjectPath SoundPath = Sound.ToSoftObjectPath();
			if (!SoundPath.IsValid() || !Cast<USoundBase>(SoundPath.TryLoad()))
			{
				UE_LOG(LogTemp, Error, TEXT("[ProjectAudio] SoundBase is missing or cannot load: %s (%s)"),
					*RowName.ToString(), *SoundPath.ToString());
				return false;
			}
			const RowType* Existing = Table->FindRow<RowType>(RowName, TEXT("CGR.Audio.MergeRows"), false);
			if (!Existing || !RowType::StaticStruct()->CompareScriptStruct(Existing, NewRow, 0))
			{
				Changes.Emplace(RowName, *NewRow);
			}
		}
		if (Changes.IsEmpty())
		{
			UE_LOG(LogTemp, Display, TEXT("[ProjectAudio] MERGE_OK unchanged=%d dirty=0 saved=0"), RequestedRows.Num());
			return true;
		}

		const FScopedTransaction Transaction(NSLOCTEXT("CGRProjectAudioAuthoring", "MergeRows", "Merge audio DataTable rows"));
		Table->Modify();
		for (const TPair<FName, RowType>& Change : Changes)
		{
			Table->AddRow(Change.Key, Change.Value);
			Table->HandleDataTableChanged(Change.Key);
		}
		Table->MarkPackageDirty();
		UE_LOG(LogTemp, Display, TEXT("[ProjectAudio] MERGE_OK requested=%d changed=%d dirty=1 saved=0"),
			RequestedRows.Num(), Changes.Num());
		return true;
	}

	static void Run(const TArray<FString>& Arguments)
	{
		if (Arguments.Num() != 3 || !IsInGameThread() || !GEditor || GEditor->PlayWorld || GEditor->bIsSimulatingInEditor)
		{
			UE_LOG(LogTemp, Error, TEXT("[ProjectAudio] Usage: CGR.Audio.MergeRows <Music|GameSFX|UISounds> <project-relative csv path> <comma-separated row names>; editor with PIE stopped"));
			return;
		}
		const bool bMusic = Arguments[0].Equals(TEXT("Music"), ESearchCase::IgnoreCase);
		const bool bGameSFX = Arguments[0].Equals(TEXT("GameSFX"), ESearchCase::IgnoreCase);
		const bool bUISounds = Arguments[0].Equals(TEXT("UISounds"), ESearchCase::IgnoreCase);
		if (!bMusic && !bGameSFX && !bUISounds)
		{
			UE_LOG(LogTemp, Error, TEXT("[ProjectAudio] Unknown table: %s"), *Arguments[0]);
			return;
		}

		const FString ProjectDir = FPaths::ConvertRelativePathToFull(FPaths::ProjectDir());
		const FString CsvPath = FPaths::ConvertRelativePathToFull(ProjectDir / Arguments[1]);
		if (!FPaths::IsRelative(Arguments[1]) || !CsvPath.StartsWith(ProjectDir, ESearchCase::IgnoreCase)
			|| !FPaths::GetExtension(CsvPath).Equals(TEXT("csv"), ESearchCase::IgnoreCase))
		{
			UE_LOG(LogTemp, Error, TEXT("[ProjectAudio] CSV path must be a project-relative .csv file: %s"), *Arguments[1]);
			return;
		}

		TArray<FString> RowTokens;
		Arguments[2].ParseIntoArray(RowTokens, TEXT(","), false);
		TArray<FName> RequestedRows;
		TSet<FName> SeenRows;
		for (FString& Token : RowTokens)
		{
			Token.TrimStartAndEndInline();
			const FName RowName(*Token);
			if (RowName.IsNone() || SeenRows.Contains(RowName))
			{
				UE_LOG(LogTemp, Error, TEXT("[ProjectAudio] Empty or duplicate requested row: %s"), *Token);
				return;
			}
			SeenRows.Add(RowName);
			RequestedRows.Add(RowName);
		}
		if (RequestedRows.IsEmpty())
		{
			UE_LOG(LogTemp, Error, TEXT("[ProjectAudio] No requested rows"));
			return;
		}

		FString CsvText;
		if (!FFileHelper::LoadFileToString(CsvText, *CsvPath))
		{
			UE_LOG(LogTemp, Error, TEXT("[ProjectAudio] Cannot read CSV: %s"), *CsvPath);
			return;
		}

		const TCHAR* TablePath = bMusic
			? TEXT("/Game/CompanyGrowth/Table/Audio/DT_Music.DT_Music")
			: bGameSFX ? TEXT("/Game/CompanyGrowth/Table/Audio/DT_GameSFX.DT_GameSFX")
			: TEXT("/Game/CompanyGrowth/Table/Audio/DT_UISounds.DT_UISounds");
		UDataTable* Table = LoadObject<UDataTable>(nullptr, TablePath);
		const UScriptStruct* ExpectedStruct = bMusic ? FMusicTable::StaticStruct()
			: bGameSFX ? FGameSFXTable::StaticStruct() : FUISoundTable::StaticStruct();
		if (!Table || Table->GetRowStruct() != ExpectedStruct)
		{
			UE_LOG(LogTemp, Error, TEXT("[ProjectAudio] Missing table or wrong row struct: %s"), TablePath);
			return;
		}
		if (Table->GetOutermost()->IsDirty())
		{
			UE_LOG(LogTemp, Error, TEXT("[ProjectAudio] Table has unsaved edits: %s"), TablePath);
			return;
		}

		if (bMusic)
		{
			MergeRows<FMusicTable>(Table, CsvText, RequestedRows);
		}
		else if (bGameSFX)
		{
			MergeRows<FGameSFXTable>(Table, CsvText, RequestedRows);
		}
		else
		{
			MergeRows<FUISoundTable>(Table, CsvText, RequestedRows);
		}
	}

	static FAutoConsoleCommand MergeRowsCommand(
		TEXT("CGR.Audio.MergeRows"),
		TEXT("Merge only named Music, GameSFX, or UISounds rows from a project-relative CSV into the existing DataTable without saving."),
		FConsoleCommandWithArgsDelegate::CreateStatic(&Run));
}

#endif
