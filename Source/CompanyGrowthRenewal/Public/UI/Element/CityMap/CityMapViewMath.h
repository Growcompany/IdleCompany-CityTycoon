#pragma once

#include "CoreMinimal.h"
#include "SceneView.h"

namespace CityMapViewMath
{
	inline float MapFontPointSize(float SvgFontSize, float MapUnit)
	{
		return SvgFontSize * MapUnit * (72.f / 96.f);
	}

	struct FPinHit
	{
		int32 Key = 0;
		FVector2D ScreenCenter = FVector2D::ZeroVector;
		float Radius = 0.f;
	};

	struct FPlotHit
	{
		FName PlotId = NAME_None;
		FBox2D ScreenRect;
	};

	inline FVector2D ClampCenter(FVector2D Center, float ViewW, float ViewH, const FBox2D& Bounds)
	{
		if (!Bounds.bIsValid) return Center;
		const FVector2D BoundsCenter = Bounds.GetCenter();
		const double HalfX = FMath::Max(0.f, ViewH) * 0.5;
		const double HalfY = FMath::Max(0.f, ViewW) * 0.5;
		Center.X = HalfX * 2.0 >= Bounds.GetSize().X ? BoundsCenter.X
			: FMath::Clamp(Center.X, Bounds.Min.X + HalfX, Bounds.Max.X - HalfX);
		Center.Y = HalfY * 2.0 >= Bounds.GetSize().Y ? BoundsCenter.Y
			: FMath::Clamp(Center.Y, Bounds.Min.Y + HalfY, Bounds.Max.Y - HalfY);
		return Center;
	}

	inline int32 HitTestPins(const FVector2D& ScreenPoint, const TArray<FPinHit>& Pins, float ScreenScale = 1.f)
	{
		int32 BestKey = 0;
		double BestDistanceSquared = TNumericLimits<double>::Max();
		for (const FPinHit& Pin : Pins)
		{
			const double DistanceSquared = FVector2D::DistSquared(ScreenPoint, Pin.ScreenCenter);
			// 도형 반경만 DPI 변환하고 탭 여유는 물리 화면 픽셀로 고정한다.
			const double Radius = Pin.Radius * ScreenScale + 12.f;
			if (DistanceSquared <= Radius * Radius && DistanceSquared < BestDistanceSquared)
			{
				BestDistanceSquared = DistanceSquared;
				BestKey = Pin.Key;
			}
		}
		return BestKey;
	}

	inline FName HitTestPlots(const FVector2D& ScreenPoint, const TArray<FPlotHit>& Plots)
	{
		for (int32 Index = Plots.Num() - 1; Index >= 0; --Index)
		{
			if (Plots[Index].ScreenRect.IsInside(ScreenPoint)) return Plots[Index].PlotId;
		}
		return NAME_None;
	}

	inline bool IsDrag(const FVector2D& ScreenStart, const FVector2D& ScreenEnd)
	{
		return FVector2D::DistSquared(ScreenStart, ScreenEnd) >= 36.0;
	}

	inline bool ComputeViewTrapezoid(const FMatrix& InvViewProj, const FIntRect& ViewRect,
		float GroundZ, FVector2D Out[4])
	{
		if (!Out || ViewRect.Width() <= 0 || ViewRect.Height() <= 0) return false;
		const FVector2D Corners[4] = {
			FVector2D(ViewRect.Min.X, ViewRect.Min.Y), FVector2D(ViewRect.Max.X, ViewRect.Min.Y),
			FVector2D(ViewRect.Max.X, ViewRect.Max.Y), FVector2D(ViewRect.Min.X, ViewRect.Max.Y) };
		for (int32 Index = 0; Index < 4; ++Index)
		{
			FVector Origin;
			FVector Direction;
			FSceneView::DeprojectScreenToWorld(Corners[Index], ViewRect, InvViewProj, Origin, Direction);
			if (Direction.ContainsNaN() || FMath::Abs(Direction.Z) <= UE_SMALL_NUMBER) return false;
			const double RayDistance = (GroundZ - Origin.Z) / Direction.Z;
			if (RayDistance < 0.0) return false;
			const FVector Ground = Origin + Direction * RayDistance;
			if (Ground.ContainsNaN()) return false;
			Out[Index] = FVector2D(Ground);
		}
		return true;
	}
}
