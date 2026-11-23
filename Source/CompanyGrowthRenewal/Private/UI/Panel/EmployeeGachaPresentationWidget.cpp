// Fill out your copyright notice in the Description page of Project Settings.

#include "UI/Panel/EmployeeGachaPresentationWidget.h"
#include "Manager/MissionManagerSubsystem.h"
#include "UI/Element/Buttons/ButtonWidget.h"
#include "UI/Element/Buttons/CloseButtonWidget.h"
#include "Manager/RecruitmentManagerSubsystem.h"
#include "Manager/EmployeeManager.h"
#include "Manager/TableManagerSubsystem.h"
#include "Manager/SoundManagerSubsystem.h"
#include "Components/AudioComponent.h"
#include "Manager/SettingsManagerSubsystem.h"
#include "Data/EmployeeTypes.h"
#include "Global/GlobalUtilFunctions.h"
#include "Enum/WidgetType.h"
#include "UI/Element/Cards/EmployeeIdCardMiniWidget.h"
#include "UI/Element/Employee/EmployeeRosterCardWidget.h"
#include "Utils/FWidgetAnimationUtils.h"
#include "Utils/OfficeRecruitHireFxMath.h"
#include "Blueprint/WidgetTree.h"
#include "Blueprint/WidgetLayoutLibrary.h"
#include "Components/TextBlock.h"
#include "Components/Image.h"
#include "Components/CanvasPanel.h"
#include "Components/CanvasPanelSlot.h"
#include "Engine/World.h"

namespace
{
namespace EmpFx
{
	constexpr float PeekTravel = 210.f;       // 티징 카드를 PeekClip 아래로 내려 두는 거리 (트리와 동기)
	// 미니 사원증 첫 배치 기준점 폴백 — 권위는 런타임 IdCardBox 캔버스 슬롯 (트리 SC_Card = 360,555)
	constexpr float CardCenterX = 360.f;
	constexpr float CardCenterY = 555.f;
	constexpr float OfficeRevealDuration = 0.1f;
	constexpr float OfficeLandingDuration = 0.22f;
	constexpr float OfficeLandingSize = 80.f;
	constexpr float OfficeLandingSoundGap = 0.1f;

	// 런타임 생성 UImage 레이아웃 크기는 Brush.ImageSize 로 고정 —
	// SetDesiredSizeOverride 는 Slate 미생성 시점 호출이 유실됨 (특성 가챠 5차 실측)
	void SetImageLayoutSize(UImage* Img, const FVector2D& Size)
	{
		if (!Img) { return; }
		FSlateBrush Brush = Img->GetBrush();
		Brush.ImageSize = Size;
		Img->SetBrush(Brush);
	}
} // namespace EmpFx — ⚠ 유니티 빌드에서 타 cpp 익명 상수와 합쳐지므로 파일 고유 네임스페이스 필수 (2026-07-11 특성 가챠와 충돌 실측)
} // namespace

UWidget* UEmployeeGachaPresentationWidget::GetConfirmButtonWidget() const
{
	return ConfirmButton;
}

void UEmployeeGachaPresentationWidget::NativeConstruct()
{
	Super::NativeConstruct();

	RecruitmentManager = GetGameInstance() ? GetGameInstance()->GetSubsystem<URecruitmentManagerSubsystem>() : nullptr;

	// 착지 링은 이 브러시를 복사해 쓴다 — DT_UIVFXTexture 단일 진실 (WBP엔 빈 Image만 배치)
	if (UTableManagerSubsystem* TableMgr = GetGameInstance() ? GetGameInstance()->GetSubsystem<UTableManagerSubsystem>() : nullptr)
	{
		TableMgr->ApplyUIVFXTexture(TEXT("GachaShockwave"), ShockwaveRing); // circle_rings_a (800)
	}

	ResetStagingVisuals();

	// M4 미션 가이드 — [확인] 버튼 하이라이트 타겟 등록
	if (UMissionManagerSubsystem* MissionMgr = GetGameInstance() ? GetGameInstance()->GetSubsystem<UMissionManagerSubsystem>() : nullptr)
	{
		MissionMgr->RegisterGachaPresentation(this);
	}
}

