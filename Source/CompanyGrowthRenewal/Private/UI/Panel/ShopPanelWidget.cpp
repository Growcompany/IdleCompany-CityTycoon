#include "UI/Panel/ShopPanelWidget.h"
#include "UI/Element/Common/PanelHeaderWidget.h"
#include "Utils/EquipmentTicketShopRules.h"
#include "Manager/ItemInventoryManager.h"
#include "CommonTextBlock.h"
#include "CommonButtonBase.h"
#include "Groups/CommonButtonGroupBase.h"
#include "Components/UniformGridPanel.h"
#include "Components/UniformGridSlot.h"
#include "TimerManager.h"
#include "UI/Element/Buttons/TabButtonWidget.h"
#include "UI/Element/Buttons/ButtonWidget.h"
#include "UI/Element/Buttons/CloseButtonWidget.h"
#include "UI/Element/Common/ResourceWidget.h"
#include "UI/Element/Cards/ShopItemCardWidget.h"
#include "UI/UISoundTags.h"
#include "Manager/ShopManagerSubsystem.h"
#include "Manager/TableManagerSubsystem.h"
#include "Manager/ResourceItemManager.h"
#include "Manager/RecruitmentManagerSubsystem.h"
#include "Manager/UIManagerSubsystem.h"
#include "Manager/SoundManagerSubsystem.h"
#include "Player/MainMapPlayerController.h"
#include "Table/ShopItemTable.h"
#include "Table/GachaOddsTable.h"
#include "Utils/FWidgetAnimationUtils.h"
#include "Global/CGDevSettings.h"
#include "Data/CloudEconomyData.h"

namespace
{
	// 진열 뒤 남은 카드로 잠긴 상품을 누르면 구매가 거절된다 ― 그 사유(해금 본사 레벨)를 알린다. 알렸으면 true
	bool ShopPanelTryNotifyLocked(UGameInstance* GI, const UShopManagerSubsystem* ShopMgr, FName RowName)
	{
		UUIManagerSubsystem* UIMgr = GI ? GI->GetSubsystem<UUIManagerSubsystem>() : nullptr;
		const UTableManagerSubsystem* TableMgr = GI ? GI->GetSubsystem<UTableManagerSubsystem>() : nullptr;
		const FShopItemTable* Row = TableMgr ? TableMgr->FindShopItemRow(RowName) : nullptr;
		if (!UIMgr || !ShopMgr || !Row || ShopMgr->IsRowUnlocked(RowName))
		{
			return false;
		}
		bool bUnlockRowFound = false;
		const FMenuUnlockData Unlock = TableMgr->GetItemUnlockData(Row->Item, bUnlockRowFound);
		UIMgr->ShowRejectNotification(bUnlockRowFound && Unlock.RequiredHQLevel > 0
			? FText::Format(NSLOCTEXT("Shop", "ItemLocked", "본사 Lv.{0}에 열리는 상품입니다"), FText::AsNumber(Unlock.RequiredHQLevel))
			: NSLOCTEXT("Shop", "ItemLockedNoLevel", "아직 열리지 않은 상품입니다"));
		return true;
	}

	// 기기 경제 구매 실패 사유 = 실패 직후 상태로 판정한다(구매 함수는 사유를 돌려주지 않는다). 문구는 상점·서버 경제와 같은 출처
	void ShopPanelNotifyLocalPurchaseFailure(UGameInstance* GI, const UShopManagerSubsystem* ShopMgr, FName RowName)
	{
		UUIManagerSubsystem* UIMgr = GI ? GI->GetSubsystem<UUIManagerSubsystem>() : nullptr;
		const UTableManagerSubsystem* TableMgr = GI ? GI->GetSubsystem<UTableManagerSubsystem>() : nullptr;
		if (!UIMgr || !ShopMgr)
		{
			return;
		}
		if (ShopPanelTryNotifyLocked(GI, ShopMgr, RowName))
		{
			return;
		}
		if (ShopMgr->GetRemainingCount(RowName) == 0)
		{
			UIMgr->ShowRejectNotification(TableMgr ? TableMgr->GetCloudErrorText(CloudErr::PurchaseLimit) : FCloudErrorTextRules::LastResort());
			return;
		}
		if (!ShopMgr->CanAfford(RowName))
		{
			UIMgr->ShowRejectNotification(NSLOCTEXT("Shop", "NotEnough", "재화가 부족합니다"));
			return;
		}
		UIMgr->ShowRejectNotification(TableMgr ? TableMgr->GetCloudErrorText(NAME_None) : FCloudErrorTextRules::LastResort());
	}
}

