// Fill out your copyright notice in the Description page of Project Settings.

#include "UI/Panel/WorkstationInfoWidget.h"
#include "UI/Element/Common/PanelHeaderWidget.h"
#include "Manager/PanelIntroSubsystem.h"
#include "TimerManager.h"
#include "UI/Panel/OfficeMainWidget.h"
#include "UI/Panel/EmployeeWindowWidget.h"
#include "UI/Panel/OfficeEmployeePanelWidget.h"
#include "Manager/MissionManagerSubsystem.h"
#include "Office/WorkstationActorBase.h"
#include "Office/WorkstationTypes.h"
#include "Office/OfficeManager.h"
#include "Manager/EmployeeManager.h"
#include "Manager/TableManagerSubsystem.h"
#include "Manager/UIManagerSubsystem.h"
#include "Table/WorkstationCardTable.h"
#include "Table/WorkstationTable.h"
#include "Table/VFXTable.h"
#include "Data/EmployeeTypes.h"
#include "Data/EmployeeStatsData.h"
#include "Data/EntityCardData.h"
#include "Enum/ProductionDiscipline.h"
#include "Components/Border.h"
#include "Components/HorizontalBox.h"
#include "Components/HorizontalBoxSlot.h"
#include "Components/PanelWidget.h"
#include "UI/UIBase.h"
#include "UI/Panel/OfficeRecruitmentModalWidget.h"
#include "UI/Element/Buttons/CloseButtonWidget.h"
#include "UI/Element/Buttons/ButtonWidget.h"
#include "UI/Element/Building/UpgradeSlot.h"
#include "UI/Element/Common/BulkModeSelectorWidget.h"
#include "UI/Element/Buttons/CostActionButtonWidget.h"
#include "UI/Panel/WorkstationPromotionWidget.h"
#include "Manager/ResourceItemManager.h"
#include "Manager/SoundManagerSubsystem.h"
#include "UI/UISoundTags.h"
#include "NiagaraFunctionLibrary.h"
#include "NiagaraSystem.h"
#include "UI/Element/Employee/EmployeeRosterCardWidget.h"
#include "Player/OfficeCameraPawn.h"
#include "Player/MainMapPlayerController.h"
#include "GameMode/OfficeGameMode.h"
#include "Entity/Officeworker/Officeworker.h"
#include "Enum/WidgetType.h"
#include "Core/CGGameInstance.h"
#include "CommonTextBlock.h"
#include "Components/Image.h"
#include "Components/Button.h"
#include "Components/ListView.h"
#include "Kismet/GameplayStatics.h"

namespace
{
	void SetGradeCompositionImage(UImage* Image, const TSoftObjectPtr<UTexture2D>& ImageAsset)
	{
		if (!Image) return;
		UTexture2D* Texture = ImageAsset.LoadSynchronous();
		Image->SetBrushFromTexture(Texture, false);
		Image->SetVisibility(Texture ? ESlateVisibility::SelfHitTestInvisible : ESlateVisibility::Collapsed);
		if (!Texture && !ImageAsset.IsNull())
		{
			UE_LOG(LogTemp, Warning, TEXT("[WorkstationInfo] Missing grade composition image: %s"),
				*ImageAsset.ToSoftObjectPath().ToString());
		}
	}

	FText BuildPromotionResultLine(const FComputerSetupLevelData& OldRow, const FComputerSetupLevelData& NewRow)
	{
		const FWorkstationEquipDelta Delta = BuildWorkstationEquipDelta(OldRow, &NewRow);
		if (Delta.ItemName.IsEmpty()) return Delta.Detail;
		if (Delta.Kind == EWorkstationEquipDeltaKind::Replaced)
		{
			return FText::Format(NSLOCTEXT("WorkstationInfo", "PromotionReplace", "{0}|hpp(으로,로) 교체"), Delta.ItemName);
		}
		const FText Added = FText::Format(NSLOCTEXT("WorkstationInfo", "PromotionResultAdded", "{0} 추가"), Delta.ItemName);
		return Delta.RemovedItemNames.IsEmpty()
			? Added
			: FText::Format(NSLOCTEXT("WorkstationInfo", "PromotionAddedRemoved", "{0} · {1} 제거"), Added, Delta.RemovedItemNames);
	}

	void ApplyGradeChevronTints(UPanelWidget* ChevronRow, const TArray<FLinearColor>& AuthoredTints, bool bFlat)
	{
		if (!ChevronRow) return;
		// 성능이 같은 외형 변경은 「오른다」는 초록을 빼고 회색 계단으로만 잇는다
		static const FColor FlatTints[] = { FColor(0x5D, 0x66, 0x74), FColor(0x7C, 0x85, 0x93), FColor(0xB9, 0xC1, 0xCC) };
		for (int32 Index = 0; Index < ChevronRow->GetChildrenCount(); ++Index)
		{
			UImage* Chevron = Cast<UImage>(ChevronRow->GetChildAt(Index));
			if (!Chevron) continue;
			if (bFlat && Index < UE_ARRAY_COUNT(FlatTints)) Chevron->SetColorAndOpacity(FLinearColor(FlatTints[Index]));
			else if (AuthoredTints.IsValidIndex(Index)) Chevron->SetColorAndOpacity(AuthoredTints[Index]);
		}
	}

	void ShowGradeCardPart(UWidget* Target, bool bShow)
	{
		if (Target) Target->SetVisibility(bShow ? ESlateVisibility::SelfHitTestInvisible : ESlateVisibility::Collapsed);
	}

	void SetGradeCardLine(UCommonTextBlock* Line, const FText& Value)
	{
		if (!Line) return;
		Line->SetText(Value);
		ShowGradeCardPart(Line, !Value.IsEmpty());
	}
}

