#include "UI/Element/CityMap/CityMapViewWidget.h"
#include "HAL/IConsoleManager.h"

static TAutoConsoleVariable<float> CVarCityMapRepaintInterval(
	TEXT("cg.CityMap.RepaintInterval"), 0.1f,
	TEXT("미니맵이 카메라 이동·구매 가능 부지 깜빡임으로 다시 그려지는 최소 간격(초). 0 = 매 프레임."));

#include "UI/Element/CityMap/CityMapViewMath.h"
#include "Data/CityMapConfig.h"
#include "Global/GlobalUtilFunctions.h"
#include "Manager/CityMapSubsystem.h"
#include "Manager/SettingsManagerSubsystem.h"
#include "Manager/ResourceItemManager.h"
#include "Manager/TableManagerSubsystem.h"
#include "Engine/Font.h"
#include "Engine/GameInstance.h"
#include "Engine/GameViewportClient.h"
#include "Engine/LocalPlayer.h"
#include "Engine/Texture2D.h"
#include "Engine/World.h"
#include "Components/RetainerBox.h"
#include "Slate/SRetainerWidget.h"
#include "Framework/Application/SlateApplication.h"
#include "Fonts/FontMeasure.h"
#include "GameFramework/PlayerController.h"
#include "Camera/PlayerCameraManager.h"
#include "InputCoreTypes.h"
#include "Rendering/DrawElements.h"
#include "Brushes/SlateColorBrush.h"
#include "Brushes/SlateRoundedBoxBrush.h"
#include "Styling/CoreStyle.h"
#include "SceneView.h"
#include "Materials/MaterialInstanceDynamic.h"

namespace
{
	constexpr float MiniMapCornerRadius = 17.92f;
	constexpr float BigMapCornerRadius = 23.04f;
	constexpr float MiniMapRimWidth = 3.84f;
	constexpr float BigMapRimWidth = 5.12f;

	float CityMapPinRadiusUnits(bool bMiniMode, EAcqState State)
	{
		return bMiniMode ? (State == EAcqState::Depleted ? 16.f : 11.f)
			: (State == EAcqState::NotAcquired ? 11.f : 14.f);
	}

	void CityMapDrawRect(FSlateWindowElementList& Elements, int32 Layer, const FGeometry& Geometry,
		const FVector2D& Min, const FVector2D& Max, const FLinearColor& Color)
	{
		const FVector2D Extent = Max - Min;
		if (Extent.X <= 0.0 || Extent.Y <= 0.0 || Color.A <= 0.f) return;
		const FSlateColorBrush Brush(FLinearColor::White);
		FSlateDrawElement::MakeBox(Elements, Layer,
			Geometry.ToPaintGeometry(FVector2f(Extent), FSlateLayoutTransform(FVector2f(Min))),
			&Brush, ESlateDrawEffect::None, Color);
	}

	void CityMapDrawOutline(FSlateWindowElementList& Elements, int32 Layer, const FGeometry& Geometry,
		const FVector2D& Min, const FVector2D& Max, const FLinearColor& Color, float Thickness)
	{
		const TArray<FVector2D> Points = { Min, FVector2D(Max.X, Min.Y), Max, FVector2D(Min.X, Max.Y), Min };
		FSlateDrawElement::MakeLines(Elements, Layer, Geometry.ToPaintGeometry(), Points,
			ESlateDrawEffect::None, Color, true, Thickness);
	}

	void CityMapDrawDisc(FSlateWindowElementList& Elements, int32 Layer, const FGeometry& Geometry,
		const FVector2D& Center, float Radius, const FLinearColor& Color)
	{
		if (Radius <= 0.f || Color.A <= 0.f) return;
		const float PixelScale = TransformVector(Geometry.GetAccumulatedRenderTransform(), FVector2f(1.f, 0.f)).Size();
		if (PixelScale <= UE_SMALL_NUMBER) return;
		// RoundedBox 채움의 1단위 AA 폭을 화면 픽셀에 맞춘다.
		const float PixelRadius = Radius * PixelScale;
		const FSlateRoundedBoxBrush Brush(FLinearColor::White, PixelRadius, FLinearColor(1.f, 1.f, 1.f, 0.f), 0.f);
		const FVector2f PixelExtent(PixelRadius * 2.f);
		const FSlateLayoutTransform PixelToLocal(1.f / PixelScale, FVector2f(Center - FVector2D(Radius)));
		FSlateDrawElement::MakeBox(Elements, Layer,
			Geometry.ToPaintGeometry(PixelExtent, PixelToLocal),
			&Brush, ESlateDrawEffect::NoPixelSnapping, Color);
	}

	void CityMapDrawQuad(FSlateWindowElementList& Elements, int32 Layer, const FGeometry& Geometry,
		const FVector2D Points[4], const FLinearColor& Color)
	{
		const FSlateBrush* WhiteBrush = FCoreStyle::Get().GetBrush("WhiteBrush");
		const FSlateResourceHandle Handle = FSlateApplication::Get().GetRenderer()->GetResourceHandle(*WhiteBrush);
		const FSlateRenderTransform Transform = Geometry.ToPaintGeometry().GetAccumulatedRenderTransform();
		TArray<FSlateVertex> Vertices;
		Vertices.Reserve(4);
		for (int32 Index = 0; Index < 4; ++Index)
		{
			Vertices.Add(FSlateVertex::Make<ESlateVertexRounding::Disabled>(Transform,
				FVector2f(Points[Index]), FVector2f::ZeroVector, Color.ToFColor(true)));
		}
		const TArray<SlateIndex> Indices = { 0, 1, 2, 0, 2, 3 };
		FSlateDrawElement::MakeCustomVerts(Elements, Layer, Handle, Vertices, Indices, nullptr, 0, 0);
	}
}

