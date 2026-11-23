#include "CoreMinimal.h"

#if WITH_EDITOR

#include "AssetRegistry/AssetRegistryModule.h"
#include "Editor.h"
#include "Engine/DataTable.h"
#include "HAL/FileManager.h"
#include "HAL/IConsoleManager.h"
#include "Internationalization/TextNamespaceUtil.h"
#include "Internationalization/TextPackageNamespaceUtil.h"
#include "Misc/FileHelper.h"
#include "Misc/PackageName.h"
#include "Misc/Paths.h"
#include "Table/CityMapPlotRow.h"
#include "UObject/Package.h"
#include "UObject/SavePackage.h"
#include "UObject/StrongObjectPtr.h"

namespace CityMapAuthoring
{
	static constexpr int32 ExpectedPlotCount = 23;
	static const TCHAR* AssetPath = TEXT("/Game/CompanyGrowth/Table/City/DT_CityMapPlot");
	static const TCHAR* AssetName = TEXT("DT_CityMapPlot");

	static bool SameRow(const FCityMapPlotRow& Actual, const FCityMapPlotRow& Expected)
	{
		if (Actual.MapLabel.ToString() != Expected.MapLabel.ToString()
			|| Actual.SortOrder != Expected.SortOrder
			|| Actual.WorldRects.Num() != Expected.WorldRects.Num()) return false;
		const TOptional<FString> ActualNamespace = FTextInspector::GetNamespace(Actual.MapLabel);
		const TOptional<FString> ExpectedNamespace = FTextInspector::GetNamespace(Expected.MapLabel);
		const TOptional<FString> ActualKey = FTextInspector::GetKey(Actual.MapLabel);
		const TOptional<FString> ExpectedKey = FTextInspector::GetKey(Expected.MapLabel);
		if (ActualNamespace.IsSet() != ExpectedNamespace.IsSet()
			|| ActualKey.IsSet() != ExpectedKey.IsSet()) return false;
		if (ActualNamespace.IsSet() && ActualNamespace.GetValue() != ExpectedNamespace.GetValue()) return false;
		if (ActualKey.IsSet() && ActualKey.GetValue() != ExpectedKey.GetValue()) return false;
		for (int32 Index = 0; Index < Actual.WorldRects.Num(); ++Index)
		{
			const FBox2D& A = Actual.WorldRects[Index];
			const FBox2D& B = Expected.WorldRects[Index];
			if (A.bIsValid != B.bIsValid || !A.Min.Equals(B.Min, 0.001)
				|| !A.Max.Equals(B.Max, 0.001)) return false;
		}
		return true;
	}

	static bool SameTable(const UDataTable& Table, const TMap<FName, FCityMapPlotRow>& Expected)
	{
		if (Table.GetRowMap().Num() != Expected.Num()) return false;
		for (const auto& Pair : Expected)
		{
			const FCityMapPlotRow* Actual = Table.FindRow<FCityMapPlotRow>(Pair.Key, TEXT("CityMap readback"), false);
			if (!Actual || !SameRow(*Actual, Pair.Value)) return false;
		}
		return true;
	}

	static void RestoreRows(UDataTable& Table, const TMap<FName, FCityMapPlotRow>& Before)
	{
		Table.EmptyTable();
		for (const auto& Pair : Before) Table.AddRow(Pair.Key, Pair.Value);
		Table.HandleDataTableChanged();
	}

	static bool SameFileBytes(const FString& FirstFile, const FString& SecondFile)
	{
		TArray<uint8> FirstBytes;
		TArray<uint8> SecondBytes;
		return FFileHelper::LoadFileToArray(FirstBytes, *FirstFile)
			&& FFileHelper::LoadFileToArray(SecondBytes, *SecondFile)
			&& FirstBytes == SecondBytes;
	}

	static bool RetireUnsavedTable(UDataTable& Table, UPackage& Package, const FString& AssetFile)
	{
		// This command established that the target file did not exist before creating this table.
		if (IFileManager::Get().FileExists(*AssetFile)
			&& (!IFileManager::Get().Delete(*AssetFile, false, true, true)
				|| IFileManager::Get().FileExists(*AssetFile))) return false;
		const FName RetiredName = MakeUniqueObjectName(GetTransientPackage(), Table.GetClass(), TEXT("RetiredCityMapPlot"));
		Table.ClearFlags(RF_Public | RF_Standalone);
		if (!Table.Rename(*RetiredName.ToString(), GetTransientPackage(),
			REN_DontCreateRedirectors | REN_ForceNoResetLoaders | REN_NonTransactional | REN_DoNotDirty)) return false;
		Table.SetFlags(RF_Transient);
		Package.SetDirtyFlag(false);
		return true;
	}

