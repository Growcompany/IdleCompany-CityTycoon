#include "Manager/ProjectOperationManager.h"

#include "Core/CGGameInstance.h"
#include "Data/CloudEconomyData.h"
#include "Data/GameSaveData.h"
#include "Data/OperationAccelerationTransaction.h"
#include "Data/ShippedRecord.h"
#include "Dom/JsonObject.h"
#include "Enum/NotificationType.h"
#include "Global/CGDevSettings.h"
#include "Manager/CloudEconomySubsystem.h"
#include "Manager/FirebaseAuthSubsystem.h"
#include "Manager/ItemInventoryManager.h"
#include "Manager/LiveOpsSubsystem.h"
#include "Manager/MissionManagerSubsystem.h"
#include "Manager/ResourceItemManager.h"
#include "Manager/SaveLoadManager.h"
#include "Manager/TableManagerSubsystem.h"
#include "Manager/UIManagerSubsystem.h"
#include "TimerManager.h"
#include "Utils/OperationAccelerationRules.h"

namespace
{
	bool Credit(TMap<EResourceType, int64>& Bank, EResourceType Type, int64 Amount)
	{
		const int64 Before = Bank.FindRef(Type);
		if (Amount < 0 || Before < 0 || Before > MAX_int64 - Amount) return false;
		Bank.Add(Type, Before + Amount);
		return true;
	}

	// 서버와 클라가 같은 식을 쓰지만 부동소수 끝자리로 내림 경계가 1 갈릴 수 있다
	constexpr double ServerPayoutTolerance = 1.0;
}

double UProjectOperationManager::GetUndecayedOperationRate(const FOperationData& Operation) const
{
	const ULiveOpsSubsystem* LiveOps = GetGameInstance()->GetSubsystem<ULiveOpsSubsystem>();
	return static_cast<double>(Operation.BaseRevenuePerSecond) * Operation.GetTotalMultiplier()
		* GetBuildingIncomeMultiplier(Operation.BuildingID) * CalculateEmployeeStatBonus(Operation.BuildingID)
		* (LiveOps ? LiveOps->GetRevenueMultiplierNow() : 1.0f);
}

bool UProjectOperationManager::HasPendingServerAcceleration(int32 BuildingID) const
{
	if (ServerAccelerationsInFlight.Contains(BuildingID)) return true;
	USaveLoadManager* Save = GetGameInstance()->GetSubsystem<USaveLoadManager>();
	const USaveGame_GameData* Saved = Save ? Save->GetCurrentSaveData() : nullptr;
	return Saved && Saved->GameData.PendingOperationAccelerations.ContainsByPredicate(
		[BuildingID](const FOperationAccelerationTransaction& Entry) { return Entry.BuildingID == BuildingID; });
}