const UCityMapConfig* UCityMapViewWidget::GetMapConfig() const
{
	const UGameInstance* GameInstance = GetGameInstance();
	const UTableManagerSubsystem* Tables = GameInstance ? GameInstance->GetSubsystem<UTableManagerSubsystem>() : nullptr;
	return Tables ? Tables->GetCityMapConfig() : nullptr;
}

float UCityMapViewWidget::ViewHeight(const FVector2D& Size) const
{
	return Size.X > 0.0 ? ViewWorldWidth * static_cast<float>(Size.Y / Size.X) : 0.f;
}

float UCityMapViewWidget::MapUnitsToLocal(float Units, const FVector2D& Size, const UCityMapConfig& Config) const
{
	return ViewWorldWidth > 0.f && Config.WorldUnitsPerMapUnit > 0.f
		? Units * Config.WorldUnitsPerMapUnit * static_cast<float>(Size.X / ViewWorldWidth)
		: 0.f;
}

FVector2D UCityMapViewWidget::WorldToLocal(const FVector2D& WorldXY, const FVector2D& Size) const
{
	const float Height = ViewHeight(Size);
	if (ViewWorldWidth <= 0.f || Height <= 0.f) return FVector2D::ZeroVector;
	return FVector2D(
		Size.X * (0.5 + (WorldXY.Y - ViewCenter.Y) / ViewWorldWidth),
		Size.Y * (0.5 - (WorldXY.X - ViewCenter.X) / Height));
}

void UCityMapViewWidget::SetView(FVector2D WorldCenter, float WorldWidth)
{
	const UCityMapConfig* Config = GetMapConfig();
	if (!Config) return;
	const float Width = bMiniMode ? Config->MinimapViewWorldWidth
		: FMath::Clamp(WorldWidth, Config->BigMapMinWorldWidth, Config->BigMapMaxWorldWidth);
	const FVector2D Size = GetCachedGeometry().GetLocalSize();
	const float Height = Size.X > 0.0 ? Width * static_cast<float>(Size.Y / Size.X) : Width;
	const FVector2D Center = CityMapViewMath::ClampCenter(WorldCenter, Width, Height, Config->WorldBounds);
	if (!Center.Equals(ViewCenter, 0.01) || !FMath::IsNearlyEqual(Width, ViewWorldWidth))
	{
		ViewCenter = Center;
		ViewWorldWidth = Width;
		// 미니맵은 카메라를 따라 매 프레임 바뀌므로 리테이너 재렌더를 간격으로 묶는다. 큰 지도 조작은 즉시.
		if (bMiniMode) { bThrottledRepaintPending = true; }
		else { Invalidate(EInvalidateWidgetReason::Paint); }
	}
}

void UCityMapViewWidget::PanByScreenDelta(FVector2D Delta)
{
	if (bMiniMode || ViewWorldWidth <= 0.f) return;
	const FGeometry Geometry = GetCachedGeometry();
	const FVector2D Size = Geometry.GetLocalSize();
	const FVector2D PhysicalSize = Geometry.LocalToAbsolute(Size) - Geometry.LocalToAbsolute(FVector2D::ZeroVector);
	if (PhysicalSize.X <= 0.0 || PhysicalSize.Y <= 0.0) return;
	const FVector2D Offset(Delta.Y * ViewHeight(Size) / PhysicalSize.Y,
		-Delta.X * ViewWorldWidth / PhysicalSize.X);
	SetView(ViewCenter + Offset, ViewWorldWidth);
}

void UCityMapViewWidget::ZoomBy(float Factor)
{
	if (bMiniMode || Factor <= 0.f) return;
	const UCityMapConfig* Config = GetMapConfig();
	if (Config) SetView(ViewCenter, (ViewWorldWidth > 0.f ? ViewWorldWidth : Config->BigMapDefaultWorldWidth) * Factor);
}

void UCityMapViewWidget::SetSelection(FName PlotId, int32 CompanyKey)
{
	if (SelectedPlotId == PlotId && SelectedCompanyKey == CompanyKey) return;
	SelectedPlotId = PlotId;
	SelectedCompanyKey = CompanyKey;
	Invalidate(EInvalidateWidgetReason::Paint);
}

void UCityMapViewWidget::NativeConstruct()
{
	Super::NativeConstruct();
	LastMaskSize = FVector2D::ZeroVector;
	LastMaskMaterial.Reset();
	LastRetainerLayerId = INDEX_NONE;
	MapSubsystem = GetWorld() ? GetWorld()->GetSubsystem<UCityMapSubsystem>() : nullptr;
	if (MapSubsystem.IsValid()) MapSubsystem->OnChanged.AddUObject(this, &UCityMapViewWidget::HandleMapChanged);
	HandleMapChanged();
	LabelFont = TSoftObjectPtr<UFont>(FSoftObjectPath(
		TEXT("/Game/CompanyGrowth/Font/NEXONLv1GothicBold_Font.NEXONLv1GothicBold_Font"))).LoadSynchronous();
	PriceFont = TSoftObjectPtr<UFont>(FSoftObjectPath(
		TEXT("/Game/CompanyGrowth/Font/Pretendard/F_Pretendard.F_Pretendard"))).LoadSynchronous();
	const UCityMapConfig* Config = GetMapConfig();
	if (Config)
	{
		SetView(Config->BigMapDefaultCenter, bMiniMode ? Config->MinimapViewWorldWidth : Config->BigMapDefaultWorldWidth);
	}
	if (bMiniMode) CenterOnCamera();
}

