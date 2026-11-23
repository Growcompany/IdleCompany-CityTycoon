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
#include "Table/CountryInfoTable.h"
#include "Table/CountryDemandTable.h"
#include "Table/CountryMarketRoleTable.h"
#include "UI/Panel/CountryDrawerModel.h"
#include "UObject/Package.h"
#include "UObject/SavePackage.h"

namespace CountryRoleAuthoring
{
	enum class EFields : uint8
	{
		Roles,
		Anchors,
		Labels,
		MineResources,
		FactorySpecialty
	};

	static FText TargetText(const FText& Source, const FString& TextNamespace, FName RowName, const TCHAR* Field)
	{
		return Source.IsEmpty() ? FText::GetEmpty()
			: FText::ChangeKey(TextNamespace, RowName.ToString() + TEXT("_") + Field, Source);
	}

	static bool SameText(const FText& Current, const FText& Expected)
	{
		if (Current.ToString() != Expected.ToString()) return false;
		if (Expected.IsEmpty()) return Current.IsEmpty();
		const TOptional<FString> CurrentNamespace = FTextInspector::GetNamespace(Current);
		const TOptional<FString> CurrentKey = FTextInspector::GetKey(Current);
		const TOptional<FString> ExpectedNamespace = FTextInspector::GetNamespace(Expected);
		const TOptional<FString> ExpectedKey = FTextInspector::GetKey(Expected);
		return CurrentNamespace.IsSet() && ExpectedNamespace.IsSet()
			&& CurrentNamespace.GetValue() == ExpectedNamespace.GetValue()
			&& CurrentKey.IsSet() && ExpectedKey.IsSet() && CurrentKey.GetValue() == ExpectedKey.GetValue();
	}