FOperationAccelerationQuote UProjectOperationManager::GetAccelerationQuote(int32 BuildingID, bool bAllRemaining) const
{
	FOperationAccelerationQuote Quote;
	Quote.BuildingID = BuildingID;
	const FOperationData* Operation = ActiveOperations.FindByPredicate([BuildingID](const FOperationData& Value)
	{
		return Value.BuildingID == BuildingID && Value.State == EOperationState::Operating;
	});
	if (!Operation) return Quote;
	Quote.OperationId = Operation->OperationId;
	Quote.Revision = Operation->AccelerationRevision;
	Quote.ElapsedSeconds = Operation->ElapsedTime;
	Quote.RemainingSeconds = FMath::Max(0.0, static_cast<double>(Operation->TotalOperationTime) - Operation->ElapsedTime);
	Quote.ProjectName = FText::FromString(Operation->ProjectName);
	Quote.Error = NSLOCTEXT("OperationAcceleration", "Unavailable", "가속 정보를 확인할 수 없습니다.");
	const UItemInventoryManager* Items = GetGameInstance()->GetSubsystem<UItemInventoryManager>();
	USaveLoadManager* Save = GetGameInstance()->GetSubsystem<USaveLoadManager>();
	const UTableManagerSubsystem* Tables = GetTableManager();
	FAccelerationTicketTable Ticket;
	if (!Items || !Save || !Tables || !Tables->GetAccelerationTicket(Ticket)) return Quote;
	Quote.TicketsOwned = Items->GetItemCount(EItemType::AccelerationTicket);
	Quote.TicketName = Ticket.DisplayName;
	const USaveGame_GameData* Saved = Save->GetCurrentSaveData();
	const FOfficeSaveData* Office = Saved ? Saved->GameData.OfficeDataMap.Find(BuildingID) : nullptr;
	if (!Office || !IsProjectType(Office->StageProgress.CompanyType) || !Operation->OperationId.IsValid() ||
		Operation->AccelerationRevision < 0 || Operation->AccelerationRevision == MAX_int32) return Quote;
	const OperationAccelerationRules::FWindow Window = OperationAccelerationRules::Quote(*Operation,
		Ticket.SecondsPerTicket, bAllRemaining, GetUndecayedOperationRate(*Operation), Operation->PendingPayout);
	if (!Window.bValid || static_cast<float>(Window.NewElapsed) <= Operation->ElapsedTime) return Quote;
	Quote.SecondsToAdvance = Window.Seconds;
	Quote.TicketsRequired = Window.TicketCost;
	Quote.Payout = Window.Payout;
	Quote.bCompletesOperation = Window.bCompletes;
	if (UCGDevSettings::IsServerEconomy())
	{
		if (HasPendingServerAcceleration(BuildingID))
		{
			Quote.Error = NSLOCTEXT("OperationAcceleration", "ServerProcessing", "가속을 처리하고 있습니다.");
			return Quote;
		}
		const UCloudEconomySubsystem* Cloud = GetGameInstance()->GetSubsystem<UCloudEconomySubsystem>();
		if (!Cloud || !Cloud->IsEconomyReady())
		{
			Quote.Error = NSLOCTEXT("OperationAcceleration", "ServerNotReady", "서버와 연결되면 사용할 수 있습니다.");
			return Quote;
		}
	}
	if (!Save->CanCommitEquipmentTransaction())
	{
		Quote.Error = NSLOCTEXT("OperationAcceleration", "SaveUnavailable", "저장 준비가 끝나면 사용할 수 있습니다.");
		return Quote;
	}
	if (Quote.TicketsOwned < Window.TicketCost)
	{
		Quote.Error = NSLOCTEXT("OperationAcceleration", "InsufficientTickets", "가속권이 부족합니다.");
		return Quote;
	}
	Quote.bCanUse = true;
	Quote.Error = FText::GetEmpty();
	return Quote;
}

bool UProjectOperationManager::TryAccelerateOperation(const FOperationAccelerationQuote& PresentedQuote,
	bool bAllRemaining, FText& OutError, int64* OutPayout)
{
	if (OutPayout) *OutPayout = 0;
	OutError = NSLOCTEXT("OperationAcceleration", "RefreshQuote", "운영 정보가 변경되었습니다. 다시 확인해 주세요.");
	if (bAccelerationInProgress || !PresentedQuote.bCanUse) return false;
	TGuardValue<bool> TransactionGuard(bAccelerationInProgress, true);
	const FOperationAccelerationQuote Current = GetAccelerationQuote(PresentedQuote.BuildingID, bAllRemaining);
	if (!Current.bCanUse)
	{
		if (!Current.Error.IsEmpty()) OutError = Current.Error;
		return false;
	}
	if (Current.OperationId != PresentedQuote.OperationId || Current.Revision != PresentedQuote.Revision ||
		Current.TicketsRequired > PresentedQuote.TicketsRequired) return false;
	const int32 Index = ActiveOperations.IndexOfByPredicate([&Current](const FOperationData& Value)
	{
		return Value.BuildingID == Current.BuildingID && Value.OperationId == Current.OperationId;
	});
	FAccelerationTicketTable Ticket;
	if (!ActiveOperations.IsValidIndex(Index) || !GetTableManager()->GetAccelerationTicket(Ticket)) return false;
	const FOperationData Before = ActiveOperations[Index];
	if (Before.AccelerationRevision != Current.Revision || Before.State != EOperationState::Operating) return false;
	const OperationAccelerationRules::FWindow Window = OperationAccelerationRules::Quote(Before,
		Ticket.SecondsPerTicket, bAllRemaining, GetUndecayedOperationRate(Before), Before.PendingPayout);
	if (!Window.bValid || Window.TicketCost > PresentedQuote.TicketsRequired) return false;

	if (UCGDevSettings::IsServerEconomy())
	{
		// 서버가 가속권을 차감하고 지급액을 확정한다 ― 화면에는 견적을 먼저 보여 주고 운영은 응답에서 확정한다
		if (!BeginServerAcceleration(Before, Window, bAllRemaining, OutError)) return false;
		if (OutPayout) *OutPayout = Window.Payout;
		OutError = FText::GetEmpty();
		return true;
	}

	if (!CommitAccelerationWindow(Index, Before, Window, Window.TicketCost, FString(), OutError)) return false;
	if (OutPayout) *OutPayout = Window.Payout;
	OutError = FText::GetEmpty();
	return true;
}

