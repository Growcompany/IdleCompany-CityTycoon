#include "UI/Panel/CityMapPanelWidget.h"

#include "CommonListView.h"
#include "CommonTextBlock.h"
#include "Components/Button.h"
#include "Components/Image.h"
#include "Components/Widget.h"
#include "Data/CityMapConfig.h"
#include "Global/GlobalUtilFunctions.h"
#include "Groups/CommonButtonGroupBase.h"
#include "Manager/CityAcquisitionManager.h"
#include "Manager/CityMapSubsystem.h"
#include "Manager/MissionManagerSubsystem.h"
#include "Manager/ResourceItemManager.h"
#include "Manager/TableManagerSubsystem.h"
#include "Manager/UIManagerSubsystem.h"
#include "Player/MainMapPlayerController.h"
#include "Table/CompanyInfoTable.h"
#include "UI/Element/Buttons/CloseButtonWidget.h"
#include "UI/Element/Buttons/ButtonWidget.h"
#include "UI/Element/CityMap/CityMapRowWidget.h"
#include "UI/Element/CityMap/CityMapViewWidget.h"
#include "UI/UIBase.h"
#include "TimerManager.h"
#include "Engine/GameInstance.h"
#include "Engine/World.h"
#include "GameFramework/InputSettings.h"

namespace
{
	int32 LastOpenedTabIndex = 0;
	const FLinearColor AffordablePriceInk = FLinearColor::FromSRGBColor(FColor(164, 238, 116));
	const FLinearColor ShortPriceInk = FLinearColor::FromSRGBColor(FColor(255, 138, 126));
	const FLinearColor ClearedCompanyInk = FLinearColor::FromSRGBColor(FColor(139, 149, 165));
	const FLinearColor ClearedCompanyPlate = FLinearColor::FromSRGBColor(FColor(89, 96, 108));

	FLinearColor CityMapPlotStateInk(const UCityMapConfig* Config, ECityMapPlotState State)
	{
		if (!Config) return FLinearColor::White;
		switch (State)
		{
		case ECityMapPlotState::Mine: return Config->MineLine;
		case ECityMapPlotState::Buyable: return Config->BuyLine;
		case ECityMapPlotState::NeedsClearing: return Config->OccLine;
		}
		return FLinearColor::White;
	}

	FLinearColor CityMapCompanyPlate(const UCityMapConfig* Config, EAcqState State)
	{
		if (!Config) return FLinearColor::White;
		switch (State)
		{
		case EAcqState::NotAcquired: return Config->PinNotAcquired;
		case EAcqState::Milking: return Config->PinMilking;
		case EAcqState::Depleted: return Config->PinDepleted;
		case EAcqState::Cleared: return ClearedCompanyPlate;
		}
		return FLinearColor::White;
	}

	FLinearColor CityMapCompanyStateInk(const UCityMapConfig* Config, EAcqState State)
	{
		if (State == EAcqState::Depleted) return ShortPriceInk;
		if (State == EAcqState::Cleared) return ClearedCompanyInk;
		return CityMapCompanyPlate(Config, State);
	}

	void ApplyCityMapLegendColors(UImage* Chip, FLinearColor Fill, const FLinearColor& Line)
	{
		if (!Chip) return;
		Fill.A = 1.f;
		FSlateBrush ChipBrush = Chip->GetBrush();
		ChipBrush.TintColor = FSlateColor(Fill);
		ChipBrush.OutlineSettings.Color = FSlateColor(Line);
		Chip->SetBrush(ChipBrush);
	}

	FText Amount(int64 Value)
	{
		return UGlobalUtilFunctions::FormatKoreanUnitsDetailed(Value, 2);
	}

	// 인수 창과 같은 값 — 인수 전 회사는 실제로 낼 금액(튜토리얼 첫 인수가 무료면 0)으로 가격·부족 판정을 한다
	int64 CompanyPayCost(const UCityAcquisitionManager* Acquisitions, const FCityMapCompanyView& Company)
	{
		return Acquisitions && Company.State == EAcqState::NotAcquired
			? Acquisitions->GetEffectiveAcquisitionCost(Company.Key) : Company.Cost;
	}

	FText CompanyPriceText(const FCityMapCompanyView& Company, int64 PayCost)
	{
		return PayCost <= 0 && Company.Cost > 0 ? NSLOCTEXT("CityMap", "TutorialFreeAcquire", "무료") : Amount(PayCost);
	}

	FText PlotName(const FCityMapPlotView& Plot)
	{
		if (Plot.Label.IsEmpty()) return FText::GetEmpty();
		if (Plot.PlotId == FName(TEXT("WPO_01"))) return Plot.Label;
		return FText::Format(NSLOCTEXT("CityMap", "PlotNameFormat", "{0} 부지"), Plot.Label);
	}

	void SetTextOrCollapse(UCommonTextBlock* TextWidget, const FText& Value)
	{
		if (!TextWidget) return;
		TextWidget->SetText(Value);
		TextWidget->SetVisibility(Value.IsEmpty() ? ESlateVisibility::Collapsed : ESlateVisibility::HitTestInvisible);
	}

	FText CountWithUnit(int32 Count, const FText& Unit)
	{
		return FText::Format(NSLOCTEXT("CityMap", "CountWithUnit", "{0}{1}"), FText::AsNumber(Count), Unit);
	}
}

