#include "Misc/AutomationTest.h"
#include "Global/CityMapListRules.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace
{
	FCityMapPlotView Plot(FName Id, ECityMapPlotState State, int64 Price, int32 SortOrder)
	{
		FCityMapPlotView Result;
		Result.PlotId = Id;
		Result.State = State;
		Result.Price = Price;
		Result.SortOrder = SortOrder;
		return Result;
	}

	FCityMapCompanyView Company(int32 Key, EAcqState State, int64 Cost, bool bCanAcquire)
	{
		FCityMapCompanyView Result;
		Result.Key = Key;
		Result.State = State;
		Result.Cost = Cost;
		Result.bCanAcquire = bCanAcquire;
		return Result;
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCityMapPlotOrderTest, "CGR.CityMap.List.PlotOrder",
	EAutomationTestFlags::ApplicationContextMask | EAutomationTestFlags::ProductFilter)
bool FCityMapPlotOrderTest::RunTest(const FString& Parameters)
{
	const TArray<FCityMapPlotView> Plots = {
		Plot(TEXT("Mine"), ECityMapPlotState::Mine, 0, 0),
		Plot(TEXT("Clearing"), ECityMapPlotState::NeedsClearing, 20, 0),
		Plot(TEXT("BuyHighSort"), ECityMapPlotState::Buyable, 10, 5),
		Plot(TEXT("BuyLowSort"), ECityMapPlotState::Buyable, 10, 2),
		Plot(TEXT("BuyCheap"), ECityMapPlotState::Buyable, 5, 9)
	};
	TArray<int32> Indices;
	CityMapListRules::FilterSortPlots(Plots, ECityMapPlotFilter::All, Indices);
	const TArray<int32> Expected = { 4, 3, 2, 1, 0 };
	TestTrue(TEXT("Buyable first, then price, then authored SortOrder"), Indices == Expected);
	CityMapListRules::FilterSortPlots(Plots, ECityMapPlotFilter::Mine, Indices);
	TestEqual(TEXT("Mine filter has one row"), Indices.Num(), 1);
	if (Indices.Num() == 1) TestEqual(TEXT("Mine filter retains source index"), Indices[0], 0);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCityMapCompanyOrderTest, "CGR.CityMap.List.CompanyOrder",
	EAutomationTestFlags::ApplicationContextMask | EAutomationTestFlags::ProductFilter)
bool FCityMapCompanyOrderTest::RunTest(const FString& Parameters)
{
	const TArray<FCityMapCompanyView> Companies = {
		Company(10, EAcqState::Cleared, 1, false),
		Company(11, EAcqState::NotAcquired, 1, false),
		Company(12, EAcqState::NotAcquired, 100, true),
		Company(13, EAcqState::Milking, 2, false),
		Company(14, EAcqState::Depleted, 5, false),
		Company(15, EAcqState::Depleted, 2, false)
	};
	TArray<int32> Indices;
	CityMapListRules::FilterSortCompanies(Companies, ECityMapCompanyFilter::All, Indices);
	const TArray<int32> Expected = { 5, 4, 3, 2, 1, 0 };
	TestTrue(TEXT("Demolish, milking, acquirable, not acquired, cleared; cost breaks ties"), Indices == Expected);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCityMapAcquirableFilterTest, "CGR.CityMap.List.FilterAcquirableUsesCanAcquire",
	EAutomationTestFlags::ApplicationContextMask | EAutomationTestFlags::ProductFilter)
bool FCityMapAcquirableFilterTest::RunTest(const FString& Parameters)
{
	const TArray<FCityMapCompanyView> Companies = {
		Company(1, EAcqState::NotAcquired, 1, false),
		Company(2, EAcqState::NotAcquired, 1000000, true),
		Company(3, EAcqState::Depleted, 0, false)
	};
	TArray<int32> Indices;
	CityMapListRules::FilterSortCompanies(Companies, ECityMapCompanyFilter::Acquirable, Indices);
	const TArray<int32> Expected = { 1 };
	TestTrue(TEXT("Filter follows the authoritative CanAcquire result, not a local cost guess"), Indices == Expected);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCityMapBuyableNoteTest, "CGR.CityMap.List.NoteBuyableShort",
	EAutomationTestFlags::ApplicationContextMask | EAutomationTestFlags::ProductFilter)
bool FCityMapBuyableNoteTest::RunTest(const FString& Parameters)
{
	const FCityMapPlotView Buyable = Plot(TEXT("WPO_02_B"), ECityMapPlotState::Buyable, 45000, 0);
	TestEqual(TEXT("Short money uses the approved explanatory sentence"),
		CityMapListRules::GetPlotNote(Buyable, 44999).ToString(),
		FString(TEXT("돈이 부족합니다. 입주 회사는 모두 정리되었습니다.")));
	TestEqual(TEXT("Exact money is enough"),
		CityMapListRules::GetPlotNote(Buyable, 45000).ToString(),
		FString(TEXT("이 부지는 지금 바로 살 수 있습니다.")));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCityMapReselectTest, "CGR.CityMap.List.ReselectAfterFilterChange",
	EAutomationTestFlags::ApplicationContextMask | EAutomationTestFlags::ProductFilter)
bool FCityMapReselectTest::RunTest(const FString& Parameters)
{
	const TArray<int32> Filtered = { 4, 2 };
	TestEqual(TEXT("Filtered-out row falls back to first visible row"), CityMapListRules::ResolveSelection(Filtered, 3), 4);
	TestEqual(TEXT("Visible row retains its index"), CityMapListRules::ResolveSelection(Filtered, 2), 2);
	TestEqual(TEXT("Empty filter hides detail"), CityMapListRules::ResolveSelection(TArray<int32>(), 2), INDEX_NONE);

	TArray<FCityMapPlotView> FirstSnapshot = {
		Plot(TEXT("A"), ECityMapPlotState::Buyable, 1, 0),
		Plot(TEXT("B"), ECityMapPlotState::Buyable, 2, 0)
	};
	TArray<FCityMapPlotView> ReorderedSnapshot = { FirstSnapshot[1], FirstSnapshot[0] };
	const TArray<int32> Both = { 0, 1 };
	TestEqual(TEXT("Reordered snapshot preserves plot ID B"),
		CityMapListRules::ResolvePlotSelection(ReorderedSnapshot, Both, TEXT("B")), 0);
	TestEqual(TEXT("Removed plot falls back to first visible"),
		CityMapListRules::ResolvePlotSelection(ReorderedSnapshot, TArray<int32>{ 1 }, TEXT("B")), 1);
	const TArray<FCityMapCompanyView> ReorderedCompanies = {
		Company(20, EAcqState::Milking, 20, false),
		Company(10, EAcqState::Milking, 10, false)
	};
	TestEqual(TEXT("Reordered snapshot preserves company key 10"),
		CityMapListRules::ResolveCompanySelection(ReorderedCompanies, Both, 10), 1);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCityMapFlyDoubleTapTest, "CGR.CityMap.List.FlyToDoubleTap",
	EAutomationTestFlags::ApplicationContextMask | EAutomationTestFlags::ProductFilter)
bool FCityMapFlyDoubleTapTest::RunTest(const FString& Parameters)
{
	FCityMapFlyGate Gate;
	int32 FlyCalls = 0;
	int32 Notifications = 0;
	TestTrue(TEXT("First press queues flight"), Gate.TryBegin());
	TestFalse(TEXT("Second press cannot queue another flight"), Gate.TryBegin());
	TestTrue(TEXT("Deferred dispatch flies once"), Gate.Dispatch(
		[&FlyCalls]() { ++FlyCalls; return true; },
		[&Notifications]() { ++Notifications; }));
	TestFalse(TEXT("A second dispatch does nothing"), Gate.Dispatch(
		[&FlyCalls]() { ++FlyCalls; return true; },
		[&Notifications]() { ++Notifications; }));
	TestEqual(TEXT("Only one camera command"), FlyCalls, 1);
	TestEqual(TEXT("Only one successful notification"), Notifications, 1);
	return true;
}

#endif
