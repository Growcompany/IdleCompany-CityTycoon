#include "Manager/ProjectOperationManager.h"

#include "Data/CloudCommerceRules.h"
#include "Data/CloudEconomyData.h"
#include "Data/GameSaveData.h"
#include "Data/OperationRerunTransaction.h"
#include "Engine/GameInstance.h"
#include "Core/CGGameInstance.h"
#include "Global/CGDevSettings.h"
#include "Manager/CloudEconomySubsystem.h"
#include "Manager/FirebaseAuthSubsystem.h"
#include "Manager/ItemInventoryManager.h"
#include "Manager/SaveLoadManager.h"
#include "Utils/CGTimerUtils.h"
#include "TimerManager.h"

void UProjectOperationManager::RequestUseRerunTicket(int32 BuildingID, int32 Count, FOnRerunTicketUsed Done)
{
	FText Reason;
	const FBestLaunchRecord* Record = GetBestLaunchRecord(BuildingID);
	if (!Record || Count < 1 || Count > MaxRerunTicketsPerOp || !CanUseRerunTicket(BuildingID, Reason, Count))
	{
		Done.ExecuteIfBound(false);
		return;
	}
	// 출시 최고 기록은 요청 뒤 바뀔 수 있으므로 구매한 시간을 지금 고정한다.
	const float AddedSeconds = Record->OperationSeconds * static_cast<float>(Count);
	if (UCGDevSettings::IsServerEconomy())
	{
		if (!BeginServerRerun(BuildingID, AddedSeconds, Count, Done))
		{
			Done.ExecuteIfBound(false);
		}
		return;
	}
	Done.ExecuteIfBound(CommitRerunTicket(BuildingID, AddedSeconds, Count, /*bConsumeLocalTicket=*/true, FString()));
}

bool UProjectOperationManager::CommitRerunTicket(int32 BuildingID, float AddedSeconds, int32 TicketCount,
	bool bConsumeLocalTicket, const FString& JournalOpId)
{
	// BuildingID == INDEX_NONE 은 자리를 비운 동안 이미 돌린 재출시의 차감 ― 시간은 더하지 않는다
	const bool bSettlement = BuildingID == INDEX_NONE;
	USaveLoadManager* Save = GetGameInstance()->GetSubsystem<USaveLoadManager>();
	UItemInventoryManager* Items = GetGameInstance()->GetSubsystem<UItemInventoryManager>();
	FGameSaveData Candidate;
	if (!Save || !Items || TicketCount < 1 || !FMath::IsFinite(AddedSeconds) || AddedSeconds < 0.0f ||
		(!bSettlement && AddedSeconds <= 0.0f) || !Save->BuildCurrentSnapshot(Candidate)) return false;
	FOfficeSaveData* Office = bSettlement ? nullptr : Candidate.OfficeDataMap.Find(BuildingID);
	if (!bSettlement && (!Office || !FMath::IsFinite(Office->RerunRemainingSeconds) || Office->RerunRemainingSeconds < 0.0f ||
		static_cast<double>(Office->RerunRemainingSeconds) + AddedSeconds > TNumericLimits<float>::Max())) return false;
	if (bConsumeLocalTicket)
	{
		if (Candidate.ItemInventory.FindRef(EItemType::RerunTicket) < TicketCount) return false;
		Candidate.ItemInventory.FindOrAdd(EItemType::RerunTicket) -= TicketCount;
	}
	else
	{
		const int32 Removed = Candidate.PendingOperationReruns.RemoveAll(
			[&JournalOpId, BuildingID, AddedSeconds, TicketCount](const FOperationRerunTransaction& Entry)
			{
				return Entry.OpId == JournalOpId && Entry.BuildingID == BuildingID && Entry.AddedSeconds == AddedSeconds
					&& Entry.TicketCount == TicketCount;
			});
		if (JournalOpId.IsEmpty() || Removed != 1) return false;
	}
	if (Office)
	{
		Office->RerunRemainingSeconds += AddedSeconds;
	}
	if (!Save->CommitPreparedSnapshot(Candidate)) return false;
	if (bConsumeLocalTicket)
	{
		Items->SetAllItems(Candidate.ItemInventory, false);
		Items->OnItemChanged.Broadcast(EItemType::RerunTicket,
			Candidate.ItemInventory.FindRef(EItemType::RerunTicket), -TicketCount);
	}
	if (!bSettlement)
	{
		OnExpectedRevenueChanged.Broadcast(BuildingID, GetBuildingDisplayNetPerSec(BuildingID));
		OnRerunChanged.Broadcast(BuildingID);
	}
	UE_LOG(LogTemp, Log, TEXT("[ProjectOperationManager] rerun committed building=%d tickets=%d seconds=%.0f remaining=%.0f"),
		BuildingID, TicketCount, AddedSeconds, bSettlement ? 0.0f : GetRerunRemainingSeconds(BuildingID));
	return true;
}

