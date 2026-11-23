#include "CoreMinimal.h"

#if WITH_EDITOR

#include "Editor.h"
#include "Engine/DataTable.h"
#include "HAL/IConsoleManager.h"
#include "Misc/PackageName.h"
#include "Table/WidgetDataTable.h"
#include "UI/Panel/AccountNoticeModalWidget.h"
#include "UObject/Package.h"
#include "UObject/SavePackage.h"
#include "UObject/SoftObjectPtr.h"
#include "UObject/StrongObjectPtr.h"

// DT_WidgetClass 전체를 JSON 으로 다시 채우면 이 빌드가 모르는 enum 값이 사라진다 ― 계정 안내 창 한 행만 더한다
// 실행 = Tools/AccountUI/author_account_ui.py 의 register_row() (에디터, PIE 정지)
namespace CGRAccountUIAuthoring
{
	static bool RowsEqual(const FWidgetDataTable& Left, const FWidgetDataTable& Right)
	{
		return FWidgetDataTable::StaticStruct()->CompareScriptStruct(&Left, &Right, 0);
	}

	static void RegisterWidget(const TArray<FString>& Arguments)
	{
		if (!Arguments.IsEmpty() || !IsInGameThread() || !GEditor || GEditor->PlayWorld || GEditor->bIsSimulatingInEditor)
		{
			UE_LOG(LogTemp, Error, TEXT("[AccountUI] Usage: CGR.AccountUI.RegisterWidget (editor, PIE stopped)."));
			return;
		}

		constexpr TCHAR RowName[] = TEXT("AccountNoticeModal");
		const FName RowKey(RowName);
		if (StaticEnum<EWidgetType>()->GetNameStringByValue(static_cast<int64>(EWidgetType::AccountNoticeModal)) != RowName)
		{
			UE_LOG(LogTemp, Error, TEXT("[AccountUI] New WidgetType enum is unavailable; rebuild the editor."));
			return;
		}

		UClass* ModalClass = TSoftClassPtr<UUserWidget>(FSoftObjectPath(
			TEXT("/Game/CompanyGrowth/UI/Panels/Common/UI_AccountNoticeModal.UI_AccountNoticeModal_C"))).LoadSynchronous();
		if (!ModalClass || !ModalClass->IsChildOf(UAccountNoticeModalWidget::StaticClass()) || ModalClass->HasAnyClassFlags(CLASS_Abstract))
		{
			UE_LOG(LogTemp, Error, TEXT("[AccountUI] UI_AccountNoticeModal class is unavailable or has the wrong parent."));
			return;
		}

		TStrongObjectPtr<UDataTable> Table(TSoftObjectPtr<UDataTable>(FSoftObjectPath(
			TEXT("/Game/CompanyGrowth/Table/UI/DT_WidgetClass.DT_WidgetClass"))).LoadSynchronous());
		if (!Table.IsValid() || Table->GetRowStruct() != FWidgetDataTable::StaticStruct())
		{
			UE_LOG(LogTemp, Error, TEXT("[AccountUI] DT_WidgetClass is unavailable or has the wrong row struct."));
			return;
		}

		TMap<FName, FWidgetDataTable> BeforeRows;
		for (const TPair<FName, uint8*>& Entry : Table->GetRowMap())
		{
			if (!Entry.Value)
			{
				UE_LOG(LogTemp, Error, TEXT("[AccountUI] Null row in DT_WidgetClass; no changes made."));
				return;
			}
			const FWidgetDataTable& Current = *reinterpret_cast<const FWidgetDataTable*>(Entry.Value);
			if (Current.WidgetType == EWidgetType::AccountNoticeModal && Entry.Key != RowKey)
			{
				UE_LOG(LogTemp, Error, TEXT("[AccountUI] WidgetType is already used by row %s; no changes made."), *Entry.Key.ToString());
				return;
			}
			BeforeRows.Add(Entry.Key, Current);
		}

		FWidgetDataTable Desired;
		Desired.WidgetType = EWidgetType::AccountNoticeModal;
		Desired.WidgetClass = ModalClass;
		if (const FWidgetDataTable* Existing = BeforeRows.Find(RowKey))
		{
			if (RowsEqual(*Existing, Desired))
			{
				UE_LOG(LogTemp, Display, TEXT("[AccountUI] DT_WidgetClass row already registered; %d rows unchanged."), BeforeRows.Num());
				return;
			}
			UE_LOG(LogTemp, Error, TEXT("[AccountUI] Row name is occupied by a different registration; no changes made."));
			return;
		}

		UPackage* TablePackage = Table->GetOutermost();
		if (TablePackage->IsDirty())
		{
			UE_LOG(LogTemp, Error, TEXT("[AccountUI] DT_WidgetClass has unsaved changes; save or resolve them first."));
			return;
		}

		Table->Modify(false);
		Table->AddRow(RowKey, Desired);
		bool bPreserved = Table->GetRowMap().Num() == BeforeRows.Num() + 1;
		for (const TPair<FName, FWidgetDataTable>& Entry : BeforeRows)
		{
			const FWidgetDataTable* Current = Table->FindRow<FWidgetDataTable>(Entry.Key, TEXT("AccountUI verify"), false);
			bPreserved &= Current && RowsEqual(*Current, Entry.Value);
		}
		const FWidgetDataTable* Added = Table->FindRow<FWidgetDataTable>(RowKey, TEXT("AccountUI verify"), false);
		bPreserved &= Added && RowsEqual(*Added, Desired);
		if (!bPreserved)
		{
			Table->RemoveRow(RowKey);
			TablePackage->SetDirtyFlag(false);
			UE_LOG(LogTemp, Error, TEXT("[AccountUI] Row comparison failed; reverted the new row without saving."));
			return;
		}

		Table->MarkPackageDirty();
		const FString Filename = FPackageName::LongPackageNameToFilename(TablePackage->GetName(), FPackageName::GetAssetPackageExtension());
		FSavePackageArgs SaveArgs;
		SaveArgs.TopLevelFlags = RF_Public | RF_Standalone;
		SaveArgs.SaveFlags = SAVE_NoError;
		if (!UPackage::SavePackage(TablePackage, Table.Get(), *Filename, SaveArgs))
		{
			Table->RemoveRow(RowKey);
			TablePackage->SetDirtyFlag(false);
			UE_LOG(LogTemp, Error, TEXT("[AccountUI] DT_WidgetClass save failed; reverted the new row in memory."));
			return;
		}
		UE_LOG(LogTemp, Display, TEXT("[AccountUI] Registered row AccountNoticeModal: %d -> %d; all prior rows preserved."),
			BeforeRows.Num(), Table->GetRowMap().Num());
	}

	static FAutoConsoleCommand RegisterWidgetCommand(
		TEXT("CGR.AccountUI.RegisterWidget"),
		TEXT("Register only AccountNoticeModal in DT_WidgetClass without rewriting existing rows."),
		FConsoleCommandWithArgsDelegate::CreateStatic(&RegisterWidget));
}

#endif
