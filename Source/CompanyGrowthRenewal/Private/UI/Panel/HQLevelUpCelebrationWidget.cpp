#include "UI/Panel/HQLevelUpCelebrationWidget.h"
#include "UI/Element/HQ/HQCelebrationRewardCardWidget.h"
#include "CommonTextBlock.h"
#include "Components/Button.h"
#include "Components/CanvasPanel.h"
#include "Components/CanvasPanelSlot.h"
#include "Components/HorizontalBox.h"
#include "Components/Image.h"
#include "Components/Overlay.h"
#include "Components/VerticalBox.h"
#include "Engine/GameInstance.h"
#include "HAL/IConsoleManager.h"
#include "Manager/SettingsManagerSubsystem.h"
#include "Manager/SoundManagerSubsystem.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "UI/UISoundTags.h"

namespace HQLevelUpCelebrationDetail
{
	constexpr bool bLetterByLetter = true;

	constexpr int32 LevelLetterCount = 9;
	constexpr int32 RankLetterCount = 8;
	constexpr int32 NewWindowCount = 8;
	constexpr int32 DustCount = 10;
	constexpr int32 SparkCount = 16;
	constexpr int32 StarCount = 3;
	constexpr int32 RewardRowCount = 2;
	constexpr int32 CardsPerRow = 4;

	// 두 줄 보상(높이 268)이 닫기 안내(1370) 16px 위에서 끝나게 명판과 함께 올린다
	constexpr float TwoRowLift = 86.f;

	// 글자 그림 칸(190) 안에서 시안 줄 상자 아래(168.96) = 기준선을 축으로 눌린다
	constexpr float LetterSquashPivotY = 0.889f;

	// 첫 프레임 끊김(텍스처 로드)이 올라가기 시작을 통째로 건너뛰지 않게 한 틱에 진행하는 시간을 묶는다
	constexpr float MaxTickStep = 0.1f;

	// 시안 makeImpactFx 의 빌딩 착지 인자 — 접지 폭 = 앞면+옆면, 원점 x = 화면 가운데 + 옆면 절반
	constexpr float ImpactOriginX = HQTowerClimbFx::SideDepth * 0.5f;
	constexpr float ImpactContactW = HQTowerClimbFx::TowerFrontW + HQTowerClimbFx::SideDepth;
	constexpr float ImpactStrength = 1.9f;
	constexpr int32 ImpactSeed = 71;

	// 시안 commonUI 제목 줄 상자(TY=88, TH=169). 제목 불꽃 원점은 줄 높이 78% 지점
	constexpr float TitleRowTop = 88.f;
	constexpr float TitleRowHeight = 169.f;
	constexpr float TitleBurstOriginY = TitleRowTop + TitleRowHeight * 0.78f;
	constexpr float TitleContactW = 900.f;
	constexpr float TitleBurstStrength = 1.1f;
	constexpr int32 TitleBurstSeed = 404;

	constexpr float StarRowFracX[StarCount] = { 0.02f, 0.56f, 0.985f };
	constexpr float StarRowFracY[StarCount] = { 0.16f, 0.06f, 0.24f };

	// 시안 광택 = 줄 폭 3배 그라데이션의 43~57% 구간 → 띠 반폭 = 줄 폭의 0.21
	constexpr float GlossBandHalfOfRow = 0.21f;

	const FName GlossBandXParam(TEXT("BandX"));
	const FName GlossBandHalfWParam(TEXT("BandHalfW"));

	const FName WhooshSoundId(TEXT("Building_FloorUp_Whoosh"));
	const FName LandSoundId(TEXT("Building_FloorUp_Body"));
	// 3D 빌드업과 같은 길이 제한 — wav 0.72초를 그대로 두면 올라가기가 끝난 뒤에도 길게 들린다
	constexpr float WhooshMaxDuration = 0.25f;

	static FLinearColor BeaconOffColor() { return FLinearColor::FromSRGBColor(FColor(0x24, 0x41, 0x5F)); }
	static FLinearColor BeaconOnColor() { return FLinearColor::FromSRGBColor(FColor(0x7C, 0xC8, 0xFF)); }

#if !UE_BUILD_SHIPPING
	static TAutoConsoleVariable<float> CVarClimbDur(
		TEXT("cg.HQCelebration.ClimbDur"), HQTowerClimbFx::DefaultClimbDur,
		TEXT("본사 축하 창의 빌딩을 타고 올라가는 시간(초, 기본 0.45). 다음 열기부터 적용."));
	static TAutoConsoleVariable<float> CVarFreezeAt(
		TEXT("cg.HQCelebration.FreezeAt"), -1.f,
		TEXT("0 이상이면 본사 축하 연출 시각을 그 값(초)에 고정한다(캡처·시안 대조용, 끄기 = -1). 고정 중 탭은 바로 닫는다."));
#endif

	static float GetClimbDur()
	{
#if !UE_BUILD_SHIPPING
		return FMath::Max(0.05f, CVarClimbDur.GetValueOnGameThread());
#else
		return HQTowerClimbFx::DefaultClimbDur;
#endif
	}

	static float GetFreezeAt()
	{
#if !UE_BUILD_SHIPPING
		return CVarFreezeAt.GetValueOnGameThread();
#else
		return -1.f;
#endif
	}

