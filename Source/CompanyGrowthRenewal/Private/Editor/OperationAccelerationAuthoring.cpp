#include "CoreMinimal.h"

#if WITH_EDITOR

#include "Blueprint/UserWidget.h"
#include "Editor.h"
#include "Engine/DataTable.h"
#include "HAL/FileManager.h"
#include "HAL/IConsoleManager.h"
#include "Internationalization/TextNamespaceUtil.h"
#include "Internationalization/TextPackageNamespaceUtil.h"
#include "Misc/FileHelper.h"
#include "Misc/PackageName.h"
#include "Misc/Paths.h"
#include "UI/Panel/OperationAccelerationWidget.h"
#include "Table/AccelerationTicketTable.h"
#include "AssetRegistry/AssetRegistryModule.h"
#include "Table/WidgetDataTable.h"
#include "UObject/Package.h"
#include "UObject/SavePackage.h"
#include "UObject/SoftObjectPtr.h"
#include "UObject/StrongObjectPtr.h"

namespace CGROperationAccelerationAuthoring
{
	static bool RowsEqual(const FWidgetDataTable& A, const FWidgetDataTable& B)
	{
		return static_cast<uint8>(A.WidgetType) == static_cast<uint8>(B.WidgetType)
			&& FWidgetDataTable::StaticStruct()->CompareScriptStruct(&A, &B, 0);
	}

	static void RegisterWidget(const TArray<FString>& Arguments)
	{
		if (!Arguments.IsEmpty() || !IsInGameThread() || !GEditor || GEditor->PlayWorld || GEditor->bIsSimulatingInEditor)
		{
			UE_LOG(LogTemp, Error, TEXT("[OperationAcceleration] Use CGR.OperationAcceleration.RegisterWidget in the editor with PIE stopped."));
			return;
		}

		const FName RowName(TEXT("OperationAcceleration"));
		if (StaticEnum<EWidgetType>()->GetNameStringByValue(static_cast<int64>(EWidgetType::OperationAcceleration)) != RowName.ToString())
		{
			UE_LOG(LogTemp, Error, TEXT("[OperationAcceleration] OperationAcceleration enum is unavailable."));
			return;
		}
		UClass* WidgetClass = TSoftClassPtr<UUserWidget>(FSoftObjectPath(
			TEXT("/Game/CompanyGrowth/UI/Panels/OfficeMap/UI_OperationAcceleration.UI_OperationAcceleration_C"))).LoadSynchronous();
		if (!WidgetClass || !WidgetClass->IsChildOf(UOperationAccelerationWidget::StaticClass()) || WidgetClass->HasAnyClassFlags(CLASS_Abstract))
		{
			UE_LOG(LogTemp, Error, TEXT("[OperationAcceleration] OperationAcceleration widget class is missing or incompatible."));
			return;
		}

		TStrongObjectPtr<UDataTable> Table(TSoftObjectPtr<UDataTable>(FSoftObjectPath(
			TEXT("/Game/CompanyGrowth/Table/UI/DT_WidgetClass.DT_WidgetClass"))).LoadSynchronous());
		if (!Table.IsValid() || Table->GetRowStruct() != FWidgetDataTable::StaticStruct() || Table->GetOutermost()->IsDirty())
		{
			UE_LOG(LogTemp, Error, TEXT("[OperationAcceleration] DT_WidgetClass is unavailable, incompatible, or already dirty."));
			return;
		}

		TMap<FName, FWidgetDataTable> BeforeRows;
		for (const TPair<FName, uint8*>& Pair : Table->GetRowMap())
		{
			if (!Pair.Value)
			{
				UE_LOG(LogTemp, Error, TEXT("[OperationAcceleration] DT_WidgetClass contains a null row."));
				return;
			}
			const FWidgetDataTable& Existing = *reinterpret_cast<const FWidgetDataTable*>(Pair.Value);
			if (Pair.Key != RowName && Existing.WidgetType == EWidgetType::OperationAcceleration)
			{
				UE_LOG(LogTemp, Error, TEXT("[OperationAcceleration] Another row already uses OperationAcceleration: %s"), *Pair.Key.ToString());
				return;
			}
			BeforeRows.Add(Pair.Key, Existing);
		}

		FWidgetDataTable Desired;
		Desired.WidgetType = EWidgetType::OperationAcceleration;
		Desired.WidgetClass = WidgetClass;
		if (const FWidgetDataTable* Existing = BeforeRows.Find(RowName))
		{
			if (!RowsEqual(*Existing, Desired))
			{
				UE_LOG(LogTemp, Error, TEXT("[OperationAcceleration] OperationAcceleration row has a different registration."));
				return;
			}
			UE_LOG(LogTemp, Display, TEXT("[OperationAcceleration] OperationAcceleration is already registered."));
			return;
		}

		Table->Modify(false);
		Table->AddRow(RowName, Desired);
		bool bPreserved = Table->GetRowMap().Num() == BeforeRows.Num() + 1;
		for (const TPair<FName, FWidgetDataTable>& Pair : BeforeRows)
		{
			const FWidgetDataTable* Current = Table->FindRow<FWidgetDataTable>(Pair.Key, TEXT("OperationAcceleration unchanged rows"), false);
			bPreserved &= Current && RowsEqual(Pair.Value, *Current);
		}
		const FWidgetDataTable* Added = Table->FindRow<FWidgetDataTable>(RowName, TEXT("OperationAcceleration target row"), false);
		bPreserved &= Added && RowsEqual(Desired, *Added);
		if (!bPreserved)
		{
			Table->RemoveRow(RowName);
			Table->GetOutermost()->SetDirtyFlag(false);
			UE_LOG(LogTemp, Error, TEXT("[OperationAcceleration] Native row verification failed; no package saved."));
			return;
		}

		UPackage* Package = Table->GetOutermost();
		Table->MarkPackageDirty();
		const FString Filename = FPackageName::LongPackageNameToFilename(Package->GetName(), FPackageName::GetAssetPackageExtension());
		FSavePackageArgs SaveArgs;
		SaveArgs.TopLevelFlags = RF_Public | RF_Standalone;
		SaveArgs.SaveFlags = SAVE_NoError;
		if (!UPackage::SavePackage(Package, Table.Get(), *Filename, SaveArgs))
		{
			Table->RemoveRow(RowName);
			Package->SetDirtyFlag(false);
			UE_LOG(LogTemp, Error, TEXT("[OperationAcceleration] DT_WidgetClass save failed."));
			return;
		}
		UE_LOG(LogTemp, Display, TEXT("[OperationAcceleration] Registered OperationAcceleration; %d unrelated rows preserved."), BeforeRows.Num());
	}

