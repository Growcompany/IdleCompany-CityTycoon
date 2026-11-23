#include "Manager/ShopManagerSubsystem.h"
#include "Utils/CGTimerUtils.h"
#include "Manager/TableManagerSubsystem.h"
#include "Manager/ResourceItemManager.h"
#include "Manager/ItemInventoryManager.h"
#include "Manager/RecruitmentManagerSubsystem.h"
#include "Manager/SaveLoadManager.h"
#include "Manager/GameClockSubsystem.h"
#include "Data/GameClockRules.h"
#include "Manager/QuestSubsystem.h"
#include "Manager/CloudEconomySubsystem.h"
#include "Manager/FirebaseAuthSubsystem.h"
#include "Data/CloudCommerceRules.h"
#include "Data/GameSaveData.h"
#include "Global/CGDevSettings.h"
#include "Table/ShopItemTable.h"
#include "Utils/EquipmentTicketShopRules.h"
#include "Engine/GameInstance.h"
#include "TimerManager.h"

namespace
{
	// 장비권 기간 키도 서버 시간 권위를 따른다(무효 시 로컬 UTC 폴백은 상점만 허용)
	FDateTime ClockUtcNow(UGameInstance* GI)
	{
		const UGameClockSubsystem* Clock = GI ? GI->GetSubsystem<UGameClockSubsystem>() : nullptr;
		return Clock ? FDateTime::FromUnixTimestamp(Clock->GetServerNowUnix()) : FDateTime::UtcNow();
	}
}

bool UShopManagerSubsystem::PurchaseItem(FName RowName)
{
	if (UCGDevSettings::IsServerEconomy())
	{
		// 서버 경제의 지갑·인벤토리·한도는 서버가 정한다 ― 기기에서 바로 사면 다음 동기화가 지급을 지운다
		UE_LOG(LogTemp, Error, TEXT("[ShopManager] PurchaseItem 은 로컬 경제 전용 ― 서버 경제는 RequestPurchase 를 쓸 것 (%s)"),
			*RowName.ToString());
		return false;
	}
	if (bTicketPurchaseExecuting) return false;
	UTableManagerSubsystem* TableMgr = GetGameInstance()->GetSubsystem<UTableManagerSubsystem>();
	if (!TableMgr)
	{
		return false;
	}

	FShopItemTable Row;
	if (!TableMgr->GetShopItemRow(RowName, Row))
	{
		return false;
	}
	if (!TableMgr->IsShopRowUnlocked(Row))
	{
		UE_LOG(LogTemp, Warning, TEXT("[ShopManager] Purchase blocked - item locked: %s"), *RowName.ToString());
		return false;
	}

    if (EquipmentTicketShopRules::IsTicket(Row.Item))
    {
        FEquipmentTicketShopRequest Request;
        FEquipmentTicketShopQuote Quote;
        FName Error;
        return PrepareEquipmentTicketPurchase(RowName, Request, Quote, Error) && PurchaseEquipmentTickets(Request).bCommitted;
    }
    // 번들은 Item 이 None 이고 BundleItems 가 내용물을 들고 있다
    if (Row.Item == EItemType::None && !Row.IsBundle()) return false;
    CheckAndPerformResets();

	// 한도 검증
	if (Row.LimitCount > 0 && ShopData.PurchaseCounts.FindRef(RowName) >= Row.LimitCount)
	{
		UE_LOG(LogTemp, Warning, TEXT("[ShopManager] Purchase blocked - limit reached: %s"), *RowName.ToString());
		return false;
	}

	// 재화 차감 (가챠 패턴: 차감은 bShouldSave=false, 마지막에 통합 세이브 1회)
	UResourceItemManager* ResourceMgr = GetGameInstance()->GetSubsystem<UResourceItemManager>();
	URecruitmentManagerSubsystem* RecruitMgr = GetGameInstance()->GetSubsystem<URecruitmentManagerSubsystem>();

	switch (Row.Currency)
	{
	case EShopCurrency::Money:
		if (!ResourceMgr || !ResourceMgr->HasResource(EResourceType::Money, Row.Price))
		{
			return false;
		}
		ResourceMgr->SpendResource(EResourceType::Money, Row.Price, false);
		break;

	case EShopCurrency::Diamond:
		if (!ResourceMgr || !ResourceMgr->HasResource(EResourceType::Diamond, Row.Price))
		{
			return false;
		}
		ResourceMgr->SpendResource(EResourceType::Diamond, Row.Price, false);
		break;

	case EShopCurrency::Mileage:
		if (!RecruitMgr || !RecruitMgr->SpendMileage(static_cast<int32>(Row.Price), false))
		{
			return false;
		}
		break;

	default:
		return false;
	}

	// 지급 — 번들이면 구성품 전부, 단일이면 한 칸 (세이브는 아래에서 1회)
	if (UItemInventoryManager* ItemMgr = GetGameInstance()->GetSubsystem<UItemInventoryManager>())
	{
		for (const FShopBundleEntry& Grant : Row.GetGrantEntries())
		{
			if (Grant.Item != EItemType::None && Grant.Quantity > 0)
			{
				ItemMgr->AddItem(Grant.Item, Grant.Quantity, false);
			}
		}
	}

	if (Row.LimitCount > 0)
	{
		ShopData.PurchaseCounts.FindOrAdd(RowName) += 1;
	}

	if (UQuestSubsystem* QuestMgr = GetGameInstance()->GetSubsystem<UQuestSubsystem>()) QuestMgr->ReportCounter(EQuestCounter::ShopPurchase, 1);

	OnShopStockChanged.Broadcast();
	SaveGameData();

	UE_LOG(LogTemp, Log, TEXT("[ShopManager] Purchased %s (item=%d x%d)"), *RowName.ToString(), (int32)Row.Item, Row.Quantity);
	return true;
}

