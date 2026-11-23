#include "UI/Panel/SkylineScreenWidget.h"

#include "CommonButtonBase.h"
#include "CommonTextBlock.h"
#include "Components/AudioComponent.h"
#include "Components/Border.h"
#include "Components/HorizontalBox.h"
#include "Components/HorizontalBoxSlot.h"
#include "Components/Image.h"
#include "Components/ProgressBar.h"
#include "Components/VerticalBox.h"
#include "Components/VerticalBoxSlot.h"
#include "Components/WidgetSwitcher.h"
#include "Components/WrapBox.h"
#include "Core/CGGameInstance.h"
#include "Data/EmployeeTypes.h"
#include "Engine/Texture2D.h"
#include "Engine/World.h"
#include "Entity/Skyline/SkylineTowerActor.h"
#include "Enum/CompanyType.h"
#include "Enum/ItemType.h"
#include "Enum/SoundCategory.h"
#include "Enum/WidgetType.h"
#include "GameMode/SkylineGameMode.h"
#include "Global/GlobalUtilFunctions.h"
#include "Groups/CommonButtonGroupBase.h"
#include "Kismet/GameplayStatics.h"
#include "Manager/EmployeeManager.h"
#include "Manager/GameClockSubsystem.h"
#include "Manager/MissionManagerSubsystem.h"
#include "Manager/PanelIntroSubsystem.h"
#include "Manager/SettingsManagerSubsystem.h"
#include "Manager/SideContentSubsystem.h"
#include "Manager/SoundManagerSubsystem.h"
#include "Manager/TableManagerSubsystem.h"
#include "Manager/UIManagerSubsystem.h"
#include "Misc/CoreDelegates.h"
#include "Rendering/DrawElements.h"
#include "Sound/SoundBase.h"
#include "TimerManager.h"
#include "Table/CompanyInfoTable.h"
#include "Table/SideDungeonLootTable.h"
#include "Table/SkylineTenantTable.h"
#include "Table/SkylineTowerTable.h"
#include "UI/Element/Buttons/ButtonWidget.h"
#include "UI/Element/Buttons/CostActionButtonWidget.h"
#include "UI/Element/Common/RewardChipUtils.h"
#include "UI/Element/LiveOps/TrainingRewardChipWidget.h"
#include "UI/Element/Skyline/SkylineAceCardWidget.h"
#include "UI/Element/Skyline/SkylineCrewRowWidget.h"
#include "UI/Element/Skyline/SkylineGateNodeWidget.h"
#include "UI/Element/Skyline/SkylineLogRowWidget.h"
#include "UI/Element/Skyline/SkylineTowerTabWidget.h"
#include "UI/HUD/PanelIntroOverlayWidget.h"
#include "UI/UIBase.h"
#include "UI/UISoundTags.h"
#include "Utils/GachaSparkSim.h"

namespace
{
	// 보상 표시명은 공용 보상 칩과 같은 출처(아이템 = DT_ShopItem, 재화 = DT_Resource) — 행이 없으면 빈 값 + Warning
	FText SkylineRewardName(UGameInstance* GI, const CGRewardChip::FDisplayEntry& Entry)
	{
		return CGRewardChip::ResolveDisplayName(GI, Entry);
	}

	// 결과 칸과 같은 수량 표기 — 아이템은 곱셈 기호(U+00D7), 재화는 공용 축약
	FText SkylineQuantityText(const CGRewardChip::FDisplayEntry& Entry)
	{
		return Entry.ItemType != EItemType::None
			? FText::Format(NSLOCTEXT("Skyline", "RewardQty", "×{0}"), FText::AsNumber(Entry.Quantity))
			: CGRewardChip::FormatQuantity(Entry);
	}

	float SkylineEaseOut(float Alpha) { return 1.f - FMath::Pow(1.f - FMath::Clamp(Alpha, 0.f, 1.f), 3.f); }

	FText SkylineMulLabel(float Mul)
	{
		FNumberFormattingOptions Options;
		Options.MinimumFractionalDigits = 0;
		Options.MaximumFractionalDigits = 1;
		return FText::Format(NSLOCTEXT("Skyline", "ConditionMul", "×{0}"), FText::AsNumber(Mul, &Options));
	}

	void SkylineSetFillWeight(UHorizontalBox* Row, int32 ChildIndex, float Weight)
	{
		UHorizontalBoxSlot* ChildSlot = (Row && Row->GetChildAt(ChildIndex)) ? Cast<UHorizontalBoxSlot>(Row->GetChildAt(ChildIndex)->Slot) : nullptr;
		if (!ChildSlot) return;
		FSlateChildSize Size(ESlateSizeRule::Fill);
		Size.Value = FMath::Max(Weight, 0.0001f);
		ChildSlot->SetSize(Size);
	}
}

USkylineScreenWidget::USkylineScreenWidget()
{
	bIsBackHandler = true;
}

USideContentSubsystem* USkylineScreenWidget::GetSide() const
{
	UGameInstance* GI = GetGameInstance();
	return GI ? GI->GetSubsystem<USideContentSubsystem>() : nullptr;
}

UWidget* USkylineScreenWidget::GetChallengeButtonWidget() const
{
	return ChallengeButton.Get();
}

// ─────────────────────────────── 수명 ───────────────────────────────

void USkylineScreenWidget::NativeConstruct()
{
	Super::NativeConstruct();

	if (BackButton) BackButton->OnClicked().AddUObject(this, &USkylineScreenWidget::HandleBack);
	if (RewardsButton) RewardsButton->OnClicked().AddUObject(this, &USkylineScreenWidget::HandleRewards);
	if (ChallengeButton) ChallengeButton->OnClicked().AddUObject(this, &USkylineScreenWidget::HandleChallenge);
	if (ResultConfirmButton) ResultConfirmButton->OnClicked().AddUObject(this, &USkylineScreenWidget::HandleResultConfirm);

	BuildTowerTabs();
}

void USkylineScreenWidget::NativeDestruct()
{
	EntryCountdown.Stop();
	WeeklyResetCountdown.Stop();
	if (USideContentSubsystem* Side = GetSide()) Side->OnSideContentChanged.RemoveAll(this);
	// 맵 전환은 비활성화 없이 위젯을 내린다 — 전역 델리게이트에 해제된 화면이 남지 않게
	FCoreDelegates::ApplicationWillEnterBackgroundDelegate.RemoveAll(this);

	if (BackButton) BackButton->OnClicked().RemoveAll(this);
	if (RewardsButton) RewardsButton->OnClicked().RemoveAll(this);
	if (ChallengeButton) ChallengeButton->OnClicked().RemoveAll(this);
	if (ResultConfirmButton) ResultConfirmButton->OnClicked().RemoveAll(this);

	ClearTowerTabs();
	LadderNodes.Reset();
	CachedEntryTicketIcon = nullptr;
	Super::NativeDestruct();
}

void USkylineScreenWidget::NativeOnActivated()
{
	Super::NativeOnActivated();

	if (USideContentSubsystem* Side = GetSide())
	{
		// 진입 시 주를 먼저 맞춘다 — 지난주 기록을 한 프레임이라도 그리지 않게 구독 전에 부른다
		Side->EnsureSkylineWeekCurrent();
		Side->OnSideContentChanged.RemoveAll(this);
		Side->OnSideContentChanged.AddUObject(this, &USkylineScreenWidget::HandleSideContentChanged);
	}
	FCoreDelegates::ApplicationWillEnterBackgroundDelegate.RemoveAll(this);
	FCoreDelegates::ApplicationWillEnterBackgroundDelegate.AddUObject(this, &USkylineScreenWidget::HandleAppBackground);

	// 결과 카드를 보던 중 다시 켜지면(위에 잠깐 덮인 창이 닫힘 등) 결과를 그대로 둔다 — 로비 갱신은 [확인] 때
	if (GetActiveScene() == EScene::Result)
	{
		RefreshEntryChip();
		return;
	}
	ShowScene(EScene::Lobby);
	bLobbyDirty = false;
	RefreshAll();
	ShowTowerInWorld(false);
	if (UMissionManagerSubsystem* MissionMgr = GetGameInstance()->GetSubsystem<UMissionManagerSubsystem>();
		MissionMgr && SceneSwitcher && GetActiveScene() == EScene::Lobby)
	{
		MissionMgr->NotifySkylineLobbyOpened();
	}
	TryPlayLobbyIntro();
}

void USkylineScreenWidget::TryPlayLobbyIntro()
{
	if (!IsActivated() || LobbyIntroOverlay.IsValid() || GetActiveScene() != EScene::Lobby)
	{
		return;
	}
	UPanelIntroSubsystem* IntroMgr = GetGameInstance() ? GetGameInstance()->GetSubsystem<UPanelIntroSubsystem>() : nullptr;
	static const FName IntroKey(TEXT("SkylineLobby"));
	if (!IntroMgr || !IntroMgr->ShouldPlay(IntroKey))
	{
		return;
	}
	LobbyIntroOverlay = IntroMgr->PlayIntro(this, IntroKey, /*bIgnoreSeen=*/false);
	if (!LobbyIntroOverlay.IsValid() && GetWorld())
	{
		GetWorld()->GetTimerManager().SetTimer(LobbyIntroTimer, this, &USkylineScreenWidget::TryPlayLobbyIntro, 0.5f, false);
	}
}

void USkylineScreenWidget::NativeOnDeactivated()
{
	if (UWorld* TimerWorld = GetWorld())
	{
		TimerWorld->GetTimerManager().ClearTimer(LobbyIntroTimer);
	}
	// 인트로는 뷰포트 오버레이라 스택이 안 거둬간다 — 중단은 완료로 저장되지 않아 다음 입장에 다시 나온다
	if (UPanelIntroOverlayWidget* Intro = LobbyIntroOverlay.Get())
	{
		Intro->RemoveFromParent();
	}
	LobbyIntroOverlay.Reset();
	// 결과는 Climb 이 이미 저장했다 — 재생 중에 화면이 꺼지면 연출만 끝낸다
	SkipPlayback();
	CutClimbJuice();
	FCoreDelegates::ApplicationWillEnterBackgroundDelegate.RemoveAll(this);
	EntryCountdown.Stop();
	WeeklyResetCountdown.Stop();
	if (USideContentSubsystem* Side = GetSide()) Side->OnSideContentChanged.RemoveAll(this);
	Super::NativeOnDeactivated();
}

bool USkylineScreenWidget::NativeOnHandleBackAction()
{
	if (!CGBackNav::IsTopWindow(*this)) return CGBackNav::ForwardToTopWindow(*this);
	if (!CGBackNav::IsCloseBlockedByGuide(*this))
	{
		HandleBack();
	}
	return true;
}

// ─────────────────────────────── 탑 레일 ───────────────────────────────

TArray<FName> USkylineScreenWidget::GetVisibleTowers() const
{
	const USideContentSubsystem* Side = GetSide();
	return Side ? Side->GetSkylineVisibleTowers() : TArray<FName>();
}