void UProjectOperationManager::ProcessOfflineRerunDebt()
{
	USaveLoadManager* Save = GetGameInstance()->GetSubsystem<USaveLoadManager>();
	const USaveGame_GameData* Saved = Save ? Save->GetCurrentSaveData() : nullptr;
	const UCGGameInstance* GI = Cast<UCGGameInstance>(GetGameInstance());
	if (!Saved || Saved->GameData.PendingOfflineRerunTickets <= 0 || !GI || GI->IsVisitMode()) return;
	const int32 Owed = Saved->GameData.PendingOfflineRerunTickets;
	if (!UCGDevSettings::IsServerEconomy())
	{
		UItemInventoryManager* Items = GetGameInstance()->GetSubsystem<UItemInventoryManager>();
		FGameSaveData Candidate;
		if (!Items || !Save->BuildCurrentSnapshot(Candidate)) return;
		const int32 Taken = FMath::Clamp(Owed, 0, Candidate.ItemInventory.FindRef(EItemType::RerunTicket));
		Candidate.ItemInventory.FindOrAdd(EItemType::RerunTicket) -= Taken;
		Candidate.PendingOfflineRerunTickets = 0;
		if (!Save->CommitPreparedSnapshot(Candidate)) return;
		Items->SetAllItems(Candidate.ItemInventory, false);
		Items->OnItemChanged.Broadcast(EItemType::RerunTicket, Candidate.ItemInventory.FindRef(EItemType::RerunTicket), -Taken);
		return;
	}
	if (HasPendingServerRerun(INDEX_NONE)) return;
	UCloudEconomySubsystem* Cloud = GetGameInstance()->GetSubsystem<UCloudEconomySubsystem>();
	const UFirebaseAuthSubsystem* Auth = GetGameInstance()->GetSubsystem<UFirebaseAuthSubsystem>();
	if (!Cloud || !Auth || Auth->GetPid().IsEmpty() || !Cloud->IsEconomyReady()) return;
	FOperationRerunTransaction Transaction;
	Transaction.OpId = FCloudEconomyData::MakeOpId();
	Transaction.Pid = Auth->GetPid();
	Transaction.BuildingID = INDEX_NONE;
	Transaction.AddedSeconds = 0.0f;
	Transaction.TicketCount = FMath::Min(Owed, MaxRerunTicketsPerOp);
	// 저널 추가와 빚 차감을 한 스냅샷에 ― 응답 전에 꺼져도 같은 opId 로 다시 보낸다
	FGameSaveData Snapshot;
	if (!Save->BuildCurrentSnapshot(Snapshot)) return;
	Snapshot.PendingOperationReruns.Add(Transaction);
	Snapshot.PendingOfflineRerunTickets = Owed - Transaction.TicketCount;
	if (!Save->CommitPreparedSnapshot(Snapshot)) return;
	DispatchServerRerun(Transaction);
}

bool UProjectOperationManager::HasPendingServerRerun(int32 BuildingID) const
{
	if (ServerRerunsInFlight.Contains(BuildingID)) return true;
	USaveLoadManager* Save = GetGameInstance()->GetSubsystem<USaveLoadManager>();
	const USaveGame_GameData* Saved = Save ? Save->GetCurrentSaveData() : nullptr;
	return Saved && Saved->GameData.PendingOperationReruns.ContainsByPredicate(
		[BuildingID](const FOperationRerunTransaction& Entry) { return Entry.BuildingID == BuildingID; });
}

bool UProjectOperationManager::BeginServerRerun(int32 BuildingID, float AddedSeconds, int32 TicketCount, FOnRerunTicketUsed Done)
{
	UGameInstance* GI = GetGameInstance();
	USaveLoadManager* Save = GI->GetSubsystem<USaveLoadManager>();
	UCloudEconomySubsystem* Cloud = GI->GetSubsystem<UCloudEconomySubsystem>();
	const UFirebaseAuthSubsystem* Auth = GI->GetSubsystem<UFirebaseAuthSubsystem>();
	if (!Save || !Cloud || !Auth || Auth->GetPid().IsEmpty() || !Cloud->IsEconomyReady() ||
		HasPendingServerRerun(BuildingID)) return false;
	FOperationRerunTransaction Transaction;
	Transaction.OpId = FCloudEconomyData::MakeOpId();
	Transaction.Pid = Auth->GetPid();
	Transaction.BuildingID = BuildingID;
	Transaction.AddedSeconds = AddedSeconds;
	Transaction.TicketCount = TicketCount;
	FGameSaveData Snapshot;
	if (!Save->BuildCurrentSnapshot(Snapshot)) return false;
	Snapshot.PendingOperationReruns.Add(Transaction);
	if (!Save->CommitPreparedSnapshot(Snapshot)) return false;
	ServerRerunCallbacks.Add(Transaction.OpId, MoveTemp(Done));
	DispatchServerRerun(Transaction);
	return true;
}

