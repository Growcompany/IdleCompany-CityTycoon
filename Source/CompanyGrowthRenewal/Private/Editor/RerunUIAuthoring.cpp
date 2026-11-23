#include "CoreMinimal.h"

#if WITH_EDITOR

#include "Editor.h"
#include "Engine/DataTable.h"
#include "HAL/IConsoleManager.h"
#include "Misc/PackageName.h"
#include "Table/MenuUnlockData.h"
#include "Table/WidgetDataTable.h"
#include "UI/Element/Rerun/RerunCompanyRowWidget.h"
#include "UI/Panel/RerunManagerPanelWidget.h"
#include "UI/Panel/RerunPanelWidget.h"
#include "UObject/Package.h"
#include "UObject/SavePackage.h"
#include "UObject/SoftObjectPtr.h"
#include "UObject/StrongObjectPtr.h"

// DT 전체를 JSON 으로 다시 채우면 이 빌드가 모르는 enum 값이 사라진다 ― 필요한 행만 더하고 나머지는 그대로 둔다
namespace CGRRerunUIAuthoring
{
	template <typename RowT>
	static bool AddRowsPreserving(const TCHAR* TablePath, const TArray<TPair<FName, RowT>>& Wanted, const TCHAR* Tag)
	{
		TStrongObjectPtr<UDataTable> Table(TSoftObjectPtr<UDataTable>(FSoftObjectPath(TablePath)).LoadSynchronous());
		if (!Table.IsValid() || Table->GetRowStruct() != RowT::StaticStruct())
		{
			UE_LOG(LogTemp, Error, TEXT("[%s] %s is unavailable or has the wrong row struct."), Tag, TablePath);
			return false;
		}
		UPackage* TablePackage = Table->GetOutermost();
		if (TablePackage->IsDirty())
		{
			UE_LOG(LogTemp, Error, TEXT("[%s] %s has unsaved changes; resolve them first."), Tag, TablePath);
			return false;
		}
		TMap<FName, RowT> Before;
		for (const TPair<FName, uint8*>& Entry : Table->GetRowMap())
		{
			if (!Entry.Value)
			{
				UE_LOG(LogTemp, Error, TEXT("[%s] Null row in %s; no changes made."), Tag, TablePath);
				return false;
			}
			Before.Add(Entry.Key, *reinterpret_cast<const RowT*>(Entry.Value));
		}
		TArray<TPair<FName, RowT>> ToAdd;
		for (const TPair<FName, RowT>& Item : Wanted)
		{
			if (const RowT* Existing = Before.Find(Item.Key))
			{
				if (!RowT::StaticStruct()->CompareScriptStruct(Existing, &Item.Value, 0))
				{
					UE_LOG(LogTemp, Error, TEXT("[%s] Row %s already exists with different values; no changes made."), Tag, *Item.Key.ToString());
					return false;
				}
				continue;
			}
			ToAdd.Add(Item);
		}
		if (ToAdd.IsEmpty())
		{
			UE_LOG(LogTemp, Display, TEXT("[%s] %s already has every row (%d rows)."), Tag, TablePath, Before.Num());
			return true;
		}
		Table->Modify(false);
		for (const TPair<FName, RowT>& Item : ToAdd) { Table->AddRow(Item.Key, Item.Value); }
		bool bPreserved = Table->GetRowMap().Num() == Before.Num() + ToAdd.Num();
		for (const TPair<FName, RowT>& Entry : Before)
		{
			const RowT* Current = Table->FindRow<RowT>(Entry.Key, Tag, false);
			bPreserved &= Current && RowT::StaticStruct()->CompareScriptStruct(Current, &Entry.Value, 0);
		}
		auto Revert = [&]()
		{
			for (const TPair<FName, RowT>& Item : ToAdd) { Table->RemoveRow(Item.Key); }
			TablePackage->SetDirtyFlag(false);
		};
		if (!bPreserved)
		{
			Revert();
			UE_LOG(LogTemp, Error, TEXT("[%s] Row comparison failed for %s; reverted without saving."), Tag, TablePath);
			return false;
		}
		Table->MarkPackageDirty();
		const FString Filename = FPackageName::LongPackageNameToFilename(TablePackage->GetName(), FPackageName::GetAssetPackageExtension());
		FSavePackageArgs SaveArgs;
		SaveArgs.TopLevelFlags = RF_Public | RF_Standalone;
		SaveArgs.SaveFlags = SAVE_NoError;
		if (!UPackage::SavePackage(TablePackage, Table.Get(), *Filename, SaveArgs))
		{
			Revert();
			UE_LOG(LogTemp, Error, TEXT("[%s] Save failed for %s; reverted in memory."), Tag, TablePath);
			return false;
		}
		UE_LOG(LogTemp, Display, TEXT("[%s] %s: %d -> %d rows; all prior rows preserved."), Tag, TablePath, Before.Num(), Table->GetRowMap().Num());
		return true;
	}

