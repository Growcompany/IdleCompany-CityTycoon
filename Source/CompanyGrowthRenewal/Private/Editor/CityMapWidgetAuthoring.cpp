#include "CoreMinimal.h"

#if WITH_EDITOR

#include "Blueprint/UserWidget.h"
#include "Editor.h"
#include "Engine/DataTable.h"
#include "HAL/FileManager.h"
#include "HAL/IConsoleManager.h"
#include "Misc/FileHelper.h"
#include "Misc/PackageName.h"
#include "Misc/Paths.h"
#include "Table/WidgetDataTable.h"
#include "UI/Panel/CityMapPanelWidget.h"
#include "UObject/Package.h"
#include "UObject/SavePackage.h"

namespace CityMapWidgetAuthoring
{
	static bool RowsEqual(const FWidgetDataTable& A, const FWidgetDataTable& B)
	{
		return FWidgetDataTable::StaticStruct()->CompareScriptStruct(&A, &B, 0);
	}

	static bool FileBytesEqual(const FString& A, const FString& B)
	{
		TArray<uint8> ABytes;
		TArray<uint8> BBytes;
		return FFileHelper::LoadFileToArray(ABytes, *A)
			&& FFileHelper::LoadFileToArray(BBytes, *B)
			&& ABytes == BBytes;
	}

	static bool OriginalRowsPreserved(const UDataTable& Table, const TArray<FName>& BeforeOrder,
		const TMap<FName, FWidgetDataTable>& BeforeRows, FName NewRowName, bool bExpectNewRow)
	{
		const TArray<FName> CurrentOrder = Table.GetRowNames();
		if (CurrentOrder.Num() != BeforeOrder.Num() + (bExpectNewRow ? 1 : 0)) return false;
		for (int32 Index = 0; Index < BeforeOrder.Num(); ++Index)
		{
			if (CurrentOrder[Index] != BeforeOrder[Index]) return false;
			const FWidgetDataTable* Current = Table.FindRow<FWidgetDataTable>(
				BeforeOrder[Index], TEXT("CityMap unchanged widget row"), false);
			const FWidgetDataTable* Previous = BeforeRows.Find(BeforeOrder[Index]);
			if (!Current || !Previous || !RowsEqual(*Current, *Previous)) return false;
		}
		return !bExpectNewRow || CurrentOrder.Last() == NewRowName;
	}