	static void CachePanelChildren(const UPanelWidget* Panel, int32 Expected, const TCHAR* PanelName, TArray<TObjectPtr<UWidget>>& OutWidgets)
	{
		OutWidgets.Reset();
		const int32 Found = Panel->GetChildrenCount();
		if (Found != Expected)
		{
			UE_LOG(LogTemp, Error, TEXT("[HQLevelUpCelebration] %s 자식 %d개 — 계약은 %d개(WBP 저작 확인)"), PanelName, Found, Expected);
		}
		for (int32 ChildIndex = 0; ChildIndex < FMath::Min(Found, Expected); ++ChildIndex)
		{
			if (UWidget* Child = Panel->GetChildAt(ChildIndex))
			{
				OutWidgets.Add(Child);
			}
		}
	}

	static void SetPivots(const TArray<TObjectPtr<UWidget>>& Widgets, const FVector2D& Pivot)
	{
		for (UWidget* Target : Widgets)
		{
			Target->SetRenderTransformPivot(Pivot);
		}
	}

	// 입자 위치 = 레이어 위쪽 가운데 기준(x 는 화면 가운데에서의 거리, y 는 화면 위에서의 거리). 줄기만 길이 방향 배율을 따로 받는다
	static void ApplyParticle(UWidget* Particle, const HQTowerClimbFx::FParticlePose& Pose, bool bStreak)
	{
		if (Pose.Opacity <= 0.f)
		{
			if (Particle->GetRenderOpacity() > 0.f)
			{
				Particle->SetRenderOpacity(0.f);
			}
			return;
		}
		Particle->SetRenderOpacity(Pose.Opacity);
		const FVector2D ParticleScale = bStreak ? FVector2D(Pose.Scale * Pose.LengthScale, Pose.Scale) : FVector2D(Pose.Scale, Pose.Scale);
		Particle->SetRenderTransform(FWidgetTransform(Pose.Position, ParticleScale, FVector2D::ZeroVector, Pose.AngleDeg));
	}
}

UHQLevelUpCelebrationWidget::UHQLevelUpCelebrationWidget(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer)
{
	// 전체 화면 장면 — 판 팝·슬라이드 대신 자체 밤하늘 페이드로 나타난다
	bInstantAppear = true;
}

void UHQLevelUpCelebrationWidget::SetLevelUpInfo(int32 InOldLevel, int32 InNewLevel, const TArray<FHQRewardSlot>& InRewardSlots)
{
	bTitleMode = false;
	OldLevel = InOldLevel;
	NewLevel = InNewLevel;
	RewardSlots = InRewardSlots;
	RewardIconRefs.Reset();
	for (const FHQRewardSlot& Reward : RewardSlots)
	{
		if (Reward.Icon)
		{
			RewardIconRefs.Add(Reward.Icon);
		}
	}
	bReplayPending = true;
	// PushPromptClass 는 클래스당 인스턴스를 재사용한다 — 이미 떠 있으면 새 내용으로 처음부터 다시 그린다
	if (IsActivated())
	{
		ApplySetup();
	}
}

void UHQLevelUpCelebrationWidget::SetTitlePromotion(const FText& InOldTitle, const FText& InNewTitle, int32 /*InOldTier*/, int32 /*InNewTier*/)
{
	bTitleMode = true;
	OldTitle = InOldTitle;
	NewTitle = InNewTitle;
	RewardSlots.Reset();
	RewardIconRefs.Reset();
	bReplayPending = true;
	if (IsActivated())
	{
		ApplySetup();
	}
}

void UHQLevelUpCelebrationWidget::NativeOnActivated()
{
	Super::NativeOnActivated();

	if (BackgroundBtn)
	{
		BackgroundBtn->OnClicked.AddUniqueDynamic(this, &UHQLevelUpCelebrationWidget::OnBackgroundClicked);
	}
	if (bReplayPending || !bSceneReady)
	{
		ApplySetup();
	}
	else
	{
		ResumeAtEnd();
	}
}

void UHQLevelUpCelebrationWidget::NativeOnDeactivated()
{
	if (BackgroundBtn)
	{
		BackgroundBtn->OnClicked.RemoveDynamic(this, &UHQLevelUpCelebrationWidget::OnBackgroundClicked);
	}
	if (IsCloseRequested())
	{
		bReplayPending = true;
	}
	Super::NativeOnDeactivated();
}

