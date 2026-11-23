#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Core/CGGameInstance.h"
#include "Engine/Engine.h"
#include "Engine/GameInstance.h"
#include "Engine/World.h"
#include "HAL/PlatformProcess.h"
#include "Manager/CloudEconomySubsystem.h"
#include "Manager/MineManager.h"
#include "Manager/ResourceItemManager.h"
#include "Manager/SaveLoadManager.h"
#include "Manager/WorldFactoryManager.h"
#include "Misc/Paths.h"
#include "Utils/OverseasHoldBoostRules.h"

namespace OverseasHoldBoostProductionTests
{
	bool ShouldRun(FAutomationTestBase& Test)
	{
		if (!FPaths::ProjectSavedDir().Contains(TEXT("Saved_OverseasDiorama")))
		{
			Test.AddWarning(TEXT("Skipped: use -saveddirsuffix=OverseasDiorama to isolate fixture saves"));
			return false;
		}
		return Test.TestNull(TEXT("No playable game instance is active"), UCGGameInstance::GetInstance());
	}

	struct FFixture
	{
		UGameInstance* Instance = nullptr;
		UWorld* TestWorld = nullptr;
		UMineManager* Mine = nullptr;
		UWorldFactoryManager* Factory = nullptr;
		UResourceItemManager* Resources = nullptr;

