#if WITH_DEV_AUTOMATION_TESTS

#include "Misc/AutomationTest.h"
#include "Core/CGGameInstance.h"
#include "Engine/Engine.h"
#include "Engine/GameInstance.h"
#include "Engine/World.h"
#include "Manager/SaveLoadManager.h"
#include "Manager/TableManagerSubsystem.h"
#include "Manager/WorldFactoryManager.h"
#include "Misc/Paths.h"
#include "Utils/OverseasHoldBoostRules.h"

namespace FactorySpecializationTests
{
	struct FFixture
	{
		UGameInstance* Instance = nullptr;
		UWorld* TestWorld = nullptr;
		UWorldFactoryManager* Factory = nullptr;
		UTableManagerSubsystem* Tables = nullptr;

		FFixture()
		{
			if (!GEngine) return;
			Instance = NewObject<UGameInstance>(GEngine);
			Instance->InitializeStandalone();
			TestWorld = Instance->GetWorld();
			if (USaveLoadManager* Saves = Instance->GetSubsystem<USaveLoadManager>()) Saves->SuppressSaving();
			Factory = Instance->GetSubsystem<UWorldFactoryManager>();
			Tables = Instance->GetSubsystem<UTableManagerSubsystem>();
			if (Factory) Factory->LoadFromSave({});
		}

		~FFixture()
		{
			if (Instance) Instance->Shutdown();
			if (TestWorld)
			{
				TestWorld->SetGameInstance(nullptr);
				if (GEngine) GEngine->DestroyWorldContext(TestWorld);
				TestWorld->DestroyWorld(false);
			}
		}
	};