void UEmployeeGachaPresentationWidget::NativeDestruct()
{
	for (TWeakObjectPtr<UAudioComponent>& SoundHandle : OfficeLandingSounds)
		if (UAudioComponent* ActiveSound = SoundHandle.Get()) { ActiveSound->Stop(); if (IsValid(ActiveSound)) ActiveSound->DestroyComponent(); }
	OfficeLandingSounds.Reset();
	ClearOfficeLandingEffects();
	if (OfficeEmployeeManager) { OfficeEmployeeManager->OnEmployeePortraitUpdated.RemoveAll(this); }
	OfficeEmployeeManager = nullptr;

	if (UMissionManagerSubsystem* MissionMgr = GetGameInstance() ? GetGameInstance()->GetSubsystem<UMissionManagerSubsystem>() : nullptr)
	{
		MissionMgr->UnregisterGachaPresentation(this);
	}

	Super::NativeDestruct();
}

void UEmployeeGachaPresentationWidget::SetupOfficeArrival(const TArray<FGachaResultData>& Results,
	EGachaTier /*Tier*/, int32 BuildingIndex, const TArray<FVector>& SeatTargets)
{
	for (TWeakObjectPtr<UAudioComponent>& SoundHandle : OfficeLandingSounds)
		if (UAudioComponent* ActiveSound = SoundHandle.Get()) { ActiveSound->Stop(); if (IsValid(ActiveSound)) ActiveSound->DestroyComponent(); }
	OfficeLandingSounds.Reset();
	if (OfficeEmployeeManager) { OfficeEmployeeManager->OnEmployeePortraitUpdated.RemoveAll(this); }
	OfficeEmployeeManager = nullptr;
	for (UEmployeeIdCardMiniWidget* SideCard : SideCards)
	{
		if (SideCard) { SideCard->RemoveFromParent(); }
	}
	SideCards.Reset();
	if (CharacterImage)
	{
		FSlateBrush EmptyPhoto = CharacterImage->GetBrush();
		EmptyPhoto.SetResourceObject(nullptr);
		CharacterImage->SetBrush(EmptyPhoto);
	}
	bOfficeArrival = true;
	bOfficeArrivalFinished = false;
	bOfficeCardsPlaced = false;
	if (Results.IsEmpty() || Results.Num() != SeatTargets.Num())
	{
		UE_LOG(LogTemp, Error, TEXT("[GachaReveal] 오피스 카드/좌석 수 불일치: %d / %d"), Results.Num(), SeatTargets.Num());
		bOfficeArrivalFinished = true;
		RemoveFromParent();
		return;
	}

	OfficeSeatTargets = SeatTargets;
	OfficeTime = 0.f;
	OfficeRevealTimes.Init(-1.f, Results.Num());
	OfficeRevealRequested.Init(false, Results.Num());
	OfficePortraitReady.Init(false, Results.Num());
	BatchResults = Results;
	CurrentBuildingIndex = BuildingIndex;
	DisplayCard(Results[0]);
	bReduceMotion = USettingsManagerSubsystem::IsReduceMotion(this);
	if (PhotoRing) { PhotoRing->SetColorAndOpacity(FLootBoxRarityUtility::GetRarityColor(Results[0].PotentialRarity)); }
	RebuildOfficeLandingEffects();
	if (StageCanvas && Results.Num() > 1) { SpawnSideCards(); }
	OfficeEmployeeManager = GetGameInstance() ? GetGameInstance()->GetSubsystem<UEmployeeManager>() : nullptr;
	if (OfficeEmployeeManager)
	{
		OfficeEmployeeManager->OnEmployeePortraitUpdated.RemoveAll(this);
		OfficeEmployeeManager->OnEmployeePortraitUpdated.AddUObject(this, &ThisClass::HandleOfficePortraitUpdated);
		for (int32 RollIndex = 0; RollIndex < Results.Num(); ++RollIndex) { RefreshOfficePortrait(RollIndex); }
	}
	if (DimBG) { DimBG->SetVisibility(ESlateVisibility::Collapsed); }
	if (SlotBar) { SlotBar->SetVisibility(ESlateVisibility::Collapsed); }
	if (PeekClip) { PeekClip->SetVisibility(ESlateVisibility::Collapsed); }
	if (IdCardBox)
	{
		IdCardBox->SetRenderTransformPivot(FVector2D(0.5f, 0.5f));
		IdCardBox->SetVisibility(Results.Num() > 1 ? ESlateVisibility::Collapsed : ESlateVisibility::Hidden);
	}
	if (StampBox)
	{
		StampBox->SetRenderOpacity(1.f);
		StampBox->SetRenderScale(FVector2D::UnitVector);
	}
	if (ConfirmButton) { ConfirmButton->SetVisibility(ESlateVisibility::Collapsed); }
	if (UIE_CloseButton) { UIE_CloseButton->SetVisibility(ESlateVisibility::Collapsed); }
	if (SlotGlow) { SlotGlow->SetVisibility(ESlateVisibility::Collapsed); }
	if (CardBackGlow) { CardBackGlow->SetVisibility(ESlateVisibility::Collapsed); }
	if (BeamImage) { BeamImage->SetVisibility(ESlateVisibility::Collapsed); }
	if (FlashOverlay) { FlashOverlay->SetVisibility(ESlateVisibility::Collapsed); }
	if (ShockwaveRing) { ShockwaveRing->SetVisibility(ESlateVisibility::Collapsed); }
	if (!StageCanvas || !IdCardBox)
	{
		UE_LOG(LogTemp, Error, TEXT("[GachaReveal] 오피스 카드 캔버스 또는 원본 사원증 누락"));
	}
}

