#include "Data/CityMapConfig.h"

namespace
{
	// 시안 값은 sRGB 이고 알파는 이미 선형 비율이라 RGB 만 변환한다.
	FLinearColor CityMapSRGB(uint8 R, uint8 G, uint8 B, float A = 1.f)
	{
		FLinearColor Color = FLinearColor::FromSRGBColor(FColor(R, G, B));
		Color.A = A;
		return Color;
	}
}

UCityMapConfig::UCityMapConfig()
	: WorldBounds(FVector2D(-52948.418f, -99285.448f), FVector2D(54514.269f, 35042.910f))
	, MineFill(CityMapSRGB(61, 155, 224, 0.62f))
	, MineLine(CityMapSRGB(0x7C, 0xC4, 0xFF))
	, BuyFill(CityMapSRGB(78, 154, 63, 0.72f))
	, BuyLine(CityMapSRGB(0xA4, 0xEE, 0x74))
	, OccFill(CityMapSRGB(107, 87, 48, 0.62f))
	, OccLine(CityMapSRGB(0xFF, 0xB6, 0x48))
	, FactoryFill(CityMapSRGB(0xD7, 0x76, 0x32, 0.8f))
	, FactoryLine(CityMapSRGB(0xFF, 0xAD, 0x66))
	, PinNotAcquired(CityMapSRGB(0xE9, 0xEC, 0xF2))
	, PinMilking(CityMapSRGB(0xFF, 0xD2, 0x5A))
	, PinDepleted(CityMapSRGB(0xFF, 0x6B, 0x5E))
{
}