bool UShopManagerSubsystem::QuoteEquipmentTickets(FName RowName, FEquipmentTicketShopQuote& OutQuote, FName& OutError) const
{
    OutQuote = FEquipmentTicketShopQuote();
    OutError = NAME_None;
    const UTableManagerSubsystem* Tables = GetGameInstance()->GetSubsystem<UTableManagerSubsystem>();
    const UResourceItemManager* Resources = GetGameInstance()->GetSubsystem<UResourceItemManager>();
    FShopItemTable Row;
    if (!Tables || !Resources)
    {
        OutError = TEXT("StateNotReady");
        return false;
    }
    if (!Tables->GetShopItemRow(RowName, Row))
    {
        OutError = TEXT("InvalidProduct");
        return false;
    }
    if (!EquipmentTicketShopRules::ValidateRow(RowName, Row, OutError)) return false;
    OutQuote.RowName = RowName;
    OutQuote.Item = Row.Item;
    OutQuote.Quantity = Row.Quantity;
    OutQuote.Currency = Row.Currency;
    OutQuote.Price = Row.Price;
    OutQuote.LimitCount = Row.LimitCount;
    OutQuote.Tab = Row.Tab;
    // 서버 경제의 한도는 서버 카운트가 권위다 ― 로컬 장비권 주기 기록은 서버 경제에서 갱신되지 않는다
    OutQuote.RemainingCount = UCGDevSettings::IsServerEconomy()
        ? RemainingFromCounts(RowName, Row)
        : EquipmentTicketShopRules::RemainingCount(RowName, Row, ShopData, ClockUtcNow(GetGameInstance()));
    OutQuote.bCanAfford = Resources->GetResourceAmount(Row.Currency == EShopCurrency::Money ? EResourceType::Money : EResourceType::Diamond) >= Row.Price;
    OutQuote.CatalogFingerprint = EquipmentTicketShopRules::CatalogFingerprint(RowName, Row);
    return true;
}

