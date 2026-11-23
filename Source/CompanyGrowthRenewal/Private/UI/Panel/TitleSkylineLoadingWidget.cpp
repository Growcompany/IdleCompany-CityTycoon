// Fill out your copyright notice in the Description page of Project Settings.


#include "UI/Panel/TitleSkylineLoadingWidget.h"

#include "Blueprint/WidgetTree.h"
#include "CommonTextBlock.h"
#include "Components/CanvasPanel.h"
#include "Components/CanvasPanelSlot.h"
#include "Components/Image.h"
#include "Components/OverlaySlot.h"
#include "Components/ProgressBar.h"
#include "HAL/IConsoleManager.h"
#include "MoviePlayer.h"
#include "Rendering/DrawElements.h"

namespace
{
	TAutoConsoleVariable<float> CVarTitleIntroTimeScale(
		TEXT("CGR.TitleIntro.TimeScale"), 1.f,
		TEXT("스카이라인 로딩 로고 등장 연출의 시간 배율 (검수용 슬로모션 — 0.1 이면 10배 느리게)"));

	// 판·회사·키우기는 이 간격으로 겹쳐 출발해 한 동작으로 읽히고, 벽돌만 더 늦게 붙어 마무리한다
	constexpr float IntroPieceGap = 0.06f;
	constexpr float IntroBrickLag = 0.14f;
	constexpr float IntroSpringDuration = 0.50f;
	constexpr float IntroSpringDamping = 0.82f;
	constexpr float IntroBrickDuration = 0.45f;
	constexpr float IntroBrickDamping = 0.74f;
	constexpr float IntroBrickStartAngle = -10.f;
	// 벽돌이 닿을 때 로고 묶음이 받아 주는 깊이(로고 상자 폭 1024 기준 단위)와 시간
	constexpr float IntroBrickDip = 4.f;
	constexpr float IntroBrickDipTime = 0.22f;
	constexpr float IntroUiDelay = 0.15f;
	constexpr float IntroUiFadeTime = 0.25f;
	// 출발점을 화면 가장자리에서 이만큼 더 바깥에 둔다
	constexpr float IntroOffscreenMargin = 40.f;
	// 남은 거리가 출발 거리의 이 비율 아래면 멈춘 것으로 본다(약 0.5px)
	constexpr float IntroSettleEpsilon = 0.0004f;

	// 물 반짝임 — 크기는 1600폭 그림 기준 px 로 적고 화면의 그림 폭에 비례해 늘린다
	constexpr int32 GlintCount = 44;
	constexpr double GlintArtWidth = 1600.0;

	float IntroClamp01(float X) { return FMath::Clamp(X, 0.f, 1.f); }
	float IntroSmooth(float X) { X = IntroClamp01(X); return X * X * (3.f - 2.f * X); }
	float IntroBetween(float T, float Start, float End, float A, float B)
	{
		return FMath::Lerp(A, B, IntroSmooth((T - Start) / (End - Start)));
	}

	float IntroImpact(float Since, float Amplitude, float Duration)
	{
		if (Since < 0.f || Since > Duration)
		{
			return 0.f;
		}
		if (Since < Duration * 0.22f)
		{
			return IntroBetween(Since, 0.f, Duration * 0.22f, 0.f, Amplitude);
		}
		if (Since < Duration * 0.64f)
		{
			return IntroBetween(Since, Duration * 0.22f, Duration * 0.64f, Amplitude, -Amplitude * 0.38f);
		}
		return IntroBetween(Since, Duration * 0.64f, Duration, -Amplitude * 0.38f, 0.f);
	}

	// 감쇠 용수철의 남은 거리(출발 거리 1 기준, 위 = 음수). 처음부터 초당 출발 거리의 2배로 들어와
	// 눈에 보이는 착지 부근에서 감속하고, 자리를 살짝 지나쳤다 돌아온다.
	double IntroSpring(double T, double Duration, double Damping)
	{
		if (T <= 0.0)
		{
			return -1.0;
		}
		const double Omega = UE_DOUBLE_TWO_PI / Duration;
		const double OmegaD = Omega * FMath::Sqrt(1.0 - Damping * Damping);
		const double A = -1.0;
		const double B = (2.0 + Damping * Omega * A) / OmegaD;
		return FMath::Exp(-Damping * Omega * T) * (A * FMath::Cos(OmegaD * T) + B * FMath::Sin(OmegaD * T));
	}