void USkylineScreenWidget::BuildTowerTabs()
{
	ClearTowerTabs();

	UGameInstance* GI = GetGameInstance();
	UTableManagerSubsystem* TableMgr = GI ? GI->GetSubsystem<UTableManagerSubsystem>() : nullptr;
	if (!TowerTabBox || !TableMgr) return;

	const TSubclassOf<UUserWidget> TabClass = TableMgr->GetWidgetClass(EWidgetType::SkylineTowerTab);
	if (!TabClass)
	{
		UE_LOG(LogTemp, Warning, TEXT("[SkylineScreen] SkylineTowerTab 위젯 클래스 미등록 (DT_WidgetClass 확인)"));
		return;
	}

	TowerGroup = NewObject<UCommonButtonGroupBase>(this);
	TowerGroup->SetSelectionRequired(true);

	TowerTabBox->ClearChildren();
	const TArray<FName> Towers = GetVisibleTowers();
	for (int32 Index = 0; Index < Towers.Num(); ++Index)
	{
		USkylineTowerTabWidget* Tab = CreateWidget<USkylineTowerTabWidget>(this, TabClass);
		if (!Tab) continue;
		if (UVerticalBoxSlot* TabSlot = TowerTabBox->AddChildToVerticalBox(Tab))
		{
			TabSlot->SetSize(FSlateChildSize(ESlateSizeRule::Fill));
			TabSlot->SetPadding(FMargin(0.0f, Index > 0 ? TowerTabGap : 0.0f, 0.0f, 0.0f));
		}
		Tab->SetIsSelectable(true);
		TowerGroup->AddWidget(Tab);
		TowerTabs.Add(Tab);
	}
	RefreshTowerTabs();

	TowerGroup->OnSelectedButtonBaseChanged.AddDynamic(this, &USkylineScreenWidget::HandleTowerSelectionChanged);

	const USideContentSubsystem* Side = GetSide();
	SelectedTower = Side ? Side->ResolveSkylineInitialTower() : NAME_None;
	const int32 InitialIndex = Towers.IndexOfByKey(SelectedTower);
	if (InitialIndex != INDEX_NONE)
	{
		TGuardValue<bool> Guard(bSyncingTabSelection, true);
		TowerGroup->SelectButtonAtIndex(InitialIndex, /*bAllowSound*/ false);
	}
}

void USkylineScreenWidget::ClearTowerTabs()
{
	if (TowerGroup)
	{
		TowerGroup->OnSelectedButtonBaseChanged.RemoveAll(this);
		// 선택 필수인 채로 비우면 엔진이 남은 버튼을 재선택한다
		TowerGroup->SetSelectionRequired(false);
		TowerGroup->RemoveAll();
		TowerGroup = nullptr;
	}
	TowerTabs.Reset();
}

void USkylineScreenWidget::RefreshTowerTabs()
{
	UGameInstance* GI = GetGameInstance();
	UTableManagerSubsystem* TableMgr = GI ? GI->GetSubsystem<UTableManagerSubsystem>() : nullptr;
	const USideContentSubsystem* Side = GetSide();
	if (!TableMgr || !Side) return;

	const TArray<FName> Towers = GetVisibleTowers();
	int32 IndustryTowers = 0;
	for (const FName& TowerKey : Towers)
	{
		const FSkylineTowerRow* Tower = TableMgr->GetSkylineTower(TowerKey);
		if (Tower && !Tower->bAllStar) ++IndustryTowers;
	}

	for (int32 Index = 0; Index < TowerTabs.Num() && Index < Towers.Num(); ++Index)
	{
		USkylineTowerTabWidget* Tab = TowerTabs[Index];
		const FSkylineTowerRow* Tower = TableMgr->GetSkylineTower(Towers[Index]);
		if (!Tab || !Tower) continue;

		bool bHasInfo = false;
		const FCompanyInfoTable Info = Tower->bAllStar ? FCompanyInfoTable() : TableMgr->GetCompanyInfo(Tower->Industry, bHasInfo);
		if (!Tower->bAllStar && !bHasInfo)
		{
			UE_LOG(LogTemp, Warning, TEXT("[SkylineScreen] DT_CompanyInfo 에 '%s' 탑 산업 행 없음"), *Towers[Index].ToString());
		}
		FSkylineTowerTabData Data = FSkylineTowerTabData::Make(Towers[Index], *Tower, bHasInfo ? &Info : nullptr,
			Side->GetSkylineBlockReason(Towers[Index]), Side->GetSkylineTowerRequiredHQLevel(Towers[Index]), IndustryTowers);
		Data.BestFloor = Side->GetSkylineBestFloor(Data.TowerKey);
		Data.MaxFloor = Side->GetSkylineMaxFloor();
		Tab->ConfigureTower(Data);
	}
}

void USkylineScreenWidget::HandleTowerSelectionChanged(UCommonButtonBase* AssociatedButton, int32 ButtonIndex)
{
	if (bSyncingTabSelection) return;
	if (const USkylineTowerTabWidget* Tab = Cast<USkylineTowerTabWidget>(AssociatedButton))
	{
		SelectTower(Tab->GetTowerKey());
	}
}

void USkylineScreenWidget::SelectTower(FName TowerKey)
{
	const TArray<FName> Towers = GetVisibleTowers();
	const int32 Index = Towers.IndexOfByKey(TowerKey);
	if (Index == INDEX_NONE) return;

	SelectedTower = TowerKey;
	if (TowerGroup && TowerGroup->GetSelectedButtonIndex() != Index)
	{
		TGuardValue<bool> Guard(bSyncingTabSelection, true);
		TowerGroup->SelectButtonAtIndex(Index, /*bAllowSound*/ false);
	}
	if (USideContentSubsystem* Side = GetSide())
	{
		// 잠긴 탑은 기억하지 않는다 — 다음 입장이 빨간 띠로 시작하지 않게
		if (!USideContentSubsystem::IsSkylineTowerLockReason(Side->GetSkylineBlockReason(TowerKey))) Side->SetLastSkylineTower(TowerKey);
	}
	RefreshLobby();
	ShowTowerInWorld(false);
}

void USkylineScreenWidget::ShowTowerInWorld(bool bForce)
{
	UWorld* World = GetWorld();
	ASkylineGameMode* GameMode = World ? Cast<ASkylineGameMode>(World->GetAuthGameMode()) : nullptr;
	const USideContentSubsystem* Side = GetSide();
	if (!GameMode || !Side || SelectedTower.IsNone()) return;

	// 같은 탑·같은 층이면 다시 쌓지 않는다(첫 진입은 GameMode 가 이미 기본 탑을 세웠다)
	const ASkylineTowerActor* Tower = GameMode->GetTower();
	if (!bForce && Tower && Tower->GetTowerKey() == SelectedTower && Tower->GetLitFloors() == Side->GetSkylineBestFloor(SelectedTower)) return;
	GameMode->ShowTowerLobby(SelectedTower);
}

// ─────────────────────────────── 갱신 ───────────────────────────────

void USkylineScreenWidget::RefreshAll()
{
	RefreshEntryChip();
	RefreshWeeklyReset();
	RefreshTowerTabs();
	RefreshLobby();
}

void USkylineScreenWidget::RefreshWeeklyReset()
{
	// 표시 전용 1초 타이머 — 초기화 자체는 주 키 방송 → OnSideContentChanged 로 온다
	WeeklyResetCountdown.Start(GetWorld(), WeeklyResetText,
		[WeakThis = TWeakObjectPtr<USkylineScreenWidget>(this)]() -> int64
		{
			const USideContentSubsystem* Side = WeakThis.IsValid() ? WeakThis->GetSide() : nullptr;
			return Side ? Side->GetSkylineWeeklyResetSeconds() : 0;
		},
		[](int64 SecondsLeft) { return FSkylineLobbyView::MakeWeeklyResetText(SecondsLeft); });
}

void USkylineScreenWidget::RefreshEntryChip()
{
	const USideContentSubsystem* Side = GetSide();
	if (!Side) return;

	const int32 Entries = Side->GetSkylineEntries();
	const int32 Cap = USideContentSubsystem::GetSkylineEntryCap();
	if (EntryText)
	{
		EntryText->SetText(FText::Format(NSLOCTEXT("Skyline", "Entries", "{0}/{1}"), FText::AsNumber(Entries), FText::AsNumber(Cap)));
	}

	EntryCountdown.Stop();
	if (!EntryTimerText) return;
	if (Entries >= Cap)
	{
		EntryTimerText->SetText(NSLOCTEXT("Skyline", "EntriesFull", "가득 찼습니다"));
		return;
	}
	// 표시 전용 1초 타이머 — 값은 시계가 소유한다(리필 자체는 날짜 키 변경 → OnSideContentChanged)
	EntryCountdown.Start(GetWorld(), EntryTimerText,
		[WeakThis = TWeakObjectPtr<USkylineScreenWidget>(this)]() -> int64
		{
			const UGameInstance* GI = WeakThis.IsValid() ? WeakThis->GetGameInstance() : nullptr;
			const UGameClockSubsystem* Clock = GI ? GI->GetSubsystem<UGameClockSubsystem>() : nullptr;
			return Clock ? Clock->GetSecondsUntilDayRoll() : 0;
		},
		TEXT("다음 충전 "));
}

void USkylineScreenWidget::RefreshLobby()
{
	const USideContentSubsystem* Side = GetSide();
	UGameInstance* GI = GetGameInstance();
	const UTableManagerSubsystem* TableMgr = GI ? GI->GetSubsystem<UTableManagerSubsystem>() : nullptr;
	if (!Side || SelectedTower.IsNone() || !TableMgr || !TableMgr->GetSkylineTower(SelectedTower))
	{
		ClearLobbyForMissingTower();
		return;
	}

	const FSkylineLobbyView View = FSkylineLobbyView::Build(*Side, SelectedTower);
	RefreshCounterAndGate(View);
	RefreshLadder(View);
	RefreshAces(View);
	RefreshVerdict(View);

	if (ChallengeButton)
	{
		if (!CachedEntryTicketIcon && !EntryTicketIcon.IsNull())
		{
			CachedEntryTicketIcon = EntryTicketIcon.LoadSynchronous();
			if (CachedEntryTicketIcon) ChallengeButton->SetCostItem(CachedEntryTicketIcon, 1);
		}
		const bool bCanChallenge = View.Verdict != ESkylineLobbyVerdict::Blocked;
		ChallengeButton->SetEnabled(bCanChallenge);
		ChallengeButton->SetCostDimmed(!bCanChallenge);
	}
}

void USkylineScreenWidget::ClearLobbyForMissingTower()
{
	const USideContentSubsystem* Side = GetSide();
	if (CounterCaptionText) CounterCaptionText->SetText(FText::GetEmpty());
	if (CounterFloorText) CounterFloorText->SetText(FText::AsNumber(0));
	if (CounterMaxText) CounterMaxText->SetText(Side ? FText::AsNumber(Side->GetSkylineMaxFloor()) : FText::GetEmpty());
	if (GateCard) GateCard->SetVisibility(ESlateVisibility::Collapsed);
	if (LadderNodeBox) LadderNodeBox->ClearChildren();
	LadderNodes.Reset();
	if (LadderFill) LadderFill->SetPercent(0.f);
	if (LadderPin) LadderPin->SetVisibility(ESlateVisibility::Collapsed);
	if (AceCountText) AceCountText->SetText(FText::AsNumber(0));
	if (AceListBox) AceListBox->ClearChildren();
	if (TeamPowerText) TeamPowerText->SetText(FText::AsNumber(0));
	if (VerdictPlateSwitcher) VerdictPlateSwitcher->SetActiveWidgetIndex(static_cast<int32>(ESkylineLobbyVerdict::Blocked));
	if (VerdictIconSwitcher) VerdictIconSwitcher->SetActiveWidgetIndex(static_cast<int32>(ESkylineLobbyVerdict::Blocked));
	if (VerdictTitleText) VerdictTitleText->SetText(NSLOCTEXT("Skyline", "VerdictNoTower", "탑 정보를 불러오지 못했습니다"));
	if (VerdictSubText) VerdictSubText->SetVisibility(ESlateVisibility::Collapsed);
	if (ChallengeButton)
	{
		ChallengeButton->SetEnabled(false);
		ChallengeButton->SetCostDimmed(true);
	}
	UE_LOG(LogTemp, Warning, TEXT("[SkylineScreen] 로비에 그릴 탑이 없음 (탑=%s) — DT_SkylineTower·산업 해금 확인"), *SelectedTower.ToString());
}