void UShopPanelWidget::NativeConstruct()
{
	Super::NativeConstruct();

	BGPatternWidget = GetWidgetFromName(TEXT("BGPattern"));

	// 탭 그룹 — 모든 셋업은 NativeConstruct에서 (CLAUDE.md 규칙)
	TabButtonGroup = NewObject<UCommonButtonGroupBase>(this);
	TabButtonGroup->SetSelectionRequired(true);

	// 레일 표시 순서. 등록된 것만 TabOrder 에 쌓아 인덱스↔탭을 항상 일치시킨다
	struct FTabEntry { UTabButtonWidget* Widget; EShopTab Tab; };
	const FTabEntry Entries[] = {
		{ PackageTab,  EShopTab::Package },
		{ DailyTab,    EShopTab::Daily   },
		{ WeeklyTab,   EShopTab::Weekly  },
		{ DiamondTab,  EShopTab::Diamond },
		{ MileageTab,  EShopTab::Mileage },
	};

	TabOrder.Reset();
	for (const FTabEntry& Entry : Entries)
	{
		if (Entry.Widget && Entry.Widget->GetButton())
		{
			TabButtonGroup->AddWidget(Entry.Widget->GetButton());
			Entry.Widget->GetButton()->SetIsSelectable(true);
			// 전환음은 OnTabSelectionChanged 가 낸다 — 버튼 자체 클릭음을 끊어 두 발을 막는다
			if (UButtonWidget* TabBtn = Cast<UButtonWidget>(Entry.Widget->GetButton())) TabBtn->SetPlayClickSound(false);
			TabOrder.Add(Entry.Tab);
		}
	}

	TabButtonGroup->OnSelectedButtonBaseChanged.AddDynamic(this, &UShopPanelWidget::OnTabSelectionChanged);

	// 기본 진입 탭은 계속 일일 (패키지가 레일 맨 위여도 첫 화면은 바뀌지 않는다)
	const int32 DefaultIndex = FMath::Max(IndexForTab(EShopTab::Daily), 0);
	{
		TGuardValue<bool> QuietSelect(bSelectingTabQuietly, true);
		TabButtonGroup->SelectButtonAtIndex(DefaultIndex, /*bAllowSound*/ false);
	}
	CurrentTab = TabForIndex(DefaultIndex);

	if (UCloseButtonWidget* PanelCloseButton = PanelHeader ? PanelHeader->GetCloseButton() : nullptr)
	{
		PanelCloseButton->OnCloseClicked.AddDynamic(this, &UShopPanelWidget::OnCloseButtonClicked);
	}
}

void UShopPanelWidget::NativeDestruct()
{
	if (TabButtonGroup)
	{
		TabButtonGroup->OnSelectedButtonBaseChanged.RemoveAll(this);
		// 선택 필수인 채로 비우면 엔진이 남은 탭을 재선택한다(클릭음 또는 ensure)
		TabButtonGroup->SetSelectionRequired(false);
		// 재구성 때 새 그룹이 같은 탭을 받으므로 옛 그룹의 탭 바인딩을 끊는다
		TabButtonGroup->RemoveAll();
		TabButtonGroup = nullptr;
	}
	if (UCloseButtonWidget* PanelCloseButton = PanelHeader ? PanelHeader->GetCloseButton() : nullptr)
	{
		PanelCloseButton->OnCloseClicked.RemoveDynamic(this, &UShopPanelWidget::OnCloseButtonClicked);
	}
	Super::NativeDestruct();
}

