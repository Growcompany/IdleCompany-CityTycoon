#include "UI/Panel/WorkstationPromotionWidget.h"

#include "CommonTextBlock.h"
#include "Components/Button.h"
#include "Components/Image.h"
#include "Components/Overlay.h"
#include "Engine/Texture2D.h"
#include "Core/CGGameInstance.h"
#include "Manager/TableManagerSubsystem.h"
#include "Player/MainMapPlayerController.h"
#include "UI/Element/Effects/ScoreOrbContainerWidget.h"

void UWorkstationPromotionWidget::SetPromotionInfo(int32 OldGradeNumber, int32 NewGradeNumber,
	const FText& EquipmentChange,
	float GradeSpeedDeltaPercentPoints, TSoftObjectPtr<UTexture2D> NewGradeImage)
{
	CachedOldTitle = FText::Format(NSLOCTEXT("WorkstationPromotion", "GradeNumber", "{0}등급"), OldGradeNumber);
	CachedNewTitle = FText::Format(NSLOCTEXT("WorkstationPromotion", "GradeNumber", "{0}등급"), NewGradeNumber);
	CachedEquipmentChange = EquipmentChange;
	CachedGradeSpeedDeltaPercentPoints = GradeSpeedDeltaPercentPoints;
	CachedGradeImage = MoveTemp(NewGradeImage);
}