	static void RegisterWidget(const TArray<FString>& Arguments)
	{
		if (!Arguments.IsEmpty() || !IsInGameThread() || !GEditor
			|| GEditor->PlayWorld || GEditor->bIsSimulatingInEditor)
		{
			UE_LOG(LogTemp, Error, TEXT("[CityMapWidget] Run CGR.CityMap.RegisterWidget in the editor with PIE stopped."));
			return;
		}
		const FName RowName(TEXT("CityMapPanel"));
		if (StaticEnum<EWidgetType>()->GetNameStringByValue(
			static_cast<int64>(EWidgetType::CityMapPanel)) != RowName.ToString())
		{
			UE_LOG(LogTemp, Error, TEXT("[CityMapWidget] CityMapPanel enum is unavailable; rebuild the editor."));
			return;
		}
		UClass* WidgetClass = LoadObject<UClass>(nullptr,
			TEXT("/Game/CompanyGrowth/UI/Panels/CityMap/UI_CityMapPanel.UI_CityMapPanel_C"));
		if (!WidgetClass || !WidgetClass->IsChildOf(UCityMapPanelWidget::StaticClass())
			|| WidgetClass->HasAnyClassFlags(CLASS_Abstract))
		{
			UE_LOG(LogTemp, Error, TEXT("[CityMapWidget] UI_CityMapPanel class is missing or incompatible."));
			return;
		}
		UDataTable* Table = LoadObject<UDataTable>(nullptr,
			TEXT("/Game/CompanyGrowth/Table/UI/DT_WidgetClass.DT_WidgetClass"));
		if (!Table || Table->GetRowStruct() != FWidgetDataTable::StaticStruct()
			|| Table->GetOutermost()->IsDirty())
		{
			UE_LOG(LogTemp, Error, TEXT("[CityMapWidget] DT_WidgetClass is missing, incompatible, or dirty."));
			return;
		}
		const TArray<FName> BeforeOrder = Table->GetRowNames();
		TMap<FName, FWidgetDataTable> BeforeRows;
		for (const TPair<FName, uint8*>& Pair : Table->GetRowMap())
		{
			if (!Pair.Value)
			{
				UE_LOG(LogTemp, Error, TEXT("[CityMapWidget] DT_WidgetClass contains a null row."));
				return;
			}
			const FWidgetDataTable& Existing = *reinterpret_cast<const FWidgetDataTable*>(Pair.Value);
			if (Pair.Key != RowName && Existing.WidgetType == EWidgetType::CityMapPanel)
			{
				UE_LOG(LogTemp, Error, TEXT("[CityMapWidget] Another row uses CityMapPanel: %s"), *Pair.Key.ToString());
				return;
			}
			BeforeRows.Add(Pair.Key, Existing);
		}
		FWidgetDataTable Desired;
		Desired.WidgetType = EWidgetType::CityMapPanel;
		Desired.WidgetClass = WidgetClass;
		if (const FWidgetDataTable* Existing = BeforeRows.Find(RowName))
		{
			if (!RowsEqual(*Existing, Desired))
			{
				UE_LOG(LogTemp, Error, TEXT("[CityMapWidget] Existing CityMapPanel row differs; nothing changed."));
				return;
			}
			UE_LOG(LogTemp, Display, TEXT("[CityMapWidget] CityMapPanel already registered; %d rows unchanged."),
				BeforeOrder.Num());
			return;
		}
		UPackage* Package = Table->GetOutermost();
		const FString AssetFile = FPackageName::LongPackageNameToFilename(
			Package->GetName(), FPackageName::GetAssetPackageExtension());
		const FDateTime BackupTime = FDateTime::Now();
		const FString BackupDir = FPaths::ProjectSavedDir() / TEXT("CityMinimap20261026/Backups");
		const FString BackupFile = BackupDir / FString::Printf(TEXT("DT_WidgetClass_%s_%lld.uasset"),
			*BackupTime.ToString(TEXT("%Y%m%d_%H%M%S")), BackupTime.GetTicks());
		if (!IFileManager::Get().FileExists(*AssetFile)
			|| !IFileManager::Get().MakeDirectory(*BackupDir, true)
			|| IFileManager::Get().Copy(*BackupFile, *AssetFile, false, true) != COPY_OK
			|| !FileBytesEqual(BackupFile, AssetFile))
		{
			UE_LOG(LogTemp, Error, TEXT("[CityMapWidget] DT_WidgetClass backup failed; nothing changed."));
			return;
		}
		Table->Modify(false);
		Table->AddRow(RowName, Desired);
		const FWidgetDataTable* Added = Table->FindRow<FWidgetDataTable>(
			RowName, TEXT("CityMap new widget row"), false);
		if (!Added || !RowsEqual(*Added, Desired)
			|| !OriginalRowsPreserved(*Table, BeforeOrder, BeforeRows, RowName, true))
		{
			Table->RemoveRow(RowName);
			const bool bRecovered = OriginalRowsPreserved(*Table, BeforeOrder, BeforeRows, RowName, false);
			if (bRecovered) Package->SetDirtyFlag(false);
			UE_LOG(LogTemp, Error, TEXT("[CityMapWidget] In-memory readback failed; recovered=%d."), bRecovered);
			return;
		}
		Table->MarkPackageDirty();
		FSavePackageArgs SaveArgs;
		SaveArgs.TopLevelFlags = RF_Public | RF_Standalone;
		SaveArgs.Error = GWarn;
		const bool bSaved = UPackage::SavePackage(Package, Table, *AssetFile, SaveArgs);
		const FWidgetDataTable* Saved = Table->FindRow<FWidgetDataTable>(
			RowName, TEXT("CityMap saved widget row"), false);
		if (!bSaved || Package->IsDirty() || !Saved || !RowsEqual(*Saved, Desired)
			|| !OriginalRowsPreserved(*Table, BeforeOrder, BeforeRows, RowName, true))
		{
			Table->RemoveRow(RowName);
			const bool bMemoryRestored = OriginalRowsPreserved(*Table, BeforeOrder, BeforeRows, RowName, false);
			const bool bDiskRestored = IFileManager::Get().Copy(*AssetFile, *BackupFile, true, true) == COPY_OK
				&& FileBytesEqual(AssetFile, BackupFile);
			if (bMemoryRestored && bDiskRestored) Package->SetDirtyFlag(false);
			UE_LOG(LogTemp, Error, TEXT("[CityMapWidget] Save/readback failed; recovered=%d, backup=%s."),
				bMemoryRestored && bDiskRestored, *BackupFile);
			return;
		}
		UE_LOG(LogTemp, Display, TEXT("[CityMapWidget] RegisterWidget PASS: %d -> %d rows; old values/order preserved; backup=%s"),
			BeforeOrder.Num(), Table->GetRowMap().Num(), *BackupFile);
	}

	static FAutoConsoleCommand RegisterCommand(TEXT("CGR.CityMap.RegisterWidget"),
		TEXT("Register only CityMapPanel in DT_WidgetClass without replacing existing rows."),
		FConsoleCommandWithArgsDelegate::CreateStatic(&RegisterWidget));
}

#endif