bool UShopManagerSubsystem::PrepareEquipmentTicketPurchase(FName RowName, FEquipmentTicketShopRequest& OutRequest, FEquipmentTicketShopQuote& OutQuote, FName& OutError) const
{
    OutRequest = FEquipmentTicketShopRequest();
    if (!QuoteEquipmentTickets(RowName, OutQuote, OutError)) return false;
    const USaveLoadManager* SaveMgr = GetGameInstance()->GetSubsystem<USaveLoadManager>();
    const UItemInventoryManager* Items = GetGameInstance()->GetSubsystem<UItemInventoryManager>();
    if (bTicketPurchaseExecuting || !SaveMgr || !SaveMgr->CanCommitEquipmentTransaction() || !Items) OutError = TEXT("StateNotReady");
    else if (!IsRowUnlocked(RowName)) OutError = TEXT("ItemLocked");
    else if (OutQuote.RemainingCount == 0) OutError = TEXT("PurchaseLimit");
    else if (!OutQuote.bCanAfford) OutError = TEXT("InsufficientCurrency");
    else if (Items->GetItemCount(OutQuote.Item) < 0 || Items->GetItemCount(OutQuote.Item) > MAX_int32 - OutQuote.Quantity) OutError = TEXT("BalanceOverflow");
    if (!OutError.IsNone()) return false;
    OutRequest.OperationId = FGuid::NewGuid();
    OutRequest.RowName = RowName;
    OutRequest.CatalogFingerprint = OutQuote.CatalogFingerprint;
    return true;
}

FEquipmentTicketShopResult UShopManagerSubsystem::PurchaseEquipmentTickets(const FEquipmentTicketShopRequest& Request)
{
    FEquipmentTicketShopResult Result;
    Result.OperationId = Request.OperationId;
    if (UCGDevSettings::IsServerEconomy())
    {
        // 서버 경제의 장비권도 /shop/purchase 로 산다 ― 로컬 영수증으로 사면 서버 인벤토리와 어긋난다
        Result.ErrorCode = TEXT("ServerEconomy");
        UE_LOG(LogTemp, Error, TEXT("[TicketShop] PurchaseEquipmentTickets 는 로컬 경제 전용 ― RequestPurchase 를 쓸 것 (%s)"), *Request.RowName.ToString());
        return Result;
    }
    if (EquipmentTicketShopRules::TryReplay(Request, ShopData, Result))
    {
        if (!Result.bCommitted) UE_LOG(LogTemp, Warning, TEXT("[TicketShop] Rejected %s: %s"), *Request.OperationId.ToString(), *Result.ErrorCode.ToString());
        return Result;
    }
    if (bTicketPurchaseExecuting) Result.ErrorCode = TEXT("Busy");
    else
    {
        TGuardValue<bool> PurchaseGuard(bTicketPurchaseExecuting, true);
        USaveLoadManager* SaveMgr = GetGameInstance()->GetSubsystem<USaveLoadManager>();
        const UTableManagerSubsystem* Tables = GetGameInstance()->GetSubsystem<UTableManagerSubsystem>();
        FShopItemTable Row;
        FGameSaveData Candidate;
        if (!SaveMgr || !SaveMgr->CanCommitEquipmentTransaction() || !Tables) Result.ErrorCode = TEXT("StateNotReady");
        else if (!Tables->GetShopItemRow(Request.RowName, Row)) Result.ErrorCode = TEXT("InvalidProduct");
        else if (!Tables->IsShopRowUnlocked(Row)) Result.ErrorCode = TEXT("ItemLocked");
        else if (!SaveMgr->BuildCurrentSnapshot(Candidate)) Result.ErrorCode = TEXT("StateNotReady");
        else if (EquipmentTicketShopRules::BuildPurchaseCandidate(Request, Row, ClockUtcNow(GetGameInstance()), Candidate, Result))
        {
            if (!SaveMgr->CommitEquipmentSnapshot(Candidate))
            {
                Result = FEquipmentTicketShopResult();
                Result.OperationId = Request.OperationId;
                Result.ErrorCode = TEXT("SaveFailed");
            }
        }
    }
    if (!Result.bCommitted) { UE_LOG(LogTemp, Warning, TEXT("[TicketShop] Rejected %s: %s"), *Request.OperationId.ToString(), *Result.ErrorCode.ToString()); }
    else { UE_LOG(LogTemp, Log, TEXT("[TicketShop] Purchased %s: item=%d quantity=%d operation=%s"), *Request.RowName.ToString(), int32(Result.Item), Result.Quantity, *Request.OperationId.ToString()); }
    // 장비권 구매도 상점 구매 카운터에 셈(재생 경로는 위에서 조기 반환되어 중복 없음)
    if (Result.bCommitted) { if (UQuestSubsystem* QuestMgr = GetGameInstance()->GetSubsystem<UQuestSubsystem>()) QuestMgr->ReportCounter(EQuestCounter::ShopPurchase, 1); }
    return Result;
}