UCityMapPanelWidget::UCityMapPanelWidget()
{
	bIsBackHandler = true;
}

TOptional<FUIInputConfig> UCityMapPanelWidget::GetDesiredInputConfig() const
{
	return FUIInputConfig(ECommonInputMode::Menu, EMouseCaptureMode::NoCapture);
}

bool UCityMapPanelWidget::IsCompanyTabActive() const
{
	return IsActivated() && CurrentTabIndex == 1;
}

bool UCityMapPanelWidget::IsAllFilterActive() const
{
	return IsActivated() && CurrentFilterIndex == 0;
}

bool UCityMapPanelWidget::HasPickedCompany(int32 Key) const
{
	return Key != 0 && IsCompanyTabActive() && SelectedCompanyKey == Key && PickedCompanyKey == Key;
}

UWidget* UCityMapPanelWidget::GetCompanyTabGuideTarget() const
{
	return IsActivated() && CompanyTabButton && CompanyTabButton->IsVisible() && CompanyTabButton->GetIsEnabled()
		? CompanyTabButton.Get() : nullptr;
}

UWidget* UCityMapPanelWidget::GetAllFilterGuideTarget() const
{
	return IsCompanyTabActive() && FilterButton0 && FilterButton0->IsVisible() && FilterButton0->GetIsEnabled()
		? FilterButton0.Get() : nullptr;
}

UWidget* UCityMapPanelWidget::GetCompanyRowGuideTarget(int32 Key) const
{
	if (!IsCompanyTabActive() || !ListView || Key == 0) return nullptr;
	for (UCityMapRowItem* RowItem : RowItems)
	{
		if (!RowItem || !RowItem->bCompany || RowItem->CompanyKey != Key) continue;
		UCityMapRowWidget* Entry = ListView->GetEntryWidgetFromItem<UCityMapRowWidget>(RowItem);
		return Entry && Entry->IsVisible() && Entry->GetIsEnabled() ? Entry : nullptr;
	}
	return nullptr;
}

UWidget* UCityMapPanelWidget::GetGoGuideTarget() const
{
	return IsCompanyTabActive() && GoButton && GoButton->IsVisible() && GoButton->GetIsEnabled()
		? GoButton.Get() : nullptr;
}

UWidget* UCityMapPanelWidget::GetCloseButtonWidget() const
{
	return IsActivated() && CloseButton && CloseButton->IsVisible() && CloseButton->GetIsEnabled()
		? CloseButton.Get() : nullptr;
}

void UCityMapPanelWidget::ScrollCompanyIntoView(int32 Key)
{
	if (!IsCompanyTabActive() || !ListView || Key == 0) return;
	for (UCityMapRowItem* RowItem : RowItems)
	{
		if (RowItem && RowItem->bCompany && RowItem->CompanyKey == Key)
		{
			ListView->RequestScrollItemIntoView(RowItem);
			return;
		}
	}
}

void UCityMapPanelWidget::NativeConstruct()
{
	Super::NativeConstruct();
	FlyGate = MakeShared<FCityMapFlyGate>();

	TabGroup = NewObject<UCommonButtonGroupBase>(this);
	TabGroup->SetSelectionRequired(true);
	for (UCommonButtonBase* TabButton : { PlotTabButton.Get(), CompanyTabButton.Get() })
	{
		if (!TabButton) continue;
		TabButton->SetIsSelectable(true);
		TabGroup->AddWidget(TabButton);
	}
	TabGroup->OnSelectedButtonBaseChanged.AddDynamic(this, &UCityMapPanelWidget::HandleTabChanged);
	CurrentTabIndex = FMath::Clamp(LastOpenedTabIndex, 0, 1);
	// 기억한 탭을 되살리는 것은 클릭이 아니다 — 창이 열릴 때 탭 누름 소리가 겹치지 않게 무음으로 고른다
	TabGroup->SelectButtonAtIndex(CurrentTabIndex, /*bAllowSound=*/false);

	FilterGroup = NewObject<UCommonButtonGroupBase>(this);
	FilterGroup->SetSelectionRequired(true);
	for (UCommonButtonBase* FilterButton : { FilterButton0.Get(), FilterButton1.Get(), FilterButton2.Get() })
	{
		if (!FilterButton) continue;
		FilterButton->SetIsSelectable(true);
		FilterGroup->AddWidget(FilterButton);
	}
	FilterGroup->OnSelectedButtonBaseChanged.AddDynamic(this, &UCityMapPanelWidget::HandleFilterChanged);
	FilterGroup->SelectButtonAtIndex(0, /*bAllowSound=*/false);

	CloseButton->OnCloseClicked.AddDynamic(this, &UCityMapPanelWidget::HandleCloseClicked);
	BackgroundBtn->OnClicked.AddDynamic(this, &UCityMapPanelWidget::HandleBackgroundClicked);
	ZoomInButton->OnClicked().AddUObject(this, &UCityMapPanelWidget::HandleZoomIn);
	ZoomOutButton->OnClicked().AddUObject(this, &UCityMapPanelWidget::HandleZoomOut);
	HomeButton->OnClicked().AddUObject(this, &UCityMapPanelWidget::HandleHome);
	GoButton->OnClicked().AddUObject(this, &UCityMapPanelWidget::HandleGo);
	MapView->OnPicked.AddUObject(this, &UCityMapPanelWidget::HandleMapPicked);

	ListView->SetSelectionMode(ESelectionMode::Single);
	ListView->OnItemSelectionChanged().AddUObject(this, &UCityMapPanelWidget::HandleListSelection);
	ListView->OnEntryWidgetGenerated().AddUObject(this, &UCityMapPanelWidget::HandleEntryGenerated);
	TitleText->SetText(NSLOCTEXT("CityMap", "Title", "도시 지도"));
	UpdateFilterLabels();
}