void UWorkstationInfoWidget::NativeConstruct()
{
	Super::NativeConstruct();
	if (RelocateButton) RelocateButton->OnClicked().AddUObject(this, &ThisClass::OnRelocateClicked);

	if (UGameInstance* GI = GetGameInstance())
	{
		EmployeeManager = GI->GetSubsystem<UEmployeeManager>();
	}

	CapturePromotionInks();
	// 등급 강화는 세 항목을 Lv.1 로 되돌리므로 반복할 수 없다 ― 다른 강화와 같은 손맛으로 누르는 순간 실행만 맞춘다
	if (PromoteButton) PromoteButton->OnPressed().AddUObject(this, &ThisClass::OnDeskUpgradeClicked);
	for (const EWorkstationUpgradeType Type : {EWorkstationUpgradeType::Processing, EWorkstationUpgradeType::Tools,
		EWorkstationUpgradeType::Environment})
	{
		UUpgradeSlot* UpgradeSlot = GetComponentSlot(Type);
		if (UCostActionButtonWidget* Button = UpgradeSlot ? UpgradeSlot->GetUpgradeButton() : nullptr)
		{
			Button->OnPressed().AddUObject(this, &ThisClass::HandleComponentPressed, Type);
			Button->OnReleased().AddUObject(this, &ThisClass::StopComponentHold);
		}
	}
	if (BulkModeSelector)
	{
		BulkModeSelector->SetMaxModeEnabled(true);
		BulkModeSelector->OnModeChanged.AddUObject(this, &UWorkstationInfoWidget::HandleBulkModeChanged);
	}

	if (EmployeeWindowButton)
	{
		EmployeeWindowButton->OnClicked().AddUObject(this, &UWorkstationInfoWidget::OnEmployeeWindowClicked);
	}

	if (BenchListView)
	{
		BenchListView->SetSelectionMode(ESelectionMode::None);   // 탭=즉시 착석, 선택 상태 없음
		BenchListView->OnEntryWidgetGenerated().AddUObject(this, &UWorkstationInfoWidget::OnBenchEntryGenerated);
	}

	if (UnseatButton)
	{
		UnseatButton->OnClicked().AddUObject(this, &UWorkstationInfoWidget::OnUnseatClicked);
	}

	if (RecruitButton)
	{
		RecruitButton->OnClicked().AddUObject(this, &UWorkstationInfoWidget::OnRecruitClicked);
	}

	if (UCloseButtonWidget* PanelCloseButton = PanelHeader ? PanelHeader->GetCloseButton() : nullptr)
	{
		PanelCloseButton->OnCloseClicked.AddDynamic(this, &UWorkstationInfoWidget::OnCloseDelegate);
	}

	if (BackgroundBtn)
	{
		BackgroundBtn->OnClicked.AddDynamic(this, &UWorkstationInfoWidget::OnBackgroundClicked);
	}

	if (EmployeeManager)
	{
		EmployeeManager->OnEmployeeStatsChanged.AddUObject(this, &UWorkstationInfoWidget::HandleEmployeeStatsChanged);
		EmployeeManager->OnEmployeeRosterChanged.AddUObject(this, &UWorkstationInfoWidget::HandleRosterChanged);
	}
}

void UWorkstationInfoWidget::NativeDestruct()
{
	if (RelocateButton) RelocateButton->OnClicked().RemoveAll(this);
	StopComponentHold();
	if (PromoteButton) PromoteButton->OnPressed().RemoveAll(this);
	for (UUpgradeSlot* UpgradeSlot : {ProcessingUpgradeSlot, ToolsUpgradeSlot, EnvironmentUpgradeSlot})
	{
		if (UpgradeSlot && UpgradeSlot->GetUpgradeButton())
		{
			UpgradeSlot->GetUpgradeButton()->OnPressed().RemoveAll(this);
			UpgradeSlot->GetUpgradeButton()->OnReleased().RemoveAll(this);
		}
	}
	if (BulkModeSelector)
	{
		BulkModeSelector->OnModeChanged.RemoveAll(this);
	}

	if (EmployeeWindowButton)
	{
		EmployeeWindowButton->OnClicked().RemoveAll(this);
	}

	if (BenchListView)
	{
		BenchListView->OnEntryWidgetGenerated().RemoveAll(this);
	}

	if (UnseatButton)
	{
		UnseatButton->OnClicked().RemoveAll(this);
	}

	if (RecruitButton)
	{
		RecruitButton->OnClicked().RemoveAll(this);
	}

	if (UCloseButtonWidget* PanelCloseButton = PanelHeader ? PanelHeader->GetCloseButton() : nullptr)
	{
		PanelCloseButton->OnCloseClicked.RemoveDynamic(this, &UWorkstationInfoWidget::OnCloseDelegate);
	}

	if (BackgroundBtn)
	{
		BackgroundBtn->OnClicked.RemoveDynamic(this, &UWorkstationInfoWidget::OnBackgroundClicked);
	}

	if (EmployeeManager)
	{
		EmployeeManager->OnEmployeeStatsChanged.RemoveAll(this);
		EmployeeManager->OnEmployeeRosterChanged.RemoveAll(this);
	}

	Super::NativeDestruct();
}

void UWorkstationInfoWidget::NativeOnActivated()
{
	Super::NativeOnActivated();
	if (UGameInstance* GI = GetGameInstance())
	{
		if (UResourceItemManager* ResourceMgr = GI->GetSubsystem<UResourceItemManager>())
		{
			ResourceMgr->OnResourceChanged.AddUObject(this, &UWorkstationInfoWidget::HandleResourceChanged);
		}
		// 미션 가이드가 짚을 책상 패널 등록 — 위에 쌓인 창이 닫혀 재활성될 때도 다시 등록해야 해서 NativeOnDeactivated 해제와 짝
		if (UMissionManagerSubsystem* MissionMgr = GI->GetSubsystem<UMissionManagerSubsystem>())
		{
			MissionMgr->NotifyWorkstationPanelOpened(this);
		}
		// 가운데 창은 다른 스택이라 도크를 비활성화하지 않는다 ― 그 창이 닫히며 돌린 Normal 모드를 도크가 다시 UI 모드로 잡는다
		const UUIManagerSubsystem* UIManager = GI->GetSubsystem<UUIManagerSubsystem>();
		if (UUIBase* UIBase = UIManager ? UIManager->GetUIBase() : nullptr)
		{
			UIBase->OnPromptCountChanged.AddUObject(this, &UWorkstationInfoWidget::HandlePromptCountChanged);
			PromptCountSource = UIBase;
		}
	}

	// 최초 진입 코치마크 — SetWorkstationData 가 활성화 뒤에 오므로 여유를 두고 시작한다
	if (GetWorld())
	{
		GetWorld()->GetTimerManager().SetTimer(
			PanelIntroTimer, this, &UWorkstationInfoWidget::TryPlayPanelIntro, 0.5f, false);
	}

	// 위에 쌓인 패널이 닫혀 재활성될 때 점유/책상 상태 갱신.
	// 첫 오픈 땐 CurrentWorkstation 이 아직 null(SetWorkstationData 가 뒤) 이라 UpdateUI 는 early-return.
	UpdateUI();
}

void UWorkstationInfoWidget::TryPlayPanelIntro()
{
	// 타이머 대기 중 창이 닫혔을 수 있다
	if (!IsActivated())
	{
		return;
	}
	UPanelIntroSubsystem* IntroMgr = GetGameInstance()
		? GetGameInstance()->GetSubsystem<UPanelIntroSubsystem>() : nullptr;
	if (!IntroMgr)
	{
		return;
	}
	// 함수 지역 static 이라 유니티 빌드 셰도잉이 없다
	static const FName IntroKey(TEXT("WorkstationInfo"));
	PanelIntroOverlay = IntroMgr->PlayIntro(this, IntroKey, /*bIgnoreSeen=*/false);
	if (UPanelIntroOverlayWidget* Overlay = PanelIntroOverlay.Get())
	{
		Overlay->OnIntroFinished.AddUObject(this, &UWorkstationInfoWidget::HandlePanelIntroFinished);
	}
}

void UWorkstationInfoWidget::HandlePanelIntroFinished()
{
	PanelIntroOverlay.Reset();
}