void UProjectOperationManager::DispatchServerRerun(const FOperationRerunTransaction& Transaction)
{
	UCloudEconomySubsystem* Cloud = GetGameInstance()->GetSubsystem<UCloudEconomySubsystem>();
	if (!Cloud || ServerRerunsInFlight.Contains(Transaction.BuildingID)) return;
	ServerRerunsInFlight.Add(Transaction.BuildingID);
	Cloud->RequestOperationRerun(Transaction, UCloudEconomySubsystem::FOnCloudOp::CreateWeakLambda(this,
		[this, OpId = Transaction.OpId, BuildingID = Transaction.BuildingID](const FCloudOpResult& Result)
		{
			FinishServerRerun(OpId, BuildingID, Result);
		}));
}

void UProjectOperationManager::FinishServerRerun(const FString& OpId, int32 BuildingID, const FCloudOpResult& Result)
{
	ServerRerunsInFlight.Remove(BuildingID);
	USaveLoadManager* Save = GetGameInstance()->GetSubsystem<USaveLoadManager>();
	const USaveGame_GameData* Saved = Save ? Save->GetCurrentSaveData() : nullptr;
	if (!Saved)
	{
		ScheduleServerRerunRetry();
		return;
	}
	const FOperationRerunTransaction* Found = Saved->GameData.PendingOperationReruns.FindByPredicate(
		[&OpId](const FOperationRerunTransaction& Entry) { return Entry.OpId == OpId; });
	if (!Found) return; // 이미 확정한 요청의 늦은 응답
	const FOperationRerunTransaction Transaction = *Found;
	switch (FCloudCommerceRules::Classify(Result))
	{
	case ECloudOpResolution::Unresolved:
		ScheduleServerRerunRetry();
		return;
	case ECloudOpResolution::Rejected:
		if (!RemoveServerRerunJournal(OpId))
		{
			ScheduleServerRerunRetry();
			return;
		}
		UE_LOG(LogTemp, Warning, TEXT("[ProjectOperationManager] rerun rejected op=%s code=%s http=%d"),
			*OpId.Left(8), *Result.Code.ToString(), Result.HttpStatus);
		CompleteServerRerun(OpId, false);
		return;
	case ECloudOpResolution::Succeeded:
		if (!CommitRerunTicket(BuildingID, Transaction.AddedSeconds, Transaction.TicketCount, /*bConsumeLocalTicket=*/false, OpId))
		{
			ScheduleServerRerunRetry();
			return;
		}
		ServerRerunRetryAttempt = 0;
		CompleteServerRerun(OpId, true);
		return;
	}
}

bool UProjectOperationManager::RemoveServerRerunJournal(const FString& OpId)
{
	USaveLoadManager* Save = GetGameInstance()->GetSubsystem<USaveLoadManager>();
	FGameSaveData Candidate;
	if (!Save || !Save->BuildCurrentSnapshot(Candidate)) return false;
	const int32 Removed = Candidate.PendingOperationReruns.RemoveAll(
		[&OpId](const FOperationRerunTransaction& Entry) { return Entry.OpId == OpId; });
	return Removed == 1 && Save->CommitPreparedSnapshot(Candidate);
}

void UProjectOperationManager::CompleteServerRerun(const FString& OpId, bool bApplied)
{
	if (FOnRerunTicketUsed* Done = ServerRerunCallbacks.Find(OpId))
	{
		FOnRerunTicketUsed Callback = MoveTemp(*Done);
		ServerRerunCallbacks.Remove(OpId);
		Callback.ExecuteIfBound(bApplied);
	}
}

void UProjectOperationManager::ResumePendingServerReruns()
{
	if (!UCGDevSettings::IsServerEconomy()) return;
	const UCloudEconomySubsystem* Cloud = GetGameInstance()->GetSubsystem<UCloudEconomySubsystem>();
	USaveLoadManager* Save = GetGameInstance()->GetSubsystem<USaveLoadManager>();
	const USaveGame_GameData* Saved = Save ? Save->GetCurrentSaveData() : nullptr;
	if (!Cloud || !Cloud->IsEconomyReady() || !Saved) return;
	const TArray<FOperationRerunTransaction> Pending = Saved->GameData.PendingOperationReruns;
	for (const FOperationRerunTransaction& Transaction : Pending)
	{
		if (!ServerRerunsInFlight.Contains(Transaction.BuildingID)) DispatchServerRerun(Transaction);
	}
}

void UProjectOperationManager::ScheduleServerRerunRetry()
{
	ServerRerunRetryAttempt = FMath::Min(ServerRerunRetryAttempt + 1, 4);
	const float DelaySeconds = FCloudCommerceRules::RetryDelaySeconds(ServerRerunRetryAttempt);
	UE_LOG(LogTemp, Warning, TEXT("[ProjectOperationManager] rerun unresolved; retry in %.0fs"), DelaySeconds);
	if (FTimerManager* Timers = CGTimer::GetLive(GetGameInstance()))
	{
		Timers->SetTimer(ServerRerunRetryTimer, this, &UProjectOperationManager::ResumePendingServerReruns,
			DelaySeconds, false);
	}
}
