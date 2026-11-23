#include "UI/Panel/RerunPanelWidget.h"

#include "CommonTextBlock.h"
#include "Components/Border.h"
#include "Components/Image.h"
#include "Data/OperationData.h"
#include "Engine/GameInstance.h"
#include "Enum/ItemType.h"
#include "Enum/ShopTypes.h"
#include "Global/CGDevSettings.h"
#include "Manager/ItemInventoryManager.h"
#include "Manager/ProjectOperationManager.h"
#include "Manager/ShopManagerSubsystem.h"
#include "Manager/TableManagerSubsystem.h"
#include "Manager/UIManagerSubsystem.h"
#include "Player/MainMapPlayerController.h"
#include "Table/ShopItemTable.h"
#include "UI/Element/Buttons/ButtonWidget.h"
#include "UI/Element/Buttons/CloseButtonWidget.h"
#include "UI/Element/Common/ModalFrameWidget.h"
#include "UI/Element/Common/ToggleSwitchWidget.h"
#include "UI/Panel/RerunUIUtils.h"

FName URerunPanelWidget::GetTicketShopRow()
{
	return TEXT("Daily_RerunTicket");
}

void URerunPanelWidget::NativeConstruct()
{
	Super::NativeConstruct();
	if (UCloseButtonWidget* FrameClose = ModalFrame ? ModalFrame->GetCloseButton() : nullptr)
	{
		FrameClose->OnCloseClicked.AddDynamic(this, &URerunPanelWidget::HandleCloseClicked);
	}
	if (MinusButton) { MinusButton->OnClicked().AddUObject(this, &URerunPanelWidget::HandleMinus); }
	if (PlusButton) { PlusButton->OnClicked().AddUObject(this, &URerunPanelWidget::HandlePlus); }
	if (MaxButton) { MaxButton->OnClicked().AddUObject(this, &URerunPanelWidget::HandleMax); }
	if (BuyButton) { BuyButton->OnClicked().AddUObject(this, &URerunPanelWidget::HandleBuy); }
	if (StartButton) { StartButton->OnClicked().AddUObject(this, &URerunPanelWidget::HandleStart); }
	if (AutoSwitch) { AutoSwitch->OnToggled().AddUObject(this, &URerunPanelWidget::HandleAutoToggled); }
	if (UGameInstance* GI = GetGameInstance())
	{
		if (UItemInventoryManager* Items = GI->GetSubsystem<UItemInventoryManager>())
		{
			Items->OnItemChanged.AddUObject(this, &URerunPanelWidget::HandleItemChanged);
		}
		if (UProjectOperationManager* OpMgr = GI->GetSubsystem<UProjectOperationManager>())
		{
			OpMgr->OnRerunChanged.AddUObject(this, &URerunPanelWidget::HandleRerunChanged);
		}
		if (UShopManagerSubsystem* Shop = GI->GetSubsystem<UShopManagerSubsystem>())
		{
			Shop->OnShopStockChanged.AddUObject(this, &URerunPanelWidget::HandleShopStockChanged);
			Shop->OnPurchaseCompleted.AddUObject(this, &URerunPanelWidget::HandlePurchaseCompleted);
		}
	}
	if (ModalFrame) { ModalFrame->SetTitle(NSLOCTEXT("Rerun", "PanelTitle", "재출시")); }
	// NEXON 에 U+2212(−)가 없어 두부로 나온다 ― 같은 폭의 전각 －/＋ 짝을 쓴다
	if (MinusButton) { MinusButton->SetButtonText(FText::FromString(TEXT("－"))); }
	if (PlusButton) { PlusButton->SetButtonText(FText::FromString(TEXT("＋"))); }
	if (MaxButton) { MaxButton->SetButtonText(NSLOCTEXT("Rerun", "Max", "최대")); }
	RefreshStatic();
	RefreshDynamic();
}

void URerunPanelWidget::NativeDestruct()
{
	if (UCloseButtonWidget* FrameClose = ModalFrame ? ModalFrame->GetCloseButton() : nullptr)
	{
		FrameClose->OnCloseClicked.RemoveDynamic(this, &URerunPanelWidget::HandleCloseClicked);
	}
	if (MinusButton) { MinusButton->OnClicked().RemoveAll(this); }
	if (PlusButton) { PlusButton->OnClicked().RemoveAll(this); }
	if (MaxButton) { MaxButton->OnClicked().RemoveAll(this); }
	if (BuyButton) { BuyButton->OnClicked().RemoveAll(this); }
	if (StartButton) { StartButton->OnClicked().RemoveAll(this); }
	if (AutoSwitch) { AutoSwitch->OnToggled().RemoveAll(this); }
	if (UGameInstance* GI = GetGameInstance())
	{
		if (UItemInventoryManager* Items = GI->GetSubsystem<UItemInventoryManager>()) { Items->OnItemChanged.RemoveAll(this); }
		if (UProjectOperationManager* OpMgr = GI->GetSubsystem<UProjectOperationManager>()) { OpMgr->OnRerunChanged.RemoveAll(this); }
		if (UShopManagerSubsystem* Shop = GI->GetSubsystem<UShopManagerSubsystem>())
		{
			Shop->OnShopStockChanged.RemoveAll(this);
			Shop->OnPurchaseCompleted.RemoveAll(this);
		}
	}
	Super::NativeDestruct();
}

