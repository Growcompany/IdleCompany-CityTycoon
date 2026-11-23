// Fill out your copyright notice in the Description page of Project Settings.

#include "Misc/AutomationTest.h"

#include "Layout/ArrangedChildren.h"
#include "UI/Element/Common/STouchExtentBox.h"
#include "Widgets/Input/SButton.h"
#include "Widgets/Layout/SBox.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace
{
constexpr float TouchExtentTolerance = 0.01f;

bool RectEquals(FAutomationTestBase& Test, const TCHAR* What, const FSlateRect& Actual, const FSlateRect& Expected)
{
	const bool bOk = FMath::IsNearlyEqual(Actual.Left, Expected.Left, TouchExtentTolerance)
		&& FMath::IsNearlyEqual(Actual.Top, Expected.Top, TouchExtentTolerance)
		&& FMath::IsNearlyEqual(Actual.Right, Expected.Right, TouchExtentTolerance)
		&& FMath::IsNearlyEqual(Actual.Bottom, Expected.Bottom, TouchExtentTolerance);
	if (!bOk)
	{
		Test.AddError(FString::Printf(TEXT("%s: got (%.2f,%.2f,%.2f,%.2f) expected (%.2f,%.2f,%.2f,%.2f)"), What,
			Actual.Left, Actual.Top, Actual.Right, Actual.Bottom, Expected.Left, Expected.Top, Expected.Right, Expected.Bottom));
	}
	return bOk;
}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FTouchExtentRectTest,
	"CGR.UI.TouchExtent.Rect",
	EAutomationTestFlags::ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FTouchExtentRectTest::RunTest(const FString& Parameters)
{
	const FVector2f Plate(240.f, 72.f);
	const FVector2f Min(141.f, 141.f);

	// 가로는 이미 141 이상이라 그대로, 세로만 모자란 69 를 나눈다
	RectEquals(*this, TEXT("centered"), STouchExtentBox::ComputeTouchRect(Plate, Min, FVector2f(0.f, 0.f)), FSlateRect(0.f, -34.5f, 240.f, 106.5f));
	RectEquals(*this, TEXT("all below"), STouchExtentBox::ComputeTouchRect(Plate, Min, FVector2f(0.f, 1.f)), FSlateRect(0.f, 0.f, 240.f, 141.f));
	RectEquals(*this, TEXT("all above"), STouchExtentBox::ComputeTouchRect(Plate, Min, FVector2f(0.f, -1.f)), FSlateRect(0.f, -69.f, 240.f, 72.f));
	RectEquals(*this, TEXT("mostly above"), STouchExtentBox::ComputeTouchRect(Plate, Min, FVector2f(0.f, -0.2f)), FSlateRect(0.f, -41.4f, 240.f, 99.6f));
	RectEquals(*this, TEXT("narrow both axes"), STouchExtentBox::ComputeTouchRect(FVector2f(104.f, 67.f), Min, FVector2f(0.f, 0.f)), FSlateRect(-18.5f, -37.f, 122.5f, 104.f));
	RectEquals(*this, TEXT("already large"), STouchExtentBox::ComputeTouchRect(FVector2f(330.f, 182.f), Min, FVector2f(0.f, 0.f)), FSlateRect(0.f, 0.f, 330.f, 182.f));
	RectEquals(*this, TEXT("axis off"), STouchExtentBox::ComputeTouchRect(Plate, FVector2f(0.f, 141.f), FVector2f(0.f, 0.f)), FSlateRect(0.f, -34.5f, 240.f, 106.5f));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FTouchExtentArrangeTest,
	"CGR.UI.TouchExtent.ArrangeKeepsLayout",
	EAutomationTestFlags::ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FTouchExtentArrangeTest::RunTest(const FString& Parameters)
{
	TSharedRef<SBox> Plate = SNew(SBox).WidthOverride(240.f).HeightOverride(72.f);
	TSharedRef<STouchExtentBox> Box = SNew(STouchExtentBox).MinTouchSize(FVector2D(141.f, 141.f))[Plate];
	Box->SlatePrepass(1.f);

	// 부모가 보는 크기는 판의 것 그대로 ― 넓힌 히트는 레이아웃을 밀지 않는다
	TestTrue(TEXT("desired stays at plate size"), FVector2D(Box->GetDesiredSize()).Equals(FVector2D(240.f, 72.f), TouchExtentTolerance));

	const FGeometry Allotted = FGeometry::MakeRoot(FVector2f(240.f, 72.f), FSlateLayoutTransform());
	FArrangedChildren Arranged(EVisibility::All);
	Box->ArrangeChildren(Allotted, Arranged);
	if (!TestEqual(TEXT("hit button + content"), Arranged.Num(), 2)) { return false; }

	TestTrue(TEXT("hit button is first (painted under content)"), &Arranged[0].Widget.Get() == static_cast<SWidget*>(Box->GetHitButton().Get()));
	TestTrue(TEXT("hit is 240x141"), FVector2D(Arranged[0].Geometry.GetLocalSize()).Equals(FVector2D(240.f, 141.f), TouchExtentTolerance));
	TestTrue(TEXT("hit starts 34.5 above"), FVector2D(Arranged[0].Geometry.GetAccumulatedLayoutTransform().GetTranslation()).Equals(FVector2D(0.f, -34.5f), TouchExtentTolerance));
	TestTrue(TEXT("content keeps the allotted rect"), FVector2D(Arranged[1].Geometry.GetLocalSize()).Equals(FVector2D(240.f, 72.f), TouchExtentTolerance));

	// 내용이 접히면 빈 자리에 투명 히트가 남지 않는다
	Plate->SetVisibility(EVisibility::Collapsed);
	FArrangedChildren Hidden(EVisibility::All);
	Box->ArrangeChildren(Allotted, Hidden);
	bool bHitArranged = false;
	for (int32 Index = 0; Index < Hidden.Num(); ++Index)
	{
		bHitArranged |= &Hidden[Index].Widget.Get() == static_cast<SWidget*>(Box->GetHitButton().Get());
	}
	TestFalse(TEXT("collapsed content leaves no hit"), bHitArranged);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FTouchExtentForwardTest,
	"CGR.UI.TouchExtent.ForwardsClick",
	EAutomationTestFlags::ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FTouchExtentForwardTest::RunTest(const FString& Parameters)
{
	int32 Clicks = 0;
	TSharedRef<STouchExtentBox> Box = SNew(STouchExtentBox)
		.OnClicked(FSimpleDelegate::CreateLambda([&Clicks]() { ++Clicks; }))
		[
			SNew(SBox).WidthOverride(104.f).HeightOverride(67.f)
		];
	const TSharedPtr<SButton> Hit = Box->GetHitButton();
	if (!TestTrue(TEXT("hit button exists"), Hit.IsValid())) { return false; }
	Hit->SimulateClick();
	TestEqual(TEXT("edge tap reaches the owner once"), Clicks, 1);
	return true;
}

#endif