void UShopPanelWidget::NativeOnActivated()
{
	Super::NativeOnActivated();
	if (auto* PC = Cast<AMainMapPlayerController>(GetOwningPlayer())) PC->GoToUIMode();

	UGameInstance* GI = GetGameInstance();
	if (UShopManagerSubsystem* ShopMgr = GI->GetSubsystem<UShopManagerSubsystem>())
	{
		ShopMgr->CheckAndPerformResets();
		ShopMgr->OnShopStockChanged.AddUObject(this, &UShopPanelWidget::HandleStockChanged);
		ShopMgr->OnPurchaseCompleted.AddUObject(this, &UShopPanelWidget::HandlePurchaseCompleted);
	}
	if (UResourceItemManager* ResourceMgr = GI->GetSubsystem<UResourceItemManager>())
	{
		ResourceMgr->OnResourceChanged.AddUObject(this, &UShopPanelWidget::HandleResourceChanged);
	}
	if (URecruitmentManagerSubsystem* RecruitMgr = GI->GetSubsystem<URecruitmentManagerSubsystem>())
	{
		RecruitMgr->OnMileageChanged.AddUObject(this, &UShopPanelWidget::HandleMileageChanged);
	}

	RebuildGrid();
	RefreshCurrencyChips();
	UpdateInfoText();

	// 패널 인트로 (페이드+라이즈)
	PanelIntroElapsed = 0.f;
	SetRenderOpacity(0.f);
	SetRenderTranslation(FVector2D(0.f, PanelIntroRise));

	// 리셋 카운트다운 30초 주기 갱신
	GetWorld()->GetTimerManager().SetTimer(InfoTextTimerHandle, this, &UShopPanelWidget::UpdateInfoText, 30.0f, true);
}

void UShopPanelWidget::NativeTick(const FGeometry& MyGeometry, float InDeltaTime)
{
	Super::NativeTick(MyGeometry, InDeltaTime);

	// 배경 패턴 슬로우 드리프트 — 14° 눕힌 결에 수직(v축, 좌하향)으로 가라앉는 흐름.
	// v를 타일 주기(256)로 랩하면 회전 공간에서도 정확히 한 타일 변위라 이음새 없음.
	// 슬롯 사방 -480/-560 확장 + PixelSnapping=Disabled(서브픽셀 이동)가 전제
	if (UWidget* Pattern = BGPatternWidget.Get())
	{
		constexpr float AngleRad = 14.f * UE_PI / 180.f;
		const float CosA = FMath::Cos(AngleRad);
		const float SinA = FMath::Sin(AngleRad);

		const FVector2D T = Pattern->GetRenderTransform().Translation;
		float V = -T.X * SinA + T.Y * CosA;
		V = FMath::Fmod(V + 8.f * InDeltaTime, 256.f);
		Pattern->SetRenderTranslation(FVector2D(-V * SinA, V * CosA));
	}

	if (PanelIntroElapsed >= 0.f)
	{
		PanelIntroElapsed += InDeltaTime;
		const float T = FMath::Clamp(PanelIntroElapsed / PanelIntroDuration, 0.f, 1.f);
		const float Eased = FWidgetAnimationUtils::EaseOutQuad(T);
		SetRenderOpacity(Eased);
		SetRenderTranslation(FVector2D(0.f, PanelIntroRise * (1.f - Eased)));
		if (T >= 1.f)
		{
			PanelIntroElapsed = -1.f;
			SetRenderOpacity(1.f);
			SetRenderTranslation(FVector2D::ZeroVector);
		}
	}
}

void UShopPanelWidget::NativeOnDeactivated()
{
	RefillTicketType = EItemType::None;
	RefillRequiredCount = 0;
	UGameInstance* GI = GetGameInstance();
	if (UShopManagerSubsystem* ShopMgr = GI->GetSubsystem<UShopManagerSubsystem>())
	{
		ShopMgr->OnShopStockChanged.RemoveAll(this);
		ShopMgr->OnPurchaseCompleted.RemoveAll(this);
	}
	if (UResourceItemManager* ResourceMgr = GI->GetSubsystem<UResourceItemManager>())
	{
		ResourceMgr->OnResourceChanged.RemoveAll(this);
	}
	if (URecruitmentManagerSubsystem* RecruitMgr = GI->GetSubsystem<URecruitmentManagerSubsystem>())
	{
		RecruitMgr->OnMileageChanged.RemoveAll(this);
	}
	GetWorld()->GetTimerManager().ClearTimer(InfoTextTimerHandle);

	// UI 입력 모드 복원 (CLAUDE.md 규칙)
	if (AMainMapPlayerController* PC = Cast<AMainMapPlayerController>(GetWorld()->GetFirstPlayerController()))
	{
		if (PC->GetCurrentInputMode() == EInputMode::UI)
		{
			PC->GoToNormalMode();
		}
	}

	Super::NativeOnDeactivated();
}

