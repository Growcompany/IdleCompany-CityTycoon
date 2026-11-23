#if WITH_DEV_AUTOMATION_TESTS

#include "Misc/AutomationTest.h"
#include "Misc/Paths.h"
#include "Misc/ScopeExit.h"
#include "Core/CGGameInstance.h"
#include "Data/FacilityInstantFinishRules.h"
#include "Global/CGDevSettings.h"
#include "Manager/CloudEconomySubsystem.h"
#include "Manager/MineManager.h"
#include "Manager/ResourceItemManager.h"
#include "Manager/SaveLoadManager.h"
#include "Manager/TableManagerSubsystem.h"
#include "Manager/WorldFactoryManager.h"
#include "Engine/Engine.h"
#include "Engine/GameInstance.h"
#include "Engine/World.h"
#include "Kismet/GameplayStatics.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FFacilityFinishQuoteTest, "CGR.Overseas.InstantFinish.Quote",
	EAutomationTestFlags::ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FFacilityFinishQuoteTest::RunTest(const FString& Parameters)
{
	FInstantFinishBalanceTable Balance;
	Balance.SecondsPerDiamond = 60;
	Balance.MaxCost = 1000000;
	Balance.MaxDiscountBasisPoints = 9500;
	TestEqual(TEXT("Finished timers have no charge"), FFacilityInstantFinishRules::CalculateCost(0, Balance, 0), int64(0));
	TestEqual(TEXT("One second still costs one diamond"), FFacilityInstantFinishRules::CalculateCost(1, Balance, 0), int64(1));
	TestEqual(TEXT("One minute boundary"), FFacilityInstantFinishRules::CalculateCost(60, Balance, 0), int64(1));
	TestEqual(TEXT("Partial second minute rounds up"), FFacilityInstantFinishRules::CalculateCost(61, Balance, 0), int64(2));
	TestEqual(TEXT("Ten minutes cost ten diamonds"), FFacilityInstantFinishRules::CalculateCost(600, Balance, 0), int64(10));
	TestEqual(TEXT("Rush discount applies before rounding"), FFacilityInstantFinishRules::CalculateCost(600, Balance, 5000), int64(5));
	TestEqual(TEXT("Maximum discount never makes a pending timer free"), FFacilityInstantFinishRules::CalculateCost(1, Balance, 9500), int64(1));
	TestEqual(TEXT("Invalid full discount is rejected"), FFacilityInstantFinishRules::CalculateCost(600, Balance, 10000), int64(0));
	Balance.MaxCost = 2;
	TestEqual(TEXT("Excessive duration is rejected, not discounted by a cap"), FFacilityInstantFinishRules::CalculateCost(121, Balance, 0), int64(0));
	Balance.SecondsPerDiamond = 0;
	TestEqual(TEXT("Missing rate does not produce a free completion"), FFacilityInstantFinishRules::CalculateCost(1, Balance, 0), int64(0));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FFacilityFinishPurchaseTest, "CGR.Overseas.InstantFinish.Purchase",
	EAutomationTestFlags::ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FFacilityFinishPurchaseTest::RunTest(const FString& Parameters)
{
	if (!FPaths::ProjectSavedDir().Contains(TEXT("Saved_OverseasDioramaInstantFinish")))
	{
		AddWarning(TEXT("Skipped: use -saveddirsuffix=OverseasDioramaInstantFinish<unique>"));
		return true;
	}
	if (!TestNull(TEXT("No playable instance"), UCGGameInstance::GetInstance())) return false;
	const FString SaveSlot(TEXT("GameSlot"));
	if (!TestFalse(TEXT("Dedicated fixture save starts empty"), UGameplayStatics::DoesSaveGameExist(SaveSlot, 0))) return false;
	UCGDevSettings* Settings = GetMutableDefault<UCGDevSettings>();
	const ECGBackendMode PreviousMode = Settings->BackendMode;
	Settings->BackendMode = ECGBackendMode::Local;
	UCGGameInstance* Instance = nullptr;
	auto CloseInstance = [&Instance]()
	{
		if (!Instance) return;
		UWorld* TestWorld = static_cast<UGameInstance*>(Instance)->GetWorld();
		static_cast<UGameInstance*>(Instance)->Shutdown();
		if (TestWorld) GEngine->DestroyWorldContext(TestWorld);
		Instance = nullptr;
	};
	ON_SCOPE_EXIT
	{
		CloseInstance();
		UGameplayStatics::DeleteGameInSlot(SaveSlot, 0);
		Settings->BackendMode = PreviousMode;
	};
	Instance = NewObject<UCGGameInstance>(GEngine);
	Instance->InitializeStandalone();
	USaveLoadManager* Save = Instance->GetSubsystem<USaveLoadManager>();
	UMineManager* Mine = Instance->GetSubsystem<UMineManager>();
	UWorldFactoryManager* Factory = Instance->GetSubsystem<UWorldFactoryManager>();
	UResourceItemManager* Resources = Instance->GetSubsystem<UResourceItemManager>();
	UCloudEconomySubsystem* Cloud = Instance->GetSubsystem<UCloudEconomySubsystem>();
	if (!TestTrue(TEXT("Managers available"), Save && Mine && Factory && Resources && Cloud)) return false;
	Save->LoadGameData();
	if (!TestTrue(TEXT("Local wallet ready"), Cloud->IsEconomyReady())) return false;

	constexpr ECountryType MineCountry = ECountryType::Australia;
	constexpr EResourceType Ore = EResourceType::Lithium;
	TMap<EResourceType, int64> Bank = Resources->GetAllResources();
	Bank.Add(EResourceType::Money, 1000000000);
	Bank.Add(EResourceType::Diamond, 0);
	Bank.Add(Ore, 0);
	Resources->SetAllResources(Bank, false);
	constexpr int64 StartingDiamonds = 20000;
	Mine->EnsureCountryLines(MineCountry);
	TMap<ECountryType, FCountryMineData> MineData;
	Mine->SerializeForSave(MineData);
	MineData.FindChecked(MineCountry).UpgradeLevels.Add(EMineUpgradeType::MiningRate, 2);
	// 창고 한도가 10,000개를 넘는 레벨(기본 100 + 레벨당 8 기준 1,238 이상)
	MineData.FindChecked(MineCountry).UpgradeLevels.Add(EMineUpgradeType::MiningStorage, 1300);
	Mine->LoadFromSave(MineData);
	if (!TestTrue(TEXT("Mine is installed"), Mine->CreateMineLine(MineCountry, Ore))) return false;
	const int64 MineCap = Mine->GetEffectiveMaxStorage(MineCountry, Ore);
	if (!TestTrue(TEXT("Upgraded country provides a large live warehouse"), MineCap > 10000)) return false;
	const int64 MineCost = Mine->GetInstantFinishCost(MineCountry, Ore);
	if (!TestTrue(TEXT("Mine displays a nonzero time price"), MineCost > 0)) return false;
	bool bSucceeded = true;
	FName Failure;
	auto Done = FOnCloudEconomyOpDone::CreateLambda([&](bool bOk, FName Code) { bSucceeded = bOk; Failure = Code; });
	Mine->RequestInstantFinish(MineCountry, Ore, MineCost, Done);
	TestFalse(TEXT("Insufficient diamonds reject completion"), bSucceeded);
	TestEqual(TEXT("Insufficient balance is identified"), Failure, CloudErr::InsufficientFunds);
	FMineLineState MineState;
	Mine->GetLineState(MineCountry, Ore, MineState);
	TestFalse(TEXT("Failed payment does not fill storage"), MineState.bSaturated);
	TestEqual(TEXT("Failed payment does not debit"), Resources->GetResourceAmount(EResourceType::Diamond), int64(0));
	Resources->StoreResource(EResourceType::Diamond, StartingDiamonds, false);
	bool bObservedAtomicCompletion = false;
	const FDelegateHandle WalletObserver = Resources->OnResourceChanged.AddLambda(
		[&](EResourceType Type, int64 Amount)
		{
			if (Type != EResourceType::Diamond) return;
			FMineLineState Observed;
			bObservedAtomicCompletion = Mine->GetLineState(MineCountry, Ore, Observed)
				&& Observed.bSaturated && Amount == StartingDiamonds - MineCost;
		});
	Mine->RequestInstantFinish(MineCountry, Ore, MineCost, Done);
	Resources->OnResourceChanged.Remove(WalletObserver);
	if (!TestTrue(TEXT("Paid mine completion succeeds"), bSucceeded)) return false;
	TestTrue(TEXT("Wallet observers see completion already applied"), bObservedAtomicCompletion);
	TestEqual(TEXT("Exactly quoted mine cost debited"), Resources->GetResourceAmount(EResourceType::Diamond), StartingDiamonds - MineCost);
	FMineIntakeState Filled;
	Mine->GetIntakeState(MineCountry, Ore, Filled);
	TestTrue(TEXT("Paid slow mine fills the warehouse"), Filled.bFull);
	TestEqual(TEXT("Large mine warehouse receives its final unit"), Resources->GetResourceAmount(Ore), MineCap);
	TestEqual(TEXT("Completed mine has no purchase price"), Mine->GetInstantFinishCost(MineCountry, Ore), int64(0));
	Mine->RequestInstantFinish(MineCountry, Ore, MineCost, Done);
	TestFalse(TEXT("Repeated completion rejected"), bSucceeded);
	TestEqual(TEXT("Repeated completion does not charge"), Resources->GetResourceAmount(EResourceType::Diamond), StartingDiamonds - MineCost);
	const FName PendingKey(*FString::Printf(TEXT("mine.instantFinish.%d.%d"),
		static_cast<int32>(MineCountry), static_cast<int32>(Ore)));
	TestTrue(TEXT("Pending guard can be acquired"), Cloud->BeginPendingAction(PendingKey));
	TestFalse(TEXT("Pending purchase blocks rate mutation"), Mine->UpgradeLevelUp(MineCountry, EMineUpgradeType::MiningRate));
	Mine->RequestInstantFinish(MineCountry, Ore, MineCost, Done);
	TestFalse(TEXT("Concurrent purchase rejected"), bSucceeded);
	TestTrue(TEXT("Rejected duplicate does not release another request"), Cloud->IsActionPending(PendingKey));
	Cloud->EndPendingAction(PendingKey);

	const int32 LineId = Factory->StartProduction(ECountryType::Korea, ECompanyType::Electronics, 1,
		FText::FromString(TEXT("InstantFinishTest")), TSoftObjectPtr<UTexture2D>(), 1.0f, 600);
	if (!TestTrue(TEXT("Factory starts"), LineId > 0)) return false;
	TMap<ECountryType, FCountryFactoryData> FactoryData;
	Factory->SerializeForSave(FactoryData);
	FactoryData.FindChecked(ECountryType::Korea).UpgradeLevels.Add(EWorldFactoryUpgradeType::RushProduction, 250);
	Factory->LoadFromSave(FactoryData);
	const int64 FactoryCost = Factory->GetInstantFinishCost(ECountryType::Korea, LineId);
	TestEqual(TEXT("Live RushProduction reduces ten-minute quote to five"), FactoryCost, int64(5));
	const int64 BeforeFactory = Resources->GetResourceAmount(EResourceType::Diamond);
	Factory->RequestInstantFinish(ECountryType::Korea, LineId, FactoryCost - 1, Done);
	TestFalse(TEXT("More expensive than accepted quote rejected"), bSucceeded);
	TestEqual(TEXT("Stale low quote does not charge"), Resources->GetResourceAmount(EResourceType::Diamond), BeforeFactory);
	Factory->RequestInstantFinish(ECountryType::Korea, LineId, FactoryCost, Done);
	if (!TestTrue(TEXT("Paid factory completion succeeds"), bSucceeded)) return false;
	TestEqual(TEXT("Exactly factory cost debited"), Resources->GetResourceAmount(EResourceType::Diamond), BeforeFactory - FactoryCost);
	FWorldFactoryLineState FactoryState;
	Factory->GetLineState(ECountryType::Korea, LineId, FactoryState);
	TestTrue(TEXT("Factory completes after payment"), FactoryState.bCompleted);
	Factory->RequestInstantFinish(ECountryType::Korea, LineId, FactoryCost, Done);
	TestFalse(TEXT("Repeated factory payment rejected"), bSucceeded);
	const int64 FinalBalance = BeforeFactory - FactoryCost;
	TestEqual(TEXT("Factory duplicate leaves wallet unchanged"), Resources->GetResourceAmount(EResourceType::Diamond), FinalBalance);

	CloseInstance();
	Instance = NewObject<UCGGameInstance>(GEngine);
	Instance->InitializeStandalone();
	Save = Instance->GetSubsystem<USaveLoadManager>();
	if (!TestTrue(TEXT("Paid completion save loads"), Save->LoadGameData())) return false;
	Resources = Instance->GetSubsystem<UResourceItemManager>();
	Factory = Instance->GetSubsystem<UWorldFactoryManager>();
	TestEqual(TEXT("Debit survives restart"), Resources->GetResourceAmount(EResourceType::Diamond), FinalBalance);
	if (!TestTrue(TEXT("Completed line survives restart"), Factory->GetLineState(ECountryType::Korea, LineId, FactoryState))) return false;
	TestTrue(TEXT("Completion survives restart"), FactoryState.bCompleted);
	TestTrue(TEXT("Paid product can be claimed"), Factory->ClaimLine(ECountryType::Korea, LineId));
	const int32 UnsavedLine = Factory->StartProduction(ECountryType::Korea, ECompanyType::Electronics, 1,
		FText::FromString(TEXT("PersistenceFailure")), TSoftObjectPtr<UTexture2D>(), 1.0f, 600);
	if (!TestTrue(TEXT("Persistence failure fixture starts"), UnsavedLine > 0)) return false;
	Save->SuppressSaving();
	Factory->RequestInstantFinish(ECountryType::Korea, UnsavedLine,
		Factory->GetInstantFinishCost(ECountryType::Korea, UnsavedLine), Done);
	TestFalse(TEXT("Failed persistence rejects purchase"), bSucceeded);
	TestEqual(TEXT("Failed persistence cannot deduct diamonds"),
		Resources->GetResourceAmount(EResourceType::Diamond), FinalBalance);
	Factory->GetLineState(ECountryType::Korea, UnsavedLine, FactoryState);
	TestFalse(TEXT("Failed persistence cannot complete the line"), FactoryState.bCompleted);
	TestFalse(TEXT("Failed local purchase releases pending lock"),
		Factory->IsInstantFinishPending(ECountryType::Korea, UnsavedLine));
	return true;
}

namespace FacilityMineFillTests
{
	constexpr ECountryType kCountry = ECountryType::Australia;
	constexpr EResourceType kOre = EResourceType::Lithium;
	constexpr int64 kDiamonds = 20000;

	// 로컬 지갑 게임 인스턴스에 리튬 라인 1개(빈 창고)를 깐 상태. 격리 저장 폴더에서만 돈다.
	struct FLocalMineWallet
	{
		FAutomationTestBase& Test;
		UCGDevSettings* Settings = GetMutableDefault<UCGDevSettings>();
		ECGBackendMode PreviousMode;
		UCGGameInstance* Instance = nullptr;
		UMineManager* Mine = nullptr;
		UResourceItemManager* Resources = nullptr;
		UCloudEconomySubsystem* Cloud = nullptr;
		bool bSkipped = false;
		bool bReady = false;
		int64 Cap = 0;

		explicit FLocalMineWallet(FAutomationTestBase& InTest)
			: Test(InTest), PreviousMode(Settings->BackendMode)
		{
			if (!FPaths::ProjectSavedDir().Contains(TEXT("Saved_OverseasDioramaInstantFinish")))
			{
				Test.AddWarning(TEXT("Skipped: use -saveddirsuffix=OverseasDioramaInstantFinish<unique>"));
				bSkipped = true;
				return;
			}
			if (!Test.TestNull(TEXT("No playable instance"), UCGGameInstance::GetInstance())) return;
			if (!Test.TestFalse(TEXT("Dedicated fixture save starts empty"), UGameplayStatics::DoesSaveGameExist(TEXT("GameSlot"), 0))) return;
			Settings->BackendMode = ECGBackendMode::Local;
			Instance = NewObject<UCGGameInstance>(GEngine);
			Instance->InitializeStandalone();
			USaveLoadManager* Save = Instance->GetSubsystem<USaveLoadManager>();
			Mine = Instance->GetSubsystem<UMineManager>();
			Resources = Instance->GetSubsystem<UResourceItemManager>();
			Cloud = Instance->GetSubsystem<UCloudEconomySubsystem>();
			if (!Test.TestTrue(TEXT("Managers available"), Save && Mine && Resources && Cloud)) return;
			Save->LoadGameData();
			if (!Test.TestTrue(TEXT("Local wallet ready"), Cloud->IsEconomyReady())) return;
			TMap<EResourceType, int64> Bank = Resources->GetAllResources();
			Bank.Add(EResourceType::Money, 1000000000);
			Bank.Add(EResourceType::Diamond, kDiamonds);
			Bank.Add(kOre, 0);
			Resources->SetAllResources(Bank, false);
			Mine->EnsureCountryLines(kCountry);
			if (!Test.TestTrue(TEXT("Lithium line is installed"), Mine->CreateMineLine(kCountry, kOre))) return;
			Cap = Mine->GetEffectiveMaxStorage(kCountry, kOre);
			bReady = Test.TestTrue(TEXT("Line has a usable cap"), Cap >= 10);
		}

		~FLocalMineWallet()
		{
			if (Instance)
			{
				UWorld* TestWorld = static_cast<UGameInstance*>(Instance)->GetWorld();
				static_cast<UGameInstance*>(Instance)->Shutdown();
				if (TestWorld) GEngine->DestroyWorldContext(TestWorld);
			}
			if (!bSkipped) UGameplayStatics::DeleteGameInSlot(TEXT("GameSlot"), 0);
			Settings->BackendMode = PreviousMode;
		}

		int64 Stock() const { return Resources->GetResourceAmount(kOre); }
		int64 Diamonds() const { return Resources->GetResourceAmount(EResourceType::Diamond); }

		int64 SecondsFor(int64 Quantity) const
		{
			const double RatePerSecond = static_cast<double>(Mine->GetEffectiveRatePerMinute(kCountry, kOre)) / 60.0;
			return static_cast<int64>(FMath::CeilToDouble(static_cast<double>(Quantity) / RatePerSecond));
		}

		int64 CostFor(int64 Seconds) const
		{
			const UTableManagerSubsystem* Tables = Instance->GetSubsystem<UTableManagerSubsystem>();
			FInstantFinishBalanceTable Balance;
			if (!Tables || !Tables->GetInstantFinishBalance(TEXT("Mine"), Balance)) return 0;
			return FFacilityInstantFinishRules::CalculateCost(Seconds, Balance, 0);
		}
	};
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FFacilityMineQuoteUsesRoomToCapTest, "CGR.Overseas.InstantFinish.MineQuoteUsesRoomToCap",
	EAutomationTestFlags::ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FFacilityMineQuoteUsesRoomToCapTest::RunTest(const FString& Parameters)
{
	namespace FMF = FacilityMineFillTests;
	FMF::FLocalMineWallet W(*this);
	if (W.bSkipped) return true;
	if (!W.bReady) return false;

	W.Resources->StoreResource(FMF::kOre, W.Cap * 2 / 5, false);
	W.Mine->SettleIntake(FMF::kCountry, FMF::kOre);
	const int64 Room = W.Cap - W.Stock();
	const int64 Cost = W.CostFor(W.SecondsFor(Room));
	TestEqual(TEXT("Quote charges for the room left to the cap"), W.Mine->GetInstantFinishCost(FMF::kCountry, FMF::kOre), Cost);

	bool bOk = false;
	W.Mine->RequestInstantFinish(FMF::kCountry, FMF::kOre, Cost,
		FOnCloudEconomyOpDone::CreateLambda([&bOk](bool bResult, FName) { bOk = bResult; }));
	if (!TestTrue(TEXT("Paid fill succeeds"), bOk)) return false;
	TestEqual(TEXT("Fill brings the warehouse exactly to the cap"), W.Stock(), W.Cap);
	TestEqual(TEXT("Quoted price is charged"), W.Diamonds(), FMF::kDiamonds - Cost);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FFacilityMineFullHasNoQuoteTest, "CGR.Overseas.InstantFinish.MineFullHasNoQuote",
	EAutomationTestFlags::ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FFacilityMineFullHasNoQuoteTest::RunTest(const FString& Parameters)
{
	namespace FMF = FacilityMineFillTests;
	FMF::FLocalMineWallet W(*this);
	if (W.bSkipped) return true;
	if (!W.bReady) return false;

	W.Resources->StoreResource(FMF::kOre, W.Cap, false);
	TestEqual(TEXT("A full warehouse has no price"), W.Mine->GetInstantFinishCost(FMF::kCountry, FMF::kOre), int64(0));
	bool bOk = true;
	W.Mine->RequestInstantFinish(FMF::kCountry, FMF::kOre, FMF::kDiamonds,
		FOnCloudEconomyOpDone::CreateLambda([&bOk](bool bResult, FName) { bOk = bResult; }));
	TestFalse(TEXT("A full warehouse cannot be bought"), bOk);
	TestEqual(TEXT("A rejected fill charges nothing"), W.Diamonds(), FMF::kDiamonds);
	TestEqual(TEXT("A rejected fill adds nothing"), W.Stock(), W.Cap);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FFacilityMineInstantFillQuotedQuantityOnceTest, "CGR.Overseas.InstantFinish.MineInstantFillQuotedQuantityOnce",
	EAutomationTestFlags::ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FFacilityMineInstantFillQuotedQuantityOnceTest::RunTest(const FString& Parameters)
{
	namespace FMF = FacilityMineFillTests;
	FMF::FLocalMineWallet W(*this);
	if (W.bSkipped) return true;
	if (!W.bReady) return false;

	const int64 Before = W.Cap * 2 / 5;
	W.Resources->StoreResource(FMF::kOre, Before, false);
	W.Mine->SettleIntake(FMF::kCountry, FMF::kOre);
	const int64 Quantity = W.Cap - W.Stock();
	const int64 Seconds = W.SecondsFor(Quantity);
	const int64 Cost = W.CostFor(Seconds);
	// 견적이 낸 그대로의 거래 내용. 결제 사이에 생산이 재료를 빼 가도 이 수량만 들어와야 한다.
	FCloudMeta Meta;
	Meta.Add(TEXT("remainingSeconds"), FCloudMetaValue::FromInt(Seconds));
	Meta.Add(TEXT("discountBasisPoints"), FCloudMetaValue::FromInt(0));
	Meta.Add(TEXT("country"), FCloudMetaValue::FromInt(static_cast<int32>(FMF::kCountry)));
	Meta.Add(TEXT("resource"), FCloudMetaValue::FromInt(static_cast<int32>(FMF::kOre)));
	Meta.Add(TEXT("quantity"), FCloudMetaValue::FromInt(Quantity));
	Meta.Add(TEXT("cycleStart"), FCloudMetaValue::FromString(FDateTime::UtcNow().ToIso8601()));

	const int64 Spent = W.Cap * 3 / 10;
	W.Resources->SpendResource(FMF::kOre, Spent, false);
	const int64 StockAtPayment = W.Stock();
	bool bOk = false;
	auto Done = UCloudEconomySubsystem::FOnCloudOp::CreateLambda([&bOk](const FCloudOpResult& Result) { bOk = Result.bOk; });
	W.Cloud->RequestFacilityInstantFinish(TEXT("mine.instantFinish"), Cost, Meta, Done);
	if (!TestTrue(TEXT("Quoted fill succeeds after stock changed"), bOk)) return false;
	TestEqual(TEXT("Exactly the quoted quantity arrives"), W.Stock(), StockAtPayment + Quantity);
	TestEqual(TEXT("Quoted price is charged once"), W.Diamonds(), FMF::kDiamonds - Cost);

	const int64 TopUpCost = W.Mine->GetInstantFinishCost(FMF::kCountry, FMF::kOre);
	W.Mine->RequestInstantFinish(FMF::kCountry, FMF::kOre, TopUpCost,
		FOnCloudEconomyOpDone::CreateLambda([&bOk](bool bResult, FName) { bOk = bResult; }));
	if (!TestTrue(TEXT("A fresh quote tops the warehouse up"), bOk)) return false;
	TestEqual(TEXT("Top-up reaches the cap"), W.Stock(), W.Cap);
	const int64 DiamondsAfter = W.Diamonds();

	W.Cloud->RequestFacilityInstantFinish(TEXT("mine.instantFinish"), Cost, Meta, Done);
	TestFalse(TEXT("Replaying the old deal on a full warehouse is rejected"), bOk);
	TestEqual(TEXT("Replay adds nothing"), W.Stock(), W.Cap);
	TestEqual(TEXT("Replay charges nothing"), W.Diamonds(), DiamondsAfter);
	return true;
}

#endif
