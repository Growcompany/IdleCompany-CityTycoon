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
#include "Table/PanelIntroTable.h"
#include "UObject/Package.h"
#include "UObject/SavePackage.h"

namespace ManufacturingIntroAuthoring
{
	// Keys = PanelKey → 스텝 수. 그 행들만 CSV 에서 병합하고 나머지 행은 건드리지 않는다(루팅된 DT 재생성 금지)
	static void SyncRows(const TArray<FString>& Args, const TCHAR* Tag, const TCHAR* Command, const TMap<FName, int32>& Keys)
	{
		if (Args.Num() != 1 || (Args[0] != TEXT("check") && Args[0] != TEXT("apply"))
			|| !GEditor || GEditor->PlayWorld)
		{
			UE_LOG(LogTemp, Error, TEXT("[%s] Usage: %s check|apply; stop PIE first"), Tag, Command);
			return;
		}
		UDataTable* Table = LoadObject<UDataTable>(nullptr,
			TEXT("/Game/CompanyGrowth/Table/UI/DT_PanelIntro.DT_PanelIntro"));
		if (!Table || Table->GetRowStruct() != FPanelIntroTable::StaticStruct() || Table->GetOutermost()->IsDirty())
		{
			UE_LOG(LogTemp, Error, TEXT("[%s] Missing, wrong or dirty DT_PanelIntro"), Tag);
			return;
		}
		FString Csv;
		if (!FFileHelper::LoadFileToString(Csv, *(FPaths::ProjectDir() / TEXT("DataImport/DT_PanelIntro_Import.csv"))))
		{
			UE_LOG(LogTemp, Error, TEXT("[%s] DT_PanelIntro_Import.csv could not be read; untouched"), Tag);
			return;
		}
		UDataTable* Incoming = NewObject<UDataTable>(GetTransientPackage(), NAME_None, RF_Transient);
		Incoming->RowStruct = FPanelIntroTable::StaticStruct();
		const TArray<FString> Problems = Incoming->CreateTableFromCSVString(Csv);
		for (const FString& Problem : Problems) { UE_LOG(LogTemp, Error, TEXT("[%s] CSV: %s"), Tag, *Problem); }
		if (!Problems.IsEmpty()) { return; }
		const FString TextNamespace = TextNamespaceUtil::BuildFullNamespace(
			Table->GetName(), TextNamespaceUtil::GetPackageNamespace(Table), true);
		TMap<FName, FPanelIntroTable> Expected;
		bool bMatches = true;
		for (const auto& Key : Keys)
		{
			for (int32 Index = 0; Index < Key.Value; ++Index)
			{
				const FName RowName(*FString::Printf(TEXT("%s_%d"), *Key.Key.ToString(), Index));
				const FPanelIntroTable* Source = Incoming->FindRow<FPanelIntroTable>(RowName, Tag, false);
				if (!Source || Source->PanelKey != Key.Key || Source->StepIndex != Index
					|| Source->AnchorName.IsNone() || Source->Body.IsEmpty() || Source->Eyebrow.IsEmpty())
				{
					UE_LOG(LogTemp, Error, TEXT("[%s] Invalid row: %s"), Tag, *RowName.ToString());
					return;
				}
				FPanelIntroTable Next = *Source;
				Next.Body = FText::ChangeKey(TextNamespace, RowName.ToString() + TEXT("_Body"), Source->Body);
				Next.Eyebrow = FText::ChangeKey(TextNamespace, RowName.ToString() + TEXT("_Eyebrow"), Source->Eyebrow);
				const FPanelIntroTable* Current = Table->FindRow<FPanelIntroTable>(RowName, Tag, false);
				bMatches &= Current && FPanelIntroTable::StaticStruct()->CompareScriptStruct(Current, &Next, 0);
				Expected.Add(RowName, MoveTemp(Next));
			}
		}
		if (Args[0] == TEXT("check") || bMatches)
		{
			if (bMatches) { UE_LOG(LogTemp, Display, TEXT("[%s] CHECK PASS (%d rows)"), Tag, Expected.Num()); }
			else { UE_LOG(LogTemp, Error, TEXT("[%s] CHECK FAIL; apply CSV in an owned editor"), Tag); }
			return;
		}
		UPackage* Package = Table->GetOutermost();
		const FString Filename = FPackageName::LongPackageNameToFilename(Package->GetName(), FPackageName::GetAssetPackageExtension());
		const FString BackupDir = FPaths::ProjectSavedDir() / FString(Tag) / TEXT("Backups") / FDateTime::Now().ToString(TEXT("%Y%m%d_%H%M%S"));
		if (!IFileManager::Get().MakeDirectory(*BackupDir, true)
			|| IFileManager::Get().Copy(*(BackupDir / TEXT("DT_PanelIntro.uasset")), *Filename) != COPY_OK)
		{
			UE_LOG(LogTemp, Error, TEXT("[%s] Backup failed"), Tag);
			return;
		}
		TMap<FName, FPanelIntroTable> Before;
		for (const auto& Pair : Table->GetRowMap()) { Before.Add(Pair.Key, *reinterpret_cast<const FPanelIntroTable*>(Pair.Value)); }
		for (const auto& Pair : Expected) { Table->AddRow(Pair.Key, Pair.Value); }
		Table->HandleDataTableChanged();
		Package->MarkPackageDirty();
		FSavePackageArgs SaveArgs;
		SaveArgs.TopLevelFlags = RF_Public | RF_Standalone;
		SaveArgs.Error = GWarn;
		if (!UPackage::SavePackage(Package, Table, *Filename, SaveArgs))
		{
			for (const auto& Pair : Expected) { Table->RemoveRow(Pair.Key); }
			for (const auto& Pair : Before) { Table->AddRow(Pair.Key, Pair.Value); }
			Table->HandleDataTableChanged();
			Package->SetDirtyFlag(false);
			UE_LOG(LogTemp, Error, TEXT("[%s] Save failed; restored memory, backup: %s"), Tag, *BackupDir);
			return;
		}
		for (const auto& Pair : Before)
		{
			if (Expected.Contains(Pair.Key)) { continue; }
			const FPanelIntroTable* After = Table->FindRow<FPanelIntroTable>(Pair.Key, Tag, false);
			if (!After || !FPanelIntroTable::StaticStruct()->CompareScriptStruct(After, &Pair.Value, 0))
			{
				UE_LOG(LogTemp, Error, TEXT("[%s] Unrelated row changed: %s"), Tag, *Pair.Key.ToString());
				return;
			}
		}
		UE_LOG(LogTemp, Display, TEXT("[%s] APPLY PASS (%d rows); backup: %s"), Tag, Expected.Num(), *BackupDir);
	}

