#include "Misc/AutomationTest.h"
#include "Manager/SpawnManager.h"
#include "Global/CityMapRules.h"
#include "Manager/CityMapSubsystem.h"
#include "Manager/CityCompanyDirector.h"

#if WITH_DEV_AUTOMATION_TESTS

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FCGRCityMapPlotOwnedBroadcastOnceTest,
	"CGR.CityMap.Rules.PlotOwnedBroadcastOnce",
	EAutomationTestFlags::ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FCGRCityMapPlotOwnedBroadcastOnceTest::RunTest(const FString& Parameters)
{
	USpawnManager* SpawnManager = NewObject<USpawnManager>();
	TArray<FName> Received;
	SpawnManager->OnPlotOwned.AddLambda([&Received](FName PlotId) { Received.Add(PlotId); });

	SpawnManager->NoteOwnedPlot(TEXT("WPO_02_B"));
	SpawnManager->NoteOwnedPlot(TEXT("WPO_02_B"));
	SpawnManager->NoteOwnedPlot(NAME_None);

	TestEqual(TEXT("Only the first entry into the ledger broadcasts"), Received.Num(), 1);
	if (Received.Num() == 1)
	{
		TestEqual(TEXT("The broadcast carries the newly owned plot id"), Received[0], FName(TEXT("WPO_02_B")));
	}

	TArray<FName> Ledger;
	SpawnManager->GatherOwnedPlotIds(Ledger);
	TestEqual(TEXT("The ledger holds the plot once"), Ledger.Num(), 1);

	SpawnManager->OnPlotOwned.Clear();
	return true;
}


IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCGRCityMapClassifyTest, "CGR.CityMap.Rules.Classify",
	EAutomationTestFlags::ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FCGRCityMapClassifyTest::RunTest(const FString& Parameters)
{
	TestTrue(TEXT("Owned wins over occupied"), CityMapRules::ClassifyPlot(true, 2) == ECityMapPlotState::Mine);
	TestTrue(TEXT("Empty unowned is buyable"), CityMapRules::ClassifyPlot(false, 0) == ECityMapPlotState::Buyable);
	TestTrue(TEXT("Occupied unowned needs clearing"), CityMapRules::ClassifyPlot(false, 1) == ECityMapPlotState::NeedsClearing);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCGRCityMapAffordableTest, "CGR.CityMap.Rules.AffordableBoundary",
	EAutomationTestFlags::ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FCGRCityMapAffordableTest::RunTest(const FString& Parameters)
{
	TestTrue(TEXT("Exact money can buy"), CityMapRules::IsAffordable(45000, 45000));
	TestFalse(TEXT("One short cannot buy"), CityMapRules::IsAffordable(45000, 44999));
	TestTrue(TEXT("Free plot can buy"), CityMapRules::IsAffordable(0, 0));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCGRCityMapBuyableCountTest, "CGR.CityMap.Rules.BuyableCount",
	EAutomationTestFlags::ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FCGRCityMapBuyableCountTest::RunTest(const FString& Parameters)
{
	TArray<FCityMapPlotView> Views;
	Views.AddDefaulted(3);
	Views[0].State = ECityMapPlotState::Buyable;
	Views[0].Price = 45000;
	Views[1].State = ECityMapPlotState::Buyable;
	Views[1].Price = 270000;
	Views[2].State = ECityMapPlotState::NeedsClearing;
	Views[2].Price = 100;
	TestEqual(TEXT("Only affordable buyable plots count"), CityMapRules::CountAffordableBuyable(Views, 100000), 1);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCGRCityMapMissingAnchorTest, "CGR.CityMap.Rules.MissingCompanyAnchor",
	EAutomationTestFlags::ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FCGRCityMapMissingAnchorTest::RunTest(const FString& Parameters)
{
	TArray<FCitySkylineEntry> Entries;
	FCitySkylineEntry& Entry = Entries.AddDefaulted_GetRef();
	Entry.BuildingKey = 12;
	Entry.AnchorWorld = FVector(100.f, 200.f, 300.f);
	FVector2D WorldXY(55.f, 66.f);
	TestFalse(TEXT("Unmapped company has no anchor"), CityMapRules::ResolveAnchor(Entries, 99, WorldXY));
	TestTrue(TEXT("Missing anchor clears stale coordinate"), WorldXY == FVector2D::ZeroVector);
	TestTrue(TEXT("Mapped company has an anchor"), CityMapRules::ResolveAnchor(Entries, 12, WorldXY));
	TestTrue(TEXT("Anchor comes from Director"), WorldXY == FVector2D(100.f, 200.f));
	return true;
}

#endif