	float IntroSpringArrival(double Duration, double Damping)
	{
		for (double T = 0.0; T < 3.0; T += 1.0 / 480.0)
		{
			if (IntroSpring(T, Duration, Damping) >= 0.0)
			{
				return static_cast<float>(T);
			}
		}
		return static_cast<float>(Duration);
	}

	float IntroSpringSettle(double Duration, double Damping)
	{
		double LastMoving = 0.0;
		for (double T = 0.0; T < 3.0; T += 1.0 / 480.0)
		{
			if (FMath::Abs(IntroSpring(T, Duration, Damping)) > IntroSettleEpsilon)
			{
				LastMoving = T;
			}
		}
		return static_cast<float>(LastMoving);
	}

	// 같은 입력이면 같은 값 — 반짝임마다 주기별 위치·길이를 저장 없이 다시 뽑는다
	double GlintHash(double A, double B)
	{
		const double X = FMath::Sin(A * 127.1 + B * 311.7) * 43758.5453;
		return X - FMath::FloorToDouble(X);
	}

	void PoseIntroPiece(UWidget* Target, float Opacity, const FVector2D& Translation = FVector2D::ZeroVector,
		const FVector2D& Scale = FVector2D::UnitVector, float Angle = 0.f)
	{
		if (!Target)
		{
			return;
		}
		Target->SetRenderOpacity(Opacity);
		Target->SetRenderTransformPivot(FVector2D(0.5f, 0.5f));
		FWidgetTransform Transform;
		Transform.Translation = Translation;
		Transform.Scale = Scale;
		Transform.Angle = Angle;
		Target->SetRenderTransform(Transform);
	}

	FTitleSkyCloud MakeSkyCloud(float U, float V, float Width, float Opacity, float Speed, bool bFlip, float HeightScale)
	{
		FTitleSkyCloud Cloud;
		Cloud.CenterUV = FVector2D(U, V);
		Cloud.WidthUV = Width;
		Cloud.Opacity = Opacity;
		Cloud.SpeedUV = Speed;
		Cloud.bFlip = bFlip;
		Cloud.HeightScale = HeightScale;
		return Cloud;
	}
}

void UTitleWaterGlintLayer::NativeOnInitialized()
{
	Super::NativeOnInitialized();

	GlintBrush.DrawAs = ESlateBrushDrawType::RoundedBox;
	GlintBrush.TintColor = FSlateColor(FLinearColor::White);
	GlintBrush.OutlineSettings.RoundingType = ESlateBrushRoundingType::HalfHeightRadius;
	GlintBrush.OutlineSettings.Width = 0.f;
}

void UTitleWaterGlintLayer::SetFrame(const FVector2D& InArtOrigin, const FVector2D& InArtSize, float InTime,
	const FVector2D& InBandUV, float InStrength)
{
	ArtOrigin = InArtOrigin;
	ArtSize = InArtSize;
	Time = InTime;
	BandUV = InBandUV;
	Strength = InStrength;
}

