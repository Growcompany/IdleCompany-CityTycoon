// Fill out your copyright notice in the Description page of Project Settings.

#include "UI/Element/Effects/TapRingWidget.h"

#include "Components/CanvasPanel.h"
#include "Components/CanvasPanelSlot.h"
#include "Engine/GameInstance.h"
#include "Engine/Texture2D.h"
#include "Manager/TableManagerSubsystem.h"
#include "Rendering/DrawElements.h"
#include "Table/UIVFXTexTable.h"

namespace
{
	// 단위는 화면 높이 1440 기준 UI 단위. 이름의 TapRing 접두 = unity 빌드에서 다른 cpp 의 익명 namespace 와 충돌 방지
	constexpr float TapRingDuration = 0.38f;
	constexpr float TapRingStartRadius = 20.f;
	constexpr float TapRingEndRadius = 90.f;
	// 퍼짐 곡선 1-(1-t)^n — 클수록 처음에 빨리 퍼지고 끝에서 오래 머문다
	constexpr float TapRingSpreadExponent = 4.f;
	// 연타해도 이 수를 넘지 않는다 (넘으면 가장 오래된 링을 버림)
	constexpr int32 TapRingMaxCount = 4;

	constexpr float TapRingLineStartThickness = 5.5f;
	constexpr float TapRingLineEndThickness = 1.5f;
	// 크림 선 양옆으로 비치는 어두운 테두리의 추가 폭과 진하기 — 흰 책상·밝은 잔디 위에서 선이 묻히지 않게 한다
	constexpr float TapRingOutlineExtra = 2.f;
	constexpr float TapRingOutlineOpacity = 0.42f;

	// 글로우 텍스처(ring_a)의 고리가 선 반경과 겹치도록 상자를 키우는 배율
	constexpr float TapRingGlowScale = 1.35f;
	constexpr float TapRingGlowOpacity = 0.6f;
	// 바닥 그림자 = 같은 텍스처를 어둡게 입혀 조금 더 크게, 아래로 내려 깐다
	constexpr float TapRingShadowSpread = 1.06f;
	constexpr float TapRingShadowDrop = 2.f;
	constexpr float TapRingShadowOpacity = 0.5f;

	// 누른 순간 번쩍이는 원판 — 링보다 먼저 끝나 첫인상만 만든다
	constexpr float TapRingDotDuration = 0.12f;
	constexpr float TapRingDotStartRadius = 8.f;
	constexpr float TapRingDotEndRadius = 30.f;
	constexpr float TapRingDotOpacity = 0.3f;

	constexpr int32 TapRingCircleSegments = 32;

	// 화면에서 #FFF9E7 로 보이는 크림
	const FLinearColor TapRingCream(1.f, 0.95f, 0.8f, 1.f);
	// sRGB 로 고른 값 — 그릴 때 리니어로 옮긴다
	const FColor TapRingOutlineSRGB(52, 33, 12);
	const FColor TapRingShadowSRGB(18, 12, 6);

	float TapRingEaseOutCubic(float A)
	{
		const float Rest = 1.f - A;
		return 1.f - Rest * Rest * Rest;
	}

	void DrawTapRingCircle(FSlateWindowElementList& OutDrawElements, int32 Layer, const FGeometry& Geo,
		const FVector2D& LocalCenter, float Radius, const FLinearColor& Color, float Thickness)
	{
		TArray<FVector2D> Points;
		Points.Reserve(TapRingCircleSegments + 1);
		for (int32 i = 0; i <= TapRingCircleSegments; ++i)
		{
			const float Angle = (2.f * PI * i) / TapRingCircleSegments;
			Points.Add(LocalCenter + FVector2D(FMath::Cos(Angle), FMath::Sin(Angle)) * Radius);
		}
		FSlateDrawElement::MakeLines(OutDrawElements, Layer, Geo.ToPaintGeometry(), Points,
			ESlateDrawEffect::None, Color, true, Thickness);
	}