void URerunPanelWidget::NativeOnActivated()
{
	Super::NativeOnActivated();
	bEnteredUIMode = false;
	if (AMainMapPlayerController* PC = Cast<AMainMapPlayerController>(GetOwningPlayer()))
	{
		if (PC->GetCurrentInputMode() == EInputMode::Normal)
		{
			PC->GoToUIMode();
			bEnteredUIMode = true;
		}
	}
	if (UShopManagerSubsystem* Shop = GetGameInstance() ? GetGameInstance()->GetSubsystem<UShopManagerSubsystem>() : nullptr)
	{
		Shop->CheckAndPerformResets();
	}
	RefreshDynamic();
}

void URerunPanelWidget::NativeOnDeactivated()
{
	if (bEnteredUIMode)
	{
		AMainMapPlayerController* PC = Cast<AMainMapPlayerController>(GetOwningPlayer());
		if (PC && PC->GetCurrentInputMode() == EInputMode::UI)
		{
			PC->GoToNormalMode();
		}
		bEnteredUIMode = false;
	}
	Super::NativeOnDeactivated();
}

void URerunPanelWidget::SetBuildingID(int32 InBuildingID)
{
	BuildingID = InBuildingID;
	SelectedCount = 1;
	bUsePending = false;
	// 스택이 인스턴스를 다시 쓸 수 있다 ― 진행 중 서버 구매는 상점의 IsRowPurchasePending 이 버튼을 잠근다
	bBuyPending = false;
	RefreshStatic();
	RefreshDynamic();
}

UProjectOperationManager* URerunPanelWidget::GetOperationManager() const
{
	UGameInstance* GI = GetGameInstance();
	return GI ? GI->GetSubsystem<UProjectOperationManager>() : nullptr;
}

void URerunPanelWidget::RefreshStatic()
{
	const UProjectOperationManager* OpMgr = GetOperationManager();
	const FBestLaunchRecord* Record = OpMgr ? OpMgr->GetBestLaunchRecord(BuildingID) : nullptr;
	if (!Record) return;
	if (ProjectName) { ProjectName->SetText(FText::FromString(Record->ProjectName)); }
	CGRerunUI::ApplyCover(ProjectIcon, GetGameInstance(), *Record);
	CGRerunUI::ApplyGrade(GetGameInstance(), BuildingID, *Record, GradeBadgeBox, GradeBadgeText);
	if (BuyButton)
	{
		FShopItemTable Row;
		const UTableManagerSubsystem* TableMgr = GetGameInstance() ? GetGameInstance()->GetSubsystem<UTableManagerSubsystem>() : nullptr;
		if (TableMgr && TableMgr->GetShopItemRow(GetTicketShopRow(), Row))
		{
			bool bCurrencyFound = false;
			const EResourceType CurrencyType = Row.Currency == EShopCurrency::Money ? EResourceType::Money : EResourceType::Diamond;
			const FResourceInfo Currency = TableMgr->GetResourceInfo(CurrencyType, bCurrencyFound);
			BuyButton->SetButtonText(FText::Format(NSLOCTEXT("Rerun", "BuyLabel", "재출시권 구매 · {0} {1}"),
				bCurrencyFound ? Currency.DisplayName : FText::GetEmpty(), FText::AsNumber(Row.Price)));
		}
		else
		{
			UE_LOG(LogTemp, Warning, TEXT("[Rerun] DT_ShopItem 행 %s 없음"), *GetTicketShopRow().ToString());
		}
	}
}