void UCityMapPanelWidget::NativeDestruct()
{
	CancelPendingGo();
	if (TabGroup)
	{
		TabGroup->OnSelectedButtonBaseChanged.RemoveAll(this);
		TabGroup->SetSelectionRequired(false);
		TabGroup->RemoveAll();
		TabGroup = nullptr;
	}
	if (FilterGroup)
	{
		FilterGroup->OnSelectedButtonBaseChanged.RemoveAll(this);
		FilterGroup->SetSelectionRequired(false);
		FilterGroup->RemoveAll();
		FilterGroup = nullptr;
	}
	if (CloseButton) CloseButton->OnCloseClicked.RemoveAll(this);
	if (BackgroundBtn) BackgroundBtn->OnClicked.RemoveAll(this);
	for (UCommonButtonBase* ActionButton : { ZoomInButton.Get(), ZoomOutButton.Get(), HomeButton.Get(), GoButton.Get() })
	{
		if (ActionButton) ActionButton->OnClicked().RemoveAll(this);
	}
	if (MapView) MapView->OnPicked.RemoveAll(this);
	if (ListView)
	{
		ListView->OnItemSelectionChanged().RemoveAll(this);
		ListView->OnEntryWidgetGenerated().RemoveAll(this);
		for (UUserWidget* Entry : ListView->GetDisplayedEntryWidgets())
		{
			if (UCityMapRowWidget* Row = Cast<UCityMapRowWidget>(Entry)) Row->OnRowClicked.RemoveAll(this);
		}
	}
	Super::NativeDestruct();
}

void UCityMapPanelWidget::NativeOnActivated()
{
	Super::NativeOnActivated();
	CancelPendingGo();
	if (AMainMapPlayerController* MainPC = Cast<AMainMapPlayerController>(GetOwningPlayer()))
	{
		if (MainPC->GetCurrentInputMode() != EInputMode::UI) MainPC->GoToUIMode();
	}
	FlyGate = MakeShared<FCityMapFlyGate>();
	SelectedPlotId = NAME_None;
	SelectedCompanyKey = 0;
	PickedCompanyKey = 0;
	CurrentFilterIndex = 0;
	// 다시 열 때 필터를 처음으로 돌리는 것은 클릭이 아니다 — 무음으로 고른다
	if (FilterGroup) FilterGroup->SelectButtonAtIndex(0, /*bAllowSound=*/false);

	MapSubsystem = GetMapSubsystem();
	if (MapSubsystem.IsValid()) MapSubsystem->OnChanged.AddUObject(this, &UCityMapPanelWidget::HandleMapChanged);
	if (const UGameInstance* GameInst = GetGameInstance())
	{
		if (const UTableManagerSubsystem* Tables = GameInst->GetSubsystem<UTableManagerSubsystem>())
		{
			if (const UCityMapConfig* Config = Tables->GetCityMapConfig())
			{
				MapView->SetView(Config->BigMapDefaultCenter, Config->BigMapDefaultWorldWidth);
				ApplyCityMapLegendColors(LegendChip0, Config->MineFill, Config->MineLine);
				ApplyCityMapLegendColors(LegendChip1, Config->BuyFill, Config->BuyLine);
				ApplyCityMapLegendColors(LegendChip2, Config->OccFill, Config->OccLine);
			}
		}
	}
	RefreshList(true);
}

void UCityMapPanelWidget::NativeOnDeactivated()
{
	CancelPendingGo();
	if (MapSubsystem.IsValid()) MapSubsystem->OnChanged.RemoveAll(this);
	MapSubsystem.Reset();
	if (AMainMapPlayerController* MainPC = Cast<AMainMapPlayerController>(GetOwningPlayer()))
	{
		if (MainPC->GetCurrentInputMode() == EInputMode::UI) MainPC->GoToNormalMode();
	}
	Super::NativeOnDeactivated();
}

bool UCityMapPanelWidget::NativeOnHandleBackAction()
{
	if (!CGBackNav::IsTopWindow(*this)) return CGBackNav::ForwardToTopWindow(*this);
	if (!CGBackNav::IsBlockedByGuide(*this, CloseButton))
	{
		CancelPendingGo();
		CloseWithAnimation();
	}
	return true;
}

void UCityMapPanelWidget::HandleTabChanged(UCommonButtonBase* /*Button*/, int32 ButtonIndex)
{
	CancelPendingGo();
	CurrentTabIndex = ButtonIndex;
	LastOpenedTabIndex = ButtonIndex;
	if (!bPickingMapTarget)
	{
		CurrentFilterIndex = 0;
		// 필터 초기화는 탭 변경을 따라오는 선택이라 클릭이 아니다 — 탭 클릭음에 소리를 한 번 더 겹치지 않게 무음
		if (FilterGroup) FilterGroup->SelectButtonAtIndex(0, /*bAllowSound=*/false);
	}
	UpdateFilterLabels();
	if (IsActivated()) RefreshList(false);
}