void USkylineScreenWidget::RefreshCounterAndGate(const FSkylineLobbyView& View)
{
	UGameInstance* GI = GetGameInstance();
	UTableManagerSubsystem* TableMgr = GI ? GI->GetSubsystem<UTableManagerSubsystem>() : nullptr;
	const FSkylineTowerRow* Tower = TableMgr ? TableMgr->GetSkylineTower(View.Tower) : nullptr;

	if (CounterCaptionText)
	{
		CounterCaptionText->SetText(Tower
			? FText::Format(NSLOCTEXT("Skyline", "CounterCaptionWeekly", "{0} · 이번 주 최고 기록"), Tower->DisplayName)
			: FText::GetEmpty());
	}
	if (CounterFloorText) CounterFloorText->SetText(FText::AsNumber(View.BestFloor));
	if (CounterMaxText) CounterMaxText->SetText(FText::AsNumber(View.MaxFloor));

	const bool bHasGate = View.NextGate > 0;
	if (GateCard) GateCard->SetVisibility(bHasGate ? ESlateVisibility::SelfHitTestInvisible : ESlateVisibility::Collapsed);
	if (!bHasGate) return;
	if (GateFloorText) GateFloorText->SetText(FText::AsNumber(View.NextGate));

	// 보스 첫 돌파 보상 = 탑의 보스 드랍표에서 그 층을 덮는 첫 행(보스 표는 확정 1종이 기본)
	FMissionReward Reward;
	if (Tower && !Tower->BossLootKey.IsNone())
	{
		for (const FSideDungeonLootRow& Row : TableMgr->GetSideDungeonLootRows(Tower->BossLootKey))
		{
			if (View.NextGate < Row.MinStage || View.NextGate > Row.MaxStage) continue;
			Reward.ItemType = Row.ItemType;
			Reward.ItemAmount = Row.ItemType != EItemType::None ? Row.ItemAmountMin : 0;
			Reward.ResourceType = Row.ResourceType;
			Reward.Amount = Row.ResourceAmountMin;
			break;
		}
	}
	const TArray<CGRewardChip::FDisplayEntry> Entries = CGRewardChip::BuildDisplayEntries({ Reward });
	const bool bHasReward = Entries.Num() > 0;
	if (GateRewardWell) GateRewardWell->SetVisibility(bHasReward ? ESlateVisibility::SelfHitTestInvisible : ESlateVisibility::Collapsed);
	if (!bHasReward) return;
	if (GateRewardText) GateRewardText->SetText(SkylineRewardName(GI, Entries[0]));
	if (GateRewardIcon)
	{
		// DT_ShopItem 에 아이콘이 없는 보상은 그림 칸을 접고 이름만 보인다
		UObject* Icon = CGRewardChip::ResolveIcon(GI, Entries[0]);
		if (Icon) GateRewardIcon->SetBrushResourceObject(Icon);
		GateRewardIcon->SetVisibility(Icon ? ESlateVisibility::HitTestInvisible : ESlateVisibility::Collapsed);
	}
}

void USkylineScreenWidget::RefreshLadder(const FSkylineLobbyView& View)
{
	UGameInstance* GI = GetGameInstance();
	UTableManagerSubsystem* TableMgr = GI ? GI->GetSubsystem<UTableManagerSubsystem>() : nullptr;
	const USideContentSubsystem* Side = GetSide();
	if (!LadderNodeBox || !TableMgr || !Side) return;

	TArray<int32> Gates;
	for (int32 Floor = 1; Floor <= View.MaxFloor; ++Floor)
	{
		if (Side->IsSkylineBossFloor(View.Tower, Floor)) Gates.Add(Floor);
	}

	const TSubclassOf<UUserWidget> NodeClass = TableMgr->GetWidgetClass(EWidgetType::SkylineGateNode);
	if (!NodeClass)
	{
		UE_LOG(LogTemp, Warning, TEXT("[SkylineScreen] SkylineGateNode 위젯 클래스 미등록 (DT_WidgetClass 확인)"));
		return;
	}

	// 위가 높은 층 — 노드는 같은 높이 칸을 나눠 가지므로 칸 가운데가 트랙의 눈금이다. 관문 수가 같으면 노드를 다시 쓴다
	if (LadderNodes.Num() != Gates.Num() || LadderNodeBox->GetChildrenCount() != Gates.Num())
	{
		LadderNodeBox->ClearChildren();
		LadderNodes.Reset();
		for (int32 Index = 0; Index < Gates.Num(); ++Index)
		{
			USkylineGateNodeWidget* Node = CreateWidget<USkylineGateNodeWidget>(this, NodeClass);
			if (!Node) break;
			LadderNodes.Add(Node);
			if (UVerticalBoxSlot* NodeSlot = LadderNodeBox->AddChildToVerticalBox(Node))
			{
				NodeSlot->SetSize(FSlateChildSize(ESlateSizeRule::Fill));
				NodeSlot->SetHorizontalAlignment(HAlign_Center);
				NodeSlot->SetVerticalAlignment(VAlign_Center);
			}
		}
	}
	for (int32 NodeIndex = 0; NodeIndex < LadderNodes.Num(); ++NodeIndex)
	{
		const int32 Gate = Gates[Gates.Num() - 1 - NodeIndex];
		if (LadderNodes[NodeIndex])
		{
			LadderNodes[NodeIndex]->SetGate(Gate, Gate <= View.BestFloor ? ESkylineGateNodeState::Cleared
				: Gate == View.NextGate ? ESkylineGateNodeState::Next : ESkylineGateNodeState::Ahead);
		}
	}

	// 트랙·핀은 노드 칸과 같은 단위(칸 수)로 나눈다: 맨 아래 칸 가운데 = 첫 관문, 맨 위 칸 가운데 = 마지막 관문
	const float Span = static_cast<float>(FMath::Max(Gates.Num() - 1, 0));
	float Progress = 0.0f;
	if (Gates.Num() >= 2)
	{
		Progress = FMath::Clamp(static_cast<float>(View.BestFloor - Gates[0]) / static_cast<float>(Gates.Last() - Gates[0]), 0.0f, 1.0f);
	}

	auto SetWeight = [](UWidget* Child, float Weight)
	{
		UVerticalBoxSlot* ChildSlot = Child ? Cast<UVerticalBoxSlot>(Child->Slot) : nullptr;
		if (!ChildSlot) return;
		FSlateChildSize Size(ESlateSizeRule::Fill);
		Size.Value = FMath::Max(Weight, 0.0001f);
		ChildSlot->SetSize(Size);
	};

	if (LadderTrackBox && LadderTrackBox->GetChildrenCount() == 3)
	{
		SetWeight(LadderTrackBox->GetChildAt(0), 0.5f);
		SetWeight(LadderTrackBox->GetChildAt(1), FMath::Max(Span, 0.0001f));
		SetWeight(LadderTrackBox->GetChildAt(2), 0.5f);
	}
	if (LadderFill) LadderFill->SetPercent(Progress);

	if (LadderPinBox && LadderPinBox->GetChildrenCount() == 3)
	{
		SetWeight(LadderPinBox->GetChildAt(0), 0.5f + (1.0f - Progress) * Span);
		SetWeight(LadderPinBox->GetChildAt(2), 0.5f + Progress * Span);
	}
	if (LadderPinText) LadderPinText->SetText(FText::AsNumber(View.BestFloor));
	// 0층이면 핀을 숨긴다 — 첫 관문 자리에 「0」이 붙어 보이지 않게
	if (LadderPin) LadderPin->SetVisibility(Gates.Num() > 0 && View.BestFloor > 0 ? ESlateVisibility::HitTestInvisible : ESlateVisibility::Collapsed);
}

void USkylineScreenWidget::RefreshAces(const FSkylineLobbyView& View)
{
	if (AceCountText) AceCountText->SetText(FText::AsNumber(View.AceCount));
	if (TeamPowerText) TeamPowerText->SetText(FSkylineLobbyView::MakePowerText(View.TeamPower));

	UGameInstance* GI = GetGameInstance();
	UTableManagerSubsystem* TableMgr = GI ? GI->GetSubsystem<UTableManagerSubsystem>() : nullptr;
	UEmployeeManager* EmployeeMgr = GI ? GI->GetSubsystem<UEmployeeManager>() : nullptr;

	const FSkylineTowerRow* Tower = TableMgr ? TableMgr->GetSkylineTower(View.Tower) : nullptr;
	const bool bAllStar = Tower && Tower->bAllStar;
	if (AceTitle) AceTitle->SetText(bAllStar ? NSLOCTEXT("Skyline", "AceTitleBuilding", "출전 빌딩") : NSLOCTEXT("Skyline", "AceTitle", "출전 에이스"));
	if (TeamSub) TeamSub->SetText(bAllStar ? NSLOCTEXT("Skyline", "TeamSubBuilding", "빌딩 합계") : NSLOCTEXT("Skyline", "TeamSub", "에이스 합계"));
	if (!AceListBox || !TableMgr) return;

	const TSubclassOf<UUserWidget> RowClass = TableMgr->GetWidgetClass(EWidgetType::SkylineCrewRow);
	if (!RowClass)
	{
		UE_LOG(LogTemp, Warning, TEXT("[SkylineScreen] SkylineCrewRow 위젯 클래스 미등록 (DT_WidgetClass 확인)"));
		return;
	}

	const int32 Rows = View.Aces.Num();
	const float RowHeight = Rows > 0
		? FMath::Min(AceRowMaxHeight, (AceListBudget - AceRowGap * (Rows - 1)) / static_cast<float>(Rows))
		: AceRowMaxHeight;

	// 행 수가 탑마다 같으면 기존 행을 재사용한다 — 초상 디코딩·재바인딩만 다시 한다
	while (AceListBox->GetChildrenCount() > Rows) AceListBox->RemoveChildAt(AceListBox->GetChildrenCount() - 1);
	while (AceListBox->GetChildrenCount() < Rows)
	{
		USkylineCrewRowWidget* Row = CreateWidget<USkylineCrewRowWidget>(this, RowClass);
		if (!Row) break;
		if (UVerticalBoxSlot* RowSlot = AceListBox->AddChildToVerticalBox(Row))
		{
			RowSlot->SetPadding(FMargin(0.0f, AceListBox->GetChildrenCount() > 1 ? AceRowGap : 0.0f, 0.0f, 0.0f));
		}
	}

	for (int32 Index = 0; Index < Rows && Index < AceListBox->GetChildrenCount(); ++Index)
	{
		USkylineCrewRowWidget* Row = Cast<USkylineCrewRowWidget>(AceListBox->GetChildAt(Index));
		if (!Row) continue;
		const FSkylineAce& Ace = View.Aces[Index];
		Row->SetRowHeight(RowHeight);
		if (bAllStar)
		{
			Row->SetBuilding(Ace);
			continue;
		}
		const FEmployeeInstance* Employee = (EmployeeMgr && !Ace.IsEmpty()) ? EmployeeMgr->FindEmployee(Ace.EmployeeID) : nullptr;
		Row->SetAce(Ace, Employee, GetDisciplineCountForCompany(Ace.Industry));
	}
}