bool UHQLevelUpCelebrationWidget::ValidateBindings() const
{
	struct FRequiredBinding
	{
		const UObject* Ptr;
		const TCHAR* Name;
	};
	const FRequiredBinding Required[] = {
		{ BackgroundBtn.Get(), TEXT("BackgroundBtn") }, { SkyImage.Get(), TEXT("SkyImage") },
		{ WorldCanvas.Get(), TEXT("WorldCanvas") }, { CityGlow.Get(), TEXT("CityGlow") },
		{ NeighborLayer.Get(), TEXT("NeighborLayer") }, { TowerRoot.Get(), TEXT("TowerRoot") },
		{ Scaffold.Get(), TEXT("Scaffold") }, { TopPiece.Get(), TEXT("TopPiece") },
		{ NewWindows.Get(), TEXT("NewWindows") }, { Beacon.Get(), TEXT("Beacon") },
		{ BeaconGlow.Get(), TEXT("BeaconGlow") }, { DustLayer.Get(), TEXT("DustLayer") },
		{ SparkLayer.Get(), TEXT("SparkLayer") }, { EyebrowText.Get(), TEXT("EyebrowText") },
		{ TitleRowLevel.Get(), TEXT("TitleRowLevel") }, { TitleRowRank.Get(), TEXT("TitleRowRank") },
		{ TitleBloom.Get(), TEXT("TitleBloom") }, { TitleRing.Get(), TEXT("TitleRing") },
		{ TitleSparkLayer.Get(), TEXT("TitleSparkLayer") }, { StarLayer.Get(), TEXT("StarLayer") },
		{ Plaque.Get(), TEXT("Plaque") }, { PlaqueLvText.Get(), TEXT("PlaqueLvText") },
		{ NumberClip.Get(), TEXT("NumberClip") }, { PlaqueNumOld.Get(), TEXT("PlaqueNumOld") },
		{ PlaqueNumNew.Get(), TEXT("PlaqueNumNew") }, { NameClip.Get(), TEXT("NameClip") },
		{ PlaqueNameOld.Get(), TEXT("PlaqueNameOld") }, { PlaqueNameNew.Get(), TEXT("PlaqueNameNew") },
		{ RewardArea.Get(), TEXT("RewardArea") }, { TouchToCloseText.Get(), TEXT("TouchToCloseText") },
	};

	FString Missing;
	for (const FRequiredBinding& Entry : Required)
	{
		if (!Entry.Ptr)
		{
			Missing += Entry.Name;
			Missing += TEXT(' ');
		}
	}
	if (!Missing.IsEmpty())
	{
		// 빠진 위젯으로 그리면 반쯤 빈 장면이 남는다 — 그리지 않고 탭 한 번에 닫히게만 둔다
		UE_LOG(LogTemp, Error, TEXT("[HQLevelUpCelebration] 바인딩 없음 — 연출 없이 닫기만 허용: %s"), *Missing);
		return false;
	}
	return true;
}

void UHQLevelUpCelebrationWidget::ApplySetup()
{
	namespace HQFx = HQTowerClimbFx;
	namespace HQTune = HQLevelUpCelebrationDetail;

	bSceneReady = false;
	bReplayPending = false;
	bSettled = false;
	IntroTimer = 0.f;
	LastSkipTime = -1.f;
	bTitleRowMetricsReady = false;
	VisibleCardCount = 0;

	if (!ValidateBindings())
	{
		return;
	}

	bReduceMotion = USettingsManagerSubsystem::IsReduceMotion(this);

	CacheAnimatedWidgets();
	ApplyModeAndTexts();
	ApplyRewardCards();
	ApplyMotionPivots();

	Timeline = bReduceMotion
		? HQFx::MakeReducedTimeline()
		: HQFx::MakeTimeline(HQTune::GetClimbDur(), FMath::Max(1, LetterWidgets.Num()), HQTune::bLetterByLetter);

	// 모션 줄이기 = 등반·착지 소리 없이 축하음 1번만(첫 틱에)
	bWhooshPlayed = bReduceMotion;
	bLandPlayed = bReduceMotion;
	bFanfarePlayed = false;

	for (UWidget* Gloss : GlossWidgets)
	{
		if (Gloss)
		{
			Gloss->SetRenderOpacity(0.f);
		}
	}
	bGlossShown = false;
	Beacon->SetColorAndOpacity(HQTune::BeaconOffColor());
	bBeaconLit = false;

	const float FrozenAt = HQTune::GetFreezeAt();
	if (FrozenAt >= 0.f)
	{
		IntroTimer = FrozenAt;
		bWhooshPlayed = true;
		bLandPlayed = true;
		bFanfarePlayed = true;
	}

	bSceneReady = true;
	DrawFrame(IntroTimer);
}