	bool CanRun(FAutomationTestBase& Test)
	{
		return Test.TestTrue(TEXT("Use isolated -saveddirsuffix=OverseasDiorama"),
			FPaths::ProjectSavedDir().Contains(TEXT("Saved_OverseasDiorama")))
			&& Test.TestNull(TEXT("No live player instance"), UCGGameInstance::GetInstance());
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FFactorySpecializationProductionTest,
	"CGR.Overseas.Specialization.ProductionLifecycle",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FFactorySpecializationProductionTest::RunTest(const FString&)
{
	using namespace FactorySpecializationTests;
	if (!CanRun(*this)) return false;
	FFixture Fixture;
	if (!TestNotNull(TEXT("Factory"), Fixture.Factory) || !TestNotNull(TEXT("Tables"), Fixture.Tables)) return false;

	struct FCase { ECountryType Specialty; ECountryType Other; ECompanyType Industry; int32 Product; };
	const FCase Cases[] = {
		{ ECountryType::Korea, ECountryType::Japan, ECompanyType::Electronics, 43 },
		{ ECountryType::China, ECountryType::Korea, ECompanyType::Electronics, 1 },
		{ ECountryType::Japan, ECountryType::Korea, ECompanyType::Electronics, 87 },
		{ ECountryType::Germany, ECountryType::China, ECompanyType::Automobile, 1 }
	};
	for (const FCase& Case : Cases)
	{
		Fixture.Factory->LoadFromSave({});
		const int32 PreferredId = Fixture.Factory->StartProduction(Case.Specialty, Case.Industry, Case.Product,
			FText::GetEmpty(), {}, 0.25f, 1000);
		const int32 OtherId = Fixture.Factory->StartProduction(Case.Other, Case.Industry, Case.Product,
			FText::GetEmpty(), {}, 0.25f, 1000);
		FWorldFactoryLineState Preferred, Other;
		if (!TestTrue(TEXT("Specialty production starts"), Fixture.Factory->GetLineState(Case.Specialty, PreferredId, Preferred))
			|| !TestTrue(TEXT("Ordinary factory can still produce"), Fixture.Factory->GetLineState(Case.Other, OtherId, Other))) return false;
		TestTrue(TEXT("Same product is faster in its specialty country"), Preferred.RatePerSecond > Other.RatePerSecond);
		TestEqual(TEXT("Ordinary country keeps base rate"), Other.RatePerSecond, 0.25f);
		const float OriginalRate = Preferred.RatePerSecond;
		TestEqual(TEXT("Specialty does not change quantity"), Preferred.TargetQty, Other.TargetQty);

		TestTrue(TEXT("Automation can upgrade"), Fixture.Factory->UpgradeLevelUp(Case.Specialty, EWorldFactoryUpgradeType::Automation));
		Fixture.Factory->GetLineState(Case.Specialty, PreferredId, Preferred);
		const float UpgradedRate = OriginalRate * Fixture.Factory->GetSpeedMultiplier(Case.Specialty);
		TestTrue(TEXT("Automation preserves specialty exactly once"), FMath::IsNearlyEqual(Preferred.RatePerSecond, UpgradedRate));
		TestTrue(TEXT("Hold begins"), Fixture.Factory->SetHoldBoostActive(Case.Specialty, true));
		Fixture.Factory->GetLineState(Case.Specialty, PreferredId, Preferred);
		TestTrue(TEXT("Hold composes with specialty and automation"), FMath::IsNearlyEqual(Preferred.RatePerSecond,
			UpgradedRate * Fixture.Factory->GetHoldBoostMultiplier(Case.Specialty)));

		TMap<ECountryType, FCountryFactoryData> Saved;
		Fixture.Factory->SerializeForSave(Saved);
		Fixture.Factory->LoadFromSave(Saved);
		Fixture.Factory->GetLineState(Case.Specialty, PreferredId, Preferred);
		TestTrue(TEXT("Save restore keeps live hold and retains specialty once"), FMath::IsNearlyEqual(Preferred.RatePerSecond,
			UpgradedRate * OverseasHoldBoost::Multiplier));
		Fixture.Factory->SerializeForSave(Saved);
		Fixture.Factory->LoadFromSave(Saved);
		Fixture.Factory->GetLineState(Case.Specialty, PreferredId, Preferred);
		TestTrue(TEXT("Repeated restore does not compound specialty or hold"), FMath::IsNearlyEqual(Preferred.RatePerSecond,
			UpgradedRate * OverseasHoldBoost::Multiplier));
		Fixture.Factory->ClearHoldBoost();
		Fixture.Factory->SerializeForSave(Saved);
		Fixture.Factory->LoadFromSave(Saved);
		Fixture.Factory->GetLineState(Case.Specialty, PreferredId, Preferred);
		TestTrue(TEXT("Restore after release keeps base specialty speed"), FMath::IsNearlyEqual(Preferred.RatePerSecond, UpgradedRate));
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FFactorySpecializationDataTest,
	"CGR.Overseas.Specialization.DataContract",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FFactorySpecializationDataTest::RunTest(const FString&)
{
	using namespace FactorySpecializationTests;
	if (!CanRun(*this)) return false;
	FFixture Fixture;
	if (!TestNotNull(TEXT("Factory"), Fixture.Factory) || !TestNotNull(TEXT("Tables"), Fixture.Tables)) return false;
	TMap<ECountryType, int32> SpecialtyCounts;
	for (const ECompanyType Industry : { ECompanyType::Electronics, ECompanyType::Automobile })
	{
		const TArray<FProjectData> Products = Fixture.Tables->GetProjectsByCompanyType(Industry);
		TestTrue(TEXT("Launched manufacturing industry has products"), !Products.IsEmpty());
		for (const FProjectData& Product : Products)
		{
			bool bRecipeFound = false;
			const FProductRecipeTable Recipe = Fixture.Tables->GetProductRecipe(Industry, Product.ProjectIndex, bRecipeFound);
			const FString Context = FString::Printf(TEXT("%s %d"), *UEnum::GetValueAsString(Industry), Product.ProjectIndex);
			if (!TestTrue(Context + TEXT(" has a specialty"), bRecipeFound && Recipe.FactorySpecialtyCountry != ECountryType::None)) continue;
			bool bCountryFound = false;
			const FCountryInfoTable Country = Fixture.Tables->GetCountryInfo(Recipe.FactorySpecialtyCountry, bCountryFound);
			TestTrue(Context + TEXT(" refers to a factory supporting its industry"), bCountryFound && Country.bSupportsFactory
				&& Country.SupportedIndustries.Contains(Industry));
			TestTrue(Context + TEXT(" has finite positive specialization"), FMath::IsFinite(Country.FactorySpecialtySpeedMultiplier)
				&& Country.FactorySpecialtySpeedMultiplier > 1.0f);
			TestTrue(Context + TEXT(" exposes matching production and preview multiplier"), FMath::IsNearlyEqual(
				Fixture.Factory->GetProductSpeedMultiplier(Country.CountryType, Industry, Product.ProjectIndex),
				Fixture.Factory->GetSpeedMultiplier(Country.CountryType) * Country.FactorySpecialtySpeedMultiplier));
			++SpecialtyCounts.FindOrAdd(Country.CountryType);
		}
	}
	for (const FCountryInfoTable& Country : Fixture.Tables->GetAllCountryInfos())
	{
		if (!Country.bSupportsFactory) continue;
		TestTrue(Country.DisplayName.ToString() + TEXT(" has a named specialty and products"),
			!Country.SpecialtyName.IsEmpty() && SpecialtyCounts.FindRef(Country.CountryType) > 0);
	}
	TestEqual(TEXT("Unspecified product has no invented specialty"),
		Fixture.Factory->GetSpecialtySpeedMultiplier(ECountryType::Korea, ECompanyType::None, 0), 1.0f);
	return true;
}

#endif