void USkylineScreenWidget::RefreshVerdict(const FSkylineLobbyView& View)
{
	// 정상 정복은 막힘이지만 경고가 아니다 — 초록 판·체크 아이콘
	const int32 StateIndex = static_cast<int32>(View.IsSummit() ? ESkylineLobbyVerdict::Pass : View.Verdict);
	if (VerdictPlateSwitcher) VerdictPlateSwitcher->SetActiveWidgetIndex(StateIndex);
	if (VerdictIconSwitcher) VerdictIconSwitcher->SetActiveWidgetIndex(StateIndex);

	UGameInstance* GI = GetGameInstance();
	UTableManagerSubsystem* TableMgr = GI ? GI->GetSubsystem<UTableManagerSubsystem>() : nullptr;
	const FSkylineTowerRow* Tower = TableMgr ? TableMgr->GetSkylineTower(View.Tower) : nullptr;
	if (VerdictTitleText) VerdictTitleText->SetText(FSkylineLobbyView::MakeVerdictTitle(View, Tower));

	// 요구치는 다음 층이 정해진 상태에서만 말이 된다(잠금·에이스 없음·최고 층에는 숨긴다)
	FText Sub;
	if (View.IsSummit())
	{
		Sub = FText::Format(NSLOCTEXT("Skyline", "VerdictSummitSub", "전체 {0}층을 모두 돌파했습니다"), FText::AsNumber(View.MaxFloor));
	}
	else if (View.NextRequirement > 0.0f && (View.Verdict != ESkylineLobbyVerdict::Blocked
		|| View.Block == ESkylineBlockReason::PowerShort || View.Block == ESkylineBlockReason::NoEntry))
	{
		Sub = FText::Format(NSLOCTEXT("Skyline", "VerdictRequirement", "다음 층 요구 파워 {0}"), FSkylineLobbyView::MakeRequirementText(View.NextRequirement, View.TeamPower));
	}
	else if (View.Block == ESkylineBlockReason::NoAce)
	{
		Sub = NSLOCTEXT("Skyline", "VerdictNoAceHint", "직원이 있으면 자동 출전합니다");
	}
	if (VerdictSubText)
	{
		VerdictSubText->SetText(Sub);
		VerdictSubText->SetVisibility(Sub.IsEmpty() ? ESlateVisibility::Collapsed : ESlateVisibility::HitTestInvisible);
	}
}

// ─────────────────────────────── 입력 ───────────────────────────────

void USkylineScreenWidget::HandleChallenge()
{
	USideContentSubsystem* Side = GetSide();
	if (!Side || SelectedTower.IsNone()) return;

	// 판정·저장은 Climb 한 번이 전부 — 그 안의 브로드캐스트로 로비가 새 최고 층을 먼저 보이지 않게 막아 둔다
	bool bClimbed = false;
	{
		TGuardValue<bool> InFlight(bClimbInFlight, true);
		bClimbed = Side->Climb(SelectedTower, RunResult);
	}
	// 출발 층 = 등반 직전 최고 층. Climb 안에서 주가 넘어가면 지난주 기록이 아니라 0 이어야 신기록 판정이 맞다
	ResultBestBefore = RunResult.FromFloor;
	if (!bClimbed)
	{
		bLobbyDirty = false;
		RefreshAll();
		// 막혀도 Climb 안에서 주가 넘어갔을 수 있다 — 3D 탑을 0층으로 맞춘다
		ShowTowerInWorld(false);
		return;
	}

	// 한 층도 못 올랐으면(입장권 그대로) 재생할 층이 없다 — 빈 등반을 틀지 않고 회색 결과로 바로 간다(스펙 §5.2)
	if (!RunResult.DidClimb())
	{
		ShowResult();
		return;
	}
	BeginPlayback(/*bAutoRun*/ true);
}

void USkylineScreenWidget::HandleRewards()
{
	UGameInstance* GI = GetGameInstance();
	UTableManagerSubsystem* TableMgr = GI ? GI->GetSubsystem<UTableManagerSubsystem>() : nullptr;
	UUIManagerSubsystem* UIMgr = GI ? GI->GetSubsystem<UUIManagerSubsystem>() : nullptr;
	const USideContentSubsystem* Side = GetSide();
	const FSkylineTowerRow* Tower = TableMgr ? TableMgr->GetSkylineTower(SelectedTower) : nullptr;
	if (!Tower || !UIMgr || !Side) return;

	// 다음 확정 보상 두 가지(보스 관문 · 마일스톤)를 드랍표에서 그대로 읽어 알린다
	const int32 Best = Side->GetSkylineBestFloor(SelectedTower);
	auto Describe = [GI, TableMgr](FName LootKey, int32 FromFloor, int32& OutFloor) -> FText
	{
		OutFloor = 0;
		if (LootKey.IsNone()) return FText::GetEmpty();
		TArray<FMissionReward> Rewards;
		for (const FSideDungeonLootRow& Row : TableMgr->GetSideDungeonLootRows(LootKey))
		{
			const int32 Floor = FMath::Max(Row.MinStage, FromFloor);
			if (Floor > Row.MaxStage || (OutFloor > 0 && Floor > OutFloor)) continue;
			if (OutFloor == 0 || Floor < OutFloor) { OutFloor = Floor; Rewards.Reset(); }
			FMissionReward& Reward = Rewards.AddDefaulted_GetRef();
			Reward.ItemType = Row.ItemType;
			Reward.ItemAmount = Row.ItemType != EItemType::None ? Row.ItemAmountMin : 0;
			Reward.ResourceType = Row.ResourceType;
			Reward.Amount = Row.ResourceAmountMin;
		}
		TArray<FText> Names;
		for (const CGRewardChip::FDisplayEntry& Entry : CGRewardChip::BuildDisplayEntries(Rewards))
		{
			Names.Add(FText::Format(NSLOCTEXT("Skyline", "RewardNameQty", "{0} {1}"),
				SkylineRewardName(GI, Entry), SkylineQuantityText(Entry)));
		}
		return FText::Join(NSLOCTEXT("Skyline", "RewardJoin", ", "), Names);
	};

	TArray<FText> Lines;
	const int32 NextGate = Side->GetSkylineNextBossFloor(SelectedTower);
	int32 BossFloor = 0;
	const FText BossText = NextGate > 0 ? Describe(Tower->BossLootKey, NextGate, BossFloor) : FText::GetEmpty();
	if (!BossText.IsEmpty())
	{
		Lines.Add(FText::Format(NSLOCTEXT("Skyline", "RewardBossLine", "{0}층 랜드마크 첫 돌파 · {1}"), FText::AsNumber(NextGate), BossText));
	}
	int32 MilestoneFloor = 0;
	const FText MilestoneText = Describe(Tower->MilestoneLootKey, Best + 1, MilestoneFloor);
	if (!MilestoneText.IsEmpty())
	{
		Lines.Add(FText::Format(NSLOCTEXT("Skyline", "RewardMilestoneLine", "{0}층 첫 돌파 · {1}"), FText::AsNumber(MilestoneFloor), MilestoneText));
	}
	if (Lines.IsEmpty()) Lines.Add(NSLOCTEXT("Skyline", "RewardNone", "남은 층 보상이 없습니다"));
	UIMgr->ShowNotification(FText::Join(FText::FromString(TEXT("\n")), Lines), 4.0f);
}

void USkylineScreenWidget::HandleBack()
{
	// 등반은 끝까지 본다 — 뒤로는 재생 중 아무것도 하지 않는다(공짜 건너뛰기 금지, DECISION_RECORDS §13.13). 결과에서 뒤로 = 로비
	switch (GetActiveScene())
	{
	case EScene::Climb:  return;
	case EScene::Result: HandleResultConfirm(); return;
	default: break;
	}

	// 전용 맵의 유일한 화면이라 닫을 곳이 없다 — 나가기 = 도시로 전환
	if (UCGGameInstance* GI = Cast<UCGGameInstance>(GetGameInstance()))
	{
		GI->TransitionToLevel(TEXT("MainMap_City"));
	}
}

void USkylineScreenWidget::HandleResultConfirm()
{
	ShowScene(EScene::Lobby);
	if (bLobbyDirty)
	{
		bLobbyDirty = false;
		RefreshAll();
	}
	else
	{
		// 등반·결과 동안 남은 시간 표시가 멈춰 있었다 — 변경이 없어도 다시 맞춘다
		RefreshWeeklyReset();
	}
	ShowTowerInWorld(true);
}

void USkylineScreenWidget::HandleSideContentChanged()
{
	if (bClimbInFlight || GetActiveScene() != EScene::Lobby)
	{
		bLobbyDirty = true;
		return;
	}
	RefreshAll();
	// 로비에서 최고 층이 바뀌면 3D 탑도 같은 층으로 — 글자만 바뀌고 불·링이 옛 층에 남지 않게
	ShowTowerInWorld(false);
}

void USkylineScreenWidget::ShowScene(EScene Scene)
{
	if (SceneSwitcher) SceneSwitcher->SetActiveWidgetIndex(static_cast<int32>(Scene));
}

USkylineScreenWidget::EScene USkylineScreenWidget::GetActiveScene() const
{
	return SceneSwitcher ? static_cast<EScene>(FMath::Clamp(SceneSwitcher->GetActiveWidgetIndex(), 0, 2)) : EScene::Lobby;
}

ASkylineGameMode* USkylineScreenWidget::GetSkylineGameMode() const
{
	UWorld* World = GetWorld();
	return World ? Cast<ASkylineGameMode>(World->GetAuthGameMode()) : nullptr;
}

// ─────────────────────────────── 등반 재생 ───────────────────────────────

void USkylineScreenWidget::BeginPlayback(bool bAutoRun)
{
	Playback.Start(RunResult);
	ClearStreak = 0;
	ScreenSparksSpawned = 0;
	ScreenSparksPeak = 0;
	ClimbSoundsPlayed = 0;
	if (PreloadedClimbSounds.Num() == 0)
	{
		UGameInstance* PreloadGI = GetGameInstance();
		USoundManagerSubsystem* SoundMgr = PreloadGI ? PreloadGI->GetSubsystem<USoundManagerSubsystem>() : nullptr;
		for (const FGameplayTag& Tag : { FGameplayTag(CGUISoundTags::GachaBoxTok), FGameplayTag(CGUISoundTags::GachaBoxLand),
			FGameplayTag(CGUISoundTags::GachaBoxStamp), FGameplayTag(CGUISoundTags::GachaBoxJolt1) })
		{
			bool bFound = false;
			const FUISoundTable SoundData = SoundMgr ? SoundMgr->GetUISoundData(Tag, bFound) : FUISoundTable();
			if (USoundBase* Sound = (bFound && !SoundData.Sound.IsNull()) ? SoundData.Sound.LoadSynchronous() : nullptr)
			{
				PreloadedClimbSounds.Add(Sound);
			}
		}
	}

	ResetClimbScene();
	BuildAceStrip();
	if (ASkylineGameMode* GameMode = GetSkylineGameMode())
	{
		GameMode->BeginClimbPresentation(RunResult.TowerKey, RunResult.FromFloor);
	}
	ShowScene(EScene::Climb);
	bPlaybackActive = true;
	ClimbPhase = EClimbPhase::Idle;
	if (bAutoRun) StartNextBeat();
}

void USkylineScreenWidget::ResetClimbScene()
{
	LogEntries.Reset();
	for (USkylineLogRowWidget* Row : LogRows)
	{
		if (Row) Row->SetVisibility(ESlateVisibility::Collapsed);
	}
	if (RecordSwitcher) RecordSwitcher->SetActiveWidgetIndex(0);
	if (RecordBestText) RecordBestText->SetText(FText::Format(NSLOCTEXT("Skyline", "RecordBest", "{0}F"), FText::AsNumber(RunResult.FromFloor)));
	if (MeterFillOk) MeterFillOk->SetVisibility(ESlateVisibility::HitTestInvisible);
	if (MeterFillFail) MeterFillFail->SetVisibility(ESlateVisibility::Collapsed);
	if (ClashRow) ClashRow->SetRenderTranslation(FVector2D::ZeroVector);
	ShakeElapsed = -1.f;
	RecordBumpElapsed = -1.f;
	if (RecordSwitcher) RecordSwitcher->SetRenderTranslation(FVector2D::ZeroVector);
	ScreenShakeElapsed = -1.f;
	if (SceneSwitcher) SceneSwitcher->SetRenderTranslation(FVector2D::ZeroVector);
	ScreenSparks.Reset();
	SetMeter(0.f, 0.f, true);
	SetBossBand(false, true);
}