	static void Sync(const TArray<FString>& Args, EFields Fields)
	{
		const TCHAR* Mode = Fields == EFields::Labels ? TEXT("label") : Fields == EFields::Anchors ? TEXT("anchor")
			: Fields == EFields::MineResources ? TEXT("mine resource")
			: Fields == EFields::FactorySpecialty ? TEXT("factory specialty") : TEXT("role");
		const TCHAR* CommandName = Fields == EFields::Labels ? TEXT("SyncCountryLabels")
			: Fields == EFields::Anchors ? TEXT("SyncCountryAnchors")
			: Fields == EFields::MineResources ? TEXT("SyncCountryMineResources")
			: Fields == EFields::FactorySpecialty ? TEXT("SyncFactorySpecialties") : TEXT("SyncCountryRoles");
		if (Args.Num() < 2 || (Args[0] != TEXT("check") && Args[0] != TEXT("apply")) || !GEditor || GEditor->PlayWorld)
		{
			UE_LOG(LogTemp, Error, TEXT("[CountryRoles] Usage: CGR.Overseas.%s check|apply <row names>; editor, PIE stopped"), CommandName);
			return;
		}
		UDataTable* Table = LoadObject<UDataTable>(nullptr, TEXT("/Game/CompanyGrowth/Table/WorldMap/DT_CountryInfo.DT_CountryInfo"));
		if (!Table || Table->GetRowStruct() != FCountryInfoTable::StaticStruct() || Table->GetOutermost()->IsDirty())
		{
			UE_LOG(LogTemp, Error, TEXT("[CountryRoles] Country table missing, wrong struct, or has unsaved edits"));
			return;
		}
		FString Csv;
		if (!FFileHelper::LoadFileToString(Csv, *(FPaths::ProjectDir() / TEXT("DataImport/DT_CountryInfo_Import.csv"))))
		{
			UE_LOG(LogTemp, Error, TEXT("[CountryRoles] Country CSV could not be read; table untouched"));
			return;
		}
		UDataTable* Incoming = NewObject<UDataTable>(GetTransientPackage(), NAME_None, RF_Transient);
		Incoming->RowStruct = FCountryInfoTable::StaticStruct();
		const TArray<FString> Problems = Incoming->CreateTableFromCSVString(Csv);
		if (!Problems.IsEmpty())
		{
			for (const FString& Problem : Problems)
			{
				UE_LOG(LogTemp, Error, TEXT("[CountryRoles] CSV: %s"), *Problem);
			}
			return;
		}
		TMap<FName, FCountryInfoTable> Before;
		for (const auto& Pair : Table->GetRowMap()) Before.Add(Pair.Key, *reinterpret_cast<const FCountryInfoTable*>(Pair.Value));
		TMap<FName, FCountryInfoTable> Expected = Before;
		TSet<FName> SelectedRows;
		const FString TextNamespace = TextNamespaceUtil::BuildFullNamespace(
			Table->GetName(), TextNamespaceUtil::GetPackageNamespace(Table), true);
		bool bSelectedTextMatches = true;
		for (int32 Index = 1; Index < Args.Num(); ++Index)
		{
			const FName RowName(*Args[Index]);
			if (SelectedRows.Contains(RowName))
			{
				UE_LOG(LogTemp, Error, TEXT("[CountryRoles] Duplicate selected row %s"), *Args[Index]);
				return;
			}
			SelectedRows.Add(RowName);
			FCountryInfoTable* Target = Expected.Find(RowName);
			const FCountryInfoTable* SourceRow = Incoming->FindRow<FCountryInfoTable>(RowName, TEXT("CountryRoles"), false);
			if (!Target || !SourceRow || Target->CountryType != SourceRow->CountryType)
			{
				UE_LOG(LogTemp, Error, TEXT("[CountryRoles] Missing or mismatched row %s"), *Args[Index]);
				return;
			}
			if (Fields == EFields::Labels)
			{
				if (!FMath::IsFinite(SourceRow->LabelOffset.X) || !FMath::IsFinite(SourceRow->LabelOffset.Y))
				{
					UE_LOG(LogTemp, Error, TEXT("[CountryRoles] Invalid label offset %s"), *Args[Index]);
					return;
				}
				switch (SourceRow->LabelSide)
				{
				case EMedallionAnchor::Bottom:
				case EMedallionAnchor::Top:
				case EMedallionAnchor::Left:
				case EMedallionAnchor::Right:
					Target->LabelSide = SourceRow->LabelSide;
					Target->LabelOffset = SourceRow->LabelOffset;
					break;
				default:
					UE_LOG(LogTemp, Error, TEXT("[CountryRoles] Invalid label side %s"), *Args[Index]);
					return;
				}
			}
			else if (Fields == EFields::Anchors)
			{
				if (!FMath::IsFinite(SourceRow->MapAnchor.X) || !FMath::IsFinite(SourceRow->MapAnchor.Y)
					|| SourceRow->MapAnchor.X < 0.0 || SourceRow->MapAnchor.X > 1.0
					|| SourceRow->MapAnchor.Y < 0.0 || SourceRow->MapAnchor.Y > 1.0)
				{
					UE_LOG(LogTemp, Error, TEXT("[CountryRoles] Invalid map anchor %s"), *Args[Index]);
					return;
				}
				Target->MapAnchor = SourceRow->MapAnchor;
				const FVector2D MarkerAnchor = SourceRow->MapAnchor + SourceRow->MapMarkerOffset;
				if (!FMath::IsFinite(MarkerAnchor.X) || !FMath::IsFinite(MarkerAnchor.Y)
					|| MarkerAnchor.X < 0.0 || MarkerAnchor.X > 1.0 || MarkerAnchor.Y < 0.0 || MarkerAnchor.Y > 1.0)
				{
					UE_LOG(LogTemp, Error, TEXT("[CountryRoles] Invalid map marker %s"), *Args[Index]);
					return;
				}
				Target->MapMarkerOffset = SourceRow->MapMarkerOffset;
			}
			else if (Fields == EFields::MineResources || Fields == EFields::FactorySpecialty)
			{
				if (Fields == EFields::FactorySpecialty && (!Target->bSupportsFactory
					|| !FMath::IsFinite(SourceRow->FactorySpecialtySpeedMultiplier)
					|| SourceRow->FactorySpecialtySpeedMultiplier < 1.0f))
				{
					UE_LOG(LogTemp, Error, TEXT("[CountryRoles] Invalid factory specialty %s"), *Args[Index]);
					return;
				}
				const FText SpecialtyName = TargetText(SourceRow->SpecialtyName, TextNamespace, RowName, TEXT("SpecialtyName"));
				const FText FactoryDescription = TargetText(SourceRow->FactoryDescription, TextNamespace, RowName, TEXT("FactoryDescription"));
				bSelectedTextMatches &= SameText(Target->SpecialtyName, SpecialtyName)
					&& SameText(Target->FactoryDescription, FactoryDescription);
				if (Fields == EFields::MineResources) Target->MinableResources = SourceRow->MinableResources;
				else Target->FactorySpecialtySpeedMultiplier = SourceRow->FactorySpecialtySpeedMultiplier;
				Target->SpecialtyName = SpecialtyName;
				Target->FactoryDescription = FactoryDescription;
			}
			else
			{
				Target->bSupportsFactory = SourceRow->bSupportsFactory;
				Target->bSupportsMine = SourceRow->bSupportsMine;
				Target->bIsTradeHub = SourceRow->bIsTradeHub;
				Target->SupportedIndustries = SourceRow->SupportedIndustries;
				Target->MinableResources = SourceRow->MinableResources;
				Target->RepresentativeIndustry = SourceRow->RepresentativeIndustry;
			}
		}
		bool bAlreadyMatches = true;
		for (const auto& Pair : Expected)
		{
			const FCountryInfoTable& Row = Pair.Value;
			if (Fields != EFields::Labels && (CountryDrawer::FacilitiesOf(Row).Num() != 1
				|| (!Row.bSupportsMine && !Row.MinableResources.IsEmpty())
				|| (!Row.bSupportsFactory && (!Row.SupportedIndustries.IsEmpty() || Row.RepresentativeIndustry != ECompanyType::None))))
			{
				UE_LOG(LogTemp, Error, TEXT("[CountryRoles] Invalid single role %s"), *Pair.Key.ToString());
				return;
			}
			bAlreadyMatches &= FCountryInfoTable::StaticStruct()->CompareScriptStruct(&Before[Pair.Key], &Row, 0);
		}
		bAlreadyMatches &= bSelectedTextMatches;
		if (Args[0] == TEXT("check"))
		{
			if (bAlreadyMatches)
			{
				UE_LOG(LogTemp, Display, TEXT("[CountryRoles] CHECK PASS: %d %scountries; selected CSV %s fields match"), Expected.Num(), Fields == EFields::Labels || Fields == EFields::MineResources ? TEXT("") : TEXT("single-role "), Mode);
			}
			else
			{
				UE_LOG(LogTemp, Error, TEXT("[CountryRoles] CHECK FAIL: selected CSV %s fields differ"), Mode);
			}
			return;
		}
		if (bAlreadyMatches)
		{
			UE_LOG(LogTemp, Display, TEXT("[CountryRoles] APPLY PASS: already matches; no save"));
			return;
		}
		UPackage* Package = Table->GetOutermost();
		const FString Filename = FPackageName::LongPackageNameToFilename(Package->GetName(), FPackageName::GetAssetPackageExtension());
		const FString Directory = FPaths::ProjectSavedDir() / (Fields == EFields::Labels ? TEXT("OverseasDiorama/MapLabels")
			: Fields == EFields::Anchors ? TEXT("OverseasDiorama/MapAnchors")
			: Fields == EFields::FactorySpecialty ? TEXT("FactorySpecialization/Countries")
			: Fields == EFields::MineResources ? TEXT("OverseasDiorama/MineResources") : TEXT("OverseasDiorama/SingleRole"))
			/ FDateTime::Now().ToString(TEXT("%Y%m%d_%H%M%S"));
		if (!IFileManager::Get().MakeDirectory(*Directory, true)
			|| IFileManager::Get().Copy(*(Directory / TEXT("DT_CountryInfo.uasset")), *Filename) != COPY_OK
			|| !FFileHelper::SaveStringToFile(Table->GetTableAsJSON(), *(Directory / TEXT("before.json"))))
		{
			UE_LOG(LogTemp, Error, TEXT("[CountryRoles] Backup failed; table untouched"));
			return;
		}
		// 에디터의 구조체 비교는 FText 를 표시 글자로만 비교해 키만 바뀐 선택 행을 같다고 본다 ― 선택 행은 항상 덮는다
		for (const auto& Pair : Expected)
		{
			if (SelectedRows.Contains(Pair.Key)
				|| !FCountryInfoTable::StaticStruct()->CompareScriptStruct(&Before[Pair.Key], &Pair.Value, 0))
			{
				Table->AddRow(Pair.Key, Pair.Value);
			}
		}
		bool bExact = Table->GetRowMap().Num() == Expected.Num();
		for (const auto& Pair : Expected)
		{
			const FCountryInfoTable* Actual = Table->FindRow<FCountryInfoTable>(Pair.Key, TEXT("CountryRoles"), false);
			bExact &= Actual && FCountryInfoTable::StaticStruct()->CompareScriptStruct(Actual, &Pair.Value, 0);
			if ((Fields == EFields::MineResources || Fields == EFields::FactorySpecialty) && SelectedRows.Contains(Pair.Key) && Actual)
			{
				bExact &= SameText(Actual->SpecialtyName, Pair.Value.SpecialtyName)
					&& SameText(Actual->FactoryDescription, Pair.Value.FactoryDescription);
			}
		}
		FSavePackageArgs SaveArgs;
		SaveArgs.TopLevelFlags = RF_Public | RF_Standalone;
		SaveArgs.Error = GWarn;
		Package->MarkPackageDirty();
		if (!bExact || !UPackage::SavePackage(Package, Table, *Filename, SaveArgs))
		{
			for (const auto& Pair : Before) Table->AddRow(Pair.Key, Pair.Value);
			Package->SetDirtyFlag(false);
			UE_LOG(LogTemp, Error, TEXT("[CountryRoles] Verification/save failed; memory restored; backup %s"), *Directory);
			return;
		}
		const bool bReportSaved = FFileHelper::SaveStringToFile(Table->GetTableAsJSON(), *(Directory / TEXT("after.json")));
		if (!bReportSaved)
		{
			UE_LOG(LogTemp, Error, TEXT("[CountryRoles] Table saved but after.json write failed"));
		}
		else
		{
			UE_LOG(LogTemp, Display, TEXT("[CountryRoles] APPLY PASS: %d countries, only requested %s fields merged; other fields preserved; %s"), Expected.Num(), Mode, *Directory);
		}
	}