bool UShopManagerSubsystem::IsRowUnlocked(FName RowName) const
{
	const UTableManagerSubsystem* TableMgr = GetGameInstance()->GetSubsystem<UTableManagerSubsystem>();
	const FShopItemTable* Row = TableMgr ? TableMgr->FindShopItemRow(RowName) : nullptr;
	return Row && TableMgr->IsShopRowUnlocked(*Row);
}

bool UShopManagerSubsystem::CanAfford(FName RowName) const
{
	UTableManagerSubsystem* TableMgr = GetGameInstance()->GetSubsystem<UTableManagerSubsystem>();
	if (!TableMgr)
	{
		return false;
	}

	const FShopItemTable* Row = TableMgr->FindShopItemRow(RowName);
	if (!Row)
	{
		return false;
	}

    if (EquipmentTicketShopRules::IsTicket(Row->Item))
    {
        FEquipmentTicketShopQuote Quote;
        FName Error;
        return QuoteEquipmentTickets(RowName, Quote, Error) && Quote.bCanAfford;
    }

	const UResourceItemManager* ResourceMgr = GetGameInstance()->GetSubsystem<UResourceItemManager>();
	const URecruitmentManagerSubsystem* RecruitMgr = GetGameInstance()->GetSubsystem<URecruitmentManagerSubsystem>();

	switch (Row->Currency)
	{
	case EShopCurrency::Money:   return ResourceMgr && ResourceMgr->HasResource(EResourceType::Money, Row->Price);
	case EShopCurrency::Diamond: return ResourceMgr && ResourceMgr->HasResource(EResourceType::Diamond, Row->Price);
	case EShopCurrency::Mileage: return RecruitMgr && RecruitMgr->GetMileagePoints() >= static_cast<int32>(Row->Price);
	default: return false;
	}
}

int32 UShopManagerSubsystem::GetRemainingCount(FName RowName) const
{
	UTableManagerSubsystem* TableMgr = GetGameInstance()->GetSubsystem<UTableManagerSubsystem>();
	if (!TableMgr)
	{
		return 0;
	}

	const FShopItemTable* Row = TableMgr->FindShopItemRow(RowName);
	if (!Row)
	{
		return 0;
	}
    if (EquipmentTicketShopRules::IsTicket(Row->Item))
    {
        FEquipmentTicketShopQuote Quote;
        FName Error;
        return QuoteEquipmentTickets(RowName, Quote, Error) ? Quote.RemainingCount : 0;
    }
	return RemainingFromCounts(RowName, *Row);
}

int32 UShopManagerSubsystem::RemainingFromCounts(FName RowName, const FShopItemTable& Row) const
{
	if (Row.LimitCount <= 0)
	{
		return -1;
	}

	return FMath::Max(0, Row.LimitCount - ShopData.PurchaseCounts.FindRef(RowName));
}

void UShopManagerSubsystem::CheckAndPerformResets()
{
	if (bTicketPurchaseExecuting) return;
	UGameClockSubsystem* Clock = GetGameInstance()->GetSubsystem<UGameClockSubsystem>();
	if (!Clock) return;

	// 서버 시간이 아직 없으면 로컬 UTC+9 키로 판정한다 — 상점만 허용되는 관대함(출석/퀘스트는 수령 자체를 막는다)
	const FString DayKey = Clock->GetDayKey();
	const FString WeekKey = Clock->GetWeekKey();
	bool bChanged = false;

	if (ShopData.LastDailyKey != DayKey)
	{
		ResetTabCounts(EShopTab::Daily);
		ShopData.LastDailyKey = DayKey;
		bChanged = true;
	}

	if (ShopData.LastWeeklyKey != WeekKey)
	{
		ResetTabCounts(EShopTab::Weekly);
		ShopData.LastWeeklyKey = WeekKey;
		bChanged = true;
	}

	if (bChanged)
	{
		// 로컬 시각 리셋은 기기 시간 조작에 열려 있다 — 리셋마다 한 줄 남겨 사후 추적이 되게 한다
		if (!Clock->IsServerTimeValid())
		{
			UE_LOG(LogTemp, Log, TEXT("[Shop] 로컬 시간 기준 리셋(bAuthoritative=false) day=%s week=%s"), *DayKey, *WeekKey);
		}
		OnShopStockChanged.Broadcast();
		SaveGameData();
	}
}