void USkylineScreenWidget::BuildAceStrip()
{
	UGameInstance* GI = GetGameInstance();
	UTableManagerSubsystem* TableMgr = GI ? GI->GetSubsystem<UTableManagerSubsystem>() : nullptr;
	UEmployeeManager* EmployeeMgr = GI ? GI->GetSubsystem<UEmployeeManager>() : nullptr;
	if (!AceStripBox || !TableMgr) return;

	const TSubclassOf<UUserWidget> CardClass = TableMgr->GetWidgetClass(EWidgetType::SkylineAceCard);
	if (!CardClass)
	{
		UE_LOG(LogTemp, Warning, TEXT("[SkylineScreen] SkylineAceCard 위젯 클래스 미등록 (DT_WidgetClass 확인)"));
		return;
	}
	const FSkylineTowerRow* Tower = TableMgr->GetSkylineTower(RunResult.TowerKey);
	const bool bAllStar = Tower && Tower->bAllStar;

	// 빈 슬롯은 조건 대상이 될 수 없고 힘도 0 이라 카드를 만들지 않는다
	AceCardSource.Reset();
	for (int32 Index = 0; Index < RunResult.Aces.Num(); ++Index)
	{
		if (!RunResult.Aces[Index].IsEmpty()) AceCardSource.Add(Index);
	}

	while (AceCards.Num() > AceCardSource.Num())
	{
		if (USkylineAceCardWidget* Extra = AceCards.Pop()) Extra->RemoveFromParent();
	}
	while (AceCards.Num() < AceCardSource.Num())
	{
		USkylineAceCardWidget* Card = CreateWidget<USkylineAceCardWidget>(this, CardClass);
		if (!Card) break;
		if (UHorizontalBoxSlot* CardSlot = AceStripBox->AddChildToHorizontalBox(Card))
		{
			CardSlot->SetPadding(FMargin(AceCards.Num() > 0 ? AceCardGap : 0.f, 0.f, 0.f, 0.f));
			CardSlot->SetVerticalAlignment(VAlign_Bottom);
		}
		AceCards.Add(Card);
	}

	const FText Mul = SkylineMulLabel(Tower ? Tower->ConditionMul : 1.5f);
	for (int32 CardIndex = 0; CardIndex < AceCards.Num() && CardIndex < AceCardSource.Num(); ++CardIndex)
	{
		const FSkylineAce& Ace = RunResult.Aces[AceCardSource[CardIndex]];
		if (bAllStar)
		{
			AceCards[CardIndex]->SetBuilding(Ace);
		}
		else
		{
			AceCards[CardIndex]->SetAce(Ace, EmployeeMgr ? EmployeeMgr->FindEmployee(Ace.EmployeeID) : nullptr);
		}
		AceCards[CardIndex]->SetHot(false, Mul, /*bInstant*/ true);
	}
}

void USkylineScreenWidget::StartNextBeat()
{
	const int32 Index = Playback.Advance();
	if (Index == INDEX_NONE)
	{
		FinishPlayback();
		return;
	}
	PresentBeat(Index, false);
	ClimbPhase = EClimbPhase::Work;
	PhaseSecondsLeft = Playback.GetBeat(BeatTuning, Index).WorkMs / 1000.f;
}

FText USkylineScreenWidget::GetFloorName(const FSkylineFloorBeat& Beat) const
{
	if (Beat.bBoss)
	{
		const USideContentSubsystem* Side = GetSide();
		return Side ? Side->GetFloorTenantName(Beat.Floor) : FText::GetEmpty();
	}
	UGameInstance* GI = GetGameInstance();
	const UTableManagerSubsystem* TableMgr = GI ? GI->GetSubsystem<UTableManagerSubsystem>() : nullptr;
	const FSkylineTenantRow* Tenant = TableMgr ? TableMgr->GetSkylineTenant(Beat.TenantRow) : nullptr;
	return Tenant ? Tenant->DisplayName : FText::GetEmpty();
}

void USkylineScreenWidget::PresentBeat(int32 Index, bool bInstant)
{
	if (!RunResult.Floors.IsValidIndex(Index)) return;
	const FSkylineFloorBeat& Beat = RunResult.Floors[Index];

	UGameInstance* GI = GetGameInstance();
	UTableManagerSubsystem* TableMgr = GI ? GI->GetSubsystem<UTableManagerSubsystem>() : nullptr;
	const FSkylineTowerRow* Tower = TableMgr ? TableMgr->GetSkylineTower(RunResult.TowerKey) : nullptr;
	const FText FloorLabel = FText::Format(NSLOCTEXT("Skyline", "ClimbFloorLabel", "{0}F"), FText::AsNumber(Beat.Floor));

	if (ClimbFloorText) ClimbFloorText->SetText(FText::AsNumber(Beat.Floor));
	CounterPopAlpha = (bInstant || USettingsManagerSubsystem::IsReduceMotion(this)) ? 1.f : 0.f;
	if (TenantFloorText) TenantFloorText->SetText(FloorLabel);

	// 입주사 — 일반 층 = 굴린 DT_SkylineTenant 행, 보스 층 = 층 밴드의 보스 이름
	const FText Name = GetFloorName(Beat);
	const FSkylineTenantRow* Tenant = (!Beat.bBoss && TableMgr) ? TableMgr->GetSkylineTenant(Beat.TenantRow) : nullptr;
	if (!Beat.bBoss && !Tenant)
	{
		UE_LOG(LogTemp, Warning, TEXT("[SkylineScreen] DT_SkylineTenant 행 없음: %s (층 %d)"), *Beat.TenantRow.ToString(), Beat.Floor);
	}
	if (TenantNameText) TenantNameText->SetText(Name);
	if (TenantSubText)
	{
		TenantSubText->SetText(Beat.bBoss
			? FText::Format(NSLOCTEXT("Skyline", "TenantBossSub", "{0}층 랜드마크"), FText::AsNumber(Beat.Floor))
			: (Tenant ? Tenant->Subtitle : FText::GetEmpty()));
	}
	if (TenantLogoWell)
	{
		TenantLogoWell->SetVisibility(Beat.bBoss ? ESlateVisibility::Collapsed : ESlateVisibility::HitTestInvisible);
		if (Tenant) TenantLogoWell->SetBrushColor(Tenant->LogoColor);
	}
	if (TenantLogoText) TenantLogoText->SetText(Tenant ? FText::FromString(Tenant->LogoLetter.Left(1)) : FText::GetEmpty());
	if (TenantBossLogo) TenantBossLogo->SetVisibility(Beat.bBoss ? ESlateVisibility::HitTestInvisible : ESlateVisibility::Collapsed);
	if (TenantRequirementText) TenantRequirementText->SetText(FSkylineLobbyView::MakeRequirementText(Beat.Requirement, Beat.EffectivePower));

	// 조건 — 보스 층·조건 없는 층은 「조건 없음」, 일반 층은 대상 에이스의 분야(콜라보 타워는 대상 빌딩의 업종) ×배율
	const bool bCondition = !Beat.bBoss && RunResult.Aces.IsValidIndex(Beat.ConditionAceIndex);
	const FText Mul = SkylineMulLabel(Tower ? Tower->ConditionMul : 1.5f);
	FText ConditionLabel = Beat.bBoss ? NSLOCTEXT("Skyline", "ConditionBoss", "랜드마크 · 조건 없음") : NSLOCTEXT("Skyline", "ConditionNone", "이번 층은 조건이 없습니다");
	UTexture2D* ConditionTexture = nullptr;
	if (bCondition && TableMgr)
	{
		const FSkylineAce& Ace = RunResult.Aces[Beat.ConditionAceIndex];
		if (Tower && Tower->bAllStar)
		{
			bool bHasInfo = false;
			const FCompanyInfoTable Info = TableMgr->GetCompanyInfo(Ace.Industry, bHasInfo);
			ConditionLabel = FText::Format(NSLOCTEXT("Skyline", "ConditionIndustryBuilding", "{0} 업종 {1}"), bHasInfo ? Info.DisplayName : FText::GetEmpty(), Mul);
			ConditionTexture = (bHasInfo && !Info.GlyphIcon.IsNull()) ? Info.GlyphIcon.LoadSynchronous() : nullptr;
		}
		else
		{
			ConditionLabel = FText::Format(NSLOCTEXT("Skyline", "ConditionDiscipline", "{0} 분야 {1}"), TableMgr->GetDisciplineDisplayName(Ace.Industry, Ace.Slot), Mul);
			ConditionTexture = UGlobalUtilFunctions::GetDisciplineIcon(Ace.Slot, GetDisciplineCountForCompany(Ace.Industry));
		}
	}
	if (ConditionText) ConditionText->SetText(ConditionLabel);
	if (ConditionIcon)
	{
		if (ConditionTexture) ConditionIcon->SetBrushResourceObject(ConditionTexture);
		ConditionIcon->SetVisibility(ConditionTexture ? ESlateVisibility::HitTestInvisible : ESlateVisibility::Collapsed);
	}
	// 왕관은 보스 층에만 — 조건 없는 일반 층에 왕관이 뜨면 보스로 읽힌다
	if (ConditionBossIcon) ConditionBossIcon->SetVisibility(Beat.bBoss ? ESlateVisibility::HitTestInvisible : ESlateVisibility::Collapsed);
	if (ConditionDiceChip) ConditionDiceChip->SetVisibility(bCondition ? ESlateVisibility::HitTestInvisible : ESlateVisibility::Collapsed);

	// 파워 대결 — 막대 끝 = 둘 중 큰 값의 1.15배(시안), 실패 표시는 판정 순간에
	if (ClashPowerText) ClashPowerText->SetText(FSkylineLobbyView::MakePowerText(Beat.EffectivePower));
	if (ClashRequirementText) ClashRequirementText->SetText(FSkylineLobbyView::MakeRequirementText(Beat.Requirement, Beat.EffectivePower));
	if (MeterFillOk) MeterFillOk->SetVisibility(ESlateVisibility::HitTestInvisible);
	if (MeterFillFail) MeterFillFail->SetVisibility(ESlateVisibility::Collapsed);
	const float Span = FMath::Max3(Beat.EffectivePower, Beat.Requirement, 1.f) * 1.15f;
	SetMeter(Beat.EffectivePower / Span, Beat.Requirement / Span, bInstant);

	for (int32 CardIndex = 0; CardIndex < AceCards.Num() && CardIndex < AceCardSource.Num(); ++CardIndex)
	{
		if (AceCards[CardIndex]) AceCards[CardIndex]->SetHot(bCondition && AceCardSource[CardIndex] == Beat.ConditionAceIndex, Mul, bInstant);
	}

	if (Beat.bBoss)
	{
		if (BossBandTitle) BossBandTitle->SetText(FText::Format(NSLOCTEXT("Skyline", "BossBandTitle", "{0}층 랜드마크"), FText::AsNumber(Beat.Floor)));
		if (BossFloorText) BossFloorText->SetText(FloorLabel);
		if (BossNameText) BossNameText->SetText(Name);
		if (BossRequirementText) BossRequirementText->SetText(FSkylineLobbyView::MakeRequirementText(Beat.Requirement, Beat.EffectivePower));
	}
	SetBossBand(Beat.bBoss, bInstant);

	if (ASkylineGameMode* GameMode = GetSkylineGameMode()) GameMode->FocusClimbFloor(Beat.Floor);
}

