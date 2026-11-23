#include "Misc/AutomationTest.h"
#include "Global/CityMapProjection.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace
{
	FCityMapProjection MakeCityProjection()
	{
		FCityMapProjection Projection;
		Projection.WorldBounds = FBox2D(FVector2D(-38919.0, -90330.0), FVector2D(-3993.0, -24062.0));
		return Projection;
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FCGRCityMapProjectionKnownPointsTest,
	"CGR.CityMap.Projection.KnownPoints",
	EAutomationTestFlags::ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FCGRCityMapProjectionKnownPointsTest::RunTest(const FString& Parameters)
{
	const FCityMapProjection Projection = MakeCityProjection();

	const FVector2D UV = Projection.WorldToUV(FVector2D(-13382.0, -44618.0));
	TestEqual(TEXT("u grows with world +Y"), UV.X, 0.6898, 0.0005);
	TestEqual(TEXT("v grows toward world -X"), UV.Y, 0.2688, 0.0005);

	const FVector2D TopLeft = Projection.WorldToUV(FVector2D(-3993.0, -90330.0));
	TestEqual(TEXT("Max.X / Min.Y corner is the top-left of the map (u)"), TopLeft.X, 0.0, 1e-9);
	TestEqual(TEXT("Max.X / Min.Y corner is the top-left of the map (v)"), TopLeft.Y, 0.0, 1e-9);

	const FVector2D BottomRight = Projection.WorldToUV(FVector2D(-38919.0, -24062.0));
	TestEqual(TEXT("Min.X / Max.Y corner is the bottom-right of the map (u)"), BottomRight.X, 1.0, 1e-9);
	TestEqual(TEXT("Min.X / Max.Y corner is the bottom-right of the map (v)"), BottomRight.Y, 1.0, 1e-9);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FCGRCityMapProjectionRoundTripTest,
	"CGR.CityMap.Projection.RoundTrip",
	EAutomationTestFlags::ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FCGRCityMapProjectionRoundTripTest::RunTest(const FString& Parameters)
{
	const FCityMapProjection Projection = MakeCityProjection();

	const FVector2D Points[] = {
		FVector2D(-13382.0, -44618.0),
		FVector2D(-9182.0, -40036.0),
		FVector2D(-21904.0, -51226.0),
		FVector2D(-38000.5, -89000.25),
		FVector2D(-4500.75, -25000.125),
	};

	for (const FVector2D& WorldPoint : Points)
	{
		const FVector2D Back = Projection.UVToWorld(Projection.WorldToUV(WorldPoint));
		TestTrue(*FString::Printf(TEXT("Round trip of (%.2f, %.2f) stays within 1cm"), WorldPoint.X, WorldPoint.Y),
			FVector2D::Distance(WorldPoint, Back) < 1.0);
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FCGRCityMapProjectionRectToUVTest,
	"CGR.CityMap.Projection.RectToUV",
	EAutomationTestFlags::ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FCGRCityMapProjectionRectToUVTest::RunTest(const FString& Parameters)
{
	const FCityMapProjection Projection = MakeCityProjection();

	// WPO_02_A
	const FBox2D WorldRect(FVector2D(-13382.0, -44618.0), FVector2D(-9182.0, -40036.0));
	const FBox2D UVRect = Projection.WorldRectToUV(WorldRect);

	TestTrue(TEXT("UV rect is valid"), UVRect.bIsValid != 0);
	TestEqual(TEXT("Min.u comes from world Min.Y"), UVRect.Min.X, (-44618.0 + 90330.0) / 66268.0, 1e-6);
	TestEqual(TEXT("Max.u comes from world Max.Y"), UVRect.Max.X, (-40036.0 + 90330.0) / 66268.0, 1e-6);
	TestEqual(TEXT("Min.v comes from world Max.X (flipped)"), UVRect.Min.Y, (-3993.0 + 9182.0) / 34926.0, 1e-6);
	TestEqual(TEXT("Max.v comes from world Min.X (flipped)"), UVRect.Max.Y, (-3993.0 + 13382.0) / 34926.0, 1e-6);
	return true;
}

#endif