void UCityMapViewWidget::NativeDestruct()
{
	if (MapSubsystem.IsValid()) MapSubsystem->OnChanged.RemoveAll(this);
	MapSubsystem.Reset();
	LastMaskSize = FVector2D::ZeroVector;
	LastMaskMaterial.Reset();
	LastRetainerLayerId = INDEX_NONE;
	bPointerDown = false;
	bTouchPointer = false;
	ActivePointerIndex = ActiveUserIndex = INDEX_NONE;
	Super::NativeDestruct();
}

void UCityMapViewWidget::HandleMapChanged()
{
	bHasBuyablePlot = false;
	if (MapSubsystem.IsValid())
	{
		for (const FCityMapPlotView& Plot : MapSubsystem->GetPlots())
		{
			if (Plot.State == ECityMapPlotState::Buyable) { bHasBuyablePlot = true; break; }
		}
	}
	Invalidate(EInvalidateWidgetReason::Paint);
	if (const URetainerBox* MapRetainer = Cast<URetainerBox>(GetParent()))
	{
		if (const TSharedPtr<SWidget> RetainerSlate = MapRetainer->GetCachedWidget())
		{
			RetainerSlate->Invalidate(EInvalidateWidgetReason::Paint);
		}
	}
}

void UCityMapViewWidget::RefreshCameraFootprint(bool bForce)
{
	APlayerController* Controller = GetOwningPlayer();
	const UCityMapConfig* Config = GetMapConfig();
	if (!Controller || !Controller->PlayerCameraManager || !Config) return;
	const FVector CameraLocation = Controller->PlayerCameraManager->GetCameraLocation();
	const FRotator CameraRotation = Controller->PlayerCameraManager->GetCameraRotation();
	const float CameraFOV = Controller->PlayerCameraManager->GetFOVAngle();
	int32 ViewportWidth = 0;
	int32 ViewportHeight = 0;
	Controller->GetViewportSize(ViewportWidth, ViewportHeight);
	const FIntPoint ViewportSize(ViewportWidth, ViewportHeight);
	if (!bForce && bHasCameraSample && FVector::DistSquared(LastCameraLocation, CameraLocation) < 2500.0
		&& LastCameraRotation.Equals(CameraRotation, 0.05f) && FMath::IsNearlyEqual(LastCameraFOV, CameraFOV, 0.05f)
		&& LastViewportSize == ViewportSize)
	{
		return;
	}
	const ULocalPlayer* LocalPlayer = Controller->GetLocalPlayer();
	FSceneViewProjectionData Projection;
	if (!LocalPlayer || !LocalPlayer->ViewportClient || !LocalPlayer->ViewportClient->Viewport
		|| !LocalPlayer->GetProjectionData(LocalPlayer->ViewportClient->Viewport, Projection)) return;
	const FIntRect ViewRect = Projection.GetConstrainedViewRect();
	FVector2D Ground[4];
	if (!CityMapViewMath::ComputeViewTrapezoid(Projection.ComputeViewProjectionMatrix().Inverse(),
		ViewRect, Config->GroundZ, Ground)) return;
	LastCameraLocation = CameraLocation;
	LastCameraRotation = CameraRotation;
	LastCameraFOV = CameraFOV;
	LastViewportSize = ViewportSize;
	bHasCameraSample = true;
	bool bChanged = !bHasFootprint;
	FVector2D Center = FVector2D::ZeroVector;
	for (int32 Index = 0; Index < 4; ++Index)
	{
		bChanged |= !CameraFootprint[Index].Equals(Ground[Index], 0.1);
		CameraFootprint[Index] = Ground[Index];
		Center += Ground[Index] * 0.25;
	}
	bHasFootprint = true;
	if (bMiniMode) SetView(Center, Config->MinimapViewWorldWidth);
	if (bChanged && bMiniMode && !bForce) { bThrottledRepaintPending = true; }
	else if (bChanged) { Invalidate(EInvalidateWidgetReason::Paint); }
}

void UCityMapViewWidget::CenterOnCamera()
{
	RefreshCameraFootprint(true);
	if (!bMiniMode && bHasFootprint)
	{
		const UCityMapConfig* Config = GetMapConfig();
		if (Config)
		{
			FVector2D Center = FVector2D::ZeroVector;
			for (const FVector2D& Point : CameraFootprint) Center += Point * 0.25;
			SetView(Center, ViewWorldWidth > 0.f ? ViewWorldWidth : Config->BigMapDefaultWorldWidth);
		}
	}
}