void URerunPanelWidget::RefreshDynamic()
{
	UGameInstance* GI = GetGameInstance();
	const UProjectOperationManager* OpMgr = GetOperationManager();
	const FBestLaunchRecord* Record = OpMgr ? OpMgr->GetBestLaunchRecord(BuildingID) : nullptr;
	if (!OpMgr || !Record) return;

	const UItemInventoryManager* Items = GI ? GI->GetSubsystem<UItemInventoryManager>() : nullptr;
	const int32 Owned = Items ? Items->GetItemCount(EItemType::RerunTicket) : 0;
	const int32 MaxUsable = OpMgr->GetMaxUsableRerunTickets(BuildingID);
	SelectedCount = MaxUsable <= 0 ? 0 : FMath::Clamp(SelectedCount <= 0 ? 1 : SelectedCount, 1, MaxUsable);
	const bool bReady = !bUsePending;

	if (WalletText) { WalletText->SetText(FText::Format(NSLOCTEXT("Rerun", "Wallet", "보유 {0}장"), FText::AsNumber(Owned))); }
	if (CountText) { CountText->SetText(FText::Format(NSLOCTEXT("Rerun", "Count", "{0}장"), FText::AsNumber(SelectedCount))); }
	if (MinusButton) { MinusButton->SetIsEnabled(bReady && SelectedCount > 1); }
	if (PlusButton) { PlusButton->SetIsEnabled(bReady && SelectedCount < MaxUsable); }
	if (MaxButton) { MaxButton->SetIsEnabled(bReady && SelectedCount < MaxUsable); }
	if (TimeValueText)
	{
		TimeValueText->SetText(CGRerunUI::FormatDuration(static_cast<double>(Record->OperationSeconds) * SelectedCount));
	}
	if (RevenueValueText)
	{
		const double Preview = SelectedCount > 0 ? OpMgr->GetRerunPreviewRevenue(BuildingID, SelectedCount) : 0.0;
		RevenueValueText->SetText(FText::Format(NSLOCTEXT("Rerun", "PreviewRevenue", "+{0}"), CGRerunUI::FormatMoney(Preview)));
	}
	if (NoticeText)
	{
		FText Reason;
		const bool bShowReason = Owned > 0 && MaxUsable <= 0 && !OpMgr->CanUseRerunTicket(BuildingID, Reason) && !Reason.IsEmpty();
		NoticeText->SetText(bShowReason ? Reason : FText::GetEmpty());
		NoticeText->SetVisibility(bShowReason ? ESlateVisibility::HitTestInvisible : ESlateVisibility::Collapsed);
	}
	if (AutoSwitch)
	{
		AutoSwitch->SetIsOn(OpMgr->IsRerunAutoMasterEnabled() && OpMgr->IsRerunAutoEnabled(BuildingID));
	}
	if (StartButton)
	{
		StartButton->SetButtonText(OpMgr->GetRerunState(BuildingID) == ERerunState::Running
			? NSLOCTEXT("Rerun", "StartAdd", "재출시 추가")
			: NSLOCTEXT("Rerun", "StartNew", "재출시 시작"));
		StartButton->SetIsEnabled(bReady && SelectedCount >= 1);
	}
	if (BuyButton)
	{
		const UShopManagerSubsystem* Shop = GI ? GI->GetSubsystem<UShopManagerSubsystem>() : nullptr;
		const int32 Remaining = Shop ? Shop->GetRemainingCount(GetTicketShopRow()) : 0;
		const bool bPurchaseInFlight = Shop && Shop->IsRowPurchasePending(GetTicketShopRow());
		BuyButton->SetIsEnabled(!bBuyPending && !bPurchaseInFlight && Remaining != 0);
	}
}

void URerunPanelWidget::SetCount(int32 NewCount)
{
	SelectedCount = NewCount;
	RefreshDynamic();
}

void URerunPanelWidget::HandleMinus() { SetCount(SelectedCount - 1); }
void URerunPanelWidget::HandlePlus() { SetCount(SelectedCount + 1); }

void URerunPanelWidget::HandleMax()
{
	const UProjectOperationManager* OpMgr = GetOperationManager();
	SetCount(OpMgr ? OpMgr->GetMaxUsableRerunTickets(BuildingID) : 0);
}

void URerunPanelWidget::HandleAutoToggled(bool bNowOn)
{
	UProjectOperationManager* OpMgr = GetOperationManager();
	if (!OpMgr) return;
	OpMgr->SetRerunAutoEnabled(BuildingID, bNowOn);
	// 이 회사만 켜도 실제로 돌도록 전체 스위치를 함께 켠다. 끌 때는 이 회사만 끈다.
	if (bNowOn) { OpMgr->SetRerunAutoMasterEnabled(true); }
	RefreshDynamic();
}