FTimespan UShopManagerSubsystem::GetTimeUntilDailyReset() const
{
	const UGameClockSubsystem* Clock = GetGameInstance()->GetSubsystem<UGameClockSubsystem>();
	// 시계가 없어도 0(=지금 리셋)을 돌려주면 UI 가 계속 "리셋 중"으로 보인다 — 로컬 KST 자정까지로 폴백
	return FTimespan::FromSeconds(static_cast<double>(
		Clock ? Clock->GetSecondsUntilDayRoll() : FGameClockRules::SecondsUntilNextDayKst(FDateTime::UtcNow().ToUnixTimestamp())));
}

void UShopManagerSubsystem::ResetTabCounts(EShopTab Tab)
{
	UTableManagerSubsystem* TableMgr = GetGameInstance()->GetSubsystem<UTableManagerSubsystem>();
	if (!TableMgr)
	{
		return;
	}

	// 로컬 장비권은 자기 주기 기록으로 리셋한다. 서버 경제는 장비권도 서버 카운트라 같이 비운다
	// 진열 필터를 거치지 않는다 ― 지금 잠긴 행의 구매 횟수도 기간이 바뀌면 비워야 해금 뒤 지난 기간 횟수가 남지 않는다
	const bool bTicketsUseServerCounts = UCGDevSettings::IsServerEconomy();
	for (const FName& Name : TableMgr->GetAllShopItemRowsForTab(Tab))
	{
        FShopItemTable Row;
        if (TableMgr->GetShopItemRow(Name, Row) && (bTicketsUseServerCounts || !EquipmentTicketShopRules::IsTicket(Row.Item))) ShopData.PurchaseCounts.Remove(Name);
	}
}

void UShopManagerSubsystem::SaveGameData()
{
	if (USaveLoadManager* SaveMgr = GetGameInstance()->GetSubsystem<USaveLoadManager>())
	{
		SaveMgr->SaveGameData();
	}
}

// ===== 서버 경제 구매 (POST /shop/purchase) =====

void UShopManagerSubsystem::Deinitialize()
{
	if (FTimerManager* Timers = CGTimer::GetLive(GetGameInstance()))
	{
		Timers->ClearTimer(PurchaseRetryTimer);
	}
	UnresolvedPurchases.Empty();
	PurchaseOpsInFlight.Empty();
	PendingNoticeSent.Empty();
	ForeignJournalLogged.Empty();

	Super::Deinitialize();
}

bool UShopManagerSubsystem::IsRowPurchasePending(FName RowName) const
{
	for (const TPair<FString, FName>& Pair : UnresolvedPurchases)
	{
		if (Pair.Value == RowName)
		{
			return true;
		}
	}
	return false;
}