void UCityMapViewWidget::NativeTick(const FGeometry& MyGeometry, float InDeltaTime)
{
	Super::NativeTick(MyGeometry, InDeltaTime);
	if (URetainerBox* MapRetainer = Cast<URetainerBox>(GetParent()))
	{
		const TSharedPtr<SRetainerWidget> RetainerWidget = StaticCastSharedPtr<SRetainerWidget>(MapRetainer->GetCachedWidget());
		if (RetainerWidget.IsValid())
		{
			const int32 RetainerLayerId = RetainerWidget->GetPersistentState().LayerId;
			if (LastRetainerLayerId != RetainerLayerId)
			{
				// 레이어를 다시 계산하되 Tick을 실행 중인 Slate 프록시 목록은 유지한다.
				LastRetainerLayerId = RetainerLayerId;
				RetainerWidget->InvalidateRootLayout();
				RetainerWidget->Invalidate(EInvalidateWidgetReason::Paint);
			}
		}
		if (UMaterialInstanceDynamic* MaskEffect = MapRetainer->GetEffectMaterial())
		{
			const FVector2D MaskSize = MapRetainer->GetCachedGeometry().GetLocalSize();
			if (MaskSize.X > 0.0 && MaskSize.Y > 0.0
				&& (!MaskSize.Equals(LastMaskSize, 0.1) || LastMaskMaterial.Get() != MaskEffect))
			{
				const float Height = static_cast<float>(MaskSize.Y);
				const float Radius = bMiniMode ? MiniMapCornerRadius : BigMapCornerRadius;
				MaskEffect->SetScalarParameterValue(TEXT("AspectX"), static_cast<float>(MaskSize.X / MaskSize.Y));
				MaskEffect->SetScalarParameterValue(TEXT("Radius"), 2.f * Radius / Height);
				MaskEffect->SetScalarParameterValue(TEXT("AA"), 2.f / Height);
				LastMaskSize = MaskSize;
				LastMaskMaterial = MaskEffect;
				if (RetainerWidget.IsValid())
				{
					RetainerWidget->InvalidateRootLayout();
					RetainerWidget->Invalidate(EInvalidateWidgetReason::Paint);
				}
			}
		}
	}
	if (!MapSubsystem.IsValid() || !MapSubsystem->IsActive()) return;
	if (!LastViewSize.Equals(MyGeometry.GetLocalSize(), 0.1))
	{
		LastViewSize = MyGeometry.GetLocalSize();
		if (bMiniMode && bHasFootprint)
		{
			FVector2D Center = FVector2D::ZeroVector;
			for (const FVector2D& Point : CameraFootprint) Center += Point * 0.25;
			SetView(Center, ViewWorldWidth);
		}
		else SetView(ViewCenter, ViewWorldWidth);
	}
	RefreshCameraFootprint(false);
	if (bHasBuyablePlot && !USettingsManagerSubsystem::IsReduceMotion(this))
	{
		PulseElapsed = FMath::Fmod(PulseElapsed + InDeltaTime, 1.6f);
		bThrottledRepaintPending = true;
	}
	RepaintThrottleElapsed += InDeltaTime;
	if (bThrottledRepaintPending && RepaintThrottleElapsed >= CVarCityMapRepaintInterval.GetValueOnGameThread())
	{
		RepaintThrottleElapsed = 0.f;
		bThrottledRepaintPending = false;
		Invalidate(EInvalidateWidgetReason::Paint);
	}
}