void UWorkstationInfoWidget::HandlePromptCountChanged(int32 PromptCount)
{
	if (PromptCount > 0 || !IsActivated() || !GetWorld())
	{
		return;
	}
	// 닫히는 창의 비활성화(Normal 복원)가 스택 표시 변경 앞뒤 어느 쪽에서 돌지 정해져 있지 않다 ― 다음 틱에 판정한다
	InputModeRestoreTimer = GetWorld()->GetTimerManager().SetTimerForNextTick(this, &UWorkstationInfoWidget::RestoreDockInputMode);
}

void UWorkstationInfoWidget::RestoreDockInputMode()
{
	if (!IsActivated() || IsCloseRequested())
	{
		return;
	}
	UCGGameInstance* GameInstance = Cast<UCGGameInstance>(GetGameInstance());
	AMainMapPlayerController* PC = GameInstance ? Cast<AMainMapPlayerController>(GameInstance->GetCurrentPlayerController()) : nullptr;
	// Normal 일 때만 ― 재배치 같은 다른 모드는 덮지 않는다
	if (PC && PC->GetCurrentInputMode() == EInputMode::Normal)
	{
		PC->GoToUIMode();
	}
}

void UWorkstationInfoWidget::NativeOnDeactivated()
{
	StopComponentHold();
	if (UUIBase* UIBase = PromptCountSource.Get())
	{
		UIBase->OnPromptCountChanged.RemoveAll(this);
	}
	PromptCountSource.Reset();
	if (GetWorld())
	{
		GetWorld()->GetTimerManager().ClearTimer(InputModeRestoreTimer);
	}
	if (UMissionManagerSubsystem* MissionMgr = GetGameInstance()
		? GetGameInstance()->GetSubsystem<UMissionManagerSubsystem>() : nullptr)
	{
		MissionMgr->NotifyWorkstationPanelClosed(this);
	}
	if (UGameInstance* GI = GetGameInstance())
	{
		if (UResourceItemManager* ResourceMgr = GI->GetSubsystem<UResourceItemManager>())
		{
			ResourceMgr->OnResourceChanged.RemoveAll(this);
		}
	}
	// 패널 닫힐 때 점유 직원 오버레이도 해제
	SetOccupantHighlight(false);

	if (CurrentWorkstation)
	{
		CurrentWorkstation->SetHighlight(false);
	}

	if (UCGGameInstance* GameInstance = Cast<UCGGameInstance>(GetGameInstance()))
	{
		AMainMapPlayerController* PC = Cast<AMainMapPlayerController>(GameInstance->GetCurrentPlayerController());
		if (PC && PC->GetCurrentInputMode() == EInputMode::UI)
		{
			PC->GoToNormalMode();
		}
	}

	Super::NativeOnDeactivated();

	// 인트로는 뷰포트 오버레이라 스택이 안 거둬간다 — RemoveFromParent → NativeDestruct 가 복구 신호를 쏜다
	if (GetWorld())
	{
		GetWorld()->GetTimerManager().ClearTimer(PanelIntroTimer);
	}
	if (UPanelIntroOverlayWidget* Intro = PanelIntroOverlay.Get())
	{
		Intro->RemoveFromParent();
	}
	PanelIntroOverlay.Reset();
	if (bPendingPlacementEdit)
	{
		bPendingPlacementEdit = false;
		if (IsValid(CurrentWorkstation))
			if (UUIManagerSubsystem* UIManager = GetGameInstance()->GetSubsystem<UUIManagerSubsystem>())
				if (UOfficeMainWidget* Main = UIManager->GetOfficeMain()) Main->RequestPlacementEdit(CurrentWorkstation);
	}
}

void UWorkstationInfoWidget::OnRelocateClicked()
{
	if (IsCloseRequested() || !IsValid(CurrentWorkstation)) return;
	bPendingPlacementEdit = true;
	CloseWithAnimation();
}

void UWorkstationInfoWidget::SetWorkstationData(AWorkstationActorBase* Workstation)
{
	CurrentWorkstation = Workstation;

	if (CurrentWorkstation)
	{
		CurrentWorkstation->SetHighlight(true);
		FocusCameraOnDesk();
	}

	UpdateUI();
}

void UWorkstationInfoWidget::SetEmployeeData(int32 EmployeeID)
{
	CurrentEmployeeID = EmployeeID;
	UpdateUI();
}

void UWorkstationInfoWidget::FocusCameraOnDesk()
{
	if (!CurrentWorkstation)
	{
		return;
	}

	if (AOfficeCameraPawn* CameraPawn = Cast<AOfficeCameraPawn>(UGameplayStatics::GetPlayerPawn(GetWorld(), 0)))
	{
		CameraPawn->FocusOnLocation(CurrentWorkstation->GetActorLocation(), 600.f);
	}
}

void UWorkstationInfoWidget::SetOccupantHighlight(bool bHighlighted)
{
	if (CurrentEmployeeID < 0)
	{
		return;
	}

	if (AOfficeGameMode* OfficeGM = Cast<AOfficeGameMode>(GetWorld()->GetAuthGameMode()))
	{
		if (AOfficeworker* Worker = OfficeGM->FindEmployeeActorByID(CurrentEmployeeID))
		{
			Worker->SetSelected(bHighlighted);
		}
	}
}

void UWorkstationInfoWidget::SyncOccupancyFromWorkstation()
{
	if (!CurrentWorkstation)
	{
		return;
	}

	const int32 ChairCount = CurrentWorkstation->GetChairCount();

	// 칩 직원이 이 책상을 떠났으면 해제 (직원창 [자리 비우기]/해고 반영)
	if (CurrentEmployeeID >= 0)
	{
		bool bStillSeated = false;
		for (int32 SeatIdx = 0; SeatIdx < ChairCount; ++SeatIdx)
		{
			if (CurrentWorkstation->GetAssignedEmployeeID(SeatIdx) == CurrentEmployeeID)
			{
				bStillSeated = true;
				break;
			}
		}
		if (!bStillSeated)
		{
			SetOccupantHighlight(false);
			CurrentEmployeeID = -1;
		}
	}

	// 빈 칩 상태에서 자동 착석이 채웠으면 첫 점유자 채택
	if (CurrentEmployeeID < 0)
	{
		for (int32 SeatIdx = 0; SeatIdx < ChairCount; ++SeatIdx)
		{
			const int32 OccupantID = CurrentWorkstation->GetAssignedEmployeeID(SeatIdx);
			if (OccupantID >= 0)
			{
				CurrentEmployeeID = OccupantID;
				break;
			}
		}
	}
}

void UWorkstationInfoWidget::UpdateUI()
{
	if (!CurrentWorkstation)
	{
		return;
	}

	SyncOccupancyFromWorkstation();
	UpdateDeskSection();
	UpdateComponentSection();
	UpdateWorkerCard();
	UpdateBenchSection();
}