void UHQLevelUpCelebrationWidget::CacheAnimatedWidgets()
{
	namespace HQTune = HQLevelUpCelebrationDetail;

	HQTune::CachePanelChildren(NewWindows, HQTune::NewWindowCount, TEXT("NewWindows"), NewWindowWidgets);
	HQTune::CachePanelChildren(DustLayer, HQTune::DustCount, TEXT("DustLayer"), DustWidgets);
	HQTune::CachePanelChildren(SparkLayer, HQTune::SparkCount, TEXT("SparkLayer"), SparkWidgets);
	HQTune::CachePanelChildren(TitleSparkLayer, HQTune::SparkCount, TEXT("TitleSparkLayer"), TitleSparkWidgets);
	HQTune::CachePanelChildren(StarLayer, HQTune::StarCount, TEXT("StarLayer"), StarWidgets);

	LetterWidgets.Reset();
	GlossWidgets.Reset();
	GlossMIDs.Reset();
	UHorizontalBox* TitleRow = GetActiveTitleRow();
	const TCHAR* TitleRowName = bTitleMode ? TEXT("TitleRowRank") : TEXT("TitleRowLevel");
	const int32 ExpectedLetters = bTitleMode ? HQTune::RankLetterCount : HQTune::LevelLetterCount;
	const int32 FoundLetters = TitleRow->GetChildrenCount();
	if (FoundLetters != ExpectedLetters)
	{
		UE_LOG(LogTemp, Error, TEXT("[HQLevelUpCelebration] %s 글자 %d칸 — 계약은 %d칸"), TitleRowName, FoundLetters, ExpectedLetters);
	}
	for (int32 LetterIndex = 0; LetterIndex < FMath::Min(FoundLetters, ExpectedLetters); ++LetterIndex)
	{
		UWidget* Letter = TitleRow->GetChildAt(LetterIndex);
		if (!Letter)
		{
			continue;
		}
		const UOverlay* LetterOverlay = Cast<UOverlay>(Letter);
		UImage* GlossImage = (LetterOverlay && LetterOverlay->GetChildrenCount() >= 2) ? Cast<UImage>(LetterOverlay->GetChildAt(1)) : nullptr;
		if (!GlossImage)
		{
			UE_LOG(LogTemp, Error, TEXT("[HQLevelUpCelebration] %s %d칸이 UOverlay[글자 Image, 광택 Image] 가 아님"), TitleRowName, LetterIndex);
		}
		LetterWidgets.Add(Letter);
		GlossWidgets.Add(GlossImage);
		// 공백 칸처럼 광택 머티리얼이 없는 그림은 nullptr — 그 칸은 광택을 켜지 않는다
		GlossMIDs.Add(GlossImage ? GlossImage->GetDynamicMaterial() : nullptr);
	}
	LetterOffsets.SetNumZeroed(LetterWidgets.Num());
	LetterWidths.Init(1.f, LetterWidgets.Num());
	StarOffsetsX.SetNumZeroed(StarWidgets.Num());

	RewardCards.Reset();
	const int32 FoundRows = RewardArea->GetChildrenCount();
	if (FoundRows != HQTune::RewardRowCount)
	{
		UE_LOG(LogTemp, Error, TEXT("[HQLevelUpCelebration] RewardArea 줄 %d개 — 계약은 %d줄"), FoundRows, HQTune::RewardRowCount);
	}
	for (int32 RowIndex = 0; RowIndex < FMath::Min(FoundRows, HQTune::RewardRowCount); ++RowIndex)
	{
		const UHorizontalBox* CardRow = Cast<UHorizontalBox>(RewardArea->GetChildAt(RowIndex));
		if (!CardRow)
		{
			UE_LOG(LogTemp, Error, TEXT("[HQLevelUpCelebration] RewardArea %d줄이 UHorizontalBox 가 아님"), RowIndex);
			continue;
		}
		if (CardRow->GetChildrenCount() != HQTune::CardsPerRow)
		{
			UE_LOG(LogTemp, Error, TEXT("[HQLevelUpCelebration] RewardArea %d줄 카드 %d장 — 계약은 %d장"), RowIndex, CardRow->GetChildrenCount(), HQTune::CardsPerRow);
		}
		for (int32 CardIndex = 0; CardIndex < FMath::Min(CardRow->GetChildrenCount(), HQTune::CardsPerRow); ++CardIndex)
		{
			if (UHQCelebrationRewardCardWidget* Card = Cast<UHQCelebrationRewardCardWidget>(CardRow->GetChildAt(CardIndex)))
			{
				RewardCards.Add(Card);
			}
			else
			{
				UE_LOG(LogTemp, Error, TEXT("[HQLevelUpCelebration] RewardArea %d줄 %d번이 UHQCelebrationRewardCardWidget 가 아님"), RowIndex, CardIndex);
			}
		}
	}
}

void UHQLevelUpCelebrationWidget::ApplyModeAndTexts()
{
	const ESlateVisibility Shown = ESlateVisibility::HitTestInvisible;
	const ESlateVisibility Gone = ESlateVisibility::Collapsed;

	// 장면 전체가 탭을 맨 뒤 BackgroundBtn 으로 흘려보내야 한다
	UWidget* const PassThroughWidgets[] = {
		SkyImage.Get(), WorldCanvas.Get(), TitleBloom.Get(), TitleRing.Get(), TitleSparkLayer.Get(),
		StarLayer.Get(), EyebrowText.Get(), Plaque.Get(), TouchToCloseText.Get() };
	for (UWidget* PassThrough : PassThroughWidgets)
	{
		PassThrough->SetVisibility(Shown);
	}

	TitleRowLevel->SetVisibility(bTitleMode ? Gone : Shown);
	TitleRowRank->SetVisibility(bTitleMode ? Shown : Gone);
	NumberClip->SetVisibility(bTitleMode ? Gone : Shown);
	PlaqueLvText->SetVisibility(bTitleMode ? Gone : Shown);
	NameClip->SetVisibility(bTitleMode ? Shown : Gone);

	EyebrowText->SetText(bTitleMode
		? NSLOCTEXT("HQCelebration", "EyebrowRank", "기업 등급이 올랐습니다")
		: NSLOCTEXT("HQCelebration", "EyebrowLevel", "본사 레벨업"));
	TouchToCloseText->SetText(NSLOCTEXT("HQCelebration", "TouchToClose", "화면을 터치하면 닫힙니다"));

	if (bTitleMode)
	{
		PlaqueNameOld->SetText(OldTitle);
		PlaqueNameNew->SetText(NewTitle);
	}
	else
	{
		PlaqueNumOld->SetText(FText::AsNumber(OldLevel, &FNumberFormattingOptions::DefaultNoGrouping()));
		PlaqueNumNew->SetText(FText::AsNumber(NewLevel, &FNumberFormattingOptions::DefaultNoGrouping()));
	}
}