void USkylineScreenWidget::ResolveBeat(int32 Index, bool bInstant)
{
	if (!RunResult.Floors.IsValidIndex(Index)) return;
	const FSkylineFloorBeat& Beat = RunResult.Floors[Index];

	const bool bReduceMotion = USettingsManagerSubsystem::IsReduceMotion(this);
	if (Beat.bPassed)
	{
		if (ASkylineGameMode* GameMode = GetSkylineGameMode()) GameMode->MarkClimbFloorCleared(Beat.Floor);
		PushLog(Beat, bInstant);
		const int32 Gain = Beat.Floor - RunResult.FromFloor;
		if (Gain > 0)
		{
			if (RecordSwitcher) RecordSwitcher->SetActiveWidgetIndex(1);
			if (RecordGainText) RecordGainText->SetText(FText::Format(NSLOCTEXT("Skyline", "RecordGain", "+{0}"), FText::AsNumber(Gain)));
			if (!bInstant && !bReduceMotion) RecordBumpElapsed = 0.f;
		}
		// 랜드마크 돌파 = 띠가 왼쪽으로 빠르게 빠진다(일반 퇴장은 들어온 길 그대로)
		if (Beat.bBoss && !bInstant && !bReduceMotion && BossBand && BossAlpha > 0.f)
		{
			BossTarget = 0.f;
			BossExitElapsed = 0.f;
		}
		else
		{
			SetBossBand(false, bInstant);
		}
		if (!bInstant) PlayClearJuice(Beat);
		return;
	}

	if (!bInstant) PlayClimbSound(CGUISoundTags::GachaBoxJolt1, 1.f, 1.f);

	if (MeterFillOk) MeterFillOk->SetVisibility(ESlateVisibility::Collapsed);
	if (MeterFillFail) MeterFillFail->SetVisibility(ESlateVisibility::HitTestInvisible);
	ShakeElapsed = bInstant ? -1.f : 0.f;
	if (ClashRow) ClashRow->SetRenderTranslation(FVector2D::ZeroVector);
}

void USkylineScreenWidget::PushLog(const FSkylineFloorBeat& Beat, bool bInstant)
{
	FLogEntry Entry;
	Entry.Floor = Beat.Floor;
	Entry.bBoss = Beat.bBoss;
	// 보스 줄은 이름만 — 줄 폭(약 320)에 "보스 돌파 · " 를 붙이면 긴 보스 이름이 21pt 아래로 줄어든다(왕관·금빛 판이 보스를 말한다)
	Entry.Label = GetFloorName(Beat);
	LogEntries.Insert(Entry, 0);
	if (LogEntries.Num() > LogRowsMax) LogEntries.SetNum(FMath::Max(LogRowsMax, 0));

	UGameInstance* GI = GetGameInstance();
	UTableManagerSubsystem* TableMgr = GI ? GI->GetSubsystem<UTableManagerSubsystem>() : nullptr;
	if (!LogListBox || !TableMgr) return;
	const TSubclassOf<UUserWidget> RowClass = TableMgr->GetWidgetClass(EWidgetType::SkylineLogRow);
	if (!RowClass)
	{
		UE_LOG(LogTemp, Warning, TEXT("[SkylineScreen] SkylineLogRow 위젯 클래스 미등록 (DT_WidgetClass 확인)"));
		return;
	}
	while (LogRows.Num() < LogEntries.Num())
	{
		USkylineLogRowWidget* Row = CreateWidget<USkylineLogRowWidget>(this, RowClass);
		if (!Row) break;
		if (UVerticalBoxSlot* RowSlot = LogListBox->AddChildToVerticalBox(Row))
		{
			RowSlot->SetPadding(FMargin(0.f, LogRows.Num() > 0 ? LogRowGap : 0.f, 0.f, 0.f));
		}
		LogRows.Add(Row);
	}

	// 줄을 끼워 넣지 않고 위에서부터 다시 채운다 — 맨 위(방금 돌파)만 밀려 들어온다
	for (int32 RowIndex = 0; RowIndex < LogRows.Num(); ++RowIndex)
	{
		USkylineLogRowWidget* Row = LogRows[RowIndex];
		if (!Row) continue;
		if (!LogEntries.IsValidIndex(RowIndex))
		{
			Row->SetVisibility(ESlateVisibility::Collapsed);
			continue;
		}
		Row->SetVisibility(ESlateVisibility::HitTestInvisible);
		Row->SetRow(LogEntries[RowIndex].Floor, LogEntries[RowIndex].Label, LogEntries[RowIndex].bBoss);
		if (RowIndex == 0) Row->PlayEnter(bInstant);
	}
}

void USkylineScreenWidget::SetMeter(float FillAlpha, float MarkerAlpha, bool bInstant)
{
	const float Marker = FMath::Clamp(MarkerAlpha, 0.f, 1.f);
	SkylineSetFillWeight(MeterMarkerRow, 0, Marker);
	SkylineSetFillWeight(MeterMarkerRow, 2, 1.f - Marker);

	MeterFrom = bInstant ? FillAlpha : MeterTo;
	MeterTo = FMath::Clamp(FillAlpha, 0.f, 1.f);
	MeterAlpha = bInstant ? 1.f : 0.f;
	ApplyMeterFill(bInstant ? MeterTo : MeterFrom);
}

void USkylineScreenWidget::ApplyMeterFill(float Alpha)
{
	// 넘침 곡선이 1 을 살짝 넘길 수 있다 — 칸 가중치는 0~1 안에서만
	const float Clamped = FMath::Clamp(Alpha, 0.f, 1.f);
	SkylineSetFillWeight(MeterFillRow, 0, Clamped);
	SkylineSetFillWeight(MeterFillRow, 1, 1.f - Clamped);
}

void USkylineScreenWidget::SetBossBand(bool bIn, bool bInstant)
{
	BossTarget = bIn ? 1.f : 0.f;
	if (bIn || bInstant) BossExitElapsed = -1.f;
	if (bInstant) BossAlpha = BossTarget;
	if (BossBand) BossBand->SetVisibility((BossAlpha > 0.f || BossTarget > 0.f) ? ESlateVisibility::HitTestInvisible : ESlateVisibility::Collapsed);
	UpdateClimbAnimations(0.f);
}

void USkylineScreenWidget::UpdateClimbAnimations(float DeltaSeconds)
{
	// 층수 쾅(시안 slam): 위에서 가속 낙하해 박히고(0~70%) 세로 0.9 로 눌렸다(~82%) 1.0 — 1.0 을 넘지 않는다
	if (ClimbFloorRow)
	{
		CounterPopAlpha = FMath::Min(CounterPopAlpha + DeltaSeconds / FMath::Max(CounterPopSeconds, KINDA_SMALL_NUMBER), 1.f);
		const float T = CounterPopAlpha;
		float DropY = 0.f;
		float ScaleY = 1.f;
		float Opacity = 1.f;
		if (T < 0.7f)
		{
			const float Fall = GachaFXMath::CubicBezier(T / 0.7f, .55f, 0.f, .9f, .4f);
			DropY = -CounterDropHeight * (1.f - Fall);
			Opacity = Fall;
		}
		else if (T < 0.82f)
		{
			ScaleY = 1.f - 0.1f * GachaFXMath::CubicBezier((T - 0.7f) / 0.12f, .55f, 0.f, .9f, .4f);
		}
		else if (T < 1.f)
		{
			ScaleY = 0.9f + 0.1f * GachaFXMath::CubicBezier((T - 0.82f) / 0.18f, .55f, 0.f, .9f, .4f);
		}
		// 피벗은 가운데(WBP) — 눌림이 바닥 기준으로 보이게 줄어든 만큼 아래로 민다
		const float RowHeight = static_cast<float>(ClimbFloorRow->GetCachedGeometry().GetLocalSize().Y);
		FWidgetTransform Pop;
		Pop.Translation = FVector2D(0.f, DropY + RowHeight * (1.f - ScaleY) * 0.5f);
		Pop.Scale = FVector2D(1.f, ScaleY);
		ClimbFloorRow->SetRenderTransform(Pop);
		ClimbFloorRow->SetRenderOpacity(Opacity);
	}

	if (MeterAlpha < 1.f)
	{
		MeterAlpha = FMath::Min(MeterAlpha + DeltaSeconds / FMath::Max(MeterSeconds, KINDA_SMALL_NUMBER), 1.f);
		ApplyMeterFill(FMath::Lerp(MeterFrom, MeterTo, GachaFXMath::CubicBezier(MeterAlpha, .3f, 1.7f, .5f, 1.f)));
	}

	// 기록 칩 툭(시안 bump ease-out)
	if (RecordBumpElapsed >= 0.f && RecordSwitcher)
	{
		RecordBumpElapsed += DeltaSeconds;
		const float T = FMath::Min(RecordBumpElapsed / FMath::Max(RecordBumpSeconds, KINDA_SMALL_NUMBER), 1.f);
		RecordSwitcher->SetRenderTranslation(FVector2D(0.f, -RecordBumpOffset * (1.f - GachaFXMath::EaseOut(T))));
		if (T >= 1.f) RecordBumpElapsed = -1.f;
	}

	// 랜드마크 돌파 화면 흔들림(시안 fshk 0.26초, 25% 마디)
	if (ScreenShakeElapsed >= 0.f && SceneSwitcher)
	{
		ScreenShakeElapsed += DeltaSeconds;
		const float T = ScreenShakeElapsed / FMath::Max(ScreenShakeSeconds, KINDA_SMALL_NUMBER);
		static const FVector2D Keys[] = { FVector2D(0.f, 0.f), FVector2D(-10.f, 6.f), FVector2D(9.f, -5.f), FVector2D(-5.f, 3.f), FVector2D(0.f, 0.f) };
		constexpr int32 Segments = UE_ARRAY_COUNT(Keys) - 1;
		FVector2D Offset = FVector2D::ZeroVector;
		if (T < 1.f)
		{
			const float Scaled = T * Segments;
			const int32 Key = FMath::Clamp(FMath::FloorToInt(Scaled), 0, Segments - 1);
			Offset = FMath::Lerp(Keys[Key], Keys[Key + 1], Scaled - Key);
		}
		else
		{
			ScreenShakeElapsed = -1.f;
		}
		SceneSwitcher->SetRenderTranslation(Offset);
	}

	// 랜드마크 돌파: 띠가 왼쪽으로 가속 퇴장(시안 cubic-bezier(.6,0,.9,.4) · −115%)
	if (BossBand && BossExitElapsed >= 0.f)
	{
		BossExitElapsed += DeltaSeconds;
		const float T = FMath::Min(BossExitElapsed / FMath::Max(BossBandExitSeconds, KINDA_SMALL_NUMBER), 1.f);
		const float Width = FMath::Max(static_cast<float>(BossBand->GetCachedGeometry().GetLocalSize().X), 2400.f);
		BossBand->SetRenderTranslation(FVector2D(-Width * 1.15f * GachaFXMath::CubicBezier(T, .6f, 0.f, .9f, .4f), 0.f));
		if (T >= 1.f)
		{
			BossExitElapsed = -1.f;
			BossAlpha = 0.f;
			BossTarget = 0.f;
			BossBand->SetVisibility(ESlateVisibility::Collapsed);
		}
	}
	// 보스 띠: 오른쪽 화면 밖에서 밀려 들어오고, 판정이 나면 같은 길로 빠진다
	else if (BossBand)
	{
		const float Step = DeltaSeconds / FMath::Max(BossBandSeconds, KINDA_SMALL_NUMBER);
		BossAlpha = BossTarget > BossAlpha ? FMath::Min(BossAlpha + Step, BossTarget) : FMath::Max(BossAlpha - Step, BossTarget);
		const float Offscreen = FMath::Max(BossBand->GetCachedGeometry().GetLocalSize().X, 2400.f) * 1.1f;
		BossBand->SetRenderTranslation(FVector2D(Offscreen * (1.f - SkylineEaseOut(BossAlpha)), 0.f));
		if (BossAlpha <= 0.f && BossTarget <= 0.f && BossBand->GetVisibility() != ESlateVisibility::Collapsed)
		{
			BossBand->SetVisibility(ESlateVisibility::Collapsed);
		}
	}

	// 실패 흔들림(시안 keyframes 0 → −18 → 16 → −10 → 6 → 0)
	if (ShakeElapsed >= 0.f && ClashRow)
	{
		ShakeElapsed += DeltaSeconds;
		const float T = ShakeElapsed / FMath::Max(ShakeSeconds, KINDA_SMALL_NUMBER);
		static const float Keys[] = { 0.f, -18.f, 16.f, -10.f, 6.f, 0.f };
		constexpr int32 Segments = UE_ARRAY_COUNT(Keys) - 1;
		float Offset = 0.f;
		if (T < 1.f)
		{
			const float Scaled = T * Segments;
			const int32 Key = FMath::Clamp(FMath::FloorToInt(Scaled), 0, Segments - 1);
			Offset = FMath::Lerp(Keys[Key], Keys[Key + 1], Scaled - Key);
		}
		else
		{
			ShakeElapsed = -1.f;
		}
		ClashRow->SetRenderTranslation(FVector2D(Offset, 0.f));
	}
}