	static FAutoConsoleCommand Command(TEXT("CGR.Overseas.SyncCountryRoles"),
		TEXT("Merge selected countries' role fields from DT_CountryInfo_Import.csv: check|apply <row names>."),
		FConsoleCommandWithArgsDelegate::CreateStatic(&Sync, EFields::Roles));

	static FAutoConsoleCommand AnchorCommand(TEXT("CGR.Overseas.SyncCountryAnchors"),
		TEXT("Merge selected countries' MapAnchor and MapMarkerOffset from DT_CountryInfo_Import.csv: check|apply <row names>."),
		FConsoleCommandWithArgsDelegate::CreateStatic(&Sync, EFields::Anchors));

	static FAutoConsoleCommand LabelCommand(TEXT("CGR.Overseas.SyncCountryLabels"),
		TEXT("Merge selected countries' LabelSide and LabelOffset from DT_CountryInfo_Import.csv: check|apply <row names>."),
		FConsoleCommandWithArgsDelegate::CreateStatic(&Sync, EFields::Labels));

	static FAutoConsoleCommand MineResourcesCommand(TEXT("CGR.Overseas.SyncCountryMineResources"),
		TEXT("Merge selected countries' MinableResources, SpecialtyName, and FactoryDescription from DT_CountryInfo_Import.csv: check|apply <row names>."),
		FConsoleCommandWithArgsDelegate::CreateStatic(&Sync, EFields::MineResources));

