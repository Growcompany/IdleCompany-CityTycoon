#include "Misc/AutomationTest.h"
#include "Manager/ManufacturingGuideCountryRules.h"
#include "Table/ProductRecipeTable.h"

#if WITH_DEV_AUTOMATION_TESTS

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FManufacturingGuideCountrySelectionTest,
	"CGR.GoalStep.ManufacturingCountrySelection",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FManufacturingGuideCountrySelectionTest::RunTest(const FString& Parameters)
{
	FProductRecipeTable Recipe;
	Recipe.Copper = 5;
	Recipe.Silicon = 3;
	Recipe.Oil = 3;
	TArray<TPair<EResourceType, int32>> Materials;
	Recipe.CollectMaterials(Materials);
	const TArray<EResourceType> Needed = { EResourceType::Copper, EResourceType::Silicon, EResourceType::Oil };

	FCountryInfoTable UnrelatedMine;
	UnrelatedMine.bSupportsMine = true;
	UnrelatedMine.MinableResources = { EResourceType::Gold, EResourceType::RareEarth, EResourceType::DiamondOre };
	TestEqual(TEXT("active line for unrelated ore cannot be guided"),
		ManufacturingGuideCountryRules::MinePriority(UnrelatedMine, Materials, Needed, { EResourceType::Gold }, Needed), INDEX_NONE);

	FCountryInfoTable RelevantMine;
	RelevantMine.bSupportsMine = true;
	RelevantMine.MinableResources = { EResourceType::Copper, EResourceType::Aluminum };
	const int32 EmptyLinePriority = ManufacturingGuideCountryRules::MinePriority(RelevantMine, Materials, Needed, {}, Needed);
	const int32 ActiveLinePriority = ManufacturingGuideCountryRules::MinePriority(RelevantMine, Materials, Needed,
		{ EResourceType::Copper }, { EResourceType::Silicon, EResourceType::Oil });
	TestTrue(TEXT("an uninstalled needed mining line takes priority"), EmptyLinePriority > ActiveLinePriority);
	TestEqual(TEXT("an unrelated active line does not gain priority"),
		ManufacturingGuideCountryRules::MinePriority(RelevantMine, Materials, Needed, { EResourceType::Aluminum }, Needed), EmptyLinePriority);

	FCountryInfoTable OtherIndustryFactory;
	OtherIndustryFactory.bSupportsFactory = true;
	OtherIndustryFactory.SupportedIndustries = { ECompanyType::Automobile };
	TestFalse(TEXT("factory with another industry is excluded"),
		ManufacturingGuideCountryRules::SupportsFactoryIndustry(OtherIndustryFactory, ECompanyType::Electronics));
	OtherIndustryFactory.SupportedIndustries.Add(ECompanyType::Electronics);
	TestTrue(TEXT("factory with target industry is eligible"),
		ManufacturingGuideCountryRules::SupportsFactoryIndustry(OtherIndustryFactory, ECompanyType::Electronics));

	TMap<EResourceType, int64> Inventory;
	Inventory.Add(EResourceType::Copper, 2);
	Inventory.Add(EResourceType::Silicon, 2);
	Inventory.Add(EResourceType::Oil, 7);
	TArray<EResourceType> Missing = ManufacturingGuideCountryRules::MissingMaterials(Materials, Inventory, 1);
	TestEqual(TEXT("one product misses two materials despite ample oil"), Missing.Num(), 2);
	TestTrue(TEXT("copper is short"), Missing.Contains(EResourceType::Copper));
	TestTrue(TEXT("silicon is short"), Missing.Contains(EResourceType::Silicon));
	TestFalse(TEXT("oil is sufficient"), Missing.Contains(EResourceType::Oil));
	TestTrue(TEXT("pending product needs material recovery before starting a line"),
		ManufacturingGuideCountryRules::ShouldRecoverMaterials(false, true, true, Missing));
	TestFalse(TEXT("an active factory line stays on receipt even after spending materials"),
		ManufacturingGuideCountryRules::ShouldRecoverMaterials(true, true, true, Missing));
	Inventory.Add(EResourceType::Copper, 5);
	Missing = ManufacturingGuideCountryRules::MissingMaterials(Materials, Inventory, 1);
	TestEqual(TEXT("collecting copper leaves only silicon short"), Missing.Num(), 1);
	TestTrue(TEXT("silicon remains short"), Missing.Contains(EResourceType::Silicon));
	Inventory.Add(EResourceType::Silicon, 3);
	Missing = ManufacturingGuideCountryRules::MissingMaterials(Materials, Inventory, 1);
	TestFalse(TEXT("one product can return to the factory"),
		ManufacturingGuideCountryRules::ShouldRecoverMaterials(false, true, true, Missing));
	TestTrue(TEXT("the full reservation would still be short, so recovery uses one product"),
		!ManufacturingGuideCountryRules::MissingMaterials(Materials, Inventory, 9).IsEmpty());
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FManufacturingInstallBeforeWaitTest,
	"CGR.GoalStep.ManufacturingInstallBeforeWait",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FManufacturingInstallBeforeWaitTest::RunTest(const FString& Parameters)
{
	using namespace ManufacturingGuideCountryRules;
	const TArray<EResourceType> Needed = { EResourceType::Copper, EResourceType::Silicon, EResourceType::Oil };
	const TArray<TPair<EResourceType, int32>> Materials = {
		{ EResourceType::Copper, 5 }, { EResourceType::Silicon, 3 }, { EResourceType::Oil, 3 } };
	const TArray<EResourceType> MissingLines = MaterialsWithoutMiningLines(Needed, { EResourceType::Copper });
	TestEqual(TEXT("existing copper only leaves two installations"), MissingLines.Num(), 2);
	TestFalse(TEXT("never duplicate an existing copper line"), MissingLines.Contains(EResourceType::Copper));
	FCountryInfoTable CopperCountry;
	CopperCountry.bSupportsMine = true;
	CopperCountry.MinableResources = { EResourceType::Copper };
	FCountryInfoTable SiliconCountry;
	SiliconCountry.bSupportsMine = true;
	SiliconCountry.MinableResources = { EResourceType::Silicon };
	TestTrue(TEXT("leave copper while it is still mining to install silicon and oil"),
		ShouldLeaveMineForInstallation(CopperCountry, MissingLines));
	TestFalse(TEXT("stay in silicon country to install its missing line"),
		ShouldLeaveMineForInstallation(SiliconCountry, MissingLines));
	TestTrue(TEXT("install silicon before waiting on existing copper"),
		MinePriority(SiliconCountry, Materials, Needed, {}, MissingLines)
		> MinePriority(CopperCountry, Materials, Needed, { EResourceType::Copper }, MissingLines));
	CopperCountry.MinableResources.Add(EResourceType::Silicon);
	TestEqual(TEXT("same country installs missing silicon before waiting on copper"),
		NextMineMaterial(CopperCountry, Needed, MissingLines), EResourceType::Silicon);
	TestFalse(TEXT("same-country missing resource does not require a map round trip"),
		ShouldLeaveMineForInstallation(CopperCountry, MissingLines));
	TestTrue(TEXT("all installed lines enter the shared wait"),
		MaterialsWithoutMiningLines(Needed, Needed).IsEmpty());
	TestFalse(TEXT("last country stays open once every needed line exists"),
		ShouldLeaveMineForInstallation(SiliconCountry, {}));
	TestTrue(TEXT("sufficient inventory never requires another installation"),
		MaterialsWithoutMiningLines({}, {}).IsEmpty());
	TestEqual(TEXT("already sufficient local material does not select an install card"),
		NextMineMaterial(CopperCountry, { EResourceType::Oil }, {}), EResourceType::None);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FManufacturingParallelMaterialWaitTest,
	"CGR.GoalStep.ManufacturingParallelMaterialWait",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FManufacturingParallelMaterialWaitTest::RunTest(const FString& Parameters)
{
	using namespace ManufacturingGuideCountryRules;
	const TArray<TPair<EResourceType, int32>> Materials = {
		{ EResourceType::Copper, 5 }, { EResourceType::Silicon, 3 }, { EResourceType::Oil, 3 } };
	TArray<FGoalMineWaitSource> Sources = {
		{ EResourceType::Copper, 5.0 / 60.0, 100.0, 0.0 },
		{ EResourceType::Silicon, 3.0 / 60.0, 100.0, 0.0 },
		{ EResourceType::Oil, 3.0 / 60.0, 100.0, 0.0 } };
	TMap<EResourceType, int64> Stocks;
	TestTrue(TEXT("parallel recipes wait for the slowest material, not the sum"),
		FMath::IsNearlyEqual(EstimateRecipeWaitSeconds(Sources, Materials, Stocks), 60.0, 0.001));
	Sources[2].Delay = 15.0;
	TestTrue(TEXT("staggered installation includes the last line start delay"),
		FMath::IsNearlyEqual(EstimateRecipeWaitSeconds(Sources, Materials, Stocks), 75.0, 0.001));
	Stocks.Add(EResourceType::Copper, 5);
	Stocks.Add(EResourceType::Silicon, 3);
	TestTrue(TEXT("completed local materials keep waiting for oil elsewhere"),
		FMath::IsNearlyEqual(EstimateRecipeWaitSeconds(Sources, Materials, Stocks), 75.0, 0.001));
	Stocks.Add(EResourceType::Oil, 3);
	TestEqual(TEXT("one complete recipe returns to factory immediately"), EstimateRecipeWaitSeconds({}, Materials, Stocks), 0.0);
	Stocks.Add(EResourceType::Oil, 0);
	TestEqual(TEXT("missing source cannot promise a time"), EstimateRecipeWaitSeconds({}, Materials, Stocks), -1.0);
	Sources[2].Room = 2.0;
	TestEqual(TEXT("insufficient warehouse room uses the check guidance"), EstimateRecipeWaitSeconds(Sources, Materials, Stocks), -1.0);
	Sources[2].Room = 100.0;
	Sources[2].RatePerSecond = 0.0;
	TestEqual(TEXT("stopped line cannot promise a time"), EstimateRecipeWaitSeconds(Sources, Materials, Stocks), -1.0);
	const TArray<FGoalMineWaitSource> FractionalLines = {
		{ EResourceType::Copper, 1.0, 100.0, 0.5 }, { EResourceType::Copper, 1.0, 100.0, 0.5 } };
	TestTrue(TEXT("separate fractional lines do not create an early whole resource"),
		FMath::IsNearlyEqual(EstimateGoalMineWaitSeconds(FractionalLines, 1.0), 0.5, 0.001));
	const TArray<FGoalMineWaitSource> TwoCountries = {
		{ EResourceType::Copper, 1.0, 100.0, 0.0 }, { EResourceType::Copper, 1.0, 40.0, 0.0 } };
	TestTrue(TEXT("same material mined in countries with different warehouse caps still has a time"),
		FMath::IsNearlyEqual(EstimateGoalMineWaitSeconds(TwoCountries, 10.0), 5.0, 0.001));

	TMap<EResourceType, int64> NoStock;
	bool bStorageShort = true;
	TestEqual(TEXT("blocker = the material nobody mines"),
		FindRecipeWaitBlocker({ { EResourceType::Copper, 1.0, 100.0, 0.0 } }, Materials, NoStock, bStorageShort), EResourceType::Silicon);
	TestFalse(TEXT("no line for it means a mining line is missing"), bStorageShort);
	const TArray<FGoalMineWaitSource> SmallRoom = {
		{ EResourceType::Copper, 1.0, 100.0, 0.0 }, { EResourceType::Silicon, 1.0, 2.0, 0.0 }, { EResourceType::Oil, 1.0, 100.0, 0.0 } };
	TestEqual(TEXT("blocker = the material whose warehouse is too small"),
		FindRecipeWaitBlocker(SmallRoom, Materials, NoStock, bStorageShort), EResourceType::Silicon);
	TestTrue(TEXT("a running line that cannot finish means the warehouse cap is short"), bStorageShort);
	return true;
}

#endif