void USkylineScreenWidget::NativeTick(const FGeometry& MyGeometry, float InDeltaTime)
{
	Super::NativeTick(MyGeometry, InDeltaTime);
	if (ResultEnterAlpha < 1.f) UpdateResultEnter(InDeltaTime);
	if (RecordRibbonElapsed >= 0.f) UpdateRecordRibbon(InDeltaTime);
	// 마지막 층 불꽃은 결과로 넘어간 뒤에도 0.5초 안에 스스로 끝난다
	if (ScreenSparks.Num() > 0) UpdateScreenSparks(InDeltaTime);
	if (!bPlaybackActive) return;

	UpdateClimbAnimations(InDeltaTime);
	if (ClimbPhase == EClimbPhase::Idle) return;

	PhaseSecondsLeft -= InDeltaTime;
	if (PhaseSecondsLeft > 0.f) return;

	const int32 Index = Playback.GetCurrentIndex();
	switch (ClimbPhase)
	{
	case EClimbPhase::Work:
		ResolveBeat(Index, false);
		if (RunResult.Floors.IsValidIndex(Index) && RunResult.Floors[Index].bPassed)
		{
			ClimbPhase = EClimbPhase::Slam;
			PhaseSecondsLeft = Playback.GetBeat(BeatTuning, Index).SlamMs / 1000.f;
		}
		else
		{
			ClimbPhase = EClimbPhase::FailHold;
			PhaseSecondsLeft = FailHoldSeconds;
		}
		break;
	case EClimbPhase::Slam:
		StartNextBeat();
		break;
	case EClimbPhase::FailHold:
		FinishPlayback();
		break;
	default:
		break;
	}
}

void USkylineScreenWidget::FinishPlayback()
{
	if (!bPlaybackActive) return;
	bPlaybackActive = false;
	ClimbPhase = EClimbPhase::Idle;
	Playback.SkipToEnd();
	SetBossBand(false, true);
	ShakeElapsed = -1.f;
	ScreenShakeElapsed = -1.f;
	if (SceneSwitcher) SceneSwitcher->SetRenderTranslation(FVector2D::ZeroVector);
	RecordBumpElapsed = -1.f;
	if (RecordSwitcher) RecordSwitcher->SetRenderTranslation(FVector2D::ZeroVector);
	UE_LOG(LogTemp, Display, TEXT("[SkylineJuice] 화면 돌파 연출: 연속 돌파 %d · 화면 불꽃 %d(최대 동시 %d, 남음 %d) · 소리 %d"),
		ClearStreak, ScreenSparksSpawned, ScreenSparksPeak, ScreenSparks.Num(), ClimbSoundsPlayed);

	// 건너뛰기·중단이어도 빌딩 불은 도달 층까지 한 번에 켠다(번쩍임 없음)
	if (ASkylineGameMode* GameMode = GetSkylineGameMode()) GameMode->ShowClimbResult(RunResult.ReachedFloor);
	ShowResult();
}

void USkylineScreenWidget::SkipPlayback()
{
	if (!bPlaybackActive) return;
	Playback.SkipToEnd();
	CutClimbJuice();
	FinishPlayback();
}

// ─────────────────────────────── 층 돌파 연출(B안) ───────────────────────────────

void USkylineScreenWidget::PlayClearJuice(const FSkylineFloorBeat& Beat)
{
	++ClearStreak;
	if (ASkylineGameMode* GameMode = GetSkylineGameMode()) GameMode->PlayClimbClearJuice(Beat.Floor, Beat.bBoss);
	if (!USettingsManagerSubsystem::IsReduceMotion(this))
	{
		SpawnScreenSparks(Beat.bBoss);
		if (Beat.bBoss) ScreenShakeElapsed = 0.f;
	}

	// 한 액션 = 한 소리 묶음 — 앞 층 소리가 남았으면 짧게 걷고 낸다
	for (const TWeakObjectPtr<UAudioComponent>& Previous : ClimbSounds)
	{
		if (UAudioComponent* Component = Previous.Get()) Component->FadeOut(0.04f, 0.f);
	}
	ClimbSounds.Reset();
	if (Beat.bBoss)
	{
		PlayClimbSound(CGUISoundTags::GachaBoxStamp, 1.f, 1.f);
		return;
	}
	PlayClimbSound(CGUISoundTags::GachaBoxTok, 1.f, 1.f + ClearPitchStep * static_cast<float>(ClearStreak - 1));
	PlayClimbSound(CGUISoundTags::GachaBoxLand, ClearPopVolume, 1.f);
}

void USkylineScreenWidget::CutClimbJuice()
{
	ScreenSparks.Reset();
	ScreenShakeElapsed = -1.f;
	if (SceneSwitcher) SceneSwitcher->SetRenderTranslation(FVector2D::ZeroVector);
	StopClimbSounds();
	if (ASkylineGameMode* GameMode = GetSkylineGameMode()) GameMode->CutClimbJuice();
}

void USkylineScreenWidget::SpawnScreenSparks(bool bLandmark)
{
	// 출발점 = 큰 층수 줄의 아래 가운데(이 위젯 로컬 = 가상 해상도 단위, 시안 px 와 같다)
	const FGeometry& MyGeo = GetCachedGeometry();
	FVector2D Origin(MyGeo.GetLocalSize().X * 0.5f, 300.f);
	if (ClimbFloorRow)
	{
		const FGeometry& RowGeo = ClimbFloorRow->GetCachedGeometry();
		const FVector2D RowSize = RowGeo.GetLocalSize();
		if (RowSize.X > 0.0 && RowSize.Y > 0.0)
		{
			Origin = MyGeo.AbsoluteToLocal(RowGeo.LocalToAbsolute(FVector2D(RowSize.X * 0.5f, RowSize.Y)));
		}
	}
	// 바닥선 = 기록 칩 윗변 — 위로 튀는 부채꼴은 그대로, 칩 글자 위로는 그리지 않는다
	float FloorY = TNumericLimits<float>::Max();
	if (RecordSwitcher)
	{
		const FGeometry& ChipGeo = RecordSwitcher->GetCachedGeometry();
		if (ChipGeo.GetLocalSize().Y > 0.0)
		{
			FloorY = static_cast<float>(MyGeo.AbsoluteToLocal(ChipGeo.LocalToAbsolute(FVector2D::ZeroVector)).Y);
			Origin.Y = FMath::Min(Origin.Y, static_cast<double>(FloorY - 2.f));
		}
	}
	constexpr int32 MaxScreenSparks = 128;
	const int32 Count = bLandmark ? LandmarkScreenSparkCount : ScreenSparkCount;
	const float BaseSpeed = bLandmark ? LandmarkScreenSparkSpeed : ScreenSparkSpeed;
	for (int32 Index = 0; Index < Count; ++Index)
	{
		if (ScreenSparks.Num() >= MaxScreenSparks) ScreenSparks.RemoveAt(0, 1, EAllowShrinking::No);
		// 시안 sparks2D(): 위쪽 부채꼴 π·(1.05~1.95), 속도 × (0.5~1.5), 가로 × 0.9
		const float Angle = PI * (1.05f + ScreenSparkRng.FRand() * 0.9f);
		const float Speed = BaseSpeed * (0.5f + ScreenSparkRng.FRand());
		FScreenSpark& Spark = ScreenSparks.AddDefaulted_GetRef();
		Spark.Pos = FVector2D(Origin.X + (ScreenSparkRng.FRand() - 0.5f) * ScreenSparkSpread, Origin.Y);
		Spark.Vel = FVector2D(FMath::Cos(Angle) * Speed * 0.9f, FMath::Sin(Angle) * Speed);
		Spark.Life = 0.32f + ScreenSparkRng.FRand() * 0.22f;
		Spark.Width = 4.f + ScreenSparkRng.FRand() * 6.f;
		Spark.FloorY = FloorY;
		Spark.Color = ScreenSparkRng.FRand() < 0.6f ? ScreenSparkGold : FLinearColor::White;
	}
	ScreenSparksSpawned += Count;
	ScreenSparksPeak = FMath::Max(ScreenSparksPeak, ScreenSparks.Num());
}

void USkylineScreenWidget::UpdateScreenSparks(float DeltaSeconds)
{
	const float Dt = FMath::Min(DeltaSeconds, 0.05f);
	for (int32 Index = ScreenSparks.Num() - 1; Index >= 0; --Index)
	{
		FScreenSpark& Spark = ScreenSparks[Index];
		Spark.Life -= Dt;
		if (Spark.Life <= 0.f)
		{
			ScreenSparks.RemoveAtSwap(Index, 1, EAllowShrinking::No);
			continue;
		}
		Spark.Vel.Y += ScreenSparkGravity * Dt;
		Spark.Pos += Spark.Vel * Dt;
		// 중력으로 되떨어져 바닥선을 넘으면 거기서 끝낸다
		if (Spark.Vel.Y > 0.0 && Spark.Pos.Y >= Spark.FloorY)
		{
			ScreenSparks.RemoveAtSwap(Index, 1, EAllowShrinking::No);
		}
	}
}

int32 USkylineScreenWidget::NativePaint(const FPaintArgs& Args, const FGeometry& AllottedGeometry, const FSlateRect& MyCullingRect,
	FSlateWindowElementList& OutDrawElements, int32 LayerId, const FWidgetStyle& InWidgetStyle, bool bParentEnabled) const
{
	const int32 MaxLayer = Super::NativePaint(Args, AllottedGeometry, MyCullingRect, OutDrawElements, LayerId, InWidgetStyle, bParentEnabled);
	if (ScreenSparks.Num() == 0)
	{
		return MaxLayer;
	}
	// 모든 장면 위 한 층 — 선 굵기는 화면 픽셀이라 로컬 단위에 배율을 곱한다
	const int32 SparkLayer = MaxLayer + 1;
	const FPaintGeometry PaintGeometry = AllottedGeometry.ToPaintGeometry();
	// 생성 때 잰 칩 윗변은 같은 프레임에 시작하는 기록 칩 툭(−14)·흔들림으로 낡는다 — 그리는 프레임의 칩 윗변으로 다시 자른다
	double LiveChipTop = TNumericLimits<double>::Max();
	if (RecordSwitcher && RecordSwitcher->IsVisible())
	{
		// AllottedGeometry 와 같은 페인트 공간 ― 캐시 지오메트리(데스크톱 공간)는 창이 화면 원점에 없으면 어긋난다
		const FGeometry& ChipGeo = RecordSwitcher->GetPaintSpaceGeometry();
		if (ChipGeo.GetLocalSize().Y > 0.0)
		{
			LiveChipTop = AllottedGeometry.AbsoluteToLocal(ChipGeo.LocalToAbsolute(FVector2D::ZeroVector)).Y;
		}
	}
	TArray<FVector2D> Points;
	Points.SetNum(2);
	for (const FScreenSpark& Spark : ScreenSparks)
	{
		// 두 끝을 바닥선에서 자른다 — 꼬리가 칩 글자 위로 내려오지 않게
		FVector2D Head = Spark.Pos;
		FVector2D Tail = Spark.Pos - Spark.Vel * 0.03f;
		const double Floor = FMath::Min(static_cast<double>(Spark.FloorY), LiveChipTop);
		if (Head.Y > Floor && Tail.Y > Floor) continue;
		if (Head.Y > Floor || Tail.Y > Floor)
		{
			FVector2D& Below = Head.Y > Floor ? Head : Tail;
			const FVector2D& Above = Head.Y > Floor ? Tail : Head;
			const double Span = Below.Y - Above.Y;
			Below = Span > 0.0 ? FMath::Lerp(Above, Below, (Floor - Above.Y) / Span) : Above;
		}
		Points[0] = Head;
		Points[1] = Tail;
		FLinearColor Color = Spark.Color;
		Color.A = FMath::Min(1.f, Spark.Life / 0.2f);
		FSlateDrawElement::MakeLines(OutDrawElements, SparkLayer, PaintGeometry, Points, ESlateDrawEffect::None, Color, true,
			Spark.Width * AllottedGeometry.Scale);
	}
	return SparkLayer;
}

