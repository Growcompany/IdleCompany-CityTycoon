#if WITH_DEV_AUTOMATION_TESTS

#include "Engine/Engine.h"
#include "Engine/GameInstance.h"
#include "Engine/World.h"
#include "Manager/TableManagerSubsystem.h"
#include "Misc/AutomationTest.h"
#include "Table/CityCompanyData.h"
#include "Table/CityMapPlotRow.h"
#include "Table/CityPlotData.h"
#include "Table/GoalTable.h"

// 2026-10-28 부지 정리: 오른쪽(2-D)에서 왼쪽(7-B)으로 갈수록 땅값·회사값이 오른다.
namespace CityPlotOrderTests
{
	struct FStandaloneGameInstance
	{
		UGameInstance* Instance = nullptr;
		UWorld* TestWorld = nullptr;

		FStandaloneGameInstance()
		{
			if (GEngine)
			{
				Instance = NewObject<UGameInstance>(GEngine);
				Instance->InitializeStandalone();
				TestWorld = Instance->GetWorld();
			}
		}

		~FStandaloneGameInstance()
		{
			if (Instance)
			{
				Instance->Shutdown();
			}
			if (TestWorld)
			{
				TestWorld->SetGameInstance(nullptr);
				if (GEngine)
				{
					GEngine->DestroyWorldContext(TestWorld);
				}
				TestWorld->DestroyWorld(false);
			}
		}
	};

	struct FRenamedPlot
	{
		const TCHAR* Id;
		const TCHAR* Label;
		int32 Cols;
		int32 Rows;
		int32 Capacity;
		FVector2D Center;
		FBox2D Rect;
		TArray<int32> Occupants;
	};

	static TArray<FRenamedPlot> RenamedPlots()
	{
		return {
			{ TEXT("WPO_03_E"), TEXT("3-E"), 2, 1, 2, FVector2D(-14192.0, -51702.5),
				FBox2D(FVector2D(-16232.0, -53255.0), FVector2D(-12152.0, -50150.0)), { 17 } },
			{ TEXT("WPO_05_D"), TEXT("5-D"), 4, 1, 4, FVector2D(-28085.0, -51527.5),
				FBox2D(FVector2D(-32570.0, -53255.0), FVector2D(-23600.0, -49800.0)), { 3, 4 } },
			{ TEXT("WPO_07_A"), TEXT("7-A"), 2, 1, 2, FVector2D(-18145.0, -84800.0),
				FBox2D(FVector2D(-20290.0, -86500.0), FVector2D(-16000.0, -83100.0)), {} },
			{ TEXT("WPO_07_B"), TEXT("7-B"), 3, 2, 6, FVector2D(-25380.0, -85270.0),
				FBox2D(FVector2D(-28760.0, -87440.0), FVector2D(-22000.0, -83100.0)), { 34 } },
		};
	}

	struct FLandStep
	{
		const TCHAR* Id;
		int64 Price;
	};

	// 순서 = 싼 쪽부터. 땅값 = 3유효숫자(125,000 x 2^(순서-1)) x 채수 (2-D 50만 = 튜토리얼 M30 에서 살 수 있는 값).
	static const FLandStep LandLadder[] = {
		{ TEXT("WPO_02_D"), 500000LL }, { TEXT("WPO_02_C"), 1000000LL }, { TEXT("WPO_02_B"), 2000000LL },
		{ TEXT("WPO_02_A"), 4000000LL }, { TEXT("WPO_05_D"), 8000000LL }, { TEXT("WPO_03_E"), 8000000LL },
		{ TEXT("WPO_05_C"), 80000000LL }, { TEXT("WPO_03_D"), 96000000LL }, { TEXT("WPO_03_B"), 192000000LL },
		{ TEXT("WPO_05_B"), 640000000LL }, { TEXT("WPO_03_C"), 768000000LL }, { TEXT("WPO_03_A"), 1536000000LL },
		{ TEXT("WPO_05_A"), 5120000000LL }, { TEXT("WPO_06_C"), 10200000000LL }, { TEXT("WPO_04_D"), 12300000000LL },
		{ TEXT("WPO_04_B"), 24600000000LL }, { TEXT("WPO_06_B"), 81900000000LL }, { TEXT("WPO_04_C"), 98400000000LL },
		{ TEXT("WPO_04_A"), 196800000000LL }, { TEXT("WPO_06_A"), 655000000000LL }, { TEXT("WPO_07_A"), 262000000000LL },
		{ TEXT("WPO_07_B"), 1572000000000LL },
	};