void UWorkstationInfoWidget::UpdateDeskSection()
{
	if (!CurrentWorkstation)
	{
		return;
	}

	// DT_WorkstationCard.DisplayName은 선택한 책상 이름이다. 비교 그림은 등급 장비 구성이다.
	FText DeskTitle;
	if (UTableManagerSubsystem* TableMgr = GetGameInstance() ? GetGameInstance()->GetSubsystem<UTableManagerSubsystem>() : nullptr)
	{
		bool bCardOK = false;
		const FWorkstationCardTable Card = TableMgr->GetWorkstationCardInfo(CurrentWorkstation->WorkstationTypeID, bCardOK);
		if (bCardOK) DeskTitle = Card.DisplayName;
	}

	const int32 SetupLevelAsInt = GetComputerSetupLevelNumber(CurrentWorkstation->GetCurrentSetupLevel());

	// 스택이 패널 인스턴스를 재사용하므로 이름이 없을 때도 덮는다 — 안 그러면 직전 책상 이름이 남는다
	if (PanelHeader)
	{
		PanelHeader->SetTitle(DeskTitle.IsEmpty()
			? NSLOCTEXT("WorkstationInfo", "DeskTitleFallback", "책상")
			: DeskTitle);
	}

	FComputerSetupLevelData CurrentLevelData;
	const bool bHasCurrent = CurrentWorkstation->GetCurrentSetupLevelData(CurrentLevelData);
	const bool bMax = CurrentWorkstation->IsMaxLevel();
	FComputerSetupLevelData TargetLevelData;
	const bool bHasTarget = bMax
		? CurrentWorkstation->GetMaxVariantData(TargetLevelData)
		: CurrentWorkstation->GetNextSetupLevelData(TargetLevelData);
	if (!bHasCurrent || (!bMax && !bHasTarget))
	{
		UE_LOG(LogTemp, Warning, TEXT("[WorkstationInfo] Missing setup row for current or next grade"));
		ShowGradeCardPart(DeskCompareCard, false);
		SetGradeCompositionImage(CurrentEquipImage, {});
		SetGradeCompositionImage(NextEquipImage, {});
		return;
	}

	CapturePromotionInks();
	ShowGradeCardPart(DeskCompareCard, true);
	ShowGradeCardPart(NextCompareColumn, bHasTarget);
	ShowGradeCardPart(CompareChevronRow, bHasTarget);
	if (PromoteButton) PromoteButton->SetVisibility(bHasTarget ? ESlateVisibility::Visible : ESlateVisibility::Collapsed);
	ApplyGradeChevronTints(CompareChevronRow, ChevronTints, bMax);
	if (CurrentGradeText) CurrentGradeText->SetText(FText::Format(
		NSLOCTEXT("WorkstationInfo", "CurrentGrade", "등급 {0}"), SetupLevelAsInt));
	SetGradeCompositionImage(CurrentEquipImage, CurrentLevelData.PromotionImage);
	if (PromotionRewardText) PromotionRewardText->SetColorAndOpacity(bMax || !bHasTarget ? RewardPlainInk : RewardGainInk);

	if (!bHasTarget)
	{
		SetGradeCompositionImage(NextEquipImage, {});
		SetGradeCardLine(PromotionRewardText, NSLOCTEXT("WorkstationInfo", "FinalGrade", "최대 등급"));
		SetGradeCardLine(PromotionRewardSubText, FText::GetEmpty());
		ShowGradeCardPart(PromotionSpeedRow, false);
		SetGradeCardLine(RetainedEffectText, NSLOCTEXT("WorkstationInfo", "PromotionRetained", "누적 효과는 유지"));
		SetGradeCardLine(PromotionConditionText, FText::GetEmpty());
		return;
	}

	const int32 TargetGradeNumber = GetComputerSetupLevelNumber(TargetLevelData.Level);
	if (NextGradeText) NextGradeText->SetText(bMax
		? NSLOCTEXT("WorkstationInfo", "VariantComposition", "동급 외형")
		: FText::Format(NSLOCTEXT("WorkstationInfo", "NextGrade", "등급 {0}"), TargetGradeNumber));
	SetGradeCompositionImage(NextEquipImage, TargetLevelData.PromotionImage);

	if (bMax)
	{
		SetGradeCardLine(PromotionRewardText, NSLOCTEXT("WorkstationInfo", "VariantReward", "외형만 변경"));
		SetGradeCardLine(PromotionRewardSubText, BuildWorkstationMonitorSummary(TargetLevelData));
		ShowGradeCardPart(PromotionSpeedRow, false);
		SetGradeCardLine(RetainedEffectText, NSLOCTEXT("WorkstationInfo", "VariantRetained", "성능 그대로"));
	}
	else
	{
		// 장비 구성 전체는 그림이 보여 주므로 글은 새로 생기는 품목만 말하고, 빠지거나 밀려나는 품목은 아랫줄에 둔다
		const FWorkstationEquipDelta Delta = BuildWorkstationEquipDelta(CurrentLevelData, &TargetLevelData);
		const bool bHasAdded = !Delta.ItemName.IsEmpty();
		SetGradeCardLine(PromotionRewardText, bHasAdded
			? FText::Format(NSLOCTEXT("WorkstationInfo", "PromotionAdded", "+ {0}"), Delta.ItemName)
			: Delta.Detail);
		if (PromotionRewardText && !bHasAdded) PromotionRewardText->SetColorAndOpacity(RewardPlainInk);
		FText RemovedLine;
		if (bHasAdded && !Delta.RemovedItemNames.IsEmpty())
		{
			RemovedLine = Delta.Kind == EWorkstationEquipDeltaKind::Replaced
				? FText::Format(NSLOCTEXT("WorkstationInfo", "PromotionReplaces", "{0} 대신"), Delta.RemovedItemNames)
				: FText::Format(NSLOCTEXT("WorkstationInfo", "PromotionRemoved", "{0} 빠짐"), Delta.RemovedItemNames);
		}
		SetGradeCardLine(PromotionRewardSubText, RemovedLine);
		const float SpeedDeltaPercentPoints = FMath::Max(0.f,
			(TargetLevelData.WorkSpeedBonusRate - CurrentLevelData.WorkSpeedBonusRate) * 100.f);
		ShowGradeCardPart(PromotionSpeedRow, true);
		if (PromotionSpeedText) PromotionSpeedText->SetText(FText::Format(
			NSLOCTEXT("WorkstationInfo", "PromotionSpeed", "+{0}%p"), FText::AsNumber(SpeedDeltaPercentPoints)));
		SetGradeCardLine(RetainedEffectText, NSLOCTEXT("WorkstationInfo", "PromotionRetained", "누적 효과는 유지"));
	}

	const bool bReady = bMax || CurrentWorkstation->CanPromoteSetup();
	SetGradeCardLine(PromotionConditionText, bMax
		? NSLOCTEXT("WorkstationInfo", "VariantCondition", "최대 등급 외형을 무료로 변경할 수 있습니다.")
		: bReady
			? NSLOCTEXT("WorkstationInfo", "PromotionReady", "강화 조건 완료")
			: NSLOCTEXT("WorkstationInfo", "PromotionCondition", "세 항목 모두 최대 레벨 필요"));
	if (PromotionConditionText) PromotionConditionText->SetColorAndOpacity(!bMax && bReady ? RewardGainInk : ConditionInk);
	if (PromoteButton)
	{
		PromoteButton->SetMaxLevelState(false);
		PromoteButton->SetCost(0, EResourceType::Money, false);
		PromoteButton->SetCostVisible(true);
		PromoteButton->SetCostLabel(NSLOCTEXT("WorkstationInfo", "FreeCostLabel", "무료"));
		PromoteButton->SetButtonText(bMax
			? NSLOCTEXT("WorkstationInfo", "SwapAppearance", "변경")
			: NSLOCTEXT("WorkstationInfo", "PromoteDesk", "강화"));
		PromoteButton->SetLockedState(!bReady);
	}
}