void UHQLevelUpCelebrationWidget::ApplyRewardCards()
{
	namespace HQTune = HQLevelUpCelebrationDetail;

	VisibleCardCount = bTitleMode ? 0 : FMath::Min(RewardSlots.Num(), RewardCards.Num());
	if (!bTitleMode && RewardSlots.Num() > RewardCards.Num())
	{
		UE_LOG(LogTemp, Warning, TEXT("[HQLevelUpCelebration] Lv.%d 보상 %d칸 중 %d칸만 표시 — 카드 자리 부족"), NewLevel, RewardSlots.Num(), RewardCards.Num());
	}
	ApplyRewardRowShift(VisibleCardCount > HQTune::CardsPerRow);
	if (VisibleCardCount == 0)
	{
		RewardArea->SetVisibility(ESlateVisibility::Collapsed);
		return;
	}

	for (int32 CardIndex = 0; CardIndex < RewardCards.Num(); ++CardIndex)
	{
		UHQCelebrationRewardCardWidget* Card = RewardCards[CardIndex];
		if (CardIndex < VisibleCardCount)
		{
			Card->SetRewardSlot(RewardSlots[CardIndex]);
			Card->SetVisibility(ESlateVisibility::HitTestInvisible);
		}
		else
		{
			Card->SetVisibility(ESlateVisibility::Collapsed);
		}
	}
	for (int32 RowIndex = 0; RowIndex < RewardArea->GetChildrenCount(); ++RowIndex)
	{
		if (UWidget* CardRow = RewardArea->GetChildAt(RowIndex))
		{
			CardRow->SetVisibility(RowIndex * HQTune::CardsPerRow < VisibleCardCount ? ESlateVisibility::HitTestInvisible : ESlateVisibility::Collapsed);
		}
	}
	RewardArea->SetVisibility(ESlateVisibility::HitTestInvisible);
}

void UHQLevelUpCelebrationWidget::ApplyRewardRowShift(bool bTwoRows)
{
	namespace HQTune = HQLevelUpCelebrationDetail;

	// 위치 이동은 슬롯으로 — 렌더 이동은 매 프레임 등장 연출이 덮어쓴다
	UCanvasPanelSlot* PlaqueCanvasSlot = Cast<UCanvasPanelSlot>(Plaque->Slot);
	UCanvasPanelSlot* RewardCanvasSlot = Cast<UCanvasPanelSlot>(RewardArea->Slot);
	if (!PlaqueCanvasSlot || !RewardCanvasSlot)
	{
		UE_LOG(LogTemp, Error, TEXT("[HQLevelUpCelebration] Plaque·RewardArea 가 CanvasPanel 직속이 아님 — 두 줄 보상 올리기 생략"));
		return;
	}
	if (!bRewardSlotBaseCached)
	{
		PlaqueSlotBase = PlaqueCanvasSlot->GetPosition();
		RewardAreaSlotBase = RewardCanvasSlot->GetPosition();
		bRewardSlotBaseCached = true;
	}
	const FVector2D RowLift(0.f, bTwoRows ? -HQTune::TwoRowLift : 0.f);
	PlaqueCanvasSlot->SetPosition(PlaqueSlotBase + RowLift);
	RewardCanvasSlot->SetPosition(RewardAreaSlotBase + RowLift);
}

void UHQLevelUpCelebrationWidget::ApplyMotionPivots()
{
	namespace HQFx = HQTowerClimbFx;
	namespace HQTune = HQLevelUpCelebrationDetail;

	// 카메라 기준점 = 화면 가운데 · 지면선
	WorldCanvas->SetRenderTransformPivot(FVector2D(0.5f, HQFx::GroundY / HQFx::VirtualH));
	// 눌림 기준 = 빌딩 아래(지면). TowerRoot 아래 변이 지면선이어야 한다
	TowerRoot->SetRenderTransformPivot(FVector2D(0.5f, 1.f));
	HQTune::SetPivots(LetterWidgets, FVector2D(0.5f, HQTune::LetterSquashPivotY));
	// 불꽃 줄기는 앞 끝(오른쪽 가운데)을 축으로 돈다
	HQTune::SetPivots(SparkWidgets, FVector2D(1.f, 0.5f));
	HQTune::SetPivots(TitleSparkWidgets, FVector2D(1.f, 0.5f));
	HQTune::SetPivots(DustWidgets, FVector2D(0.5f, 0.5f));
	HQTune::SetPivots(StarWidgets, FVector2D(0.5f, 0.5f));
}

void UHQLevelUpCelebrationWidget::NativeTick(const FGeometry& MyGeometry, float InDeltaTime)
{
	Super::NativeTick(MyGeometry, InDeltaTime);

	if (!bSceneReady)
	{
		return;
	}

	const float FrozenAt = HQLevelUpCelebrationDetail::GetFreezeAt();
	const bool bFrozen = FrozenAt >= 0.f;
	if (bFrozen)
	{
		IntroTimer = FrozenAt;
		bWhooshPlayed = true;
		bLandPlayed = true;
		bFanfarePlayed = true;
	}
	else
	{
		IntroTimer += FMath::Min(InDeltaTime, HQLevelUpCelebrationDetail::MaxTickStep);
		PlayDueSounds(IntroTimer);
	}

	if (bFrozen || !bSettled)
	{
		DrawFrame(IntroTimer);
		bSettled = !bFrozen && IntroTimer >= HQTowerClimbFx::SettleAt(Timeline);
		return;
	}
	TouchToCloseText->SetRenderOpacity(bReduceMotion
		? HQTowerClimbFx::ReducedTouchOpacity(Timeline, IntroTimer)
		: HQTowerClimbFx::TouchOpacity(Timeline, IntroTimer));
}

