#include "UI/Panel/RerunManagerPanelWidget.h"

#include "CommonTextBlock.h"
#include "Components/PanelWidget.h"
#include "Components/VerticalBoxSlot.h"
#include "Engine/GameInstance.h"
#include "Enum/ItemType.h"
#include "Manager/ItemInventoryManager.h"
#include "Manager/ProjectOperationManager.h"
#include "Manager/TableManagerSubsystem.h"
#include "Player/MainMapPlayerController.h"
#include "TimerManager.h"
#include "UI/Element/Buttons/CloseButtonWidget.h"
#include "UI/Element/Common/ModalFrameWidget.h"
#include "UI/Element/Common/ToggleSwitchWidget.h"
#include "UI/Element/Rerun/RerunCompanyRowWidget.h"
#include "UI/Panel/RerunPanelWidget.h"
#include "Widgets/CommonActivatableWidgetContainer.h"

void URerunManagerPanelWidget::NativeConstruct()
{
	Super::NativeConstruct();
	if (UCloseButtonWidget* FrameClose = ModalFrame ? ModalFrame->GetCloseButton() : nullptr)
	{
		FrameClose->OnCloseClicked.AddDynamic(this, &URerunManagerPanelWidget::HandleCloseClicked);
	}
	if (ModalFrame) { ModalFrame->SetTitle(NSLOCTEXT("Rerun", "ManagerTitle", "재출시 관리")); }
	if (MasterSwitch) { MasterSwitch->OnToggled().AddUObject(this, &URerunManagerPanelWidget::HandleMasterToggled); }
	if (RerunStack)
	{
		RerunStack->OnDisplayedWidgetChanged().AddUObject(this, &URerunManagerPanelWidget::HandleStackChanged);
		RerunStack->SetVisibility(ESlateVisibility::Collapsed);
	}
	if (UGameInstance* GI = GetGameInstance())
	{
		if (UProjectOperationManager* OpMgr = GI->GetSubsystem<UProjectOperationManager>())
		{
			OpMgr->OnRerunChanged.AddUObject(this, &URerunManagerPanelWidget::HandleRerunChanged);
		}
		if (UItemInventoryManager* Items = GI->GetSubsystem<UItemInventoryManager>())
		{
			Items->OnItemChanged.AddUObject(this, &URerunManagerPanelWidget::HandleItemChanged);
		}
	}
	RebuildList();
}

void URerunManagerPanelWidget::NativeDestruct()
{
	if (UCloseButtonWidget* FrameClose = ModalFrame ? ModalFrame->GetCloseButton() : nullptr)
	{
		FrameClose->OnCloseClicked.RemoveDynamic(this, &URerunManagerPanelWidget::HandleCloseClicked);
	}
	if (MasterSwitch) { MasterSwitch->OnToggled().RemoveAll(this); }
	if (RerunStack) { RerunStack->OnDisplayedWidgetChanged().RemoveAll(this); }
	if (UGameInstance* GI = GetGameInstance())
	{
		if (UProjectOperationManager* OpMgr = GI->GetSubsystem<UProjectOperationManager>()) { OpMgr->OnRerunChanged.RemoveAll(this); }
		if (UItemInventoryManager* Items = GI->GetSubsystem<UItemInventoryManager>()) { Items->OnItemChanged.RemoveAll(this); }
	}
	for (URerunCompanyRowWidget* Row : Rows)
	{
		if (Row) { Row->OnRerunRequested().RemoveAll(this); }
	}
	Super::NativeDestruct();
}

void URerunManagerPanelWidget::NativeOnActivated()
{
	Super::NativeOnActivated();
	if (AMainMapPlayerController* PC = Cast<AMainMapPlayerController>(GetOwningPlayer()))
	{
		if (PC->GetCurrentInputMode() == EInputMode::Normal) { PC->GoToUIMode(); }
	}
	RebuildList();
	if (UWorld* World = GetWorld())
	{
		World->GetTimerManager().SetTimer(CountdownTimer, this, &URerunManagerPanelWidget::TickCountdown, 1.0f, true);
	}
}

void URerunManagerPanelWidget::NativeOnDeactivated()
{
	if (UWorld* World = GetWorld()) { World->GetTimerManager().ClearTimer(CountdownTimer); }
	if (RerunStack) { RerunStack->ClearWidgets(); }
	AMainMapPlayerController* PC = Cast<AMainMapPlayerController>(GetOwningPlayer());
	if (PC && PC->GetCurrentInputMode() == EInputMode::UI) { PC->GoToNormalMode(); }
	Super::NativeOnDeactivated();
}