int32 UTitleWaterGlintLayer::NativePaint(const FPaintArgs& Args, const FGeometry& AllottedGeometry,
	const FSlateRect& MyCullingRect, FSlateWindowElementList& OutDrawElements,
	int32 LayerId, const FWidgetStyle& InWidgetStyle, bool bParentEnabled) const
{
	const int32 MaxLayer = Super::NativePaint(Args, AllottedGeometry, MyCullingRect, OutDrawElements, LayerId, InWidgetStyle, bParentEnabled);
	const float ParentAlpha = InWidgetStyle.GetColorAndOpacityTint().A;
	if (ArtSize.X <= 1.0 || ArtSize.Y <= 1.0 || Strength <= 0.f || ParentAlpha <= KINDA_SMALL_NUMBER)
	{
		return MaxLayer;
	}

	const double ArtScale = ArtSize.X / GlintArtWidth;
	const auto DrawDash = [&](double CenterX, double CenterY, double Length, double Thickness, float Alpha)
	{
		const FVector2D Size(Length, Thickness);
		FSlateDrawElement::MakeBox(OutDrawElements, MaxLayer + 1,
			AllottedGeometry.ToPaintGeometry(Size, FSlateLayoutTransform(FVector2D(CenterX, CenterY) - Size * 0.5)),
			&GlintBrush, ESlateDrawEffect::None, FLinearColor(1.f, 1.f, 1.f, Alpha));
	};

	for (int32 Index = 0; Index < GlintCount; ++Index)
	{
		// 반짝임마다 주기가 달라 한꺼번에 깜빡이지 않는다. 주기가 바뀔 때마다 새 자리에서 다시 생긴다.
		const double Period = 1.6 + GlintHash(Index, 0) * 1.4;
		const double Cycle = Time / Period + GlintHash(Index, 1);
		const double N = FMath::FloorToDouble(Cycle);
		const double Phase = Cycle - N;
		// 가까운 물(아래)일수록 길고 굵고 진하다
		const double GlintDepth = FMath::Pow(GlintHash(Index, N + 2), 0.8);
		const double Y = ArtOrigin.Y + ArtSize.Y * (BandUV.X + (BandUV.Y - BandUV.X) * GlintDepth);
		const double X = ArtOrigin.X + ArtSize.X * GlintHash(Index, N + 3) + (Phase - 0.5) * 14.0 * ArtScale;
		const double Length = (6.0 + 26.0 * GlintDepth) * (0.6 + 0.8 * GlintHash(Index, N + 4)) * ArtScale;
		const double Thickness = (1.0 + 1.3 * GlintDepth) * ArtScale;
		const float Alpha = static_cast<float>(FMath::Pow(FMath::Sin(UE_DOUBLE_PI * Phase), 1.5) * (0.38 + 0.40 * GlintDepth))
			* Strength * ParentAlpha;
		if (Alpha <= 0.004f)
		{
			continue;
		}
		DrawDash(X, Y, Length, Thickness, Alpha);
		if (GlintHash(Index, N + 5) > 0.45)
		{
			DrawDash(X + Length * 0.5 + Length * 0.18 + Length * 0.175, Y, Length * 0.35, Thickness, Alpha);
		}
	}
	return MaxLayer + 1;
}

TArray<FTitleSkyCloud> UTitleSkylineLoadingWidget::MakeDefaultSkyClouds()
{
	return {
		// 위 — 크고 빠름
		MakeSkyCloud(0.18f, 0.070f, 0.190f, 0.97f, 0.0170f, false, 1.f),
		MakeSkyCloud(0.74f, 0.055f, 0.170f, 0.96f, 0.0156f, true, 0.9f),
		// 가운데
		MakeSkyCloud(0.52f, 0.150f, 0.120f, 0.93f, 0.0096f, true, 0.95f),
		MakeSkyCloud(0.95f, 0.170f, 0.110f, 0.92f, 0.0088f, false, 0.85f),
		// 지평선 — 작고 느리며 살짝 비친다
		MakeSkyCloud(0.33f, 0.235f, 0.075f, 0.86f, 0.0052f, false, 0.8f),
		MakeSkyCloud(0.64f, 0.245f, 0.065f, 0.84f, 0.0044f, true, 0.8f),
	};
}

void UTitleSkylineLoadingWidget::NativeOnInitialized()
{
	Super::NativeOnInitialized();
	BuildSkyLayers();
}