	static void SyncManufacturing(const TArray<FString>& Args)
	{
		SyncRows(Args, TEXT("ManufacturingIntro"), TEXT("CGR.Tutorial.SyncManufacturingIntro"), {
			{TEXT("ManufacturingUnlock"), 1}, {TEXT("ManufacturingOffice"), 3},
			{TEXT("ManufacturingResearch"), 2}, {TEXT("ManufacturingProduction"), 3}
		});
	}

	static void SyncSkyline(const TArray<FString>& Args)
	{
		SyncRows(Args, TEXT("SkylineIntro"), TEXT("CGR.Tutorial.SyncSkylineIntro"), {
			{TEXT("SkylineUnlock"), 1}, {TEXT("SkylineMenu"), 1}, {TEXT("SkylineLobby"), 3}
		});
	}

	static FAutoConsoleCommand SyncCommand(TEXT("CGR.Tutorial.SyncManufacturingIntro"),
		TEXT("Merge manufacturing coachmarks from CSV without recreating rooted DataTables: check|apply."),
		FConsoleCommandWithArgsDelegate::CreateStatic(&SyncManufacturing));

	static FAutoConsoleCommand SyncSkylineCommand(TEXT("CGR.Tutorial.SyncSkylineIntro"),
		TEXT("Merge skyline unlock coachmarks from CSV without recreating rooted DataTables: check|apply."),
		FConsoleCommandWithArgsDelegate::CreateStatic(&SyncSkyline));
}

#endif
