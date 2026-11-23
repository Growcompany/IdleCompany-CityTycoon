#include "Misc/AutomationTest.h"
#include "Data/HQGrowthGuideRules.h"
#include "Data/BrickLaborerRules.h"

#if WITH_DEV_AUTOMATION_TESTS
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FHQCheapestFloorCompanyTest,
	"CGR.GoalBoard.HQGrowth.CheapestFloorCompany", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FHQCheapestFloorCompanyTest::RunTest(const FString& Parameters)
{
	using namespace HQGrowthGuideRules;
	TArray<FFloorCandidate> Candidates{{8, 113306, true}, {3, 1100, true}, {5, 9000, true}};
	TestEqual(TEXT("Cheapest actual next floor wins"), PickCheapestFloorCompany(Candidates), 3);
	Candidates = {{8, 1100, true}, {3, 1100, true}, {5, 9000, true}};
	TestEqual(TEXT("Equal costs use the lower company index"), PickCheapestFloorCompany(Candidates), 3);
	Candidates = {{5, 9000, true}, {3, 1100, true}, {8, 1100, true}};
	TestEqual(TEXT("Save order does not change equal-cost choice"), PickCheapestFloorCompany(Candidates), 3);
	Candidates = {{1, 0, false}, {2, -1, true}, {-1, 1, true}, {4, 50, true}};
	TestEqual(TEXT("Locked, invalid and seatless candidates are excluded"), PickCheapestFloorCompany(Candidates), 4);
	Candidates = {{9, 5000000000LL, true}, {7, 4000000000LL, true}};
	TestEqual(TEXT("Costs above int32 stay ordered"), PickCheapestFloorCompany(Candidates), 7);
	Candidates = {{2, 0, true}};
	TestEqual(TEXT("Free valid floor is eligible"), PickCheapestFloorCompany(Candidates), 2);
	Candidates = {{2, 50, true}, {4, 100, true}};
	TestEqual(TEXT("Initial minimum"), PickCheapestFloorCompany(Candidates), 2);
	Candidates[0].NextFloorCost = 200;
	TestEqual(TEXT("Upgrade cost is re-evaluated next time"), PickCheapestFloorCompany(Candidates), 4);
	Candidates = {{2, 10, false}};
	TestEqual(TEXT("No eligible company"), PickCheapestFloorCompany(Candidates), INDEX_NONE);
	Candidates = {};
	TestEqual(TEXT("Empty city has no floor target"), PickCheapestFloorCompany(Candidates), INDEX_NONE);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FHQBrickUpgradeHintTest,
	"CGR.GoalBoard.HQGrowth.OptionalBrickUpgrade", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FHQBrickUpgradeHintTest::RunTest(const FString& Parameters)
{
	HQGrowthGuideRules::FBrickUpgradeHint Hint;
	TestFalse(TEXT("Enough bricks never suggest investment"), Hint.Update(5, 100, 100));
	TestTrue(TEXT("A blocked purchase begins the factory route"), Hint.Update(5, 50, 100));
	TestTrue(TEXT("Repeated queries keep the route while the cost button is closed"), Hint.Update(5, 55, 0));
	Hint.Dismiss();
	TestFalse(TEXT("Purchase or close returns to the HQ route"), Hint.Update(5, 55, 100));
	TestFalse(TEXT("Same shortfall does not demand a second investment"), Hint.Update(5, 60, 100));
	TestTrue(TEXT("A different floor price starts a new shortfall even between polls"), Hint.Update(5, 60, 200));
	Hint.Dismiss();
	TestFalse(TEXT("The replacement shortfall is also optional"), Hint.Update(5, 60, 200));
	TestFalse(TEXT("Affordable replacement clears the old hint"), Hint.Update(5, 100, 100));
	TestFalse(TEXT("Accumulated bricks clear the old shortfall"), Hint.Update(5, 100, 0));
	TestTrue(TEXT("A later larger shortfall can introduce investment"), Hint.Update(5, 100, 200));
	TestFalse(TEXT("Reaching the required amount exits an open hint"), Hint.Update(5, 200, 0));
	TestTrue(TEXT("New shortage"), Hint.Update(5, 100, 200));
	Hint.Dismiss();
	TestTrue(TEXT("Next HQ target gets its own optional hint"), Hint.Update(6, 100, 300));
	TestFalse(TEXT("Cheaper affordable replacement stops the route"), Hint.Update(6, 100, 90));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FHQBrickOutputPreviewTest,
	"CGR.GoalBoard.HQGrowth.EffectiveBrickOutput", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FHQBrickOutputPreviewTest::RunTest(const FString& Parameters)
{
	TestEqual(TEXT("One brick per second after rounding"), FBrickLaborerRules::ProductionRate(1, 1.f, 1, 1.f, 0.4f), 1.f);
	TestEqual(TEXT("A smaller cycle can leave the actual output unchanged"), FBrickLaborerRules::ProductionRate(1, 0.99f, 1, 1.f, 0.4f), 1.f);
	TestEqual(TEXT("A raw amount increase can also round to the same output"), FBrickLaborerRules::ProductionRate(2, 1.f, 1, 1.f, 0.4f), 1.f);
	TestEqual(TEXT("A real per-trip gain raises output"), FBrickLaborerRules::ProductionRate(4, 1.f, 1, 1.f, 0.4f), 2.f);
	TestEqual(TEXT("Another actual worker raises output"), FBrickLaborerRules::ProductionRate(1, 1.f, 2, 1.f, 0.4f), 2.f);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FHQBrickUpgradeChoiceTest,
	"CGR.GoalBoard.HQGrowth.BrickUpgradeChoice", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FHQBrickUpgradeChoiceTest::RunTest(const FString& Parameters)
{
	using namespace HQGrowthGuideRules;
	using EChoice = EBrickUpgradeChoice;
	const FBrickUpgradeCandidate Speed{100, 14.f, true, false};
	const FBrickUpgradeCandidate Capacity{50, 13.f, true, false};
	const FBrickUpgradeCandidate Laborer{1, 100.f, true, false};
	const FBrickUpgradeCandidate Maxed{0, 10.f, false, true};
	TestTrue(TEXT("With workers, capacity wins on gain per cost"), PickBrickUpgrade(5, 10.f, Speed, Capacity, Laborer) == EChoice::Capacity);
	TestTrue(TEXT("Speed wins on gain per cost"), PickBrickUpgrade(5, 10.f, {25, 14.f, true, false}, Capacity, Laborer) == EChoice::Speed);
	TestTrue(TEXT("The cheaper candidate need not be more efficient"), PickBrickUpgrade(5, 10.f, {100, 30.f, true, false}, Capacity, Laborer) == EChoice::Speed);
	TestTrue(TEXT("Zero workers must first hire"), PickBrickUpgrade(0, 0.f, Speed, Capacity, Laborer) == EChoice::Laborer);
	TestTrue(TEXT("Zero workers cannot use stat upgrades if hiring is unaffordable"), PickBrickUpgrade(0, 0.f, Speed, Capacity, {1, 10.f, false, false}) == EChoice::None);
	TestTrue(TEXT("Unaffordable speed cannot win"), PickBrickUpgrade(5, 10.f, {1, 100.f, false, false}, Capacity, Laborer) == EChoice::Capacity);
	TestTrue(TEXT("Unaffordable capacity cannot win"), PickBrickUpgrade(5, 10.f, Speed, {1, 100.f, false, false}, Laborer) == EChoice::Speed);
	TestTrue(TEXT("Two unaffordable stats do not fall back to hiring"), PickBrickUpgrade(5, 10.f, {100, 14.f, false, false}, {50, 13.f, false, false}, Laborer) == EChoice::None);
	TestTrue(TEXT("Rounded output with no gain is skipped"), PickBrickUpgrade(5, 10.f, {1, 10.f, true, false}, Capacity, Laborer) == EChoice::Capacity);
	TestTrue(TEXT("Two zero gains do not fall back to hiring"), PickBrickUpgrade(5, 10.f, {1, 10.f, true, false}, {1, 10.f, true, false}, Laborer) == EChoice::None);
	TestTrue(TEXT("Only two actual caps allow hiring fallback"), PickBrickUpgrade(5, 10.f, Maxed, Maxed, Laborer) == EChoice::Laborer);
	TestTrue(TEXT("One cap and one unavailable stat do not allow hiring"), PickBrickUpgrade(5, 10.f, Maxed, {1, 13.f, false, false}, Laborer) == EChoice::None);
	TestTrue(TEXT("A capped stat cannot be purchased"), PickBrickUpgrade(5, 10.f, {1, 100.f, true, true}, Capacity, Laborer) == EChoice::Capacity);
	TestTrue(TEXT("Unaffordable hiring fallback is skipped"), PickBrickUpgrade(5, 10.f, Maxed, Maxed, {1, 100.f, false, false}) == EChoice::None);
	TestTrue(TEXT("Hiring fallback also needs real gain"), PickBrickUpgrade(5, 10.f, Maxed, Maxed, {1, 10.f, true, false}) == EChoice::None);
	TestTrue(TEXT("A negative cost is rejected"), PickBrickUpgrade(5, 10.f, {-1, 100.f, true, false}, Capacity, Laborer) == EChoice::Capacity);
	TestTrue(TEXT("Free gain wins over paid gain"), PickBrickUpgrade(5, 10.f, {0, 11.f, true, false}, Capacity, Laborer) == EChoice::Speed);
	TestTrue(TEXT("Two free upgrades choose greater gain"), PickBrickUpgrade(5, 10.f, {0, 11.f, true, false}, {0, 12.f, true, false}, Laborer) == EChoice::Capacity);
	TestTrue(TEXT("Equal efficiency consistently chooses speed"), PickBrickUpgrade(5, 10.f, {100, 14.f, true, false}, {50, 12.f, true, false}, Laborer) == EChoice::Speed);
	TestTrue(TEXT("Equal free gain consistently chooses speed"), PickBrickUpgrade(5, 10.f, {0, 11.f, true, false}, {0, 11.f, true, false}, Laborer) == EChoice::Speed);
	TestTrue(TEXT("Costs above int32 do not overflow"), PickBrickUpgrade(5, 10.f, {5000000000LL, 14.f, true, false}, {4000000000LL, 13.f, true, false}, Laborer) == EChoice::Speed);
	TestTrue(TEXT("A declining rate is rejected"), PickBrickUpgrade(5, 10.f, {1, 9.f, true, false}, Capacity, Laborer) == EChoice::Capacity);
	return true;
}
#endif