void UHQLevelUpCelebrationWidget::DrawFrame(float T)
{
	namespace HQFx = HQTowerClimbFx;
	namespace HQTune = HQLevelUpCelebrationDetail;

	const HQFx::FClimbTimeline& TL = Timeline;
	const float SceneAlpha = bReduceMotion ? HQFx::ReducedFade(T) : 1.f;
	const float ImpactAge = T - TL.Impact;
	const float LandAge = T - TL.LastLand;

	// ----- 밤하늘·도시 -----
	SkyImage->SetRenderOpacity(HQFx::SkyOpacity(T));
	const float CityAlpha = HQFx::CityOpacity(T);
	CityGlow->SetRenderOpacity(CityAlpha);
	NeighborLayer->SetRenderOpacity(CityAlpha);

	// ----- 카메라: 월드 전체를 옮기고 줄인다. 흔들림도 월드에만 -----
	const HQFx::FCameraPose CamPose = HQFx::CameraAt(TL, T);
	const FVector2D ShakeOffset = HQFx::Shake(ImpactAge, HQFx::ImpactShake);
	WorldCanvas->SetRenderTransform(FWidgetTransform(
		FVector2D(ShakeOffset.X, CamPose.OffsetY + ShakeOffset.Y),
		FVector2D(CamPose.Scale, CamPose.Scale), FVector2D::ZeroVector, 0.f));
	WorldCanvas->SetRenderOpacity(SceneAlpha);

	// ----- 빌딩·새 층 -----
	TowerRoot->SetRenderScale(FVector2D(1.f, HQFx::Squash(ImpactAge, HQFx::TowerSquashAmp)));
	Scaffold->SetRenderOpacity(T < TL.Impact ? 1.f : 0.f);
	TopPiece->SetRenderOpacity(HQFx::IsTopPieceVisible(TL, T) ? 1.f : 0.f);
	TopPiece->SetRenderTranslation(FVector2D(0.f, HQFx::TopPieceOffsetY(TL, T)));
	for (int32 WindowIndex = 0; WindowIndex < NewWindowWidgets.Num(); ++WindowIndex)
	{
		NewWindowWidgets[WindowIndex]->SetRenderOpacity(HQFx::WindowAlpha(TL, T, WindowIndex));
	}
	const HQFx::FBeaconPose BeaconPose = HQFx::BeaconAt(TL, T);
	if (BeaconPose.bOn != bBeaconLit)
	{
		bBeaconLit = BeaconPose.bOn;
		Beacon->SetColorAndOpacity(bBeaconLit ? HQTune::BeaconOnColor() : HQTune::BeaconOffColor());
	}
	BeaconGlow->SetRenderOpacity(BeaconPose.GlowOpacity);
	BeaconGlow->SetRenderScale(FVector2D(BeaconPose.GlowScale, BeaconPose.GlowScale));

	// ----- 착지 먼지·불꽃 (월드 좌표, 원점 = 새 층 자리 아래 변) -----
	const FVector2D ImpactOrigin(HQTune::ImpactOriginX, HQFx::SlotY);
	for (int32 DustIndex = 0; DustIndex < DustWidgets.Num(); ++DustIndex)
	{
		HQTune::ApplyParticle(DustWidgets[DustIndex],
			HQFx::DustAt(DustIndex, ImpactAge, ImpactOrigin, HQTune::ImpactContactW, HQTune::ImpactStrength, HQTune::ImpactSeed), false);
	}
	for (int32 SparkIndex = 0; SparkIndex < SparkWidgets.Num(); ++SparkIndex)
	{
		HQTune::ApplyParticle(SparkWidgets[SparkIndex],
			HQFx::SparkAt(SparkIndex, ImpactAge, ImpactOrigin, HQTune::ImpactContactW, HQTune::ImpactStrength, HQTune::ImpactSeed), true);
	}

	// ----- 제목 글자: 한 글자씩 떨어져 박힌다 (세로 눌림은 1 이하) -----
	for (int32 LetterIndex = 0; LetterIndex < LetterWidgets.Num(); ++LetterIndex)
	{
		const HQFx::FLetterPose LetterPose = HQFx::LetterAt(TL, T, LetterIndex, HQTune::bLetterByLetter);
		UWidget* Letter = LetterWidgets[LetterIndex];
		Letter->SetRenderOpacity(LetterPose.bVisible ? SceneAlpha : 0.f);
		Letter->SetRenderTransform(FWidgetTransform(FVector2D(0.f, LetterPose.OffsetY),
			FVector2D(1.f, LetterPose.ScaleY), FVector2D::ZeroVector, 0.f));
	}

	// ----- 광택 한 번: 줄 전체를 지나가는 띠를 글자마다 자기 UV 로 바꿔 넣는다 -----
	const bool bGlossNow = HQFx::GlossActive(TL, T) && EnsureTitleRowMetrics();
	if (bGlossNow != bGlossShown)
	{
		bGlossShown = bGlossNow;
		for (int32 GlossIndex = 0; GlossIndex < GlossWidgets.Num(); ++GlossIndex)
		{
			if (GlossWidgets[GlossIndex] && GlossMIDs[GlossIndex])
			{
				GlossWidgets[GlossIndex]->SetRenderOpacity(bGlossNow ? 1.f : 0.f);
			}
		}
	}
	if (bGlossNow)
	{
		const float SweepX = HQFx::GlossSweep01(TL, T) * TitleRowWidth;
		for (int32 GlossIndex = 0; GlossIndex < GlossMIDs.Num(); ++GlossIndex)
		{
			if (UMaterialInstanceDynamic* GlossMID = GlossMIDs[GlossIndex])
			{
				GlossMID->SetScalarParameterValue(HQTune::GlossBandXParam, (SweepX - LetterOffsets[GlossIndex]) / LetterWidths[GlossIndex]);
			}
		}
	}

	// ----- 착지 펑: 빛 번짐 + 고리 + 불꽃 -----
	const HQFx::FBurst Burst = HQFx::BurstAt(TL, T);
	TitleBloom->SetRenderOpacity(Burst.BloomOpacity);
	TitleBloom->SetRenderScale(FVector2D(Burst.BloomScale, Burst.BloomScale));
	TitleRing->SetRenderOpacity(Burst.RingOpacity);
	TitleRing->SetRenderScale(FVector2D(Burst.RingScale, Burst.RingScale));
	const FVector2D TitleBurstOrigin(0.f, HQTune::TitleBurstOriginY);
	for (int32 SparkIndex = 0; SparkIndex < TitleSparkWidgets.Num(); ++SparkIndex)
	{
		HQTune::ApplyParticle(TitleSparkWidgets[SparkIndex],
			HQFx::SparkAt(SparkIndex, LandAge, TitleBurstOrigin, HQTune::TitleContactW, HQTune::TitleBurstStrength, HQTune::TitleBurstSeed), true);
	}

	// ----- 반짝이 별: 제목 줄 폭 비율 자리 -----
	for (int32 StarIndex = 0; StarIndex < StarWidgets.Num(); ++StarIndex)
	{
		UWidget* Star = StarWidgets[StarIndex];
		const HQFx::FStarPose StarPose = HQFx::StarAt(TL, T, StarIndex);
		if (StarPose.Opacity > 0.f && EnsureTitleRowMetrics())
		{
			Star->SetRenderOpacity(StarPose.Opacity);
			Star->SetRenderTransform(FWidgetTransform(
				FVector2D(StarOffsetsX[StarIndex], HQTune::TitleRowTop + HQTune::StarRowFracY[StarIndex] * HQTune::TitleRowHeight),
				FVector2D(StarPose.Scale, StarPose.Scale), FVector2D::ZeroVector, StarPose.AngleDeg));
		}
		else if (Star->GetRenderOpacity() > 0.f)
		{
			Star->SetRenderOpacity(0.f);
		}
	}

	// ----- 위 작은 글 · 명판 · 숫자/이름 넘김 -----
	const HQFx::FFade EyebrowFade = HQFx::EyebrowAt(TL, T);
	EyebrowText->SetRenderOpacity(EyebrowFade.Opacity * SceneAlpha);
	EyebrowText->SetRenderTranslation(FVector2D(0.f, EyebrowFade.OffsetY));

	const HQFx::FFade PlaqueFade = HQFx::PlaqueAt(TL, T);
	Plaque->SetRenderOpacity(PlaqueFade.Opacity * SceneAlpha);
	Plaque->SetRenderTranslation(FVector2D(0.f, PlaqueFade.OffsetY));

	const HQFx::FRoll RollPose = HQFx::RollAt(TL, T);
	UCommonTextBlock* RollOld = bTitleMode ? PlaqueNameOld.Get() : PlaqueNumOld.Get();
	UCommonTextBlock* RollNew = bTitleMode ? PlaqueNameNew.Get() : PlaqueNumNew.Get();
	RollOld->SetRenderTranslation(FVector2D(0.f, RollPose.OldOffsetY));
	RollOld->SetRenderOpacity(RollPose.OldOpacity);
	RollNew->SetRenderTranslation(FVector2D(0.f, RollPose.NewOffsetY));
	RollNew->SetRenderOpacity(RollPose.bNewVisible ? 1.f : 0.f);

	// ----- 보상 카드 · 닫기 안내 -----
	for (int32 CardIndex = 0; CardIndex < VisibleCardCount; ++CardIndex)
	{
		const HQFx::FFade CardFade = HQFx::RewardCardAt(TL, T, CardIndex);
		UHQCelebrationRewardCardWidget* Card = RewardCards[CardIndex];
		Card->SetRenderOpacity(CardFade.Opacity * SceneAlpha);
		Card->SetRenderTranslation(FVector2D(0.f, CardFade.OffsetY));
	}
	TouchToCloseText->SetRenderOpacity(bReduceMotion ? HQFx::ReducedTouchOpacity(TL, T) : HQFx::TouchOpacity(TL, T));
}