void UEmployeeGachaPresentationWidget::NotifyOfficeEmployeeArrived(int32 RollIndex)
{
	if (bOfficeArrival && OfficeRevealRequested.IsValidIndex(RollIndex))
	{
		OfficeRevealRequested[RollIndex] = true;
	}
}

void UEmployeeGachaPresentationWidget::SpawnSideCards()
{
	SideCards.Reset();
	if (!StageCanvas || BatchResults.Num() < 2)
	{
		return;
	}

	UTableManagerSubsystem* TableMgr = GetGameInstance() ? GetGameInstance()->GetSubsystem<UTableManagerSubsystem>() : nullptr;
	TSubclassOf<UUserWidget> CardClass = TableMgr ? TableMgr->GetWidgetClass(EWidgetType::EmployeeIdCardMini) : nullptr;
	if (!CardClass)
	{
		// 등록 에셋이 없으면 카드 없이 착석 순서만 진행한다 — 슬롯 수는 직원 수와 맞춰 둔다(크래시 금지)
		UE_LOG(LogTemp, Warning, TEXT("[GachaReveal] EmployeeIdCardMini 등록 에셋 누락"));
		SideCards.SetNum(BatchResults.Num());
		return;
	}

	// 첫 배치 기준점 = 센터 사원증 슬롯. 이후 위치는 UpdateOfficeArrival 이 매 틱 좌석 위로 옮긴다
	FAnchors CardAnchors(0.f, 0.f);
	FVector2D CardAlignment(0.5f, 0.5f);
	FVector2D CardPosition(EmpFx::CardCenterX, EmpFx::CardCenterY);
	int32 SideZOrder = 5;
	if (UCanvasPanelSlot* CenterSlot = Cast<UCanvasPanelSlot>(IdCardBox ? IdCardBox->Slot : nullptr))
	{
		if (CenterSlot->Parent == StageCanvas)
		{
			CardAnchors = CenterSlot->GetAnchors();
			CardAlignment = CenterSlot->GetAlignment();
			CardPosition = CenterSlot->GetPosition();
			SideZOrder = CenterSlot->GetZOrder() - 1;
		}
	}

	// 흐름이 이미 채용을 저장했으므로 누적 채용 수에서 이번 몫을 빼야 첫 카드의 사번이 맞는다
	const int32 Base = RecruitmentManager ? RecruitmentManager->GetTotalHiredCount(CurrentBuildingIndex) - BatchResults.Num() : 0;

	for (int32 RollIndex = 0; RollIndex < BatchResults.Num(); ++RollIndex)
	{
		UEmployeeIdCardMiniWidget* MiniCard = GetOwningPlayer()
			? CreateWidget<UEmployeeIdCardMiniWidget>(GetOwningPlayer(), CardClass)
			: CreateWidget<UEmployeeIdCardMiniWidget>(this, CardClass);
		if (!MiniCard)
		{
			UE_LOG(LogTemp, Warning, TEXT("[GachaReveal] 미니 사원증 생성 실패: roll %d"), RollIndex);
			SideCards.Add(nullptr); // 슬롯을 압축하면 뒤 카드가 다른 직원의 좌석으로 날아간다.
			continue;
		}

		MiniCard->SetCardData(BatchResults[RollIndex], Base + 1 + RollIndex);

		if (UCanvasPanelSlot* CardSlot = StageCanvas->AddChildToCanvas(MiniCard))
		{
			CardSlot->SetAnchors(CardAnchors);
			CardSlot->SetAlignment(CardAlignment);
			CardSlot->SetAutoSize(true);
			CardSlot->SetPosition(CardPosition);
			CardSlot->SetZOrder(SideZOrder);
		}
		// 사진이 준비돼 있으면 첫 갱신에 바로 공개하므로 Hidden 으로 배치를 미리 계산해 둔다(Collapsed 면 첫 프레임에 글자가 흩어졌다).
		MiniCard->SetVisibility(ESlateVisibility::Hidden);
		MiniCard->SetRenderTransformPivot(FVector2D(0.5f, 0.5f));
		SideCards.Add(MiniCard);
	}
}