int32 UCityMapViewWidget::NativePaint(const FPaintArgs& Args, const FGeometry& AllottedGeometry,
	const FSlateRect& MyCullingRect, FSlateWindowElementList& OutDrawElements, int32 LayerId,
	const FWidgetStyle& InWidgetStyle, bool bParentEnabled) const
{
	int32 Layer = Super::NativePaint(Args, AllottedGeometry, MyCullingRect, OutDrawElements,
		LayerId, InWidgetStyle, bParentEnabled);
	const UCityMapConfig* Config = GetMapConfig();
	const UCityMapSubsystem* Map = MapSubsystem.Get();
	const FVector2D Size = AllottedGeometry.GetLocalSize();
	if (!Config || !Map || !Map->IsActive() || ViewWorldWidth <= 0.f || Size.X <= 0.0 || Size.Y <= 0.0) return Layer;
	const FLinearColor Tint = InWidgetStyle.GetColorAndOpacityTint();
	const float MapUnit = MapUnitsToLocal(1.f, Size, *Config);
	OutDrawElements.PushClip(FSlateClippingZone(AllottedGeometry));
	const FLinearColor Sea = FLinearColor::FromSRGBColor(FColor(0x1C, 0x4C, 0x6B));
	CityMapDrawRect(OutDrawElements, ++Layer, AllottedGeometry, FVector2D::ZeroVector, Size, Sea * Tint);
	if (Config->MapTexture)
	{
		const FVector2D TextureMin = WorldToLocal(FVector2D(Config->WorldBounds.Max.X, Config->WorldBounds.Min.Y), Size);
		const FVector2D TextureMax = WorldToLocal(FVector2D(Config->WorldBounds.Min.X, Config->WorldBounds.Max.Y), Size);
		FSlateBrush TextureBrush;
		TextureBrush.DrawAs = ESlateBrushDrawType::Image;
		TextureBrush.SetResourceObject(Config->MapTexture);
		if (TextureMax.X > TextureMin.X && TextureMax.Y > TextureMin.Y)
		{
			FSlateDrawElement::MakeBox(OutDrawElements, ++Layer,
				AllottedGeometry.ToPaintGeometry(FVector2f(TextureMax - TextureMin),
					FSlateLayoutTransform(FVector2f(TextureMin))),
				&TextureBrush, ESlateDrawEffect::None, Tint);
		}
	}
	for (const FCityMapPlotView& Plot : Map->GetPlots())
	{
		FLinearColor Fill = Config->OccFill;
		FLinearColor Line = Config->OccLine;
		if (Plot.State == ECityMapPlotState::Mine) { Fill = Config->MineFill; Line = Config->MineLine; }
		else if (Plot.State == ECityMapPlotState::Buyable) { Fill = Config->BuyFill; Line = Config->BuyLine; }
		for (const FBox2D& Area : Plot.WorldRects)
		{
			const FVector2D A = WorldToLocal(FVector2D(Area.Min.X, Area.Min.Y), Size);
			const FVector2D B = WorldToLocal(FVector2D(Area.Max.X, Area.Max.Y), Size);
			const FVector2D Min(FMath::Min(A.X, B.X), FMath::Min(A.Y, B.Y));
			const FVector2D Max(FMath::Max(A.X, B.X), FMath::Max(A.Y, B.Y));
			if (Plot.State == ECityMapPlotState::Buyable)
			{
				const float Alpha = USettingsManagerSubsystem::IsReduceMotion(this) ? 0.7f
					: 0.775f + 0.225f * FMath::Sin(PulseElapsed * UE_TWO_PI / 1.6f);
				CityMapDrawOutline(OutDrawElements, Layer + 1, AllottedGeometry,
					Min - FVector2D(6.f * MapUnit), Max + FVector2D(6.f * MapUnit),
					Line.CopyWithNewOpacity(Line.A * Alpha) * Tint, (bMiniMode ? 10.f : 6.f) * MapUnit);
			}
			CityMapDrawRect(OutDrawElements, Layer + 2, AllottedGeometry, Min, Max, Fill * Tint);
			CityMapDrawOutline(OutDrawElements, Layer + 3, AllottedGeometry, Min, Max, Line * Tint,
				(bMiniMode ? (Plot.State == ECityMapPlotState::NeedsClearing ? 5.f : 6.f)
					: (Plot.State == ECityMapPlotState::NeedsClearing ? 3.f : 4.f)) * MapUnit);
			if (SelectedPlotId == Plot.PlotId)
			{
				CityMapDrawOutline(OutDrawElements, Layer + 4, AllottedGeometry, Min, Max,
					FLinearColor(1.f, 1.f, 1.f, 1.f) * Tint, 6.f * MapUnit);
			}
		}
	}
	Layer += 4;
	const FCityMapFactoryView* Factory = Map->GetFactory();
	if (Factory && Factory->WorldCorners.Num() == 4)
	{
		FVector2D Footprint[4];
		for (int32 Index = 0; Index < 4; ++Index)
		{
			Footprint[Index] = WorldToLocal(Factory->WorldCorners[Index], Size);
		}
		const TArray<FVector2D> FootprintOutline = {
			Footprint[0], Footprint[1], Footprint[2], Footprint[3], Footprint[0]
		};
		CityMapDrawQuad(OutDrawElements, Layer + 1, AllottedGeometry, Footprint,
			Config->FactoryFill * Tint);
		FSlateDrawElement::MakeLines(OutDrawElements, Layer + 2, AllottedGeometry.ToPaintGeometry(),
			FootprintOutline, ESlateDrawEffect::None, Config->FactoryLine * Tint, true,
			(bMiniMode ? 7.f : 5.f) * MapUnit);
		if (!SelectedPlotId.IsNone() && SelectedPlotId == Factory->PlotId)
		{
			FSlateDrawElement::MakeLines(OutDrawElements, Layer + 3, AllottedGeometry.ToPaintGeometry(),
				FootprintOutline, ESlateDrawEffect::None, FLinearColor::White * Tint, true, 2.f * MapUnit);
		}
		Layer += 3;
	}
	for (const FCityMapCompanyView& Company : Map->GetCompanies())
	{
		if (!Company.bHasAnchor || Company.State == EAcqState::Cleared) continue;
		const FVector2D Point = WorldToLocal(Company.WorldXY, Size);
		const float Radius = CityMapPinRadiusUnits(bMiniMode, Company.State) * MapUnit;
		const float PinStroke = 4.f * MapUnit;
		FLinearColor Color = Config->PinNotAcquired;
		if (Company.State == EAcqState::Milking) Color = Config->PinMilking;
		else if (Company.State == EAcqState::Depleted) Color = Config->PinDepleted;
		if (SelectedCompanyKey == Company.Key)
		{
			CityMapDrawDisc(OutDrawElements, Layer + 1, AllottedGeometry, Point, Radius + PinStroke,
				FLinearColor::White * Tint);
		}
		else CityMapDrawDisc(OutDrawElements, Layer + 2, AllottedGeometry, Point, Radius + PinStroke,
			FLinearColor::FromSRGBColor(FColor(0x0B, 0x0F, 0x16)) * Tint);
		CityMapDrawDisc(OutDrawElements, Layer + 3, AllottedGeometry, Point, Radius, Color * Tint);
		if (!bMiniMode && Company.State == EAcqState::Depleted && LabelFont)
		{
			const FSlateFontInfo AlertStyle(LabelFont, FMath::Max(8, FMath::RoundToInt(20.f * MapUnit)));
			const FString AlertLabel(TEXT("!"));
			const FVector2D AlertSize = FSlateApplication::Get().GetRenderer()->GetFontMeasureService()->Measure(AlertLabel, AlertStyle);
			FSlateDrawElement::MakeText(OutDrawElements, Layer + 4,
				AllottedGeometry.ToPaintGeometry(FVector2f(AlertSize),
					FSlateLayoutTransform(FVector2f(Point + FVector2D(-AlertSize.X * 0.5, 7.f * MapUnit - AlertSize.Y)))),
				AlertLabel, AlertStyle, ESlateDrawEffect::None, FLinearColor::Black * Tint);
		}
	}
	Layer += 4;
	for (const FCityMapPlayerBuildingView& Building : Map->GetPlayerBuildings())
	{
		const FVector2D Point = WorldToLocal(Building.WorldXY, Size);
		const float Radius = CityMapPinRadiusUnits(bMiniMode, EAcqState::NotAcquired) * MapUnit;
		const float PinStroke = 4.f * MapUnit;
		CityMapDrawDisc(OutDrawElements, Layer + 1, AllottedGeometry, Point, Radius + PinStroke,
			FLinearColor::FromSRGBColor(FColor(0x0B, 0x0F, 0x16)) * Tint);
		CityMapDrawDisc(OutDrawElements, Layer + 2, AllottedGeometry, Point, Radius, Config->MineLine * Tint);
	}
	Layer += 2;
	for (const FCityMapPlotView& Plot : Map->GetPlots())
	{
		if (Plot.PlotId != FName(TEXT("WPO_01"))) continue;
		const FVector2D Point = WorldToLocal(Plot.WorldCenter, Size);
		const FVector2D BodyMin = Point + FVector2D(-16.f, -24.f) * MapUnit;
		const FVector2D BodyMax = Point + FVector2D(16.f, 20.f) * MapUnit;
		CityMapDrawRect(OutDrawElements, Layer + 1, AllottedGeometry,
			BodyMin, BodyMax, FLinearColor::FromSRGBColor(FColor(0xBF, 0xE3, 0xFF)) * Tint);
		CityMapDrawOutline(OutDrawElements, Layer + 2, AllottedGeometry,
			BodyMin, BodyMax, FLinearColor::FromSRGBColor(FColor(0x0B, 0x0F, 0x16)) * Tint, 4.f * MapUnit);
		for (int32 Row = 0; Row < 3; ++Row)
		{
			for (int32 Column = 0; Column < 2; ++Column)
			{
				const FVector2D WindowStart = Point + FVector2D(-8.f + 10.f * Column, -14.f + 10.f * Row) * MapUnit;
				const TArray<FVector2D> WindowLine = { WindowStart, WindowStart + FVector2D(6.f * MapUnit, 0.f) };
				FSlateDrawElement::MakeLines(OutDrawElements, Layer + 3, AllottedGeometry.ToPaintGeometry(),
					WindowLine, ESlateDrawEffect::None,
					FLinearColor::FromSRGBColor(FColor(0x2C, 0x77, 0xBD)) * Tint, true, 3.f * MapUnit);
			}
		}
		break;
	}
	Layer += 3;
	if (Factory && Factory->WorldCorners.Num() == 4)
	{
		const FVector2D Point = WorldToLocal(Factory->WorldCenter, Size);
		const FLinearColor Dark = FLinearColor::FromSRGBColor(FColor(0x0B, 0x0F, 0x16)) * Tint;
		const FVector2D BodyMin = Point + FVector2D(-20.f, -7.f) * MapUnit;
		const FVector2D BodyMax = Point + FVector2D(20.f, 15.f) * MapUnit;
		const FVector2D StackMin = Point + FVector2D(10.f, -23.f) * MapUnit;
		const FVector2D StackMax = Point + FVector2D(17.f, -7.f) * MapUnit;
		CityMapDrawRect(OutDrawElements, Layer + 1, AllottedGeometry, BodyMin, BodyMax, Dark);
		CityMapDrawRect(OutDrawElements, Layer + 1, AllottedGeometry, StackMin, StackMax, Dark);
		CityMapDrawRect(OutDrawElements, Layer + 2, AllottedGeometry,
			BodyMin + FVector2D(3.f * MapUnit), BodyMax - FVector2D(3.f * MapUnit), Config->FactoryLine * Tint);
		CityMapDrawRect(OutDrawElements, Layer + 2, AllottedGeometry,
			StackMin + FVector2D(2.f * MapUnit), StackMax - FVector2D(2.f * MapUnit), Config->FactoryLine * Tint);
		for (int32 Index = 0; Index < 3; ++Index)
		{
			const FVector2D WindowMin = Point + FVector2D(-13.f + 10.f * Index, 3.f) * MapUnit;
			CityMapDrawRect(OutDrawElements, Layer + 3, AllottedGeometry,
				WindowMin, WindowMin + FVector2D(5.f, 5.f) * MapUnit, Dark);
		}
		Layer += 3;
	}
	if (bHasFootprint)
	{
		FVector2D Points[4];
		for (int32 Index = 0; Index < 4; ++Index) Points[Index] = WorldToLocal(CameraFootprint[Index], Size);
		CityMapDrawQuad(OutDrawElements, Layer + 1, AllottedGeometry, Points, FLinearColor(1.f, 1.f, 1.f, 0.14f) * Tint);
		const TArray<FVector2D> Outline = { Points[0], Points[1], Points[2], Points[3], Points[0] };
		FSlateDrawElement::MakeLines(OutDrawElements, Layer + 2, AllottedGeometry.ToPaintGeometry(),
			Outline, ESlateDrawEffect::None, FLinearColor::White * Tint, true, (bMiniMode ? 7.f : 5.f) * MapUnit);
		Layer += 2;
	}
	if (!bMiniMode && LabelFont && PriceFont)
	{
		const UGameInstance* GameInstance = GetGameInstance();
		const UResourceItemManager* Resources = GameInstance ? GameInstance->GetSubsystem<UResourceItemManager>() : nullptr;
		const int64 Money = Resources ? Resources->GetResourceAmount(EResourceType::Money) : 0;
		FSlateFontInfo NameStyle(LabelFont, CityMapViewMath::MapFontPointSize(22.f, MapUnit));
		NameStyle.OutlineSettings.OutlineSize = FMath::RoundToInt(3.f * MapUnit);
		NameStyle.OutlineSettings.OutlineColor = FLinearColor::Black;
		FSlateFontInfo PriceStyle(PriceFont, CityMapViewMath::MapFontPointSize(24.f, MapUnit), FName(TEXT("SemiBold")));
		PriceStyle.OutlineSettings.OutlineSize = FMath::RoundToInt(3.5f * MapUnit);
		PriceStyle.OutlineSettings.OutlineColor = FLinearColor::Black;
		const TSharedRef<FSlateFontMeasure> Measure = FSlateApplication::Get().GetRenderer()->GetFontMeasureService();
		for (const FCityMapPlotView& Plot : Map->GetPlots())
		{
			const FVector2D Center = WorldToLocal(Plot.WorldCenter, Size);
			FBox2D ScreenBounds(ForceInit);
			for (const FBox2D& Area : Plot.WorldRects)
			{
				ScreenBounds += WorldToLocal(Area.Min, Size);
				ScreenBounds += WorldToLocal(Area.Max, Size);
			}
			const FString& Name = Plot.Label.ToString();
			if (!Name.IsEmpty() && ScreenBounds.bIsValid)
			{
				const FVector2D TextSize = Measure->Measure(Name, NameStyle);
				const FVector2D LabelOrigin = ScreenBounds.Min + FVector2D(10.f * MapUnit, 28.f * MapUnit - TextSize.Y);
				FSlateDrawElement::MakeText(OutDrawElements, Layer + 1,
					AllottedGeometry.ToPaintGeometry(FVector2f(TextSize),
						FSlateLayoutTransform(FVector2f(LabelOrigin))),
					Name, NameStyle, ESlateDrawEffect::None, FLinearColor::White * Tint);
			}
			if (Plot.State == ECityMapPlotState::Buyable && Plot.Price > 0)
			{
				TPair<int64, FString>& PriceLabel = PlotPriceLabels.FindOrAdd(Plot.PlotId);
				if (PriceLabel.Value.IsEmpty() || PriceLabel.Key != Plot.Price)
				{
					PriceLabel.Key = Plot.Price;
					PriceLabel.Value = UGlobalUtilFunctions::FormatKoreanUnitsDetailed(Plot.Price, 2).ToString();
				}
				const FString& Price = PriceLabel.Value;
				const FVector2D TextSize = Measure->Measure(Price, PriceStyle);
				FSlateDrawElement::MakeText(OutDrawElements, Layer + 2,
					AllottedGeometry.ToPaintGeometry(FVector2f(TextSize),
						FSlateLayoutTransform(FVector2f(Center + FVector2D(-TextSize.X * 0.5, 10.f * MapUnit - TextSize.Y)))),
					Price, PriceStyle, ESlateDrawEffect::None,
					(Plot.Price <= Money ? Config->BuyLine : FLinearColor::FromSRGBColor(FColor(255, 138, 126))) * Tint);
			}
		}
		if (Factory && Factory->WorldCorners.Num() == 4 && !Factory->Name.IsEmpty())
		{
			const FString& FactoryName = Factory->Name.ToString();
			const FVector2D TextSize = Measure->Measure(FactoryName, NameStyle);
			const FVector2D Point = WorldToLocal(Factory->WorldCenter, Size);
			const FVector2D LabelOrigin = Point + FVector2D(-TextSize.X * 0.5, 21.f * MapUnit);
			FSlateDrawElement::MakeText(OutDrawElements, Layer + 3,
				AllottedGeometry.ToPaintGeometry(FVector2f(TextSize),
					FSlateLayoutTransform(FVector2f(LabelOrigin))),
				FactoryName, NameStyle, ESlateDrawEffect::None, Config->FactoryLine * Tint);
		}
		Layer += 3;
	}
	const float FrameRadius = bMiniMode ? MiniMapCornerRadius : BigMapCornerRadius;
	const float FrameWidth = bMiniMode ? MiniMapRimWidth : BigMapRimWidth;
	const FSlateRoundedBoxBrush FrameBrush(FLinearColor::Transparent, FrameRadius,
		FLinearColor::FromSRGBColor(FColor(0x09, 0x0C, 0x12)) * Tint, FrameWidth);
	FSlateDrawElement::MakeBox(OutDrawElements, ++Layer, AllottedGeometry.ToPaintGeometry(),
		&FrameBrush, ESlateDrawEffect::None, FLinearColor::Transparent);
	OutDrawElements.PopClip();
	return Layer;
}