void UCityMapPanelWidget::HandleFilterChanged(UCommonButtonBase* /*Button*/, int32 ButtonIndex)
{
	CancelPendingGo();
	CurrentFilterIndex = ButtonIndex;
	if (IsActivated()) RefreshList(false);
}

void UCityMapPanelWidget::HandleCloseClicked() { CancelPendingGo(); CloseWithAnimation(); }
void UCityMapPanelWidget::HandleBackgroundClicked() { CancelPendingGo(); CloseWithAnimation(); }
void UCityMapPanelWidget::HandleZoomIn() { if (MapView) MapView->ZoomBy(0.78f); }
void UCityMapPanelWidget::HandleZoomOut() { if (MapView) MapView->ZoomBy(1.f / 0.78f); }
void UCityMapPanelWidget::HandleHome() { if (MapView) MapView->CenterOnCamera(); }

void UCityMapPanelWidget::HandleGo()
{
	if (!FlyGate.IsValid() || !FlyGate->TryBegin()) return;
	if (!MapSubsystem.IsValid()) { FlyGate->Reset(); return; }

	const bool bCompany = CurrentTabIndex == 1;
	const FName PlotId = SelectedPlotId;
	const int32 CompanyKey = SelectedCompanyKey;
	const bool bPickedCompany = bCompany && HasPickedCompany(CompanyKey);
	FText TargetName;
	if (bCompany)
	{
		const FCityMapCompanyView* Company = MapSubsystem->GetCompanies().FindByPredicate(
			[CompanyKey](const FCityMapCompanyView& Candidate) { return Candidate.Key == CompanyKey; });
		if (!Company || !Company->bHasAnchor) { FlyGate->Reset(); return; }
		TargetName = Company->Name;
	}
	else
	{
		const FCityMapPlotView* Plot = MapSubsystem->GetPlots().FindByPredicate(
			[PlotId](const FCityMapPlotView& Candidate) { return Candidate.PlotId == PlotId; });
		if (!Plot) { FlyGate->Reset(); return; }
		TargetName = PlotName(*Plot);
	}

	const TWeakObjectPtr<UCityMapSubsystem> WeakMap = MapSubsystem;
	const TWeakObjectPtr<UGameInstance> WeakGameInstance = GetGameInstance();
	UUIManagerSubsystem* UIMgr = GetGameInstance() ? GetGameInstance()->GetSubsystem<UUIManagerSubsystem>() : nullptr;
	const TWeakObjectPtr<UUIManagerSubsystem> WeakUI = UIMgr;
	const TSharedRef<FCityMapFlyGate> QueuedGate = FlyGate.ToSharedRef();
	UWorld* MapWorld = GetWorld();
	if (!MapWorld) { FlyGate->Reset(); return; }
	bGoWaitingToClose = true;
	// 프로젝트의 연속 클릭 판정 시간 동안 모달이 두 번째 입력을 흡수한 다음 게임 입력으로 돌려준다.
	MapWorld->GetTimerManager().SetTimer(GoCloseDelayHandle,
		FTimerDelegate::CreateWeakLambda(this,
			[this, QueuedGate, WeakMap, WeakUI, WeakGameInstance, bCompany, bPickedCompany, PlotId, CompanyKey, TargetName]()
			{
				if (!IsActivated()) return;
				UWorld* ActiveWorld = GetWorld();
				if (!ActiveWorld) return;
				bGoWaitingToClose = false;
				DeactivateWidget();
				ActiveWorld->GetTimerManager().SetTimerForNextTick(FTimerDelegate::CreateLambda(
					[QueuedGate, WeakMap, WeakUI, WeakGameInstance, bCompany, bPickedCompany, PlotId, CompanyKey, TargetName]()
					{
						QueuedGate->Dispatch(
							[WeakMap, bCompany, PlotId, CompanyKey]()
							{
								UCityMapSubsystem* Map = WeakMap.Get();
								return Map && Map->IsActive() && (bCompany ? Map->FlyToCompany(CompanyKey) : Map->FlyToPlot(PlotId));
							},
							[WeakUI, WeakGameInstance, bPickedCompany, CompanyKey, TargetName]()
							{
								if (bPickedCompany)
								{
									if (UGameInstance* GameInstance = WeakGameInstance.Get())
									{
										if (UMissionManagerSubsystem* Missions = GameInstance->GetSubsystem<UMissionManagerSubsystem>())
										{
											Missions->NotifyCityMapCompanyLocated(CompanyKey);
										}
									}
								}
								if (UUIManagerSubsystem* UI = WeakUI.Get())
								{
									UI->ShowNotification(FText::Format(NSLOCTEXT("CityMap", "FlyToast", "{0} 쪽으로 이동했습니다"), TargetName), 2.2f, ENotificationType::Normal);
								}
							});
					}));
			}), FMath::Max(GetDefault<UInputSettings>()->DoubleClickTime, KINDA_SMALL_NUMBER), false);
}