bool UProjectOperationManager::CommitAccelerationWindow(int32 Index, const FOperationData& Before,
	const OperationAccelerationRules::FWindow& Window, int32 TicketsToDeduct, const FString& JournalOpId, FText& OutError)
{
	USaveLoadManager* Save = GetGameInstance()->GetSubsystem<USaveLoadManager>();
	UItemInventoryManager* Items = GetGameInstance()->GetSubsystem<UItemInventoryManager>();
	UResourceItemManager* Resources = GetResourceItemManager();
	FGameSaveData Candidate;
	if (!Save || !Items || !Resources || !Save->BuildCurrentSnapshot(Candidate)) return false;
	FOfficeSaveData* Office = Candidate.OfficeDataMap.Find(Before.BuildingID);
	if (!ActiveOperations.IsValidIndex(Index) || !Office) return false;
	if (TicketsToDeduct > 0 && Candidate.ItemInventory.FindRef(EItemType::AccelerationTicket) < TicketsToDeduct) return false;
	FOperationData After = Before;
	After.ElapsedTime = static_cast<float>(Window.NewElapsed);
	if (After.ElapsedTime <= Before.ElapsedTime) return false;
	After.RemainingTime = FMath::Max(0.0f, After.TotalOperationTime - After.ElapsedTime);
	After.ActualRevenuePerSecond = CalculateCurrentOperationRate(After);
	if (!FMath::IsFinite(After.ActualRevenuePerSecond) || After.ActualRevenuePerSecond < 0.0f) return false;
	After.PendingPayout = Window.PendingAfter;
	After.TotalRevenueEarned += Window.GrossRevenue;
	if (!FMath::IsFinite(After.TotalRevenueEarned) || After.TotalRevenueEarned > 9007199254740991.0) return false;
	++After.AccelerationRevision;
	if (TicketsToDeduct > 0) Candidate.ItemInventory.FindOrAdd(EItemType::AccelerationTicket) -= TicketsToDeduct;
	if (!Credit(Candidate.ResourceBank, EResourceType::Money, Window.Payout)) return false;
	// 은행에 직접 더하므로 StoreRevenue 가 올리던 사업 매출(누적 매출·주간매출 누산분)을 같은 후보 스냅샷에 올린다.
	Resources->RecordRevenue(Candidate, Window.Payout);
	Office->RecordEarnedRevenue(Window.GrossRevenue);
	int64 StoredPayout = 0;
	if (Window.bCompletes)
	{
		After.State = EOperationState::Completed;
		const FProjectReportData Report = BuildReport(After, Office->StageProgress.CompanyType);
		if (!Credit(Candidate.ResourceBank, EResourceType::MarketCap, Report.MarketCapGained)) return false;
		if (!FMath::IsFinite(Office->StoredRevenue) || Office->StoredRevenue < 0.0f ||
			static_cast<double>(Office->StoredRevenue) > 9007199254740991.0) return false;
		StoredPayout = FMath::FloorToInt64(Office->StoredRevenue);
		if (!Credit(Candidate.ResourceBank, EResourceType::Money, StoredPayout)) return false;
		Resources->RecordRevenue(Candidate, StoredPayout);
		Office->StoredRevenue = 0.0f;
		Office->bHasActiveOperation = false;
		Office->CurrentOperation = FOperationData();
		Office->bHasPendingReport = true;
		Office->PendingReport = Report;
		if (FShippedProjectRecord* Shipped = ShippedProjectRecords::Find(Candidate.ShippedProjects,
			After.BuildingID, Report.CompanyType, After.ProjectNumber))
		{
			const int64 Revenue = FMath::RoundToInt64(After.TotalRevenueEarned);
			if (Shipped->CumulativeRevenue < 0 || Shipped->CumulativeRevenue > MAX_int64 - Revenue) return false;
			Shipped->CumulativeRevenue += Revenue;
		}
	}
	else
	{
		Office->bHasActiveOperation = true;
		Office->CurrentOperation = After;
	}
	if (!JournalOpId.IsEmpty())
	{
		// 확정과 저널 삭제를 같은 스냅샷에 싣는다 ― 둘이 갈리면 재시작 뒤 같은 가속을 다시 적용한다
		Candidate.PendingOperationAccelerations.RemoveAll(
			[&JournalOpId](const FOperationAccelerationTransaction& Entry) { return Entry.OpId == JournalOpId; });
	}
	const TMap<EResourceType, int64> OldResources = Resources->GetAllResources();
	if (!Save->CommitPreparedSnapshot(Candidate))
	{
		OutError = NSLOCTEXT("OperationAcceleration", "SaveFailed", "저장하지 못했습니다. 가속권은 사용되지 않았습니다.");
		return false;
	}
	// 저장 성공 뒤 모든 런타임 상태를 먼저 적용해 구독자가 중간 거래 상태를 보지 않게 한다.
	if (Save->IsSaveLockedForDevMode())
	{
		Save->GetCurrentSaveData()->GameData = Candidate;
	}
	Resources->SetAllResources(Candidate.ResourceBank, false);
	Items->SetAllItems(Candidate.ItemInventory, false);
	if (Window.bCompletes) ActiveOperations.RemoveAt(Index);
	else ActiveOperations[Index] = After;
	if (TicketsToDeduct > 0)
	{
		Items->OnItemChanged.Broadcast(EItemType::AccelerationTicket,
			Candidate.ItemInventory.FindRef(EItemType::AccelerationTicket), -TicketsToDeduct);
	}
	for (const TPair<EResourceType, int64>& Pair : Candidate.ResourceBank)
	{
		if (OldResources.FindRef(Pair.Key) != Pair.Value) Resources->OnResourceChanged.Broadcast(Pair.Key, Pair.Value);
	}
	if (Window.Payout > 0)
	{
		OnBuildingIncomeStreamed.Broadcast(After.BuildingID, Window.Payout);
		OnRevenueCollected.Broadcast(Window.Payout);
	}
	if (StoredPayout > 0)
	{
		OnRevenueCollected.Broadcast(StoredPayout);
		OnStoredRevenueCollected.Broadcast(StoredPayout);
		OnWarehouseUpdated.Broadcast(After.BuildingID, 0.0f, CalculateWarehouseCapacity(After.BuildingID));
	}
	if (Window.bCompletes)
	{
		if (UMissionManagerSubsystem* Missions = GetGameInstance()->GetSubsystem<UMissionManagerSubsystem>())
			Missions->NotifyProjectOperationCompleted();
		OnOperationCompleted.Broadcast(After.BuildingID, After);
	}
	else OnOperationUpdated.Broadcast(After.BuildingID, After);
	return true;
}