void UWorkstationPromotionWidget::NativeOnActivated()
{
	Super::NativeOnActivated();

	// 배경 클릭 바인딩
	if (BackgroundBtn)
	{
		BackgroundBtn->OnClicked.AddDynamic(this, &UWorkstationPromotionWidget::OnBackgroundClicked);
	}

	// 텍스트 설정 ― WBP baked 문구는 레벨업용이라 매번 다시 주입한다 (인스턴스 재사용)
	if (OldLevelText)
		OldLevelText->SetText(CachedOldTitle);
	if (NewLevelText)
		NewLevelText->SetText(CachedNewTitle);
	if (TouchToCloseText)
		TouchToCloseText->SetText(FText::FromString(TEXT("화면을 터치하면 닫힙니다")));

	// 스파클 팝 텍스처 주입 — DT_UIVFXTexture 단일 진실 (WBP엔 빈 Image만 배치)
	if (UTableManagerSubsystem* TableMgr = GetGameInstance() ? GetGameInstance()->GetSubsystem<UTableManagerSubsystem>() : nullptr)
	{
		TableMgr->ApplyUIVFXTexture(TEXT("SparkleMain"), SparkleA);
		TableMgr->ApplyUIVFXTexture(TEXT("SparkleSub"), SparkleB);
		TableMgr->ApplyUIVFXTexture(TEXT("SparkleMain"), SparkleC);
	}

	// 비인터랙티브 위젯 히트 테스트 무시 (BackgroundBtn 클릭 통과)
	auto SetHitTestInvisible = [](UWidget* W) {
		if (W) W->SetVisibility(ESlateVisibility::SelfHitTestInvisible);
	};
	SetHitTestInvisible(RayEffectImage);
	SetHitTestInvisible(TitleContainer);
	SetHitTestInvisible(GlowImage);
	SetHitTestInvisible(GlowSmallImage);
	SetHitTestInvisible(RaySubImage);
	SetHitTestInvisible(SparkelsImage);
	if (LevelRow) LevelRow->SetVisibility(ESlateVisibility::HitTestInvisible);

	// 초기 상태: 컨테이너만 투명 (자식까지 0이면 이중 투명)
	LerpOpacity(RayEffectImage, 0.f);
	LerpOpacity(TitleContainer, 0.f);
	LerpOpacity(LevelRow, 0.f);
	LerpOpacity(RewardPlate, 0.f);
	LerpOpacity(TouchToCloseText, 0.f);

	// 플래시: 즉시 번쩍
	if (FlashOverlay)
	{
		FlashOverlay->SetRenderOpacity(1.f);
		FlashOverlay->SetVisibility(ESlateVisibility::SelfHitTestInvisible);
	}

	// VFX 레이어 초기화
	LerpOpacity(GlowImage, 0.f);
	LerpOpacity(GlowSmallImage, 0.f);
	LerpOpacity(RaySubImage, 0.f);
	LerpOpacity(SparkelsImage, 0.f);
	// 쓰지 않는 샤인 층 — WBP 기본값이 보이는 상태라 접는다
	if (ShineImage)
		ShineImage->SetVisibility(ESlateVisibility::Collapsed);

	for (UImage* Sparkle : { SparkleA, SparkleB, SparkleC })
	{
		if (Sparkle)
		{
			Sparkle->SetVisibility(ESlateVisibility::SelfHitTestInvisible);
			Sparkle->SetRenderScale(FVector2D(0.f, 0.f));
			Sparkle->SetRenderOpacity(0.f);
		}
	}

	// 연출 상태 초기화
	IntroTimer = 0.f;
	RayRotation = 0.f;
	RaySubRotation = 0.f;
	SparkelsRotation = 0.f;
	bIntroComplete = false;
	bMedalPunchFired = false;

	// 타이틀 컨테이너 스케일 준비 (0.2초 후 시작하므로 여기선 대기)
	if (TitleContainer)
		TitleContainer->SetRenderScale(FVector2D(0.5f, 0.5f));

	RevealElapsed = 0.f;
	if (BackgroundBtn)
	{
		BackgroundBtn->SetIsEnabled(false);
	}
	if (EyebrowText)
	{
		EyebrowText->SetText(NSLOCTEXT("WorkstationPromotion", "Eyebrow", "책상을 강화했습니다"));
	}
	if (LevelUpTitleText)
	{
		LevelUpTitleText->SetText(NSLOCTEXT("WorkstationPromotion", "Headline", "UPGRADE!"));
	}
	if (RewardDescText)
	{
		RewardDescText->SetText(CachedEquipmentChange);
	}
	if (RewardPlate)
	{
		RewardPlate->SetVisibility(CachedEquipmentChange.IsEmpty()
			? ESlateVisibility::Collapsed : ESlateVisibility::SelfHitTestInvisible);
	}
	if (EffectDeltaText)
	{
		EffectDeltaText->SetText(FText::Format(
			NSLOCTEXT("WorkstationPromotion", "SpeedDelta", "작업 속도 +{0}%p"),
			FText::AsNumber(CachedGradeSpeedDeltaPercentPoints)));
	}
	if (RetainedNoteText)
	{
		// 두 문장을 한 줄씩 ― 자동 줄바꿈이면 끝 두 글자만 다음 줄로 떨어진다
		RetainedNoteText->SetText(NSLOCTEXT("WorkstationPromotion", "RetainedEffects",
			"세 항목의 누적 효과는 유지됩니다.\n항목 레벨은 Lv.1부터 다시 강화할 수 있습니다."));
	}
	if (MedalBox)
	{
		MedalBox->SetVisibility(ESlateVisibility::Collapsed);
	}
	if (PromotionImage)
	{
		UTexture2D* GradeTexture = CachedGradeImage.LoadSynchronous();
		if (GradeTexture)
		{
			FSlateBrush Brush = PromotionImage->GetBrush();
			Brush.SetResourceObject(GradeTexture);
			const float LongEdge = FMath::Max(GradeTexture->GetSizeX(), GradeTexture->GetSizeY());
			const FVector2D ImageSize = LongEdge > 0.f
				? FVector2D(GradeTexture->GetSizeX(), GradeTexture->GetSizeY()) * (520.f / LongEdge)
				: FVector2D(520.f, 520.f);
			Brush.ImageSize = ImageSize;
			PromotionImage->SetBrush(Brush);
			PromotionImage->SetDesiredSizeOverride(ImageSize);
			PromotionImage->SetVisibility(ESlateVisibility::SelfHitTestInvisible);
			PromotionImage->SetRenderTransformPivot(FVector2D(0.5f, 0.5f));
			PromotionImage->SetRenderScale(FVector2D(0.72f, 0.72f));
			PromotionImage->SetRenderOpacity(0.f);
		}
		else
		{
			PromotionImage->SetVisibility(ESlateVisibility::Collapsed);
			UE_LOG(LogTemp, Warning, TEXT("[WorkstationPromotion] Grade image is missing for %s"),
				*CachedGradeImage.ToSoftObjectPath().ToString());
		}
	}
}

void UWorkstationPromotionWidget::NativeOnDeactivated()
{
	if (UCGGameInstance* GameInstance = Cast<UCGGameInstance>(GetGameInstance()))
	{
		if (AMainMapPlayerController* PC = Cast<AMainMapPlayerController>(GameInstance->GetCurrentPlayerController()))
		{
			if (PC->GetCurrentInputMode() == EInputMode::UI)
			{
				PC->GoToNormalMode();
			}
		}
	}
	if (BackgroundBtn)
	{
		BackgroundBtn->SetIsEnabled(true);
		BackgroundBtn->OnClicked.RemoveDynamic(this, &UWorkstationPromotionWidget::OnBackgroundClicked);
	}

	Super::NativeOnDeactivated();
}