bool UHQLevelUpCelebrationWidget::EnsureTitleRowMetrics()
{
	namespace HQTune = HQLevelUpCelebrationDetail;

	if (bTitleRowMetricsReady)
	{
		return true;
	}
	const UHorizontalBox* TitleRow = GetActiveTitleRow();
	if (LetterWidgets.Num() == 0)
	{
		return false;
	}
	const FGeometry& RowGeo = TitleRow->GetCachedGeometry();
	if (RowGeo.GetLocalSize().X <= 1.0)
	{
		return false;
	}

	// 줄 폭 = 줄 상자(글자 advance 합) — 시안 별·광택 기준과 같다. 글자 그림 칸은 테만큼 줄 밖으로 넘친다
	TitleRowWidth = static_cast<float>(RowGeo.GetLocalSize().X);
	for (int32 LetterIndex = 0; LetterIndex < LetterWidgets.Num(); ++LetterIndex)
	{
		const FGeometry& LetterGeo = LetterWidgets[LetterIndex]->GetCachedGeometry();
		LetterOffsets[LetterIndex] = static_cast<float>(RowGeo.AbsoluteToLocal(LetterGeo.GetAbsolutePosition()).X);
		LetterWidths[LetterIndex] = FMath::Max(static_cast<float>(LetterGeo.GetLocalSize().X), 1.f);
	}

	const FGeometry& StarGeo = StarLayer->GetCachedGeometry();
	for (int32 StarIndex = 0; StarIndex < StarOffsetsX.Num(); ++StarIndex)
	{
		const FVector2D StarAbs = RowGeo.LocalToAbsolute(FVector2D(HQTune::StarRowFracX[StarIndex] * TitleRowWidth, 0.f));
		StarOffsetsX[StarIndex] = static_cast<float>(StarGeo.AbsoluteToLocal(StarAbs).X - StarGeo.GetLocalSize().X * 0.5);
	}

	for (int32 GlossIndex = 0; GlossIndex < GlossMIDs.Num(); ++GlossIndex)
	{
		if (UMaterialInstanceDynamic* GlossMID = GlossMIDs[GlossIndex])
		{
			GlossMID->SetScalarParameterValue(HQTune::GlossBandHalfWParam, HQTune::GlossBandHalfOfRow * TitleRowWidth / LetterWidths[GlossIndex]);
		}
	}

	bTitleRowMetricsReady = true;
	return true;
}