bool UShopManagerSubsystem::RequestPurchase(FName RowName, FName& OutRejectCode)
{
	OutRejectCode = NAME_None;
	if (!UCGDevSettings::IsServerEconomy())
	{
		OutRejectCode = CloudErr::BadRequest;
		UE_LOG(LogTemp, Error, TEXT("[ShopManager] RequestPurchase 는 서버 경제 전용 ― 로컬 경제는 PurchaseItem (%s)"), *RowName.ToString());
		return false;
	}

	UGameInstance* GI = GetGameInstance();
	const UCloudEconomySubsystem* Cloud = GI->GetSubsystem<UCloudEconomySubsystem>();
	const UFirebaseAuthSubsystem* Auth = GI->GetSubsystem<UFirebaseAuthSubsystem>();
	if (!Cloud || !Cloud->IsEconomyReady() || !Auth || Auth->GetPid().IsEmpty())
	{
		OutRejectCode = CloudErr::AuthRequired;
		return false;
	}
	if (IsPurchasePending())
	{
		return false;
	}

	const UTableManagerSubsystem* Tables = GI->GetSubsystem<UTableManagerSubsystem>();
	FShopItemTable Row;
	// 탭 None 행은 표시용 메타라 서버가 팔지 않는다(CATALOG_MISMATCH) ― 보내기 전에 막는다
	if (!Tables || !Tables->GetShopItemRow(RowName, Row) || Row.Tab == EShopTab::None)
	{
		OutRejectCode = CloudErr::CatalogMismatch;
		return false;
	}
	// 서버도 같은 해금 레벨(itemUnlocks.json)로 409 NOT_CLAIMABLE 을 돌려준다 ― 보내기 전에 같은 코드로 막는다
	if (!Tables->IsShopRowUnlocked(Row))
	{
		OutRejectCode = CloudErr::NotClaimable;
		return false;
	}

	// 서버 state 미러로 먼저 거른다. Money 는 서버가 보지 않으므로 이 검사가 유일한 잔액 확인이다
	if (GetRemainingCount(RowName) == 0)
	{
		OutRejectCode = CloudErr::PurchaseLimit;
		return false;
	}
	if (!CanAfford(RowName))
	{
		OutRejectCode = CloudErr::InsufficientFunds;
		return false;
	}

	USaveLoadManager* Save = GI->GetSubsystem<USaveLoadManager>();
	USaveGame_GameData* SaveData = Save ? Save->GetCurrentSaveData() : nullptr;
	if (!SaveData && Save && Save->SaveGameData())
	{
		SaveData = Save->GetCurrentSaveData();
	}
	if (!SaveData)
	{
		OutRejectCode = CloudErr::Internal;
		UE_LOG(LogTemp, Error, TEXT("[ShopManager] 구매 저널을 남길 세이브가 없다 (%s)"), *RowName.ToString());
		return false;
	}

	FShopPurchaseTransaction Transaction;
	Transaction.OpId = FCloudEconomyData::MakeOpId();
	Transaction.Pid = Auth->GetPid();
	Transaction.RowName = RowName;
	Transaction.QuotedCurrency = Row.Currency;
	Transaction.QuotedPrice = Row.Price;
	SaveData->GameData.PendingShopPurchases.Add(Transaction);

	// 저널이 디스크에 있어야 응답 유실·재시작 뒤에도 Money 를 정확히 1회 뺀다(같은 opId 리플레이)
	if (!Save->SaveGameData())
	{
		SaveData->GameData.PendingShopPurchases.RemoveAll(
			[&Transaction](const FShopPurchaseTransaction& Entry) { return Entry.OpId == Transaction.OpId; });
		OutRejectCode = CloudErr::Internal;
		UE_LOG(LogTemp, Error, TEXT("[ShopManager] 구매 저널 저장 실패 ― 요청하지 않는다 (%s)"), *RowName.ToString());
		return false;
	}

	UE_LOG(LogTemp, Log, TEXT("[ShopManager] server purchase journaled op=%s row=%s"),
		*Transaction.OpId.Left(8), *RowName.ToString());
	DispatchPurchase(Transaction);
	return true;
}

void UShopManagerSubsystem::DispatchPurchase(const FShopPurchaseTransaction& Transaction)
{
	UCloudEconomySubsystem* Cloud = GetGameInstance()->GetSubsystem<UCloudEconomySubsystem>();
	if (!Cloud || PurchaseOpsInFlight.Contains(Transaction.OpId))
	{
		return;
	}

	UnresolvedPurchases.Add(Transaction.OpId, Transaction.RowName);
	PurchaseOpsInFlight.Add(Transaction.OpId);
	// 대기 중인 카드의 구매 버튼을 잠근다
	OnShopStockChanged.Broadcast();

	const FString OpId = Transaction.OpId;
	Cloud->RequestShopPurchase(Transaction, UCloudEconomySubsystem::FOnCloudOp::CreateWeakLambda(this,
		[this, OpId](const FCloudOpResult& Result)
		{
			FinishPurchase(OpId, Result);
		}));
}

