#include "Global/CityMapProjection.h"

FVector2D FCityMapProjection::WorldToUV(const FVector2D& WorldXY) const
{
	const double SpanX = WorldBounds.Max.X - WorldBounds.Min.X;
	const double SpanY = WorldBounds.Max.Y - WorldBounds.Min.Y;
	if (FMath::IsNearlyZero(SpanX) || FMath::IsNearlyZero(SpanY))
	{
		return FVector2D::ZeroVector;
	}

	return FVector2D(
		(WorldXY.Y - WorldBounds.Min.Y) / SpanY,
		(WorldBounds.Max.X - WorldXY.X) / SpanX);
}

FVector2D FCityMapProjection::UVToWorld(const FVector2D& UV) const
{
	const double SpanX = WorldBounds.Max.X - WorldBounds.Min.X;
	const double SpanY = WorldBounds.Max.Y - WorldBounds.Min.Y;

	return FVector2D(
		WorldBounds.Max.X - UV.Y * SpanX,
		WorldBounds.Min.Y + UV.X * SpanY);
}

FBox2D FCityMapProjection::WorldRectToUV(const FBox2D& R) const
{
	FBox2D Out(ForceInit);
	Out += WorldToUV(FVector2D(R.Min.X, R.Min.Y));
	Out += WorldToUV(FVector2D(R.Min.X, R.Max.Y));
	Out += WorldToUV(FVector2D(R.Max.X, R.Min.Y));
	Out += WorldToUV(FVector2D(R.Max.X, R.Max.Y));
	return Out;
}