	static FAutoConsoleCommand FactorySpecialtyCommand(TEXT("CGR.Overseas.SyncFactorySpecialties"),
		TEXT("Merge selected factory specialty names, descriptions and speed multipliers from CSV: check|apply <row names>."),
		FConsoleCommandWithArgsDelegate::CreateStatic(&Sync, EFields::FactorySpecialty));

	template <typename RowType>
	static bool RetireCountryRows(const TCHAR* AssetName, const TCHAR* AssetPath, int32 RemainingCount,
		int32 RetiredCount, const FString& CountryName, bool bApply, bool bPreflight, const FString& BackupDirectory)
	{
		UDataTable* Table = LoadObject<UDataTable>(nullptr, AssetPath);
		if (!Table || Table->GetRowStruct() != RowType::StaticStruct() || Table->GetOutermost()->IsDirty())
		{
			UE_LOG(LogTemp, Error, TEXT("[RetireCountry] Missing, wrong, or dirty table %s"), AssetName);
			return false;
		}
		FString Csv;
		const FString CsvPath = FPaths::ProjectDir() / TEXT("DataImport") / (FString(AssetName) + TEXT("_Import.csv"));
		if (!FFileHelper::LoadFileToString(Csv, *CsvPath))
		{
			UE_LOG(LogTemp, Error, TEXT("[RetireCountry] Cannot read %s"), *CsvPath);
			return false;
		}
		UDataTable* Incoming = NewObject<UDataTable>(GetTransientPackage(), NAME_None, RF_Transient);
		Incoming->RowStruct = RowType::StaticStruct();
		const TArray<FString> Problems = Incoming->CreateTableFromCSVString(Csv);
		if (!Problems.IsEmpty())
		{
			for (const FString& Problem : Problems) UE_LOG(LogTemp, Error, TEXT("[RetireCountry] %s CSV: %s"), AssetName, *Problem);
			return false;
		}

		TMap<FName, RowType> Before;
		TArray<FName> RemovedRows;
		const FString RowPrefix = CountryName + TEXT("_");
		for (const auto& Pair : Table->GetRowMap())
		{
			Before.Add(Pair.Key, *reinterpret_cast<const RowType*>(Pair.Value));
			const FString RowName = Pair.Key.ToString();
			if (RowName == CountryName || RowName.StartsWith(RowPrefix)) RemovedRows.Add(Pair.Key);
		}
		const bool bAlreadyRetired = RemovedRows.IsEmpty();
		if (Incoming->GetRowMap().Num() != RemainingCount
			|| Before.Num() != RemainingCount + (bAlreadyRetired ? 0 : RetiredCount)
			|| (!bAlreadyRetired && RemovedRows.Num() != RetiredCount))
		{
			UE_LOG(LogTemp, Error, TEXT("[RetireCountry] Unexpected row count in %s (asset=%d CSV=%d retired=%d)"),
				AssetName, Before.Num(), Incoming->GetRowMap().Num(), RemovedRows.Num());
			return false;
		}
		for (const auto& Pair : Before)
		{
			if (RemovedRows.Contains(Pair.Key))
			{
				if (Incoming->GetRowMap().Contains(Pair.Key))
				{
					UE_LOG(LogTemp, Error, TEXT("[RetireCountry] CSV still contains %s.%s"), AssetName, *Pair.Key.ToString());
					return false;
				}
			}
			else if (!Incoming->GetRowMap().Contains(Pair.Key))
			{
				UE_LOG(LogTemp, Error, TEXT("[RetireCountry] CSV lost a retained row %s.%s"), AssetName, *Pair.Key.ToString());
				return false;
			}
		}
		if (Incoming->GetRowMap().Contains(FName(*CountryName)))
		{
			UE_LOG(LogTemp, Error, TEXT("[RetireCountry] CSV still contains %s in %s"), *CountryName, AssetName);
			return false;
		}
		for (const auto& Pair : Incoming->GetRowMap())
		{
			if (Pair.Key.ToString().StartsWith(RowPrefix))
			{
				UE_LOG(LogTemp, Error, TEXT("[RetireCountry] CSV still contains %s.%s"), AssetName, *Pair.Key.ToString());
				return false;
			}
		}
		if (bPreflight) return true;
		if (!bApply || bAlreadyRetired)
		{
			if (bAlreadyRetired)
			{
				UE_LOG(LogTemp, Display, TEXT("[RetireCountry] %s PASS: %s"), bApply ? TEXT("APPLY") : TEXT("CHECK"), AssetName);
			}
			else
			{
				UE_LOG(LogTemp, Error, TEXT("[RetireCountry] CHECK FAIL: %s still has %d retired rows"), AssetName, RemovedRows.Num());
			}
			return bAlreadyRetired;
		}

		UPackage* Package = Table->GetOutermost();
		const FString Filename = FPackageName::LongPackageNameToFilename(
			Package->GetName(), FPackageName::GetAssetPackageExtension());
		const FString BackupFilename = BackupDirectory / (FString(AssetName) + TEXT(".uasset"));
		if (!IFileManager::Get().MakeDirectory(*BackupDirectory, true)
			|| IFileManager::Get().Copy(*BackupFilename, *Filename) != COPY_OK
			|| !FFileHelper::SaveStringToFile(Table->GetTableAsJSON(), *(BackupDirectory / (FString(AssetName) + TEXT("_before.json")))))
		{
			UE_LOG(LogTemp, Error, TEXT("[RetireCountry] Backup failed for %s; table untouched"), AssetName);
			return false;
		}
		for (const FName RowName : RemovedRows) Table->RemoveRow(RowName);
		bool bExact = Table->GetRowMap().Num() == RemainingCount;
		for (const auto& Pair : Before)
		{
			const RowType* Actual = Table->FindRow<RowType>(Pair.Key, TEXT("RetireCountryReadback"), false);
			bExact &= RemovedRows.Contains(Pair.Key) ? Actual == nullptr
				: Actual && RowType::StaticStruct()->CompareScriptStruct(Actual, &Pair.Value, 0);
		}
		Table->HandleDataTableChanged();
		Package->MarkPackageDirty();
		FSavePackageArgs SaveArgs;
		SaveArgs.TopLevelFlags = RF_Public | RF_Standalone;
		SaveArgs.Error = GWarn;
		if (!bExact || !UPackage::SavePackage(Package, Table, *Filename, SaveArgs))
		{
			for (const FName RowName : RemovedRows) Table->AddRow(RowName, Before[RowName]);
			Table->HandleDataTableChanged();
			Package->SetDirtyFlag(false);
			UE_LOG(LogTemp, Error, TEXT("[RetireCountry] Verification/save failed for %s; memory restored; backup %s"), AssetName, *BackupFilename);
			return false;
		}
		UE_LOG(LogTemp, Display, TEXT("[RetireCountry] APPLY PASS: %s removed %d rows, retained %d; backup %s"),
			AssetName, RemovedRows.Num(), RemainingCount, *BackupFilename);
		return true;
	}