void UShopPanelWidget::SetInitialTab(EShopTab Tab)
{
	const int32 Index = IndexForTab(Tab);
	if (TabButtonGroup && Index != INDEX_NONE)
	{
		TGuardValue<bool> QuietSelect(bSelectingTabQuietly, true);
		TabButtonGroup->SelectButtonAtIndex(Index, /*bAllowSound*/ false);
	}
}

EShopTab UShopPanelWidget::TabForIndex(int32 Index) const
{
	return TabOrder.IsValidIndex(Index) ? TabOrder[Index] : EShopTab::Daily;
}

int32 UShopPanelWidget::IndexForTab(EShopTab Tab) const
{
	return TabOrder.IndexOfByKey(Tab);
}

void UShopPanelWidget::OnTabSelectionChanged(UCommonButtonBase* SelectedButton, int32 ButtonIndex)
{
	CurrentTab = TabForIndex(ButtonIndex);

	if (USoundManagerSubsystem* SM = bSelectingTabQuietly ? nullptr : GetGameInstance()->GetSubsystem<USoundManagerSubsystem>())
	{
		SM->PlayUISound(CGUISoundTags::TabSwitch);
	}

	RebuildGrid();
	UpdateInfoText();
}

void UShopPanelWidget::RebuildGrid()
{
	if (!ItemGrid)
	{
		return;
	}

	ItemGrid->ClearChildren();
	Cards.Empty();

	UTableManagerSubsystem* TableMgr = GetGameInstance()->GetSubsystem<UTableManagerSubsystem>();
	if (!TableMgr)
	{
		return;
	}

	// 패키지는 카드가 3단이라 더 크고 항목도 적다 — 전용 카드 + 3열
	const bool bPackageTab = (CurrentTab == EShopTab::Package);
	const int32 Columns = bPackageTab ? 3 : 4;
	TSubclassOf<UUserWidget> CardClass = TableMgr->GetWidgetClass(
		bPackageTab ? EWidgetType::ShopPackageCard : EWidgetType::ShopItemCard);
	if (!CardClass)
	{
		// 전용 카드가 아직 등록 전이면 공용 카드로 떨어진다 — 탭이 비는 것보다 낫다
		CardClass = TableMgr->GetWidgetClass(EWidgetType::ShopItemCard);
	}
	if (!CardClass)
	{
		UE_LOG(LogTemp, Warning, TEXT("[ShopPanel] ShopItemCard widget class not found in DT_WidgetClass"));
		return;
	}

	TArray<FName> RowNames = TableMgr->GetShopItemRowsForTab(CurrentTab);
	if (RefillTicketType != EItemType::None) RowNames.StableSort([this, TableMgr](FName A, FName B)
	{
		FShopItemTable RowA, RowB;
		TableMgr->GetShopItemRow(A, RowA); TableMgr->GetShopItemRow(B, RowB);
		const int32 ScoreA = RowA.Item == RefillTicketType ? (RowA.Quantity == RefillRequiredCount ? 2 : 1) : 0;
		const int32 ScoreB = RowB.Item == RefillTicketType ? (RowB.Quantity == RefillRequiredCount ? 2 : 1) : 0;
		return ScoreA > ScoreB;
	});
	int32 Index = 0;
	for (const FName& RowName : RowNames)
	{
		FShopItemTable Row;
		if (!TableMgr->GetShopItemRow(RowName, Row))
		{
			continue;
		}

		UShopItemCardWidget* Card = CreateWidget<UShopItemCardWidget>(this, CardClass);
		if (!Card)
		{
			continue;
		}

		Card->InitCard(RowName, Row);
		Card->OnPurchaseRequested.AddUObject(this, &UShopPanelWidget::HandlePurchaseRequested);

		if (UUniformGridSlot* GridSlot = ItemGrid->AddChildToUniformGrid(Card, Index / Columns, Index % Columns))
		{
			// 이름이 두 줄인 카드가 칸을 키워도 같은 탭의 카드 높이를 맞춘다(버튼은 카드 바닥에 붙어 있다)
			GridSlot->SetVerticalAlignment(VAlign_Fill);
		}
		Card->PlayEntrance(0.05f + Index * 0.045f);
		Cards.Add(Card);
		++Index;
	}

	RefreshAllCardStates();
}