void USkylineScreenWidget::PlayClimbSound(const FGameplayTag& Tag, float VolumeScale, float PitchScale)
{
	UGameInstance* GI = GetGameInstance();
	USoundManagerSubsystem* SoundMgr = GI ? GI->GetSubsystem<USoundManagerSubsystem>() : nullptr;
	if (!SoundMgr) return;
	bool bFound = false;
	const FUISoundTable SoundData = SoundMgr->GetUISoundData(Tag, bFound);
	USoundBase* Sound = (bFound && !SoundData.Sound.IsNull()) ? SoundData.Sound.Get() : nullptr;
	if (!Sound && bFound && !SoundData.Sound.IsNull()) Sound = SoundData.Sound.LoadSynchronous();
	if (!Sound)
	{
		UE_LOG(LogTemp, Warning, TEXT("[SkylineJuice] UI 사운드 행 없음: %s"), *Tag.ToString());
		return;
	}
	const float Volume = SoundMgr->GetFinalVolume(ESoundCategory::UI, SoundData.VolumeMultiplier) * VolumeScale;
	if (Volume <= 0.f) return;
	// 피치 상한은 DT 배율까지 곱한 최종 값에 건다(DT 행 자체가 더 높으면 그 값은 존중)
	float Pitch = SoundData.PitchMultiplier * PitchScale;
	if (PitchScale > 1.f) Pitch = FMath::Min(Pitch, FMath::Max(ClearPitchMax, SoundData.PitchMultiplier));
	// 컴포넌트를 들고 있어야 건너뛰기 때 바로 끌 수 있다(PlaySound2D 는 손잡이가 없다)
	if (UAudioComponent* Component = UGameplayStatics::SpawnSound2D(this, Sound, Volume, Pitch, 0.f, nullptr, false, true))
	{
		ClimbSounds.Add(Component);
	}
	++ClimbSoundsPlayed;
}

void USkylineScreenWidget::StopClimbSounds()
{
	for (const TWeakObjectPtr<UAudioComponent>& Sound : ClimbSounds)
	{
		if (UAudioComponent* Component = Sound.Get()) Component->Stop();
	}
	ClimbSounds.Reset();
}

void USkylineScreenWidget::ShowResult()
{
	const USideContentSubsystem* Side = GetSide();
	const FSkylineResultView View = FSkylineResultView::Build(RunResult, ResultBestBefore, Side ? Side->GetSkylineMaxFloor() : 0);

	const FText Climbed = FText::Format(NSLOCTEXT("Skyline", "ResultClimbedFloors", "{0}개 층 돌파"), FText::AsNumber(View.ClimbedFloors));
	const bool bNewRecord = View.Band == ESkylineResultBand::NewRecord;
	if (ResultBandSwitcher) ResultBandSwitcher->SetActiveWidgetIndex(bNewRecord ? 0 : 1);
	if (ResultRecordCountText) ResultRecordCountText->SetText(FText::AsNumber(View.ClimbedFloors));
	RecordRibbonElapsed = bNewRecord ? 0.f : -1.f;
	if (ResultRecordRibbon && !bNewRecord) ResultRecordRibbon->SetRenderTranslation(FVector2D::ZeroVector);
	if (ResultBandGrayText)
	{
		ResultBandGrayText->SetText(View.Band == ESkylineResultBand::NoClimb
			? NSLOCTEXT("Skyline", "ResultNoClimb", "이번에는 오르지 못했습니다 · 입장권은 그대로입니다")
			: Climbed);
	}

	if (ResultFromGroup) ResultFromGroup->SetVisibility(View.Band == ESkylineResultBand::NoClimb ? ESlateVisibility::Collapsed : ESlateVisibility::HitTestInvisible);
	if (ResultFromText) ResultFromText->SetText(FText::Format(NSLOCTEXT("Skyline", "ResultFromFloor", "{0}F"), FText::AsNumber(View.FromFloor)));
	if (ResultToText) ResultToText->SetText(FText::AsNumber(View.ReachedFloor));

	if (ResultStopSwitcher) ResultStopSwitcher->SetActiveWidgetIndex(View.bSummit ? 1 : 0);
	if (View.bSummit)
	{
		if (ResultSummitText) ResultSummitText->SetText(FText::Format(NSLOCTEXT("Skyline", "ResultSummit", "전체 {0}층을 모두 돌파했습니다"), FText::AsNumber(View.MaxFloor)));
	}
	else
	{
		if (ResultStopLabelText)
		{
			ResultStopLabelText->SetText(View.bStopBoss
				? FText::Format(NSLOCTEXT("Skyline", "ResultStopBoss", "멈춘 층 · {0}F 랜드마크"), FText::AsNumber(View.StopFloor))
				: FText::Format(NSLOCTEXT("Skyline", "ResultStop", "멈춘 층 · {0}F"), FText::AsNumber(View.StopFloor)));
		}
		if (ResultStopReqText) ResultStopReqText->SetText(FSkylineLobbyView::MakeRequirementText(View.StopRequirement, View.StopPower));
		if (ResultPowerLabelText) ResultPowerLabelText->SetText(FText::Format(NSLOCTEXT("Skyline", "ResultPowerShort", "팀 파워 {0} · 부족"), FSkylineLobbyView::MakePowerText(View.StopPower)));
		if (ResultShortText) ResultShortText->SetText(FText::Format(NSLOCTEXT("Skyline", "ResultShortfall", "-{0}"), FSkylineLobbyView::MakeShortfallText(View.Shortfall)));
	}

	FillResultRewards(View);

	ShowScene(EScene::Result);
	ResultEnterAlpha = 0.f;
	UpdateResultEnter(0.f);
	UpdateRecordRibbon(0.f);
}

void USkylineScreenWidget::FillResultRewards(const FSkylineResultView& View)
{
	const bool bHasRewards = View.Rewards.Num() > 0;
	if (ResultNoRewardText) ResultNoRewardText->SetVisibility(bHasRewards ? ESlateVisibility::Collapsed : ESlateVisibility::HitTestInvisible);
	if (!ResultRewardBox) return;
	ResultRewardBox->SetVisibility(bHasRewards ? ESlateVisibility::SelfHitTestInvisible : ESlateVisibility::Collapsed);

	UGameInstance* GI = GetGameInstance();
	UTableManagerSubsystem* TableMgr = GI ? GI->GetSubsystem<UTableManagerSubsystem>() : nullptr;
	const TSubclassOf<UUserWidget> TileClass = TableMgr ? TableMgr->GetWidgetClass(EWidgetType::SkylineRewardTile) : nullptr;
	if (!TileClass)
	{
		UE_LOG(LogTemp, Warning, TEXT("[SkylineScreen] SkylineRewardTile 위젯 클래스 미등록 (DT_WidgetClass 확인)"));
		return;
	}
	while (RewardTiles.Num() < View.Rewards.Num())
	{
		UTrainingRewardChipWidget* Tile = CreateWidget<UTrainingRewardChipWidget>(this, TileClass);
		if (!Tile) break;
		ResultRewardBox->AddChildToWrapBox(Tile);
		RewardTiles.Add(Tile);
	}
	for (int32 Index = 0; Index < RewardTiles.Num(); ++Index)
	{
		UTrainingRewardChipWidget* Tile = RewardTiles[Index];
		if (!Tile) continue;
		const bool bUsed = View.Rewards.IsValidIndex(Index);
		Tile->SetVisibility(bUsed ? ESlateVisibility::HitTestInvisible : ESlateVisibility::Collapsed);
		if (bUsed)
		{
			Tile->ConfigureEntry(View.Rewards[Index]);
			// 최고 등급 보상만 위쪽 가는 금색 선(면은 칠하지 않는다)
			Tile->SetGradeAccent(View.Rewards[Index].ItemType == EItemType::BuildingTraitTicketMythic);
		}
	}
}

void USkylineScreenWidget::UpdateResultEnter(float DeltaSeconds)
{
	if (!ResultCard) return;
	// 아래에서 짧게 올라오며 0.94 → 1.0(1.0 을 넘지 않는다)
	ResultEnterAlpha = FMath::Min(ResultEnterAlpha + DeltaSeconds / FMath::Max(ResultEnterSeconds, KINDA_SMALL_NUMBER), 1.f);
	const float Eased = SkylineEaseOut(ResultEnterAlpha);
	FWidgetTransform Enter;
	Enter.Translation = FVector2D(0.f, ResultEnterOffset * (1.f - Eased));
	Enter.Scale = FVector2D(0.94f + 0.06f * Eased);
	ResultCard->SetRenderTransform(Enter);
}

void USkylineScreenWidget::UpdateRecordRibbon(float DeltaSeconds)
{
	if (!ResultRecordRibbon || RecordRibbonElapsed < 0.f) return;
	// 판 등장(ResultEnterSeconds)이 끝날 때까지 화면 밖에서 기다린다 — 두 움직임이 겹치면 리본이 판과 함께 흔들려 보인다
	RecordRibbonElapsed += DeltaSeconds;
	const float Alpha = FMath::Clamp((RecordRibbonElapsed - ResultEnterSeconds) / FMath::Max(RecordRibbonSeconds, KINDA_SMALL_NUMBER), 0.f, 1.f);
	ResultRecordRibbon->SetRenderTranslation(FVector2D(-RecordRibbonOffset * (1.f - SkylineEaseOut(Alpha)), 0.f));
	if (Alpha >= 1.f) RecordRibbonElapsed = -1.f;
}

void USkylineScreenWidget::HandleAppBackground()
{
	SkipPlayback();
}

#if !UE_BUILD_SHIPPING
void USkylineScreenWidget::PreviewBeatForCapture(const FSkylineRunResult& Result, int32 BeatIndex, bool bResolve)
{
	RunResult = Result;
	BeginPlayback(/*bAutoRun*/ false);
	const int32 Target = FMath::Clamp(BeatIndex, 0, FMath::Max(RunResult.Floors.Num() - 1, 0));
	for (int32 Index = Playback.Advance(); Index != INDEX_NONE; Index = Playback.Advance())
	{
		PresentBeat(Index, true);
		if (Index < Target || bResolve) ResolveBeat(Index, true);
		if (Index >= Target) break;
	}
}

void USkylineScreenWidget::PreviewResultForCapture(const FSkylineRunResult& Result, int32 BestBefore)
{
	bPlaybackActive = false;
	ClimbPhase = EClimbPhase::Idle;
	RunResult = Result;
	ResultBestBefore = BestBefore;
	if (ASkylineGameMode* GameMode = GetSkylineGameMode())
	{
		GameMode->BeginClimbPresentation(RunResult.TowerKey, RunResult.FromFloor);
		GameMode->ShowClimbResult(RunResult.ReachedFloor);
	}
	ShowResult();
	ResultEnterAlpha = 1.f;
	UpdateResultEnter(0.f);
	RecordRibbonElapsed = -1.f;
	if (ResultRecordRibbon) ResultRecordRibbon->SetRenderTranslation(FVector2D::ZeroVector);
}
#endif