void UWorkstationPromotionWidget::NativeTick(const FGeometry& MyGeometry, float InDeltaTime)
{
	Super::NativeTick(MyGeometry, InDeltaTime);

	// 구간은 [시작, 끝]이 이번 프레임 [이전 시각, 현재 시각]과 겹치면 그린다 — 히치로 끝을 건너뛰어도 끝값이 한 번은 들어간다
	const float PrevIntroTimer = IntroTimer;
	IntroTimer += InDeltaTime;

	// ===== 상시 회전/펄스 (VFX 레이어) =====

	// Ray 메인 회전 — 느릴수록 웅장 (25는 어지러움 실측)
	RayRotation += InDeltaTime * 9.f;
	if (RayEffectImage)
		RayEffectImage->SetRenderTransformAngle(RayRotation);

	// Ray 서브 반대 회전 — 저알파 깔개용 미세 역회전 (빠르면 barber-pole 간섭)
	RaySubRotation -= InDeltaTime * 4.f;
	if (RaySubImage)
		RaySubImage->SetRenderTransformAngle(RaySubRotation);

	// Sparkels 느린 회전
	SparkelsRotation += InDeltaTime * 5.f;
	if (SparkelsImage)
		SparkelsImage->SetRenderTransformAngle(SparkelsRotation);

	// Glow 펄스
	if (GlowImage)
	{
		float S = 1.05f + 0.15f * FMath::Sin(IntroTimer * 2.f);
		GlowImage->SetRenderScale(FVector2D(S, S));
	}
	if (GlowSmallImage)
	{
		float S = 0.975f + 0.125f * FMath::Sin(IntroTimer * 2.5f + 1.f);
		GlowSmallImage->SetRenderScale(FVector2D(S, S));
	}

	// ===== VFX 페이드인 타임라인 =====

	// 0.0~0.4s: Glow, RaySub, Sparkels 페이드인
	if (PrevIntroTimer <= 0.4f)
	{
		float T = FMath::Clamp(IntroTimer / 0.4f, 0.f, 1.f);
		LerpOpacity(GlowImage, T * 0.6f);
		LerpOpacity(RaySubImage, T * 0.5f);
		LerpOpacity(SparkelsImage, T * 0.7f);
	}

	// 0.1~0.4s: GlowSmall 페이드인
	if (IntroTimer >= 0.1f && PrevIntroTimer <= 0.4f)
	{
		float T = FMath::Clamp((IntroTimer - 0.1f) / 0.3f, 0.f, 1.f);
		LerpOpacity(GlowSmallImage, T * 0.8f);
	}

	// ===== 기존 연출 타임라인 =====

	// 0.0~0.2s: 플래시 페이드아웃
	if (FlashOverlay && IntroTimer <= 0.2f)
	{
		float Alpha = FMath::Clamp(1.f - (IntroTimer / 0.2f), 0.f, 1.f);
		FlashOverlay->SetRenderOpacity(Alpha);
	}
	else if (FlashOverlay && IntroTimer > 0.2f)
	{
		FlashOverlay->SetRenderOpacity(0.f);
		FlashOverlay->SetVisibility(ESlateVisibility::Collapsed);
	}

	// 0.0~0.4s: Ray 페이드인
	if (PrevIntroTimer <= 0.4f)
	{
		float Alpha = FMath::Clamp(IntroTimer / 0.4f, 0.f, 1.f);
		LerpOpacity(RayEffectImage, Alpha);
	}

	// 0.2~0.6s: 타이틀 컨테이너 (리본+텍스트) — 아래에서 떠오르며 스케일 바운스
	if (IntroTimer >= 0.2f && PrevIntroTimer <= 0.6f)
	{
		float T = FMath::Clamp((IntroTimer - 0.2f) / 0.4f, 0.f, 1.f);
		LerpOpacity(TitleContainer, FMath::Min(T * 2.f, 1.f));

		// Y 오프셋: +60 → 0 (아래에서 위로 떠오름)
		float EasedT = FWidgetAnimationUtils::EaseOutBack(T);
		float OffsetY = FMath::Lerp(60.f, 0.f, EasedT);

		// 스케일: 0.5 → 1.15 → 1.0 (바운스)
		float Scale;
		if (T < 0.4f)
		{
			float HalfT = T / 0.4f;
			Scale = FMath::Lerp(0.5f, 1.15f, FWidgetAnimationUtils::EaseOutQuad(HalfT));
		}
		else
		{
			float HalfT = (T - 0.4f) / 0.6f;
			Scale = FMath::Lerp(1.15f, 1.0f, FWidgetAnimationUtils::EaseOutBack(HalfT));
		}

		if (TitleContainer)
		{
			TitleContainer->SetRenderTranslation(FVector2D(0.f, OffsetY));
			TitleContainer->SetRenderScale(FVector2D(Scale, Scale));
		}
	}

	// 0.4~0.7s: 레벨 행 등장
	if (IntroTimer >= 0.4f && PrevIntroTimer <= 0.7f)
	{
		float Alpha = FMath::Clamp((IntroTimer - 0.4f) / 0.3f, 0.f, 1.f);
		LerpOpacity(LevelRow, Alpha);
	}

	// 0.7~1.0s: 보상 플레이트 등장 (빈 보상 = Collapsed 유지)
	if (IntroTimer >= 0.7f && PrevIntroTimer <= 1.0f)
	{
		float Alpha = FMath::Clamp((IntroTimer - 0.7f) / 0.3f, 0.f, 1.f);
		if (RewardPlate && RewardPlate->GetVisibility() != ESlateVisibility::Collapsed)
			LerpOpacity(RewardPlate, Alpha);
	}

	// 0.6s: 새 등급 스케일 펀치
	if (!bMedalPunchFired && IntroTimer >= 0.6f)
	{
		bMedalPunchFired = true;
		MedalPunchAnim.Start(1.25f, 0.25f);
		if (UScoreOrbContainerWidget* Confetti = Cast<UScoreOrbContainerWidget>(GetWidgetFromName(TEXT("ConfettiLayer"))))
			Confetti->PlayConfettiBurst(48, 0.4f, EConfettiStyle::MedalBurst);
	}
	if (MedalPunchAnim.IsPlaying())
	{
		// 유니티 빌드에서 GachaReveal 익명 네임스페이스 PunchScale 과 셰도잉(C4459) — 구체 이름 사용
		const float MedalScale = MedalPunchAnim.Tick(InDeltaTime);
		if (NewLevelText) NewLevelText->SetRenderScale(FVector2D(MedalScale, MedalScale));
	}

	// 스파클 팝 3연타
	DriveSparklePop(SparkleA, 0.5f);
	DriveSparklePop(SparkleB, 0.7f);
	DriveSparklePop(SparkleC, 0.9f);

	// 1.2s: 터치 안내 등장 + 등장 완료
	if (!bIntroComplete && IntroTimer >= 1.2f)
	{
		bIntroComplete = true;
	}

	// 등장 완료 후: 터치 안내 투명도 펄스 (0.3 ~ 1.0 사이 반복)
	if (bIntroComplete && TouchToCloseText)
	{
		float Pulse = 0.65f + 0.35f * FMath::Sin((IntroTimer - 1.2f) * 3.f);
		TouchToCloseText->SetRenderOpacity(Pulse);
	}

	RevealElapsed += InDeltaTime;

	if (PromotionImage && PromotionImage->GetVisibility() != ESlateVisibility::Collapsed)
	{
		const float Arrival = FMath::Clamp((RevealElapsed - 0.33f) / 0.43f, 0.f, 1.f);
		const float Punch = 1.f + 0.065f * FMath::Sin(Arrival * PI);
		const float Scale = FMath::Lerp(0.72f, 1.f, FMath::InterpEaseOut(0.f, 1.f, Arrival, 3.f)) * Punch;
		PromotionImage->SetRenderScale(FVector2D(Scale, Scale));
		PromotionImage->SetRenderOpacity(Arrival);
	}
	if (BackgroundBtn && RevealElapsed >= 1.3f && !BackgroundBtn->GetIsEnabled())
	{
		BackgroundBtn->SetIsEnabled(true);
	}
}