// ===== 서버 경제 (POST /operation/accelerate) =====

bool UProjectOperationManager::BeginServerAcceleration(const FOperationData& Before,
	const OperationAccelerationRules::FWindow& Window, bool bAllRemaining, FText& OutError)
{
	UGameInstance* GI = GetGameInstance();
	USaveLoadManager* Save = GI->GetSubsystem<USaveLoadManager>();
	UCloudEconomySubsystem* Cloud = GI->GetSubsystem<UCloudEconomySubsystem>();
	const UFirebaseAuthSubsystem* Auth = GI->GetSubsystem<UFirebaseAuthSubsystem>();
	const UItemInventoryManager* Items = GI->GetSubsystem<UItemInventoryManager>();
	if (!Save || !Cloud || !Auth || Auth->GetPid().IsEmpty() || !Cloud->IsEconomyReady())
	{
		OutError = NSLOCTEXT("OperationAcceleration", "ServerNotReady", "서버와 연결되면 사용할 수 있습니다.");
		return false;
	}
	if (!Items || Items->GetItemCount(EItemType::AccelerationTicket) < Window.TicketCost)
	{
		OutError = NSLOCTEXT("OperationAcceleration", "InsufficientTickets", "가속권이 부족합니다.");
		return false;
	}
	FOperationAccelerationTransaction Transaction;
	Transaction.OpId = FCloudEconomyData::MakeOpId();
	Transaction.Pid = Auth->GetPid();
	Transaction.BuildingID = Before.BuildingID;
	Transaction.OperationId = Before.OperationId;
	Transaction.Revision = Before.AccelerationRevision;
	Transaction.bAllRemaining = bAllRemaining;
	Transaction.Tickets = Window.TicketCost;
	// 견적 입력 그대로 ― 서버가 같은 식으로 다시 계산하고, 확정 때 이 값으로 같은 창을 재현한다
	Transaction.TotalSeconds = Before.TotalOperationTime;
	Transaction.ElapsedSeconds = Before.ElapsedTime;
	Transaction.HalfLifeFrac = Before.HalfLifeFrac;
	Transaction.Volatility = Before.Volatility;
	Transaction.UndecayedRate = GetUndecayedOperationRate(Before);
	Transaction.PendingPayout = Before.PendingPayout;

	FGameSaveData Snapshot;
	if (!Save->BuildCurrentSnapshot(Snapshot))
	{
		OutError = NSLOCTEXT("OperationAcceleration", "SaveUnavailable", "저장 준비가 끝나면 사용할 수 있습니다.");
		return false;
	}
	Snapshot.PendingOperationAccelerations.Add(Transaction);
	if (!Save->CommitPreparedSnapshot(Snapshot))
	{
		OutError = NSLOCTEXT("OperationAcceleration", "SaveFailed", "저장하지 못했습니다. 가속권은 사용되지 않았습니다.");
		return false;
	}
	if (Save->IsSaveLockedForDevMode())
	{
		Save->GetCurrentSaveData()->GameData = Snapshot;
	}
	UE_LOG(LogTemp, Log, TEXT("[OperationAcceleration] server request op=%s building=%d tickets=%d quote=%lld"),
		*Transaction.OpId.Left(8), Transaction.BuildingID, Transaction.Tickets, Window.Payout);
	DispatchServerAcceleration(Transaction);
	return true;
}

