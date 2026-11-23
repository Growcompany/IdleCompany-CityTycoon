#if WITH_DEV_AUTOMATION_TESTS

#include "Misc/AutomationTest.h"
#include "Core/CGGameInstance.h"
#include "Data/WorldFactoryUpgradeData.h"
#include "Data/MineUpgradeData.h"
#include "Data/FacilityInstantFinishRules.h"
#include "Entity/OverseasDiorama/OverseasDioramaTypes.h"
#include "UI/Element/WorldMap/MineStockTrayWidget.h"
#include "Engine/DataTable.h"
#include "Engine/Engine.h"
#include "Engine/GameInstance.h"
#include "Engine/Texture2D.h"
#include "Engine/World.h"
#include "Manager/MineManager.h"
#include "Manager/MissionManagerSubsystem.h"
#include "Manager/OverseasActions.h"
#include "Manager/ProductionOrderManager.h"
#include "Manager/ResourceItemManager.h"
#include "Manager/SaveLoadManager.h"
#include "Manager/TableManagerSubsystem.h"
#include "Manager/WorldFactoryManager.h"
#include "Manager/WorldMapManager.h"
#include "Misc/Paths.h"
#include "Table/ProductRecipeTable.h"
#include "Table/CountryInfoTable.h"
#include "Table/ResourceInfo.h"
#include "Table/InstantFinishBalanceTable.h"

namespace OverseasRuleTests
{
	constexpr ECountryType kRuleFactoryCountry = ECountryType::Korea;
	constexpr ECompanyType kRuleIndustry = ECompanyType::Electronics;
	constexpr int32 kRuleProductIndex = 3;
	constexpr EQualityGrade kRuleGrade = EQualityGrade::A;
	constexpr ECountryType kRuleMineCountry = ECountryType::Australia;
	constexpr EResourceType kRuleMineResource = EResourceType::IronOre;

	// 고정 GameInstance 가 닫히며 남기는 저장이 플레이어 세이브를 덮지 않게 격리 폴더에서만 돈다(FactoryExpansionEmployeeTests 와 같은 자세).
	bool ShouldRun(FAutomationTestBase& Test)
	{
		if (!FPaths::ProjectSavedDir().Contains(TEXT("Saved_OverseasDiorama")))
		{
			Test.AddWarning(TEXT("Skipped: use -saveddirsuffix=OverseasDiorama to isolate fixture saves"));
			return false;
		}
		return Test.TestNull(TEXT("No playable game instance is active"), UCGGameInstance::GetInstance());
	}

	struct FRuleFixture
	{
		UGameInstance* Instance = nullptr;
		UWorld* TestWorld = nullptr;
		UWorldFactoryManager* Factory = nullptr;
		UMineManager* Mine = nullptr;
		UWorldMapManager* WorldMap = nullptr;
		UResourceItemManager* Resources = nullptr;

		FRuleFixture()
		{
			if (!GEngine) return;
			Instance = NewObject<UGameInstance>(GEngine);
			Instance->InitializeStandalone();
			TestWorld = Instance->GetWorld();
			if (USaveLoadManager* SaveMgr = Instance->GetSubsystem<USaveLoadManager>())
			{
				SaveMgr->SuppressSaving();
			}
			Factory = Instance->GetSubsystem<UWorldFactoryManager>();
			Mine = Instance->GetSubsystem<UMineManager>();
			WorldMap = Instance->GetSubsystem<UWorldMapManager>();
			Resources = Instance->GetSubsystem<UResourceItemManager>();
			// 라인 수 상한(공장 3·광산 1)이 빡빡해 앞선 상태가 하나라도 남으면 시작이 막힌다 — 빈 상태로 못 박는다.
			if (Factory) Factory->LoadFromSave(TMap<ECountryType, FCountryFactoryData>());
			if (Mine) Mine->LoadFromSave(TMap<ECountryType, FCountryMineData>());
		}

		~FRuleFixture()
		{
			if (Instance) Instance->Shutdown();
			if (TestWorld)
			{
				TestWorld->SetGameInstance(nullptr);
				if (GEngine) GEngine->DestroyWorldContext(TestWorld);
				TestWorld->DestroyWorld(false);
			}
		}

		bool IsReady() const { return Factory && Mine && WorldMap && Resources; }
	};

	int32 StartFinishedLine(FAutomationTestBase& Test, UWorldFactoryManager* Factory, int64 TargetQty)
	{
		const TSoftObjectPtr<UTexture2D> NoIcon;
		const int32 LineId = Factory->StartProduction(kRuleFactoryCountry, kRuleIndustry, kRuleProductIndex,
			FText::FromString(TEXT("Rule")), NoIcon, /*BaseRatePerSecond=*/0.01f, TargetQty, kRuleGrade);
		if (!Test.TestTrue(TEXT("Factory line starts (DT_WorldFactoryUpgradeDefinition LineExpansion allows a line)"), LineId > 0))
		{
			return INDEX_NONE;
		}
		Test.TestTrue(TEXT("Instant finish completes the line"), Factory->InstantFinishLine(kRuleFactoryCountry, LineId));
		return LineId;
	}

	bool ClaimFinishedBatch(FAutomationTestBase& Test, FRuleFixture& Fixture, int32 ProductIndex,
		EQualityGrade Grade, int64 TargetQty, int64& OutAddedQty, int32* OutLineId = nullptr)
	{
		const FIntPoint ProductKey(static_cast<int32>(kRuleIndustry), ProductIndex);
		const int64 Before = Fixture.WorldMap->GetProductAmount(ProductKey);
		const TSoftObjectPtr<UTexture2D> NoIcon;
		const int32 LineId = Fixture.Factory->StartProduction(kRuleFactoryCountry, kRuleIndustry, ProductIndex,
			FText::FromString(TEXT("Rule")), NoIcon, 1.0f, TargetQty, Grade);
		if (!Test.TestTrue(TEXT("Batch starts"), LineId > 0)) return false;
		if (!Test.TestTrue(TEXT("Batch completes"), Fixture.Factory->InstantFinishLine(kRuleFactoryCountry, LineId))) return false;
		if (!Test.TestTrue(TEXT("Batch is claimed"), Fixture.Factory->ClaimLine(kRuleFactoryCountry, LineId))) return false;
		OutAddedQty = Fixture.WorldMap->GetProductAmount(ProductKey) - Before;
		if (OutLineId) *OutLineId = LineId;
		return true;
	}

	// 원자재 창고의 시험 자원을 0으로 비운다. 기본 자원 시나리오가 철광석을 줄 수 있다.
	void ClearMineStock(FRuleFixture& Fixture)
	{
		const int64 Stock = Fixture.Resources->GetResourceAmount(kRuleMineResource);
		if (Stock > 0) Fixture.Resources->SpendResource(kRuleMineResource, Stock, /*bShouldSave=*/false);
	}

	// 저장 상태를 고쳐 라인 시계를 Shift 만큼 과거로 민다.
	// 과거부터 돈 라인이므로 정산 전 공백 뒤 표시를 내린다 ― 고정 인스턴스는 서버 시각을 받지 않아 새 라인에 표시가 붙는다
	bool AgeMineLine(FAutomationTestBase& Test, FRuleFixture& Fixture, FTimespan Shift)
	{
		TMap<ECountryType, FCountryMineData> Saved;
		Fixture.Mine->SerializeForSave(Saved);
		FCountryMineData* CountryData = Saved.Find(kRuleMineCountry);
		if (!Test.TestTrue(TEXT("Mine line can be aged"), CountryData && CountryData->ActiveLines.Num() == 1)) return false;
		CountryData->ActiveLines[0].StartWallUtc -= Shift;
		CountryData->ActiveLines[0].bStartedAfterUnsettledGap = false;
		Fixture.Mine->LoadFromSave(Saved);
		return true;
	}

	bool StartAgedMineLine(FAutomationTestBase& Test, FRuleFixture& Fixture, FTimespan Age)
	{
		// 라인 설치와 강화 비용을 치를 자금
		Fixture.Resources->StoreResource(EResourceType::Money, 1'000'000'000'000LL, /*bShouldSave=*/false);
		Fixture.Mine->EnsureCountryLines(kRuleMineCountry);
		ClearMineStock(Fixture);
		if (!Test.TestTrue(TEXT("Mine line is created (DT_CountryInfo: Australia mines IronOre)"),
			Fixture.Mine->CreateMineLine(kRuleMineCountry, kRuleMineResource))) return false;
		if (!Test.TestEqual(TEXT("Mine line uses the current country storage upgrade"),
			Fixture.Mine->GetEffectiveMaxStorage(kRuleMineCountry, kRuleMineResource), Fixture.Mine->GetMaxStorage(kRuleMineCountry))) return false;
		return AgeMineLine(Test, Fixture, Age);
	}

	double MineRatePerSecond(const FRuleFixture& Fixture)
	{
		return static_cast<double>(Fixture.Mine->GetEffectiveRatePerMinute(kRuleMineCountry, kRuleMineResource)) / 60.0;
	}