	static void ImportPlots(const TArray<FString>& Args)
	{
		if (!Args.IsEmpty() || !IsInGameThread() || !GEditor || GEditor->PlayWorld || GEditor->bIsSimulatingInEditor)
		{
			UE_LOG(LogTemp, Error, TEXT("[CityMap] Use CGR.CityMap.ImportPlots in a non-PIE editor."));
			return;
		}
		FString Csv;
		const FString CsvFile = FPaths::ProjectDir() / TEXT("DataImport/DT_CityMapPlot_Import.csv");
		if (!FFileHelper::LoadFileToString(Csv, *CsvFile))
		{
			UE_LOG(LogTemp, Error, TEXT("[CityMap] Missing CSV: %s"), *CsvFile);
			return;
		}
		TStrongObjectPtr<UDataTable> Incoming(NewObject<UDataTable>(GetTransientPackage(), NAME_None, RF_Transient));
		Incoming->RowStruct = FCityMapPlotRow::StaticStruct();
		const TArray<FString> Problems = Incoming->CreateTableFromCSVString(Csv);
		for (const FString& Problem : Problems) UE_LOG(LogTemp, Error, TEXT("[CityMap] CSV: %s"), *Problem);
		if (!Problems.IsEmpty() || Incoming->GetRowMap().Num() != ExpectedPlotCount)
		{
			UE_LOG(LogTemp, Error, TEXT("[CityMap] CSV parse/count failed: %d rows (expected %d)"),
				Incoming->GetRowMap().Num(), ExpectedPlotCount);
			return;
		}
		TMap<FName, FCityMapPlotRow> Expected;
		TSet<int32> SortOrders;
		for (const auto& Pair : Incoming->GetRowMap())
		{
			FCityMapPlotRow Row = *reinterpret_cast<const FCityMapPlotRow*>(Pair.Value);
			if (Pair.Key.IsNone() || Row.MapLabel.IsEmpty() || Row.WorldRects.IsEmpty()
				|| Row.SortOrder < 0 || Row.SortOrder >= ExpectedPlotCount || SortOrders.Contains(Row.SortOrder))
			{
				UE_LOG(LogTemp, Error, TEXT("[CityMap] Invalid row: %s"), *Pair.Key.ToString());
				return;
			}
			for (const FBox2D& Rect : Row.WorldRects)
			{
				if (!Rect.bIsValid || !FMath::IsFinite(Rect.Min.X) || !FMath::IsFinite(Rect.Min.Y)
					|| !FMath::IsFinite(Rect.Max.X) || !FMath::IsFinite(Rect.Max.Y)
					|| Rect.Min.X >= Rect.Max.X || Rect.Min.Y >= Rect.Max.Y)
				{
					UE_LOG(LogTemp, Error, TEXT("[CityMap] Invalid rectangle: %s"), *Pair.Key.ToString());
					return;
				}
			}
			SortOrders.Add(Row.SortOrder);
			Expected.Add(Pair.Key, MoveTemp(Row));
		}
		const FCityMapPlotRow* Surveyed = Expected.Find(TEXT("WPO_02_B"));
		if (!Surveyed || Surveyed->MapLabel.ToString() != TEXT("2-B") || Surveyed->WorldRects.Num() != 1)
		{
			UE_LOG(LogTemp, Error, TEXT("[CityMap] WPO_02_B label/rectangle preflight failed."));
			return;
		}
		UDataTable* Table = LoadObject<UDataTable>(nullptr, *FString::Printf(TEXT("%s.%s"), AssetPath, AssetName));
		const bool bNewTable = Table == nullptr;
		const FString AssetFile = FPackageName::LongPackageNameToFilename(
			AssetPath, FPackageName::GetAssetPackageExtension());
		if (bNewTable && IFileManager::Get().FileExists(*AssetFile))
		{
			UE_LOG(LogTemp, Error, TEXT("[CityMap] Existing asset could not load as a DataTable: %s"), *AssetFile);
			return;
		}
		UPackage* Package = Table ? Table->GetOutermost() : CreatePackage(AssetPath);
		if (!Package) return;
		if (Table && (Table->GetRowStruct() != FCityMapPlotRow::StaticStruct() || Package->IsDirty()))
		{
			UE_LOG(LogTemp, Error, TEXT("[CityMap] Existing table has wrong row struct or unsaved edits."));
			return;
		}
		if (!Table)
		{
			Table = NewObject<UDataTable>(Package, FName(AssetName), RF_Public | RF_Standalone);
			Table->RowStruct = FCityMapPlotRow::StaticStruct();
		}
		if (!Table) return;
		const FString PackageNamespace = TextNamespaceUtil::EnsurePackageNamespace(Package);
		if (PackageNamespace.IsEmpty())
		{
			const bool bRecovered = !bNewTable || RetireUnsavedTable(*Table, *Package, AssetFile);
			UE_LOG(LogTemp, Error, TEXT("[CityMap] Could not establish a package text namespace; recovered=%d."), bRecovered);
			return;
		}
		const FString TextNamespace = TextNamespaceUtil::BuildFullNamespace(
			Table->GetName(), PackageNamespace, true);
		for (auto& Pair : Expected)
		{
			Pair.Value.MapLabel = FText::ChangeKey(TextNamespace,
				Pair.Key.ToString() + TEXT("_MapLabel"), Pair.Value.MapLabel);
		}
		if (SameTable(*Table, Expected))
		{
			UE_LOG(LogTemp, Display, TEXT("[CityMap] ImportPlots PASS unchanged: %d rows, WPO_02_B=2-B/1 rect."), Expected.Num());
			return;
		}

		TMap<FName, FCityMapPlotRow> Before;
		for (const auto& Pair : Table->GetRowMap())
			Before.Add(Pair.Key, *reinterpret_cast<const FCityMapPlotRow*>(Pair.Value));
		FString BackupFile;
		if (!bNewTable)
		{
			const FString BackupDir = FPaths::ProjectSavedDir() / TEXT("CityMinimap20261026/Backups");
			const FDateTime BackupTime = FDateTime::Now();
			BackupFile = BackupDir / FString::Printf(TEXT("DT_CityMapPlot_%s_%lld.uasset"),
				*BackupTime.ToString(TEXT("%Y%m%d_%H%M%S")), BackupTime.GetTicks());
			if (!IFileManager::Get().MakeDirectory(*BackupDir, true)
				|| IFileManager::Get().Copy(*BackupFile, *AssetFile, false, true) != COPY_OK)
			{
				UE_LOG(LogTemp, Error, TEXT("[CityMap] Backup failed; table untouched."));
				return;
			}
		}
		Table->Modify(false);
		RestoreRows(*Table, Expected);
		if (!SameTable(*Table, Expected))
		{
			RestoreRows(*Table, Before);
			const bool bRecovered = bNewTable
				? RetireUnsavedTable(*Table, *Package, AssetFile)
				: SameTable(*Table, Before);
			if (bRecovered && !bNewTable) Package->SetDirtyFlag(false);
			UE_LOG(LogTemp, Error, TEXT("[CityMap] In-memory readback failed; recovered=%d."), bRecovered);
			return;
		}
		Package->MarkPackageDirty();
		IFileManager::Get().MakeDirectory(*FPaths::GetPath(AssetFile), true);
		FSavePackageArgs SaveArgs;
		SaveArgs.TopLevelFlags = RF_Public | RF_Standalone;
		SaveArgs.Error = GWarn;
		const bool bSaved = UPackage::SavePackage(Package, Table, *AssetFile, SaveArgs);
		if (!bSaved || Package->IsDirty() || !SameTable(*Table, Expected))
		{
			RestoreRows(*Table, Before);
			bool bRecovered = SameTable(*Table, Before);
			if (bNewTable)
			{
				bRecovered &= RetireUnsavedTable(*Table, *Package, AssetFile);
			}
			else
			{
				bRecovered &= IFileManager::Get().Copy(*AssetFile, *BackupFile, true, true) == COPY_OK
					&& SameFileBytes(AssetFile, BackupFile);
				if (bRecovered) Package->SetDirtyFlag(false);
			}
			UE_LOG(LogTemp, Error, TEXT("[CityMap] Save/readback failed; recovered=%d, backup=%s. Retry only if recovered."),
				bRecovered, *BackupFile);
			return;
		}
		if (bNewTable) FAssetRegistryModule::AssetCreated(Table);
		const FCityMapPlotRow* Readback = Table->FindRow<FCityMapPlotRow>(TEXT("WPO_02_B"), TEXT("CityMap final readback"), false);
		UE_LOG(LogTemp, Display, TEXT("[CityMap] ImportPlots PASS: created=%d, rows=%d, WPO_02_B=%s/%d rect, file=%s"),
			bNewTable, Table->GetRowMap().Num(), Readback ? *Readback->MapLabel.ToString() : TEXT("missing"),
			Readback ? Readback->WorldRects.Num() : 0, *AssetFile);
	}

	static FAutoConsoleCommand ImportCommand(TEXT("CGR.CityMap.ImportPlots"),
		TEXT("Import validated DT_CityMapPlot CSV without replacing a rooted DataTable."),
		FConsoleCommandWithArgsDelegate::CreateStatic(&ImportPlots));
}

#endif