void UShopPanelWidget::RefreshAllCardStates()
{
	UShopManagerSubsystem* ShopMgr = GetGameInstance()->GetSubsystem<UShopManagerSubsystem>();
	if (!ShopMgr)
	{
		return;
	}

	const bool bServerEconomy = UCGDevSettings::IsServerEconomy();
	for (UShopItemCardWidget* Card : Cards)
	{
		if (Card)
		{
			// 재화 방송은 Money 가 오를 때마다(초 단위) 온다 — 잔여·구매 가능이 그대로면 문구·버튼을 다시 입히지 않는다
			const int32 RemainingCount = ShopMgr->GetRemainingCount(Card->GetRowName());
			const bool bCanAfford = ShopMgr->CanAfford(Card->GetRowName());
			if (!Card->IsShowingState(RemainingCount, bCanAfford))
			{
				Card->RefreshState(RemainingCount, bCanAfford);
			}
			if (bServerEconomy)
			{
				// 응답을 기다리는 상품은 다시 누를 수 없게 잠근다(같은 상품 이중 구매 방지)
				Card->SetIsEnabled(!ShopMgr->IsRowPurchasePending(Card->GetRowName()));
			}
		}
	}
}

void UShopPanelWidget::HandlePurchaseRequested(FName RowName)
{
	UGameInstance* GI = GetGameInstance();
	UShopManagerSubsystem* ShopMgr = GI->GetSubsystem<UShopManagerSubsystem>();
	UTableManagerSubsystem* TableMgr = GI->GetSubsystem<UTableManagerSubsystem>();
	UUIManagerSubsystem* UIMgr = GI->GetSubsystem<UUIManagerSubsystem>();
	if (!ShopMgr || !TableMgr || !UIMgr)
	{
		return;
	}
	if (UCGDevSettings::IsServerEconomy() && ShopMgr->IsPurchasePending())
	{
		// 서버 구매는 한 번에 한 건 ― 앞 구매가 확정돼야 다음 구매의 Money 확인이 맞는다
		UIMgr->ShowRejectNotification(NSLOCTEXT("Shop", "PurchaseBusy", "이전 구매를 처리하고 있습니다."));
		return;
	}
	FShopItemTable TicketRow;
	if (TableMgr->GetShopItemRow(RowName, TicketRow) && EquipmentTicketShopRules::IsTicket(TicketRow.Item))
	{
		FEquipmentTicketShopRequest Request;
		FEquipmentTicketShopQuote Quote;
		FName Error;
		if (!ShopMgr->PrepareEquipmentTicketPurchase(RowName, Request, Quote, Error) || !Quote.bCanAfford || Quote.RemainingCount == 0)
		{
			UIMgr->ShowNotification(NSLOCTEXT("Shop", "TicketUnavailable", "재화 또는 구매 가능 횟수를 확인해 주세요."), 3.f, ENotificationType::Failed);
			RefreshAllCardStates();
			return;
		}
		const auto* Items = GI->GetSubsystem<UItemInventoryManager>();
		const int32 Held = Items ? Items->GetItemCount(Quote.Item) : 0;
		bool bCurrencyFound = false;
		const FResourceInfo Currency = TableMgr->GetResourceInfo(Quote.Currency == EShopCurrency::Money ? EResourceType::Money : EResourceType::Diamond, bCurrencyFound);
		if (Quote.Price > 0 && !bCurrencyFound) { UE_LOG(LogTemp, Warning, TEXT("Ticket shop currency display missing")); return; }
		const FText Cost = Quote.Price == 0 ? NSLOCTEXT("Shop", "TicketFree", "무료")
			: FText::Format(NSLOCTEXT("Shop", "TicketCurrencyCost", "{0} {1}개 사용"), Currency.DisplayName, FText::AsNumber(Quote.Price));
		UIMgr->ShowConfirmDialog(NSLOCTEXT("Shop", "TicketPurchaseTitle", "상자 구매 확인"),
			FText::Format(NSLOCTEXT("Shop", "TicketPurchaseQuote", "{0} {1}개\n{2}\n보유 {3}개 → {4}개"),
				GetItemTypeDisplayName(Quote.Item), FText::AsNumber(Quote.Quantity), Cost, FText::AsNumber(Held), FText::AsNumber(static_cast<int64>(Held) + Quote.Quantity)),
			FSimpleDelegate::CreateUObject(this, &ThisClass::ConfirmEquipmentTicketPurchase, Request),
			FSimpleDelegate(), EConfirmDialogIcon::Info);
		return;
	}

	if (!ShopMgr->CanAfford(RowName))
	{
		if (USoundManagerSubsystem* SM = GI->GetSubsystem<USoundManagerSubsystem>())
		{
			SM->PlayUISound(CGUISoundTags::PurchaseFail);
		}
		UIMgr->ShowNotification(NSLOCTEXT("Shop", "NotEnough", "재화가 부족합니다"), 3.0f, ENotificationType::Failed);
		return;
	}

	FShopItemTable Row;
	if (!TableMgr->GetShopItemRow(RowName, Row))
	{
		return;
	}

	UIMgr->ShowConfirmDialog(
		NSLOCTEXT("Shop", "PurchaseTitle", "구매 확인"),
		FText::Format(NSLOCTEXT("Shop", "PurchaseMsg", "{0}|hpp(을,를) 구매하시겠습니까?"), Row.DisplayName),
		FSimpleDelegate::CreateUObject(this, &UShopPanelWidget::ConfirmPurchase, RowName),
		FSimpleDelegate(), EConfirmDialogIcon::Info);
}

