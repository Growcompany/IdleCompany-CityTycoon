#include "Misc/AutomationTest.h"
#include "UI/Element/CityMap/CityMapViewMath.h"
#include "Camera/CameraTypes.h"

#if WITH_DEV_AUTOMATION_TESTS

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCityMapViewClampTest, "CGR.CityMap.View.ClampCenter",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)
bool FCityMapViewClampTest::RunTest(const FString& Parameters)
{
	const FBox2D Bounds(FVector2D(-100, -200), FVector2D(100, 200));
	TestTrue(TEXT("Inside stays"), CityMapViewMath::ClampCenter(FVector2D(10, 20), 80, 60, Bounds).Equals(FVector2D(10, 20)));
	TestTrue(TEXT("Outside clamps both axes"), CityMapViewMath::ClampCenter(FVector2D(200, -300), 80, 60, Bounds).Equals(FVector2D(70, -160)));
	TestTrue(TEXT("Oversized view centers"), CityMapViewMath::ClampCenter(FVector2D(90, 90), 500, 300, Bounds).Equals(Bounds.GetCenter()));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCityMapViewHitTest, "CGR.CityMap.View.HitTestPrefersPin",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)
bool FCityMapViewHitTest::RunTest(const FString& Parameters)
{
	TArray<CityMapViewMath::FPinHit> Pins;
	Pins.Add({ 17, FVector2D(50, 50), 4.f });
	TArray<CityMapViewMath::FPlotHit> Plots;
	Plots.Add({ FName(TEXT("PlotA")), FBox2D(FVector2D(20, 20), FVector2D(80, 80)) });
	const FVector2D Tap(62, 50);
	TestEqual(TEXT("Pin hit within 12px allowance"), CityMapViewMath::HitTestPins(Tap, Pins), 17);
	TestEqual(TEXT("Plot underneath also hits, caller uses pin first"), CityMapViewMath::HitTestPlots(Tap, Plots), FName(TEXT("PlotA")));
	TestEqual(TEXT("Half DPI keeps twelve physical pixels"),
		CityMapViewMath::HitTestPins(FVector2D(64, 50), Pins, 0.5f), 17);
	TestEqual(TEXT("Double DPI keeps twelve physical pixels"),
		CityMapViewMath::HitTestPins(FVector2D(69, 50), Pins, 2.f), 17);
	TestEqual(TEXT("Double DPI excludes outside allowance"),
		CityMapViewMath::HitTestPins(FVector2D(71, 50), Pins, 2.f), 0);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCityMapViewDragTest, "CGR.CityMap.View.DragIsNotTap",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)
bool FCityMapViewDragTest::RunTest(const FString& Parameters)
{
	TestFalse(TEXT("Five physical pixels is tap"), CityMapViewMath::IsDrag(FVector2D::ZeroVector, FVector2D(3, 4)));
	TestTrue(TEXT("Six physical pixels is drag"), CityMapViewMath::IsDrag(FVector2D::ZeroVector, FVector2D(0, 6)));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCityMapViewTrapezoidTest, "CGR.CityMap.View.TrapezoidWiderAtTop",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)
bool FCityMapViewTrapezoidTest::RunTest(const FString& Parameters)
{
	const FIntRect Rect(0, 0, 1920, 1080);
	FMinimalViewInfo Camera;
	Camera.ProjectionMode = ECameraProjectionMode::Perspective;
	Camera.Location = FVector(0, 0, 12000);
	Camera.Rotation = FRotator(-55, 0, 0);
	FSceneViewProjectionData Projection;
	Projection.SetViewRectangle(Rect);
	Projection.ViewOrigin = Camera.Location;
	Projection.ViewRotationMatrix = FInverseRotationMatrix(Camera.Rotation) * FMatrix(
		FPlane(0, 0, 1, 0), FPlane(1, 0, 0, 0), FPlane(0, 1, 0, 0), FPlane(0, 0, 0, 1));
	FMinimalViewInfo::CalculateProjectionMatrixGivenViewRectangle(Camera, AspectRatio_MaintainYFOV, Rect, Projection);
	FVector2D Ground[4];
	const bool bProjected = CityMapViewMath::ComputeViewTrapezoid(
		Projection.ComputeViewProjectionMatrix().Inverse(), Projection.GetConstrainedViewRect(), 0.f, Ground);
	TestTrue(TEXT("Ground intersections exist"), bProjected);
	if (bProjected)
	{
		TestTrue(TEXT("Far edge is wider"), FVector2D::Distance(Ground[0], Ground[1]) > FVector2D::Distance(Ground[3], Ground[2]));
	}
	const FIntRect TallerRect(0, 0, 1200, 900);
	FSceneViewProjectionData TallerProjection;
	TallerProjection.SetViewRectangle(TallerRect);
	TallerProjection.ViewOrigin = Camera.Location;
	TallerProjection.ViewRotationMatrix = Projection.ViewRotationMatrix;
	FMinimalViewInfo::CalculateProjectionMatrixGivenViewRectangle(Camera, AspectRatio_MaintainYFOV, TallerRect, TallerProjection);
	FVector2D TallerGround[4];
	const bool bTallerProjected = CityMapViewMath::ComputeViewTrapezoid(
		TallerProjection.ComputeViewProjectionMatrix().Inverse(), TallerProjection.GetConstrainedViewRect(), 0.f, TallerGround);
	TestTrue(TEXT("Resized viewport still intersects ground"), bTallerProjected);
	if (bProjected && bTallerProjected)
	{
		TestTrue(TEXT("Changed aspect changes footprint width"),
			!FMath::IsNearlyEqual(FVector2D::Distance(Ground[0], Ground[1]),
				FVector2D::Distance(TallerGround[0], TallerGround[1]), 1.f));
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCityMapLabelScaleTest, "CGR.CityMap.View.LabelsScaleWithView",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)
bool FCityMapLabelScaleTest::RunTest(const FString& Parameters)
{
	const float MockScale = 1.28f;
	const float OverviewScale = 1559.2f / (216000.f * 0.0335f);
	const float PlotWidth = 4582.f * 1559.2f / 216000.f;
	TestEqual(TEXT("SVG label uses one px-to-point conversion"),
		CityMapViewMath::MapFontPointSize(22.f, MockScale), 21.12f, 0.001f);
	for (float SvgSize : {22.f, 24.f})
	{
		const float Normal = CityMapViewMath::MapFontPointSize(SvgSize, MockScale);
		TestEqual(TEXT("Twofold zoom scales map text with plots"),
			CityMapViewMath::MapFontPointSize(SvgSize, MockScale * 2.f), Normal * 2.f, 0.001f);
		TestEqual(TEXT("Overview keeps text-to-plot ratio"),
			CityMapViewMath::MapFontPointSize(SvgSize, OverviewScale) / Normal,
			OverviewScale / MockScale, 0.001f);
	}
	TestTrue(TEXT("Four-em overview price fits a narrow subdivided plot"),
		CityMapViewMath::MapFontPointSize(24.f, OverviewScale) * (96.f / 72.f) * 4.f < PlotWidth);
	return true;
}

#endif