void UProjectOperationManager::DispatchServerAcceleration(const FOperationAccelerationTransaction& Transaction)
{
	UCloudEconomySubsystem* Cloud = GetGameInstance()->GetSubsystem<UCloudEconomySubsystem>();
	if (!Cloud) return;
	ServerAccelerationsInFlight.Add(Transaction.BuildingID);
	const FString OpId = Transaction.OpId;
	const int32 BuildingID = Transaction.BuildingID;
	Cloud->RequestOperationAcceleration(Transaction, UCloudEconomySubsystem::FOnCloudOp::CreateWeakLambda(this,
		[this, OpId, BuildingID](const FCloudOpResult& Result)
		{
			FinishServerAcceleration(OpId, BuildingID, Result);
		}));
}

void UProjectOperationManager::FinishServerAcceleration(const FString& OpId, int32 BuildingID, const FCloudOpResult& Result)
{
	ServerAccelerationsInFlight.Remove(BuildingID);
	USaveLoadManager* Save = GetGameInstance()->GetSubsystem<USaveLoadManager>();
	const USaveGame_GameData* Saved = Save ? Save->GetCurrentSaveData() : nullptr;
	const FOperationAccelerationTransaction* Found = Saved ? Saved->GameData.PendingOperationAccelerations.FindByPredicate(
		[&OpId](const FOperationAccelerationTransaction& Entry) { return Entry.OpId == OpId; }) : nullptr;
	if (!Found)
	{
		UE_LOG(LogTemp, Error, TEXT("[OperationAcceleration] journal missing for op=%s"), *OpId.Left(8));
		return;
	}
	const FOperationAccelerationTransaction Transaction = *Found;

	// 서버가 처리했는지 모르는 실패 ― 저널을 남기고 같은 opId 로 다시 보낸다(리플레이가 이중 차감을 막는다)
	const bool bUnresolved = !Result.bOk && (Result.HttpStatus == 0 || Result.HttpStatus == 401 ||
		Result.HttpStatus == 403 || Result.HttpStatus == 408 || Result.HttpStatus == 429 || Result.HttpStatus >= 500);
	if (bUnresolved)
	{
		ScheduleServerAccelerationRetry();
		return;
	}
	if (!Result.bOk)
	{
		// 서버가 차감하지 않았다고 확정했다(장수 불일치·가속권 부족·이미 가속한 리비전)
		UE_LOG(LogTemp, Error, TEXT("[OperationAcceleration] server rejected op=%s code=%s http=%d msg=%s"),
			*OpId.Left(8), *Result.Code.ToString(), Result.HttpStatus, *Result.Message);
		RemoveServerAccelerationJournal(OpId);
		if (UUIManagerSubsystem* UIMgr = GetGameInstance()->GetSubsystem<UUIManagerSubsystem>())
		{
			UIMgr->ShowRejectNotification(UCloudEconomySubsystem::ShouldKeepShortfallText(Result.Code)
				? NSLOCTEXT("OperationAcceleration", "InsufficientTickets", "가속권이 부족합니다.")
				: NSLOCTEXT("OperationAcceleration", "ServerRejected", "가속하지 못했습니다. 가속권은 사용되지 않았습니다."),
				0.4f, ENotificationType::Warning);
		}
		// 가속 버튼이 다시 켜지도록 현재 운영을 그대로 알린다
		if (const FOperationData* Operation = ActiveOperations.FindByPredicate(
			[BuildingID](const FOperationData& Value) { return Value.BuildingID == BuildingID; }))
		{
			OnOperationUpdated.Broadcast(BuildingID, *Operation);
		}
		return;
	}
	ServerAccelerationRetryAttempt = 0;
	ApplyServerAcceleration(Transaction, Result);
}