	static void RetireCountry(const TArray<FString>& Args)
	{
		if (Args.Num() != 2 || (Args[0] != TEXT("check") && Args[0] != TEXT("apply"))
			|| Args[1] != TEXT("Singapore") || !GEditor || GEditor->PlayWorld)
		{
			UE_LOG(LogTemp, Error, TEXT("[RetireCountry] Usage: CGR.Overseas.RetireCountry check|apply Singapore; editor, PIE stopped"));
			return;
		}
		const bool bApply = Args[0] == TEXT("apply");
		const FString BackupDirectory = FPaths::ProjectSavedDir() / TEXT("OverseasDiorama/RetiredCountry")
			/ FDateTime::Now().ToString(TEXT("%Y%m%d_%H%M%S"));
		const auto Info = [bApply, &BackupDirectory](bool bPreflight)
		{
			return RetireCountryRows<FCountryInfoTable>(TEXT("DT_CountryInfo"),
				TEXT("/Game/CompanyGrowth/Table/WorldMap/DT_CountryInfo.DT_CountryInfo"),
				10, 1, TEXT("Singapore"), bApply, bPreflight, BackupDirectory);
		};
		const auto Demand = [bApply, &BackupDirectory](bool bPreflight)
		{
			return RetireCountryRows<FCountryDemandTable>(TEXT("DT_CountryDemand"),
				TEXT("/Game/CompanyGrowth/Table/WorldMap/DT_CountryDemand.DT_CountryDemand"),
				30, 3, TEXT("Singapore"), bApply, bPreflight, BackupDirectory);
		};
		const auto MarketRole = [bApply, &BackupDirectory](bool bPreflight)
		{
			return RetireCountryRows<FCountryMarketRoleTable>(TEXT("DT_CountryMarketRole"),
				TEXT("/Game/CompanyGrowth/Table/WorldMap/DT_CountryMarketRole.DT_CountryMarketRole"),
				30, 3, TEXT("Singapore"), bApply, bPreflight, BackupDirectory);
		};
		if (!Info(true) || !Demand(true) || !MarketRole(true))
		{
			UE_LOG(LogTemp, Error, TEXT("[RetireCountry] Preflight failed; no tables changed"));
			return;
		}
		const bool bInfoOk = Info(false);
		const bool bDemandOk = Demand(false);
		const bool bRoleOk = MarketRole(false);
		if (bInfoOk && bDemandOk && bRoleOk)
		{
			UE_LOG(LogTemp, Display, TEXT("[RetireCountry] %s PASS"), bApply ? TEXT("APPLY") : TEXT("CHECK"));
		}
		else
		{
			UE_LOG(LogTemp, Error, TEXT("[RetireCountry] %s FAIL"), bApply ? TEXT("APPLY") : TEXT("CHECK"));
		}
	}

	static FAutoConsoleCommand RetireCountryCommand(TEXT("CGR.Overseas.RetireCountry"),
		TEXT("Retire a removed country's rows from the three existing world-map DataTables: check|apply Singapore."),
		FConsoleCommandWithArgsDelegate::CreateStatic(&RetireCountry));
}

#endif