void URerunManagerPanelWidget::RebuildList()
{
	UGameInstance* GI = GetGameInstance();
	const UProjectOperationManager* OpMgr = GI ? GI->GetSubsystem<UProjectOperationManager>() : nullptr;
	const UTableManagerSubsystem* TableMgr = GI ? GI->GetSubsystem<UTableManagerSubsystem>() : nullptr;
	if (!OpMgr || !TableMgr || !CompanyList) return;

	TArray<int32> Buildings;
	OpMgr->GetRerunBuildings(Buildings);
	if (Buildings == ListedBuildings && Rows.Num() == Buildings.Num())
	{
		RefreshRows();
		return;
	}

	for (URerunCompanyRowWidget* Row : Rows)
	{
		if (Row) { Row->OnRerunRequested().RemoveAll(this); }
	}
	Rows.Reset();
	CompanyList->ClearChildren();
	ListedBuildings = Buildings;

	const TSubclassOf<UUserWidget> RowClass = TableMgr->GetWidgetClass(EWidgetType::RerunCompanyRow);
	if (!RowClass)
	{
		UE_LOG(LogTemp, Warning, TEXT("[RerunManager] EWidgetType::RerunCompanyRow 클래스 없음 — DT_WidgetClass 행 확인"));
	}
	for (int32 Index = 0; RowClass && Index < Buildings.Num(); ++Index)
	{
		URerunCompanyRowWidget* Row = CreateWidget<URerunCompanyRowWidget>(this, RowClass);
		if (!Row) continue;
		Row->Configure(Buildings[Index]);
		Row->OnRerunRequested().AddUObject(this, &URerunManagerPanelWidget::HandleRowRerunRequested);
		if (UVerticalBoxSlot* RowSlot = Cast<UVerticalBoxSlot>(CompanyList->AddChild(Row)))
		{
			RowSlot->SetPadding(FMargin(0.0f, Index == 0 ? 0.0f : 12.0f, 0.0f, 0.0f));
		}
		Rows.Add(Row);
	}
	if (EmptyState)
	{
		EmptyState->SetVisibility(Rows.IsEmpty() ? ESlateVisibility::HitTestInvisible : ESlateVisibility::Collapsed);
	}
	RefreshRows();
}

void URerunManagerPanelWidget::RefreshRows()
{
	const UProjectOperationManager* OpMgr = GetGameInstance() ? GetGameInstance()->GetSubsystem<UProjectOperationManager>() : nullptr;
	if (MasterSwitch && OpMgr) { MasterSwitch->SetIsOn(OpMgr->IsRerunAutoMasterEnabled()); }
	for (URerunCompanyRowWidget* Row : Rows)
	{
		if (Row) { Row->RefreshState(); }
	}
	RefreshWallet();
}

void URerunManagerPanelWidget::RefreshWallet()
{
	const UItemInventoryManager* Items = GetGameInstance() ? GetGameInstance()->GetSubsystem<UItemInventoryManager>() : nullptr;
	if (WalletText)
	{
		WalletText->SetText(FText::Format(NSLOCTEXT("Rerun", "Wallet", "보유 {0}장"),
			FText::AsNumber(Items ? Items->GetItemCount(EItemType::RerunTicket) : 0)));
	}
}

void URerunManagerPanelWidget::HandleMasterToggled(bool bNowOn)
{
	if (UProjectOperationManager* OpMgr = GetGameInstance() ? GetGameInstance()->GetSubsystem<UProjectOperationManager>() : nullptr)
	{
		OpMgr->SetRerunAutoMasterEnabled(bNowOn);
	}
	RefreshRows();
}

void URerunManagerPanelWidget::HandleRowRerunRequested(int32 BuildingID)
{
	const UTableManagerSubsystem* TableMgr = GetGameInstance() ? GetGameInstance()->GetSubsystem<UTableManagerSubsystem>() : nullptr;
	const TSubclassOf<UUserWidget> PanelClass = TableMgr ? TableMgr->GetWidgetClass(EWidgetType::RerunPanel) : nullptr;
	if (!RerunStack || !PanelClass || !PanelClass->IsChildOf(URerunPanelWidget::StaticClass())) return;
	RerunStack->AddWidget<URerunPanelWidget>(PanelClass.Get(), [BuildingID](URerunPanelWidget& Panel)
	{
		Panel.SetBuildingID(BuildingID);
	});
}

void URerunManagerPanelWidget::HandleStackChanged(UCommonActivatableWidget* Displayed)
{
	if (RerunStack)
	{
		RerunStack->SetVisibility(Displayed ? ESlateVisibility::SelfHitTestInvisible : ESlateVisibility::Collapsed);
	}
}

void URerunManagerPanelWidget::HandleRerunChanged(int32 ChangedBuildingID)
{
	RebuildList();
}

void URerunManagerPanelWidget::HandleItemChanged(EItemType Type, int32 NewCount, int32 Delta)
{
	if (Type == EItemType::RerunTicket) { RefreshWallet(); }
}

void URerunManagerPanelWidget::TickCountdown()
{
	for (URerunCompanyRowWidget* Row : Rows)
	{
		if (Row) { Row->RefreshState(); }
	}
}

void URerunManagerPanelWidget::HandleCloseClicked()
{
	if (IsCloseRequested()) return;
	CloseWithAnimation();
}