void UCityMapPanelWidget::CancelPendingGo()
{
	if (!bGoWaitingToClose) return;
	bGoWaitingToClose = false;
	if (UWorld* MapWorld = GetWorld()) MapWorld->GetTimerManager().ClearTimer(GoCloseDelayHandle);
	if (FlyGate.IsValid()) FlyGate->Reset();
}

void UCityMapPanelWidget::HandleMapPicked(FName PlotId, int32 CompanyKey)
{
	CancelPendingGo();
	TGuardValue<bool> PickingMapTargetGuard(bPickingMapTarget, true);
	if (CompanyKey != 0)
	{
		if (TabGroup) TabGroup->SelectButtonAtIndex(1);
		const bool bVisible = RowItems.ContainsByPredicate([CompanyKey](const TObjectPtr<UCityMapRowItem>& RowItem)
		{
			return RowItem && RowItem->bCompany && RowItem->CompanyKey == CompanyKey;
		});
		if (!bVisible && CurrentFilterIndex != 0 && FilterGroup) FilterGroup->SelectButtonAtIndex(0);
		SelectCompany(CompanyKey, true);
		if (SelectedCompanyKey == CompanyKey) PickedCompanyKey = CompanyKey;
	}
	else if (!PlotId.IsNone())
	{
		if (TabGroup) TabGroup->SelectButtonAtIndex(0);
		const bool bVisible = RowItems.ContainsByPredicate([PlotId](const TObjectPtr<UCityMapRowItem>& RowItem)
		{
			return RowItem && !RowItem->bCompany && RowItem->PlotId == PlotId;
		});
		if (!bVisible && CurrentFilterIndex != 0 && FilterGroup) FilterGroup->SelectButtonAtIndex(0);
		SelectPlot(PlotId, true);
	}
}

void UCityMapPanelWidget::HandleMapChanged()
{
	RefreshList(false);
}

void UCityMapPanelWidget::HandleListSelection(UObject* SelectedObject)
{
	if (bRefreshingList) return;
	const UCityMapRowItem* RowItem = Cast<UCityMapRowItem>(SelectedObject);
	if (!RowItem) return;
	CancelPendingGo();
	if (RowItem->bCompany)
	{
		SelectedCompanyKey = RowItem->CompanyKey;
		PickedCompanyKey = RowItem->CompanyKey;
	}
	else SelectedPlotId = RowItem->PlotId;
	RefreshDetail();
}

void UCityMapPanelWidget::HandleRowClicked(UCityMapRowItem* RowItem)
{
	if (!RowItem || !ListView) return;
	CancelPendingGo();
	ListView->SetSelectedItem(RowItem);
	HandleListSelection(RowItem);
}

void UCityMapPanelWidget::HandleEntryGenerated(UUserWidget& Entry)
{
	if (UCityMapRowWidget* Row = Cast<UCityMapRowWidget>(&Entry))
	{
		Row->OnRowClicked.RemoveAll(this);
		Row->OnRowClicked.AddUObject(this, &UCityMapPanelWidget::HandleRowClicked);
	}
}