void UShopPanelWidget::ConfirmPurchase(FName RowName)
{
	if (UCGDevSettings::IsServerEconomy())
	{
		StartServerPurchase(RowName);
		return;
	}

	UGameInstance* GI = GetGameInstance();
	UShopManagerSubsystem* ShopMgr = GI->GetSubsystem<UShopManagerSubsystem>();
	USoundManagerSubsystem* SM = GI->GetSubsystem<USoundManagerSubsystem>();

	if (ShopMgr && ShopMgr->PurchaseItem(RowName))
	{
		if (SM)
		{
			SM->PlayUISound(CGUISoundTags::PurchaseSuccess);
		}

		// 구매 펀치 + 결제 재화 칩 범프
		for (UShopItemCardWidget* Card : Cards)
		{
			if (Card && Card->GetRowName() == RowName)
			{
				Card->PlayPurchasePunch();
				break;
			}
		}
	}
	else
	{
		if (SM)
		{
			SM->PlayUISound(CGUISoundTags::PurchaseFail);
		}
		// 확인 창이 떠 있는 사이 한도·잔액이 바뀌었다 ― 소리만 나면 버튼이 죽은 줄 안다
		ShopPanelNotifyLocalPurchaseFailure(GI, ShopMgr, RowName);
		RefreshAllCardStates();
	}
	// 카드 상태는 OnShopStockChanged/OnResourceChanged 경유로 갱신됨
}

void UShopPanelWidget::StartServerPurchase(FName RowName)
{
	UGameInstance* GI = GetGameInstance();
	UShopManagerSubsystem* ShopMgr = GI->GetSubsystem<UShopManagerSubsystem>();
	UUIManagerSubsystem* UIMgr = GI->GetSubsystem<UUIManagerSubsystem>();
	if (!ShopMgr)
	{
		return;
	}

	FName RejectCode;
	if (ShopMgr->RequestPurchase(RowName, RejectCode))
	{
		RefreshAllCardStates();
		return;
	}

	if (USoundManagerSubsystem* SM = GI->GetSubsystem<USoundManagerSubsystem>())
	{
		SM->PlayUISound(CGUISoundTags::PurchaseFail);
	}
	if (UIMgr)
	{
		if (RejectCode.IsNone())
		{
			UIMgr->ShowRejectNotification(NSLOCTEXT("Shop", "PurchaseBusy", "이전 구매를 처리하고 있습니다."));
		}
		// 잠긴 상품 거절(NOT_CLAIMABLE)은 해금 레벨을 알린다
		else if (RejectCode != CloudErr::NotClaimable || !ShopPanelTryNotifyLocked(GI, ShopMgr, RowName))
		{
			// 부족 코드만 상품 문구, 나머지(연결·한도·카탈로그)는 DT_CloudErrorText 문구
			UIMgr->NotifyCloudOpFailureWithText(RejectCode, NSLOCTEXT("Shop", "NotEnough", "재화가 부족합니다"));
		}
	}
	RefreshAllCardStates();
}

