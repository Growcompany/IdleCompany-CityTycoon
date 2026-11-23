#include "UI/Element/Common/IconBrushUtils.h"
#include "Components/Image.h"
#include "Engine/Texture2D.h"

void CGIconBrush::ApplyResource(UImage* Image, UObject* Resource, FVector2D ImageSize)
{
	if (!Image || !Resource) { return; }
	FSlateBrush Brush = Image->GetBrush();
	Brush.SetResourceObject(Resource);
	if (!ImageSize.IsZero())
	{
		Brush.ImageSize = ImageSize;
	}
	Image->SetBrush(Brush);
}

FVector2D CGIconBrush::FitSizeInBox(FVector2D SourceSize, FVector2D Bounds)
{
	if (SourceSize.X <= 0.0 || SourceSize.Y <= 0.0 || Bounds.Y <= 0.0)
	{
		return Bounds;
	}
	return SourceSize.X / SourceSize.Y >= Bounds.X / Bounds.Y
		? FVector2D(Bounds.X, Bounds.X * SourceSize.Y / SourceSize.X)
		: FVector2D(Bounds.Y * SourceSize.X / SourceSize.Y, Bounds.Y);
}

FVector2D CGIconBrush::FitInBox(const UObject* Resource, FVector2D Bounds)
{
	if (const UTexture2D* Texture = Cast<UTexture2D>(Resource))
	{
		return FitSizeInBox(FVector2D(Texture->GetSurfaceWidth(), Texture->GetSurfaceHeight()), Bounds);
	}
	return Bounds;
}