void UTitleSkylineLoadingWidget::BuildSkyLayers()
{
	// 디자이너 미리보기 인스턴스에는 실행용 구름·반짝임 층을 붙이지 않는다
	if (IsDesignTime())
	{
		return;
	}
	SkyCloudImages.Reset();
	for (UImage* Existing : { CloudA.Get(), CloudB.Get() })
	{
		if (Existing && SkyCloudImages.Num() < SkyClouds.Num())
		{
			SkyCloudImages.Add(Existing);
		}
	}

	UCanvasPanel* Root = CloudA ? Cast<UCanvasPanel>(CloudA->GetParent()) : nullptr;
	const UCanvasPanelSlot* CloudSlot = CloudA ? Cast<UCanvasPanelSlot>(CloudA->Slot) : nullptr;
	if (!Root || !CloudSlot || !WidgetTree)
	{
		UE_LOG(LogTemp, Warning, TEXT("[TitleSkyline] CloudA 가 루트 캔버스에 없어 구름을 더하지 못하고 물 반짝임도 끈다"));
		return;
	}

	while (SkyCloudImages.Num() < SkyClouds.Num())
	{
		UImage* Cloud = WidgetTree->ConstructWidget<UImage>(UImage::StaticClass());
		Cloud->SetBrush(CloudA->GetBrush());
		Cloud->SetVisibility(ESlateVisibility::HitTestInvisible);
		// 첫 배치 전 프레임에 캔버스 왼쪽 위에 보이지 않게 — 투명도는 ApplyResponsiveLayout 이 표대로 준다
		Cloud->SetRenderOpacity(0.f);
		if (UCanvasPanelSlot* AddedSlot = Root->AddChildToCanvas(Cloud))
		{
			AddedSlot->SetAutoSize(false);
			AddedSlot->SetZOrder(CloudSlot->GetZOrder());
		}
		SkyCloudImages.Add(Cloud);
	}

	// 배경 바로 위 — 하늘 구름·로고·로딩 문구보다 아래
	const UCanvasPanelSlot* BackgroundSlot = BackgroundImage ? Cast<UCanvasPanelSlot>(BackgroundImage->Slot) : nullptr;
	WaterGlints = CreateWidget<UTitleWaterGlintLayer>(this, UTitleWaterGlintLayer::StaticClass());
	if (WaterGlints && BackgroundSlot)
	{
		WaterGlints->SetVisibility(ESlateVisibility::HitTestInvisible);
		WaterGlints->ForceVolatile(true);
		if (UCanvasPanelSlot* GlintSlot = Root->AddChildToCanvas(WaterGlints))
		{
			GlintSlot->SetAnchors(FAnchors(0.f, 0.f, 1.f, 1.f));
			GlintSlot->SetOffsets(FMargin(0.f));
			GlintSlot->SetZOrder(BackgroundSlot->GetZOrder() + 1);
		}
	}
}

void UTitleSkylineLoadingWidget::NativeConstruct()
{
	Super::NativeConstruct();

	bConstructed = true;
	ScreenSize = FVector2D::ZeroVector;
	SkyTime = 0.f;
	ResetIntro();
}

void UTitleSkylineLoadingWidget::SetLogoVariant(ETitleLogoVariant InVariant)
{
	LogoVariant = InVariant;
	if (bConstructed)
	{
		ResetIntro();
	}
}

void UTitleSkylineLoadingWidget::ReplayIntro()
{
	if (bConstructed)
	{
		ResetIntro();
	}
}

void UTitleSkylineLoadingWidget::SelectLogoParts()
{
	const bool bHasBuildings3D = LogoClipD && LogoPlateD && LogoWordAD && LogoWordBD && LogoBrickD;
	const bool bUseBuildings3D = LogoVariant == ETitleLogoVariant::Buildings3D && bHasBuildings3D;
	if (LogoVariant == ETitleLogoVariant::Buildings3D && !bHasBuildings3D)
	{
		UE_LOG(LogTemp, Warning, TEXT("[TitleSkyline] D안 조각(LogoClipD 등)이 WBP 에 없어 확정 로고로 보인다"));
	}

	Parts = bUseBuildings3D
		? FLogoParts{ LogoClipD, LogoPlateD, LogoWordAD, LogoWordBD, LogoBrickD }
		: FLogoParts{ LogoClip, LogoPlate, LogoWordA, LogoWordB, LogoBrick };
	bRestOnBadge = !bUseBuildings3D;
	if (UWidget* Unused = bUseBuildings3D ? LogoClip.Get() : LogoClipD.Get())
	{
		Unused->SetVisibility(ESlateVisibility::Collapsed);
	}
}

void UTitleSkylineLoadingWidget::ResetIntro()
{
	SelectLogoParts();

	TArray<FPieceDrop, TInlineAllocator<4>> Drops;
	GetDrops(Drops);
	const FPieceDrop& BrickDrop = Drops.Last();
	BrickLandTime = BrickDrop.Launch + IntroSpringArrival(BrickDrop.Duration, BrickDrop.Damping);
	IntroEndTime = FMath::Max(BrickLandTime + IntroBrickDipTime, BrickLandTime + IntroUiDelay + IntroUiFadeTime);
	for (const FPieceDrop& Drop : Drops)
	{
		IntroEndTime = FMath::Max(IntroEndTime, Drop.Launch + IntroSpringSettle(Drop.Duration, Drop.Damping));
	}

	IntroClock = -IntroDelay;
	bIntroFinished = false;
	if (TitleLogo)
	{
		TitleLogo->SetRenderOpacity(0.f);
	}
	if (Parts.Clip)
	{
		Parts.Clip->SetVisibility(ESlateVisibility::HitTestInvisible);
	}
	ApplyIntro(0.f);
}