void UShopPanelWidget::HandlePurchaseCompleted(const FShopPurchaseOutcome& Outcome)
{
	UGameInstance* GI = GetGameInstance();
	USoundManagerSubsystem* SM = GI ? GI->GetSubsystem<USoundManagerSubsystem>() : nullptr;
	UUIManagerSubsystem* UIMgr = GI ? GI->GetSubsystem<UUIManagerSubsystem>() : nullptr;

	if (Outcome.bOk)
	{
		if (SM)
		{
			SM->PlayUISound(CGUISoundTags::PurchaseSuccess);
		}
		for (UShopItemCardWidget* Card : Cards)
		{
			if (Card && Card->GetRowName() == Outcome.RowName)
			{
				Card->PlayPurchasePunch();
				break;
			}
		}
	}
	else if (Outcome.bPending)
	{
		// 실패로 단정하면 다시 사서 두 번 결제될 수 있다 ― 확인 중임을 알리고 카드는 잠근 채 둔다
		if (UIMgr)
		{
			UIMgr->ShowNotification(NSLOCTEXT("Shop", "PurchasePending", "구매 결과를 확인하고 있습니다. 확인되면 자동으로 반영됩니다."),
				3.0f, ENotificationType::Warning);
		}
	}
	else
	{
		if (SM)
		{
			SM->PlayUISound(CGUISoundTags::PurchaseFail);
		}
		if (UIMgr)
		{
			UIMgr->NotifyCloudOpFailureWithText(Outcome.Code, NSLOCTEXT("Shop", "NotEnough", "재화가 부족합니다"));
		}
	}

	RefreshAllCardStates();
	RefreshCurrencyChips();
	UpdateInfoText();
}

void UShopPanelWidget::RefreshCurrencyChips()
{
	UResourceItemManager* ResourceMgr = GetGameInstance()->GetSubsystem<UResourceItemManager>();
	if (!ResourceMgr)
	{
		return;
	}

	if (UIE_Resource_Money)
	{
		UIE_Resource_Money->SetOwnedValue(ResourceMgr->GetResourceAmount(EResourceType::Money));
	}
	if (UIE_Resource_Diamond)
	{
		UIE_Resource_Diamond->SetValue(ResourceMgr->GetResourceAmount(EResourceType::Diamond));
	}
}

void UShopPanelWidget::UpdateInfoText()
{
	if (!InfoText)
	{
		return;
	}

	if (RefillTicketType != EItemType::None && CurrentTab == EShopTab::Diamond)
	{
		const auto* Items = GetGameInstance()->GetSubsystem<UItemInventoryManager>();
		InfoText->SetText(FText::Format(NSLOCTEXT("Shop", "EquipmentReturn", "{0} · 보유 {1}개 / 필요 {2}개 · 닫으면 이전 뽑기로 돌아갑니다"),
			GetItemTypeDisplayName(RefillTicketType), FText::AsNumber(Items ? Items->GetItemCount(RefillTicketType) : 0), FText::AsNumber(RefillRequiredCount)));
		InfoText->SetVisibility(ESlateVisibility::HitTestInvisible);
		return;
	}
	switch (CurrentTab)
	{
	case EShopTab::Daily:
	{
		if (UShopManagerSubsystem* ShopMgr = GetGameInstance()->GetSubsystem<UShopManagerSubsystem>())
		{
			const FTimespan Remain = ShopMgr->GetTimeUntilDailyReset();
			InfoText->SetText(FText::Format(NSLOCTEXT("Shop", "DailyReset", "다음 초기화까지 {0}시간 {1}분"),
				FText::AsNumber(Remain.GetHours()), FText::AsNumber(Remain.GetMinutes())));
		}
		InfoText->SetVisibility(ESlateVisibility::HitTestInvisible);
		break;
	}
	case EShopTab::Weekly:
		InfoText->SetText(NSLOCTEXT("Shop", "WeeklyReset", "매주 월요일 00:00 초기화"));
		InfoText->SetVisibility(ESlateVisibility::HitTestInvisible);
		break;
	case EShopTab::Mileage:
	{
		URecruitmentManagerSubsystem* RecruitMgr = GetGameInstance()->GetSubsystem<URecruitmentManagerSubsystem>();
		const FText HeldPoints = FText::AsNumber(RecruitMgr ? RecruitMgr->GetMileagePoints() : 0);
		const FGachaPityRuleRow* PremiumRule = RecruitMgr ? RecruitMgr->GetPityRule(EGachaTier::Premium) : nullptr;
		if (!PremiumRule)
		{
			UE_LOG(LogTemp, Warning, TEXT("[ShopPanel] DT_GachaPityRule Recruit_Premium 행 없음 ― 적립 안내를 뺍니다"));
		}
		if (PremiumRule && PremiumRule->MileagePerPull > 0)
		{
			InfoText->SetText(FText::Format(NSLOCTEXT("Shop", "MileageHeld", "보유 마일리지 {0}pt (프리미엄 채용 1회당 {1}pt 적립)"),
				HeldPoints, FText::AsNumber(PremiumRule->MileagePerPull)));
		}
		else
		{
			// MileagePerPull 0 = 적립 없음(의도된 값)이라 경고 없이 안내만 뺀다
			InfoText->SetText(FText::Format(NSLOCTEXT("Shop", "MileageHeldOnly", "보유 마일리지 {0}pt"), HeldPoints));
		}
		InfoText->SetVisibility(ESlateVisibility::HitTestInvisible);
		break;
	}
	default:
		InfoText->SetVisibility(ESlateVisibility::Collapsed);
		break;
	}
}