void UProjectOperationManager::ApplyServerAcceleration(const FOperationAccelerationTransaction& Transaction,
	const FCloudOpResult& Result)
{
	const int32 Index = ActiveOperations.IndexOfByPredicate([&Transaction](const FOperationData& Value)
	{
		return Value.BuildingID == Transaction.BuildingID && Value.OperationId == Transaction.OperationId;
	});
	FAccelerationTicketTable Ticket;
	if (!ActiveOperations.IsValidIndex(Index) || ActiveOperations[Index].AccelerationRevision != Transaction.Revision ||
		ActiveOperations[Index].State != EOperationState::Operating || !GetTableManager()->GetAccelerationTicket(Ticket))
	{
		// 서버는 차감을 확정했는데 운영이 그 사이 끝났거나 바뀌었다 ― 같은 가속을 다른 운영에 쓰지 않는다
		UE_LOG(LogTemp, Error, TEXT("[OperationAcceleration] operation changed before server confirm op=%s building=%d; not applied"),
			*Transaction.OpId.Left(8), Transaction.BuildingID);
		RemoveServerAccelerationJournal(Transaction.OpId);
		return;
	}
	const FOperationData Before = ActiveOperations[Index];
	// 진행이 없었으면 요청 때의 경과로 같은 창을 재현한다(서버 지급액도 이 입력으로 계산됐다). 응답을 기다리는 동안(재시도 대기·재시작)
	// 오프라인 정산 등으로 운영이 진행했으면 지금 위치에서 다시 견적한다 ― 그 구간은 이미 지급됐다
	const OperationAccelerationRules::FConfirmWindow Confirm = OperationAccelerationRules::ConfirmWindow(Before,
		Ticket.SecondsPerTicket, Transaction.bAllRemaining, Transaction.Tickets, Transaction.ElapsedSeconds,
		Transaction.UndecayedRate, Transaction.PendingPayout, GetUndecayedOperationRate(Before));
	OperationAccelerationRules::FWindow Window = Confirm.Window;
	if (!Window.bValid || Window.NewElapsed <= static_cast<double>(Before.ElapsedTime))
	{
		UE_LOG(LogTemp, Error, TEXT("[OperationAcceleration] no applicable window op=%s requoted=%d tickets=%d; not applied"),
			*Transaction.OpId.Left(8), Confirm.bRequoted ? 1 : 0, Transaction.Tickets);
		RemoveServerAccelerationJournal(Transaction.OpId);
		return;
	}
	if (Confirm.bRequoted)
	{
		UE_LOG(LogTemp, Warning, TEXT("[OperationAcceleration] operation progressed while awaiting op=%s (%.1f -> %.1f); window requoted from now, server payout not compared"),
			*Transaction.OpId.Left(8), Transaction.ElapsedSeconds, Before.ElapsedTime);
	}
	else
	{
		if (Window.TicketCost != Transaction.Tickets)
		{
			UE_LOG(LogTemp, Warning, TEXT("[OperationAcceleration] ticket count drift op=%s local=%d server=%d"),
				*Transaction.OpId.Left(8), Window.TicketCost, Transaction.Tickets);
		}
		double ServerPayout = -1.0;
		double ServerPendingAfter = -1.0;
		if (Result.Result.IsValid())
		{
			Result.Result->TryGetNumberField(TEXT("payout"), ServerPayout);
			Result.Result->TryGetNumberField(TEXT("pendingAfter"), ServerPendingAfter);
		}
		if (FMath::IsFinite(ServerPayout) && ServerPayout >= 0.0 && ServerPayout <= 9007199254740991.0 &&
			FMath::Abs(ServerPayout - static_cast<double>(Window.Payout)) <= ServerPayoutTolerance &&
			FMath::IsFinite(ServerPendingAfter) && ServerPendingAfter >= 0.0 && ServerPendingAfter < 1.0)
		{
			Window.Payout = static_cast<int64>(ServerPayout);
			Window.PendingAfter = ServerPendingAfter;
		}
		else
		{
			UE_LOG(LogTemp, Error, TEXT("[OperationAcceleration] server payout %.0f does not match local quote %lld op=%s; local quote used"),
				ServerPayout, Window.Payout, *Transaction.OpId.Left(8));
		}
	}
	FText Error;
	if (!CommitAccelerationWindow(Index, Before, Window, /*TicketsToDeduct=*/0, Transaction.OpId, Error))
	{
		// 서버는 확정했다 ― 저장이 되면 같은 opId 리플레이로 다시 적용한다
		UE_LOG(LogTemp, Error, TEXT("[OperationAcceleration] local commit failed after server confirm op=%s"), *Transaction.OpId.Left(8));
		ScheduleServerAccelerationRetry();
		return;
	}
	UE_LOG(LogTemp, Log, TEXT("[OperationAcceleration] server confirmed op=%s payout=%lld completes=%d"),
		*Transaction.OpId.Left(8), Window.Payout, Window.bCompletes ? 1 : 0);
}