void UWorkstationInfoWidget::CapturePromotionInks()
{
	if (bPromotionInksCaptured) return;
	bPromotionInksCaptured = true;
	if (PromotionRewardText) RewardGainInk = PromotionRewardText->GetColorAndOpacity();
	if (NextGradeText) RewardPlainInk = NextGradeText->GetColorAndOpacity();
	if (PromotionConditionText) ConditionInk = PromotionConditionText->GetColorAndOpacity();
	if (CompareChevronRow)
	{
		for (int32 Index = 0; Index < CompareChevronRow->GetChildrenCount(); ++Index)
		{
			const UImage* Chevron = Cast<UImage>(CompareChevronRow->GetChildAt(Index));
			ChevronTints.Add(Chevron ? Chevron->GetColorAndOpacity() : FLinearColor::White);
		}
	}
}

void UWorkstationInfoWidget::UpdateComponentSection()
{
	UpdateComponentSlot(ProcessingUpgradeSlot, EWorkstationUpgradeType::Processing);
	UpdateComponentSlot(ToolsUpgradeSlot, EWorkstationUpgradeType::Tools);
	UpdateComponentSlot(EnvironmentUpgradeSlot, EWorkstationUpgradeType::Environment);
}

void UWorkstationInfoWidget::UpdateComponentSlot(UUpgradeSlot* UpgradeSlot, EWorkstationUpgradeType Type)
{
	if (!CurrentWorkstation || !UpgradeSlot) return;
	UTableManagerSubsystem* TableMgr = GetGameInstance() ? GetGameInstance()->GetSubsystem<UTableManagerSubsystem>() : nullptr;
	const FWorkstationUpgradeDefinition* Definition = TableMgr ? TableMgr->FindWorkstationUpgradeDefinition(Type) : nullptr;
	if (!Definition)
	{
		UE_LOG(LogTemp, Warning, TEXT("[WorkstationInfo] Missing upgrade definition for type %d"), static_cast<int32>(Type));
		UpgradeSlot->SetVisibility(ESlateVisibility::Collapsed);
		return;
	}
	UpgradeSlot->SetVisibility(ESlateVisibility::SelfHitTestInvisible);
	UpgradeSlot->SetRuntimePresentation(Definition->DisplayName, Definition->Description, EResourceType::Money);
	UpgradeSlot->SetIconTexture(Definition->Icon.LoadSynchronous());
	UpgradeSlot->ValueUnit = TEXT("%");
	UpgradeSlot->ValuePrefix = Type == EWorkstationUpgradeType::Environment ? TEXT("") : TEXT("+");
	UpgradeSlot->bAbbreviateValue = Definition->EffectCurve == EWorkstationEffectCurve::Compound;

	const int32 RequestedCount = BulkModeSelector ? BulkModeSelector->GetRequestedCount() : 1;
	const bool bMaxAffordable = BulkModeSelector && BulkModeSelector->GetMode() == EEnhanceBulkMode::Max;
	FWorkstationUpgradeQuote Quote;
	if (!CurrentWorkstation->GetUpgradeQuote(Type, RequestedCount, bMaxAffordable, Quote) || !Quote.bValid)
	{
		UE_LOG(LogTemp, Warning, TEXT("[WorkstationInfo] Invalid upgrade quote for type %d"), static_cast<int32>(Type));
		UpgradeSlot->SetVisibility(ESlateVisibility::Collapsed);
		return;
	}
	const auto ToPercent = [Type](float RawBonus)
	{
		return Type == EWorkstationUpgradeType::Environment
			? 100.f * RawBonus / (1.f + RawBonus) : 100.f * RawBonus;
	};
	const int32 CurrentLevel = CurrentWorkstation->GetUpgradeLevel(Type);
	const bool bBulkMode = RequestedCount != 1 || bMaxAffordable;
	UpgradeSlot->SetLevelBadgeOverride(bBulkMode && Quote.Count > 0 && !Quote.bMaxed
		? FText::Format(NSLOCTEXT("WorkstationInfo", "BulkLevelPreview", "Lv.{0} → {1}"),
			CurrentLevel, CurrentLevel + Quote.Count)
		: FText::GetEmpty());
	UpgradeSlot->UpdateInfo(CurrentLevel,
		ToPercent(Quote.CurrentBonus), ToPercent(Quote.NextBonus), Quote.TotalCost,
		false, CurrentWorkstation->GetUpgradeMaxLevel(Type),
		bBulkMode, Quote.Count, Quote.TotalCost, Quote.Available);
	UpgradeSlot->SetSecondaryAnnotation(FText::GetEmpty());
}

void UWorkstationInfoWidget::HandleBulkModeChanged(EEnhanceBulkMode)
{
	StopComponentHold();
	UpdateComponentSection();
}

void UWorkstationInfoWidget::HandleResourceChanged(EResourceType Type, int64)
{
	if (Type == EResourceType::Money)
	{
		UpdateComponentSection();
	}
}