	struct FCompanyStep
	{
		int32 Key;
		int64 Acquisition;
		int64 MarketCap;
	};

	static const FCompanyStep CompanyLadder[] = {
		{ 6, 99000LL, 283000LL }, { 23, 149000LL, 426000LL }, { 1, 223000LL, 637000LL },
		{ 5, 334000LL, 954000LL }, { 2, 501000LL, 1430000LL }, { 3, 754000LL, 2150000LL },
		{ 4, 1130000LL, 3230000LL }, { 17, 1690000LL, 4830000LL }, { 24, 2540000LL, 7260000LL },
		{ 29, 3810000LL, 10900000LL }, { 30, 5720000LL, 16300000LL }, { 19, 8580000LL, 24500000LL },
		{ 9, 12900000LL, 36900000LL }, { 20, 19300000LL, 55100000LL }, { 10, 28900000LL, 82600000LL },
		{ 13, 43300000LL, 124000000LL }, { 27, 64900000LL, 185000000LL }, { 36, 97400000LL, 278000000LL },
		{ 12, 146000000LL, 417000000LL }, { 22, 219000000LL, 626000000LL }, { 14, 329000000LL, 940000000LL },
		{ 39, 494000000LL, 1410000000LL }, { 11, 743000000LL, 2120000000LL }, { 32, 1110000000LL, 3170000000LL },
		{ 35, 1670000000LL, 4770000000LL }, { 15, 2500000000LL, 7140000000LL }, { 21, 3750000000LL, 10700000000LL },
		{ 18, 5610000000LL, 16000000000LL }, { 7, 8420000000LL, 24100000000LL }, { 31, 12700000000LL, 36300000000LL },
		{ 26, 19000000000LL, 54300000000LL }, { 16, 28500000000LL, 81400000000LL }, { 37, 42700000000LL, 122000000000LL },
		{ 8, 63800000000LL, 182000000000LL }, { 40, 144000000000LL, 411000000000LL }, { 25, 216000000000LL, 617000000000LL },
		{ 33, 325000000000LL, 929000000000LL }, { 28, 1620000000000LL, 4630000000000LL }, { 38, 1620000000000LL, 4630000000000LL },
		{ 34, 5000000000000LL, 14300000000000LL },
	};
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FCGRCityPlotOrderRenamedPlotsTest,
	"CGR.CityPlot.Order.RenamedPlots",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FCGRCityPlotOrderRenamedPlotsTest::RunTest(const FString& Parameters)
{
	CityPlotOrderTests::FStandaloneGameInstance Fixture;
	const UTableManagerSubsystem* Tables = Fixture.Instance ? Fixture.Instance->GetSubsystem<UTableManagerSubsystem>() : nullptr;
	if (!TestNotNull(TEXT("Initialized TableManager subsystem"), Tables)) return false;

	for (const CityPlotOrderTests::FRenamedPlot& Expect : CityPlotOrderTests::RenamedPlots())
	{
		bool bOk = false;
		const FCityPlotData Plot = Tables->GetCityPlotData(Expect.Id, bOk);
		if (!TestTrue(FString::Printf(TEXT("%s plot row exists"), Expect.Id), bOk)) continue;
		TestTrue(FString::Printf(TEXT("%s is placed in level"), Expect.Id), Plot.bPlacedInLevel);
		TestEqual(FString::Printf(TEXT("%s GridCols"), Expect.Id), Plot.GridCols, Expect.Cols);
		TestEqual(FString::Printf(TEXT("%s GridRows"), Expect.Id), Plot.GridRows, Expect.Rows);
		TestEqual(FString::Printf(TEXT("%s BuildingCapacity"), Expect.Id), Plot.BuildingCapacity, Expect.Capacity);
		TestTrue(FString::Printf(TEXT("%s Center"), Expect.Id),
			FVector2D(Plot.Center).Equals(Expect.Center, 1.0) && FMath::IsNearlyEqual(Plot.Center.Z, 10910.0, 1.0));
		TestTrue(FString::Printf(TEXT("%s occupants"), Expect.Id), Plot.OccupantCompanyKeys == Expect.Occupants);

		const FCityMapPlotRow* MapPlot = Tables->GetCityMapPlot(Expect.Id);
		if (!TestNotNull(FString::Printf(TEXT("%s map row exists"), Expect.Id), MapPlot)) continue;
		TestEqual(FString::Printf(TEXT("%s map label"), Expect.Id), MapPlot->MapLabel.ToString(), FString(Expect.Label));
		if (!TestEqual(FString::Printf(TEXT("%s has one rect"), Expect.Id), MapPlot->WorldRects.Num(), 1)) continue;
		const FBox2D& Rect = MapPlot->WorldRects[0];
		TestTrue(FString::Printf(TEXT("%s rect (%s)"), Expect.Id, *Rect.ToString()),
			Rect.Min.Equals(Expect.Rect.Min, 1.0) && Rect.Max.Equals(Expect.Rect.Max, 1.0));
	}

	for (const TCHAR* OldId : { TEXT("WPO_07"), TEXT("WPO_08"), TEXT("WPO_09"), TEXT("WPO_10") })
	{
		bool bOk = true;
		Tables->GetCityPlotData(OldId, bOk);
		TestFalse(FString::Printf(TEXT("old plot row %s is gone"), OldId), bOk);
		TestNull(FString::Printf(TEXT("old map row %s is gone"), OldId), Tables->GetCityMapPlot(OldId));
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FCGRCityPlotOrderLandLadderTest,
	"CGR.CityPlot.Order.LandLadder",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FCGRCityPlotOrderLandLadderTest::RunTest(const FString& Parameters)
{
	CityPlotOrderTests::FStandaloneGameInstance Fixture;
	const UTableManagerSubsystem* Tables = Fixture.Instance ? Fixture.Instance->GetSubsystem<UTableManagerSubsystem>() : nullptr;
	if (!TestNotNull(TEXT("Initialized TableManager subsystem"), Tables)) return false;

	int64 PreviousSlotPrice = 0;
	for (const CityPlotOrderTests::FLandStep& Step : CityPlotOrderTests::LandLadder)
	{
		bool bOk = false;
		const FCityPlotData Plot = Tables->GetCityPlotData(Step.Id, bOk);
		if (!TestTrue(FString::Printf(TEXT("%s plot row exists"), Step.Id), bOk)) continue;
		TestEqual(FString::Printf(TEXT("%s MoneyPrice"), Step.Id), Plot.MoneyPrice, Step.Price);
		if (!TestTrue(FString::Printf(TEXT("%s has capacity"), Step.Id), Plot.BuildingCapacity > 0)) continue;
		const int64 SlotPrice = Plot.MoneyPrice / Plot.BuildingCapacity;
		TestTrue(FString::Printf(TEXT("%s slot price %lld rises above %lld"), Step.Id, SlotPrice, PreviousSlotPrice),
			SlotPrice > PreviousSlotPrice);
		PreviousSlotPrice = SlotPrice;
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FCGRCityPlotOrderCompanyLadderTest,
	"CGR.CityPlot.Order.CompanyLadder",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FCGRCityPlotOrderCompanyLadderTest::RunTest(const FString& Parameters)
{
	CityPlotOrderTests::FStandaloneGameInstance Fixture;
	const UTableManagerSubsystem* Tables = Fixture.Instance ? Fixture.Instance->GetSubsystem<UTableManagerSubsystem>() : nullptr;
	if (!TestNotNull(TEXT("Initialized TableManager subsystem"), Tables)) return false;

	TMap<int32, int64> Acquisition;
	for (const CityPlotOrderTests::FCompanyStep& Step : CityPlotOrderTests::CompanyLadder)
	{
		FCityCompanyData Company;
		if (!TestTrue(FString::Printf(TEXT("company %d exists"), Step.Key), Tables->GetCityCompanyData(Step.Key, Company))) continue;
		TestEqual(FString::Printf(TEXT("company %d AcquisitionCost"), Step.Key), Company.AcquisitionCost, Step.Acquisition);
		TestEqual(FString::Printf(TEXT("company %d MarketCapValue"), Step.Key), Company.MarketCapValue, Step.MarketCap);
		Acquisition.Add(Step.Key, Company.AcquisitionCost);
	}

	const int64* First = Acquisition.Find(6);
	if (TestNotNull(TEXT("company 6 loaded"), First))
	{
		TestEqual(TEXT("company 6 keeps the tutorial price"), *First, int64(99000));
		for (const TPair<int32, int64>& Pair : Acquisition)
		{
			TestTrue(FString::Printf(TEXT("company 6 is cheapest (vs %d)"), Pair.Key), Pair.Key == 6 || Pair.Value > *First);
		}
	}

	// 부지 순서대로: 앞 부지의 가장 비싼 회사 < 다음 부지의 가장 싼 회사
	int64 PreviousMax = 0;
	const TCHAR* PreviousId = TEXT("start");
	for (const CityPlotOrderTests::FLandStep& Step : CityPlotOrderTests::LandLadder)
	{
		bool bOk = false;
		const FCityPlotData Plot = Tables->GetCityPlotData(Step.Id, bOk);
		if (!bOk || Plot.OccupantCompanyKeys.IsEmpty()) continue;
		int64 Min = MAX_int64;
		int64 Max = 0;
		for (const int32 Key : Plot.OccupantCompanyKeys)
		{
			const int64 Cost = Acquisition.FindRef(Key);
			Min = FMath::Min(Min, Cost);
			Max = FMath::Max(Max, Cost);
		}
		TestTrue(FString::Printf(TEXT("%s cheapest company %lld is above %s's priciest %lld"), Step.Id, Min, PreviousId, PreviousMax),
			Min > PreviousMax);
		PreviousMax = Max;
		PreviousId = Step.Id;
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FCGRGoalFirstPlotGoalsWaitForHQ8Test,
	"CGR.Goal.FirstPlotGoalsWaitForHQ8",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FCGRGoalFirstPlotGoalsWaitForHQ8Test::RunTest(const FString& Parameters)
{
	CityPlotOrderTests::FStandaloneGameInstance Fixture;
	const UTableManagerSubsystem* Tables = Fixture.Instance ? Fixture.Instance->GetSubsystem<UTableManagerSubsystem>() : nullptr;
	if (!TestNotNull(TEXT("Initialized TableManager subsystem"), Tables)) return false;

	for (const TCHAR* GoalId : { TEXT("G11_AcquirePlot"), TEXT("G6_BuildOnClearedPlot") })
	{
		FGoalTable Goal;
		if (!TestTrue(FString::Printf(TEXT("%s exists"), GoalId), Tables->GetGoalData(FName(GoalId), Goal))) continue;
		TestEqual(FString::Printf(TEXT("%s RequiredHQLevel"), GoalId), Goal.RequiredHQLevel, 8);
	}
	return true;
}

#endif