void UEmployeeGachaPresentationWidget::RefreshOfficePortrait(int32 RollIndex)
{
	if (!bOfficeArrival || !OfficeEmployeeManager || !BatchResults.IsValidIndex(RollIndex)) { return; }
	const int32 EmployeeID = BatchResults[RollIndex].ResultEmployee.EmployeeID;
	if (!OfficeEmployeeManager->IsPortraitCurrent(EmployeeID) || OfficeEmployeeManager->IsPortraitPending(EmployeeID)) { return; }
	UTexture2D* Portrait = UEmployeeRosterCardWidget::GetCachedPortrait(EmployeeID, FVector2D(262.f, 327.f));
	if (!Portrait) { return; }
	if (RollIndex == 0 && CharacterImage)
	{
		CharacterImage->SetBrushFromTexture(Portrait, true);
		CharacterImage->SetVisibility(ESlateVisibility::HitTestInvisible);
		if (BatchResults.Num() == 1) { OfficePortraitReady[RollIndex] = true; }
	}
	if (SideCards.IsValidIndex(RollIndex) && SideCards[RollIndex])
	{
		OfficePortraitReady[RollIndex] |= SideCards[RollIndex]->SetPhotoTexture(Portrait);
	}
}

void UEmployeeGachaPresentationWidget::HandleOfficePortraitUpdated(int32 EmployeeID, int64)
{
	for (int32 RollIndex = 0; RollIndex < BatchResults.Num(); ++RollIndex)
	{
		if (BatchResults[RollIndex].ResultEmployee.EmployeeID == EmployeeID)
		{
			RefreshOfficePortrait(RollIndex);
			break;
		}
	}
}

void UEmployeeGachaPresentationWidget::DisplayCard(const FGachaResultData& Result)
{
	const FEmployeeInstance& Emp = Result.ResultEmployee;

	if (ResultNameText)
	{
		ResultNameText->SetText(FText::FromString(Emp.EmployeeName));
	}

	if (ResultDepartmentIcon)
	{
		UTexture2D* Icon = UGlobalUtilFunctions::GetDisciplineIcon(
			GetPrimaryDisciplineSlot(Emp), Emp.DisciplinePoints.Num());
		ResultDepartmentIcon->SetBrushFromTexture(Icon, false);
		ResultDepartmentIcon->SetVisibility(Icon ? ESlateVisibility::HitTestInvisible : ESlateVisibility::Collapsed);
	}
}