void UTitleSkylineLoadingWidget::NativeTick(const FGeometry& MyGeometry, float InDeltaTime)
{
	Super::NativeTick(MyGeometry, InDeltaTime);

	const FVector2D ViewportSize = MyGeometry.GetLocalSize();
	if (!ViewportSize.Equals(ScreenSize) && ViewportSize.X > 0.f && ViewportSize.Y > 0.f)
	{
		ScreenSize = ViewportSize;
		ApplyResponsiveLayout(ViewportSize);
	}
	if (WaterGlints)
	{
		WaterGlints->SetFrame(ArtOrigin, ArtDrawSize, SkyTime, WaterGlintBandUV, WaterGlintStrength);
	}
	if (bIntroFinished)
	{
		return;
	}
	// 첫 부팅의 로딩 커버가 걷히는 동안에는 연출 시계를 세운다 ― 그대로 두면 커버 밑에서 판이 먼저 떨어진다
	if (IsMoviePlayerEnabled() && GetMoviePlayer()->IsMovieCurrentlyPlaying())
	{
		return;
	}
	IntroClock += InDeltaTime * FMath::Max(0.f, CVarTitleIntroTimeScale.GetValueOnGameThread());
	const float T = FMath::Max(0.f, IntroClock);
	if (T >= IntroEndTime)
	{
		FinishIntro();
		return;
	}
	ApplyIntro(T);
}

void UTitleSkylineLoadingWidget::TickClouds(float InDeltaTime)
{
	SkyTime += FMath::Max(0.f, InDeltaTime);
	if (ArtDrawSize.X <= 1.0)
	{
		return;
	}
	const int32 Count = FMath::Min(SkyClouds.Num(), SkyCloudImages.Num());
	for (int32 Index = 0; Index < Count; ++Index)
	{
		UImage* Image = SkyCloudImages[Index];
		if (!Image)
		{
			continue;
		}
		const FTitleSkyCloud& Cloud = SkyClouds[Index];
		// 구름 전체가 화면 밖으로 빠진 뒤 반대편 바깥에서 다시 들어온다
		const double WrapPadding = Cloud.WidthUV * 0.5 + 0.02;
		const double Span = 1.0 + WrapPadding * 2.0;
		double PositionUV = FMath::Fmod(Cloud.CenterUV.X + WrapPadding - SkyTime * Cloud.SpeedUV, Span);
		if (PositionUV < 0.0)
		{
			PositionUV += Span;
		}
		FWidgetTransform Transform;
		Transform.Translation = FVector2D((PositionUV - WrapPadding - Cloud.CenterUV.X) * ArtDrawSize.X, 0.0);
		Transform.Scale = FVector2D(Cloud.bFlip ? -1.0 : 1.0, 1.0);
		Image->SetRenderTransform(Transform);
	}
}