void UCityMapPanelWidget::RefreshList(bool bResetSelection)
{
	if (bRefreshingList || !ListView) return;
	TGuardValue<bool> Guard(bRefreshingList, true);
	UCityMapSubsystem* Map = MapSubsystem.Get();
	if (!Map || !Map->IsActive())
	{
		VisibleIndices.Reset();
		RowItems.Reset();
		ListView->ClearListItems();
		if (DetailRoot) DetailRoot->SetVisibility(ESlateVisibility::Collapsed);
		if (GoButton) GoButton->SetIsEnabled(false);
		return;
	}

	const int64 Money = GetMoney();
	UTableManagerSubsystem* Tables = GetGameInstance() ? GetGameInstance()->GetSubsystem<UTableManagerSubsystem>() : nullptr;
	const UCityMapConfig* Config = Tables ? Tables->GetCityMapConfig() : nullptr;
	if (SummaryText)
	{
		SummaryText->SetText(FText::Format(NSLOCTEXT("CityMap", "Summary", "부지 {0}곳 · 회사 {1}곳"),
			FText::AsNumber(Map->GetPlots().Num()), FText::AsNumber(Map->GetCompanies().Num())));
	}
	if (MoneyText) MoneyText->SetText(UGlobalUtilFunctions::FormatFundsAmount(Money));
	if (bResetSelection) { SelectedPlotId = NAME_None; SelectedCompanyKey = 0; }

	const TArray<TObjectPtr<UCityMapRowItem>> PreviousItems = RowItems;
	TArray<UCityMapRowItem*> NextItems;
	if (CurrentTabIndex == 0)
	{
		CityMapListRules::FilterSortPlots(Map->GetPlots(), static_cast<ECityMapPlotFilter>(CurrentFilterIndex), VisibleIndices);
		const int32 SelectedIndex = CityMapListRules::ResolvePlotSelection(Map->GetPlots(), VisibleIndices, SelectedPlotId);
		SelectedPlotId = Map->GetPlots().IsValidIndex(SelectedIndex) ? Map->GetPlots()[SelectedIndex].PlotId : NAME_None;
		for (int32 PlotIndex : VisibleIndices)
		{
			const FCityMapPlotView& Plot = Map->GetPlots()[PlotIndex];
			UCityMapRowItem* Item = nullptr;
			for (UCityMapRowItem* PreviousItem : PreviousItems)
			{
				if (PreviousItem && !PreviousItem->bCompany && PreviousItem->PlotId == Plot.PlotId)
				{
					Item = PreviousItem;
					break;
				}
			}
			if (!Item)
			{
				Item = NewObject<UCityMapRowItem>(this);
				RowItems.Add(Item);
			}
			Item->bCompany = false;
			Item->PlotId = Plot.PlotId;
			Item->Name = PlotName(Plot);
			Item->IconLetter = Plot.Label;
			Item->Status = CityMapListRules::GetPlotStateText(Plot.State);
			Item->StateInk = CityMapPlotStateInk(Config, Plot.State);
			Item->IconFill = Item->StateInk;
			Item->Price = Plot.State == ECityMapPlotState::Mine ? NSLOCTEXT("CityMap", "NoPrice", "―") : Amount(Plot.Price);
			Item->PriceInk = Plot.State == ECityMapPlotState::Buyable
				? (Plot.Price > Money ? ShortPriceInk : AffordablePriceInk) : FLinearColor::White;
			Item->Subtitle = Plot.UnclearedCount == 0
				? FText::Format(NSLOCTEXT("CityMap", "PlotRowEmptySubtitle", "건물 {0}채까지 · 비어 있음"), FText::AsNumber(Plot.Capacity))
				: FText::Format(NSLOCTEXT("CityMap", "PlotRowSubtitle", "건물 {0}채까지 · 회사 {1}곳 남음"),
					FText::AsNumber(Plot.Capacity), FText::AsNumber(Plot.UnclearedCount));
			NextItems.Add(Item);
		}
	}
	else
	{
		const UCityAcquisitionManager* Acquisitions = GetWorld() ? GetWorld()->GetSubsystem<UCityAcquisitionManager>() : nullptr;
		CityMapListRules::FilterSortCompanies(Map->GetCompanies(), static_cast<ECityMapCompanyFilter>(CurrentFilterIndex), VisibleIndices);
		const int32 SelectedIndex = CityMapListRules::ResolveCompanySelection(Map->GetCompanies(), VisibleIndices, SelectedCompanyKey);
		SelectedCompanyKey = Map->GetCompanies().IsValidIndex(SelectedIndex) ? Map->GetCompanies()[SelectedIndex].Key : 0;
		for (int32 CompanyIndex : VisibleIndices)
		{
			const FCityMapCompanyView& Company = Map->GetCompanies()[CompanyIndex];
			UCityMapRowItem* Item = nullptr;
			for (UCityMapRowItem* PreviousItem : PreviousItems)
			{
				if (PreviousItem && PreviousItem->bCompany && PreviousItem->CompanyKey == Company.Key)
				{
					Item = PreviousItem;
					break;
				}
			}
			const bool bNewItem = Item == nullptr;
			if (bNewItem)
			{
				Item = NewObject<UCityMapRowItem>(this);
				RowItems.Add(Item);
			}
			Item->bCompany = true;
			Item->CompanyKey = Company.Key;
			Item->Name = Company.Name;
			Item->Status = CityMapListRules::GetCompanyStateText(Company);
			Item->StateInk = CityMapCompanyStateInk(Config, Company.State);
			Item->IconFill = CityMapCompanyPlate(Config, Company.State);
			const int64 PayCost = CompanyPayCost(Acquisitions, Company);
			Item->Price = CompanyPriceText(Company, PayCost);
			Item->PriceInk = Company.State != EAcqState::NotAcquired ? FLinearColor::White
				: (PayCost > Money ? ShortPriceInk : AffordablePriceInk);
			if (bNewItem && Tables)
			{
				FCityCompanyData CompanyRow;
				FCityCompanyIndustryLook Look;
				if (Tables->GetCityCompanyData(Company.Key, CompanyRow) && Tables->GetCityCompanyIndustryLook(CompanyRow, Look))
				{
					Item->Subtitle = Look.Name;
					Item->IconTexture = Look.Glyph.LoadSynchronous();
					Item->IconInk = Look.Accent;
					if (!Item->IconTexture) Item->IconLetter = FText::FromString(Look.Name.ToString().Left(1));
				}
				else
				{
					UE_LOG(LogTemp, Warning, TEXT("[CityMap] No industry look for company %d (industry %d)"), Company.Key, static_cast<int32>(Company.Industry));
				}
			}
			NextItems.Add(Item);
		}
	}

	bool bListChanged = PreviousItems.Num() != NextItems.Num();
	if (!bListChanged)
	{
		for (int32 Index = 0; Index < NextItems.Num(); ++Index)
		{
			if (PreviousItems[Index] != NextItems[Index])
			{
				bListChanged = true;
				break;
			}
		}
	}
	RowItems.Reset(NextItems.Num());
	for (UCityMapRowItem* Item : NextItems) RowItems.Add(Item);
	if (bListChanged) ListView->SetListItems(NextItems);
	for (UCityMapRowItem* Item : NextItems)
	{
		if (UCityMapRowWidget* Entry = ListView->GetEntryWidgetFromItem<UCityMapRowWidget>(Item))
		{
			Entry->RefreshFromItem();
		}
	}

	for (UCityMapRowItem* Item : RowItems)
	{
		if ((CurrentTabIndex == 0 && Item->PlotId == SelectedPlotId) ||
			(CurrentTabIndex == 1 && Item->CompanyKey == SelectedCompanyKey))
		{
			if (ListView->GetSelectedItem<UCityMapRowItem>() != Item) ListView->SetSelectedItem(Item);
			break;
		}
	}
	RefreshDetail();
}