UWidget* UWorkstationPromotionWidget::GetCloseTargetWidget() const
{
	if (!bIntroComplete)
	{
		return nullptr;
	}
	// 글자가 탭을 먹으면 아래 버튼이 못 받는다 — 그때는 전체 화면 버튼을 그대로 짚는다
	const bool bTextPassesTap = TouchToCloseText
		&& (TouchToCloseText->GetVisibility() == ESlateVisibility::HitTestInvisible
			|| TouchToCloseText->GetVisibility() == ESlateVisibility::SelfHitTestInvisible);
	return bTextPassesTap ? static_cast<UWidget*>(TouchToCloseText) : static_cast<UWidget*>(BackgroundBtn);
}

void UWorkstationPromotionWidget::OnBackgroundClicked()
{
	if (!bIntroComplete) return;

	CloseWithAnimation();
}

void UWorkstationPromotionWidget::DriveSparklePop(UImage* Sparkle, float StartTime) const
{
	if (!Sparkle) return;

	const float T = (IntroTimer - StartTime) / 0.5f;
	if (T < 0.f) return;
	if (T >= 1.f)
	{
		Sparkle->SetRenderOpacity(0.f);
		return;
	}
	// 사인 아치로 커졌다 사라짐 + 살짝 회전
	const float Arch = FMath::Sin(T * PI);
	Sparkle->SetRenderScale(FVector2D(1.15f * Arch, 1.15f * Arch));
	Sparkle->SetRenderOpacity(FMath::Min(Arch * 1.4f, 1.f));
	Sparkle->SetRenderTransformAngle(40.f * T);
}

void UWorkstationPromotionWidget::LerpOpacity(UWidget* Widget, float Alpha)
{
	if (Widget)
	{
		Widget->SetRenderOpacity(Alpha);
	}
}