void UCityMapViewWidget::FinishPointer(const FGeometry& Geometry, const FVector2D& AbsolutePosition)
{
	if (!bPointerDown) return;
	const bool bWasTap = !bDragging && !CityMapViewMath::IsDrag(PointerStart, AbsolutePosition);
	bPointerDown = false;
	bDragging = false;
	bTouchPointer = false;
	ActivePointerIndex = ActiveUserIndex = INDEX_NONE;
	if (!bWasTap || bMiniMode || !MapSubsystem.IsValid()) return;
	const FVector2D Size = Geometry.GetLocalSize();
	const UCityMapConfig* Config = GetMapConfig();
	if (!Config) return;
	TArray<CityMapViewMath::FPinHit> Pins;
	TArray<CityMapViewMath::FPlotHit> Plots;
	for (const FCityMapCompanyView& Company : MapSubsystem->GetCompanies())
	{
		if (Company.bHasAnchor && Company.State != EAcqState::Cleared)
		{
			Pins.Add({ Company.Key, Geometry.LocalToAbsolute(WorldToLocal(Company.WorldXY, Size)),
				MapUnitsToLocal(CityMapPinRadiusUnits(bMiniMode, Company.State), Size, *Config) });
		}
	}
	const FVector2D PhysicalUnit = Geometry.LocalToAbsolute(FVector2D(1, 0)) - Geometry.LocalToAbsolute(FVector2D::ZeroVector);
	const float Scale = static_cast<float>(PhysicalUnit.Size());
	const int32 PinKey = CityMapViewMath::HitTestPins(AbsolutePosition, Pins, Scale);
	if (PinKey != 0) { OnPicked.Broadcast(NAME_None, PinKey); return; }
	for (const FCityMapPlotView& Plot : MapSubsystem->GetPlots())
	{
		for (const FBox2D& Area : Plot.WorldRects)
		{
			const FVector2D A = Geometry.LocalToAbsolute(WorldToLocal(Area.Min, Size));
			const FVector2D B = Geometry.LocalToAbsolute(WorldToLocal(Area.Max, Size));
			Plots.Add({ Plot.PlotId, FBox2D(FVector2D(FMath::Min(A.X, B.X), FMath::Min(A.Y, B.Y)),
				FVector2D(FMath::Max(A.X, B.X), FMath::Max(A.Y, B.Y))) });
		}
	}
	const FName PlotId = CityMapViewMath::HitTestPlots(AbsolutePosition, Plots);
	if (!PlotId.IsNone()) OnPicked.Broadcast(PlotId, 0);
}