void UCityMapPanelWidget::SelectPlot(FName PlotId, bool bScroll)
{
	for (UCityMapRowItem* Item : RowItems)
	{
		if (!Item->bCompany && Item->PlotId == PlotId)
		{
			SelectedPlotId = PlotId;
			ListView->SetSelectedItem(Item);
			if (bScroll) ListView->RequestScrollItemIntoView(Item);
			RefreshDetail();
			return;
		}
	}
}

void UCityMapPanelWidget::SelectCompany(int32 CompanyKey, bool bScroll)
{
	for (UCityMapRowItem* Item : RowItems)
	{
		if (Item->bCompany && Item->CompanyKey == CompanyKey)
		{
			SelectedCompanyKey = CompanyKey;
			ListView->SetSelectedItem(Item);
			if (bScroll) ListView->RequestScrollItemIntoView(Item);
			RefreshDetail();
			return;
		}
	}
}

void UCityMapPanelWidget::RefreshDetail()
{
	UCityMapSubsystem* Map = MapSubsystem.Get();
	if (!Map) return;
	const int64 Money = GetMoney();
	const UTableManagerSubsystem* Tables = GetGameInstance() ? GetGameInstance()->GetSubsystem<UTableManagerSubsystem>() : nullptr;
	const UCityMapConfig* Config = Tables ? Tables->GetCityMapConfig() : nullptr;
	for (int32 RowIndex = 0; RowIndex < 3; ++RowIndex) SetDetailRow(RowIndex, FText::GetEmpty(), FText::GetEmpty());
	if (CurrentTabIndex == 0)
	{
		const FCityMapPlotView* Plot = Map->GetPlots().FindByPredicate(
			[this](const FCityMapPlotView& Candidate) { return Candidate.PlotId == SelectedPlotId; });
		if (!Plot || !VisibleIndices.Contains(Map->GetPlots().IndexOfByPredicate(
			[this](const FCityMapPlotView& Candidate) { return Candidate.PlotId == SelectedPlotId; })))
		{
			if (DetailRoot) DetailRoot->SetVisibility(ESlateVisibility::Collapsed);
			if (GoButton) GoButton->SetIsEnabled(false);
			MapView->SetSelection(NAME_None, 0);
			return;
		}
		const FText PlotTitle = PlotName(*Plot);
		const FText PlotStateText = CityMapListRules::GetPlotStateText(Plot->State);
		SetTextOrCollapse(DetailNameText, PlotTitle);
		SetTextOrCollapse(DetailStateText, PlotTitle.EqualTo(PlotStateText) ? FText::GetEmpty() : PlotStateText);
		DetailStateText->SetColorAndOpacity(FSlateColor(CityMapPlotStateInk(Config, Plot->State)));
		SetDetailRow(0, NSLOCTEXT("CityMap", "PriceLabel", "가격"), Plot->State == ECityMapPlotState::Mine ? NSLOCTEXT("CityMap", "NoPrice", "―") : Amount(Plot->Price));
		DetailValue0->SetColorAndOpacity(FSlateColor(Plot->State == ECityMapPlotState::Buyable
			? (Plot->Price > Money ? ShortPriceInk : AffordablePriceInk) : FLinearColor::White));
		SetDetailRow(1, NSLOCTEXT("CityMap", "CapacityLabel", "지을 수 있는 건물"), CountWithUnit(Plot->Capacity, NSLOCTEXT("CityMap", "BuildingUnit", "채")));
		TArray<FText> OccupantNames;
		for (int32 OccupantKey : Plot->OccupantKeys)
		{
			const FCityMapCompanyView* Occupant = Map->GetCompanies().FindByPredicate(
				[OccupantKey](const FCityMapCompanyView& Candidate) { return Candidate.Key == OccupantKey; });
			if (Occupant && Occupant->State != EAcqState::Cleared && !Occupant->Name.IsEmpty()) OccupantNames.Add(Occupant->Name);
		}
		const FText Occupants = Plot->UnclearedCount == 0
			? NSLOCTEXT("CityMap", "EmptyOccupants", "비어 있음")
			: (OccupantNames.IsEmpty()
				? CountWithUnit(Plot->UnclearedCount, NSLOCTEXT("CityMap", "CompanyUnit", "곳"))
				: FText::Join(NSLOCTEXT("CityMap", "OccupantSeparator", " · "), OccupantNames));
		SetDetailRow(2, NSLOCTEXT("CityMap", "OccupantsLabel", "입주 회사"), Occupants);
		SetTextOrCollapse(DetailNoteText, CityMapListRules::GetPlotNote(*Plot, Money));
		MapView->SetSelection(Plot->PlotId, 0);
		GoButton->SetIsEnabled(true);
	}
	else
	{
		const int32 CompanyIndex = Map->GetCompanies().IndexOfByPredicate(
			[this](const FCityMapCompanyView& Candidate) { return Candidate.Key == SelectedCompanyKey; });
		if (!Map->GetCompanies().IsValidIndex(CompanyIndex) || !VisibleIndices.Contains(CompanyIndex))
		{
			if (DetailRoot) DetailRoot->SetVisibility(ESlateVisibility::Collapsed);
			if (GoButton) GoButton->SetIsEnabled(false);
			MapView->SetSelection(NAME_None, 0);
			return;
		}
		const FCityMapCompanyView& Company = Map->GetCompanies()[CompanyIndex];
		SetTextOrCollapse(DetailNameText, Company.Name);
		SetTextOrCollapse(DetailStateText, CityMapListRules::GetCompanyStateText(Company));
		DetailStateText->SetColorAndOpacity(FSlateColor(CityMapCompanyStateInk(Config, Company.State)));
		const UCityAcquisitionManager* Acquisitions = GetWorld() ? GetWorld()->GetSubsystem<UCityAcquisitionManager>() : nullptr;
		FCityMapCompanyView PayView = Company;
		PayView.Cost = CompanyPayCost(Acquisitions, Company);
		SetDetailRow(0, NSLOCTEXT("CityMap", "AcquireCostLabel", "인수 가격"), CompanyPriceText(Company, PayView.Cost));
		DetailValue0->SetColorAndOpacity(FSlateColor(Company.State != EAcqState::NotAcquired ? FLinearColor::White
			: (PayView.Cost > Money ? ShortPriceInk : AffordablePriceInk)));
		FText IndustryName;
		if (Tables)
		{
			FCityCompanyData CompanyRow;
			FCityCompanyIndustryLook Look;
			if (Tables->GetCityCompanyData(Company.Key, CompanyRow) && Tables->GetCityCompanyIndustryLook(CompanyRow, Look)) IndustryName = Look.Name;
		}
		SetDetailRow(1, NSLOCTEXT("CityMap", "IndustryTierLabel", "업종 · 등급"),
			IndustryName.IsEmpty() ? FText::GetEmpty()
				: FText::Format(NSLOCTEXT("CityMap", "IndustryTierValue", "{0} · {1}등급"), IndustryName, FText::AsNumber(Company.Tier)));
		const FCityMapPlotView* LocatedPlot = Map->GetPlots().FindByPredicate(
			[&Company](const FCityMapPlotView& Candidate) { return Candidate.PlotId == Company.PlotId; });
		SetDetailRow(2, NSLOCTEXT("CityMap", "LocationLabel", "위치"), LocatedPlot ? PlotName(*LocatedPlot) : FText::GetEmpty());
		SetTextOrCollapse(DetailNoteText, CityMapListRules::GetCompanyNote(PayView, Money));
		MapView->SetSelection(NAME_None, Company.Key);
		GoButton->SetIsEnabled(Company.bHasAnchor);
	}
	if (DetailRoot) DetailRoot->SetVisibility(ESlateVisibility::SelfHitTestInvisible);
}