void UTitleSkylineLoadingWidget::ApplyResponsiveLayout(const FVector2D& ViewportSize)
{
	if (BackgroundImage)
	{
		if (UCanvasPanelSlot* BackgroundSlot = Cast<UCanvasPanelSlot>(BackgroundImage->Slot))
		{
			const FVector2D ArtSize = BackgroundImage->GetBrush().GetImageSize();
			if (ArtSize.X > 0.f && ArtSize.Y > 0.f)
			{
				const float FillScale = FMath::Max(ViewportSize.X / ArtSize.X, ViewportSize.Y / ArtSize.Y);
				BackgroundSlot->SetAnchors(FAnchors(BackgroundCenterUV.X, BackgroundCenterUV.Y));
				BackgroundSlot->SetAlignment(BackgroundCenterUV);
				BackgroundSlot->SetPosition(FVector2D::ZeroVector);
				BackgroundSlot->SetSize(ArtSize * FillScale);
				// 구름도 같은 그림 좌표를 사용해 화면비가 바뀔 때 산·건물 위로 내려오지 않는다.
				ArtDrawSize = ArtSize * FillScale;
				ArtOrigin = (ViewportSize - ArtDrawSize) * BackgroundCenterUV;
				const int32 Count = FMath::Min(SkyClouds.Num(), SkyCloudImages.Num());
				for (int32 Index = 0; Index < Count; ++Index)
				{
					UImage* Image = SkyCloudImages[Index];
					UCanvasPanelSlot* CloudSlot = Image ? Cast<UCanvasPanelSlot>(Image->Slot) : nullptr;
					if (!CloudSlot)
					{
						continue;
					}
					const FTitleSkyCloud& Cloud = SkyClouds[Index];
					const FVector2D CloudArt = Image->GetBrush().GetImageSize();
					const double Width = ArtDrawSize.X * Cloud.WidthUV;
					const double Height = (CloudArt.X > 0 ? Width * CloudArt.Y / CloudArt.X : Width * 0.5) * Cloud.HeightScale;
					CloudSlot->SetAnchors(FAnchors(0.5f, 0.5f));
					CloudSlot->SetAlignment(FVector2D(0.5f, 0.5f));
					CloudSlot->SetPosition(ArtOrigin + ArtDrawSize * Cloud.CenterUV - ViewportSize * 0.5);
					CloudSlot->SetSize(FVector2D(Width, Height));
					Image->SetRenderOpacity(Cloud.Opacity);
				}
			}
		}
	}

	const float LogoWidth = FMath::Min(ViewportSize.X * LogoWidthFraction,
		ViewportSize.Y * LogoCanvasAspect * LogoHeightFraction);
	const FAnchors LogoAnchors(LogoCenterUV.X, LogoCenterUV.Y);
	for (UWidget* LogoWidget : { TitleLogo.Get(), LogoClip.Get(), LogoClipD.Get() })
	{
		if (UCanvasPanelSlot* LogoSlot = LogoWidget ? Cast<UCanvasPanelSlot>(LogoWidget->Slot) : nullptr)
		{
			const float BadgeAspect = LogoWidget == LogoClipD.Get() ? LogoBadgeAspectD : LogoBadgeAspect;
			LogoSlot->SetAnchors(LogoAnchors);
			LogoSlot->SetAlignment(FVector2D(0.5f, 0.5f));
			LogoSlot->SetPosition(FVector2D::ZeroVector);
			LogoSlot->SetSize(FVector2D(LogoWidth, LogoWidth * BadgeAspect));
		}
	}
}

void UTitleSkylineLoadingWidget::GetDrops(TArray<FPieceDrop, TInlineAllocator<4>>& OutDrops) const
{
	// 출발 시각만 다르고 착지까지 걸리는 시간은 같다 — 판 → 회사 → 키우기가 겹쳐 쌓이고 벽돌이 마지막에 붙는다
	const auto MakeDrop = [](UImage* Piece, float Launch, float Duration, float Damping, float StartAngle)
	{
		FPieceDrop Drop;
		Drop.Piece = Piece;
		Drop.Launch = Launch;
		Drop.Duration = Duration;
		Drop.Damping = Damping;
		Drop.StartAngle = StartAngle;
		return Drop;
	};

	OutDrops.Reset();
	OutDrops.Add(MakeDrop(Parts.Plate, 0.f, IntroSpringDuration, IntroSpringDamping, 0.f));
	OutDrops.Add(MakeDrop(Parts.WordA, IntroPieceGap, IntroSpringDuration, IntroSpringDamping, 0.f));
	OutDrops.Add(MakeDrop(Parts.WordB, IntroPieceGap * 2.f, IntroSpringDuration, IntroSpringDamping, 0.f));
	OutDrops.Add(MakeDrop(Parts.Brick, IntroPieceGap * 3.f + IntroBrickLag, IntroBrickDuration, IntroBrickDamping, IntroBrickStartAngle));
}

void UTitleSkylineLoadingWidget::ApplyIntro(float T)
{
	TArray<FPieceDrop, TInlineAllocator<4>> Drops;
	GetDrops(Drops);
	for (const FPieceDrop& Drop : Drops)
	{
		PoseFallingPiece(Drop, T);
	}
	const UCanvasPanelSlot* ClipSlot = Parts.Clip ? Cast<UCanvasPanelSlot>(Parts.Clip->Slot) : nullptr;
	const float ImpactScale = ClipSlot ? ClipSlot->GetSize().X / 1024.f : 1.f;
	PoseIntroPiece(Parts.Clip, 1.f, FVector2D(0.f, IntroImpact(T - BrickLandTime, IntroBrickDip, IntroBrickDipTime) * ImpactScale));
	SetLoadingUIOpacity(IntroClamp01((T - BrickLandTime - IntroUiDelay) / IntroUiFadeTime));
}