UHorizontalBox* UHQLevelUpCelebrationWidget::GetActiveTitleRow() const
{
	return bTitleMode ? TitleRowRank.Get() : TitleRowLevel.Get();
}

void UHQLevelUpCelebrationWidget::OnBackgroundClicked()
{
	if (IsCloseRequested())
	{
		return;
	}
	// 바인딩이 깨졌거나 시각을 고정한 개발 모드에선 건너뛰기가 의미 없다 — 바로 닫는다
	if (!bSceneReady || HQLevelUpCelebrationDetail::GetFreezeAt() >= 0.f)
	{
		CloseWithAnimation();
		return;
	}

	switch (HQTowerClimbFx::ResolveTap(IntroTimer, Timeline.TouchAt, LastSkipTime))
	{
	case HQTowerClimbFx::ETapResult::SkipToEnd:
		SkipToEnd();
		break;
	case HQTowerClimbFx::ETapResult::Close:
		CloseWithAnimation();
		break;
	case HQTowerClimbFx::ETapResult::Ignore:
		break;
	}
}

void UHQLevelUpCelebrationWidget::SkipToEnd()
{
	IntroTimer = Timeline.TouchAt;
	LastSkipTime = IntroTimer;
	// 건너뛴 구간의 올라가기·착지 소리는 버리고, 아직 안 난 축하음만 이 순간 1번 낸다(본사 창은 축하음을 내지 않는다)
	bWhooshPlayed = true;
	bLandPlayed = true;
	if (!bFanfarePlayed)
	{
		bFanfarePlayed = true;
		if (USoundManagerSubsystem* SoundMgr = GetSoundManager())
		{
			SoundMgr->PlayUISound(CGUISoundTags::RewardCompanyLevelUp);
		}
	}
	bSettled = false;
	DrawFrame(IntroTimer);
}

void UHQLevelUpCelebrationWidget::ResumeAtEnd()
{
	IntroTimer = HQTowerClimbFx::ResumeTimeAfterCover(Timeline, IntroTimer);
	bWhooshPlayed = true;
	bLandPlayed = true;
	bFanfarePlayed = true;
	bSettled = false;
	DrawFrame(IntroTimer);
}

void UHQLevelUpCelebrationWidget::PlayDueSounds(float T)
{
	namespace HQTune = HQLevelUpCelebrationDetail;

	const float FanfareAt = bReduceMotion ? 0.f : Timeline.LastLand;
	const bool bWhooshDue = !bWhooshPlayed && T >= Timeline.ClimbStart;
	const bool bLandDue = !bLandPlayed && T >= Timeline.Impact;
	const bool bFanfareDue = !bFanfarePlayed && T >= FanfareAt;
	if (!bWhooshDue && !bLandDue && !bFanfareDue)
	{
		return;
	}

	USoundManagerSubsystem* SoundMgr = GetSoundManager();
	if (bWhooshDue)
	{
		bWhooshPlayed = true;
		if (SoundMgr) SoundMgr->PlaySoundWithDuration(HQTune::WhooshSoundId, HQTune::WhooshMaxDuration);
	}
	if (bLandDue)
	{
		bLandPlayed = true;
		if (SoundMgr) SoundMgr->PlaySound(HQTune::LandSoundId);
	}
	if (bFanfareDue)
	{
		bFanfarePlayed = true;
		if (SoundMgr) SoundMgr->PlayUISound(CGUISoundTags::RewardCompanyLevelUp);
	}
}

USoundManagerSubsystem* UHQLevelUpCelebrationWidget::GetSoundManager() const
{
	const UGameInstance* GI = GetGameInstance();
	return GI ? GI->GetSubsystem<USoundManagerSubsystem>() : nullptr;
}

UWidget* UHQLevelUpCelebrationWidget::GetCloseTargetWidget() const
{
	if (!IsActivated())
	{
		return nullptr;
	}
	if (!bSceneReady)
	{
		return BackgroundBtn.Get();
	}
	if (HQTowerClimbFx::ResolveTap(IntroTimer, Timeline.TouchAt, LastSkipTime) != HQTowerClimbFx::ETapResult::Close)
	{
		return nullptr;
	}
	// 글자가 탭을 먹으면 아래 버튼이 못 받는다 — 그때는 전체 화면 버튼을 그대로 짚는다
	const ESlateVisibility TouchVis = TouchToCloseText->GetVisibility();
	const bool bTextPassesTap = TouchVis == ESlateVisibility::HitTestInvisible || TouchVis == ESlateVisibility::SelfHitTestInvisible;
	return bTextPassesTap ? static_cast<UWidget*>(TouchToCloseText.Get()) : static_cast<UWidget*>(BackgroundBtn.Get());
}