void UShopManagerSubsystem::FinishPurchase(const FString& OpId, const FCloudOpResult& Result)
{
	PurchaseOpsInFlight.Remove(OpId);

	UGameInstance* GI = GetGameInstance();
	USaveLoadManager* Save = GI->GetSubsystem<USaveLoadManager>();
	USaveGame_GameData* SaveData = Save ? Save->GetCurrentSaveData() : nullptr;
	if (!SaveData)
	{
		UE_LOG(LogTemp, Error, TEXT("[ShopManager] 구매 응답을 반영할 세이브가 없다 op=%s ― 같은 opId 로 재시도"), *OpId.Left(8));
		SchedulePurchaseRetry();
		return;
	}

	FShopPurchaseOutcome Outcome;
	Outcome.RowName = UnresolvedPurchases.FindRef(OpId);
	Outcome.bReplayed = Result.bReplayed;

	FShopPurchaseServerResult Parsed;
	bool bUsedQuote = false;
	const EShopJournalStep Step = FCloudCommerceRules::ResolveShopJournal(
		SaveData->GameData.PendingShopPurchases, OpId, Result, Parsed, bUsedQuote);

	switch (Step)
	{
	case EShopJournalStep::Retry:
		SchedulePurchaseRetry();
		if (!PendingNoticeSent.Contains(OpId))
		{
			PendingNoticeSent.Add(OpId);
			Outcome.bPending = true;
			Outcome.Code = Result.Code.IsNone() ? CloudErr::Internal : Result.Code;
			OnPurchaseCompleted.Broadcast(Outcome);
		}
		return;

	case EShopJournalStep::Missing:
		// 효과를 이미 적용한 opId 의 늦은 응답 ― 다시 차감하면 이중 차감이다
		UE_LOG(LogTemp, Warning, TEXT("[ShopManager] 이미 정리된 구매의 늦은 응답 op=%s ― 무시"), *OpId.Left(8));
		UnresolvedPurchases.Remove(OpId);
		PendingNoticeSent.Remove(OpId);
		OnShopStockChanged.Broadcast();
		return;

	case EShopJournalStep::Rejected:
		Outcome.Code = Result.Code.IsNone() ? CloudErr::Internal : Result.Code;
		UE_LOG(LogTemp, Warning, TEXT("[ShopManager] 서버 구매 거절 op=%s row=%s code=%s http=%d"),
			*OpId.Left(8), *Outcome.RowName.ToString(), *Outcome.Code.ToString(), Result.HttpStatus);
		Save->RequestDeferredSave();
		break;

	default:
	{
		PurchaseRetryAttempt = 0;
		Outcome.bOk = true;
		Outcome.SpentAmount = Parsed.SpentAmount;
		Outcome.RemainingCount = Parsed.RemainingCount;
		if (const UEnum* CurrencyEnum = StaticEnum<EShopCurrency>())
		{
			const int64 CurrencyValue = CurrencyEnum->GetValueByNameString(Parsed.SpentCurrency.ToString());
			if (CurrencyValue != INDEX_NONE)
			{
				Outcome.SpentCurrency = static_cast<EShopCurrency>(CurrencyValue);
			}
		}
		for (const TPair<FName, int32>& Grant : Parsed.Granted)
		{
			EItemType ItemType = EItemType::None;
			if (FCloudEconomyData::ItemTypeFromName(Grant.Key, ItemType))
			{
				Outcome.Granted.Add(ItemType, Grant.Value);
			}
		}

		if (bUsedQuote)
		{
			UE_LOG(LogTemp, Error, TEXT("[ShopManager] 구매 result 를 읽지 못해 요청 견적으로 정산 op=%s row=%s"),
				*OpId.Left(8), *Outcome.RowName.ToString());
		}

		// 서버는 Money 를 검사·차감하지 않는다 ― 응답 spent 로 기기에서 opId 당 한 번만 뺀다
		const int64 MoneyOwed = FCloudCommerceRules::MoneyToDeduct(Parsed);
		if (MoneyOwed > 0)
		{
			if (UResourceItemManager* Resources = GI->GetSubsystem<UResourceItemManager>())
			{
				const int64 Deduct = FCloudCommerceRules::ClampDeduction(
					Resources->GetResourceAmount(EResourceType::Money), MoneyOwed);
				if (Deduct < MoneyOwed)
				{
					UE_LOG(LogTemp, Error, TEXT("[ShopManager] 응답 대기 중 Money 가 줄어 %lld 중 %lld 만 차감 op=%s"),
						MoneyOwed, Deduct, *OpId.Left(8));
				}
				if (Deduct > 0)
				{
					Resources->SpendResource(EResourceType::Money, Deduct, /*bShouldSave=*/false);
				}
			}
		}

		if (UQuestSubsystem* QuestMgr = GI->GetSubsystem<UQuestSubsystem>())
		{
			QuestMgr->ReportCounter(EQuestCounter::ShopPurchase, 1);
		}

		// Money 차감과 저널 제거가 같은 스냅샷이어야 한다 ― 갈리면 재시작 뒤 이중 차감이나 무료 구매가 된다
		Save->SaveGameData();

		UE_LOG(LogTemp, Log, TEXT("[ShopManager] server purchase applied op=%s row=%s spent=%s:%lld replayed=%d"),
			*OpId.Left(8), *Outcome.RowName.ToString(), *Parsed.SpentCurrency.ToString(), Parsed.SpentAmount,
			Result.bReplayed ? 1 : 0);
		break;
	}
	}

	UnresolvedPurchases.Remove(OpId);
	PendingNoticeSent.Remove(OpId);
	OnShopStockChanged.Broadcast();
	OnPurchaseCompleted.Broadcast(Outcome);
}