void UTitleSkylineLoadingWidget::SetLoadingUIOpacity(float Opacity)
{
	if (StatusText)
	{
		StatusText->SetRenderOpacity(Opacity);
	}
	if (HairlineBar)
	{
		HairlineBar->SetRenderOpacity(Opacity);
	}
	if (LoadingProgressTrack)
	{
		LoadingProgressTrack->SetRenderOpacity(Opacity);
	}
}

bool UTitleSkylineLoadingWidget::GetPieceLayout(const UImage* Piece, FVector2D& OutCenter, FVector2D& OutHalfSize,
	float& OutBadgeToScreen) const
{
	const UCanvasPanelSlot* ClipSlot = Parts.Clip ? Cast<UCanvasPanelSlot>(Parts.Clip->Slot) : nullptr;
	const UOverlaySlot* PieceSlot = Piece ? Cast<UOverlaySlot>(Piece->Slot) : nullptr;
	if (!ClipSlot || !PieceSlot || ScreenSize.X <= 0.f || ScreenSize.Y <= 0.f)
	{
		return false;
	}

	// 조각 슬롯의 네 변 여백 + 이미지 크기 = 배지 캔버스 — 저작 도구가 이 방식으로 배지 좌표를 고정한다
	const FMargin Pad = PieceSlot->GetPadding();
	const FVector2D PieceSize = Piece->GetBrush().GetImageSize();
	const FVector2D Badge(Pad.Left + PieceSize.X + Pad.Right, Pad.Top + PieceSize.Y + Pad.Bottom);
	const FVector2D ClipSize = ClipSlot->GetSize();
	if (Badge.X <= 0.f || Badge.Y <= 0.f)
	{
		return false;
	}
	OutBadgeToScreen = static_cast<float>(FMath::Min(ClipSize.X / Badge.X, ClipSize.Y / Badge.Y));
	const FVector2D ClipTopLeft = ClipSlot->GetAnchors().Minimum * ScreenSize + ClipSlot->GetPosition()
		- ClipSlot->GetAlignment() * ClipSize;
	OutCenter = ClipTopLeft + (FVector2D(Pad.Left, Pad.Top) + PieceSize * 0.5f) * OutBadgeToScreen;
	OutHalfSize = PieceSize * 0.5f * OutBadgeToScreen;
	return OutBadgeToScreen > 0.f;
}

void UTitleSkylineLoadingWidget::PoseFallingPiece(const FPieceDrop& Drop, float T)
{
	FVector2D Center;
	FVector2D Half;
	float BadgeToScreen = 0.f;
	// 아직 출발 전이거나 화면 크기를 모르면(첫 틱 전) 숨겨 둔다
	if (!Drop.Piece || T < Drop.Launch || !GetPieceLayout(Drop.Piece, Center, Half, BadgeToScreen))
	{
		PoseIntroPiece(Drop.Piece, 0.f);
		return;
	}

	// 출발점 = 화면 위쪽 가장자리 밖. 기운 채 떨어지는 조각도 다 가려지게 반 대각선 + 여유만큼 올린다.
	const double Height = Center.Y + Half.Size() + IntroOffscreenMargin;
	const double Remain = IntroSpring(T - Drop.Launch, Drop.Duration, Drop.Damping);
	// 조각은 로고 상자의 ScaleBox 안에 있어 화면 단위 이동량을 배지 좌표로 바꿔 준다
	PoseIntroPiece(Drop.Piece, 1.f, FVector2D(0.0, Height * Remain / BadgeToScreen), FVector2D::UnitVector,
		static_cast<float>(-Drop.StartAngle * Remain));
}

void UTitleSkylineLoadingWidget::FinishIntro()
{
	bIntroFinished = true;
	for (UImage* Piece : { Parts.Plate, Parts.WordA, Parts.WordB, Parts.Brick })
	{
		PoseIntroPiece(Piece, 1.f);
	}
	PoseIntroPiece(Parts.Clip, 1.f);
	SetLoadingUIOpacity(1.f);
	if (bRestOnBadge)
	{
		if (TitleLogo)
		{
			TitleLogo->SetRenderOpacity(1.f);
		}
		if (Parts.Clip)
		{
			Parts.Clip->SetVisibility(ESlateVisibility::Collapsed);
		}
	}
}