void UShopPanelWidget::HandleStockChanged()
{
	RefreshAllCardStates();
	UpdateInfoText();
}

void UShopPanelWidget::HandleResourceChanged(EResourceType Type, int64 NewValue)
{
	if (Type == EResourceType::Money || Type == EResourceType::Diamond)
	{
		RefreshCurrencyChips();
		RefreshAllCardStates();
	}
}

void UShopPanelWidget::HandleMileageChanged(int32 NewPoints)
{
	if (CurrentTab == EShopTab::Mileage)
	{
		UpdateInfoText();
		RefreshAllCardStates();
	}
}

void UShopPanelWidget::OnCloseButtonClicked()
{
	CloseWithAnimation();
}

UWidget* UShopPanelWidget::GetCloseButtonWidget() const
{
	return PanelHeader ? PanelHeader->GetCloseButton() : nullptr;
}

void UShopPanelWidget::SetEquipmentTicketContext(EItemType TicketType, int32 RequiredCount)
{
	if (!EquipmentTicketShopRules::IsTicket(TicketType)) return;
	RefillTicketType = TicketType;
	RefillRequiredCount = RequiredCount;
	SetInitialTab(EShopTab::Diamond);
	RebuildGrid();
	UpdateInfoText();
}

void UShopPanelWidget::ConfirmEquipmentTicketPurchase(FEquipmentTicketShopRequest Request)
{
	if (UCGDevSettings::IsServerEconomy())
	{
		// 서버 경제의 장비권은 일반 상품과 같은 /shop/purchase 다 ― 로컬 영수증 요청은 쓰지 않는다
		StartServerPurchase(Request.RowName);
		return;
	}

	auto* Shop = GetGameInstance()->GetSubsystem<UShopManagerSubsystem>();
	if (!Shop) return;
	const auto Result = Shop->PurchaseEquipmentTickets(Request);
	if (auto* Sound = GetGameInstance()->GetSubsystem<USoundManagerSubsystem>()) Sound->PlayUISound(Result.bCommitted ? CGUISoundTags::PurchaseSuccess : CGUISoundTags::PurchaseFail);
	if (Result.bCommitted)
	{
		for (auto* Card : Cards) if (Card && Card->GetRowName() == Request.RowName) { Card->PlayPurchasePunch(); break; }
		// 지출 눌림이 칩 쪽에서 나가므로 여기서 확대를 걸지 않는다
	}
	else if (auto* UI = GetGameInstance()->GetSubsystem<UUIManagerSubsystem>())
	{
		if (Result.ErrorCode == TEXT("SaveFailed"))
		{
			// 공용 확인 창은 콜백이 새로 연 창을 닫지 않으므로 같은 콜백 안에서 바로 다시 묻는다
			UI->ShowConfirmDialog(NSLOCTEXT("Shop", "TicketRetryTitle", "구매 저장 실패"),
				NSLOCTEXT("Shop", "TicketRetry", "재화는 사용되지 않았습니다. 같은 구매를 다시 시도할까요?"),
				FSimpleDelegate::CreateUObject(this, &ThisClass::ConfirmEquipmentTicketPurchase, Request),
				FSimpleDelegate(), EConfirmDialogIcon::Info);
		}
		else UI->ShowNotification(NSLOCTEXT("Shop", "TicketChanged", "상품 조건 또는 보유 재화가 변경되었습니다. 구매 내용을 다시 확인해 주세요."), 3.f, ENotificationType::Failed);
	}
	RefreshAllCardStates(); RefreshCurrencyChips(); UpdateInfoText();
}