void UEmployeeGachaPresentationWidget::ResetStagingVisuals()
{
	if (DimBG) { DimBG->SetRenderOpacity(0.f); }
	auto Hide = [](UImage* Img) { if (Img) { Img->SetRenderOpacity(0.f); } };
	Hide(SlotGlow); Hide(CardBackGlow); Hide(BeamImage); Hide(FlashOverlay); Hide(ShockwaveRing);
	// 공개 전 카드는 Collapsed — opacity 0 만으론 자식(포토플레이트/도장)이 비치는 사례 (2026-07-11 PIE)
	if (IdCardBox) { IdCardBox->SetVisibility(ESlateVisibility::Collapsed); IdCardBox->SetRenderOpacity(0.f); }
	if (StampBox) { StampBox->SetRenderOpacity(0.f); }
	if (CardShine) { CardShine->SetRenderOpacity(0.f); }
	if (PeekClip) { PeekClip->SetVisibility(ESlateVisibility::HitTestInvisible); }
	if (PeekCard) { PeekCard->SetRenderTranslation(FVector2D(0.f, EmpFx::PeekTravel)); }
	if (StageCanvas) { StageCanvas->SetRenderTranslation(FVector2D::ZeroVector); }

	auto HideButton = [](UWidget* W) { if (W) { W->SetVisibility(ESlateVisibility::Collapsed); W->SetRenderOpacity(0.f); } };
	HideButton(ConfirmButton);
	HideButton(UIE_CloseButton);
}

void UEmployeeGachaPresentationWidget::NativeTick(const FGeometry& MyGeometry, float InDeltaTime)
{
	Super::NativeTick(MyGeometry, InDeltaTime);
	if (bOfficeArrival && !bOfficeArrivalFinished) { UpdateOfficeArrival(InDeltaTime); }
}

UWidget* UEmployeeGachaPresentationWidget::GetOfficeCardForRoll(int32 RollIndex) const
{
	if (!OfficeRevealTimes.IsValidIndex(RollIndex)) { return nullptr; }
	if (OfficeRevealTimes.Num() == 1) { return RollIndex == 0 ? IdCardBox : nullptr; }
	return SideCards.IsValidIndex(RollIndex) ? SideCards[RollIndex].Get() : nullptr;
}

void UEmployeeGachaPresentationWidget::ClearOfficeLandingEffects()
{
	for (UImage* LandingPulse : OfficeLandingPulses)
	{
		if (LandingPulse) { LandingPulse->RemoveFromParent(); }
	}
	OfficeLandingPulses.Reset();
}

void UEmployeeGachaPresentationWidget::RebuildOfficeLandingEffects()
{
	ClearOfficeLandingEffects();
	OfficeLandingPulses.SetNum(BatchResults.Num());
	OfficeNextLandingSoundTime = 0.f;
	if (!StageCanvas || !WidgetTree || !ShockwaveRing || !ShockwaveRing->GetBrush().GetResourceObject()) { return; }

	// 공개 위젯이 이미 로드한 DT 링 브러시를 공유하고 직원별 잔상만 독립적으로 유지한다.
	for (int32 RollIndex = 0; RollIndex < BatchResults.Num(); ++RollIndex)
	{
		UImage* LandingPulse = WidgetTree->ConstructWidget<UImage>();
		LandingPulse->SetBrush(ShockwaveRing->GetBrush());
		EmpFx::SetImageLayoutSize(LandingPulse, FVector2D(EmpFx::OfficeLandingSize));
		LandingPulse->SetColorAndOpacity(FLootBoxRarityUtility::GetRarityColor(BatchResults[RollIndex].PotentialRarity));
		LandingPulse->SetRenderTransformPivot(FVector2D(0.5f, 0.5f));
		LandingPulse->SetVisibility(ESlateVisibility::Collapsed);
		if (UCanvasPanelSlot* PulseSlot = StageCanvas->AddChildToCanvas(LandingPulse))
		{
			PulseSlot->SetAutoSize(true);
			PulseSlot->SetAnchors(FAnchors(0.f, 0.f));
			PulseSlot->SetAlignment(FVector2D(0.5f, 0.5f));
			PulseSlot->SetZOrder(30);
		}
		OfficeLandingPulses[RollIndex] = LandingPulse;
	}
}