void URerunPanelWidget::HandleBuy()
{
	UGameInstance* GI = GetGameInstance();
	UUIManagerSubsystem* UIMgr = GI ? GI->GetSubsystem<UUIManagerSubsystem>() : nullptr;
	const UTableManagerSubsystem* TableMgr = GI ? GI->GetSubsystem<UTableManagerSubsystem>() : nullptr;
	const UShopManagerSubsystem* Shop = GI ? GI->GetSubsystem<UShopManagerSubsystem>() : nullptr;
	FShopItemTable Row;
	if (!UIMgr || !TableMgr || !Shop || bBuyPending || !TableMgr->GetShopItemRow(GetTicketShopRow(), Row)) return;
	if (!Shop->CanAfford(GetTicketShopRow()))
	{
		UIMgr->ShowRejectNotification(NSLOCTEXT("Shop", "NotEnough", "재화가 부족합니다"));
		return;
	}
	UIMgr->ShowConfirmDialog(NSLOCTEXT("Shop", "PurchaseTitle", "구매 확인"),
		FText::Format(NSLOCTEXT("Shop", "PurchaseMsg", "{0}|hpp(을,를) 구매하시겠습니까?"), Row.DisplayName),
		FSimpleDelegate::CreateUObject(this, &URerunPanelWidget::ConfirmBuy), FSimpleDelegate(), EConfirmDialogIcon::Info);
}

void URerunPanelWidget::ConfirmBuy()
{
	UGameInstance* GI = GetGameInstance();
	UShopManagerSubsystem* Shop = GI ? GI->GetSubsystem<UShopManagerSubsystem>() : nullptr;
	UUIManagerSubsystem* UIMgr = GI ? GI->GetSubsystem<UUIManagerSubsystem>() : nullptr;
	if (!Shop || bBuyPending) return;
	if (UCGDevSettings::IsServerEconomy())
	{
		FName RejectCode;
		if (Shop->RequestPurchase(GetTicketShopRow(), RejectCode))
		{
			bBuyPending = true;
		}
		else if (UIMgr)
		{
			if (RejectCode.IsNone()) { UIMgr->ShowRejectNotification(NSLOCTEXT("Shop", "PurchaseBusy", "이전 구매를 처리하고 있습니다.")); }
			else { UIMgr->NotifyCloudOpFailureWithText(RejectCode, NSLOCTEXT("Shop", "NotEnough", "재화가 부족합니다")); }
		}
	}
	else if (!Shop->PurchaseItem(GetTicketShopRow()) && UIMgr)
	{
		UIMgr->ShowRejectNotification(NSLOCTEXT("Rerun", "BuyFailed", "재출시권을 사지 못했습니다. 재화와 오늘 남은 구매 횟수를 확인해 주세요."));
	}
	RefreshDynamic();
}

void URerunPanelWidget::HandlePurchaseCompleted(const FShopPurchaseOutcome& Outcome)
{
	if (Outcome.RowName != GetTicketShopRow()) return;
	bBuyPending = false;
	if (!Outcome.bOk && !Outcome.bPending)
	{
		if (UUIManagerSubsystem* UIMgr = GetGameInstance() ? GetGameInstance()->GetSubsystem<UUIManagerSubsystem>() : nullptr)
		{
			UIMgr->NotifyCloudOpFailureWithText(Outcome.Code, NSLOCTEXT("Shop", "NotEnough", "재화가 부족합니다"));
		}
	}
	RefreshDynamic();
}

void URerunPanelWidget::HandleStart()
{
	UProjectOperationManager* OpMgr = GetOperationManager();
	if (!OpMgr || bUsePending || SelectedCount < 1) return;
	bUsePending = true;
	RefreshDynamic();
	OpMgr->RequestUseRerunTicket(BuildingID, SelectedCount,
		UProjectOperationManager::FOnRerunTicketUsed::CreateWeakLambda(this, [this](bool bApplied) { HandleUseResult(bApplied); }));
}

void URerunPanelWidget::HandleUseResult(bool bApplied)
{
	bUsePending = false;
	UUIManagerSubsystem* UIMgr = GetGameInstance() ? GetGameInstance()->GetSubsystem<UUIManagerSubsystem>() : nullptr;
	if (bApplied)
	{
		if (UIMgr) { UIMgr->ShowNotification(NSLOCTEXT("Rerun", "Started", "재출시를 시작했습니다"), 3.0f, ENotificationType::Success); }
		if (!IsCloseRequested()) { CloseWithAnimation(); }
		return;
	}
	if (UIMgr) { UIMgr->ShowRejectNotification(NSLOCTEXT("Rerun", "UseFailed", "재출시권을 쓰지 못했습니다. 잠시 후 다시 시도해 주세요.")); }
	RefreshDynamic();
}

void URerunPanelWidget::HandleItemChanged(EItemType Type, int32 NewCount, int32 Delta)
{
	if (Type == EItemType::RerunTicket) { RefreshDynamic(); }
}

void URerunPanelWidget::HandleRerunChanged(int32 ChangedBuildingID)
{
	if (ChangedBuildingID == BuildingID || ChangedBuildingID == INDEX_NONE) { RefreshDynamic(); }
}

void URerunPanelWidget::HandleShopStockChanged()
{
	RefreshDynamic();
}

void URerunPanelWidget::HandleCloseClicked()
{
	if (bUsePending || IsCloseRequested()) return;
	CloseWithAnimation();
}