void UCityMapPanelWidget::SetDetailRow(int32 RowIndex, const FText& Label, const FText& Value)
{
	UCommonTextBlock* Labels[] = { DetailLabel0, DetailLabel1, DetailLabel2 };
	UCommonTextBlock* Values[] = { DetailValue0, DetailValue1, DetailValue2 };
	if (!Labels[RowIndex] || !Values[RowIndex]) return;
	const ESlateVisibility RowVisibility = Label.IsEmpty() || Value.IsEmpty()
		? ESlateVisibility::Collapsed : ESlateVisibility::HitTestInvisible;
	Labels[RowIndex]->SetText(Label);
	Values[RowIndex]->SetText(Value);
	Labels[RowIndex]->SetVisibility(RowVisibility);
	Values[RowIndex]->SetVisibility(RowVisibility);
}

void UCityMapPanelWidget::UpdateFilterLabels()
{
	UButtonWidget* Buttons[] = { FilterButton0, FilterButton1, FilterButton2 };
	const FText PlotLabels[] = {
		NSLOCTEXT("CityMap", "FilterAll", "전부"),
		NSLOCTEXT("CityMap", "FilterBuyable", "살 수 있음"),
		NSLOCTEXT("CityMap", "FilterMine", "내 부지") };
	const FText CompanyLabels[] = {
		NSLOCTEXT("CityMap", "FilterAll", "전부"),
		NSLOCTEXT("CityMap", "FilterAcquirable", "인수 가능"),
		NSLOCTEXT("CityMap", "FilterDemolish", "철거 대기") };
	for (int32 Index = 0; Index < 3; ++Index)
	{
		if (Buttons[Index]) Buttons[Index]->SetButtonText(CurrentTabIndex == 0 ? PlotLabels[Index] : CompanyLabels[Index]);
	}
}

int64 UCityMapPanelWidget::GetMoney() const
{
	const UGameInstance* GameInst = GetGameInstance();
	const UResourceItemManager* Resources = GameInst ? GameInst->GetSubsystem<UResourceItemManager>() : nullptr;
	return Resources ? Resources->GetResourceAmount(EResourceType::Money) : 0;
}

UCityMapSubsystem* UCityMapPanelWidget::GetMapSubsystem() const
{
	return GetWorld() ? GetWorld()->GetSubsystem<UCityMapSubsystem>() : nullptr;
}
