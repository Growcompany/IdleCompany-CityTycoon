#if WITH_DEV_AUTOMATION_TESTS

#include "Misc/AutomationTest.h"
#include "Core/CGGameInstance.h"
#include "Data/GameSaveData.h"
#include "Engine/Engine.h"
#include "Engine/World.h"
#include "Global/CGDevSettings.h"
#include "Kismet/GameplayStatics.h"
#include "Manager/ItemInventoryManager.h"
#include "Manager/ProjectOperationManager.h"
#include "Manager/ResourceItemManager.h"
#include "Manager/SaveLoadManager.h"
#include "Misc/Paths.h"
#include "Misc/ScopeExit.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FCGROperationAccelerationTransactionTest,
	"CGR.Production.OperationAcceleration.Transaction",
	EAutomationTestFlags::ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FCGROperationAccelerationTransactionTest::RunTest(const FString& Parameters)
{
	if (!FPaths::ProjectSavedDir().Contains(TEXT("Saved_OperationAccelerationTransaction")))
	{
		AddWarning(TEXT("Skipped: run with -saveddirsuffix=OperationAccelerationTransaction to isolate the writable fixture"));
		return true;
	}
	if (!TestTrue(TEXT("Engine is available"), GEngine != nullptr) ||
		!TestNull(TEXT("No playable game instance is active"), UCGGameInstance::GetInstance())) return false;
	const FString SlotName(TEXT("GameSlot"));
	if (!TestFalse(TEXT("Isolated fixture slot starts empty"), UGameplayStatics::DoesSaveGameExist(SlotName, 0))) return false;

	UCGDevSettings* Settings = GetMutableDefault<UCGDevSettings>();
	const ECGBackendMode PreviousMode = Settings->BackendMode;
	const bool bPreviousWipeOnLaunch = Settings->bWipeSaveOnLaunch;
	Settings->BackendMode = ECGBackendMode::Local;
	Settings->bWipeSaveOnLaunch = false;
	UCGGameInstance* Instance = nullptr;
	ON_SCOPE_EXIT
	{
		if (Instance)
		{
			UWorld* TestWorld = static_cast<UGameInstance*>(Instance)->GetWorld();
			static_cast<UGameInstance*>(Instance)->Shutdown();
			if (TestWorld) GEngine->DestroyWorldContext(TestWorld);
		}
		UGameplayStatics::DeleteGameInSlot(SlotName, 0);
		Settings->BackendMode = PreviousMode;
		Settings->bWipeSaveOnLaunch = bPreviousWipeOnLaunch;
	};

	constexpr int32 BuildingID = 701;
	USaveGame_GameData* Seed = NewObject<USaveGame_GameData>(GetTransientPackage());
	Seed->GameData.bTutorialCompleted = true;
	Seed->GameData.OfflineLastSaveUtc = FDateTime::UtcNow();
	FBuildingEntitySaveData Building;
	Building.BuildingIndex = BuildingID;
	Building.BuildingData.CompanyType = ECompanyType::Game;
	Seed->GameData.Buildings.Add(Building);
	FOfficeSaveData& Office = Seed->GameData.OfficeDataMap.Add(BuildingID);
	Office.StageProgress.CompanyType = ECompanyType::Game;
	Office.bHasActiveOperation = true;
	FOperationData& Operation = Office.CurrentOperation;
	Operation.BuildingID = BuildingID;
	Operation.ProjectID = 1;
	Operation.ProjectNumber = 1;
	Operation.ProjectName = TEXT("AccelerationTransactionFixture");
	Operation.OperationId = FGuid::NewGuid();
	Operation.State = EOperationState::Operating;
	Operation.TotalOperationTime = 125.0f;
	Operation.RemainingTime = 125.0f;
	Operation.BaseRevenuePerSecond = 10.0f;
	Operation.HalfLifeFrac = 0.5f;
	Operation.Volatility = 0.0f;
	const FOperationData OriginalOperation = Operation;
	Seed->GameData.ResourceBank.Add(EResourceType::Money, 100);
	Seed->GameData.ResourceBank.Add(EResourceType::MarketCap, 200);
	Seed->GameData.ItemInventory.Add(EItemType::AccelerationTicket, 3);
	if (!TestTrue(TEXT("Fixture save is written to isolated slot"), UGameplayStatics::SaveGameToSlot(Seed, SlotName, 0))) return false;

	Instance = NewObject<UCGGameInstance>(GEngine);
	Instance->InitializeStandalone();
	USaveLoadManager* Saves = Instance->GetSubsystem<USaveLoadManager>();
	UProjectOperationManager* Operations = Instance->GetSubsystem<UProjectOperationManager>();
	UItemInventoryManager* Items = Instance->GetSubsystem<UItemInventoryManager>();
	UResourceItemManager* Resources = Instance->GetSubsystem<UResourceItemManager>();
	if (!TestTrue(TEXT("Real transaction subsystems exist"), Saves && Operations && Items && Resources)) return false;
	if (!TestTrue(TEXT("Fixture save loads"), Saves->LoadGameData())) return false;
	Operations->LoadAllOperationsFromSave();
	if (!TestTrue(TEXT("Fixture starts with one real operation"), Operations->GetOperationByBuildingID(BuildingID) != nullptr)) return false;
	if (!TestTrue(TEXT("Save is ready for an atomic transaction"), Saves->CanCommitEquipmentTransaction())) return false;
	if (!TestEqual(TEXT("Fixture tickets loaded"), Items->GetItemCount(EItemType::AccelerationTicket), 3)) return false;

	const FOperationAccelerationQuote First = Operations->GetAccelerationQuote(BuildingID, false);
	if (!TestTrue(TEXT("One-ticket quote can be used"), First.bCanUse)) return false;
	TestEqual(TEXT("One-ticket quote charges one"), First.TicketsRequired, 1);
	TestEqual(TEXT("One-ticket quote advances one minute"), First.SecondsToAdvance, 60.0);
	const int64 MoneyBefore = Resources->GetResourceAmount(EResourceType::Money);
	FText Error;
	int64 ActualPayout = -1;
	if (!TestTrue(TEXT("One-ticket use commits"), Operations->TryAccelerateOperation(First, false, Error, &ActualPayout))) return false;
	const FOperationData* Advanced = Operations->GetOperationByBuildingID(BuildingID);
	if (!TestNotNull(TEXT("Partial use keeps operation active"), Advanced)) return false;
	TestEqual(TEXT("One ticket consumed"), Items->GetItemCount(EItemType::AccelerationTicket), 2);
	TestEqual(TEXT("Sixty seconds advanced"), Advanced->ElapsedTime, 60.0f);
	TestTrue(TEXT("Saved current rate reflects decay at the advanced time"),
		FMath::Abs(static_cast<double>(Advanced->ActualRevenuePerSecond) - Operations->GetBuildingDisplayNetPerSec(BuildingID)) < 0.01);
	TestEqual(TEXT("Committed payout equals displayed quote"), ActualPayout, First.Payout);
	TestEqual(TEXT("Money receives precisely the returned payout"), Resources->GetResourceAmount(EResourceType::Money), MoneyBefore + ActualPayout);
	TestEqual(TEXT("First use increments durable revision"), Advanced->AccelerationRevision, 1);
	const USaveGame_GameData* FirstDisk = Cast<USaveGame_GameData>(UGameplayStatics::LoadGameFromSlot(SlotName, 0));
	if (!TestNotNull(TEXT("First use was saved"), FirstDisk)) return false;
	const FOperationData& PersistedFirst = FirstDisk->GameData.OfficeDataMap.FindChecked(BuildingID).CurrentOperation;
	TestEqual(TEXT("Saved elapsed matches live"), PersistedFirst.ElapsedTime, Advanced->ElapsedTime);
	TestEqual(TEXT("Saved rate reflects the advanced time"), PersistedFirst.ActualRevenuePerSecond, Advanced->ActualRevenuePerSecond);
	TestEqual(TEXT("Saved revision matches live"), PersistedFirst.AccelerationRevision, Advanced->AccelerationRevision);
	TestEqual(TEXT("Saved tickets match live"), FirstDisk->GameData.ItemInventory.FindRef(EItemType::AccelerationTicket), 2);
	TestEqual(TEXT("Saved Money matches live"), FirstDisk->GameData.ResourceBank.FindRef(EResourceType::Money), Resources->GetResourceAmount(EResourceType::Money));
	const TMap<EItemType, int32> FirstInventory = FirstDisk->GameData.ItemInventory;

	const int64 MoneyAfterFirst = Resources->GetResourceAmount(EResourceType::Money);
	TestFalse(TEXT("The same quote cannot pay twice"), Operations->TryAccelerateOperation(First, false, Error));
	TestEqual(TEXT("Replay leaves tickets unchanged"), Items->GetItemCount(EItemType::AccelerationTicket), 2);
	TestEqual(TEXT("Replay leaves Money unchanged"), Resources->GetResourceAmount(EResourceType::Money), MoneyAfterFirst);
	TestEqual(TEXT("Replay leaves elapsed unchanged"), Operations->GetOperationByBuildingID(BuildingID)->ElapsedTime, 60.0f);
	const FOperationAccelerationQuote Current = Operations->GetAccelerationQuote(BuildingID, false);
	if (!TestTrue(TEXT("Fresh quote is usable"), Current.bCanUse)) return false;
	FOperationAccelerationQuote WrongId = Current;
	WrongId.OperationId = FGuid::NewGuid();
	TestFalse(TEXT("Another operation ID cannot spend this quote"), Operations->TryAccelerateOperation(WrongId, false, Error));
	TestEqual(TEXT("Wrong ID leaves tickets unchanged"), Items->GetItemCount(EItemType::AccelerationTicket), 2);
	TestEqual(TEXT("Wrong ID leaves Money unchanged"), Resources->GetResourceAmount(EResourceType::Money), MoneyAfterFirst);

	TMap<EItemType, int32> EmptyInventory = Items->GetAllItems();
	EmptyInventory.Add(EItemType::AccelerationTicket, 0);
	Items->SetAllItems(EmptyInventory, false);
	TestFalse(TEXT("Insufficient tickets make quote unusable"), Operations->GetAccelerationQuote(BuildingID, false).bCanUse);
	TestFalse(TEXT("Insufficient tickets reject a previously valid quote"), Operations->TryAccelerateOperation(Current, false, Error));
	TestEqual(TEXT("Insufficient attempt leaves elapsed unchanged"), Operations->GetOperationByBuildingID(BuildingID)->ElapsedTime, 60.0f);
	TestEqual(TEXT("Insufficient attempt leaves Money unchanged"), Resources->GetResourceAmount(EResourceType::Money), MoneyAfterFirst);
	TestEqual(TEXT("Insufficient attempt leaves zero tickets"), Items->GetItemCount(EItemType::AccelerationTicket), 0);
	Items->SetAllItems(FirstInventory, false);

	const FOperationAccelerationQuote Finish = Operations->GetAccelerationQuote(BuildingID, true);
	if (!TestTrue(TEXT("All-remaining quote can be used"), Finish.bCanUse)) return false;
	TestEqual(TEXT("65 remaining seconds cost two tickets"), Finish.TicketsRequired, 2);
	TestTrue(TEXT("All-remaining quote completes operation"), Finish.bCompletesOperation);
	const int64 MarketCapBefore = Resources->GetResourceAmount(EResourceType::MarketCap);
	int64 FinishPayout = -1;
	if (!TestTrue(TEXT("All-remaining use commits"), Operations->TryAccelerateOperation(Finish, true, Error, &FinishPayout))) return false;
	TestEqual(TEXT("All-remaining use spends exactly two tickets"), Items->GetItemCount(EItemType::AccelerationTicket), 0);
	TestEqual(TEXT("All-remaining use returns the quoted payout"), FinishPayout, Finish.Payout);
	TestEqual(TEXT("All-remaining use pays Money once"), Resources->GetResourceAmount(EResourceType::Money), MoneyAfterFirst + FinishPayout);
	TestFalse(TEXT("Completed operation leaves active list"), Operations->HasActiveOperation(BuildingID));
	const int64 MarketCapAfter = Resources->GetResourceAmount(EResourceType::MarketCap);
	TestTrue(TEXT("Normal completion awards market cap"), MarketCapAfter > MarketCapBefore);
	const USaveGame_GameData* FinishDisk = Cast<USaveGame_GameData>(UGameplayStatics::LoadGameFromSlot(SlotName, 0));
	if (!TestNotNull(TEXT("Completion was saved"), FinishDisk)) return false;
	const FOfficeSaveData& FinishedOffice = FinishDisk->GameData.OfficeDataMap.FindChecked(BuildingID);
	TestFalse(TEXT("Saved office no longer has active operation"), FinishedOffice.bHasActiveOperation);
	TestTrue(TEXT("Saved office has a normal completion report"), FinishedOffice.bHasPendingReport);
	TestEqual(TEXT("Saved report market cap equals the one award"), FinishedOffice.PendingReport.MarketCapGained, MarketCapAfter - MarketCapBefore);
	TestEqual(TEXT("Saved completion spent exactly three tickets"), FinishDisk->GameData.ItemInventory.FindRef(EItemType::AccelerationTicket), 0);
	TestFalse(TEXT("Completed quote cannot be replayed"), Operations->TryAccelerateOperation(Finish, true, Error));
	TestEqual(TEXT("Replay cannot award market cap twice"), Resources->GetResourceAmount(EResourceType::MarketCap), MarketCapAfter);
	TestEqual(TEXT("Replay cannot create a second report"), Saves->GetCurrentSaveData()->GameData.OfficeDataMap.FindChecked(BuildingID).PendingReport.MarketCapGained,
		FinishedOffice.PendingReport.MarketCapGained);

	// DevMode keeps disk data sealed while the same transaction still updates the playable session.
	FOperationData DevOperation = OriginalOperation;
	DevOperation.OperationId = FGuid::NewGuid();
	FOfficeSaveData& DevOffice = Saves->GetCurrentSaveData()->GameData.OfficeDataMap.FindChecked(BuildingID);
	DevOffice.CurrentOperation = DevOperation;
	DevOffice.bHasActiveOperation = true;
	DevOffice.bHasPendingReport = false;
	Operations->SetActiveOperations({DevOperation});
	TMap<EItemType, int32> DevInventory = Items->GetAllItems();
	DevInventory.Add(EItemType::AccelerationTicket, 3);
	Items->SetAllItems(DevInventory, false);
	Saves->LockSavesForDevMode();
	const FOperationAccelerationQuote DevFirst = Operations->GetAccelerationQuote(BuildingID, false);
	if (!TestTrue(TEXT("DevMode permits one-ticket use"), Operations->TryAccelerateOperation(DevFirst, false, Error))) return false;
	TestEqual(TEXT("DevMode cached operation advances with live operation"),
		Saves->GetCurrentSaveData()->GameData.OfficeDataMap.FindChecked(BuildingID).CurrentOperation.ElapsedTime, 60.0f);
	const FOperationAccelerationQuote DevFinish = Operations->GetAccelerationQuote(BuildingID, true);
	if (!TestTrue(TEXT("DevMode permits all-remaining use"), Operations->TryAccelerateOperation(DevFinish, true, Error))) return false;
	const FOfficeSaveData& DevFinished = Saves->GetCurrentSaveData()->GameData.OfficeDataMap.FindChecked(BuildingID);
	TestFalse(TEXT("DevMode completion clears cached operation"), DevFinished.bHasActiveOperation);
	TestTrue(TEXT("DevMode completion publishes cached report"), DevFinished.bHasPendingReport);
	const USaveGame_GameData* DevDisk = Cast<USaveGame_GameData>(UGameplayStatics::LoadGameFromSlot(SlotName, 0));
	if (!TestNotNull(TEXT("DevMode preserves the existing disk save"), DevDisk)) return false;
	TestEqual(TEXT("DevMode does not write accelerated Money to disk"),
		DevDisk->GameData.ResourceBank.FindRef(EResourceType::Money), FinishDisk->GameData.ResourceBank.FindRef(EResourceType::Money));
	TestEqual(TEXT("DevMode does not write awarded market cap to disk"),
		DevDisk->GameData.ResourceBank.FindRef(EResourceType::MarketCap), MarketCapAfter);

	// Stage another operation only in the isolated in-memory fixture to exercise the save gate.
	FOperationData BlockedOperation = OriginalOperation;
	BlockedOperation.OperationId = FGuid::NewGuid();
	FOfficeSaveData& BlockedOffice = Saves->GetCurrentSaveData()->GameData.OfficeDataMap.FindChecked(BuildingID);
	BlockedOffice.CurrentOperation = BlockedOperation;
	BlockedOffice.bHasActiveOperation = true;
	Operations->SetActiveOperations({BlockedOperation});
	TMap<EItemType, int32> BlockedInventory = Items->GetAllItems();
	BlockedInventory.Add(EItemType::AccelerationTicket, 1);
	Items->SetAllItems(BlockedInventory, false);
	const FOperationAccelerationQuote BeforeSaveBlock = Operations->GetAccelerationQuote(BuildingID, false);
	if (!TestTrue(TEXT("Second operation has a usable quote before save block"), BeforeSaveBlock.bCanUse)) return false;
	const int64 MoneyBeforeBlock = Resources->GetResourceAmount(EResourceType::Money);
	Saves->SuppressSaving();
	TestFalse(TEXT("Save-blocked operation rejects a previously usable quote"),
		Operations->TryAccelerateOperation(BeforeSaveBlock, false, Error));
	TestEqual(TEXT("Save block leaves ticket untouched"), Items->GetItemCount(EItemType::AccelerationTicket), 1);
	TestEqual(TEXT("Save block leaves elapsed untouched"), Operations->GetOperationByBuildingID(BuildingID)->ElapsedTime, 0.0f);
	TestEqual(TEXT("Save block leaves Money untouched"), Resources->GetResourceAmount(EResourceType::Money), MoneyBeforeBlock);
	return true;
}

#endif