void UWorkstationInfoWidget::UpdateWorkerCard()
{
	if (!WorkerCard)
	{
		return;
	}

	FEmployeeInstance* Employee = (EmployeeManager && CurrentEmployeeID >= 0)
		? EmployeeManager->FindEmployee(CurrentEmployeeID)
		: nullptr;

	if (!Employee)
	{
		WorkerCard->SetVisibility(ESlateVisibility::Collapsed);
		return;
	}

	// SelfHitTestInvisible — 카드 판은 히트 통과, 내부 [직원창] 버튼만 클릭
	WorkerCard->SetVisibility(ESlateVisibility::SelfHitTestInvisible);

	// ── 신원(초상·이름·Lv·★·종합·등급 젬) = 로스터 카드 한 부품이 통째로 담당 ──
	// 대기 목록·직원창과 같은 위젯이라 세 화면의 표시 규칙이 구조적으로 갈라질 수 없다.
	if (OccupantCard)
	{
		OccupantCard->SetEmployeeInfo(*Employee);
	}

	// ── 특화/주력/보조 (직원창 DisciplineCard 와 같은 직능 표시명 규칙) ──
	const int32 DiscCount = static_cast<int32>(EProductionDiscipline::Count);
	TArray<int32> Disc = Employee->DisciplinePoints;
	if (Disc.Num() != DiscCount) { Disc.SetNumZeroed(DiscCount); }

	int32 MaxVal = 0;
	for (int32 v : Disc) { MaxVal = FMath::Max(MaxVal, v); }

	// 표시명 SOT = DT_DisciplineDisplay (슬롯 의미는 enum 고정, 표시만 산업별 재해석)
	UGameInstance* GI = GetGameInstance();
	UTableManagerSubsystem* DiscTableMgr = GI ? GI->GetSubsystem<UTableManagerSubsystem>() : nullptr;
	UCGGameInstance* CGGI = Cast<UCGGameInstance>(GI);
	const ECompanyType Industry = CGGI ? CGGI->GetCurrentBuildingCompanyType() : ECompanyType::None;
	auto DiscName = [DiscTableMgr, Industry](int32 Idx) -> FText
	{
		return DiscTableMgr ? DiscTableMgr->GetDisciplineDisplayName(Industry, Idx) : FText::GetEmpty();
	};

	// 상위 2 직능 (동점 = 낮은 인덱스 우선)
	int32 Best0 = -1, Best1 = -1;
	for (int32 i = 0; i < DiscCount; ++i)
	{
		if (Best0 < 0 || Disc[i] > Disc[Best0]) { Best1 = Best0; Best0 = i; }
		else if (Best1 < 0 || Disc[i] > Disc[Best1]) { Best1 = i; }
	}
	if (OccupantSpecText)
	{
		OccupantSpecText->SetText(FText::FromString(MaxVal > 0
			? FString::Printf(TEXT("%s 특화"), *DiscName(Best0).ToString())
			: TEXT("특화 없음")));
	}
	// 가장 높은 직능은 위 "○○ 특화" 가 말하므로 보조만 따로 적는다. 포인트 0 인 직능은 보조가 아니다
	const bool bHasSecondary = Disc.IsValidIndex(Best1) && Disc[Best1] > 0;
	if (OccupantSecondaryText) { OccupantSecondaryText->SetText(bHasSecondary ? DiscName(Best1) : FText::GetEmpty()); }
	if (SecondaryRow)
	{
		SecondaryRow->SetVisibility(bHasSecondary ? ESlateVisibility::SelfHitTestInvisible : ESlateVisibility::Collapsed);
	}

	// ── 근속 ──
	if (OccupantTenureText)
	{
		const FTimespan Span = FDateTime::Now() - Employee->HiredDate;
		const int32 TotalDays = FMath::Max(0, static_cast<int32>(Span.GetTotalDays()));
		const int32 Months = TotalDays / 30, Days = TotalDays % 30;
		OccupantTenureText->SetText(FText::FromString(
			Months > 0 ? FString::Printf(TEXT("%d개월 %d일"), Months, Days) : FString::Printf(TEXT("%d일"), Days)));
	}

	// 초상 로드는 OccupantCard 안에서 끝난다 — SetEmployeeInfo 가 자기 초상까지 채운다

	SetOccupantHighlight(true);
}

void UWorkstationInfoWidget::UpdateBenchSection()
{
	if (!CurrentWorkstation || !BenchSection) { return; }

	const bool bHasEmptySeat = CurrentWorkstation->FindEmptyAssignmentSlot() >= 0;
	BenchSection->SetVisibility(bHasEmptySeat ? ESlateVisibility::SelfHitTestInvisible : ESlateVisibility::Collapsed);

	if (!bHasEmptySeat) { return; }

	UGameInstance* GI = GetGameInstance();
	UCGGameInstance* CGI = Cast<UCGGameInstance>(GI);
	UEmployeeManager* EmpMgr = GI ? GI->GetSubsystem<UEmployeeManager>() : nullptr;
	if (!CGI || !EmpMgr || !BenchListView) { return; }

	TArray<FEmployeeInstance> Bench = EmpMgr->GetUnassignedEmployeesInBuilding(CGI->GetCurrentManagedBuildingIndex());
	UOfficeManager::SortBenchByOverallDesc(Bench);

	BenchListView->ClearListItems();
	for (const FEmployeeInstance& Employee : Bench)
	{
		UEntityCardData* CardData = NewObject<UEntityCardData>(this);
		CardData->EmployeeInfo = Employee;
		BenchListView->AddItem(CardData);
	}

	if (BenchHeadText)
	{
		BenchHeadText->SetText(FText::Format(
			NSLOCTEXT("Office", "BenchHead", "대기 중인 직원 · {0}명"), FText::AsNumber(Bench.Num())));
	}

	const bool bEmpty = (Bench.Num() == 0);
	BenchListView->SetVisibility(bEmpty ? ESlateVisibility::Collapsed : ESlateVisibility::Visible);
	// "누르면 이 책상에 앉습니다" 는 누를 직원이 있을 때만 맞는 말이다
	if (NoteText)
	{
		NoteText->SetVisibility(bEmpty ? ESlateVisibility::Collapsed : ESlateVisibility::SelfHitTestInvisible);
	}
	if (BenchEmptyBox)
	{
		BenchEmptyBox->SetVisibility(bEmpty ? ESlateVisibility::SelfHitTestInvisible : ESlateVisibility::Collapsed);
	}
}

void UWorkstationInfoWidget::OnBenchEntryGenerated(UUserWidget& EntryWidget)
{
	if (UEmployeeRosterCardWidget* Card = Cast<UEmployeeRosterCardWidget>(&EntryWidget))
	{
		// 재활용 엔트리라 매 생성마다 갈아끼운다 (누적 방지)
		Card->OnRosterCardClicked.RemoveDynamic(this, &UWorkstationInfoWidget::OnBenchCardClicked);
		Card->OnRosterCardClicked.AddDynamic(this, &UWorkstationInfoWidget::OnBenchCardClicked);
	}
}

void UWorkstationInfoWidget::OnBenchCardClicked(int32 EmployeeID)
{
	if (!CurrentWorkstation) { return; }
	if (UOfficeManager* OfficeMgr = GetWorld() ? GetWorld()->GetSubsystem<UOfficeManager>() : nullptr)
	{
		if (OfficeMgr->FindWorkstationByEmployeeID(EmployeeID)) return;
		if (OfficeMgr->SeatEmployeeAtWorkstation(CurrentWorkstation, EmployeeID))
		{
			if (USoundManagerSubsystem* SoundMgr = GetGameInstance() ? GetGameInstance()->GetSubsystem<USoundManagerSubsystem>() : nullptr)
				SoundMgr->PlayActionSound(TEXT("Employee_Placed"));
			UpdateUI();
		}
	}
}

void UWorkstationInfoWidget::OnUnseatClicked()
{
	if (!CurrentWorkstation || CurrentEmployeeID < 0) { return; }
	if (UOfficeManager* OfficeMgr = GetWorld() ? GetWorld()->GetSubsystem<UOfficeManager>() : nullptr)
	{
		SetOccupantHighlight(false);
		if (OfficeMgr->UnseatEmployee(CurrentWorkstation, CurrentEmployeeID))
		{
			if (USoundManagerSubsystem* SoundMgr = GetGameInstance() ? GetGameInstance()->GetSubsystem<USoundManagerSubsystem>() : nullptr)
				SoundMgr->PlayActionSound(TEXT("Employee_Removed"));
			CurrentEmployeeID = -1;
			UpdateUI();
		}
	}
}