	static void ImportTicket(const TArray<FString>& Arguments)
	{
		if (!Arguments.IsEmpty() || !GEditor || GEditor->PlayWorld || GEditor->bIsSimulatingInEditor)
		{
			UE_LOG(LogTemp, Error, TEXT("[OperationAcceleration] Use CGR.OperationAcceleration.ImportTicket in the editor with PIE stopped."));
			return;
		}
		FString Csv;
		if (!FFileHelper::LoadFileToString(Csv, *(FPaths::ProjectDir() / TEXT("DataImport/DT_AccelerationTicket_Import.csv"))))
		{
			UE_LOG(LogTemp, Error, TEXT("[OperationAcceleration] DT_AccelerationTicket_Import.csv could not be read."));
			return;
		}
		TStrongObjectPtr<UDataTable> Incoming(NewObject<UDataTable>(GetTransientPackage()));
		Incoming->RowStruct = FAccelerationTicketTable::StaticStruct();
		const TArray<FString> Problems = Incoming->CreateTableFromCSVString(Csv);
		const FAccelerationTicketTable* Row = Incoming->FindRow<FAccelerationTicketTable>(TEXT("Minute"), TEXT("Ticket import"), false);
		if (!Problems.IsEmpty() || Incoming->GetRowMap().Num() != 1 || !Row || Row->DisplayName.IsEmpty() ||
			!FMath::IsFinite(Row->SecondsPerTicket) || Row->SecondsPerTicket <= 0.0 || !Row->Icon.LoadSynchronous())
		{
			UE_LOG(LogTemp, Error, TEXT("[OperationAcceleration] Ticket CSV is invalid"));
			return;
		}
		const FString PackageName(TEXT("/Game/CompanyGrowth/Table/Production/DT_AccelerationTicket"));
		UDataTable* Table = LoadObject<UDataTable>(nullptr, *(PackageName + TEXT(".DT_AccelerationTicket")));
		if (Table && (Table->GetRowStruct() != FAccelerationTicketTable::StaticStruct() || Table->GetOutermost()->IsDirty()))
		{
			UE_LOG(LogTemp, Error, TEXT("[OperationAcceleration] DT_AccelerationTicket has the wrong row struct or unsaved edits; untouched."));
			return;
		}
		if (!Table)
		{
			UPackage* Package = CreatePackage(*PackageName);
			Table = NewObject<UDataTable>(Package, TEXT("DT_AccelerationTicket"), RF_Public | RF_Standalone);
			Table->RowStruct = FAccelerationTicketTable::StaticStruct();
			FAssetRegistryModule::AssetCreated(Table);
		}
		Table->Modify();
		Table->EmptyTable();
		Table->AddRow(TEXT("Minute"), *Row);
		Table->MarkPackageDirty();
		const FString Filename = FPackageName::LongPackageNameToFilename(PackageName, FPackageName::GetAssetPackageExtension());
		FSavePackageArgs Args;
		Args.TopLevelFlags = RF_Public | RF_Standalone;
		Args.SaveFlags = SAVE_NoError;
		const bool bSaved = UPackage::SavePackage(Table->GetOutermost(), Table, *Filename, Args);
		if (!bSaved)
		{
			UE_LOG(LogTemp, Error, TEXT("[OperationAcceleration] Ticket table save failed; imported row stays unsaved in memory: %s"), *Filename);
			return;
		}
		UE_LOG(LogTemp, Display, TEXT("[OperationAcceleration] Ticket table saved=%d"), bSaved);
	}
	static FAutoConsoleCommand RegisterCommand(TEXT("CGR.OperationAcceleration.RegisterWidget"),
		TEXT("Register the operating acceleration modal without changing unrelated widget rows."),
		FConsoleCommandWithArgsDelegate::CreateStatic(&RegisterWidget));
	static FAutoConsoleCommand ImportCommand(TEXT("CGR.OperationAcceleration.ImportTicket"),
		TEXT("Import DataImport/DT_AccelerationTicket_Import.csv into the ticket definition table."),
		FConsoleCommandWithArgsDelegate::CreateStatic(&ImportTicket));
}
#endif