FReply UCityMapViewWidget::NativeOnMouseButtonDown(const FGeometry& InGeometry, const FPointerEvent& InMouseEvent)
{
	if (bMiniMode || bPointerDown || InMouseEvent.GetEffectingButton() != EKeys::LeftMouseButton) return FReply::Unhandled();
	bPointerDown = true;
	bDragging = false;
	bTouchPointer = false;
	ActivePointerIndex = InMouseEvent.GetPointerIndex();
	ActiveUserIndex = InMouseEvent.GetUserIndex();
	PointerStart = PointerLast = InMouseEvent.GetScreenSpacePosition();
	return FReply::Handled().CaptureMouse(TakeWidget());
}

FReply UCityMapViewWidget::NativeOnMouseMove(const FGeometry& InGeometry, const FPointerEvent& InMouseEvent)
{
	if (!bPointerDown || bMiniMode || bTouchPointer || ActivePointerIndex != InMouseEvent.GetPointerIndex()
		|| ActiveUserIndex != InMouseEvent.GetUserIndex()) return FReply::Unhandled();
	const FVector2D Position = InMouseEvent.GetScreenSpacePosition();
	bDragging |= CityMapViewMath::IsDrag(PointerStart, Position);
	if (bDragging) PanByScreenDelta(Position - PointerLast);
	PointerLast = Position;
	return FReply::Handled();
}