void UShopManagerSubsystem::SchedulePurchaseRetry()
{
	PurchaseRetryAttempt = FMath::Min(PurchaseRetryAttempt + 1, 4);
	const float DelaySeconds = FCloudCommerceRules::RetryDelaySeconds(PurchaseRetryAttempt);
	UE_LOG(LogTemp, Warning, TEXT("[ShopManager] 서버 구매 미확정 ― %.0f초 뒤 같은 opId 로 재전송"), DelaySeconds);
	GetGameInstance()->GetTimerManager().SetTimer(PurchaseRetryTimer, this,
		&UShopManagerSubsystem::ResumePendingPurchases, DelaySeconds, /*bLoop=*/false);
}

void UShopManagerSubsystem::ResumePendingPurchases()
{
	if (!UCGDevSettings::IsServerEconomy())
	{
		return;
	}

	UGameInstance* GI = GetGameInstance();
	const UCloudEconomySubsystem* Cloud = GI->GetSubsystem<UCloudEconomySubsystem>();
	const UFirebaseAuthSubsystem* Auth = GI->GetSubsystem<UFirebaseAuthSubsystem>();
	USaveLoadManager* Save = GI->GetSubsystem<USaveLoadManager>();
	if (!Cloud || !Cloud->IsEconomyReady() || !Auth || Auth->GetPid().IsEmpty() || !Save)
	{
		return;
	}

	const USaveGame_GameData* SaveData = Save->GetCurrentSaveData();
	if (!SaveData)
	{
		return;
	}

	const TArray<FShopPurchaseTransaction> Pending = SaveData->GameData.PendingShopPurchases;
	for (const FShopPurchaseTransaction& Transaction : Pending)
	{
		if (Transaction.Pid != Auth->GetPid())
		{
			// 다른 계정의 구매는 이 토큰으로 보낼 수 없다 ― 원래 계정으로 돌아오면 그때 보낸다
			if (!ForeignJournalLogged.Contains(Transaction.OpId))
			{
				ForeignJournalLogged.Add(Transaction.OpId);
				UE_LOG(LogTemp, Warning, TEXT("[ShopManager] 다른 계정의 구매 저널 보류 op=%s row=%s"),
					*Transaction.OpId.Left(8), *Transaction.RowName.ToString());
			}
			continue;
		}
		DispatchPurchase(Transaction);
	}
}