void UWorkstationInfoWidget::OnRecruitClicked()
{
	UCGGameInstance* CGI = Cast<UCGGameInstance>(GetGameInstance());
	UTableManagerSubsystem* TableMgr = GetGameInstance() ? GetGameInstance()->GetSubsystem<UTableManagerSubsystem>() : nullptr;
	UUIManagerSubsystem* UIManager = GetGameInstance() ? GetGameInstance()->GetSubsystem<UUIManagerSubsystem>() : nullptr;
	if (!CGI || !TableMgr || !UIManager || !UIManager->GetUIBase()) { return; }

	TSubclassOf<UUserWidget> RecruitmentPanel = TableMgr->GetWidgetClass(EWidgetType::OfficeRecruitmentModal);
	if (!RecruitmentPanel) { return; }

	DeactivateWidget();
	UCommonActivatableWidget* Pushed = UIManager->GetUIBase()->PushPromptClass(RecruitmentPanel.Get());
	if (UOfficeRecruitmentModalWidget* RecruitmentWidget = Cast<UOfficeRecruitmentModalWidget>(Pushed))
	{
		RecruitmentWidget->SetBuildingIndex(CGI->GetCurrentManagedBuildingIndex());
		RecruitmentWidget->SetPreferredWorkstation(CurrentWorkstation);
	}
}

void UWorkstationInfoWidget::OnDeskUpgradeClicked()
{
	if (!IsValid(CurrentWorkstation))
	{
		return;
	}

	const bool bVariantChange = CurrentWorkstation->IsMaxLevel();
	FComputerSetupLevelData OldGrade;
	FComputerSetupLevelData NewGrade;
	if (!bVariantChange && (!CurrentWorkstation->GetCurrentSetupLevelData(OldGrade)
		|| !CurrentWorkstation->GetNextSetupLevelData(NewGrade)))
	{
		return;
	}
	const int32 OldGradeNumber = GetComputerSetupLevelNumber(CurrentWorkstation->GetCurrentSetupLevel());
	const bool bSucceeded = bVariantChange
		? CurrentWorkstation->TrySwapMaxVariant() : CurrentWorkstation->TryUpgradeSetupLevel();

	if (bSucceeded)
	{
		UpdateUI();
		if (bVariantChange)
		{
			return;
		}

		UTableManagerSubsystem* TableMgr = GetGameInstance()->GetSubsystem<UTableManagerSubsystem>();
		if (TableMgr)
		{
			bool bHasVFXRow = false;
			const FVFXTableRow VFXRow = TableMgr->GetVFXData(EVFXType::LevelUp, bHasVFXRow);
			if (bHasVFXRow)
			{
				if (UNiagaraSystem* System = TableMgr->GetVFXAsset(EVFXType::LevelUp))
				{
					UNiagaraFunctionLibrary::SpawnSystemAtLocation(GetWorld(), System,
						CurrentWorkstation->GetActorLocation() + VFXRow.LocationOffset,
						FRotator::ZeroRotator, FVector(VFXRow.DefaultScale), true);
				}
			}
		}
		if (USoundManagerSubsystem* SoundMgr = GetGameInstance()->GetSubsystem<USoundManagerSubsystem>())
		{
			SoundMgr->PlayActionSound(TEXT("Desk_Upgrade"));
		}
		UUIManagerSubsystem* UIManager = GetGameInstance()->GetSubsystem<UUIManagerSubsystem>();
		TSubclassOf<UUserWidget> PromotionClass = TableMgr
			? TableMgr->GetWidgetClass(EWidgetType::WorkstationPromotion) : nullptr;
		if (!PromotionClass || !UIManager || !UIManager->GetUIBase())
		{
			UE_LOG(LogTemp, Warning, TEXT("[WorkstationInfo] WorkstationPromotion is not registered"));
			return;
		}
		const int32 NewGradeNumber = GetComputerSetupLevelNumber(CurrentWorkstation->GetCurrentSetupLevel());
		const FText ResultCaption = BuildPromotionResultLine(OldGrade, NewGrade);
		UCommonActivatableWidget* PromotionWidget = UIManager->GetUIBase()->PushPromptClass(PromotionClass.Get(),
			[&](UCommonActivatableWidget& Widget)
			{
				if (UWorkstationPromotionWidget* Promotion = Cast<UWorkstationPromotionWidget>(&Widget))
				{
					Promotion->SetPromotionInfo(OldGradeNumber, NewGradeNumber,
						ResultCaption,
						(NewGrade.WorkSpeedBonusRate - OldGrade.WorkSpeedBonusRate) * 100.f,
						NewGrade.PromotionImage);
				}
			});
		if (PromotionWidget)
		{
			if (UCGGameInstance* GameInstance = Cast<UCGGameInstance>(GetGameInstance()))
			{
				if (AMainMapPlayerController* PC = Cast<AMainMapPlayerController>(GameInstance->GetCurrentPlayerController()))
				{
					PC->GoToUIMode();
				}
			}
		}
	}
}

UUpgradeSlot* UWorkstationInfoWidget::GetComponentSlot(EWorkstationUpgradeType Type) const
{
	switch (Type)
	{
	case EWorkstationUpgradeType::Processing: return ProcessingUpgradeSlot;
	case EWorkstationUpgradeType::Tools: return ToolsUpgradeSlot;
	case EWorkstationUpgradeType::Environment: return EnvironmentUpgradeSlot;
	default: return nullptr;
	}
}

void UWorkstationInfoWidget::HandleComponentPressed(EWorkstationUpgradeType Type)
{
	if (BulkModeSelector && BulkModeSelector->GetMode() != EEnhanceBulkMode::x1)
	{
		TryComponentUpgrade(Type);
		return;
	}
	const UMissionManagerSubsystem* Missions = GetGameInstance()->GetSubsystem<UMissionManagerSubsystem>();
	const FName MissionBefore = Missions ? Missions->GetActiveMissionID() : NAME_None;
	// 첫 누름이 튜토리얼 단계를 넘겼으면 홀드로 다음 단계까지 밀고 가지 않는다
	if (TryComponentUpgrade(Type) && (!Missions || Missions->GetActiveMissionID() == MissionBefore))
	{
		StartComponentHold(Type);
	}
}

bool UWorkstationInfoWidget::TryComponentUpgrade(EWorkstationUpgradeType Type)
{
	UUpgradeSlot* UpgradeSlot = GetComponentSlot(Type);
	if (!IsValid(CurrentWorkstation) || !UpgradeSlot) return false;
	const int32 RequestedCount = BulkModeSelector ? BulkModeSelector->GetRequestedCount() : 1;
	const bool bMaxAffordable = BulkModeSelector && BulkModeSelector->GetMode() == EEnhanceBulkMode::Max;
	if (!CurrentWorkstation->TryUpgradeComponent(Type, RequestedCount, bMaxAffordable)) return false;
	UpgradeSlot->PlayUpgradeEffect();
	// 홀드는 초당 10회 들어온다 ― 착석·대기 목록은 강화와 무관하니 등급 카드와 세 항목만 다시 그린다
	UpdateDeskSection();
	UpdateComponentSection();
	return true;
}