void UEmployeeGachaPresentationWidget::UpdateOfficeArrival(float DeltaTime)
{
	const FGeometry CanvasGeometry = StageCanvas ? StageCanvas->GetCachedGeometry() : GetCachedGeometry();
	const FGeometry ViewportGeometry = UWidgetLayoutLibrary::GetViewportWidgetGeometry(this);
	const FVector2D ViewportSize = ViewportGeometry.GetLocalSize();
	if (ViewportSize.X <= 1.f || ViewportSize.Y <= 1.f
		|| CanvasGeometry.GetLocalSize().X <= 1.f || CanvasGeometry.GetLocalSize().Y <= 1.f) return;
	const FVector2D CanvasOrigin = CanvasGeometry.AbsoluteToLocal(ViewportGeometry.LocalToAbsolute(FVector2D::ZeroVector));
	const float CanvasPerViewportX = (CanvasGeometry.AbsoluteToLocal(ViewportGeometry.LocalToAbsolute(FVector2D(1.f, 0.f))) - CanvasOrigin).Size();
	const float CanvasPerViewportY = (CanvasGeometry.AbsoluteToLocal(ViewportGeometry.LocalToAbsolute(FVector2D(0.f, 1.f))) - CanvasOrigin).Size();
	if (CanvasPerViewportX <= KINDA_SMALL_NUMBER || CanvasPerViewportY <= KINDA_SMALL_NUMBER) return;
	OfficeTime += DeltaTime;
	// 첫 갱신에는 숨긴 카드를 배치해 공개 첫 프레임부터 사진과 글자가 함께 그려지게 한다.
	for (int32 RollIndex = 0; bOfficeCardsPlaced && RollIndex < OfficeRevealTimes.Num(); ++RollIndex)
	{
		if (OfficeRevealTimes[RollIndex] >= 0.f) continue;
		const float SincePrevious = RollIndex > 0 && OfficeRevealTimes[RollIndex - 1] >= 0.f
			? OfficeTime - OfficeRevealTimes[RollIndex - 1] : -1.f;
		if (OfficeRecruitHireFx::CanRevealCard(OfficeRevealRequested[RollIndex], RollIndex == 0, SincePrevious))
		{
			OfficeRevealTimes[RollIndex] = OfficeTime;
			if (OfficeTime >= OfficeNextLandingSoundTime)
			{
				OfficeNextLandingSoundTime = OfficeTime + EmpFx::OfficeLandingSoundGap;
				if (UGameInstance* GI = GetGameInstance())
					if (USoundManagerSubsystem* SoundMgr = GI->GetSubsystem<USoundManagerSubsystem>())
						OfficeLandingSounds.Add(SoundMgr->PlayActionSound(TEXT("Recruit_CardReveal")));
			}
			UE_LOG(LogTemp, Log, TEXT("[GachaReveal] desk card revealed roll=%d employee=%d photo=%d frame=%llu"), RollIndex,
				BatchResults[RollIndex].ResultEmployee.EmployeeID, OfficePortraitReady[RollIndex] ? 1 : 0, GFrameCounter);
		}
		break;
	}
	bOfficeCardsPlaced = true;
	APlayerController* PlayerController = GetOwningPlayer();
	bool bAllComplete = true;
	for (int32 RollIndex = 0; RollIndex < OfficeRevealTimes.Num(); ++RollIndex)
	{
		const bool bRevealed = OfficeRevealTimes[RollIndex] >= 0.f;
		const float Age = bRevealed ? OfficeTime - OfficeRevealTimes[RollIndex] : 0.f;
		const float Opacity = OfficeRecruitHireFx::SeatCardOpacity(Age);
		bAllComplete &= bRevealed && Opacity <= 0.f;
		FVector2D SeatPoint = ViewportSize * 0.5f;
		const bool bSeatProjected = PlayerController && OfficeSeatTargets.IsValidIndex(RollIndex)
			&& UWidgetLayoutLibrary::ProjectWorldLocationToWidgetPosition(PlayerController,
				OfficeSeatTargets[RollIndex] + FVector(0.f, 0.f, 110.f), SeatPoint, true);
		const OfficeRecruitHireFx::FCardPose Pose = OfficeRecruitHireFx::SeatCardPose(
			ViewportSize, SeatPoint, bSeatProjected, FVector2D(CanvasPerViewportX, CanvasPerViewportY));
		const float ExitProgress = OfficeRecruitHireFx::SeatCardExitProgress(Age);
		FVector2D ExitSeatPoint;
		const bool bExitSeatProjected = !bReduceMotion && ExitProgress > 0.f && PlayerController
			&& OfficeSeatTargets.IsValidIndex(RollIndex)
			&& UWidgetLayoutLibrary::ProjectWorldLocationToWidgetPosition(PlayerController,
				OfficeSeatTargets[RollIndex], ExitSeatPoint, true);
		if (UWidget* Card = GetOfficeCardForRoll(RollIndex))
		{
			if (UCanvasPanelSlot* CardSlot = Cast<UCanvasPanelSlot>(Card->Slot))
			{
				CardSlot->SetAnchors(FAnchors(0.f, 0.f));
				CardSlot->SetAlignment(FVector2D(0.5f, 0.5f));
				const FVector2D CardCenter = bExitSeatProjected
					? FMath::Lerp(Pose.Center, ExitSeatPoint, ExitProgress) : Pose.Center;
				CardSlot->SetPosition(CanvasGeometry.AbsoluteToLocal(ViewportGeometry.LocalToAbsolute(CardCenter)));
				CardSlot->SetZOrder(10 + RollIndex);
			}
			Card->SetRenderTransformPivot(FVector2D(0.5f, 0.5f));
			FWidgetTransform CardTransform = OfficeRecruitHireFx::SeatCardRockAt(Age, bReduceMotion);
			CardTransform.Scale *= Pose.Scale * (bReduceMotion ? 1.f
				: OfficeRecruitHireFx::RevealScale(Age / EmpFx::OfficeRevealDuration)
					* (bExitSeatProjected ? FMath::Lerp(1.f, 0.06f, ExitProgress) : 1.f));
			Card->SetRenderTransform(CardTransform);
			Card->SetRenderOpacity(Opacity);
			Card->SetVisibility(!bRevealed ? ESlateVisibility::Hidden
				: Opacity > 0.f ? ESlateVisibility::HitTestInvisible : ESlateVisibility::Collapsed);
		}
		if (UImage* LandingPulse = OfficeLandingPulses[RollIndex])
		{
			FVector2D PulsePoint;
			const bool bPulseProjected = bRevealed && PlayerController
				&& UWidgetLayoutLibrary::ProjectWorldLocationToWidgetPosition(PlayerController, OfficeSeatTargets[RollIndex], PulsePoint, true);
			const float Progress = FMath::Clamp(Age / EmpFx::OfficeLandingDuration, 0.f, 1.f);
			LandingPulse->SetVisibility(bPulseProjected && Progress < 1.f ? ESlateVisibility::HitTestInvisible : ESlateVisibility::Collapsed);
			if (bPulseProjected)
				if (UCanvasPanelSlot* PulseSlot = Cast<UCanvasPanelSlot>(LandingPulse->Slot))
					PulseSlot->SetPosition(CanvasGeometry.AbsoluteToLocal(ViewportGeometry.LocalToAbsolute(PulsePoint)));
			const float PulseScale = bReduceMotion ? 1.f : FMath::Lerp(0.55f, 1.25f, FWidgetAnimationUtils::EaseOutQuad(Progress));
			LandingPulse->SetRenderScale(FVector2D(CanvasPerViewportX, CanvasPerViewportY) * PulseScale);
			LandingPulse->SetRenderOpacity(0.65f * (1.f - Progress));
		}
	}
	if (bAllComplete)
	{
		bOfficeArrivalFinished = true;
		RemoveFromParent();
	}
}

FReply UEmployeeGachaPresentationWidget::NativeOnMouseButtonDown(const FGeometry& InGeometry, const FPointerEvent& InMouseEvent)
{
	if (bOfficeArrival) { return FReply::Handled(); }
	return Super::NativeOnMouseButtonDown(InGeometry, InMouseEvent);
}