void UProjectOperationManager::RemoveServerAccelerationJournal(const FString& OpId)
{
	USaveLoadManager* Save = GetGameInstance()->GetSubsystem<USaveLoadManager>();
	USaveGame_GameData* Saved = Save ? Save->GetCurrentSaveData() : nullptr;
	if (!Saved) return;
	const int32 Removed = Saved->GameData.PendingOperationAccelerations.RemoveAll(
		[&OpId](const FOperationAccelerationTransaction& Entry) { return Entry.OpId == OpId; });
	if (Removed > 0) Save->RequestDeferredSave();
}

void UProjectOperationManager::ResumePendingServerAccelerations()
{
	if (!UCGDevSettings::IsServerEconomy()) return;
	// 경제가 잠겨 있으면(쓰기 영구 거절 포함) 보내 봐야 요청 전에 거절돼 같은 재시도 예약만 되풀이한다 ―
	// 잠금이 풀리는 순간 UCloudEconomySubsystem::ResumePendingJournals 가 다시 부른다
	const UCloudEconomySubsystem* Cloud = GetGameInstance()->GetSubsystem<UCloudEconomySubsystem>();
	if (!Cloud || !Cloud->IsEconomyReady()) return;
	USaveLoadManager* Save = GetGameInstance()->GetSubsystem<USaveLoadManager>();
	const USaveGame_GameData* Saved = Save ? Save->GetCurrentSaveData() : nullptr;
	if (!Saved) return;
	const TArray<FOperationAccelerationTransaction> Pending = Saved->GameData.PendingOperationAccelerations;
	for (const FOperationAccelerationTransaction& Transaction : Pending)
	{
		if (!ServerAccelerationsInFlight.Contains(Transaction.BuildingID))
		{
			DispatchServerAcceleration(Transaction);
		}
	}
}

void UProjectOperationManager::ScheduleServerAccelerationRetry()
{
	ServerAccelerationRetryAttempt = FMath::Min(ServerAccelerationRetryAttempt + 1, 4);
	const float DelaySeconds = ServerAccelerationRetryAttempt == 1 ? 5.0f : ServerAccelerationRetryAttempt == 2 ? 10.0f
		: ServerAccelerationRetryAttempt == 3 ? 30.0f : 60.0f;
	UE_LOG(LogTemp, Warning, TEXT("[OperationAcceleration] server acceleration unresolved; retry in %.0fs"), DelaySeconds);
	GetGameInstance()->GetTimerManager().SetTimer(ServerAccelerationRetryTimer, this,
		&UProjectOperationManager::ResumePendingServerAccelerations, DelaySeconds, false);
}