void UWorkstationInfoWidget::StartComponentHold(EWorkstationUpgradeType Type)
{
	StopComponentHold();
	UWorld* World = GetWorld();
	if (!World) return;
	const UMissionManagerSubsystem* Missions = GetGameInstance()->GetSubsystem<UMissionManagerSubsystem>();
	HoldMissionID = Missions ? Missions->GetActiveMissionID() : NAME_None;
	HeldComponentType = Type;
	bComponentHoldActive = true;
	if (UUpgradeSlot* HeldSlot = GetComponentSlot(Type))
	{
		HeldSlot->SetPunchSuppressed(true);
	}
	World->GetTimerManager().SetTimer(ComponentHoldTimer, this, &ThisClass::OnComponentHoldTick,
		HoldRepeatInterval, true, HoldInitialDelay);
}

void UWorkstationInfoWidget::StopComponentHold()
{
	if (!bComponentHoldActive) return;
	bComponentHoldActive = false;
	HoldMissionID = NAME_None;
	if (UWorld* World = GetWorld())
	{
		World->GetTimerManager().ClearTimer(ComponentHoldTimer);
	}
	if (UUpgradeSlot* HeldSlot = GetComponentSlot(HeldComponentType))
	{
		HeldSlot->SetPunchSuppressed(false);
	}
}

void UWorkstationInfoWidget::OnComponentHoldTick()
{
	const UMissionManagerSubsystem* Missions = GetGameInstance()->GetSubsystem<UMissionManagerSubsystem>();
	if (!IsActivated() || (Missions && Missions->GetActiveMissionID() != HoldMissionID)
		|| !TryComponentUpgrade(HeldComponentType)
		|| (Missions && Missions->GetActiveMissionID() != HoldMissionID))
	{
		StopComponentHold();
	}
}

UWidget* UWorkstationInfoWidget::GetFirstAffordableGrowthButton(bool bPromotionOnly, bool bIncludeShort) const
{
	if (!IsActivated() || !IsValid(CurrentWorkstation)) return nullptr;
	if (CurrentWorkstation->CanPromoteSetup())
	{
		return PromoteButton;
	}
	if (bPromotionOnly) return nullptr;
	const int32 RequestedCount = BulkModeSelector ? BulkModeSelector->GetRequestedCount() : 1;
	const bool bMaxAffordable = BulkModeSelector && BulkModeSelector->GetMode() == EEnhanceBulkMode::Max;
	UWidget* FirstShort = nullptr;
	for (const TPair<EWorkstationUpgradeType, UUpgradeSlot*> Candidate : {
		TPair<EWorkstationUpgradeType, UUpgradeSlot*>(EWorkstationUpgradeType::Processing, ProcessingUpgradeSlot),
		TPair<EWorkstationUpgradeType, UUpgradeSlot*>(EWorkstationUpgradeType::Tools, ToolsUpgradeSlot),
		TPair<EWorkstationUpgradeType, UUpgradeSlot*>(EWorkstationUpgradeType::Environment, EnvironmentUpgradeSlot) })
	{
		FWorkstationUpgradeQuote Quote;
		if (!Candidate.Value || !CurrentWorkstation->GetUpgradeQuote(Candidate.Key, RequestedCount, bMaxAffordable, Quote)
			|| !Quote.bValid)
		{
			continue;
		}
		if (Quote.Count > 0 && Quote.TotalCost <= Quote.Available)
		{
			return Candidate.Value->GetUpgradeButton();
		}
		// 최대 모드는 한 단계도 못 사면 Count 가 0 이다 ― 만렙만 아니면 기다릴 버튼으로 본다
		if (!FirstShort && !Quote.bMaxed)
		{
			FirstShort = Candidate.Value->GetUpgradeButton();
		}
	}
	return bIncludeShort ? FirstShort : nullptr;
}

UWidget* UWorkstationInfoWidget::GetCloseButtonWidget() const
{
	return PanelHeader ? PanelHeader->GetCloseButton() : nullptr;
}

UWidget* UWorkstationInfoWidget::GetBulkSingleModeWidget() const
{
	return BulkModeSelector ? BulkModeSelector->GetModeCheckWidget(EEnhanceBulkMode::x1) : nullptr;
}

void UWorkstationInfoWidget::OnEmployeeWindowClicked()
{
	// 사무실 직원 패널 — 같은 BottomStack 이라 닫기 먼저, push 나중. 미등록이면 아래 직원창 경로로 폴백
	if (UOfficeEmployeePanelWidget::IsPanelClassRegistered(this))
	{
		const int32 PanelEmployeeID = CurrentEmployeeID;
		DeactivateWidget();
		UOfficeEmployeePanelWidget::PushForEmployee(this, PanelEmployeeID);
		return;
	}

	UTableManagerSubsystem* TableMgr = GetGameInstance()->GetSubsystem<UTableManagerSubsystem>();
	UUIManagerSubsystem* UIManager = GetGameInstance()->GetSubsystem<UUIManagerSubsystem>();
	if (!TableMgr || !UIManager || !UIManager->GetUIBase())
	{
		return;
	}

	TSubclassOf<UUserWidget> EmployeeWindow = TableMgr->GetWidgetClass(EWidgetType::EmployeeWindow);
	if (!EmployeeWindow)
	{
		UE_LOG(LogTemp, Warning, TEXT("[WorkstationInfo] EmployeeWindow 클래스 미등록 — DT_WidgetClass 확인"));
		return;
	}

	if (auto* Window = Cast<UEmployeeWindowWidget>(UIManager->GetUIBase()->PushPromptClass(EmployeeWindow.Get())))
	{
		Window->OpenWithContext(CurrentEmployeeID, false);

		// 입력모드 쌍 — 닫힐 때 EmployeeWindow::NativeOnDeactivated 가 Normal 로 돌리고, 아래 남은 도크가 UI 모드를 되찾는다(HandlePromptCountChanged)
		if (UCGGameInstance* GI = Cast<UCGGameInstance>(GetGameInstance()))
		{
			if (AMainMapPlayerController* PC = Cast<AMainMapPlayerController>(GI->GetCurrentPlayerController()))
			{
				PC->GoToUIMode();
			}
		}
	}
}

void UWorkstationInfoWidget::HandleEmployeeStatsChanged(int32 EmployeeID)
{
	if (EmployeeID != CurrentEmployeeID)
	{
		return;
	}

	// 강화(★)/초상 변화 → 칩 부분 갱신
	UpdateWorkerCard();
}

void UWorkstationInfoWidget::HandleRosterChanged()
{
	// 자동 착석/자리 비우기/해고가 이 책상 점유를 바꿨으면 칩 동기화 (직원창 아래 가려진 채로도 동작)
	const int32 PrevID = CurrentEmployeeID;
	SyncOccupancyFromWorkstation();
	if (CurrentEmployeeID != PrevID)
	{
		UpdateWorkerCard();
	}
}

void UWorkstationInfoWidget::OnCloseDelegate()
{
	CloseWithAnimation();
}

void UWorkstationInfoWidget::OnBackgroundClicked()
{
	CloseWithAnimation();
}