	// 브러시를 중심 기준 정사각 상자로 그린다 (텍스처가 없으면 그리지 않음)
	void DrawTapRingBox(FSlateWindowElementList& OutDrawElements, int32 Layer, const FGeometry& Geo,
		const FVector2D& LocalCenter, float HalfSize, const FSlateBrush& Brush, const FLinearColor& Color)
	{
		FSlateDrawElement::MakeBox(OutDrawElements, Layer,
			Geo.ToPaintGeometry(FVector2f(HalfSize * 2.f, HalfSize * 2.f),
				FSlateLayoutTransform(FVector2f(LocalCenter - FVector2D(HalfSize, HalfSize)))),
			&Brush, ESlateDrawEffect::None, Color);
	}
}

UTapRingWidget* UTapRingWidget::CreateInCanvas(UUserWidget& OwningWidget, UCanvasPanel& HostCanvas)
{
	UTapRingWidget* Widget = CreateWidget<UTapRingWidget>(&OwningWidget, UTapRingWidget::StaticClass());
	if (!Widget)
	{
		return nullptr;
	}

	Widget->SetVisibility(ESlateVisibility::Collapsed);
	if (UCanvasPanelSlot* RingSlot = HostCanvas.AddChildToCanvas(Widget))
	{
		RingSlot->SetAnchors(FAnchors(0.f, 0.f, 1.f, 1.f));
		RingSlot->SetOffsets(FMargin(0.f));
		RingSlot->SetZOrder(HostZOrder);
	}
	return Widget;
}

void UTapRingWidget::NativeOnInitialized()
{
	Super::NativeOnInitialized();

	PressDotBrush.DrawAs = ESlateBrushDrawType::RoundedBox;
	PressDotBrush.TintColor = FSlateColor(FLinearColor::White);
	PressDotBrush.OutlineSettings.RoundingType = ESlateBrushRoundingType::HalfHeightRadius;
	PressDotBrush.OutlineSettings.Width = 0.f;

	UGameInstance* GI = GetGameInstance();
	UTableManagerSubsystem* TableMgr = GI ? GI->GetSubsystem<UTableManagerSubsystem>() : nullptr;
	FUIVFXTexRow VFXRow;
	if (TableMgr && TableMgr->GetUIVFXTexRow(TEXT("RingGlow"), VFXRow) && !VFXRow.Texture.IsNull())
	{
		if (UTexture2D* GlowTex = VFXRow.Texture.LoadSynchronous())
		{
			GlowBrush.SetResourceObject(GlowTex);
			GlowBrush.ImageSize = VFXRow.ImageSize;
		}
	}
	if (!GlowBrush.GetResourceObject())
	{
		UE_LOG(LogTemp, Warning, TEXT("[TapRing] DT_UIVFXTexture 의 RingGlow 행/텍스처가 없어 빛·그림자 없이 선만 그린다"));
	}
}

void UTapRingWidget::SpawnRing(const FVector2D& AbsolutePosition)
{
	if (ActiveRings.Num() >= TapRingMaxCount)
	{
		ActiveRings.RemoveAt(0, 1, EAllowShrinking::No);
	}
	FTapRing& Ring = ActiveRings.AddDefaulted_GetRef();
	Ring.AbsPos = AbsolutePosition;
	SetVisibility(ESlateVisibility::HitTestInvisible);
}

void UTapRingWidget::NativeTick(const FGeometry& MyGeometry, float InDeltaTime)
{
	Super::NativeTick(MyGeometry, InDeltaTime);

	for (int32 i = ActiveRings.Num() - 1; i >= 0; --i)
	{
		ActiveRings[i].Elapsed += InDeltaTime;
		if (ActiveRings[i].Elapsed >= TapRingDuration)
		{
			ActiveRings.RemoveAt(i, 1, EAllowShrinking::No);
		}
	}
	if (ActiveRings.Num() == 0)
	{
		SetVisibility(ESlateVisibility::Collapsed);
	}
}