		FFixture()
		{
			if (!GEngine) return;
			Instance = NewObject<UGameInstance>(GEngine);
			Instance->InitializeStandalone();
			TestWorld = Instance->GetWorld();
			if (USaveLoadManager* Save = Instance->GetSubsystem<USaveLoadManager>()) { Save->SuppressSaving(); }
			Mine = Instance->GetSubsystem<UMineManager>();
			Factory = Instance->GetSubsystem<UWorldFactoryManager>();
			Resources = Instance->GetSubsystem<UResourceItemManager>();
			if (Mine) Mine->LoadFromSave(TMap<ECountryType, FCountryMineData>());
			if (Factory) Factory->LoadFromSave(TMap<ECountryType, FCountryFactoryData>());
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

	double MineProgress(UMineManager* Mine, ECountryType Country, EResourceType Resource)
	{
		FMineLineState Line;
		FMineIntakeState Intake;
		if (!Mine->GetLineState(Country, Resource, Line) || !Mine->GetIntakeState(Country, Resource, Intake)) return -1.0;
		return static_cast<double>(Intake.Stock) + Line.PendingFraction;
	}

	FWorldFactoryLineState FactoryState(UWorldFactoryManager* Factory, ECountryType Country, int32 LineId)
	{
		FWorldFactoryLineState State;
		Factory->GetLineState(Country, LineId, State);
		return State;
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FOverseasHoldBoostMineProductionTest,
	"CGR.Overseas.HoldBoost.MineProduction",
	EAutomationTestFlags::ApplicationContextMask | EAutomationTestFlags::ProductFilter)
bool FOverseasHoldBoostMineProductionTest::RunTest(const FString& Parameters)
{
	using namespace OverseasHoldBoostProductionTests;
	if (!ShouldRun(*this)) return true;
	FFixture Fixture;
	if (!TestTrue(TEXT("mine fixture ready"), Fixture.Mine && Fixture.Resources)) return false;
	constexpr ECountryType Australia = ECountryType::Australia;
	constexpr EResourceType Iron = EResourceType::IronOre;
	FCountryMineData CountryData;
	FMineLineState Line;
	Line.Resource = Iron;
	Line.BaseRatePerSecond = 5.0f;
	Line.StartWallUtc = FDateTime::UtcNow() - FTimespan::FromSeconds(0.1);
	CountryData.ActiveLines.Add(Line);
	TMap<ECountryType, FCountryMineData> Saved;
	Saved.Add(Australia, CountryData);
	Fixture.Mine->LoadFromSave(Saved);
	const double Before = MineProgress(Fixture.Mine, Australia, Iron);
	if (!TestTrue(TEXT("seeded mine has fractional work"), Before > 0.2 && Before < 1.0)) return false;
	TestFalse(TEXT("none cannot start hold"), Fixture.Mine->SetHoldBoostActive(ECountryType::None, true));
	TestTrue(TEXT("valid country without mine lines accepts paired hold"), Fixture.Mine->SetHoldBoostActive(ECountryType::Canada, true));
	TestEqual(TEXT("empty mine country tracks hold"), Fixture.Mine->GetHoldBoostMultiplier(ECountryType::Canada), OverseasHoldBoost::Multiplier);
	Fixture.Resources->StoreResource(EResourceType::Money, 1'000'000'000'000LL, false);
	if (TestTrue(TEXT("mine line may start while hold is active"),
		Fixture.Mine->CreateMineLine(ECountryType::Canada, EResourceType::Copper)))
	{
		FMineLineState AddedLine;
		if (TestTrue(TEXT("new mine line is readable"), Fixture.Mine->GetLineState(ECountryType::Canada, EResourceType::Copper, AddedLine)))
		{
			TestTrue(TEXT("new mine line immediately uses hold speed"),
				FMath::IsNearlyEqual(Fixture.Mine->GetEffectiveRatePerMinute(ECountryType::Canada, EResourceType::Copper),
					AddedLine.BaseRatePerSecond * Fixture.Mine->GetRateMultiplier(ECountryType::Canada) * 120.0f, 0.01f));
		}
	}
	const double BeforeHold = MineProgress(Fixture.Mine, Australia, Iron);
	const float PermanentRate = Fixture.Mine->GetRateMultiplier(Australia);
	TestTrue(TEXT("running country starts hold"), Fixture.Mine->SetHoldBoostActive(Australia, true));
	TestEqual(TEXT("mine country replacement clears empty country"), Fixture.Mine->GetHoldBoostMultiplier(ECountryType::Canada), 1.0f);
	TestTrue(TEXT("duplicate start accepted"), Fixture.Mine->SetHoldBoostActive(Australia, true));
	TestEqual(TEXT("mine multiplier does not stack"), Fixture.Mine->GetHoldBoostMultiplier(Australia), OverseasHoldBoost::Multiplier);
	TestEqual(TEXT("other country stays at base rate"), Fixture.Mine->GetHoldBoostMultiplier(ECountryType::Canada), 1.0f);
	TestTrue(TEXT("start does not double prior work"), FMath::Abs(MineProgress(Fixture.Mine, Australia, Iron) - BeforeHold) < 0.1);
	TestTrue(TEXT("permanent rate getter stays unchanged"), FMath::IsNearlyEqual(PermanentRate, Fixture.Mine->GetRateMultiplier(Australia)));
	TestTrue(TEXT("displayed mine rate includes hold"),
		FMath::IsNearlyEqual(Fixture.Mine->GetEffectiveRatePerMinute(Australia, Iron), 5.0f * PermanentRate * 120.0f, 0.01f));

	FPlatformProcess::Sleep(0.15f);
	const double During = MineProgress(Fixture.Mine, Australia, Iron);
	TestTrue(TEXT("hold accrues more work than base speed"), During - BeforeHold > 1.1);
	Fixture.Mine->SetHoldBoostActive(Australia, false);
	TestEqual(TEXT("release returns to base"), Fixture.Mine->GetHoldBoostMultiplier(Australia), 1.0f);
	TestTrue(TEXT("release preserves integer and fractional mine work"),
		FMath::Abs(MineProgress(Fixture.Mine, Australia, Iron) - During) < 0.1);
	Fixture.Mine->SetHoldBoostActive(Australia, false);
	TestEqual(TEXT("duplicate release remains base"), Fixture.Mine->GetHoldBoostMultiplier(Australia), 1.0f);

	TestTrue(TEXT("mine hold restarts"), Fixture.Mine->SetHoldBoostActive(Australia, true));
	const double BeforeUpgrade = MineProgress(Fixture.Mine, Australia, Iron);
	if (TestTrue(TEXT("mining rate upgrade succeeds while held"), Fixture.Mine->UpgradeLevelUp(Australia, EMineUpgradeType::MiningRate)))
	{
		TestTrue(TEXT("held upgrade keeps mined integer and fractional work"),
			FMath::Abs(MineProgress(Fixture.Mine, Australia, Iron) - BeforeUpgrade) < 0.05);
		TestEqual(TEXT("held upgrade keeps hold active"), Fixture.Mine->GetHoldBoostMultiplier(Australia), OverseasHoldBoost::Multiplier);
	}
	const double BeforeSave = MineProgress(Fixture.Mine, Australia, Iron);
	TMap<ECountryType, FCountryMineData> Snapshot;
	Fixture.Mine->SerializeForSave(Snapshot);
	TestEqual(TEXT("saving keeps live hold active"), Fixture.Mine->GetHoldBoostMultiplier(Australia), OverseasHoldBoost::Multiplier);
	Fixture.Mine->LoadFromSave(Snapshot);
	TestEqual(TEXT("reloading a snapshot keeps the live mine hold"), Fixture.Mine->GetHoldBoostMultiplier(Australia), OverseasHoldBoost::Multiplier);
	const double AfterReload = MineProgress(Fixture.Mine, Australia, Iron);
	TestTrue(TEXT("mine snapshot retains accrued progress"), FMath::Abs(AfterReload - BeforeSave) < 0.2);
	const FDateTime ReloadStart = FDateTime::UtcNow();
	FPlatformProcess::Sleep(0.15f);
	const double ReloadElapsed = (FDateTime::UtcNow() - ReloadStart).GetTotalSeconds();
	const double BaseGain = 5.0 * Fixture.Mine->GetRateMultiplier(Australia) * ReloadElapsed;
	TestTrue(TEXT("reloaded held mine keeps accruing at hold speed"),
		MineProgress(Fixture.Mine, Australia, Iron) - AfterReload > BaseGain * 1.5);
	const double BeforeReleaseAfterReload = MineProgress(Fixture.Mine, Australia, Iron);
	Fixture.Mine->ClearHoldBoost();
	TestEqual(TEXT("release after reload returns to base"), Fixture.Mine->GetHoldBoostMultiplier(Australia), 1.0f);
	TestTrue(TEXT("release after reload preserves mine work"),
		FMath::Abs(MineProgress(Fixture.Mine, Australia, Iron) - BeforeReleaseAfterReload) < 0.1);
	TMap<ECountryType, FCountryMineData> UnheldSnapshot;
	Fixture.Mine->SerializeForSave(UnheldSnapshot);
	Fixture.Mine->LoadFromSave(UnheldSnapshot);
	TestEqual(TEXT("reloading without a live hold stays at base"), Fixture.Mine->GetHoldBoostMultiplier(Australia), 1.0f);
	if (UCloudEconomySubsystem* Cloud = Fixture.Instance->GetSubsystem<UCloudEconomySubsystem>())
	{
		const FName PendingKey(*FString::Printf(TEXT("mine.instantFinish.%d.%d"), static_cast<int32>(Australia), static_cast<int32>(Iron)));
		if (TestTrue(TEXT("mine pending action can be seeded"), Cloud->BeginPendingAction(PendingKey)))
		{
			TestFalse(TEXT("pending mine payment blocks hold start"), Fixture.Mine->SetHoldBoostActive(Australia, true));
			Cloud->EndPendingAction(PendingKey);
			TestTrue(TEXT("mine hold restarts after pending clears"), Fixture.Mine->SetHoldBoostActive(Australia, true));
			if (TestTrue(TEXT("mine pending action can start during hold"), Cloud->BeginPendingAction(PendingKey)))
			{
				TestTrue(TEXT("mine hold may stop during pending payment"), Fixture.Mine->SetHoldBoostActive(Australia, false));
				Cloud->EndPendingAction(PendingKey);
			}
		}
	}
	const int64 Cap = Fixture.Mine->GetEffectiveMaxStorage(Australia, Iron);
	if (TestTrue(TEXT("mine has a positive cap"), Cap > 0))
	{
		Fixture.Resources->StoreResource(Iron, Cap, false);
		const int64 FullStock = Fixture.Resources->GetResourceAmount(Iron);
		TestTrue(TEXT("full mine accepts paired hold"), Fixture.Mine->SetHoldBoostActive(Australia, true));
		FPlatformProcess::Sleep(0.03f);
		TestEqual(TEXT("full mine takes no extra inventory while held"), Fixture.Mine->SettleIntake(Australia, Iron), int64(0));
		TestEqual(TEXT("full mine leaves inventory unchanged"), Fixture.Resources->GetResourceAmount(Iron), FullStock);
	}
	FCountryMineData FutureMine;
	FMineLineState FutureLine = Line;
	FutureLine.Resource = EResourceType::Copper;
	FutureLine.StartWallUtc = FDateTime::UtcNow() + FTimespan::FromHours(1);
	FutureMine.ActiveLines.Add(FutureLine);
	Saved.Reset();
	Saved.Add(ECountryType::Canada, FutureMine);
	Fixture.Mine->LoadFromSave(Saved);
	if (TestTrue(TEXT("future mine may hold without producing early"), Fixture.Mine->SetHoldBoostActive(ECountryType::Canada, true)))
	{
		Fixture.Mine->SerializeForSave(Snapshot);
		TestEqual(TEXT("future mine start survives save normalization"),
			Snapshot.FindChecked(ECountryType::Canada).ActiveLines[0].StartWallUtc.GetTicks(), FutureLine.StartWallUtc.GetTicks());
		Fixture.Mine->ClearHoldBoost();
		TestEqual(TEXT("future mine start survives hold release"),
			Fixture.Mine->GetMineLines(ECountryType::Canada)[0].StartWallUtc.GetTicks(), FutureLine.StartWallUtc.GetTicks());
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FOverseasHoldBoostFactoryProductionTest,
	"CGR.Overseas.HoldBoost.FactoryProduction",
	EAutomationTestFlags::ApplicationContextMask | EAutomationTestFlags::ProductFilter)
bool FOverseasHoldBoostFactoryProductionTest::RunTest(const FString& Parameters)
{
	using namespace OverseasHoldBoostProductionTests;
	if (!ShouldRun(*this)) return true;
	FFixture Fixture;
	if (!TestNotNull(TEXT("factory fixture ready"), Fixture.Factory)) return false;
	constexpr ECountryType Korea = ECountryType::Korea;
	constexpr ECountryType Japan = ECountryType::Japan;
	FCountryFactoryData CountryData;
	FWorldFactoryLineState Line;
	Line.LineId = 1;
	Line.RatePerSecond = 3.0f;
	Line.TargetQty = 100;
	Line.StartWallUtc = FDateTime::UtcNow() - FTimespan::FromSeconds(0.15);
	CountryData.ActiveLines.Add(Line);
	CountryData.NextLineId = 2;
	TMap<ECountryType, FCountryFactoryData> Saved;
	Saved.Add(Korea, CountryData);
	Saved.Add(Japan, CountryData);
	Fixture.Factory->LoadFromSave(Saved);
	TestFalse(TEXT("country without production cannot start"), Fixture.Factory->SetHoldBoostActive(ECountryType::None, true));
	TestTrue(TEXT("valid country without factory lines accepts paired hold"), Fixture.Factory->SetHoldBoostActive(ECountryType::Canada, true));
	TestEqual(TEXT("empty factory country tracks hold"), Fixture.Factory->GetHoldBoostMultiplier(ECountryType::Canada), OverseasHoldBoost::Multiplier);
	const int32 AddedWhileHeld = Fixture.Factory->StartProduction(ECountryType::Canada, ECompanyType::Game, 0,
		FText::FromString(TEXT("Hold test")), TSoftObjectPtr<UTexture2D>(), 2.0f, 100);
	if (TestTrue(TEXT("factory line may start while hold is active"), AddedWhileHeld > 0))
	{
		const FWorldFactoryLineState AddedState = FactoryState(Fixture.Factory, ECountryType::Canada, AddedWhileHeld);
		TestTrue(TEXT("new factory line immediately uses hold speed"), FMath::IsNearlyEqual(AddedState.RatePerSecond, 4.0f));
		TestTrue(TEXT("new factory line stores permanent base speed"),
			FMath::IsNearlyEqual(Fixture.Factory->GetActiveLines(ECountryType::Canada)[0].RatePerSecond, 2.0f));
	}
	const FWorldFactoryLineState Before = FactoryState(Fixture.Factory, Korea, 1);
	TestTrue(TEXT("factory hold starts"), Fixture.Factory->SetHoldBoostActive(Korea, true));
	TestEqual(TEXT("factory country replacement clears empty country"), Fixture.Factory->GetHoldBoostMultiplier(ECountryType::Canada), 1.0f);
	TestTrue(TEXT("factory duplicate start accepted"), Fixture.Factory->SetHoldBoostActive(Korea, true));
	TestEqual(TEXT("factory multiplier does not stack"), Fixture.Factory->GetHoldBoostMultiplier(Korea), OverseasHoldBoost::Multiplier);
	TestEqual(TEXT("other factory country stays base"), Fixture.Factory->GetHoldBoostMultiplier(Japan), 1.0f);
	const FWorldFactoryLineState Started = FactoryState(Fixture.Factory, Korea, 1);
	TestTrue(TEXT("factory displayed rate doubles"), FMath::IsNearlyEqual(Started.RatePerSecond, 6.0f));
	TestTrue(TEXT("factory start does not double prior work"),
		FMath::Abs(Started.LineElapsedSec * Started.RatePerSecond - Before.LineElapsedSec * Before.RatePerSecond) < 0.1);
	TestTrue(TEXT("stored factory rate remains permanent base"),
		FMath::IsNearlyEqual(Fixture.Factory->GetActiveLines(Korea)[0].RatePerSecond, 3.0f));
	FPlatformProcess::Sleep(0.15f);
	const FWorldFactoryLineState During = FactoryState(Fixture.Factory, Korea, 1);
	TestTrue(TEXT("factory hold accrues real extra work"),
		During.LineElapsedSec * During.RatePerSecond - Started.LineElapsedSec * Started.RatePerSecond > 0.6);
	Fixture.Factory->SetHoldBoostActive(Korea, false);
	const FWorldFactoryLineState Stopped = FactoryState(Fixture.Factory, Korea, 1);
	TestTrue(TEXT("factory release preserves work"),
		FMath::Abs(Stopped.LineElapsedSec * Stopped.RatePerSecond - During.LineElapsedSec * During.RatePerSecond) < 0.1);
	Fixture.Factory->SetHoldBoostActive(Korea, false);
	TestEqual(TEXT("factory duplicate release stays base"), Fixture.Factory->GetHoldBoostMultiplier(Korea), 1.0f);
	TestTrue(TEXT("factory country replacement starts"), Fixture.Factory->SetHoldBoostActive(Korea, true));
	TestTrue(TEXT("second factory country starts"), Fixture.Factory->SetHoldBoostActive(Japan, true));
	TestEqual(TEXT("replaced country returns to base"), Fixture.Factory->GetHoldBoostMultiplier(Korea), 1.0f);
	TestEqual(TEXT("new country is boosted"), Fixture.Factory->GetHoldBoostMultiplier(Japan), OverseasHoldBoost::Multiplier);
	Fixture.Factory->ClearHoldBoost();
	TestTrue(TEXT("factory hold restarts for snapshot"), Fixture.Factory->SetHoldBoostActive(Korea, true));
	const FWorldFactoryLineState BeforeUpgrade = FactoryState(Fixture.Factory, Korea, 1);
	if (TestTrue(TEXT("factory automation upgrade succeeds while held"), Fixture.Factory->UpgradeLevelUp(Korea, EWorldFactoryUpgradeType::Automation)))
	{
		const FWorldFactoryLineState AfterUpgrade = FactoryState(Fixture.Factory, Korea, 1);
		TestTrue(TEXT("held automation keeps fractional work"),
			FMath::Abs(AfterUpgrade.LineElapsedSec * AfterUpgrade.RatePerSecond
				- BeforeUpgrade.LineElapsedSec * BeforeUpgrade.RatePerSecond) < 0.05);
		TestEqual(TEXT("held automation keeps hold active"), Fixture.Factory->GetHoldBoostMultiplier(Korea), OverseasHoldBoost::Multiplier);
	}
	const FWorldFactoryLineState BeforeSave = FactoryState(Fixture.Factory, Korea, 1);
	TMap<ECountryType, FCountryFactoryData> Snapshot;
	Fixture.Factory->SerializeForSave(Snapshot);
	TestEqual(TEXT("saving keeps live factory hold"), Fixture.Factory->GetHoldBoostMultiplier(Korea), OverseasHoldBoost::Multiplier);
	const FDateTime LiveStart = Fixture.Factory->GetActiveLines(Korea)[0].StartWallUtc;
	TestTrue(TEXT("snapshot base timestamp is older than live hold timestamp"),
		Snapshot.FindChecked(Korea).ActiveLines[0].StartWallUtc < LiveStart);
	Fixture.Factory->LoadFromSave(Snapshot);
	TestEqual(TEXT("reloading a snapshot keeps the live factory hold"), Fixture.Factory->GetHoldBoostMultiplier(Korea), OverseasHoldBoost::Multiplier);
	const FWorldFactoryLineState Loaded = FactoryState(Fixture.Factory, Korea, 1);
	TestTrue(TEXT("reloaded factory line reports hold speed"),
		FMath::IsNearlyEqual(Loaded.RatePerSecond, BeforeSave.RatePerSecond));
	TestTrue(TEXT("factory snapshot retains work"),
		FMath::Abs(Loaded.LineElapsedSec * Loaded.RatePerSecond - BeforeSave.LineElapsedSec * BeforeSave.RatePerSecond) < 0.2);
	const FDateTime FactoryReloadStart = FDateTime::UtcNow();
	FPlatformProcess::Sleep(0.15f);
	const double FactoryReloadElapsed = (FDateTime::UtcNow() - FactoryReloadStart).GetTotalSeconds();
	const double FactoryBaseGain = static_cast<double>(Fixture.Factory->GetActiveLines(Korea)[0].RatePerSecond) * FactoryReloadElapsed;
	const FWorldFactoryLineState ReloadDuring = FactoryState(Fixture.Factory, Korea, 1);
	TestTrue(TEXT("reloaded held factory keeps accruing at hold speed"),
		ReloadDuring.LineElapsedSec * ReloadDuring.RatePerSecond - Loaded.LineElapsedSec * Loaded.RatePerSecond > FactoryBaseGain * 1.5);
	Fixture.Factory->ClearHoldBoost();
	TestEqual(TEXT("factory release after reload returns to base"), Fixture.Factory->GetHoldBoostMultiplier(Korea), 1.0f);
	const FWorldFactoryLineState ReleasedAfterReload = FactoryState(Fixture.Factory, Korea, 1);
	TestTrue(TEXT("factory release after reload preserves work"),
		FMath::Abs(ReleasedAfterReload.LineElapsedSec * ReleasedAfterReload.RatePerSecond
			- ReloadDuring.LineElapsedSec * ReloadDuring.RatePerSecond) < 0.1);
	TMap<ECountryType, FCountryFactoryData> UnheldFactorySnapshot;
	Fixture.Factory->SerializeForSave(UnheldFactorySnapshot);
	Fixture.Factory->LoadFromSave(UnheldFactorySnapshot);
	TestEqual(TEXT("factory reload without a live hold stays at base"), Fixture.Factory->GetHoldBoostMultiplier(Korea), 1.0f);
	if (UCloudEconomySubsystem* Cloud = Fixture.Instance->GetSubsystem<UCloudEconomySubsystem>())
	{
		const FName PendingKey(*FString::Printf(TEXT("factory.instantFinish.%d.%d"), static_cast<int32>(Korea), 1));
		if (TestTrue(TEXT("factory pending action can be seeded"), Cloud->BeginPendingAction(PendingKey)))
		{
			TestFalse(TEXT("pending factory payment blocks hold start"), Fixture.Factory->SetHoldBoostActive(Korea, true));
			Cloud->EndPendingAction(PendingKey);
			TestTrue(TEXT("factory hold restarts after pending clears"), Fixture.Factory->SetHoldBoostActive(Korea, true));
			if (TestTrue(TEXT("factory pending action can start during hold"), Cloud->BeginPendingAction(PendingKey)))
			{
				TestTrue(TEXT("factory hold may stop during pending payment"), Fixture.Factory->SetHoldBoostActive(Korea, false));
				Cloud->EndPendingAction(PendingKey);
			}
		}
	}
	Saved.FindChecked(Korea).ActiveLines[0].TargetQty = 1;
	Saved.FindChecked(Korea).ActiveLines[0].StartWallUtc = FDateTime::UtcNow() - FTimespan::FromSeconds(3.0);
	Fixture.Factory->LoadFromSave(Saved);
	TestTrue(TEXT("completed factory accepts paired hold"), Fixture.Factory->SetHoldBoostActive(Korea, true));
	const FWorldFactoryLineState CompletedWhileHeld = FactoryState(Fixture.Factory, Korea, 1);
	TestTrue(TEXT("completed factory stays at target while held"), CompletedWhileHeld.bCompleted);
	TestEqual(TEXT("completed factory adds no extra units"), CompletedWhileHeld.CurrentQty, int64(1));
	FCountryFactoryData FutureFactory = CountryData;
	FutureFactory.ActiveLines[0].StartWallUtc = FDateTime::UtcNow() + FTimespan::FromHours(1);
	Saved.Add(ECountryType::Canada, FutureFactory);
	Fixture.Factory->LoadFromSave(Saved);
	if (TestTrue(TEXT("future factory may hold without producing early"), Fixture.Factory->SetHoldBoostActive(ECountryType::Canada, true)))
	{
		Fixture.Factory->SerializeForSave(Snapshot);
		TestEqual(TEXT("future factory start survives save normalization"),
			Snapshot.FindChecked(ECountryType::Canada).ActiveLines[0].StartWallUtc.GetTicks(),
			FutureFactory.ActiveLines[0].StartWallUtc.GetTicks());
		Fixture.Factory->ClearHoldBoost();
		TestEqual(TEXT("future factory start survives hold release"),
			Fixture.Factory->GetActiveLines(ECountryType::Canada)[0].StartWallUtc.GetTicks(),
			FutureFactory.ActiveLines[0].StartWallUtc.GetTicks());
	}
	return true;
}

#endif