	FDateTime MineLineStart(const FRuleFixture& Fixture)
	{
		const TArray<FMineLineState> Lines = Fixture.Mine->GetMineLines(kRuleMineCountry);
		return Lines.Num() == 1 ? Lines[0].StartWallUtc : FDateTime(0);
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FOverseasRuleMineNineLinesTest,
	"CGR.Overseas.Rule.MineNineLines",
	EAutomationTestFlags::ApplicationContextMask | EAutomationTestFlags::ProductFilter)
bool FOverseasRuleMineNineLinesTest::RunTest(const FString& Parameters)
{
	namespace ORT = OverseasRuleTests;
	if (!ORT::ShouldRun(*this)) return true;
	ORT::FRuleFixture Fixture;
	if (!TestTrue(TEXT("nine-line fixture ready"), Fixture.IsReady())) return false;
	Fixture.Resources->StoreResource(EResourceType::Money, 1'000'000'000'000LL, false);
	constexpr ECountryType Country = ECountryType::Saudi;
	constexpr EResourceType Resource = EResourceType::Oil;
	Fixture.Mine->EnsureCountryLines(Country);
	const int64 PerLineCap = Fixture.Mine->GetMaxStorage(Country);
	const int64 ExistingStock = Fixture.Resources->GetResourceAmount(Resource);
	if (ExistingStock > 0) Fixture.Resources->SpendResource(Resource, ExistingStock, false);
	for (int32 Level = 1; Level <= 8; ++Level)
	{
		TestTrue(*FString::Printf(TEXT("expansion level%d is purchasable even with one resource"), Level),
			Fixture.Mine->UpgradeLevelUp(Country, EMineUpgradeType::LineExpansion));
	}
	TestEqual(TEXT("eight expansions unlock nine slots"), Fixture.Mine->GetMaxLines(Country), 9);
	for (int32 Index = 0; Index < 9; ++Index)
	{
		TestTrue(*FString::Printf(TEXT("same resource installs in slot%d"), Index + 1),
			Fixture.Mine->CreateMineLine(Country, Resource));
		if (Index == 0)
		{
			TestTrue(TEXT("installed resource remains available for another slot"),
				Fixture.Mine->GetAvailableResources(Country).Contains(Resource));
			TMap<ECountryType, FCountryMineData> Saturated;
			Fixture.Mine->SerializeForSave(Saturated);
			Saturated[Country].ActiveLines[0].StartWallUtc = FDateTime::UtcNow() - FTimespan::FromHours(1);
			Fixture.Mine->LoadFromSave(Saturated);
			Fixture.Resources->StoreResource(Resource, PerLineCap, false);
		}
		if (Index == 1)
		{
			TestEqual(TEXT("new capacity cannot receive production banked while old warehouse was full"),
				Fixture.Mine->SettleIntake(Country, Resource), int64(0));
			TestEqual(TEXT("second installation leaves the previous full stock intact"),
				Fixture.Resources->GetResourceAmount(Resource), PerLineCap);
		}
	}
	TestEqual(TEXT("nine real lines are installed"), Fixture.Mine->GetActiveLineCount(Country), 9);
	TestEqual(TEXT("each current country capacity contributes to shared warehouse"),
		Fixture.Mine->GetEffectiveMaxStorage(Country, Resource), 9 * PerLineCap);
	TestFalse(TEXT("tenth line is rejected"), Fixture.Mine->CreateMineLine(Country, Resource));
	TestFalse(TEXT("ninth expansion is rejected"), Fixture.Mine->UpgradeLevelUp(Country, EMineUpgradeType::LineExpansion));
	TestFalse(TEXT("country still rejects foreign resources"), Fixture.Mine->CreateMineLine(Country, EResourceType::IronOre));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FOverseasRuleMineParallelProductionTest,
	"CGR.Overseas.Rule.MineParallelProduction",
	EAutomationTestFlags::ApplicationContextMask | EAutomationTestFlags::ProductFilter)
bool FOverseasRuleMineParallelProductionTest::RunTest(const FString& Parameters)
{
	namespace ORT = OverseasRuleTests;
	if (!ORT::ShouldRun(*this)) return true;
	ORT::FRuleFixture Fixture;
	if (!TestTrue(TEXT("parallel-production fixture ready"), Fixture.IsReady())) return false;
	ORT::ClearMineStock(Fixture);
	FCountryMineData CountryData;
	const FDateTime SampleTime = FDateTime::UtcNow();
	for (int32 Index = 0; Index < 9; ++Index)
	{
		FMineLineState Line;
		Line.Resource = ORT::kRuleMineResource;
		Line.BaseRatePerSecond = 1.0f;
		Line.StartWallUtc = SampleTime - FTimespan::FromSeconds(8.25);
		CountryData.ActiveLines.Add(Line);
	}
	TMap<ECountryType, FCountryMineData> Saved;
	Saved.Add(ORT::kRuleMineCountry, CountryData);
	Fixture.Mine->LoadFromSave(Saved);
	const int64 AggregateCap = 9 * Fixture.Mine->GetMaxStorage(ORT::kRuleMineCountry);
	FMineIntakeState Intake;
	if (!TestTrue(TEXT("parallel intake is readable"),
		Fixture.Mine->GetIntakeState(ORT::kRuleMineCountry, ORT::kRuleMineResource, Intake))) return false;
	TestEqual(TEXT("nine independent clocks contribute production"), Intake.Stock, int64(72));
	TestEqual(TEXT("same-resource rates are summed once"), Intake.RatePerMinute, 540.0f);
	TestEqual(TEXT("same-resource current capacities are summed"), Intake.Cap, AggregateCap);
	const TArray<FMineStockTrayEntry> Tray = MineStockTray::BuildEntries(Fixture.Instance);
	const FMineStockTrayEntry* TrayIron = Tray.FindByPredicate([](const FMineStockTrayEntry& Entry)
	{
		return Entry.Resource == ORT::kRuleMineResource;
	});
	if (TestNotNull(TEXT("parallel resource appears in tray"), TrayIron))
	{
		TestEqual(TEXT("tray adds aggregate rate once instead of once per line"), TrayIron->RatePerMinute, 540.0f);
	}
	for (int32 Index = 0; Index < 9; ++Index)
	{
		FMineLineState Individual;
		if (TestTrue(TEXT("each line is independently addressable"),
			Fixture.Mine->GetLineStateByIndex(ORT::kRuleMineCountry, Index, Individual)))
		{
			TestEqual(TEXT("line index identifies its own slot"), Individual.LineIndex, Index);
			TestEqual(TEXT("individual pending quantity is not the resource aggregate"), Individual.CurrentQty, int64(8));
		}
	}
	TestEqual(TEXT("one settlement deposits all nine clocks"),
		Fixture.Mine->SettleIntake(ORT::kRuleMineCountry, ORT::kRuleMineResource), int64(72));
	TestEqual(TEXT("second settlement cannot duplicate the deposit"),
		Fixture.Mine->SettleIntake(ORT::kRuleMineCountry, ORT::kRuleMineResource), int64(0));

	ORT::ClearMineStock(Fixture);
	const FDateTime FractionTime = FDateTime::UtcNow();
	for (int32 Index = 0; Index < CountryData.ActiveLines.Num(); ++Index)
	{
		CountryData.ActiveLines[Index].StartWallUtc = FractionTime - FTimespan::FromSeconds(0.1 * (Index + 1));
	}
	Saved[ORT::kRuleMineCountry] = CountryData;
	Fixture.Mine->LoadFromSave(Saved);
	const auto SavedProgress = [&Fixture]()
	{
		TMap<ECountryType, FCountryMineData> Snapshot;
		Fixture.Mine->SerializeForSave(Snapshot);
		const FDateTime Now = FDateTime::UtcNow();
		double Progress = 0.0;
		for (const FMineLineState& Line : Snapshot[ORT::kRuleMineCountry].ActiveLines)
		{
			Progress += FMath::Max(0.0, (Now - Line.StartWallUtc).GetTotalSeconds()) * Line.BaseRatePerSecond;
		}
		return Progress;
	};
	const double BeforeHold = SavedProgress();
	TestTrue(TEXT("nine-line country accepts hold"), Fixture.Mine->SetHoldBoostActive(ORT::kRuleMineCountry, true));
	TestTrue(TEXT("hold preserves every distinct fractional clock"), FMath::Abs(SavedProgress() - BeforeHold) < 0.15);
	Fixture.Mine->ClearHoldBoost();
	TestTrue(TEXT("release preserves every distinct fractional clock"), FMath::Abs(SavedProgress() - BeforeHold) < 0.2);
	const int64 NearFullStock = AggregateCap - 1;
	Fixture.Resources->StoreResource(ORT::kRuleMineResource, NearFullStock, false);
	const FDateTime NearFullTime = FDateTime::UtcNow();
	for (FMineLineState& Line : CountryData.ActiveLines)
	{
		Line.StartWallUtc = NearFullTime - FTimespan::FromSeconds(0.7);
	}
	Saved[ORT::kRuleMineCountry] = CountryData;
	Fixture.Mine->LoadFromSave(Saved);
	const double BeforeNearFullHold = SavedProgress();
	Fixture.Mine->SetHoldBoostActive(ORT::kRuleMineCountry, true);
	Fixture.Mine->ClearHoldBoost();
	TestTrue(TEXT("near-full warehouse does not discard other line fractions during hold conversion"),
		FMath::Abs(SavedProgress() - BeforeNearFullHold) < 0.2);
	TestEqual(TEXT("speed conversion does not invent a deposit"),
		Fixture.Resources->GetResourceAmount(ORT::kRuleMineResource), NearFullStock);
	Fixture.Mine->GetIntakeState(ORT::kRuleMineCountry, ORT::kRuleMineResource, Intake);
	TestTrue(TEXT("fractional clocks do not show zero ETA before the next real deposit"),
		Intake.SecondsToFull > 0.05 && Intake.SecondsToFull < 0.5);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FOverseasRuleMineParallelQuoteTest,
	"CGR.Overseas.Rule.MineParallelQuote",
	EAutomationTestFlags::ApplicationContextMask | EAutomationTestFlags::ProductFilter)
bool FOverseasRuleMineParallelQuoteTest::RunTest(const FString& Parameters)
{
	namespace ORT = OverseasRuleTests;
	if (!ORT::ShouldRun(*this)) return true;
	ORT::FRuleFixture Fixture;
	if (!TestTrue(TEXT("parallel quote fixture ready"), Fixture.IsReady())) return false;
	ORT::ClearMineStock(Fixture);
	FCountryMineData CountryData;
	const FDateTime QuoteTime = FDateTime::UtcNow();
	for (int32 Index = 0; Index < 9; ++Index)
	{
		FMineLineState Line;
		Line.Resource = ORT::kRuleMineResource;
		Line.BaseRatePerSecond = 0.055f;
		Line.StartWallUtc = QuoteTime;
		CountryData.ActiveLines.Add(Line);
	}
	TMap<ECountryType, FCountryMineData> Saved;
	Saved.Add(ORT::kRuleMineCountry, CountryData);
	Fixture.Mine->LoadFromSave(Saved);
	const int64 AggregateCap = Fixture.Mine->GetEffectiveMaxStorage(ORT::kRuleMineCountry, ORT::kRuleMineResource);
	Fixture.Resources->StoreResource(ORT::kRuleMineResource, AggregateCap - 28, false);
	FMineIntakeState Intake;
	Fixture.Mine->GetIntakeState(ORT::kRuleMineCountry, ORT::kRuleMineResource, Intake);
	TestTrue(TEXT("28 remaining pieces require the fourth integer output from parallel clocks"),
		Intake.SecondsToFull > 72.0 && Intake.SecondsToFull < 74.0);
	FInstantFinishBalanceTable Balance;
	const UTableManagerSubsystem* Tables = Fixture.Instance->GetSubsystem<UTableManagerSubsystem>();
	if (!TestTrue(TEXT("mine instant-finish balance exists"), Tables && Tables->GetInstantFinishBalance(TEXT("Mine"), Balance))) return false;
	TestEqual(TEXT("parallel quote charges for the actual integer-deposit ETA"),
		Fixture.Mine->GetInstantFinishCost(ORT::kRuleMineCountry, ORT::kRuleMineResource),
		FFacilityInstantFinishRules::CalculateCost(73, Balance, 0));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FOverseasRuleMineLineExpansionCapTest,
	"CGR.Overseas.Rule.MineLineExpansionCap",
	EAutomationTestFlags::ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FOverseasRuleMineLineExpansionCapTest::RunTest(const FString& Parameters)
{
	namespace ORT = OverseasRuleTests;
	if (!ORT::ShouldRun(*this)) return true;
	ORT::FRuleFixture Fixture;
	if (!TestTrue(TEXT("Rule fixture is ready"), Fixture.IsReady())) return false;

	for (const ECountryType Country : { ECountryType::Saudi, ECountryType::Canada, ECountryType::Australia,
		ECountryType::Brazil, ECountryType::SouthAfrica })
	{
		const FString CountryName = UEnum::GetValueAsString(Country);
		TestEqual(*FString::Printf(TEXT("%s starts with one line"), *CountryName), Fixture.Mine->GetMaxLines(Country), 1);
		for (int32 Level = 1; Level <= 8; ++Level)
		{
			TestTrue(*FString::Printf(TEXT("%s expansion%d is allowed"), *CountryName, Level),
				Fixture.Mine->UpgradeLevelUp(Country, EMineUpgradeType::LineExpansion));
			TestEqual(TEXT("each expansion opens one slot"), Fixture.Mine->GetMaxLines(Country), Level + 1);
		}
		TestFalse(*FString::Printf(TEXT("%s stops at nine lines"), *CountryName),
			Fixture.Mine->UpgradeLevelUp(Country, EMineUpgradeType::LineExpansion));
		TestEqual(TEXT("rejected expansion preserves level eight"),
			Fixture.Mine->GetUpgradeLevel(Country, EMineUpgradeType::LineExpansion), 8);
	}
	Fixture.Resources->StoreResource(EResourceType::Money, 1'000'000'000'000LL, false);
	TestFalse(TEXT("Canada picker excludes oil"), Fixture.Mine->GetAvailableResources(ECountryType::Canada).Contains(EResourceType::Oil));
	TestFalse(TEXT("Brazil picker excludes iron"), Fixture.Mine->GetAvailableResources(ECountryType::Brazil).Contains(EResourceType::IronOre));
	TestFalse(TEXT("Canada rejects an oil line"), Fixture.Mine->CreateMineLine(ECountryType::Canada, EResourceType::Oil));
	TestFalse(TEXT("Brazil rejects an iron line"), Fixture.Mine->CreateMineLine(ECountryType::Brazil, EResourceType::IronOre));

	TMap<ECountryType, FCountryMineData> PriorMineData;
	FCountryMineData& PriorSaudi = PriorMineData.Add(ECountryType::Saudi);
	PriorSaudi.UpgradeLevels.Add(EMineUpgradeType::LineExpansion, 1);
	Fixture.Mine->LoadFromSave(PriorMineData);
	TestEqual(TEXT("Saudi level one exposes two slots"),
		Fixture.Mine->GetMaxLines(ECountryType::Saudi), 2);
	TestTrue(TEXT("Saudi level one can buy its third slot"),
		Fixture.Mine->UpgradeLevelUp(ECountryType::Saudi, EMineUpgradeType::LineExpansion));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FOverseasRecipeMaterialSupplyTest,
	"CGR.Overseas.Rule.RecipeMaterialsHaveMineSource",
	EAutomationTestFlags::ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FOverseasRecipeMaterialSupplyTest::RunTest(const FString& Parameters)
{
	const UDataTable* CountryTable = LoadObject<UDataTable>(nullptr,
		TEXT("/Game/CompanyGrowth/Table/WorldMap/DT_CountryInfo.DT_CountryInfo"));
	if (!TestNotNull(TEXT("DT_CountryInfo is loaded"), CountryTable)) return false;

	TSet<EResourceType> MineableMaterials;
	TMap<EResourceType, FName> SourceCountries;
	bool bAllCovered = true;
	for (const FName RowName : CountryTable->GetRowNames())
	{
		const FCountryInfoTable* Country = CountryTable->FindRow<FCountryInfoTable>(RowName, TEXT("RecipeMaterialSupply"));
		if (!Country || !Country->bSupportsMine) continue;
		for (const EResourceType Material : Country->MinableResources)
		{
			const FName* PriorCountry = SourceCountries.Find(Material);
			if (!TestTrue(*FString::Printf(TEXT("%s has exactly one mine country; duplicate source %s / %s"),
				*UEnum::GetValueAsString(Material), PriorCountry ? *PriorCountry->ToString() : TEXT("none"), *RowName.ToString()),
				PriorCountry == nullptr))
			{
				bAllCovered = false;
			}
			SourceCountries.Add(Material, RowName);
			MineableMaterials.Add(Material);
		}
	}
	if (!TestTrue(TEXT("DT_CountryInfo has at least one mineable material"), !MineableMaterials.IsEmpty())) return false;
	const UDataTable* ResourceTable = LoadObject<UDataTable>(nullptr,
		TEXT("/Game/CompanyGrowth/Table/DT_Resource.DT_Resource"));
	if (!TestNotNull(TEXT("DT_Resource is loaded"), ResourceTable)) return false;
	for (const EResourceType Material : MineableMaterials)
	{
		const FString MaterialName = UEnum::GetValueAsString(Material);
		const FName ResourceRow(*StaticEnum<EResourceType>()->GetNameStringByValue(static_cast<int64>(Material)));
		const FResourceInfo* Resource = ResourceTable->FindRow<FResourceInfo>(ResourceRow, TEXT("MineBaseRate"), false);
		if (!TestNotNull(*FString::Printf(TEXT("DT_Resource has %s"), *MaterialName), Resource))
		{
			bAllCovered = false;
			continue;
		}
		if (!TestTrue(*FString::Printf(TEXT("DT_Resource.%s has a finite positive mining rate"), *MaterialName),
			Resource->ResourceType == Material && FMath::IsFinite(Resource->MiningRatePerMinute)
				&& Resource->MiningRatePerMinute > 0.0f)) bAllCovered = false;
	}

	const UEnum* CompanyEnum = StaticEnum<ECompanyType>();
	if (!TestNotNull(TEXT("ECompanyType enum is available"), CompanyEnum)) return false;
	int32 CheckedRecipes = 0;
	for (int32 Value = 0; Value < static_cast<int32>(ECompanyType::Max); ++Value)
	{
		const ECompanyType Industry = static_cast<ECompanyType>(Value);
		if (!IsManufacturingType(Industry)) continue;

		const FString IndustryName = CompanyEnum->GetNameStringByValue(Value);
		const FString TableName = FString::Printf(TEXT("DT_Recipe_%s"), *IndustryName);
		const FString TablePath = FString::Printf(TEXT("/Game/CompanyGrowth/Table/Company/Recipe/%s.%s"),
			*TableName, *TableName);
		const UDataTable* RecipeTable = LoadObject<UDataTable>(nullptr, *TablePath);
		if (!TestNotNull(*FString::Printf(TEXT("%s is loaded"), *TableName), RecipeTable))
		{
			bAllCovered = false;
			continue;
		}
		const TArray<FName> RecipeNames = RecipeTable->GetRowNames();
		if (!TestTrue(*FString::Printf(TEXT("%s has recipes"), *TableName), !RecipeNames.IsEmpty()))
		{
			bAllCovered = false;
			continue;
		}
		for (const FName RecipeName : RecipeNames)
		{
			const FProductRecipeTable* Recipe = RecipeTable->FindRow<FProductRecipeTable>(RecipeName, TEXT("RecipeMaterialSupply"));
			if (!TestNotNull(*FString::Printf(TEXT("%s/%s is readable"), *TableName, *RecipeName.ToString()), Recipe))
			{
				bAllCovered = false;
				continue;
			}
			++CheckedRecipes;
			TArray<TPair<EResourceType, int32>> Materials;
			Recipe->CollectMaterials(Materials);
			for (const TPair<EResourceType, int32>& Material : Materials)
			{
				const FString MaterialName = UEnum::GetValueAsString(Material.Key);
				if (!TestTrue(*FString::Printf(TEXT("%s/%s requires %s (%d), but no mine country supplies it"),
					*TableName, *RecipeName.ToString(), *MaterialName, Material.Value), MineableMaterials.Contains(Material.Key)))
				{
					bAllCovered = false;
				}
			}
		}
	}
	return TestTrue(TEXT("At least one manufacturing recipe was checked"), CheckedRecipes > 0) && bAllCovered;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FOverseasRuleClaimFreesLineTest, "CGR.Overseas.Rule.ClaimFreesLine",
	EAutomationTestFlags::ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FOverseasRuleClaimFreesLineTest::RunTest(const FString& Parameters)
{
	namespace ORT = OverseasRuleTests;
	if (!ORT::ShouldRun(*this)) return true;
	ORT::FRuleFixture Fixture;
	if (!TestTrue(TEXT("Rule fixture has the overseas managers"), Fixture.IsReady())) return false;

	const int32 LineId = ORT::StartFinishedLine(*this, Fixture.Factory, 5);
	if (LineId == INDEX_NONE) return false;
	if (!TestTrue(TEXT("Completed line can be claimed"), Fixture.Factory->ClaimLine(ORT::kRuleFactoryCountry, LineId))) return false;
	TestEqual(TEXT("Claim frees the factory slot"), Fixture.Factory->GetActiveLineCount(ORT::kRuleFactoryCountry), 0);

	FWorldFactoryLineState After;
	TestFalse(TEXT("Claimed line cannot be read again"), Fixture.Factory->GetLineState(ORT::kRuleFactoryCountry, LineId, After));
	TestFalse(TEXT("Claimed line cannot finish again"), Fixture.Factory->InstantFinishLine(ORT::kRuleFactoryCountry, LineId));
	TestFalse(TEXT("Claimed line cannot be claimed again"), Fixture.Factory->ClaimLine(ORT::kRuleFactoryCountry, LineId));
	const TSoftObjectPtr<UTexture2D> NoIcon;
	const int32 NextLineId = Fixture.Factory->StartProduction(ORT::kRuleFactoryCountry, ORT::kRuleIndustry,
		ORT::kRuleProductIndex + 1, FText::FromString(TEXT("Next")), NoIcon, 1.0f, 1, ORT::kRuleGrade);
	TestTrue(TEXT("Freed slot accepts a different product"), NextLineId > LineId);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FOverseasRuleClaimAddsGoodsTest, "CGR.Overseas.Rule.ClaimAddsGoods",
	EAutomationTestFlags::ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FOverseasRuleClaimAddsGoodsTest::RunTest(const FString& Parameters)
{
	namespace ORT = OverseasRuleTests;
	if (!ORT::ShouldRun(*this)) return true;
	ORT::FRuleFixture Fixture;
	if (!TestTrue(TEXT("Rule fixture has the overseas managers"), Fixture.IsReady())) return false;

	const FIntPoint Key(static_cast<int32>(ORT::kRuleIndustry), ORT::kRuleProductIndex);
	const FIntPoint NeighborKey(static_cast<int32>(ORT::kRuleIndustry), ORT::kRuleProductIndex + 1);
	const int64 Before = Fixture.WorldMap->GetProductAmount(Key);
	const int64 NeighborBefore = Fixture.WorldMap->GetProductAmount(NeighborKey);

	const int32 LineId = ORT::StartFinishedLine(*this, Fixture.Factory, 7);
	if (LineId == INDEX_NONE) return false;
	if (!TestTrue(TEXT("Completed line can be claimed"), Fixture.Factory->ClaimLine(ORT::kRuleFactoryCountry, LineId))) return false;
	TestEqual(TEXT("Warehouse grows by the claimed quantity under (CompanyType, ProductIndex)"),
		Fixture.WorldMap->GetProductAmount(Key) - Before, int64(7));
	TestEqual(TEXT("Goods carry the line's order grade"), Fixture.WorldMap->GetProductGrade(Key), ORT::kRuleGrade);
	TestEqual(TEXT("Other product keys are untouched"), Fixture.WorldMap->GetProductAmount(NeighborKey), NeighborBefore);

	TestFalse(TEXT("Duplicate claim cannot pay the same batch again"), Fixture.Factory->ClaimLine(ORT::kRuleFactoryCountry, LineId));
	TestEqual(TEXT("Duplicate claim leaves warehouse quantity unchanged"), Fixture.WorldMap->GetProductAmount(Key) - Before, int64(7));
	TMap<ECountryType, FCountryFactoryData> Saved;
	Fixture.Factory->SerializeForSave(Saved);
	Fixture.Factory->LoadFromSave(Saved);
	TestFalse(TEXT("Reloaded state cannot claim the consumed batch"), Fixture.Factory->ClaimLine(ORT::kRuleFactoryCountry, LineId));
	TestEqual(TEXT("Reloaded state cannot pay the batch again"), Fixture.WorldMap->GetProductAmount(Key) - Before, int64(7));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FOverseasRuleQualityBonusPaysGoodsTest,
	"CGR.Overseas.Rule.QualityBonusPaysGoods",
	EAutomationTestFlags::ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FOverseasRuleQualityBonusPaysGoodsTest::RunTest(const FString& Parameters)
{
	namespace ORT = OverseasRuleTests;
	if (!ORT::ShouldRun(*this)) return true;
	ORT::FRuleFixture Fixture;
	if (!TestTrue(TEXT("Rule fixture has the overseas managers"), Fixture.IsReady())) return false;
	UTableManagerSubsystem* Tables = Fixture.Instance->GetSubsystem<UTableManagerSubsystem>();
	FWorldFactoryUpgradeDefinition QualityDef;
	if (!TestTrue(TEXT("Quality upgrade definition is loaded"), Tables &&
		Tables->GetWorldFactoryUpgradeDefinition(EWorldFactoryUpgradeType::QualityControl, QualityDef))) return false;
	if (!TestTrue(TEXT("Quality upgrade has a positive quantity bonus"), QualityDef.PerLevel > 0.0f)) return false;
	if (!TestTrue(TEXT("Quality level 1 is bought"),
		Fixture.Factory->UpgradeLevelUp(ORT::kRuleFactoryCountry, EWorldFactoryUpgradeType::QualityControl))) return false;

	constexpr int64 BatchQty = 1000;
	const int64 ExpectedBonus = static_cast<int64>(FMath::FloorToDouble(
		static_cast<double>(BatchQty) * static_cast<double>(QualityDef.PerLevel) + 1e-6));
	if (!TestTrue(TEXT("The selected batch yields at least one bonus unit"), ExpectedBonus > 0)) return false;
	int64 AddedQty = 0;
	int32 LineId = INDEX_NONE;
	if (!ORT::ClaimFinishedBatch(*this, Fixture, ORT::kRuleProductIndex, ORT::kRuleGrade,
		BatchQty, AddedQty, &LineId)) return false;
	TestEqual(TEXT("Claimed warehouse goods include the DT quality bonus"), AddedQty, BatchQty + ExpectedBonus);
	TestFalse(TEXT("A second claim cannot pay the quality bonus again"),
		Fixture.Factory->ClaimLine(ORT::kRuleFactoryCountry, LineId));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FOverseasRuleQualityCarrySurvivesSaveAndStaysWithProductGradeTest,
	"CGR.Overseas.Rule.QualityCarrySurvivesSaveAndStaysWithProductGrade",
	EAutomationTestFlags::ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FOverseasRuleQualityCarrySurvivesSaveAndStaysWithProductGradeTest::RunTest(const FString& Parameters)
{
	namespace ORT = OverseasRuleTests;
	if (!ORT::ShouldRun(*this)) return true;
	ORT::FRuleFixture Fixture;
	if (!TestTrue(TEXT("Rule fixture has the overseas managers"), Fixture.IsReady())) return false;
	UTableManagerSubsystem* Tables = Fixture.Instance->GetSubsystem<UTableManagerSubsystem>();
	FWorldFactoryUpgradeDefinition QualityDef;
	if (!TestTrue(TEXT("Quality upgrade definition is loaded"), Tables &&
		Tables->GetWorldFactoryUpgradeDefinition(EWorldFactoryUpgradeType::QualityControl, QualityDef))) return false;
	if (!TestTrue(TEXT("Fixture quality bonus is fractional per item"),
		QualityDef.PerLevel > 0.0f && QualityDef.PerLevel < 1.0f)) return false;
	const int32 UnitsForBonus = FMath::CeilToInt((1.0 - 1e-6) / static_cast<double>(QualityDef.PerLevel));
	if (!TestTrue(TEXT("A few split batches can accumulate one bonus unit"),
		UnitsForBonus >= 4 && UnitsForBonus <= 1000)) return false;
	if (!TestTrue(TEXT("Quality level 1 is bought"),
		Fixture.Factory->UpgradeLevelUp(ORT::kRuleFactoryCountry, EWorldFactoryUpgradeType::QualityControl))) return false;

	const int32 FirstQty = UnitsForBonus / 2;
	const int32 SecondQty = UnitsForBonus - FirstQty - 1;
	int64 AddedQty = 0;
	if (!ORT::ClaimFinishedBatch(*this, Fixture, ORT::kRuleProductIndex, ORT::kRuleGrade,
		FirstQty, AddedQty)) return false;
	TestEqual(TEXT("First partial batch pays its base units"), AddedQty, int64(FirstQty));
	TMap<ECountryType, FCountryFactoryData> Saved;
	Fixture.Factory->SerializeForSave(Saved);
	Fixture.Factory->LoadFromSave(Saved);
	if (!ORT::ClaimFinishedBatch(*this, Fixture, ORT::kRuleProductIndex, ORT::kRuleGrade,
		SecondQty, AddedQty)) return false;
	TestEqual(TEXT("Second partial batch pays its base units"), AddedQty, int64(SecondQty));
	if (!ORT::ClaimFinishedBatch(*this, Fixture, ORT::kRuleProductIndex + 1, ORT::kRuleGrade,
		1, AddedQty)) return false;
	TestEqual(TEXT("Another product cannot consume this product's carry"), AddedQty, int64(1));
	if (!ORT::ClaimFinishedBatch(*this, Fixture, ORT::kRuleProductIndex, EQualityGrade::B,
		1, AddedQty)) return false;
	TestEqual(TEXT("Another grade cannot consume this grade's carry"), AddedQty, int64(1));
	int32 LastLineId = INDEX_NONE;
	if (!ORT::ClaimFinishedBatch(*this, Fixture, ORT::kRuleProductIndex, ORT::kRuleGrade,
		1, AddedQty, &LastLineId)) return false;
	TestEqual(TEXT("Saved fractional carry pays exactly one unit on the matching batch"), AddedQty, int64(2));
	TestFalse(TEXT("Claimed carry cannot be paid twice"),
		Fixture.Factory->ClaimLine(ORT::kRuleFactoryCountry, LastLineId));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FOverseasRuleAutomationSpeedsInstalledLinesTest,
	"CGR.Overseas.Rule.AutomationSpeedsInstalledLines",
	EAutomationTestFlags::ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FOverseasRuleAutomationSpeedsInstalledLinesTest::RunTest(const FString& Parameters)
{
	namespace ORT = OverseasRuleTests;
	if (!ORT::ShouldRun(*this)) return true;
	ORT::FRuleFixture Fixture;
	if (!TestTrue(TEXT("Rule fixture has the overseas managers"), Fixture.IsReady())) return false;
	UTableManagerSubsystem* Tables = Fixture.Instance->GetSubsystem<UTableManagerSubsystem>();
	FWorldFactoryUpgradeDefinition AutomationDef;
	if (!TestTrue(TEXT("Automation upgrade definition is loaded"), Tables &&
		Tables->GetWorldFactoryUpgradeDefinition(EWorldFactoryUpgradeType::Automation, AutomationDef))) return false;
	if (!TestTrue(TEXT("Automation has a positive speed bonus"), AutomationDef.PerLevel > 0.0f)) return false;

	const TSoftObjectPtr<UTexture2D> NoIcon;
	const int32 ActiveId = Fixture.Factory->StartProduction(ORT::kRuleFactoryCountry, ORT::kRuleIndustry,
		ORT::kRuleProductIndex, FText::FromString(TEXT("Active")), NoIcon, 0.2f, 100, ORT::kRuleGrade);
	const int32 FinishedId = Fixture.Factory->StartProduction(ORT::kRuleFactoryCountry, ORT::kRuleIndustry,
		ORT::kRuleProductIndex + 1, FText::FromString(TEXT("Finished")), NoIcon, 0.2f, 3, ORT::kRuleGrade);
	if (!TestTrue(TEXT("Both existing lines start"), ActiveId > 0 && FinishedId > 0)) return false;
	if (!TestTrue(TEXT("Second line completes before the upgrade"),
		Fixture.Factory->InstantFinishLine(ORT::kRuleFactoryCountry, FinishedId))) return false;
	TMap<ECountryType, FCountryFactoryData> Saved;
	Fixture.Factory->SerializeForSave(Saved);
	FCountryFactoryData* CountryData = Saved.Find(ORT::kRuleFactoryCountry);
	if (!TestTrue(TEXT("Existing lines are in save state"), CountryData && CountryData->ActiveLines.Num() == 2)) return false;
	CountryData->ActiveLines[0].StartWallUtc = FDateTime::UtcNow() - FTimespan::FromSeconds(12.5);
	Fixture.Factory->LoadFromSave(Saved);
	FWorldFactoryLineState Before;
	FWorldFactoryLineState FinishedBefore;
	if (!TestTrue(TEXT("Both line states are readable before upgrade"),
		Fixture.Factory->GetLineState(ORT::kRuleFactoryCountry, ActiveId, Before) &&
		Fixture.Factory->GetLineState(ORT::kRuleFactoryCountry, FinishedId, FinishedBefore))) return false;
	const double RawBefore = Before.LineElapsedSec * static_cast<double>(Before.RatePerSecond);
	if (!TestTrue(TEXT("Existing line has fractional progress before upgrade"),
		RawBefore > 2.25 && RawBefore < 2.75 && !Before.bCompleted)) return false;
	if (!TestTrue(TEXT("Automation level 1 is bought"),
		Fixture.Factory->UpgradeLevelUp(ORT::kRuleFactoryCountry, EWorldFactoryUpgradeType::Automation))) return false;
	FWorldFactoryLineState After;
	FWorldFactoryLineState FinishedAfter;
	if (!TestTrue(TEXT("Both line states remain readable after upgrade"),
		Fixture.Factory->GetLineState(ORT::kRuleFactoryCountry, ActiveId, After) &&
		Fixture.Factory->GetLineState(ORT::kRuleFactoryCountry, FinishedId, FinishedAfter))) return false;
	TestTrue(TEXT("Existing active line gains the DT speed bonus"),
		FMath::IsNearlyEqual(After.RatePerSecond,
			Before.RatePerSecond * (1.0f + AutomationDef.PerLevel), 0.0001f));
	TestEqual(TEXT("Upgrade does not retroactively add whole units"), After.CurrentQty, Before.CurrentQty);
	const double RawAfter = After.LineElapsedSec * static_cast<double>(After.RatePerSecond);
	TestTrue(TEXT("Upgrade preserves fractional progress"), FMath::IsNearlyEqual(RawAfter, RawBefore, 0.02));
	TestTrue(TEXT("Completed line stays completed"), FinishedAfter.bCompleted);
	TestEqual(TEXT("Completed line keeps its finished quantity"), FinishedAfter.CurrentQty, FinishedBefore.CurrentQty);

	Fixture.Factory->SerializeForSave(Saved);
	CountryData = Saved.Find(ORT::kRuleFactoryCountry);
	if (!TestTrue(TEXT("Upgraded active line is serialized"), CountryData && CountryData->ActiveLines.Num() == 2)) return false;
	CountryData->ActiveLines[0].StartWallUtc -= FTimespan::FromSeconds(10.0);
	Fixture.Factory->LoadFromSave(Saved);
	FWorldFactoryLineState Later;
	if (!TestTrue(TEXT("Aged upgraded line is readable"),
		Fixture.Factory->GetLineState(ORT::kRuleFactoryCountry, ActiveId, Later))) return false;
	const double RawLater = Later.LineElapsedSec * static_cast<double>(Later.RatePerSecond);
	TestTrue(TEXT("Following ten seconds use the new rate"),
		FMath::IsNearlyEqual(RawLater - RawAfter, 10.0 * static_cast<double>(After.RatePerSecond), 0.02));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FOverseasRuleAutomationPreservesFutureStartTest,
	"CGR.Overseas.Rule.AutomationPreservesFutureStart",
	EAutomationTestFlags::ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FOverseasRuleAutomationPreservesFutureStartTest::RunTest(const FString& Parameters)
{
	namespace ORT = OverseasRuleTests;
	if (!ORT::ShouldRun(*this)) return true;
	ORT::FRuleFixture Fixture;
	if (!TestTrue(TEXT("Rule fixture has the overseas managers"), Fixture.IsReady())) return false;
	const TSoftObjectPtr<UTexture2D> NoIcon;
	const int32 LineId = Fixture.Factory->StartProduction(ORT::kRuleFactoryCountry, ORT::kRuleIndustry,
		ORT::kRuleProductIndex, FText::FromString(TEXT("Future")), NoIcon, 0.2f, 100, ORT::kRuleGrade);
	if (!TestTrue(TEXT("Delayed line starts"), LineId > 0)) return false;
	TMap<ECountryType, FCountryFactoryData> Saved;
	Fixture.Factory->SerializeForSave(Saved);
	FCountryFactoryData* CountryData = Saved.Find(ORT::kRuleFactoryCountry);
	if (!TestTrue(TEXT("Delayed line is serialized"), CountryData && CountryData->ActiveLines.Num() == 1)) return false;
	const FDateTime FutureStart = FDateTime::UtcNow() + FTimespan::FromHours(1);
	CountryData->ActiveLines[0].StartWallUtc = FutureStart;
	Fixture.Factory->LoadFromSave(Saved);
	FWorldFactoryLineState Before;
	if (!TestTrue(TEXT("Delayed line is readable"),
		Fixture.Factory->GetLineState(ORT::kRuleFactoryCountry, LineId, Before))) return false;
	TestEqual(TEXT("Future start has no progress"), Before.CurrentQty, int64(0));
	if (!TestTrue(TEXT("Automation level 1 is bought"),
		Fixture.Factory->UpgradeLevelUp(ORT::kRuleFactoryCountry, EWorldFactoryUpgradeType::Automation))) return false;
	FWorldFactoryLineState After;
	if (!TestTrue(TEXT("Upgraded delayed line is readable"),
		Fixture.Factory->GetLineState(ORT::kRuleFactoryCountry, LineId, After))) return false;
	TestEqual(TEXT("Automation preserves the remaining offline delay"), After.StartWallUtc.GetTicks(), FutureStart.GetTicks());
	TestEqual(TEXT("Upgraded future start still has no progress"), After.CurrentQty, int64(0));
	TestTrue(TEXT("Delayed line gets the new rate"), After.RatePerSecond > Before.RatePerSecond);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FOverseasRuleInvalidIndustryClaimTest, "CGR.Overseas.Rule.InvalidIndustryClaimPreservesLine",
	EAutomationTestFlags::ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FOverseasRuleInvalidIndustryClaimTest::RunTest(const FString& Parameters)
{
	namespace ORT = OverseasRuleTests;
	if (!ORT::ShouldRun(*this)) return true;
	ORT::FRuleFixture Fixture;
	if (!TestTrue(TEXT("Rule fixture has the overseas managers"), Fixture.IsReady())) return false;
	const TSoftObjectPtr<UTexture2D> NoIcon;
	const int32 LineId = Fixture.Factory->StartProduction(ORT::kRuleFactoryCountry, ECompanyType::None,
		ORT::kRuleProductIndex, FText::FromString(TEXT("Invalid")), NoIcon, 1.0f, 1);
	if (!TestTrue(TEXT("Invalid-industry batch exists"), LineId > 0)) return false;
	if (!TestTrue(TEXT("Invalid-industry batch completes"), Fixture.Factory->InstantFinishLine(ORT::kRuleFactoryCountry, LineId))) return false;
	AddExpectedError(TEXT("ClaimLine: 라인"), EAutomationExpectedErrorFlags::Contains, 1);
	TestFalse(TEXT("A batch with no warehouse key cannot be claimed"), Fixture.Factory->ClaimLine(ORT::kRuleFactoryCountry, LineId));
	FWorldFactoryLineState StillReady;
	if (!TestTrue(TEXT("Failed payout preserves the line"), Fixture.Factory->GetLineState(ORT::kRuleFactoryCountry, LineId, StillReady))) return false;
	TestTrue(TEXT("Failed payout preserves its completed batch"), StillReady.bCompleted);
	TestEqual(TEXT("Failed payout preserves its quantity"), StillReady.CurrentQty, int64(1));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FOverseasRuleMineIntakeFillsWarehouseTest, "CGR.Overseas.Rule.MineIntakeFillsWarehouse",
	EAutomationTestFlags::ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FOverseasRuleMineIntakeFillsWarehouseTest::RunTest(const FString& Parameters)
{
	namespace ORT = OverseasRuleTests;
	if (!ORT::ShouldRun(*this)) return true;
	ORT::FRuleFixture Fixture;
	if (!TestTrue(TEXT("Rule fixture has the overseas managers"), Fixture.IsReady())) return false;
	if (!ORT::StartAgedMineLine(*this, Fixture, FTimespan::FromSeconds(30))) return false;

	const int64 Cap = Fixture.Mine->GetMaxStorage(ORT::kRuleMineCountry);
	const double Rate = ORT::MineRatePerSecond(Fixture);
	const int64 Expected = FMath::Min<int64>(static_cast<int64>(FMath::FloorToDouble(30.0 * Rate)), Cap);
	FMineIntakeState Shown;
	if (!TestTrue(TEXT("Intake state is readable"), Fixture.Mine->GetIntakeState(ORT::kRuleMineCountry, ORT::kRuleMineResource, Shown))) return false;
	TestEqual(TEXT("Intake cap is the line cap"), Shown.Cap, Cap);
	TestTrue(TEXT("Shown stock includes unsettled mining"), Shown.Stock >= Expected);

	const int64 Given = Fixture.Mine->SettleIntake(ORT::kRuleMineCountry, ORT::kRuleMineResource);
	const int64 Stock = Fixture.Resources->GetResourceAmount(ORT::kRuleMineResource);
	TestTrue(TEXT("Settle moves 30 seconds of mining into the warehouse"),
		Given >= Expected && Given <= FMath::Min<int64>(static_cast<int64>(FMath::FloorToDouble(31.0 * Rate)), Cap));
	TestEqual(TEXT("Warehouse stock equals the moved amount"), Stock, Given);
	TestTrue(TEXT("Shown stock matched the settled stock"), Stock - Shown.Stock >= 0 && Stock - Shown.Stock <= 1);
	FMineLineState Line;
	if (!TestTrue(TEXT("Line state is readable"), Fixture.Mine->GetLineState(ORT::kRuleMineCountry, ORT::kRuleMineResource, Line))) return false;
	TestEqual(TEXT("Nothing is left unsettled after settling"), Line.CurrentQty, int64(0));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FOverseasRuleMineIntakeStopsAtCapTest, "CGR.Overseas.Rule.MineIntakeStopsAtCap",
	EAutomationTestFlags::ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FOverseasRuleMineIntakeStopsAtCapTest::RunTest(const FString& Parameters)
{
	namespace ORT = OverseasRuleTests;
	if (!ORT::ShouldRun(*this)) return true;
	ORT::FRuleFixture Fixture;
	if (!TestTrue(TEXT("Rule fixture has the overseas managers"), Fixture.IsReady())) return false;
	if (!ORT::StartAgedMineLine(*this, Fixture, FTimespan::FromHours(10))) return false;

	const int64 Cap = Fixture.Mine->GetMaxStorage(ORT::kRuleMineCountry);
	TestEqual(TEXT("Settle stops at the current cap"), Fixture.Mine->SettleIntake(ORT::kRuleMineCountry, ORT::kRuleMineResource), Cap);
	FMineIntakeState State;
	if (!TestTrue(TEXT("Intake state is readable"), Fixture.Mine->GetIntakeState(ORT::kRuleMineCountry, ORT::kRuleMineResource, State))) return false;
	TestTrue(TEXT("Full warehouse reports full"), State.bFull);
	TestEqual(TEXT("Full warehouse has no time to full"), State.SecondsToFull, 0.0);
	TestTrue(TEXT("Country reports a full resource"), Fixture.Mine->IsCountryAnyFull(ORT::kRuleMineCountry));
	TestTrue(TEXT("Its only line is full"), Fixture.Mine->IsCountryAllFull(ORT::kRuleMineCountry));
	TestEqual(TEXT("Full warehouse takes nothing more"), Fixture.Mine->SettleIntake(ORT::kRuleMineCountry, ORT::kRuleMineResource), int64(0));
	TestTrue(TEXT("Stopped line clock sits at now"),
		(FDateTime::UtcNow() - ORT::MineLineStart(Fixture)).GetTotalSeconds() < 5.0);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FOverseasRuleMineIntakeKeepsOverflowFromRewardsTest, "CGR.Overseas.Rule.MineIntakeKeepsOverflowFromRewards",
	EAutomationTestFlags::ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FOverseasRuleMineIntakeKeepsOverflowFromRewardsTest::RunTest(const FString& Parameters)
{
	namespace ORT = OverseasRuleTests;
	if (!ORT::ShouldRun(*this)) return true;
	ORT::FRuleFixture Fixture;
	if (!TestTrue(TEXT("Rule fixture has the overseas managers"), Fixture.IsReady())) return false;
	if (!ORT::StartAgedMineLine(*this, Fixture, FTimespan::Zero())) return false;

	const int64 Cap = Fixture.Mine->GetMaxStorage(ORT::kRuleMineCountry);
	const int64 Overflow = Cap + 200;
	const int64 BelowCap = Cap / 2;
	Fixture.Resources->StoreResource(ORT::kRuleMineResource, Overflow, /*bShouldSave=*/false);
	TestEqual(TEXT("Over-cap warehouse takes nothing"), Fixture.Mine->SettleIntake(ORT::kRuleMineCountry, ORT::kRuleMineResource), int64(0));
	TestEqual(TEXT("Reward overflow is kept"), Fixture.Resources->GetResourceAmount(ORT::kRuleMineResource), Overflow);

	Fixture.Resources->SpendResource(ORT::kRuleMineResource, Overflow - BelowCap, /*bShouldSave=*/false);
	if (!ORT::AgeMineLine(*this, Fixture, FTimespan::FromMinutes(10))) return false;
	const int64 Given = Fixture.Mine->SettleIntake(ORT::kRuleMineCountry, ORT::kRuleMineResource);
	TestTrue(TEXT("Mining resumes once spending drops below the cap"), Given > 0 && Given <= Cap - BelowCap);
	TestEqual(TEXT("Resumed mining lands in the warehouse"), Fixture.Resources->GetResourceAmount(ORT::kRuleMineResource), BelowCap + Given);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FOverseasRuleMineIntakeOfflineBoostClampedTest, "CGR.Overseas.Rule.MineIntakeOfflineBoostClamped",
	EAutomationTestFlags::ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FOverseasRuleMineIntakeOfflineBoostClampedTest::RunTest(const FString& Parameters)
{
	namespace ORT = OverseasRuleTests;
	if (!ORT::ShouldRun(*this)) return true;
	ORT::FRuleFixture Fixture;
	if (!TestTrue(TEXT("Rule fixture has the overseas managers"), Fixture.IsReady())) return false;
	if (!ORT::StartAgedMineLine(*this, Fixture, FTimespan::FromHours(10))) return false;
	if (!TestTrue(TEXT("Offline boost level 1 is bought"),
		Fixture.Mine->UpgradeLevelUp(ORT::kRuleMineCountry, EMineUpgradeType::OfflineCatchupBoost))) return false;

	Fixture.Mine->ApplyServerOfflineCatchup(36000.0f);
	TestEqual(TEXT("Ten hours offline fills the warehouse to its cap only"),
		Fixture.Resources->GetResourceAmount(ORT::kRuleMineResource), Fixture.Mine->GetMaxStorage(ORT::kRuleMineCountry));
	TestTrue(TEXT("Clamped intake pulls the line clock to now"),
		(FDateTime::UtcNow() - ORT::MineLineStart(Fixture)).GetTotalSeconds() < 5.0);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FOverseasRuleMineIntakeNoLineNoCapTest, "CGR.Overseas.Rule.MineIntakeNoLineNoCap",
	EAutomationTestFlags::ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FOverseasRuleMineIntakeNoLineNoCapTest::RunTest(const FString& Parameters)
{
	namespace ORT = OverseasRuleTests;
	if (!ORT::ShouldRun(*this)) return true;
	ORT::FRuleFixture Fixture;
	if (!TestTrue(TEXT("Rule fixture has the overseas managers"), Fixture.IsReady())) return false;
	Fixture.Mine->EnsureCountryLines(ORT::kRuleMineCountry);
	ORT::ClearMineStock(Fixture);

	FMineIntakeState State;
	TestFalse(TEXT("A resource without a line has no intake state"),
		Fixture.Mine->GetIntakeState(ORT::kRuleMineCountry, ORT::kRuleMineResource, State));
	TestEqual(TEXT("A resource without a line takes nothing"),
		Fixture.Mine->SettleIntake(ORT::kRuleMineCountry, ORT::kRuleMineResource), int64(0));
	TestFalse(TEXT("A country without lines is not all full"), Fixture.Mine->IsCountryAllFull(ORT::kRuleMineCountry));

	if (!ORT::StartAgedMineLine(*this, Fixture, FTimespan::Zero())) return false;
	TestEqual(TEXT("A brand-new line has mined nothing yet"),
		Fixture.Mine->SettleIntake(ORT::kRuleMineCountry, ORT::kRuleMineResource), int64(0));
	if (!ORT::AgeMineLine(*this, Fixture, FTimespan::FromMinutes(5))) return false;
	TestTrue(TEXT("The new line starts filling the warehouse"),
		Fixture.Mine->SettleIntake(ORT::kRuleMineCountry, ORT::kRuleMineResource) > 0);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FOverseasRuleMineInstallationUsesFixedCostTest,
	"CGR.Overseas.Rule.MineInstallationUsesFixedCost",
	EAutomationTestFlags::ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FOverseasRuleMineInstallationUsesFixedCostTest::RunTest(const FString& Parameters)
{
	namespace ORT = OverseasRuleTests;
	if (!ORT::ShouldRun(*this)) return true;
	ORT::FRuleFixture Fixture;
	if (!TestTrue(TEXT("Fixture is ready"), Fixture.IsReady())) return false;
	UTableManagerSubsystem* Tables = Fixture.Instance->GetSubsystem<UTableManagerSubsystem>();
	bool bFound = false;
	const FResourceInfo Info = Tables->GetResourceInfo(ORT::kRuleMineResource, bFound);
	if (!TestTrue(TEXT("Priced mining resource is configured"), bFound && Info.BasePrice > 0)) return false;
	Fixture.Resources->StoreResource(EResourceType::Money, 1'000'000'000'000LL, false);
	const int64 InitialCap = Fixture.Mine->GetMaxStorage(ORT::kRuleMineCountry);
	if (!TestTrue(TEXT("Storage capacity differs from one installation fee"), InitialCap > 1)) return false;
	const int64 MoneyBefore = Fixture.Resources->GetResourceAmount(EResourceType::Money);
	if (!TestTrue(TEXT("Resource-only installation succeeds"),
		Fixture.Mine->CreateMineLine(ORT::kRuleMineCountry, ORT::kRuleMineResource))) return false;
	TestEqual(TEXT("Installation deducts one resource base price"),
		MoneyBefore - Fixture.Resources->GetResourceAmount(EResourceType::Money), static_cast<int64>(Info.BasePrice));
	TestEqual(TEXT("New line uses current warehouse upgrade capacity"),
		Fixture.Mine->GetEffectiveMaxStorage(ORT::kRuleMineCountry, ORT::kRuleMineResource), InitialCap);
	if (!TestTrue(TEXT("Storage upgrade succeeds"),
		Fixture.Mine->UpgradeLevelUp(ORT::kRuleMineCountry, EMineUpgradeType::MiningStorage))) return false;
	const int64 UpgradedCap = Fixture.Mine->GetMaxStorage(ORT::kRuleMineCountry);
	TestTrue(TEXT("Storage upgrade increases installed line capacity"), UpgradedCap > InitialCap);
	TestEqual(TEXT("Existing line follows the upgraded capacity"),
		Fixture.Mine->GetEffectiveMaxStorage(ORT::kRuleMineCountry, ORT::kRuleMineResource), UpgradedCap);
	TMap<ECountryType, FCountryMineData> Saved;
	Fixture.Mine->SerializeForSave(Saved);
	Saved.FindChecked(ORT::kRuleMineCountry).ActiveLines.Reset();
	Fixture.Mine->LoadFromSave(Saved);
	const int64 MoneyBeforeSecond = Fixture.Resources->GetResourceAmount(EResourceType::Money);
	if (!TestTrue(TEXT("Installation after storage upgrade succeeds"),
		Fixture.Mine->CreateMineLine(ORT::kRuleMineCountry, ORT::kRuleMineResource))) return false;
	TestEqual(TEXT("Storage upgrade does not increase installation fee"),
		MoneyBeforeSecond - Fixture.Resources->GetResourceAmount(EResourceType::Money), static_cast<int64>(Info.BasePrice));
	TestEqual(TEXT("Later installation uses the same current capacity"),
		Fixture.Mine->GetEffectiveMaxStorage(ORT::kRuleMineCountry, ORT::kRuleMineResource), UpgradedCap);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FOverseasRuleMineStorageAffectsInstalledLinesTest,
	"CGR.Overseas.Rule.MineStorageAffectsInstalledLines",
	EAutomationTestFlags::ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FOverseasRuleMineStorageAffectsInstalledLinesTest::RunTest(const FString& Parameters)
{
	namespace ORT = OverseasRuleTests;
	if (!ORT::ShouldRun(*this)) return true;
	ORT::FRuleFixture Fixture;
	if (!TestTrue(TEXT("Rule fixture has the overseas managers"), Fixture.IsReady())) return false;
	Fixture.Resources->StoreResource(EResourceType::Money, 1'000'000'000'000LL, /*bShouldSave=*/false);
	Fixture.Mine->EnsureCountryLines(ORT::kRuleMineCountry);
	ORT::ClearMineStock(Fixture);
	const int64 InitialCap = Fixture.Mine->GetMaxStorage(ORT::kRuleMineCountry);
	if (!TestTrue(TEXT("A resource-only mine line is created"),
		Fixture.Mine->CreateMineLine(ORT::kRuleMineCountry, ORT::kRuleMineResource))) return false;
	TestEqual(TEXT("Installed line begins at current country capacity"),
		Fixture.Mine->GetEffectiveMaxStorage(ORT::kRuleMineCountry, ORT::kRuleMineResource), InitialCap);
	TMap<ECountryType, FCountryMineData> Saved;
	Fixture.Mine->SerializeForSave(Saved);
	FCountryMineData* CountryData = Saved.Find(ORT::kRuleMineCountry);
	if (!TestTrue(TEXT("Installed line can be aged"), CountryData && CountryData->ActiveLines.Num() == 1)) return false;
	CountryData->ActiveLines[0].StartWallUtc = FDateTime::UtcNow() - FTimespan::FromHours(10);
	Fixture.Mine->LoadFromSave(Saved);
	FMineLineState BeforeStorageUpgrade;
	if (!TestTrue(TEXT("Old capacity saturates after a long wait"),
		Fixture.Mine->GetLineState(ORT::kRuleMineCountry, ORT::kRuleMineResource, BeforeStorageUpgrade) &&
		BeforeStorageUpgrade.bSaturated && BeforeStorageUpgrade.CurrentQty == InitialCap)) return false;
	if (!TestTrue(TEXT("Storage level 1 is bought"),
		Fixture.Mine->UpgradeLevelUp(ORT::kRuleMineCountry, EMineUpgradeType::MiningStorage))) return false;
	const int64 UpgradedCap = Fixture.Mine->GetMaxStorage(ORT::kRuleMineCountry);
	if (!TestTrue(TEXT("Storage level 1 adds capacity"), UpgradedCap > InitialCap)) return false;
	TestEqual(TEXT("Existing line follows current country capacity after level 1"),
		Fixture.Mine->GetEffectiveMaxStorage(ORT::kRuleMineCountry, ORT::kRuleMineResource), UpgradedCap);
	FMineLineState AfterStorageUpgrade;
	if (!TestTrue(TEXT("Upgraded line remains readable"),
		Fixture.Mine->GetLineState(ORT::kRuleMineCountry, ORT::kRuleMineResource, AfterStorageUpgrade))) return false;
	TestEqual(TEXT("Storage upgrade does not retroactively mine past the old cap"), AfterStorageUpgrade.CurrentQty, InitialCap);
	TestFalse(TEXT("Higher cap lets the old line resume mining"), AfterStorageUpgrade.bSaturated);

	Fixture.Mine->SerializeForSave(Saved);
	CountryData = Saved.Find(ORT::kRuleMineCountry);
	if (!TestTrue(TEXT("Installed line is serialized"), CountryData && CountryData->ActiveLines.Num() == 1)) return false;
	CountryData->ActiveLines[0].StartWallUtc -= FTimespan::FromMinutes(1);
	Fixture.Mine->LoadFromSave(Saved);
	FMineLineState ResumedLine;
	if (!TestTrue(TEXT("Resumed line is readable"),
		Fixture.Mine->GetLineState(ORT::kRuleMineCountry, ORT::kRuleMineResource, ResumedLine))) return false;
	TestTrue(TEXT("Line mines new units after storage upgrade"), ResumedLine.CurrentQty > InitialCap);
	TestEqual(TEXT("Original line gain survives save/load"),
		Fixture.Mine->GetEffectiveMaxStorage(ORT::kRuleMineCountry, ORT::kRuleMineResource), UpgradedCap);

	CountryData->ActiveLines.Reset();
	Fixture.Mine->LoadFromSave(Saved);
	if (!TestTrue(TEXT("A new line can be installed after level 1"),
		Fixture.Mine->CreateMineLine(ORT::kRuleMineCountry, ORT::kRuleMineResource))) return false;
	TestEqual(TEXT("New line begins at the already upgraded country capacity"),
		Fixture.Mine->GetEffectiveMaxStorage(ORT::kRuleMineCountry, ORT::kRuleMineResource), UpgradedCap);
	Fixture.Mine->SerializeForSave(Saved);
	CountryData = Saved.Find(ORT::kRuleMineCountry);
	if (!TestTrue(TEXT("New line is serialized"), CountryData && CountryData->ActiveLines.Num() == 1)) return false;
	CountryData->ActiveLines[0].StartWallUtc = FDateTime::UtcNow() - FTimespan::FromSeconds(40);
	Fixture.Mine->LoadFromSave(Saved);
	FMineLineState BeforeRateUpgrade;
	if (!TestTrue(TEXT("Partially mined line is readable"),
		Fixture.Mine->GetLineState(ORT::kRuleMineCountry, ORT::kRuleMineResource, BeforeRateUpgrade))) return false;
	if (!TestTrue(TEXT("Rate level 1 is bought"),
		Fixture.Mine->UpgradeLevelUp(ORT::kRuleMineCountry, EMineUpgradeType::MiningRate))) return false;
	FMineLineState AfterRateUpgrade;
	if (!TestTrue(TEXT("Rate-upgraded line is readable"),
		Fixture.Mine->GetLineState(ORT::kRuleMineCountry, ORT::kRuleMineResource, AfterRateUpgrade))) return false;
	TestEqual(TEXT("Rate upgrade does not retroactively increase mined units"),
		AfterRateUpgrade.CurrentQty, BeforeRateUpgrade.CurrentQty);
	TestTrue(TEXT("Rate upgrade preserves fractional progress"),
		FMath::IsNearlyEqual(AfterRateUpgrade.PendingFraction, BeforeRateUpgrade.PendingFraction, 0.01f));
	if (!TestTrue(TEXT("Storage level 2 is bought"),
		Fixture.Mine->UpgradeLevelUp(ORT::kRuleMineCountry, EMineUpgradeType::MiningStorage))) return false;
	TestEqual(TEXT("Later upgrade applies the latest country capacity to the new line"),
		Fixture.Mine->GetEffectiveMaxStorage(ORT::kRuleMineCountry, ORT::kRuleMineResource), Fixture.Mine->GetMaxStorage(ORT::kRuleMineCountry));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FOverseasRuleMineStorageCoversTierFiveUnitsTest, "CGR.Overseas.Rule.MineStorageCoversTierFiveUnits",
	EAutomationTestFlags::ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FOverseasRuleMineStorageCoversTierFiveUnitsTest::RunTest(const FString& Parameters)
{
	namespace ORT = OverseasRuleTests;
	if (!ORT::ShouldRun(*this)) return true;
	ORT::FRuleFixture Fixture;
	if (!TestTrue(TEXT("Rule fixture has the overseas managers"), Fixture.IsReady())) return false;
	UTableManagerSubsystem* Tables = Fixture.Instance->GetSubsystem<UTableManagerSubsystem>();
	FMineUpgradeDefinition Storage;
	if (!TestTrue(TEXT("MiningStorage row exists"), Tables && Tables->GetMineUpgradeDefinition(EMineUpgradeType::MiningStorage, Storage))) return false;
	TestEqual(TEXT("Storage cost uses the gentle power band"), Storage.CostCurveType, ECostCurveType::Power);
	TestEqual(TEXT("Gentle band scale"), Storage.CostLevelScale, 12.0f);
	TestTrue(TEXT("Per-level gain is 5~10% of the base (GDD_CORE integer slot rule)"),
		Storage.PerLevel >= Storage.BaseValue * 0.05f && Storage.PerLevel <= Storage.BaseValue * 0.10f);
	TestEqual(TEXT("Storage has no level cap"), Storage.MaxLevel, 0);

	// 승인 표(2026-10-24, Tools/MineAutoIntake/storage_curve.py): 단계 진입 때 기대하는 창고 한도 레벨
	struct FTierLevel { ECompanyType Industry; int32 Tier; int32 Level; };
	const FTierLevel Expected[] = {
		{ ECompanyType::Automobile, 1, 0 }, { ECompanyType::Automobile, 10, 10 }, { ECompanyType::Automobile, 30, 32 },
		{ ECompanyType::Automobile, 60, 94 }, { ECompanyType::Automobile, 100, 519 },
		{ ECompanyType::Electronics, 1, 0 }, { ECompanyType::Electronics, 10, 0 }, { ECompanyType::Electronics, 30, 16 },
		{ ECompanyType::Electronics, 60, 52 }, { ECompanyType::Electronics, 100, 82 },
	};
	for (const FTierLevel& Row : Expected)
	{
		bool bFound = false;
		const FProductRecipeTable Recipe = Tables->GetProductRecipe(Row.Industry, Row.Tier, bFound);
		if (!TestTrue(*FString::Printf(TEXT("%s %d recipe exists"), *UEnum::GetValueAsString(Row.Industry), Row.Tier), bFound)) continue;
		TArray<TPair<EResourceType, int32>> Materials;
		Recipe.CollectMaterials(Materials);
		int32 MaxNeed = 0;
		for (const TPair<EResourceType, int32>& Material : Materials) MaxNeed = FMath::Max(MaxNeed, Material.Value);
		const double Cap = static_cast<double>(Storage.BaseValue) + static_cast<double>(Storage.PerLevel) * Row.Level;
		TestTrue(*FString::Printf(TEXT("%s %d: Lv%d cap %.0f holds 5 x %d"), *UEnum::GetValueAsString(Row.Industry), Row.Tier,
			Row.Level, Cap, MaxNeed), Cap >= 5.0 * MaxNeed);
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FOverseasRuleOrderStartTest, "CGR.Overseas.Rule.OrderStartBudgetAndSpeed",
	EAutomationTestFlags::ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FOverseasRuleOrderStartTest::RunTest(const FString& Parameters)
{
	namespace ORT = OverseasRuleTests;
	if (!ORT::ShouldRun(*this)) return true;
	ORT::FRuleFixture Fixture;
	if (!TestTrue(TEXT("Rule fixture has the overseas managers"), Fixture.IsReady())) return false;
	UProductionOrderManager* Orders = Fixture.Instance->GetSubsystem<UProductionOrderManager>();
	UTableManagerSubsystem* Tables = Fixture.Instance->GetSubsystem<UTableManagerSubsystem>();
	if (!TestTrue(TEXT("Order and table managers are available"), Orders && Tables)) return false;

	bool bRecipeFound = false;
	const FProductRecipeTable Recipe = Tables->GetProductRecipe(ORT::kRuleIndustry, ORT::kRuleProductIndex, bRecipeFound);
	if (!TestTrue(TEXT("Fixture has a timed raw-material recipe"), bRecipeFound && Recipe.ProductionTimeSec > 0.0f)) return false;
	TArray<TPair<EResourceType, int32>> Materials;
	Recipe.CollectMaterials(Materials);
	if (!TestTrue(TEXT("Fixture recipe needs raw materials"), !Materials.IsEmpty())) return false;
	for (const auto& Material : Materials)
	{
		Fixture.Resources->StoreResource(Material.Key,
			static_cast<int64>(Material.Value) * 2 - Fixture.Resources->GetResourceAmount(Material.Key), false);
	}
	Fixture.Resources->StoreResource(EResourceType::Money, 1'000'000, false);
	if (!TestTrue(TEXT("Production speed upgrade succeeds"),
		Fixture.Factory->UpgradeLevelUp(ORT::kRuleFactoryCountry, EWorldFactoryUpgradeType::Automation))) return false;
	const int32 OrderId = Orders->CreateTestOrder(ORT::kRuleIndustry, ORT::kRuleProductIndex, TEXT("Rule"), 10);
	FText Failure;
	TestTrue(TEXT("A quantity exceeding available materials cannot start"),
		OverseasActions::StartLineFromOrder(Fixture.Instance, ORT::kRuleFactoryCountry, OrderId, 3, Failure) <= 0);
	TestEqual(TEXT("Rejected start creates no line"), Fixture.Factory->GetActiveLineCount(ORT::kRuleFactoryCountry), 0);
	TestEqual(TEXT("Rejected start consumes no order quantity"), Orders->GetOrderByID(OrderId)->RemainingQuantity, 10);
	for (const auto& Material : Materials)
	{
		TestEqual(TEXT("Rejected start consumes no material"), Fixture.Resources->GetResourceAmount(Material.Key),
			static_cast<int64>(Material.Value) * 2);
	}

	const int32 LineId = OverseasActions::StartLineFromOrder(Fixture.Instance, ORT::kRuleFactoryCountry, OrderId, 2, Failure);
	FWorldFactoryLineState Started;
	if (!TestTrue(TEXT("Affordable quantity starts"), LineId > 0 &&
		Fixture.Factory->GetLineState(ORT::kRuleFactoryCountry, LineId, Started))) return false;
	const float Speed = Fixture.Factory->GetSpeedMultiplier(ORT::kRuleFactoryCountry);
	TestTrue(TEXT("The upgrade actually changes the base speed"), Speed > 1.0f);
	TestTrue(TEXT("Actual duration matches recipe duration with the upgrade applied once"),
		FMath::IsNearlyEqual(2.0f / Started.RatePerSecond, 2.0f * Recipe.ProductionTimeSec / Speed, 0.0001f));
	TestEqual(TEXT("Only the selected quantity is consumed"), Orders->GetOrderByID(OrderId)->RemainingQuantity, 8);
	for (const auto& Material : Materials)
	{
		TestEqual(TEXT("Selected quantity consumes its recipe materials"), Fixture.Resources->GetResourceAmount(Material.Key), int64(0));
	}
	const FIntPoint ProductKey(static_cast<int32>(ORT::kRuleIndustry), ORT::kRuleProductIndex);
	const int64 StockBeforeClaim = Fixture.WorldMap->GetProductAmount(ProductKey);
	if (!TestTrue(TEXT("Paid batch completes"), Fixture.Factory->InstantFinishLine(ORT::kRuleFactoryCountry, LineId))) return false;
	if (!TestTrue(TEXT("Paid batch can be claimed"), Fixture.Factory->ClaimLine(ORT::kRuleFactoryCountry, LineId))) return false;
	TestEqual(TEXT("Paid batch adds only its selected quantity"), Fixture.WorldMap->GetProductAmount(ProductKey) - StockBeforeClaim, int64(2));
	TestFalse(TEXT("Consumed order batch cannot be claimed twice"), Fixture.Factory->ClaimLine(ORT::kRuleFactoryCountry, LineId));
	TestEqual(TEXT("Claim does not consume another order quantity"), Orders->GetOrderByID(OrderId)->RemainingQuantity, 8);
	for (const auto& Material : Materials)
	{
		TestEqual(TEXT("Claim does not consume another batch of materials"), Fixture.Resources->GetResourceAmount(Material.Key), int64(0));
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FOverseasMapMineStockTrayEntriesTest, "CGR.Overseas.Map.MineStockTrayEntries",
	EAutomationTestFlags::ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FOverseasMapMineStockTrayEntriesTest::RunTest(const FString& Parameters)
{
	namespace ORT = OverseasRuleTests;
	if (!ORT::ShouldRun(*this)) return true;
	ORT::FRuleFixture Fixture;
	if (!TestTrue(TEXT("Rule fixture has the overseas managers"), Fixture.IsReady())) return false;
	TestEqual(TEXT("No lines = empty tray"), MineStockTray::BuildEntries(Fixture.Instance).Num(), 0);

	// 호주 철광석(현재 한도까지 가득) + 사우디 석유(막 시작)
	if (!ORT::StartAgedMineLine(*this, Fixture, FTimespan::FromHours(10))) return false;
	Fixture.Mine->EnsureCountryLines(ECountryType::Saudi);
	const int64 OilStock = Fixture.Resources->GetResourceAmount(EResourceType::Oil);
	if (OilStock > 0) Fixture.Resources->SpendResource(EResourceType::Oil, OilStock, false);
	if (!TestTrue(TEXT("Saudi oil line is created"), Fixture.Mine->CreateMineLine(ECountryType::Saudi, EResourceType::Oil))) return false;

	const TArray<FMineStockTrayEntry> Entries = MineStockTray::BuildEntries(Fixture.Instance);
	if (!TestEqual(TEXT("Only resources with a line"), Entries.Num(), 2)) return false;
	const FMineStockTrayEntry* Iron = Entries.FindByPredicate([](const FMineStockTrayEntry& E) { return E.Resource == EResourceType::IronOre; });
	const FMineStockTrayEntry* Oil = Entries.FindByPredicate([](const FMineStockTrayEntry& E) { return E.Resource == EResourceType::Oil; });
	TestFalse(TEXT("Gold without a line has no slot"),
		Entries.ContainsByPredicate([](const FMineStockTrayEntry& E) { return E.Resource == EResourceType::Gold; }));
	if (!TestTrue(TEXT("Both mined resources are listed"), Iron && Oil)) return false;
	TestTrue(TEXT("Aged iron line shows full"), Iron->bFull && Iron->Stock == Fixture.Mine->GetMaxStorage(ORT::kRuleMineCountry) && Iron->Cap == Iron->Stock);
	TestEqual(TEXT("Iron slot opens Australia"), Iron->Country, ORT::kRuleMineCountry);
	TestFalse(TEXT("Fresh oil line is not full"), Oil->bFull);
	TestEqual(TEXT("Oil slot opens Saudi"), Oil->Country, ECountryType::Saudi);
	TestTrue(TEXT("Oil slot carries the intake rate"), Oil->RatePerMinute > 0.0f);
	TestTrue(TEXT("Order follows the resource enum"),
		static_cast<uint8>(Entries[0].Resource) < static_cast<uint8>(Entries[1].Resource));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FOverseasSpecMineFillFromWarehouseTest, "CGR.Overseas.Spec.MineFillFromWarehouse",
	EAutomationTestFlags::ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FOverseasSpecMineFillFromWarehouseTest::RunTest(const FString& Parameters)
{
	namespace ORT = OverseasRuleTests;
	if (!ORT::ShouldRun(*this)) return true;
	ORT::FRuleFixture Fixture;
	if (!TestTrue(TEXT("Rule fixture has the overseas managers"), Fixture.IsReady())) return false;
	if (!ORT::StartAgedMineLine(*this, Fixture, FTimespan::Zero())) return false;
	const int64 Cap = Fixture.Mine->GetMaxStorage(ORT::kRuleMineCountry);
	const int64 HalfCap = Cap / 2;
	Fixture.Resources->StoreResource(ORT::kRuleMineResource, HalfCap, /*bShouldSave=*/false);

	FDioramaSpecInputs Inputs;
	if (!TestTrue(TEXT("Diorama inputs gather for the mine country"),
		OverseasDiorama::GatherInputs(Fixture.Instance, ORT::kRuleMineCountry, Inputs))) return false;
	if (!TestEqual(TEXT("One mine unit"), Inputs.MineActiveLines.Num(), 1)) return false;
	TestTrue(TEXT("Store fill follows warehouse stock over the cap"), FMath::IsNearlyEqual(Inputs.MineActiveLines[0].Fill01, static_cast<float>(HalfCap) / Cap, 0.02f));
	TestEqual(TEXT("Half-full warehouse keeps mining"), Inputs.MineActiveLines[0].State, EDioramaSlotState::Running);

	Fixture.Resources->StoreResource(ORT::kRuleMineResource, Cap - HalfCap, /*bShouldSave=*/false);
	OverseasDiorama::GatherInputs(Fixture.Instance, ORT::kRuleMineCountry, Inputs);
	TestEqual(TEXT("Full warehouse shows the completed store"), Inputs.MineActiveLines[0].State, EDioramaSlotState::Completed);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FOverseasRuleMineIntakeSettlesBeforeSpendTest, "CGR.Overseas.Rule.MineIntakeSettlesBeforeSpend",
	EAutomationTestFlags::ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FOverseasRuleMineIntakeSettlesBeforeSpendTest::RunTest(const FString& Parameters)
{
	namespace ORT = OverseasRuleTests;
	if (!ORT::ShouldRun(*this)) return true;
	ORT::FRuleFixture Fixture;
	if (!TestTrue(TEXT("Rule fixture has the overseas managers"), Fixture.IsReady())) return false;
	UProductionOrderManager* Orders = Fixture.Instance->GetSubsystem<UProductionOrderManager>();
	UTableManagerSubsystem* Tables = Fixture.Instance->GetSubsystem<UTableManagerSubsystem>();
	if (!TestTrue(TEXT("Order and table managers are available"), Orders && Tables)) return false;

	bool bRecipeFound = false;
	const FProductRecipeTable Recipe = Tables->GetProductRecipe(ORT::kRuleIndustry, ORT::kRuleProductIndex, bRecipeFound);
	TArray<TPair<EResourceType, int32>> Materials;
	Recipe.CollectMaterials(Materials);
	if (!TestTrue(TEXT("Fixture recipe needs raw materials"), bRecipeFound && !Materials.IsEmpty())) return false;
	const EResourceType Mined = Materials[0].Key;
	const int64 Need = Materials[0].Value;
	ECountryType MineCountry = ECountryType::None;
	for (const FCountryInfoTable& Row : Tables->GetAllCountryInfos())
	{
		if (Row.bSupportsMine && Row.MinableResources.Contains(Mined)) { MineCountry = Row.CountryType; break; }
	}
	if (!TestTrue(TEXT("Some country mines the first recipe material"), MineCountry != ECountryType::None)) return false;

	Fixture.Resources->StoreResource(EResourceType::Money, 1'000'000'000'000LL, false);
	Fixture.Mine->EnsureCountryLines(MineCountry);
	if (!TestTrue(TEXT("Mine line for the material is created"), Fixture.Mine->CreateMineLine(MineCountry, Mined))) return false;
	if (!TestTrue(TEXT("One product's material fits under the mine cap"),
		Need <= Fixture.Mine->GetEffectiveMaxStorage(MineCountry, Mined))) return false;

	// 첫 재료만 D개 모자라게 두고, 아직 창고로 옮기지 않은 채광분이 정확히 D개가 되게 시계를 민다.
	const int64 Deficit = FMath::Min<int64>(5, Need);
	for (const auto& Material : Materials)
	{
		const int64 Target = Material.Value - (Material.Key == Mined ? Deficit : 0);
		Fixture.Resources->StoreResource(Material.Key, Target - Fixture.Resources->GetResourceAmount(Material.Key), false);
	}
	const double Rate = static_cast<double>(Fixture.Mine->GetEffectiveRatePerMinute(MineCountry, Mined)) / 60.0;
	TMap<ECountryType, FCountryMineData> Saved;
	Fixture.Mine->SerializeForSave(Saved);
	FCountryMineData* CountryData = Saved.Find(MineCountry);
	if (!TestTrue(TEXT("Mine line can be aged"), CountryData && CountryData->ActiveLines.Num() == 1 && Rate > 0.0)) return false;
	CountryData->ActiveLines[0].StartWallUtc = FDateTime::UtcNow() - FTimespan::FromSeconds((static_cast<double>(Deficit) + 0.5) / Rate);
	Fixture.Mine->LoadFromSave(Saved);
	FMineIntakeState Shown;
	if (!TestTrue(TEXT("Shown stock already covers one product"),
		Fixture.Mine->GetIntakeState(MineCountry, Mined, Shown) && Shown.Stock >= Need)) return false;
	TestTrue(TEXT("Raw warehouse alone is short before settling"), Fixture.Resources->GetResourceAmount(Mined) < Need);

	const int32 OrderId = Orders->CreateTestOrder(ORT::kRuleIndustry, ORT::kRuleProductIndex, TEXT("Rule"), 10);
	FText Failure;
	const int32 LineId = OverseasActions::StartLineFromOrder(Fixture.Instance, ORT::kRuleFactoryCountry, OrderId, 1, Failure);
	TestTrue(TEXT("Start counts unsettled mining as the screen showed"), LineId > 0);
	TestEqual(TEXT("Start spends exactly one product of the mined material"),
		Fixture.Resources->GetResourceAmount(Mined), Shown.Stock - Need);
	return true;
}


// 채광 입고는 초마다 오지만 미션 신호(=저장 요청)는 첫 입고 즉시, 그 뒤엔 간격마다 모아서 한 번
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FOverseasRuleMineIntakeSignalThrottledTest, "CGR.Overseas.Rule.MineIntakeSignalThrottled",
	EAutomationTestFlags::ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FOverseasRuleMineIntakeSignalThrottledTest::RunTest(const FString& Parameters)
{
	MineIntakeSignal::FThrottle Throttle;
	TestEqual(TEXT("First intake is sent at once (first-ore goals react)"), Throttle.Add(2, 100.0, 30.0), int64(2));
	TestEqual(TEXT("Intake inside the interval is held"), Throttle.Add(3, 101.0, 30.0), int64(0));
	TestEqual(TEXT("Still held just before the interval"), Throttle.Add(4, 129.0, 30.0), int64(0));
	TestEqual(TEXT("At the interval everything held is sent together"), Throttle.Add(1, 130.0, 30.0), int64(8));
	TestEqual(TEXT("Held again after a send"), Throttle.Add(5, 131.0, 30.0), int64(0));
	TestEqual(TEXT("Trailing flush sends what is left when intake stops"), Throttle.Flush(140.0), int64(5));
	TestEqual(TEXT("Empty flush sends nothing"), Throttle.Flush(141.0), int64(0));
	TestEqual(TEXT("Interval restarts from the trailing flush"), Throttle.Add(1, 165.0, 30.0), int64(0));
	TestEqual(TEXT("Sent once the restarted interval passes"), Throttle.Add(1, 170.0, 30.0), int64(2));
	TestEqual(TEXT("Zero or negative intake adds nothing"), Throttle.Add(-3, 300.0, 30.0), int64(0));
	return true;
}

#endif