int32 UTapRingWidget::NativePaint(const FPaintArgs& Args, const FGeometry& AllottedGeometry, const FSlateRect& MyCullingRect,
	FSlateWindowElementList& OutDrawElements, int32 LayerId, const FWidgetStyle& InWidgetStyle, bool bParentEnabled) const
{
	const int32 MaxLayer = Super::NativePaint(Args, AllottedGeometry, MyCullingRect, OutDrawElements, LayerId, InWidgetStyle, bParentEnabled);
	if (ActiveRings.Num() == 0)
	{
		return MaxLayer;
	}

	// 같은 층 안에서는 텍스처별로 묶여 순서가 섞일 수 있어 겹치는 요소마다 층을 나눈다 (아래 → 위)
	const int32 ShadowLayer = MaxLayer + 1;
	const int32 GlowLayer = MaxLayer + 2;
	const int32 DotLayer = MaxLayer + 3;
	const int32 OutlineLayer = MaxLayer + 4;
	const int32 LineLayer = MaxLayer + 5;

	const bool bHasGlow = GlowBrush.GetResourceObject() != nullptr;
	const FLinearColor OutlineColor(TapRingOutlineSRGB);
	const FLinearColor ShadowColor(TapRingShadowSRGB);

	// 누른 좌표는 데스크톱 공간인데 AllottedGeometry 는 윈도우 공간이다 —
	// 변환은 틱 공간(데스크톱) 지오메트리로, 그리기는 페인트 지오메트리로 한다 (두 로컬 공간은 같다)
	const FGeometry& DesktopGeo = GetTickSpaceGeometry();

	for (const FTapRing& Ring : ActiveRings)
	{
		const FVector2D Center = DesktopGeo.AbsoluteToLocal(Ring.AbsPos);
		const float T = FMath::Clamp(Ring.Elapsed / TapRingDuration, 0.f, 1.f);
		const float Spread = 1.f - FMath::Pow(1.f - T, TapRingSpreadExponent);
		const float Radius = FMath::Lerp(TapRingStartRadius, TapRingEndRadius, Spread);
		// 끝까지 진하게 버티다 마지막에 빠르게 사라진다
		const float Fade = 1.f - T * T;

		if (bHasGlow)
		{
			const float GlowHalf = Radius * TapRingGlowScale;
			DrawTapRingBox(OutDrawElements, ShadowLayer, AllottedGeometry,
				Center + FVector2D(0.f, TapRingShadowDrop), GlowHalf * TapRingShadowSpread, GlowBrush,
				ShadowColor.CopyWithNewOpacity(Fade * TapRingShadowOpacity));
			DrawTapRingBox(OutDrawElements, GlowLayer, AllottedGeometry, Center, GlowHalf, GlowBrush,
				TapRingCream.CopyWithNewOpacity(Fade * TapRingGlowOpacity));
		}

		const float DotT = Ring.Elapsed / TapRingDotDuration;
		if (DotT < 1.f)
		{
			const float DotRadius = FMath::Lerp(TapRingDotStartRadius, TapRingDotEndRadius, TapRingEaseOutCubic(DotT));
			DrawTapRingBox(OutDrawElements, DotLayer, AllottedGeometry, Center, DotRadius, PressDotBrush,
				TapRingCream.CopyWithNewOpacity(TapRingDotOpacity * (1.f - DotT)));
		}

		const float Thickness = FMath::Lerp(TapRingLineStartThickness, TapRingLineEndThickness, T);
		DrawTapRingCircle(OutDrawElements, OutlineLayer, AllottedGeometry, Center, Radius,
			OutlineColor.CopyWithNewOpacity(Fade * TapRingOutlineOpacity), Thickness + TapRingOutlineExtra);
		DrawTapRingCircle(OutDrawElements, LineLayer, AllottedGeometry, Center, Radius,
			TapRingCream.CopyWithNewOpacity(Fade), Thickness);
	}

	return LineLayer;
}