FReply UCityMapViewWidget::NativeOnMouseButtonUp(const FGeometry& InGeometry, const FPointerEvent& InMouseEvent)
{
	if (bMiniMode || bTouchPointer || InMouseEvent.GetEffectingButton() != EKeys::LeftMouseButton || !bPointerDown
		|| ActivePointerIndex != InMouseEvent.GetPointerIndex() || ActiveUserIndex != InMouseEvent.GetUserIndex()) return FReply::Unhandled();
	FinishPointer(InGeometry, InMouseEvent.GetScreenSpacePosition());
	return FReply::Handled().ReleaseMouseCapture();
}

FReply UCityMapViewWidget::NativeOnTouchStarted(const FGeometry& InGeometry, const FPointerEvent& InGestureEvent)
{
	if (bMiniMode) return FReply::Unhandled();
	if (bPointerDown) return FReply::Handled();
	bPointerDown = true;
	bDragging = false;
	bTouchPointer = true;
	ActivePointerIndex = InGestureEvent.GetPointerIndex();
	ActiveUserIndex = InGestureEvent.GetUserIndex();
	PointerStart = PointerLast = InGestureEvent.GetScreenSpacePosition();
	return FReply::Handled().CaptureMouse(TakeWidget());
}

FReply UCityMapViewWidget::NativeOnTouchMoved(const FGeometry& InGeometry, const FPointerEvent& InGestureEvent)
{
	if (!bPointerDown || bMiniMode || !bTouchPointer) return FReply::Unhandled();
	if (ActivePointerIndex != InGestureEvent.GetPointerIndex() || ActiveUserIndex != InGestureEvent.GetUserIndex())
		return FReply::Handled();
	const FVector2D Position = InGestureEvent.GetScreenSpacePosition();
	bDragging |= CityMapViewMath::IsDrag(PointerStart, Position);
	if (bDragging) PanByScreenDelta(Position - PointerLast);
	PointerLast = Position;
	return FReply::Handled();
}

FReply UCityMapViewWidget::NativeOnTouchEnded(const FGeometry& InGeometry, const FPointerEvent& InGestureEvent)
{
	if (bMiniMode || !bPointerDown || !bTouchPointer) return FReply::Unhandled();
	if (ActivePointerIndex != InGestureEvent.GetPointerIndex() || ActiveUserIndex != InGestureEvent.GetUserIndex())
		return FReply::Handled();
	FinishPointer(InGeometry, InGestureEvent.GetScreenSpacePosition());
	return FReply::Handled().ReleaseMouseCapture();
}

void UCityMapViewWidget::NativeOnMouseCaptureLost(const FCaptureLostEvent& CaptureLostEvent)
{
	if (bPointerDown && ActiveUserIndex == CaptureLostEvent.UserIndex
		&& ActivePointerIndex == CaptureLostEvent.PointerIndex)
	{
		bPointerDown = false;
		bDragging = false;
		bTouchPointer = false;
		ActivePointerIndex = ActiveUserIndex = INDEX_NONE;
	}
	Super::NativeOnMouseCaptureLost(CaptureLostEvent);
}