	static UClass* LoadWidgetClass(const TCHAR* ClassPath, UClass* Parent)
	{
		UClass* Loaded = TSoftClassPtr<UUserWidget>(FSoftObjectPath(ClassPath)).LoadSynchronous();
		return Loaded && Loaded->IsChildOf(Parent) && !Loaded->HasAnyClassFlags(CLASS_Abstract) ? Loaded : nullptr;
	}

	static void Register(const TArray<FString>& Arguments)
	{
		constexpr TCHAR Tag[] = TEXT("RerunUI");
		if (!Arguments.IsEmpty() || !IsInGameThread() || !GEditor || GEditor->PlayWorld || GEditor->bIsSimulatingInEditor)
		{
			UE_LOG(LogTemp, Error, TEXT("[RerunUI] Usage: CGR.RerunUI.Register (editor, PIE stopped)."));
			return;
		}
		struct FWidgetRow { const TCHAR* Row; EWidgetType Type; const TCHAR* ClassPath; UClass* Parent; };
		const FWidgetRow Rows[] = {
			{ TEXT("RerunPanel"), EWidgetType::RerunPanel,
				TEXT("/Game/CompanyGrowth/UI/Panels/OfficeMap/UI_RerunPanel.UI_RerunPanel_C"), URerunPanelWidget::StaticClass() },
			{ TEXT("RerunManagerPanel"), EWidgetType::RerunManagerPanel,
				TEXT("/Game/CompanyGrowth/UI/Panels/MainMap/UI_RerunManagerPanel.UI_RerunManagerPanel_C"), URerunManagerPanelWidget::StaticClass() },
			{ TEXT("RerunCompanyRow"), EWidgetType::RerunCompanyRow,
				TEXT("/Game/CompanyGrowth/UI/Elements/Rerun/UIE_RerunCompanyRow.UIE_RerunCompanyRow_C"), URerunCompanyRowWidget::StaticClass() },
		};
		TArray<TPair<FName, FWidgetDataTable>> WidgetRows;
		for (const FWidgetRow& Row : Rows)
		{
			if (StaticEnum<EWidgetType>()->GetNameStringByValue(static_cast<int64>(Row.Type)) != Row.Row)
			{
				UE_LOG(LogTemp, Error, TEXT("[RerunUI] EWidgetType::%s is unavailable; rebuild the editor."), Row.Row);
				return;
			}
			UClass* WidgetClass = LoadWidgetClass(Row.ClassPath, Row.Parent);
			if (!WidgetClass)
			{
				UE_LOG(LogTemp, Error, TEXT("[RerunUI] %s is missing or has the wrong parent."), Row.ClassPath);
				return;
			}
			FWidgetDataTable Desired;
			Desired.WidgetType = Row.Type;
			Desired.WidgetClass = WidgetClass;
			WidgetRows.Emplace(FName(Row.Row), Desired);
		}
		if (!AddRowsPreserving<FWidgetDataTable>(TEXT("/Game/CompanyGrowth/Table/UI/DT_WidgetClass.DT_WidgetClass"), WidgetRows, Tag)) return;

		FMenuUnlockData Unlock;
		Unlock.RequiredHQLevel = 4;
		Unlock.LockReasonText = FText::FromString(TEXT("본사 Lv.4"));
		TArray<TPair<FName, FMenuUnlockData>> UnlockRows;
		UnlockRows.Emplace(FName(TEXT("RerunTile")), Unlock);
		AddRowsPreserving<FMenuUnlockData>(TEXT("/Game/CompanyGrowth/Table/Menu/DT_MenuUnlock.DT_MenuUnlock"), UnlockRows, Tag);
	}

	static FAutoConsoleCommand RegisterCommand(
		TEXT("CGR.RerunUI.Register"),
		TEXT("Add the three rerun widget rows to DT_WidgetClass and RerunTile to DT_MenuUnlock without rewriting other rows."),
		FConsoleCommandWithArgsDelegate::CreateStatic(&Register));
}

#endif
