#if WITH_DEV_AUTOMATION_TESTS

#include "Misc/AutomationTest.h"
#include "Core/CGGameInstance.h"
#include "Data/CloudEconomyData.h"
#include "Data/GameSaveData.h"
#include "Data/OperationRerunTransaction.h"
#include "Engine/Engine.h"
#include "Engine/World.h"
#include "Global/CGDevSettings.h"
#include "Kismet/GameplayStatics.h"
#include "Manager/ItemInventoryManager.h"
#include "Manager/ProjectOperationManager.h"
#include "Manager/SaveLoadManager.h"
#include "Misc/Paths.h"
#include "Misc/ScopeExit.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FCGROperationRerunTransactionTest,
	"CGR.Production.OperationRerun.Transaction",
	EAutomationTestFlags::ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FCGROperationRerunTransactionTest::RunTest(const FString& Parameters)
{
	if (!FPaths::ProjectSavedDir().Contains(TEXT("Saved_OperationRerunTransaction")))
	{
		AddWarning(TEXT("Skipped: run with -saveddirsuffix=OperationRerunTransaction to isolate the writable fixture"));
		return true;
	}
	if (!TestTrue(TEXT("Engine is available"), GEngine != nullptr) ||
		!TestNull(TEXT("No playable game instance is active"), UCGGameInstance::GetInstance())) return false;
	const FString SaveSlotName(TEXT("GameSlot"));
	if (!TestFalse(TEXT("Fixture save starts empty"), UGameplayStatics::DoesSaveGameExist(SaveSlotName, 0))) return false;

	UCGDevSettings* Settings = GetMutableDefault<UCGDevSettings>();
	const ECGBackendMode PreviousMode = Settings->BackendMode;
	const bool bPreviousLocalEconomy = Settings->bLocalEconomyInServerMode;
	const bool bPreviousWipe = Settings->bWipeSaveOnLaunch;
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
		UGameplayStatics::DeleteGameInSlot(SaveSlotName, 0);
		Settings->BackendMode = PreviousMode;
		Settings->bLocalEconomyInServerMode = bPreviousLocalEconomy;
		Settings->bWipeSaveOnLaunch = bPreviousWipe;
	};

	constexpr int32 BuildingID = 702;
	USaveGame_GameData* Seed = NewObject<USaveGame_GameData>(GetTransientPackage());
	Seed->GameData.bTutorialCompleted = true;
	Seed->GameData.OfflineLastSaveUtc = FDateTime::UtcNow();
	Seed->GameData.HQLevel = 4;
	FBuildingEntitySaveData Building;
	Building.BuildingIndex = BuildingID;
	Building.BuildingData.CompanyType = ECompanyType::Game;
	Seed->GameData.Buildings.Add(Building);
	FOfficeSaveData& Office = Seed->GameData.OfficeDataMap.Add(BuildingID);
	Office.StageProgress.CompanyType = ECompanyType::Game;
	Office.BestLaunch.ProjectName = TEXT("RerunFixture");
	Office.BestLaunch.Industry = ECompanyType::Game;
	Office.BestLaunch.AverageRevenuePerSecond = 10.0f;
	Office.BestLaunch.OperationSeconds = 90.0f;
	Seed->GameData.ItemInventory.Add(EItemType::RerunTicket, 3);
	if (!TestTrue(TEXT("Fixture save is written"), UGameplayStatics::SaveGameToSlot(Seed, SaveSlotName, 0))) return false;

	Instance = NewObject<UCGGameInstance>(GEngine);
	Instance->InitializeStandalone();
	USaveLoadManager* Saves = Instance->GetSubsystem<USaveLoadManager>();
	UProjectOperationManager* Operations = Instance->GetSubsystem<UProjectOperationManager>();
	UItemInventoryManager* Items = Instance->GetSubsystem<UItemInventoryManager>();
	if (!TestTrue(TEXT("Transaction subsystems exist"), Saves && Operations && Items) ||
		!TestTrue(TEXT("Fixture loads"), Saves->LoadGameData())) return false;
	if (!TestTrue(TEXT("Save is ready"), Saves->CanCommitEquipmentTransaction())) return false;
	FText Reason;
	if (!TestTrue(TEXT("Rerun is available"), Operations->CanUseRerunTicket(BuildingID, Reason))) return false;

	bool bCalled = false;
	bool bApplied = false;
	Operations->RequestUseRerunTicket(BuildingID, 1,
		UProjectOperationManager::FOnRerunTicketUsed::CreateLambda([&bCalled, &bApplied](bool bResult)
		{
			bCalled = true;
			bApplied = bResult;
		}));
	TestTrue(TEXT("Local request completes"), bCalled && bApplied);
	TestEqual(TEXT("Local ticket is spent once"), Items->GetItemCount(EItemType::RerunTicket), 2);
	TestEqual(TEXT("Local time gains the purchased duration"), Operations->GetRerunRemainingSeconds(BuildingID), 90.0f);
	const USaveGame_GameData* LocalDisk = Cast<USaveGame_GameData>(UGameplayStatics::LoadGameFromSlot(SaveSlotName, 0));
	if (!TestNotNull(TEXT("Local result is durable"), LocalDisk)) return false;
	TestEqual(TEXT("Disk stores ticket debit"), LocalDisk->GameData.ItemInventory.FindRef(EItemType::RerunTicket), 2);
	TestEqual(TEXT("Disk stores matching time credit"), LocalDisk->GameData.OfficeDataMap.FindChecked(BuildingID).RerunRemainingSeconds, 90.0f);

	FOperationRerunTransaction Pending;
	Pending.OpId = TEXT("rerun-replay-fixture");
	Pending.Pid = TEXT("fixture-pid");
	Pending.BuildingID = BuildingID;
	Pending.AddedSeconds = 120.0f;
	Saves->GetCurrentSaveData()->GameData.PendingOperationReruns.Add(Pending);
	if (!TestTrue(TEXT("Server journal can be saved before sending"), Saves->SaveGameData())) return false;
	// 이미 산 시간은 최고 기록이 나중에 바뀌어도 저널의 120초 그대로다.
	Saves->GetCurrentSaveData()->GameData.OfficeDataMap.FindChecked(BuildingID).BestLaunch.OperationSeconds = 180.0f;
	Settings->BackendMode = ECGBackendMode::Server;
	Settings->bLocalEconomyInServerMode = false;
	TestFalse(TEXT("Pending server rerun blocks a second purchase"), Operations->CanUseRerunTicket(BuildingID, Reason));
	Settings->BackendMode = ECGBackendMode::Local;

	FCloudOpResult Unresolved;
	Unresolved.HttpStatus = 0;
	Operations->FinishServerRerun(Pending.OpId, BuildingID, Unresolved);
	TestEqual(TEXT("Unknown response retains journal"), Saves->GetCurrentSaveData()->GameData.PendingOperationReruns.Num(), 1);
	TestEqual(TEXT("Unknown response does not add time"), Operations->GetRerunRemainingSeconds(BuildingID), 90.0f);
	FCloudOpResult Replay;
	Replay.bOk = true;
	Replay.bReplayed = true;
	Replay.HttpStatus = 200;
	Operations->FinishServerRerun(Pending.OpId, BuildingID, Replay);
	TestEqual(TEXT("Replayed receipt applies purchased time"), Operations->GetRerunRemainingSeconds(BuildingID), 210.0f);
	TestEqual(TEXT("Successful replay clears journal"), Saves->GetCurrentSaveData()->GameData.PendingOperationReruns.Num(), 0);
	Operations->FinishServerRerun(Pending.OpId, BuildingID, Replay);
	TestEqual(TEXT("Duplicate response cannot add time twice"), Operations->GetRerunRemainingSeconds(BuildingID), 210.0f);
	TestEqual(TEXT("Server replay does not spend a second local ticket"), Items->GetItemCount(EItemType::RerunTicket), 2);
	const USaveGame_GameData* ReplayDisk = Cast<USaveGame_GameData>(UGameplayStatics::LoadGameFromSlot(SaveSlotName, 0));
	if (!TestNotNull(TEXT("Server replay is durable"), ReplayDisk)) return false;
	TestEqual(TEXT("Disk clears the replayed journal"), ReplayDisk->GameData.PendingOperationReruns.Num(), 0);
	TestEqual(TEXT("Disk stores the one time credit"), ReplayDisk->GameData.OfficeDataMap.FindChecked(BuildingID).RerunRemainingSeconds, 210.0f);

	Pending.OpId = TEXT("rerun-save-failure-fixture");
	Saves->GetCurrentSaveData()->GameData.PendingOperationReruns.Add(Pending);
	if (!TestTrue(TEXT("Second journal persists"), Saves->SaveGameData())) return false;
	Saves->SuppressSaving();
	Operations->FinishServerRerun(Pending.OpId, BuildingID, Replay);
	TestEqual(TEXT("Failed local commit keeps journal"), Saves->GetCurrentSaveData()->GameData.PendingOperationReruns.Num(), 1);
	TestEqual(TEXT("Failed local commit keeps time"), Operations->GetRerunRemainingSeconds(BuildingID), 210.0f);
	TestEqual(TEXT("Failed local commit keeps ticket count"), Items->GetItemCount(EItemType::RerunTicket), 2);
	bool bLocalFailureCalled = false;
	bool bLocalFailureApplied = true;
	Operations->RequestUseRerunTicket(BuildingID, 1,
		UProjectOperationManager::FOnRerunTicketUsed::CreateLambda([&bLocalFailureCalled, &bLocalFailureApplied](bool bResult)
		{
			bLocalFailureCalled = true;
			bLocalFailureApplied = bResult;
		}));
	TestTrue(TEXT("Save-blocked local request completes with failure"), bLocalFailureCalled && !bLocalFailureApplied);
	TestEqual(TEXT("Save-blocked local request keeps ticket"), Items->GetItemCount(EItemType::RerunTicket), 2);
	TestEqual(TEXT("Save-blocked local request keeps time"), Operations->GetRerunRemainingSeconds(BuildingID), 210.0f);
	const USaveGame_GameData* FailureDisk = Cast<USaveGame_GameData>(UGameplayStatics::LoadGameFromSlot(SaveSlotName, 0));
	if (!TestNotNull(TEXT("Failed commit preserves disk save"), FailureDisk)) return false;
	TestEqual(TEXT("Disk retains unconfirmed journal"), FailureDisk->GameData.PendingOperationReruns.Num(), 1);
	TestEqual(TEXT("Disk does not gain time"), FailureDisk->GameData.OfficeDataMap.FindChecked(BuildingID).RerunRemainingSeconds, 210.0f);
	return true;
}


IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FCGROperationRerunAutoTest,
	"CGR.Production.OperationRerun.MultiAutoOffline",
	EAutomationTestFlags::ApplicationContextMask | EAutomationTestFlags::ProductFilter)

// 여러 장 사용 · 비운 동안 자동 재출시(벌이 좋은 회사부터) · 차감 빚 정산 · 접속 중 자동 재출시
bool FCGROperationRerunAutoTest::RunTest(const FString& Parameters)
{
	if (!FPaths::ProjectSavedDir().Contains(TEXT("Saved_OperationRerunTransaction")))
	{
		AddWarning(TEXT("Skipped: run with -saveddirsuffix=OperationRerunTransaction to isolate the writable fixture"));
		return true;
	}
	if (!TestTrue(TEXT("Engine is available"), GEngine != nullptr) ||
		!TestNull(TEXT("No playable game instance is active"), UCGGameInstance::GetInstance())) return false;
	const FString SaveSlotName(TEXT("GameSlot"));
	UGameplayStatics::DeleteGameInSlot(SaveSlotName, 0);

	UCGDevSettings* Settings = GetMutableDefault<UCGDevSettings>();
	const ECGBackendMode PreviousMode = Settings->BackendMode;
	const bool bPreviousWipe = Settings->bWipeSaveOnLaunch;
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
		UGameplayStatics::DeleteGameInSlot(SaveSlotName, 0);
		Settings->BackendMode = PreviousMode;
		Settings->bWipeSaveOnLaunch = bPreviousWipe;
	};

	constexpr int32 SlowID = 711;
	constexpr int32 FastID = 712;
	USaveGame_GameData* Seed = NewObject<USaveGame_GameData>(GetTransientPackage());
	Seed->GameData.bTutorialCompleted = true;
	Seed->GameData.OfflineLastSaveUtc = FDateTime::UtcNow();
	Seed->GameData.HQLevel = 4;
	const TArray<TPair<int32, float>> Specs = { TPair<int32, float>(SlowID, 10.0f), TPair<int32, float>(FastID, 30.0f) };
	for (const TPair<int32, float>& Spec : Specs)
	{
		FBuildingEntitySaveData Building;
		Building.BuildingIndex = Spec.Key;
		Building.BuildingData.CompanyType = ECompanyType::Game;
		Seed->GameData.Buildings.Add(Building);
		FOfficeSaveData& Office = Seed->GameData.OfficeDataMap.Add(Spec.Key);
		Office.StageProgress.CompanyType = ECompanyType::Game;
		Office.BestLaunch.ProjectName = FString::Printf(TEXT("RerunAuto%d"), Spec.Key);
		Office.BestLaunch.Industry = ECompanyType::Game;
		Office.BestLaunch.AverageRevenuePerSecond = Spec.Value;
		Office.BestLaunch.OperationSeconds = 60.0f;
	}
	Seed->GameData.ItemInventory.Add(EItemType::RerunTicket, 5);
	if (!TestTrue(TEXT("Fixture save is written"), UGameplayStatics::SaveGameToSlot(Seed, SaveSlotName, 0))) return false;

	Instance = NewObject<UCGGameInstance>(GEngine);
	Instance->InitializeStandalone();
	USaveLoadManager* Saves = Instance->GetSubsystem<USaveLoadManager>();
	UProjectOperationManager* Operations = Instance->GetSubsystem<UProjectOperationManager>();
	UItemInventoryManager* Items = Instance->GetSubsystem<UItemInventoryManager>();
	if (!TestTrue(TEXT("Subsystems exist"), Saves && Operations && Items) ||
		!TestTrue(TEXT("Fixture loads"), Saves->LoadGameData())) return false;
	if (!TestTrue(TEXT("Rerun is unlocked at HQ Lv.4"), Operations->IsRerunUnlocked())) return false;

	// 여러 장 ― 보유보다 많으면 못 쓰고, 한 번 상한은 보유와 MaxRerunTicketsPerOp 중 작은 값
	FText Reason;
	TestFalse(TEXT("Six tickets exceed five owned"), Operations->CanUseRerunTicket(SlowID, Reason, 6));
	TestEqual(TEXT("Max usable equals owned"), Operations->GetMaxUsableRerunTickets(SlowID), 5);
	TestTrue(TEXT("Preview scales with count"), FMath::IsNearlyEqual(
		Operations->GetRerunPreviewRevenue(SlowID, 2), 2.0 * Operations->GetRerunPreviewRevenue(SlowID, 1), 0.01));
	bool bApplied = false;
	Operations->RequestUseRerunTicket(SlowID, 2,
		UProjectOperationManager::FOnRerunTicketUsed::CreateLambda([&bApplied](bool bResult) { bApplied = bResult; }));
	TestTrue(TEXT("Two tickets apply"), bApplied);
	TestEqual(TEXT("Two tickets spent"), Items->GetItemCount(EItemType::RerunTicket), 3);
	TestEqual(TEXT("Two runs of time"), Operations->GetRerunRemainingSeconds(SlowID), 120.0f);
	TestTrue(TEXT("Running state"), Operations->GetRerunState(SlowID) == ERerunState::Running);
	TestTrue(TEXT("Idle state"), Operations->GetRerunState(FastID) == ERerunState::Idle);

	// 정렬 ― 초당 재출시 수익이 높은 회사가 먼저
	TArray<int32> Ranked;
	Operations->GetRerunBuildings(Ranked);
	TestTrue(TEXT("Higher earner is first"), Ranked.Num() == 2 && Ranked[0] == FastID);

	// 비운 동안 ― 전체 자동 켬, 느린 회사만 끔. 300초 동안 빠른 회사가 5장 필요하지만 3장뿐
	Operations->SetRerunAutoMasterEnabled(true);
	Operations->SetRerunAutoEnabled(SlowID, false);
	FOfflineGainsResult DryRun;
	if (!TestTrue(TEXT("Dry run computes"), Saves->ComputeOfflineGains(300.0f, false, DryRun))) return false;
	TestEqual(TEXT("Dry run plans the three owned tickets"), DryRun.RerunTicketsUsed, 3);
	TestEqual(TEXT("Dry run does not move time"), Operations->GetRerunRemainingSeconds(SlowID), 120.0f);
	TestEqual(TEXT("Dry run records no debt"), Saves->GetCurrentSaveData()->GameData.PendingOfflineRerunTickets, 0);
	FOfflineGainsResult Applied;
	if (!TestTrue(TEXT("Offline applies"), Saves->ComputeOfflineGains(300.0f, true, Applied))) return false;
	TestEqual(TEXT("Offline used three tickets"), Applied.RerunTicketsUsed, 3);
	TestEqual(TEXT("Debt recorded"), Saves->GetCurrentSaveData()->GameData.PendingOfflineRerunTickets, 3);
	TestEqual(TEXT("Manual rerun time spent"), Operations->GetRerunRemainingSeconds(SlowID), 0.0f);
	TestEqual(TEXT("Auto rerun time spent"), Operations->GetRerunRemainingSeconds(FastID), 0.0f);
	const FOfflineGainEntry* FastEntry = Applied.Entries.FindByPredicate(
		[](const FOfflineGainEntry& Entry) { return Entry.BuildingIndex == FastID; });
	TestTrue(TEXT("Report marks the rerun row"), FastEntry && FastEntry->bRerun && FastEntry->RerunTickets == 3);
	TestEqual(TEXT("Debt keeps tickets out of manual use"), Operations->GetMaxUsableRerunTickets(FastID), 0);

	// 빚 정산(로컬) ― 보유에서 빼고 빚을 비운다
	Operations->ProcessOfflineRerunDebt();
	TestEqual(TEXT("Debt deducted"), Items->GetItemCount(EItemType::RerunTicket), 0);
	TestEqual(TEXT("Debt cleared"), Saves->GetCurrentSaveData()->GameData.PendingOfflineRerunTickets, 0);

	// 접속 중 자동 ― 빠른 회사(켬)에만 1장, 느린 회사(끔)는 쓰지 않는다
	Items->AddItem(EItemType::RerunTicket, 2, /*bShouldSave=*/true);
	Operations->TickAutoRerun();
	TestEqual(TEXT("Auto uses one ticket"), Items->GetItemCount(EItemType::RerunTicket), 1);
	TestEqual(TEXT("Fast company resumed"), Operations->GetRerunRemainingSeconds(FastID), 60.0f);
	TestEqual(TEXT("Excluded company stays idle"), Operations->GetRerunRemainingSeconds(SlowID), 0.0f);
	Operations->SetRerunAutoMasterEnabled(false);
	Operations->SetRerunAutoEnabled(SlowID, true);
	Operations->TickAutoRerun();
	TestEqual(TEXT("Master off stops auto"), Items->GetItemCount(EItemType::RerunTicket), 1);
	return true;
}

#endif
