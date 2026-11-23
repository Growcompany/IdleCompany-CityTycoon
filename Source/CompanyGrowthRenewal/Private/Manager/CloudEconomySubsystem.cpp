// Fill out your copyright notice in the Description page of Project Settings.

#include "Manager/CloudEconomySubsystem.h"
#include "Utils/CGTimerUtils.h"

#include "Global/CGDevSettings.h"
#include "Manager/AttendanceSubsystem.h"
#include "Manager/FirebaseAuthSubsystem.h"
#include "Manager/GameClockSubsystem.h"
#include "Manager/ItemInventoryManager.h"
#include "Manager/RecruitmentManagerSubsystem.h"
#include "Manager/ResourceItemManager.h"
#include "Manager/SaveLoadManager.h"
#include "Manager/ShopManagerSubsystem.h"
#include "Manager/TableManagerSubsystem.h"
#include "Manager/MineManager.h"
#include "Manager/WorldFactoryManager.h"
#include "Manager/ProjectOperationManager.h"
#include "Manager/UIManagerSubsystem.h"
#include "Data/FacilityInstantFinishRules.h"
#include "Data/RewardGrant.h"
#include "Enum/NotificationType.h"
#include "Table/CloudErrorTextTable.h"
#include "Utils/CloudHttp.h"

#include "Dom/JsonObject.h"
#include "Engine/GameInstance.h"
#include "Kismet/GameplayStatics.h"
#include "TimerManager.h"
#include "Serialization/JsonSerializer.h"
#include "Serialization/JsonWriter.h"

namespace
{
	const TCHAR* const CloudEconomyTag = TEXT("CloudEconomy");

	// 익명 네임스페이스라도 유니티 빌드에서 같은 blob 에 묶이면 전역처럼 충돌한다 - 파일별 고유 이름을 쓴다
	FString SerializeEconomyJson(const TSharedRef<FJsonObject>& JsonObject)
	{
		FString Serialized;
		const TSharedRef<TJsonWriter<>> Writer = TJsonWriterFactory<>::Create(&Serialized);
		FJsonSerializer::Serialize(JsonObject, Writer);
		return Serialized;
	}

	/** meta 는 평평한 스칼라만 허용된다(§6.3). 종류를 보존해야 `meta.count` 가 숫자로 간다 */
	TSharedPtr<FJsonObject> BuildMetaObject(const FCloudMeta& Meta)
	{
		const TSharedPtr<FJsonObject> MetaObject = MakeShared<FJsonObject>();
		for (const TPair<FString, FCloudMetaValue>& Pair : Meta)
		{
			switch (Pair.Value.Kind)
			{
			case FCloudMetaValue::EKind::Number:
				MetaObject->SetNumberField(Pair.Key, Pair.Value.NumberValue);
				break;
			case FCloudMetaValue::EKind::Bool:
				MetaObject->SetBoolField(Pair.Key, Pair.Value.bBoolValue);
				break;
			default:
				MetaObject->SetStringField(Pair.Key, Pair.Value.StringValue);
				break;
			}
		}
		return MetaObject;
	}

	bool LocalSpendLimit(FName Currency, FName Reason, int64& OutCap)
	{
		if (Currency != CloudCurrency::Diamond) return false;
		if (Reason == FName(TEXT("gacha.recruit.advanced"))) OutCap = 30;
		else if (Reason == FName(TEXT("gacha.recruit.premium"))) OutCap = 50;
		else if (Reason == FName(TEXT("trait.slotUnlock"))) OutCap = 450;
		else if (Reason == FName(TEXT("city.skipRecovery"))) OutCap = 100;
		else if (Reason == FName(TEXT("office.retryDevelopment"))) OutCap = 50;
		else if (Reason == FName(TEXT("office.expand"))) OutCap = 101;
		else return false;
		return true;
	}

	bool ReadPositiveIntegralMeta(const FCloudMeta& Meta, const TCHAR* Key, int64& OutValue)
	{
		const FCloudMetaValue* Value = Meta.Find(Key);
		if (!Value || Value->Kind != FCloudMetaValue::EKind::Number ||
			!FMath::IsFinite(Value->NumberValue) || Value->NumberValue < 1.0 ||
			Value->NumberValue > static_cast<double>(MAX_int32) ||
			FMath::FloorToDouble(Value->NumberValue) != Value->NumberValue) return false;
		OutValue = static_cast<int64>(Value->NumberValue);
		return true;
	}

	bool ValidateLocalInstantFinish(FName Reason, int64 Amount, const FCloudMeta& Meta,
		const UTableManagerSubsystem* Tables, int64& OutCap)
	{
		const bool bMine = Reason == FName(TEXT("mine.instantFinish"));
		const bool bFactory = Reason == FName(TEXT("factory.instantFinish"));
		if (!bMine && !bFactory) return false;
		FInstantFinishBalanceTable Balance;
		if (!Tables || !Tables->GetInstantFinishBalance(bMine ? FName(TEXT("Mine")) : FName(TEXT("Factory")), Balance)) return false;
		OutCap = Balance.MaxCost;
		int64 RemainingSeconds = 0;
		int64 Country = 0;
		int64 Identity = 0;
		int64 Discount = 0;
		const FCloudMetaValue* DiscountValue = Meta.Find(TEXT("discountBasisPoints"));
		const FCloudMetaValue* CycleStart = Meta.Find(TEXT("cycleStart"));
		if (!ReadPositiveIntegralMeta(Meta, TEXT("remainingSeconds"), RemainingSeconds) ||
			!ReadPositiveIntegralMeta(Meta, TEXT("country"), Country) ||
			!ReadPositiveIntegralMeta(Meta, bMine ? TEXT("resource") : TEXT("lineId"), Identity) ||
			!DiscountValue || DiscountValue->Kind != FCloudMetaValue::EKind::Number ||
			!FMath::IsFinite(DiscountValue->NumberValue) ||
			FMath::FloorToDouble(DiscountValue->NumberValue) != DiscountValue->NumberValue ||
			DiscountValue->NumberValue < 0.0 || DiscountValue->NumberValue > Balance.MaxDiscountBasisPoints ||
			!CycleStart || CycleStart->Kind != FCloudMetaValue::EKind::String || CycleStart->StringValue.IsEmpty()) return false;
		Discount = static_cast<int64>(DiscountValue->NumberValue);
		return FFacilityInstantFinishRules::CalculateCost(RemainingSeconds, Balance, static_cast<int32>(Discount)) == Amount;
	}

	bool ReadFacilityTransaction(FName Reason, int64 Amount, const FCloudMeta& Meta,
		const UTableManagerSubsystem* Tables, FFacilityInstantFinishTransaction& Out)
	{
		int64 Cap = 0;
		if (!ValidateLocalInstantFinish(Reason, Amount, Meta, Tables, Cap)) return false;
		const bool bMine = Reason == FName(TEXT("mine.instantFinish"));
		int64 Country = 0, Identity = 0, Seconds = 0;
		if (!ReadPositiveIntegralMeta(Meta, TEXT("country"), Country) ||
			!ReadPositiveIntegralMeta(Meta, bMine ? TEXT("resource") : TEXT("lineId"), Identity) ||
			!ReadPositiveIntegralMeta(Meta, TEXT("remainingSeconds"), Seconds)) return false;
		Out.Reason = Reason;
		Out.Country = static_cast<int32>(Country);
		Out.Identity = static_cast<int32>(Identity);
		Out.RemainingSeconds = Seconds;
		Out.DiscountBasisPoints = static_cast<int32>(Meta.FindChecked(TEXT("discountBasisPoints")).NumberValue);
		Out.CycleStart = Meta.FindChecked(TEXT("cycleStart")).StringValue;
		Out.Amount = Amount;
		if (bMine && !ReadPositiveIntegralMeta(Meta, TEXT("quantity"), Out.Quantity)) return false;
		return true;
	}

	FCloudMeta FacilityMeta(const FFacilityInstantFinishTransaction& Transaction)
	{
		FCloudMeta Meta;
		Meta.Add(TEXT("remainingSeconds"), FCloudMetaValue::FromInt(Transaction.RemainingSeconds));
		Meta.Add(TEXT("discountBasisPoints"), FCloudMetaValue::FromInt(Transaction.DiscountBasisPoints));
		Meta.Add(TEXT("country"), FCloudMetaValue::FromInt(Transaction.Country));
		Meta.Add(Transaction.Reason == FName(TEXT("mine.instantFinish")) ? TEXT("resource") : TEXT("lineId"),
			FCloudMetaValue::FromInt(Transaction.Identity));
		Meta.Add(TEXT("cycleStart"), FCloudMetaValue::FromString(Transaction.CycleStart));
		if (Transaction.Reason == FName(TEXT("mine.instantFinish")))
		{
			Meta.Add(TEXT("quantity"), FCloudMetaValue::FromInt(Transaction.Quantity));
		}
		return Meta;
	}

	// 시설 완료 적용 결과. Retry 는 잠깐 못 쓰는 의존성(GI·매니저)이라 같은 거래를 다시 시도하면 풀릴 수 있고,
	// Unrecoverable 은 거래 기록이 깨졌거나 대상 라인이 스냅샷에서 사라진 경우라 다시 보내도 적용할 곳이 없다.
	// 스냅샷은 최초 로드가 끝난 뒤에만 만들어지므로(BuildCurrentSnapshot) 라인 부재는 로드 순서가 아니라 실제 소멸이다.
	enum class EFacilityCompletion : uint8
	{
		Applied,
		Retry,
		Unrecoverable,
	};

	// bNewRequest = 결제 전 첫 적용 검사. 결제 대기 기록을 마무리하는 경로는 견적 그대로 적용한다.
	EFacilityCompletion PrepareFacilityCompletion(FGameSaveData& Snapshot, const FFacilityInstantFinishTransaction& Transaction,
		UGameInstance* GI, bool bNewRequest)
	{
		if (!GI) return EFacilityCompletion::Retry;
		FDateTime CycleStart;
		if (!FDateTime::ParseIso8601(*Transaction.CycleStart, CycleStart)) return EFacilityCompletion::Unrecoverable;
		const ECountryType Country = static_cast<ECountryType>(Transaction.Country);
		// 라인 시각은 경제 시계 축 위에 있다 ― 매니저와 같은 시각으로 완료 시점을 박는다
		const FDateTime Now = UGameClockSubsystem::GetEconomyNowUtcFor(GI);
		if (Transaction.Reason == FName(TEXT("mine.instantFinish")))
		{
			UMineManager* Mine = GI->GetSubsystem<UMineManager>();
			if (!Mine) return EFacilityCompletion::Retry;
			FCountryMineData* Data = Snapshot.WorldMap_MineData.Find(Country);
			if (!Data || Transaction.Quantity <= 0) return EFacilityCompletion::Unrecoverable;
			const EResourceType Resource = static_cast<EResourceType>(Transaction.Identity);
			FMineLineState* Line = Data->ActiveLines.FindByPredicate(
				[Resource](const FMineLineState& Entry) { return Entry.Resource == Resource; });
			if (!Line) return EFacilityCompletion::Unrecoverable;
			int64& Stock = Snapshot.ResourceBank.FindOrAdd(Resource);
			// 이미 가득 찬 창고에는 새로 팔지 않는다. 같은 거래를 다시 보내도 두 번 들어오지 않는다.
			if (bNewRequest && Stock >= Mine->GetEffectiveMaxStorage(Country, Resource)) return EFacilityCompletion::Unrecoverable;
			Stock += Transaction.Quantity;
			// 지금 다시 출발한 라인이다 ― 정산 전 공백 뒤라면 그 공백 동안 돌지 않았으므로 동기 때 드러난 공백을 받지 않는다(로컬 즉시 채움과 같은 표시)
			const bool bAfterUnsettledGap = UGameClockSubsystem::IsOfflineGapUnsettledFor(GI);
			for (FMineLineState& MineLine : Data->ActiveLines)
			{
				if (MineLine.Resource != Resource) continue;
				MineLine.StartWallUtc = Now;
				MineLine.bStartedAfterUnsettledGap = bAfterUnsettledGap;
			}
			return EFacilityCompletion::Applied;
		}
		if (Transaction.Reason == FName(TEXT("factory.instantFinish")))
		{
			FCountryFactoryData* Data = Snapshot.WorldMap_FactoryData.Find(Country);
			if (!Data) return EFacilityCompletion::Unrecoverable;
			FWorldFactoryLineState* Line = Data->ActiveLines.FindByPredicate(
				[&Transaction](const FWorldFactoryLineState& Entry) { return Entry.LineId == Transaction.Identity; });
			if (!Line || (bNewRequest && Line->StartWallUtc.ToIso8601() != Transaction.CycleStart) || Line->TargetQty <= 0 ||
				!FMath::IsFinite(Line->RatePerSecond) || Line->RatePerSecond <= 0.0f) return EFacilityCompletion::Unrecoverable;
			const double NeededSeconds = static_cast<double>(Line->TargetQty) / static_cast<double>(Line->RatePerSecond) + 0.01;
			if (!FMath::IsFinite(NeededSeconds) || NeededSeconds <= 0.0 || NeededSeconds > MAX_int32) return EFacilityCompletion::Unrecoverable;
			Line->StartWallUtc = Now - FTimespan::FromSeconds(NeededSeconds);
			return EFacilityCompletion::Applied;
		}
		return EFacilityCompletion::Unrecoverable;
	}

	void PublishFacilityCompletion(UGameInstance* GI, const FGameSaveData& Snapshot,
		const FFacilityInstantFinishTransaction& Transaction)
	{
		const ECountryType Country = static_cast<ECountryType>(Transaction.Country);
		if (Transaction.Reason == FName(TEXT("mine.instantFinish")))
		{
			if (UMineManager* Mine = GI->GetSubsystem<UMineManager>())
			{
				Mine->LoadFromSave(Snapshot.WorldMap_MineData);
				const EResourceType Resource = static_cast<EResourceType>(Transaction.Identity);
				// 로컬 경로는 이미 스냅샷 자원을 통째로 반영했으므로 차이만 맞춘다.
				if (UResourceItemManager* Resources = GI->GetSubsystem<UResourceItemManager>())
				{
					const int64* Target = Snapshot.ResourceBank.Find(Resource);
					const int64 Delta = (Target ? *Target : 0) - Resources->GetResourceAmount(Resource);
					if (Delta > 0) Resources->StoreResource(Resource, Delta, /*bShouldSave=*/false);
					else if (Delta < 0) Resources->SpendResource(Resource, -Delta, /*bShouldSave=*/false);
				}
				Mine->NotifyInstantFill(Country, Resource, Transaction.Quantity);
			}
		}
		else if (UWorldFactoryManager* Factory = GI->GetSubsystem<UWorldFactoryManager>())
		{
			Factory->LoadFromSave(Snapshot.WorldMap_FactoryData);
			Factory->OnLineCompleted.Broadcast(Country, Transaction.Identity);
		}
	}

	bool LocalConsumeLimit(FName Reason, EItemType ItemType, int32& OutCap)
	{
		if (Reason == FName(TEXT("recruit.pull")) &&
			(ItemType == EItemType::RecruitTicketNormal || ItemType == EItemType::RecruitTicketAdvanced || ItemType == EItemType::RecruitTicketPremium)) OutCap = 5;
		else if (Reason == FName(TEXT("trait.pull")) &&
			(ItemType == EItemType::BuildingTraitTicketNormal || ItemType == EItemType::BuildingTraitTicketAdvanced)) OutCap = 30;
		else if (Reason == FName(TEXT("skin.pull")) &&
			(ItemType == EItemType::SkinTicketNormal || ItemType == EItemType::SkinTicketAdvanced)) OutCap = 30;
		else if (Reason == FName(TEXT("employee.potentialReroll")) &&
			(ItemType == EItemType::BusinessCardPaper || ItemType == EItemType::BusinessCardGold || ItemType == EItemType::BusinessCardBlack)) OutCap = 1;
		else if (Reason == FName(TEXT("operation.rerun")) && ItemType == EItemType::RerunTicket) OutCap = UProjectOperationManager::MaxRerunTicketsPerOp;
		else return false;
		return true;
	}

	int32 LocalTradeCredit(int32 Requested, int32 AlreadyCredited)
	{
		return FMath::Min(Requested, FMath::Max(0, 1600 - AlreadyCredited));
	}
}

void UCloudEconomySubsystem::Initialize(FSubsystemCollectionBase& Collection)
{
	Super::Initialize(Collection);

	if (UCGDevSettings::IsServerEconomy())
	{
		Collection.InitializeDependency<UFirebaseAuthSubsystem>();
	}
	Collection.InitializeDependency<USaveLoadManager>();

	UGameInstance* GI = GetGameInstance();

	if (UCGDevSettings::IsServerEconomy())
	{
		if (UFirebaseAuthSubsystem* AuthMgr = GI ? GI->GetSubsystem<UFirebaseAuthSubsystem>() : nullptr)
		{
			AuthMgr->OnAuthReady.AddUObject(this, &UCloudEconomySubsystem::HandleAuthReady);
		}
	}

	if (USaveLoadManager* SaveMgr = GI ? GI->GetSubsystem<USaveLoadManager>() : nullptr)
	{
		SaveMgr->OnGameDataLoaded.AddUObject(this, &UCloudEconomySubsystem::HandleGameDataLoaded);
	}

	UE_LOG(LogTemp, Log, TEXT("[CloudEconomy] 초기화 완료 (경제 잠금 상태로 시작)"));
}

void UCloudEconomySubsystem::Deinitialize()
{
	if (UGameInstance* GI = GetGameInstance())
	{
		if (UFirebaseAuthSubsystem* AuthMgr = GI->GetSubsystem<UFirebaseAuthSubsystem>())
		{
			AuthMgr->OnAuthReady.RemoveAll(this);
		}
		if (USaveLoadManager* SaveMgr = GI->GetSubsystem<USaveLoadManager>())
		{
			SaveMgr->OnGameDataLoaded.RemoveAll(this);
		}
	}

	PendingActions.Empty();
	FacilityOpsInFlight.Empty();
	JournalAccountMismatchLogged.Empty();
	FacilityRetryCounts.Empty();
	if (FTimerManager* Timers = CGTimer::GetLive(GetWorld())) Timers->ClearTimer(FacilityRetryTimer);
	RewardOpsInFlight.Empty();
	if (FTimerManager* Timers = CGTimer::GetLive(GetGameInstance()))
	{
		Timers->ClearTimer(RewardRetryTimer);
		Timers->ClearTimer(RecruitRefundRetryTimer);
		Timers->ClearTimer(StateRetryTimer);
	}
	UnresolvedCouponOps.Empty();
	ReusableOpsInFlight.Empty();
	SlotPersistedOpIds.Empty();
	UnresolvedStatusAsked.Empty();
	UnresolvedStatusQueue.Empty();
	UnresolvedStatusInFlight.Reset();
	// 세션 저널이라 함께 내려간다 ― 확정 못 한 환급은 로그로 남긴다(콜백 대상도 같이 내려가는 중이다)
	for (const FCloudRecruitRefundRequest& Request : PendingRecruitRefunds)
	{
		UE_LOG(LogTemp, Error, TEXT("[CloudEconomy] recruit.refund unresolved at shutdown op=%s payment=%s units=%d"),
			*Request.OpId.Left(8), *Request.PaymentOpId.Left(8), Request.Units);
	}
	PendingRecruitRefunds.Empty();
	RecruitRefundCallbacks.Empty();
	RecruitRefundOpsInFlight.Empty();

	Super::Deinitialize();
}

void UCloudEconomySubsystem::HandleAuthReady(bool bReady)
{
	if (!UCGDevSettings::IsServerEconomy()) return;
	bAuthReady = bReady;

	if (!bReady)
	{
		// 차단은 재시도로 풀리지 않는다 ― 원인을 남겨야 안내가 "동기화 중" 대신 영구 차단이 된다
		UGameInstance* BanGI = GetGameInstance();
		const UFirebaseAuthSubsystem* BanAuth = BanGI ? BanGI->GetSubsystem<UFirebaseAuthSubsystem>() : nullptr;
		if (BanAuth && BanAuth->IsAccountBanned())
		{
			LastBlockCode = CloudErr::AccountBanned;
		}
		SetEconomyReady(false);
		return;
	}

	FetchState();
}

void UCloudEconomySubsystem::HandleGameDataLoaded()
{
	bSaveLoaded = true;
	if (!UCGDevSettings::IsServerEconomy())
	{
		RefreshLocalState();
		SetEconomyReady(true);
		return;
	}
	// 이번 로드 인스턴스(본 세이브)에 별도 슬롯의 미확정 기억을 합친다 ― 요청 전·확정 직후의 기억 변화는 본 세이브보다 먼저 그쪽에 남는다
	RestoreUnresolvedOpsSlot();
	FetchState();
	if (bEconomyReady)
	{
		ResumePendingFacilityInstantFinishes();
		ResumePendingRewardClaims();
		if (UProjectOperationManager* Operations = GetGameInstance()->GetSubsystem<UProjectOperationManager>())
		{
			Operations->ResumePendingServerAccelerations();
			Operations->ResumePendingServerReruns();
		}
		if (UShopManagerSubsystem* Shop = GetGameInstance()->GetSubsystem<UShopManagerSubsystem>())
		{
			Shop->ResumePendingPurchases();
		}
	}
}

void UCloudEconomySubsystem::SetEconomyReady(bool bReady)
{
	if (bEconomyReady == bReady)
	{
		return;
	}

	bEconomyReady = bReady;

	// 풀렸으면 원인을 버린다 ― 남겨두면 다음 잠금에서 옛 원인으로 안내한다.
	// 쓰기 거절도 함께 푼다: 서버 경제는 `/player/state` 를 다시 적용한 지금이 재시도 계기다(아직 막혀 있으면 첫 쓰기가 다시 잠근다)
	if (bReady)
	{
		LastBlockCode = NAME_None;
		if (UCGDevSettings::IsServerEconomy())
		{
			WriteForbiddenPid.Reset();
		}
	}

	OnEconomyReady.Broadcast(bReady);
	if (bReady && UCGDevSettings::IsServerEconomy())
	{
		FacilityRetryCounts.Empty();
		RewardRetryAttempt = 0;
		RecruitRefundRetryAttempt = 0;
		ResumePendingJournals();
	}
}

void UCloudEconomySubsystem::ResumePendingJournals()
{
	if (!bEconomyReady || !UCGDevSettings::IsServerEconomy()) return;
	UGameInstance* GI = GetGameInstance();
	if (!GI) return;

	ResumePendingFacilityInstantFinishes();
	ResumePendingRewardClaims();
	ResumePendingRecruitRefunds();
	ResumeUnresolvedStatusChecks();
	// 운영 가속 저널은 운영 매니저가 소유한다(운영 적용이 그쪽 상태다)
	if (UProjectOperationManager* Operations = GI->GetSubsystem<UProjectOperationManager>())
	{
		Operations->ResumePendingServerAccelerations();
		Operations->ResumePendingServerReruns();
	}
	// 상점 저널도 상점이 소유한다(Money 차감·퀘스트 카운터가 그쪽 효과다)
	if (UShopManagerSubsystem* Shop = GI->GetSubsystem<UShopManagerSubsystem>())
	{
		Shop->ResumePendingPurchases();
	}
}

FString UCloudEconomySubsystem::CurrentAuthPid() const
{
	UGameInstance* GI = GetGameInstance();
	const UFirebaseAuthSubsystem* AuthMgr = GI ? GI->GetSubsystem<UFirebaseAuthSubsystem>() : nullptr;
	return AuthMgr ? AuthMgr->GetPid() : FString();
}

void UCloudEconomySubsystem::ScheduleStateRetry()
{
	StateRetryAttempt = FMath::Min(StateRetryAttempt + 1, 4);
	const float DelaySeconds = FCloudCommerceRules::RetryDelaySeconds(StateRetryAttempt);
	UE_LOG(LogTemp, Warning, TEXT("[CloudEconomy] state unresolved; retry in %.0fs"), DelaySeconds);
	if (UGameInstance* GI = GetGameInstance())
	{
		GI->GetTimerManager().SetTimer(StateRetryTimer, this, &UCloudEconomySubsystem::FetchState, DelaySeconds, false);
	}
}

ECloudBlockState UCloudEconomySubsystem::ClassifyBlock(FName LastFailureCode, bool bQueryInProgress)
{
	// 영구 차단이 최우선 ― 재시도가 돌고 있어도 풀리지 않으므로 "동기화 중" 은 거짓말이다
	if (LastFailureCode == CloudErr::Forbidden || LastFailureCode == CloudErr::AccountBanned)
	{
		return ECloudBlockState::PermanentlyBlocked;
	}

	if (bQueryInProgress)
	{
		return ECloudBlockState::Syncing;
	}

	// 코드가 없어도(백오프 대기) 재시도 예정이다 ― 멈춘 것을 "동기화 중" 으로 보이면 안 된다
	return ECloudBlockState::RetryPending;
}

FText UCloudEconomySubsystem::BlockStateMessage(ECloudBlockState State, const FText& CodeText)
{
	switch (State)
	{
	case ECloudBlockState::Syncing:
		return NSLOCTEXT("CloudEconomy", "BlockSyncing", "서버와 동기화 중입니다. 잠시만 기다려 주세요.");

	case ECloudBlockState::RetryPending:
		return NSLOCTEXT("CloudEconomy", "BlockRetryPending", "서버 연결이 끊겼습니다. 잠시 후 다시 시도합니다.");

	case ECloudBlockState::PermanentlyBlocked:
		// 안심 문구가 핵심이다 ― 지갑의 권위가 서버에 있으므로 "서버에 보관" 은 사실이고,
		// 이 말이 없으면 플레이어는 영구 차단을 재화 분실로 읽는다
		return FText::Format(
			NSLOCTEXT("CloudEconomy", "BlockForbidden",
				"{0} 고객센터에 문의해 주세요. 재화는 서버에 안전하게 보관되어 있습니다."),
			CodeText.IsEmpty() ? FCloudErrorTextRules::LastResort() : CodeText);

	default:
		return FText::GetEmpty();
	}
}

bool UCloudEconomySubsystem::ShouldKeepShortfallText(FName Code)
{
	return Code == CloudErr::InsufficientFunds || Code == CloudErr::InsufficientItems;
}

bool UCloudEconomySubsystem::IsCloudQueryInProgress() const
{
	if (!UCGDevSettings::IsServerEconomy()) return !bSaveLoaded;
	if (bFetchInFlight)
	{
		return true;
	}

	// 인증이 아직 안 붙었고 백오프로 멈춘 것도 아니면 교환·갱신이 진행 중이다
	UGameInstance* GI = GetGameInstance();
	const UFirebaseAuthSubsystem* AuthMgr = GI ? GI->GetSubsystem<UFirebaseAuthSubsystem>() : nullptr;
	if (AuthMgr && !AuthMgr->IsAuthReady() && !AuthMgr->IsAuthBackoffLocked())
	{
		return true;
	}

	// 인증은 붙었는데 세이브 로드를 기다리는 구간도 진행 중이다(게이트 두 조건, §7.2 ③)
	return bAuthReady && !bSaveLoaded;
}

ECloudBlockState UCloudEconomySubsystem::GetBlockState() const
{
	if (bEconomyReady)
	{
		return ECloudBlockState::None;
	}
	return ClassifyBlock(LastBlockCode, IsCloudQueryInProgress());
}

ECloudWriteRejection UCloudEconomySubsystem::ClassifyWriteRejection(int32 HttpStatus, FName Code)
{
	if (HttpStatus != 403)
	{
		return ECloudWriteRejection::None;
	}
	if (Code == CloudErr::AccountBanned)
	{
		return ECloudWriteRejection::AccountBanned;
	}
	return Code == CloudErr::Forbidden ? ECloudWriteRejection::Forbidden : ECloudWriteRejection::None;
}

bool UCloudEconomySubsystem::IsWriteForbiddenResponse(int32 HttpStatus, FName Code)
{
	return ClassifyWriteRejection(HttpStatus, Code) == ECloudWriteRejection::Forbidden;
}

bool UCloudEconomySubsystem::IsAccountBannedResponse(int32 HttpStatus, FName Code)
{
	return ClassifyWriteRejection(HttpStatus, Code) == ECloudWriteRejection::AccountBanned;
}

FName UCloudEconomySubsystem::ResolvePermanentBlockCode(bool bAccountBanned, bool bWriteForbidden, FName EconomyBlockCode)
{
	if (bAccountBanned)
	{
		return CloudErr::AccountBanned;
	}
	if (bWriteForbidden)
	{
		return CloudErr::Forbidden;
	}
	return ClassifyBlock(EconomyBlockCode, /*bQueryInProgress=*/false) == ECloudBlockState::PermanentlyBlocked
		? EconomyBlockCode
		: NAME_None;
}

ECloudWriteRejection UCloudEconomySubsystem::NotifyPermanentWriteRejection(int32 HttpStatus, FName Code, const FString& Source)
{
	const ECloudWriteRejection Rejection = ClassifyWriteRejection(HttpStatus, Code);
	if (Rejection == ECloudWriteRejection::Forbidden)
	{
		NotifyWriteForbidden(Source);
	}
	else if (Rejection == ECloudWriteRejection::AccountBanned)
	{
		UGameInstance* GI = GetGameInstance();
		UFirebaseAuthSubsystem* AuthMgr = GI ? GI->GetSubsystem<UFirebaseAuthSubsystem>() : nullptr;
		if (!AuthMgr)
		{
			UE_LOG(LogTemp, Error, TEXT("[CloudEconomy] %s fail code=ACCOUNT_BANNED http=403 ― 인증 서브시스템이 없어 정지 잠금을 걸지 못했다"), *Source);
		}
		else if (!AuthMgr->IsAccountBanned())
		{
			// 계정 단위 잠금 ― 인증 해제 방송(OnAuthReady false)이 서버 경제를 ACCOUNT_BANNED 영구 차단으로 잠그고, 경제 밖 쓰기는 인증 게이트에서 멈춘다
			UE_LOG(LogTemp, Error, TEXT("[CloudEconomy] %s fail code=ACCOUNT_BANNED http=403 ― 정지된 계정. 인증 쪽 정지 잠금으로 넘기고 저널은 남긴다"), *Source);
			AuthMgr->NotifyAccountBanned();
		}
	}
	return Rejection;
}

bool UCloudEconomySubsystem::IsWriteForbiddenForPid(const FString& ForbiddenPid, const FString& CurrentPid)
{
	return !ForbiddenPid.IsEmpty() && ForbiddenPid.Equals(CurrentPid, ESearchCase::CaseSensitive);
}

bool UCloudEconomySubsystem::IsWriteForbidden() const
{
	return IsWriteForbiddenForPid(WriteForbiddenPid, CurrentAuthPid());
}

void UCloudEconomySubsystem::NotifyWriteForbidden(const FString& Source)
{
	const FString Pid = CurrentAuthPid();
	if (!IsWriteForbiddenForPid(WriteForbiddenPid, Pid))
	{
		UE_LOG(LogTemp, Error,
			TEXT("[CloudEconomy] %s fail code=FORBIDDEN http=403 ― 서버 쓰기 영구 거절(삭제 중·미등록·비Shipping 빌드 게이트). 재시도를 멈추고 저널은 남긴다"),
			*Source);
	}
	WriteForbiddenPid = Pid;

	if (!UCGDevSettings::IsServerEconomy())
	{
		// 로컬 경제는 기기가 권위다 ― 지갑은 잠그지 않고 서버 쓰기(랭킹·도시·세션)만 멈춘다
		return;
	}
	// `/player/state` 의 FORBIDDEN 과 같은 영구 잠금 ― 모든 Resume* 가 경제 준비를 보므로 재시도 타이머가 더 보내지 않는다
	LastBlockCode = CloudErr::Forbidden;
	SetEconomyReady(false);
}

FString UCloudEconomySubsystem::AcquireIdToken() const
{
	UGameInstance* GI = GetGameInstance();
	const UFirebaseAuthSubsystem* AuthMgr = GI ? GI->GetSubsystem<UFirebaseAuthSubsystem>() : nullptr;
	return AuthMgr ? AuthMgr->GetIdToken() : FString();
}

FCloudEconomyApplyTargets UCloudEconomySubsystem::ResolveTargets() const
{
	FCloudEconomyApplyTargets Targets;

	if (UGameInstance* GI = GetGameInstance())
	{
		Targets.Resources = GI->GetSubsystem<UResourceItemManager>();
		Targets.Items = GI->GetSubsystem<UItemInventoryManager>();
		Targets.Shop = GI->GetSubsystem<UShopManagerSubsystem>();
		Targets.Attendance = GI->GetSubsystem<UAttendanceSubsystem>();
		Targets.Recruitment = GI->GetSubsystem<URecruitmentManagerSubsystem>();
		Targets.Save = GI->GetSubsystem<USaveLoadManager>();
	}

	return Targets;
}

void UCloudEconomySubsystem::FetchState()
{
	if (!UCGDevSettings::IsServerEconomy())
	{
		if (bSaveLoaded)
		{
			RefreshLocalState();
			SetEconomyReady(true);
		}
		return;
	}
	// ⑥이 ①보다 먼저 실행되면 빈 상태를 쓴다 ― 게이트는 인증과 세이브 로드 두 조건 모두다(§7.2)
	if (!bAuthReady || !bSaveLoaded)
	{
		return;
	}

	if (bFetchInFlight)
	{
		return;
	}

	FCloudRequest Request;
	Request.Verb = TEXT("GET");
	Request.Path = TEXT("/player/state");
	Request.IdToken = AcquireIdToken();
	Request.ContentType.Reset();
	Request.Tag = CloudEconomyTag;
	Request.Action = TEXT("state");

	bFetchInFlight = true;
	if (UGameInstance* TimerGI = GetGameInstance())
	{
		TimerGI->GetTimerManager().ClearTimer(StateRetryTimer);
	}

	const double StartSeconds = FPlatformTime::Seconds();
	const FString RequestPid = CurrentAuthPid();
	const FString RequestToken = Request.IdToken;
	TWeakObjectPtr<UCloudEconomySubsystem> WeakSelf(this);
	FCloudHttp::Send(Request, [WeakSelf, StartSeconds, RequestPid, RequestToken](const FCloudResponse& Response)
	{
		UCloudEconomySubsystem* Self = WeakSelf.Get();
		if (!Self)
		{
			return;
		}

		Self->bFetchInFlight = false;
		const int32 ElapsedMs = static_cast<int32>((FPlatformTime::Seconds() - StartSeconds) * 1000.0);

		// 조회 중 계정(토큰)이 바뀌었다 ― 이전 계정의 지갑을 새 계정 매니저·세이브에 쓰지 않고,
		// 조회 진행 중이라 건너뛰었던 새 토큰의 조회를 다시 보낸다
		if (Self->CurrentAuthPid() != RequestPid || Self->AcquireIdToken() != RequestToken)
		{
			UE_LOG(LogTemp, Warning, TEXT("[CloudEconomy] state response for previous auth ignored ms=%d"), ElapsedMs);
			Self->FetchState();
			return;
		}

		if (!Response.bOk)
		{
			UE_LOG(LogTemp, Warning, TEXT("[CloudEconomy] state fail code=%s op=- ms=%d"), *Response.Code, ElapsedMs);
			// 원인을 남긴다 ― 코드가 없으면 3상태 안내가 FORBIDDEN 을 재시도로 오분류한다
			Self->LastBlockCode = Response.Code.IsEmpty() ? NAME_None : FName(*Response.Code);
			Self->SetEconomyReady(false);

			// 일시 실패는 다시 조회한다 ― 인증 이벤트(최대 50분 뒤 토큰 갱신)까지 경제가 잠긴 채 남지 않게
			const int32 Status = Response.HttpStatus;
			if ((Status == 0 || Status == 408 || Status == 429 || Status >= 500) &&
				Self->LastBlockCode != CloudErr::Forbidden && Self->LastBlockCode != CloudErr::AccountBanned)
			{
				Self->ScheduleStateRetry();
			}

			if (Response.HttpStatus == 401)
			{
				UGameInstance* GI = Self->GetGameInstance();
				if (UFirebaseAuthSubsystem* AuthMgr = GI ? GI->GetSubsystem<UFirebaseAuthSubsystem>() : nullptr)
				{
					// AUTH_EXPIRED=갱신 후 1회 재시도, AUTH_INVALID=교환부터(설계서 §3.2)
					TWeakObjectPtr<UCloudEconomySubsystem> RetrySelf = WeakSelf;
					AuthMgr->NotifyAuthRejected(Response.Code, [RetrySelf](bool bRecovered)
					{
						if (UCloudEconomySubsystem* Retry = RetrySelf.Get())
						{
							if (bRecovered)
							{
								Retry->FetchState();
							}
						}
					});
				}
			}
			return;
		}

		if (UGameInstance* GI = Self->GetGameInstance())
		{
			if (UFirebaseAuthSubsystem* AuthMgr = GI->GetSubsystem<UFirebaseAuthSubsystem>())
			{
				AuthMgr->NotifyAuthAccepted();
			}
		}

		FServerEconomyState Parsed;
		FString ParseError;
		if (!FCloudEconomyData::ParseState(Response.State, Parsed, ParseError))
		{
			UE_LOG(LogTemp, Error, TEXT("[CloudEconomy] state fail code=INTERNAL op=- ms=%d msg=%s"), ElapsedMs, *ParseError);
			Self->LastBlockCode = CloudErr::Internal;
			Self->SetEconomyReady(false);
			return;
		}

		const bool bWasReady = Self->bEconomyReady;
		if (!Self->ApplyServerEconomyState(Parsed))
		{
			// ApplyServerEconomyState 가 이유를 로그한다
			return;
		}
		Self->StateRetryAttempt = 0;

		// 이미 열린 경제의 재조회(토큰 갱신·계정 전환)는 잠금 전이가 없어 SetEconomyReady 의 저널 재개를 타지 않는다 ―
		// 계정 불일치로 막혀 있던 새 계정의 저널을 여기서 보낸다
		if (bWasReady)
		{
			Self->ResumePendingJournals();
		}

		UE_LOG(LogTemp, Log, TEXT("[CloudEconomy] state ok op=- ms=%d"), ElapsedMs);
	});
}

bool UCloudEconomySubsystem::ApplyServerEconomyState(const FServerEconomyState& State)
{
	FString Error;
	if (!ApplyServerEconomyStateTo(State, ResolveTargets(), Error))
	{
		UE_LOG(LogTemp, Error, TEXT("[CloudEconomy] apply fail code=INTERNAL op=- ms=0 msg=%s"), *Error);
		LastBlockCode = CloudErr::Internal;
		return false;
	}

	LastState = State;
	SetEconomyReady(true);
	return true;
}

bool UCloudEconomySubsystem::ApplyServerEconomyStateTo(
	const FServerEconomyState& State,
	const FCloudEconomyApplyTargets& Targets,
	FString& OutError)
{
	// === 1단계: 검증. 하나라도 어긋나면 매니저를 건드리지 않는다(반쪽 상태 방지 ― 마지막에 저장 1회이므로) ===
	if (!FCloudEconomyData::ValidateState(State, OutError))
	{
		return false;
	}

	if (State.bHasWallet && (!Targets.Resources || !Targets.Recruitment))
	{
		OutError = TEXT("wallet 적용 대상(ResourceItemManager/RecruitmentManager) 없음");
		return false;
	}
	if (State.bHasInventory && !Targets.Items)
	{
		OutError = TEXT("inventory 적용 대상(ItemInventoryManager) 없음");
		return false;
	}
	if (State.bHasShop && !Targets.Shop)
	{
		OutError = TEXT("shop 적용 대상(ShopManagerSubsystem) 없음");
		return false;
	}
	if (State.bHasAttendance && !Targets.Attendance)
	{
		OutError = TEXT("attendance 적용 대상(AttendanceSubsystem) 없음");
		return false;
	}

	// === 2단계: 적용 ===
	if (State.bHasWallet)
	{
		const int64 LocalDiamond = Targets.Resources->GetResourceAmount(EResourceType::Diamond);
		if (LocalDiamond != State.Wallet.Diamond)
		{
			// 델타 저축으로 Diamond 만 건드린다 ― SetAllResources 는 전 자원을 다시 방송한다
			Targets.Resources->StoreResource(
				EResourceType::Diamond, State.Wallet.Diamond - LocalDiamond,
				/*bShouldSave=*/false, /*bShouldBroadcast=*/true);
		}

		FGachaRecruitmentData GachaData = Targets.Recruitment->GetGachaData();
		if (GachaData.Mileage.CurrentPoints != State.Wallet.Mileage)
		{
			GachaData.Mileage.CurrentPoints = State.Wallet.Mileage;
			Targets.Recruitment->SetGachaData(GachaData);
			Targets.Recruitment->OnMileageChanged.Broadcast(State.Wallet.Mileage);
		}
	}

	if (State.bHasInventory)
	{
		// 맵 교체다 ― 서버는 0 개 키를 싣지 않으므로 델타 적용이면 소모된 티켓이 로컬에 영원히 남는다(§4.2)
		Targets.Items->SetAllItems(
			FCloudEconomyData::BuildInventoryTarget(Targets.Items->GetAllItems(), State.Inventory));
	}

	if (State.bHasShop)
	{
		FShopSaveData ShopData = Targets.Shop->GetShopData();
		ShopData.PurchaseCounts = State.Shop.Counts;
		// 서버가 준 키는 "이 카운트가 유효한 현재 키" ― 그대로 넣어야 로컬이 다시 리셋하지 않는다
		ShopData.LastDailyKey = State.Shop.DailyKey;
		ShopData.LastWeeklyKey = State.Shop.WeeklyKey;
		Targets.Shop->SetShopData(ShopData);
		Targets.Shop->OnShopStockChanged.Broadcast();
	}

	if (State.bHasAttendance)
	{
		FAttendanceSaveData AttendanceData;
		AttendanceData.CycleDay = State.Attendance.CycleDay;
		AttendanceData.LastClaimDayKey = State.Attendance.LastClaimDayKey;
		AttendanceData.TotalDays = State.Attendance.TotalDays;
		Targets.Attendance->SetAttendanceData(AttendanceData);
		Targets.Attendance->OnAttendanceChanged.Broadcast();
	}

	// ranking 은 읽어 두기만 한다 ― 시총/주간매출 보고는 1-F 의 몫이고 로컬 권위가 아직 살아 있다

	// 적용 1회당 캐시 미러 저장 1회(§6.3 수용 기준). 매니저에 넣은 절이 없는 봉투(랭킹 보고 응답 = ranking·dayKey 만)는
	// 미러할 것이 없어 전체 저장을 건너뛴다
	const bool bAppliedManagerSection = State.bHasWallet || State.bHasInventory || State.bHasShop || State.bHasAttendance;
	if (Targets.Save && bAppliedManagerSection)
	{
		Targets.Save->SaveGameData();
	}

	return true;
}

// ===== 변경 요청 =====

bool UCloudEconomySubsystem::RejectWhenNotReady(const TCHAR* Action, FOnCloudOp& Done)
{
	if (bEconomyReady)
	{
		return false;
	}

	FCloudOpResult Result;
	Result.bOk = false;
	// 새 코드를 만들지 않는다 ― AUTH_REQUIRED 의 DT 문구가 "서버와 다시 연결하고 있습니다" 다(§7.2 안내)
	Result.Code = CloudErr::AuthRequired;
	Result.Message = TEXT("economy is locked until server state is applied");

	UE_LOG(LogTemp, Warning, TEXT("[CloudEconomy] %s fail code=%s op=- ms=0 (경제 잠금 ― 요청 미전송)"),
		Action, *Result.Code.ToString());

	Done.ExecuteIfBound(Result);
	return true;
}

bool UCloudEconomySubsystem::HasPendingFacilityInstantFinish(FName Reason, int32 Country, int32 Identity) const
{
	UGameInstance* GI = GetGameInstance();
	USaveLoadManager* Save = GI ? GI->GetSubsystem<USaveLoadManager>() : nullptr;
	const USaveGame_GameData* SaveData = Save ? Save->GetCurrentSaveData() : nullptr;
	if (!SaveData) return false;
	return SaveData->GameData.PendingFacilityInstantFinishes.ContainsByPredicate(
		[Reason, Country, Identity](const FFacilityInstantFinishTransaction& Entry)
		{
			return Entry.Reason == Reason && Entry.Country == Country && Entry.Identity == Identity;
		});
}

void UCloudEconomySubsystem::RequestFacilityInstantFinish(FName Reason, int64 Amount,
	const FCloudMeta& Meta, FOnCloudOp Done)
{
	if (RejectWhenNotReady(TEXT("facility.instantFinish"), Done)) return;
	UGameInstance* GI = GetGameInstance();
	USaveLoadManager* Save = GI ? GI->GetSubsystem<USaveLoadManager>() : nullptr;
	UResourceItemManager* Resources = GI ? GI->GetSubsystem<UResourceItemManager>() : nullptr;
	UTableManagerSubsystem* Tables = GI ? GI->GetSubsystem<UTableManagerSubsystem>() : nullptr;
	FFacilityInstantFinishTransaction Transaction;
	if (!Save || !Resources || !ReadFacilityTransaction(Reason, Amount, Meta, Tables, Transaction))
	{
		CompleteLocalOp(Done, false, CloudErr::BadRequest, 400);
		return;
	}
	if (Save->IsSaveLockedForDevMode())
	{
		UE_LOG(LogTemp, Error, TEXT("[CloudEconomy] facility request rejected: save is not durable"));
		CompleteLocalOp(Done, false, CloudErr::Internal, 500);
		return;
	}
	FGameSaveData Snapshot;
	if (!Save->BuildCurrentSnapshot(Snapshot))
	{
		CompleteLocalOp(Done, false, CloudErr::Internal, 500);
		return;
	}
	const FFacilityInstantFinishTransaction* Existing = Snapshot.PendingFacilityInstantFinishes.FindByPredicate(
		[&Transaction](const FFacilityInstantFinishTransaction& Entry)
		{
			return Entry.Reason == Transaction.Reason && Entry.Country == Transaction.Country &&
				Entry.Identity == Transaction.Identity;
		});
	if (Existing)
	{
		if (Existing->CycleStart != Transaction.CycleStart || Existing->Amount != Transaction.Amount ||
			Existing->RemainingSeconds != Transaction.RemainingSeconds ||
			Existing->DiscountBasisPoints != Transaction.DiscountBasisPoints ||
			Existing->Quantity != Transaction.Quantity ||
			!UCGDevSettings::IsServerEconomy() || FacilityOpsInFlight.Contains(Existing->OpId))
		{
			CompleteLocalOp(Done, false, CloudErr::BadRequest, 400);
			return;
		}
		DispatchFacilityInstantFinish(*Existing, MoveTemp(Done));
		return;
	}
	FGameSaveData CompletionCandidate = Snapshot;
	if (PrepareFacilityCompletion(CompletionCandidate, Transaction, GI, /*bNewRequest=*/true) != EFacilityCompletion::Applied)
	{
		CompleteLocalOp(Done, false, CloudErr::BadRequest, 400);
		return;
	}
	if (!UCGDevSettings::IsServerEconomy())
	{
		int64& Balance = CompletionCandidate.ResourceBank.FindOrAdd(EResourceType::Diamond);
		if (Amount <= 0 || Balance < Amount)
		{
			CompleteLocalOp(Done, false, CloudErr::InsufficientFunds, 409);
			return;
		}
		Balance -= Amount;
		if (!Save->CommitPreparedSnapshot(CompletionCandidate))
		{
			CompleteLocalOp(Done, false, CloudErr::Internal, 500);
			return;
		}
		Resources->SetAllResources(CompletionCandidate.ResourceBank, false);
		RefreshLocalState();
		PublishFacilityCompletion(GI, CompletionCandidate, Transaction);
		Resources->OnResourceChanged.Broadcast(EResourceType::Diamond, Resources->GetResourceAmount(EResourceType::Diamond));
		CompleteLocalOp(Done, true, NAME_None, 200);
		return;
	}
	Transaction.OpId = FCloudEconomyData::MakeOpId();
	const UFirebaseAuthSubsystem* Auth = GI ? GI->GetSubsystem<UFirebaseAuthSubsystem>() : nullptr;
	Transaction.Pid = Auth ? Auth->GetPid() : FString();
	if (Transaction.Pid.IsEmpty())
	{
		CompleteLocalOp(Done, false, CloudErr::AuthRequired, 401);
		return;
	}
	Snapshot.PendingFacilityInstantFinishes.Add(Transaction);
	if (!Save->CommitPreparedSnapshot(Snapshot))
	{
		CompleteLocalOp(Done, false, CloudErr::Internal, 500);
		return;
	}
	DispatchFacilityInstantFinish(Transaction, MoveTemp(Done));
}

void UCloudEconomySubsystem::DispatchFacilityInstantFinish(
	const FFacilityInstantFinishTransaction& Transaction, FOnCloudOp Done)
{
	if (Transaction.OpId.IsEmpty())
	{
		UE_LOG(LogTemp, Error, TEXT("[CloudEconomy] facility journal has no opId"));
		if (Done.IsBound()) CompleteLocalOp(Done, false, CloudErr::Internal, 500);
		return;
	}
	if (FacilityOpsInFlight.Contains(Transaction.OpId))
	{
		if (Done.IsBound()) CompleteLocalOp(Done, false, CloudErr::BadRequest, 400);
		return;
	}
	UGameInstance* GI = GetGameInstance();
	const UFirebaseAuthSubsystem* Auth = GI ? GI->GetSubsystem<UFirebaseAuthSubsystem>() : nullptr;
	if (Transaction.Pid.IsEmpty() || !Auth || Auth->GetPid() != Transaction.Pid)
	{
		if (!JournalAccountMismatchLogged.Contains(Transaction.OpId))
		{
			JournalAccountMismatchLogged.Add(Transaction.OpId);
			UE_LOG(LogTemp, Error, TEXT("[CloudEconomy] facility journal account mismatch op=%s; request blocked"),
				*Transaction.OpId.Left(8));
		}
		if (Done.IsBound()) CompleteLocalOp(Done, false, CloudErr::AuthInvalid, 401);
		return;
	}
	FacilityOpsInFlight.Add(Transaction.OpId);
	const TSharedRef<FJsonObject> Body = MakeShared<FJsonObject>();
	Body->SetStringField(TEXT("opId"), Transaction.OpId);
	Body->SetStringField(TEXT("currency"), CloudCurrency::Diamond.ToString());
	Body->SetNumberField(TEXT("amount"), static_cast<double>(Transaction.Amount));
	Body->SetStringField(TEXT("reason"), Transaction.Reason.ToString());
	Body->SetObjectField(TEXT("meta"), BuildMetaObject(FacilityMeta(Transaction)));
	const FString OpId = Transaction.OpId;
	SendEconomyOp(TEXT("/wallet/spend"), TEXT("facility.instantFinish"), OpId,
		SerializeEconomyJson(Body), FOnCloudOp::CreateWeakLambda(this,
			[this, OpId, Done](const FCloudOpResult& Result)
			{
				FinishFacilityInstantFinish(OpId, Result, Done);
			}), /*bAllowAuthRetry=*/true);
}

void UCloudEconomySubsystem::FinishFacilityInstantFinish(const FString& OpId,
	const FCloudOpResult& Result, FOnCloudOp Done)
{
	FacilityOpsInFlight.Remove(OpId);
	UGameInstance* GI = GetGameInstance();
	USaveLoadManager* Save = GI ? GI->GetSubsystem<USaveLoadManager>() : nullptr;
	FGameSaveData Snapshot;
	if (!Save || !Save->BuildCurrentSnapshot(Snapshot))
	{
		ScheduleFacilityInstantFinishRetry(OpId);
		FCloudOpResult Failed = Result;
		Failed.bOk = false;
		Failed.Code = CloudErr::Internal;
		Done.ExecuteIfBound(Failed);
		return;
	}
	const int32 Index = Snapshot.PendingFacilityInstantFinishes.IndexOfByPredicate(
		[&OpId](const FFacilityInstantFinishTransaction& Entry) { return Entry.OpId == OpId; });
	if (Index == INDEX_NONE)
	{
		UE_LOG(LogTemp, Error, TEXT("[CloudEconomy] facility journal missing for op=%s"), *OpId.Left(8));
		FCloudOpResult Failed = Result;
		Failed.bOk = false;
		Failed.Code = CloudErr::Internal;
		Done.ExecuteIfBound(Failed);
		return;
	}
	const FFacilityInstantFinishTransaction Transaction = Snapshot.PendingFacilityInstantFinishes[Index];
	if (Result.bOk)
	{
		const EFacilityCompletion Completion = PrepareFacilityCompletion(Snapshot, Transaction, GI, /*bNewRequest=*/false);
		if (Completion == EFacilityCompletion::Unrecoverable)
		{
			// 같은 opId 재전송은 서버의 같은 결제 영수증만 돌려받으므로 적용할 라인이 없으면 영원히 끝나지 않는다.
			// 결제분 환급 경로가 없어 저널만 닫고, 수동 보상을 위해 거래 식별자를 Error 로 남긴다.
			UE_LOG(LogTemp, Error,
				TEXT("[CloudEconomy] paid facility target gone op=%s reason=%s country=%d id=%d amount=%lld; journal closed without completion"),
				*OpId.Left(8), *Transaction.Reason.ToString(), Transaction.Country, Transaction.Identity, Transaction.Amount);
			Snapshot.PendingFacilityInstantFinishes.RemoveAt(Index);
			if (Save->CommitPreparedSnapshot(Snapshot))
			{
				FacilityRetryCounts.Remove(OpId);
			}
			else
			{
				UE_LOG(LogTemp, Error, TEXT("[CloudEconomy] paid facility journal clear failed op=%s"), *OpId.Left(8));
				ScheduleFacilityInstantFinishRetry(OpId);
			}
			FCloudOpResult Failed = Result;
			Failed.bOk = false;
			Failed.Code = CloudErr::Internal;
			Done.ExecuteIfBound(Failed);
			return;
		}
		if (Completion != EFacilityCompletion::Applied)
		{
			UE_LOG(LogTemp, Error, TEXT("[CloudEconomy] paid facility completion deferred op=%s"), *OpId.Left(8));
			ScheduleFacilityInstantFinishRetry(OpId);
			FCloudOpResult Failed = Result;
			Failed.bOk = false;
			Failed.Code = CloudErr::Internal;
			Done.ExecuteIfBound(Failed);
			return;
		}
		Snapshot.PendingFacilityInstantFinishes.RemoveAt(Index);
		if (!Save->CommitPreparedSnapshot(Snapshot))
		{
			UE_LOG(LogTemp, Error, TEXT("[CloudEconomy] paid facility commit failed op=%s"), *OpId.Left(8));
			ScheduleFacilityInstantFinishRetry(OpId);
			FCloudOpResult Failed = Result;
			Failed.bOk = false;
			Failed.Code = CloudErr::Internal;
			Done.ExecuteIfBound(Failed);
			return;
		}
		PublishFacilityCompletion(GI, Snapshot, Transaction);
		FacilityRetryCounts.Remove(OpId);
		Done.ExecuteIfBound(Result);
		return;
	}
	const bool bDefiniteNoCharge = Result.HttpStatus == 400 ||
		(Result.HttpStatus == 409 && Result.Code == CloudErr::InsufficientFunds);
	if (bDefiniteNoCharge)
	{
		Snapshot.PendingFacilityInstantFinishes.RemoveAt(Index);
		if (!Save->CommitPreparedSnapshot(Snapshot))
		{
			UE_LOG(LogTemp, Error, TEXT("[CloudEconomy] facility rejection journal clear failed op=%s"), *OpId.Left(8));
			ScheduleFacilityInstantFinishRetry(OpId);
		}
	}
	else if (Result.HttpStatus == 0 || Result.HttpStatus == 401 || Result.HttpStatus == 408 ||
		Result.HttpStatus == 429 || Result.HttpStatus >= 500)
	{
		ScheduleFacilityInstantFinishRetry(OpId);
	}
	Done.ExecuteIfBound(Result);
}

void UCloudEconomySubsystem::ScheduleFacilityInstantFinishRetry(const FString& OpId)
{
	const int32 Attempt = FMath::Min(FacilityRetryCounts.FindOrAdd(OpId) + 1, 4);
	FacilityRetryCounts.Add(OpId, Attempt);
	const float DelaySeconds = Attempt == 1 ? 5.0f : Attempt == 2 ? 10.0f : Attempt == 3 ? 30.0f : 60.0f;
	UE_LOG(LogTemp, Warning, TEXT("[CloudEconomy] facility op=%s unresolved; retry in %.0fs"), *OpId.Left(8), DelaySeconds);
	if (UWorld* World = GetWorld())
	{
		World->GetTimerManager().SetTimer(FacilityRetryTimer, this,
			&UCloudEconomySubsystem::ResumePendingFacilityInstantFinishes, DelaySeconds, false);
	}
}

void UCloudEconomySubsystem::ResumePendingFacilityInstantFinishes()
{
	if (!bEconomyReady || !UCGDevSettings::IsServerEconomy()) return;
	UGameInstance* GI = GetGameInstance();
	USaveLoadManager* Save = GI ? GI->GetSubsystem<USaveLoadManager>() : nullptr;
	const USaveGame_GameData* SaveData = Save ? Save->GetCurrentSaveData() : nullptr;
	if (!SaveData) return;
	const TArray<FFacilityInstantFinishTransaction> Pending = SaveData->GameData.PendingFacilityInstantFinishes;
	for (const FFacilityInstantFinishTransaction& Transaction : Pending)
	{
		if (!FacilityOpsInFlight.Contains(Transaction.OpId))
		{
			DispatchFacilityInstantFinish(Transaction, FOnCloudOp());
		}
	}
}

// ===== 보상 수령 (POST /reward/claim) =====

bool UCloudEconomySubsystem::RequestRewardClaim(const TArray<FString>& Sources, const TArray<FRewardClaimRoll>& Rolls)
{
	if (!UCGDevSettings::IsServerEconomy() || Sources.IsEmpty()) return false;
	UGameInstance* GI = GetGameInstance();
	const UFirebaseAuthSubsystem* Auth = GI ? GI->GetSubsystem<UFirebaseAuthSubsystem>() : nullptr;
	const FString Pid = Auth ? Auth->GetPid() : FString();
	USaveLoadManager* SaveManager = nullptr;
	if (Pid.IsEmpty() || !EnsureLocalSaveCache(SaveManager))
	{
		UE_LOG(LogTemp, Error, TEXT("[CloudEconomy] reward.claim not journaled (pid=%d save=%d sources=%d)"),
			Pid.IsEmpty() ? 0 : 1, bSaveLoaded ? 1 : 0, Sources.Num());
		return false;
	}

	TArray<FString> Unique;
	for (const FString& Source : Sources)
	{
		if (!Source.IsEmpty()) Unique.AddUnique(Source);
	}
	if (Unique.IsEmpty()) return false;

	USaveGame_GameData* SaveData = SaveManager->GetCurrentSaveData();
	for (int32 Start = 0; Start < Unique.Num(); Start += CloudRewardSource::MaxSourcesPerClaim)
	{
		FRewardClaimTransaction Transaction;
		Transaction.OpId = FCloudEconomyData::MakeOpId();
		Transaction.Pid = Pid;
		const int32 End = FMath::Min(Start + CloudRewardSource::MaxSourcesPerClaim, Unique.Num());
		for (int32 Index = Start; Index < End; ++Index)
		{
			Transaction.Sources.Add(Unique[Index]);
		}
		// 롤 결과는 그 출처가 실린 저널에만 붙는다 ― 서버는 sources 에 없는 출처의 롤을 400 으로 거절한다
		for (const FRewardClaimRoll& Roll : Rolls)
		{
			if (!Roll.Amounts.IsEmpty() && Transaction.Sources.Contains(Roll.Source)
				&& !Transaction.Rolls.ContainsByPredicate([&Roll](const FRewardClaimRoll& Added) { return Added.Source == Roll.Source; }))
			{
				Transaction.Rolls.Add(Roll);
			}
		}
		UE_LOG(LogTemp, Log, TEXT("[CloudEconomy] reward.claim journaled op=%s sources=%d rolls=%d first=%s"),
			*Transaction.OpId.Left(8), Transaction.Sources.Num(), Transaction.Rolls.Num(), *Transaction.Sources[0]);
		SaveData->GameData.PendingRewardClaims.Add(MoveTemp(Transaction));
	}

	// 다음 틱에 보낸다 ― 호출부의 수령 표시 저장이 먼저 끝나야 하고, 저장 실패로 롤백된 저널(미션)은 보내지 않는다
	GI->GetTimerManager().SetTimerForNextTick(this, &UCloudEconomySubsystem::ResumePendingRewardClaims);
	return true;
}

void UCloudEconomySubsystem::ResumePendingRewardClaims()
{
	if (!bEconomyReady || !UCGDevSettings::IsServerEconomy()) return;
	UGameInstance* GI = GetGameInstance();
	USaveLoadManager* Save = GI ? GI->GetSubsystem<USaveLoadManager>() : nullptr;
	const USaveGame_GameData* SaveData = Save ? Save->GetCurrentSaveData() : nullptr;
	if (!SaveData) return;
	const TArray<FRewardClaimTransaction> Pending = SaveData->GameData.PendingRewardClaims;
	for (const FRewardClaimTransaction& Transaction : Pending)
	{
		if (!RewardOpsInFlight.Contains(Transaction.OpId))
		{
			DispatchRewardClaim(Transaction);
		}
	}
}

void UCloudEconomySubsystem::DispatchRewardClaim(const FRewardClaimTransaction& Transaction)
{
	if (Transaction.OpId.IsEmpty() || Transaction.Sources.IsEmpty())
	{
		UE_LOG(LogTemp, Error, TEXT("[CloudEconomy] reward.claim journal is malformed (op=%s); dropped"), *Transaction.OpId.Left(8));
		RemoveRewardClaimJournal(Transaction.OpId);
		return;
	}
	if (!IsJournaledOpForCurrentAccount(TEXT("reward.claim"), Transaction.OpId))
	{
		if (!JournalAccountMismatchLogged.Contains(Transaction.OpId))
		{
			JournalAccountMismatchLogged.Add(Transaction.OpId);
			UE_LOG(LogTemp, Error, TEXT("[CloudEconomy] reward.claim journal account mismatch op=%s; request blocked"),
				*Transaction.OpId.Left(8));
		}
		return;
	}

	RewardOpsInFlight.Add(Transaction.OpId);
	const FString OpId = Transaction.OpId;
	SendEconomyOp(TEXT("/reward/claim"), TEXT("reward.claim"), OpId, BuildRewardClaimBody(Transaction),
		FOnCloudOp::CreateWeakLambda(this, [this, OpId](const FCloudOpResult& Result)
		{
			FinishRewardClaim(OpId, Result);
		}), /*bAllowAuthRetry=*/true);
}

FString UCloudEconomySubsystem::BuildRewardClaimBody(const FRewardClaimTransaction& Transaction)
{
	TArray<TSharedPtr<FJsonValue>> SourceValues;
	for (const FString& Source : Transaction.Sources)
	{
		SourceValues.Add(MakeShared<FJsonValueString>(Source));
	}
	const TSharedRef<FJsonObject> Body = MakeShared<FJsonObject>();
	Body->SetStringField(TEXT("opId"), Transaction.OpId);
	Body->SetArrayField(TEXT("sources"), SourceValues);

	// 롤이 없는 수령은 rolled 를 싣지 않는다 ― 서버 지문이 출처만으로 정해지는 기존 바디와 같게
	const TSharedRef<FJsonObject> Rolled = MakeShared<FJsonObject>();
	for (const FRewardClaimRoll& Roll : Transaction.Rolls)
	{
		if (Roll.Source.IsEmpty() || Roll.Amounts.IsEmpty()) continue;
		const TSharedRef<FJsonObject> Amounts = MakeShared<FJsonObject>();
		for (const TPair<FString, int32>& Amount : Roll.Amounts)
		{
			Amounts->SetNumberField(Amount.Key, Amount.Value);
		}
		Rolled->SetObjectField(Roll.Source, Amounts);
	}
	if (Rolled->Values.Num() > 0)
	{
		Body->SetObjectField(TEXT("rolled"), Rolled);
	}
	return SerializeEconomyJson(Body);
}

void UCloudEconomySubsystem::FinishRewardClaim(const FString& OpId, const FCloudOpResult& Result)
{
	RewardOpsInFlight.Remove(OpId);
	// 서버가 처리했는지 모르는 실패는 저널을 남기고 같은 opId 로 다시 보낸다(리플레이가 이중 지급을 막는다)
	const bool bUnresolved = !Result.bOk && (Result.HttpStatus == 0 || Result.HttpStatus == 401 ||
		Result.HttpStatus == 403 || Result.HttpStatus == 408 || Result.HttpStatus == 429 || Result.HttpStatus >= 500);
	if (bUnresolved)
	{
		ScheduleRewardClaimRetry();
		return;
	}
	if (Result.bOk)
	{
		RewardRetryAttempt = 0;
	}
	else if (!IsClaimBenign(Result.Code))
	{
		// 서버가 이 출처를 지급하지 않기로 확정했다 ― 기기 표시는 다음 동기화에서 서버 값으로 맞는다
		UE_LOG(LogTemp, Error, TEXT("[CloudEconomy] reward.claim rejected op=%s code=%s http=%d msg=%s"),
			*OpId.Left(8), *Result.Code.ToString(), Result.HttpStatus, *Result.Message);
	}
	RemoveRewardClaimJournal(OpId);
}

void UCloudEconomySubsystem::RemoveRewardClaimJournal(const FString& OpId)
{
	UGameInstance* GI = GetGameInstance();
	USaveLoadManager* Save = GI ? GI->GetSubsystem<USaveLoadManager>() : nullptr;
	USaveGame_GameData* SaveData = Save ? Save->GetCurrentSaveData() : nullptr;
	if (!SaveData) return;
	const int32 Removed = SaveData->GameData.PendingRewardClaims.RemoveAll(
		[&OpId](const FRewardClaimTransaction& Entry) { return Entry.OpId == OpId; });
	// 지운 기록은 늦게 저장돼도 된다 ― 남은 저널의 재전송은 리플레이·ALREADY_CLAIMED 로 끝난다
	if (Removed > 0) Save->RequestDeferredSave();
}

void UCloudEconomySubsystem::ScheduleRewardClaimRetry()
{
	RewardRetryAttempt = FMath::Min(RewardRetryAttempt + 1, 4);
	const float DelaySeconds = RewardRetryAttempt == 1 ? 5.0f : RewardRetryAttempt == 2 ? 10.0f : RewardRetryAttempt == 3 ? 30.0f : 60.0f;
	UE_LOG(LogTemp, Warning, TEXT("[CloudEconomy] reward.claim unresolved; retry in %.0fs"), DelaySeconds);
	if (UGameInstance* GI = GetGameInstance())
	{
		GI->GetTimerManager().SetTimer(RewardRetryTimer, this,
			&UCloudEconomySubsystem::ResumePendingRewardClaims, DelaySeconds, false);
	}
}

// ===== 채용 미고용분 환급 (POST /recruit/refund) =====

FString UCloudEconomySubsystem::BuildRecruitRefundBody(const FString& OpId, const FString& PaymentOpId, int32 Units)
{
	const TSharedRef<FJsonObject> Body = MakeShared<FJsonObject>();
	Body->SetStringField(TEXT("opId"), OpId);
	Body->SetStringField(TEXT("paymentOpId"), PaymentOpId);
	Body->SetNumberField(TEXT("units"), Units);
	return SerializeEconomyJson(Body);
}

bool UCloudEconomySubsystem::RequestRecruitRefund(const FString& PaymentOpId, int32 Units, FOnCloudOp Done)
{
	if (!UCGDevSettings::IsServerEconomy() || PaymentOpId.IsEmpty() || Units <= 0) return false;
	UGameInstance* GI = GetGameInstance();
	const UFirebaseAuthSubsystem* Auth = GI ? GI->GetSubsystem<UFirebaseAuthSubsystem>() : nullptr;
	const FString Pid = Auth ? Auth->GetPid() : FString();
	if (Pid.IsEmpty())
	{
		UE_LOG(LogTemp, Error, TEXT("[CloudEconomy] recruit.refund not journaled (no pid) payment=%s units=%d"),
			*PaymentOpId.Left(8), Units);
		return false;
	}
	// 서버는 결제당 1회만 환급한다 ― 같은 결제의 두 번째 요청은 ALREADY_CLAIMED 로 끝날 뿐이라 만들지 않는다
	if (PendingRecruitRefunds.ContainsByPredicate(
		[&PaymentOpId](const FCloudRecruitRefundRequest& Entry) { return Entry.PaymentOpId == PaymentOpId; }))
	{
		UE_LOG(LogTemp, Warning, TEXT("[CloudEconomy] recruit.refund already pending for payment=%s"), *PaymentOpId.Left(8));
		return false;
	}

	FCloudRecruitRefundRequest Request;
	Request.OpId = FCloudEconomyData::MakeOpId();
	Request.Pid = Pid;
	Request.PaymentOpId = PaymentOpId;
	Request.Units = Units;
	RecruitRefundCallbacks.Add(Request.OpId, MoveTemp(Done));
	PendingRecruitRefunds.Add(Request);
	UE_LOG(LogTemp, Log, TEXT("[CloudEconomy] recruit.refund journaled op=%s payment=%s units=%d"),
		*Request.OpId.Left(8), *PaymentOpId.Left(8), Units);

	// 경제가 잠겨 있으면 저널만 남긴다 ― 풀리는 순간(SetEconomyReady) 보낸다
	ResumePendingRecruitRefunds();
	return true;
}

void UCloudEconomySubsystem::ResumePendingRecruitRefunds()
{
	if (!bEconomyReady || !UCGDevSettings::IsServerEconomy()) return;
	const TArray<FCloudRecruitRefundRequest> Pending = PendingRecruitRefunds;
	for (const FCloudRecruitRefundRequest& Request : Pending)
	{
		if (!RecruitRefundOpsInFlight.Contains(Request.OpId))
		{
			DispatchRecruitRefund(Request);
		}
	}
}

void UCloudEconomySubsystem::DispatchRecruitRefund(const FCloudRecruitRefundRequest& Request)
{
	if (!IsJournaledOpForCurrentAccount(TEXT("recruit.refund"), Request.OpId))
	{
		// 요청을 만든 계정으로 돌아오면 그때 보낸다 ― 다른 계정 토큰으로 보내면 그 계정의 결제를 찾는다
		if (!JournalAccountMismatchLogged.Contains(Request.OpId))
		{
			JournalAccountMismatchLogged.Add(Request.OpId);
			UE_LOG(LogTemp, Error, TEXT("[CloudEconomy] recruit.refund journal account mismatch op=%s; request blocked"),
				*Request.OpId.Left(8));
		}
		return;
	}

	RecruitRefundOpsInFlight.Add(Request.OpId);
	const FString RequestOpId = Request.OpId;
	SendEconomyOp(TEXT("/recruit/refund"), TEXT("recruit.refund"), RequestOpId,
		BuildRecruitRefundBody(Request.OpId, Request.PaymentOpId, Request.Units),
		FOnCloudOp::CreateWeakLambda(this, [this, RequestOpId](const FCloudOpResult& Result)
		{
			FinishRecruitRefund(RequestOpId, Result);
		}), /*bAllowAuthRetry=*/true);
}

void UCloudEconomySubsystem::FinishRecruitRefund(const FString& OpId, const FCloudOpResult& Result)
{
	RecruitRefundOpsInFlight.Remove(OpId);
	// 서버가 처리했는지 모르는 실패는 저널을 남기고 같은 opId 로 다시 보낸다(리플레이가 이중 환급을 막는다)
	if (FCloudCommerceRules::Classify(Result) == ECloudOpResolution::Unresolved)
	{
		ScheduleRecruitRefundRetry();
		return;
	}
	if (Result.bOk)
	{
		RecruitRefundRetryAttempt = 0;
	}

	PendingRecruitRefunds.RemoveAll([&OpId](const FCloudRecruitRefundRequest& Entry) { return Entry.OpId == OpId; });
	FOnCloudOp Done;
	RecruitRefundCallbacks.RemoveAndCopyValue(OpId, Done);
	Done.ExecuteIfBound(Result);
}

void UCloudEconomySubsystem::ScheduleRecruitRefundRetry()
{
	RecruitRefundRetryAttempt = FMath::Min(RecruitRefundRetryAttempt + 1, 4);
	const float DelaySeconds = FCloudCommerceRules::RetryDelaySeconds(RecruitRefundRetryAttempt);
	UE_LOG(LogTemp, Warning, TEXT("[CloudEconomy] recruit.refund unresolved; retry in %.0fs"), DelaySeconds);
	if (UGameInstance* GI = GetGameInstance())
	{
		GI->GetTimerManager().SetTimer(RecruitRefundRetryTimer, this,
			&UCloudEconomySubsystem::ResumePendingRecruitRefunds, DelaySeconds, false);
	}
}

// ===== 운영 가속 (POST /operation/accelerate) =====

void UCloudEconomySubsystem::RequestOperationAcceleration(const FOperationAccelerationTransaction& Transaction, FOnCloudOp Done)
{
	if (!UCGDevSettings::IsServerEconomy() || Transaction.OpId.IsEmpty())
	{
		CompleteLocalOp(Done, false, CloudErr::BadRequest, 400);
		return;
	}
	if (RejectWhenNotReady(TEXT("operation.accelerate"), Done))
	{
		return;
	}
	const TSharedRef<FJsonObject> Body = MakeShared<FJsonObject>();
	Body->SetStringField(TEXT("opId"), Transaction.OpId);
	Body->SetStringField(TEXT("operationId"), Transaction.OperationId.ToString(EGuidFormats::DigitsWithHyphensLower));
	Body->SetNumberField(TEXT("revision"), Transaction.Revision);
	Body->SetStringField(TEXT("mode"), Transaction.bAllRemaining ? TEXT("all") : TEXT("one"));
	Body->SetNumberField(TEXT("tickets"), Transaction.Tickets);
	Body->SetNumberField(TEXT("totalSeconds"), Transaction.TotalSeconds);
	Body->SetNumberField(TEXT("elapsedSeconds"), Transaction.ElapsedSeconds);
	Body->SetNumberField(TEXT("halfLifeFrac"), Transaction.HalfLifeFrac);
	Body->SetNumberField(TEXT("volatility"), Transaction.Volatility);
	Body->SetNumberField(TEXT("undecayedRate"), Transaction.UndecayedRate);
	Body->SetNumberField(TEXT("pendingPayout"), Transaction.PendingPayout);
	SendEconomyOp(TEXT("/operation/accelerate"), TEXT("operation.accelerate"), Transaction.OpId,
		SerializeEconomyJson(Body), MoveTemp(Done), /*bAllowAuthRetry=*/true);
}

void UCloudEconomySubsystem::RequestOperationRerun(const FOperationRerunTransaction& Transaction, FOnCloudOp Done)
{
	const FString Action = UProjectOperationManager::GetRerunConsumeReason().ToString();
	if (!UCGDevSettings::IsServerEconomy() || Transaction.OpId.IsEmpty() || Transaction.Pid.IsEmpty())
	{
		CompleteLocalOp(Done, false, CloudErr::BadRequest, 400);
		return;
	}
	if (RejectWhenNotReady(*Action, Done)) return;
	const TSharedRef<FJsonObject> Body = MakeShared<FJsonObject>();
	Body->SetStringField(TEXT("opId"), Transaction.OpId);
	Body->SetStringField(TEXT("reason"), Action);
	Body->SetStringField(TEXT("item"), FCloudEconomyData::ItemTypeToName(EItemType::RerunTicket).ToString());
	Body->SetNumberField(TEXT("amount"), FMath::Max(1, Transaction.TicketCount));
	SendEconomyOp(TEXT("/item/consume"), Action, Transaction.OpId,
		SerializeEconomyJson(Body), MoveTemp(Done), /*bAllowAuthRetry=*/true);
}

// ===== 상점 · 쿠폰 · 랭킹 (POST /shop/purchase · /coupon/redeem · /ranking/report) =====

namespace
{
	FText CommerceCloudErrorText(UGameInstance* GI, FName Code)
	{
		const UTableManagerSubsystem* Tables = GI ? GI->GetSubsystem<UTableManagerSubsystem>() : nullptr;
		return Tables ? Tables->GetCloudErrorText(Code) : FCloudErrorTextRules::LastResort();
	}

	// 쿠폰의 BAD_REQUEST 는 형식 위반뿐이다 ― DT 공통 문구("잠시 후 다시")는 오타를 재시도로 안내한다
	FText CommerceCouponFormatText()
	{
		return NSLOCTEXT("Coupon", "InvalidFormat", "쿠폰 코드는 영문과 숫자 6~16자입니다.");
	}
}

void UCloudEconomySubsystem::RequestShopPurchase(const FShopPurchaseTransaction& Transaction, FOnCloudOp Done)
{
	if (!UCGDevSettings::IsServerEconomy() || Transaction.OpId.IsEmpty() || Transaction.RowName.IsNone())
	{
		CompleteLocalOp(Done, false, CloudErr::BadRequest, 400);
		return;
	}
	if (RejectWhenNotReady(TEXT("shop.purchase"), Done))
	{
		return;
	}
	SendEconomyOp(TEXT("/shop/purchase"), TEXT("shop.purchase"), Transaction.OpId,
		FCloudCommerceRules::BuildShopPurchaseBody(Transaction), MoveTemp(Done), /*bAllowAuthRetry=*/true);
}

FName UCloudEconomySubsystem::CouponActionKey()
{
	static const FName Key(TEXT("coupon.redeem"));
	return Key;
}

void UCloudEconomySubsystem::RequestCouponRedeem(const FString& RawCode, FOnCouponRedeemed Done)
{
	FCouponRedeemOutcome Outcome;
	UGameInstance* GI = GetGameInstance();

	if (UCGDevSettings::IsOfflineMode())
	{
		Outcome.Message = NSLOCTEXT("Coupon", "Offline", "오프라인 모드에서는 쿠폰을 사용할 수 없습니다.");
		UE_LOG(LogTemp, Warning, TEXT("[CloudEconomy] coupon.redeem fail code=OFFLINE op=- ms=0 (요청 미전송)"));
		Done.ExecuteIfBound(Outcome);
		return;
	}

	FString Code;
	if (!FCloudCommerceRules::NormalizeCouponCode(RawCode, Code))
	{
		Outcome.Code = CloudErr::BadRequest;
		Outcome.Message = CommerceCouponFormatText();
		UE_LOG(LogTemp, Warning, TEXT("[CloudEconomy] coupon.redeem fail code=BAD_REQUEST op=- ms=0 (형식 위반 ― 요청 미전송)"));
		Done.ExecuteIfBound(Outcome);
		return;
	}
	Outcome.NormalizedCode = Code;

	const UFirebaseAuthSubsystem* Auth = GI ? GI->GetSubsystem<UFirebaseAuthSubsystem>() : nullptr;
	const FString Pid = Auth ? Auth->GetPid() : FString();
	// 서버 경제는 지급이 state 로 들어오므로 상태가 적용돼 있어야 하고, 로컬 경제는 인증과 세이브만 있으면 된다
	const bool bReady = UCGDevSettings::IsServerEconomy()
		? bEconomyReady
		: (Auth && Auth->IsAuthReady() && bSaveLoaded);
	const bool bWriteForbidden = IsWriteForbidden();
	// 정지는 인증을 내려 bReady 를 false 로 만든다 ― 로컬 경제에서도 "다시 연결 중"이 아니라 정지 안내가 나가야 한다
	const bool bAccountBanned = Auth && Auth->IsAccountBanned();
	if (!bReady || Pid.IsEmpty() || bWriteForbidden || bAccountBanned)
	{
		// 영구 차단(정지·쓰기 거절·FORBIDDEN 잠금)은 "다시 연결 중"이 아니다 ― 공용 3상태 안내와 같은 영구 차단 문구를 쓴다
		const FName PermanentCode = ResolvePermanentBlockCode(bAccountBanned, bWriteForbidden,
			(UCGDevSettings::IsServerEconomy() && !bEconomyReady) ? LastBlockCode : NAME_None);
		const bool bPermanentlyBlocked = !PermanentCode.IsNone();
		Outcome.Code = bPermanentlyBlocked ? PermanentCode : CloudErr::AuthRequired;
		Outcome.Message = bPermanentlyBlocked
			? BlockStateMessage(ECloudBlockState::PermanentlyBlocked, CommerceCloudErrorText(GI, Outcome.Code))
			: CommerceCloudErrorText(GI, Outcome.Code);
		UE_LOG(LogTemp, Warning, TEXT("[CloudEconomy] coupon.redeem fail code=%s op=- ms=0 (서버 준비 전·영구 차단 ― 요청 미전송)"),
			*Outcome.Code.ToString());
		Done.ExecuteIfBound(Outcome);
		return;
	}

	if (!BeginPendingAction(CouponActionKey()))
	{
		Outcome.Message = NSLOCTEXT("Coupon", "Busy", "쿠폰을 확인하고 있습니다.");
		Done.ExecuteIfBound(Outcome);
		return;
	}

	const FString ReuseKey = Pid + TEXT(":") + Code;
	FString OpId = UnresolvedCouponOps.FindRef(ReuseKey);
	if (OpId.IsEmpty())
	{
		OpId = FCloudEconomyData::MakeOpId();
	}

	SendEconomyOp(TEXT("/coupon/redeem"), TEXT("coupon.redeem"), OpId, FCloudCommerceRules::BuildCouponBody(OpId, Code),
		FOnCloudOp::CreateWeakLambda(this, [this, ReuseKey, OpId, Code, Done](const FCloudOpResult& Result)
		{
			FinishCouponRedeem(ReuseKey, OpId, Code, Result, Done);
		}), /*bAllowAuthRetry=*/true);
}

void UCloudEconomySubsystem::FinishCouponRedeem(const FString& ReuseKey, const FString& OpId, const FString& Code,
	const FCloudOpResult& Result, FOnCouponRedeemed Done)
{
	EndPendingAction(CouponActionKey());

	if (FCloudCommerceRules::ShouldReuseCouponOpId(Result))
	{
		// 서버가 처리했는지 모른다 ― 같은 코드를 다시 넣으면 이 opId 로 보내 영수증을 받는다(두 번 지급되지 않는다)
		UnresolvedCouponOps.Add(ReuseKey, OpId);
	}
	else
	{
		UnresolvedCouponOps.Remove(ReuseKey);
	}

	FCouponRedeemOutcome Outcome;
	Outcome.NormalizedCode = Code;
	Outcome.bReplayed = Result.bReplayed;
	UGameInstance* GI = GetGameInstance();

	if (Result.bOk)
	{
		FString ParseError;
		if (!FCloudCommerceRules::ParseCouponResult(Result.Result, Outcome.Campaign, Outcome.Rewards, ParseError))
		{
			// 서버는 사용을 기록했다 ― 서버 경제는 state 가 이미 반영했지만 로컬 경제는 지급 근거를 잃는다
			UE_LOG(LogTemp, Error, TEXT("[CloudEconomy] coupon.redeem result parse fail op=%s msg=%s"), *OpId.Left(8), *ParseError);
		}
		if (!UCGDevSettings::IsServerEconomy())
		{
			GrantCouponRewardsOnDevice(Outcome.Rewards);
		}
		Outcome.bOk = true;
		Outcome.Message = NSLOCTEXT("Coupon", "Redeemed", "쿠폰이 적용되었습니다.");
		UE_LOG(LogTemp, Log, TEXT("[CloudEconomy] coupon.redeem applied op=%s campaign=%s rewards=%d replayed=%d deviceGrant=%d"),
			*OpId.Left(8), *Outcome.Campaign, Outcome.Rewards.Num(), Result.bReplayed ? 1 : 0,
			UCGDevSettings::IsServerEconomy() ? 0 : 1);
	}
	else
	{
		Outcome.Code = Result.Code.IsNone() ? CloudErr::Internal : Result.Code;
		Outcome.Message = Outcome.Code == CloudErr::BadRequest
			? CommerceCouponFormatText()
			: ClassifyWriteRejection(Result.HttpStatus, Outcome.Code) != ECloudWriteRejection::None
				? BlockStateMessage(ECloudBlockState::PermanentlyBlocked, CommerceCloudErrorText(GI, Outcome.Code))
				: CommerceCloudErrorText(GI, Outcome.Code);
		if (Outcome.Code == CloudErr::CouponRateLimited)
		{
			UE_LOG(LogTemp, Warning, TEXT("[CloudEconomy] coupon.redeem rate limited op=%s ― opId 를 버리고 재시도하지 않는다"), *OpId.Left(8));
		}
	}

	Done.ExecuteIfBound(Outcome);
}

void UCloudEconomySubsystem::GrantCouponRewardsOnDevice(const TArray<FCouponReward>& Rewards)
{
	UGameInstance* GI = GetGameInstance();
	if (!GI)
	{
		return;
	}

	TArray<FMissionReward> DeviceRewards;
	int64 MileageGain = 0;
	for (const FCouponReward& Reward : Rewards)
	{
		switch (Reward.Kind)
		{
		case FCouponReward::EKind::Diamond:
		{
			FMissionReward& Entry = DeviceRewards.AddDefaulted_GetRef();
			Entry.ResourceType = EResourceType::Diamond;
			Entry.Amount = Reward.Amount;
			break;
		}
		case FCouponReward::EKind::Item:
		{
			FMissionReward& Entry = DeviceRewards.AddDefaulted_GetRef();
			Entry.ItemType = Reward.Item;
			Entry.ItemAmount = Reward.Amount;
			break;
		}
		case FCouponReward::EKind::Mileage:
			MileageGain += Reward.Amount;
			break;
		default:
			UE_LOG(LogTemp, Error, TEXT("[CloudEconomy] coupon reward not grantable on device key=%s amount=%d"),
				*Reward.Key.ToString(), Reward.Amount);
			break;
		}
	}

	// 출처 없는 기기 지급 경로 ― 로컬 경제라 다이아·아이템이 기기 매니저에 바로 들어간다
	FRewardGrant::Commit(GI, DeviceRewards);

	if (MileageGain > 0)
	{
		if (URecruitmentManagerSubsystem* Recruitment = GI->GetSubsystem<URecruitmentManagerSubsystem>())
		{
			FGachaRecruitmentData GachaData = Recruitment->GetGachaData();
			GachaData.Mileage.CurrentPoints = static_cast<int32>(FMath::Min<int64>(
				MAX_int32, static_cast<int64>(GachaData.Mileage.CurrentPoints) + MileageGain));
			Recruitment->SetGachaData(GachaData);
			Recruitment->OnMileageChanged.Broadcast(GachaData.Mileage.CurrentPoints);
		}
	}

	RefreshLocalState();
	if (USaveLoadManager* Save = GI->GetSubsystem<USaveLoadManager>())
	{
		Save->SaveGameData();
	}
}

void UCloudEconomySubsystem::RequestRankingReport(const FRankingReportTransaction& Transaction, FOnCloudOp Done)
{
	if (UCGDevSettings::IsOfflineMode() || !Transaction.IsPending() || Transaction.Body.IsEmpty())
	{
		CompleteLocalOp(Done, false, CloudErr::BadRequest, 400);
		return;
	}

	UGameInstance* GI = GetGameInstance();
	const UFirebaseAuthSubsystem* Auth = GI ? GI->GetSubsystem<UFirebaseAuthSubsystem>() : nullptr;
	if (!Auth || !Auth->IsAuthReady())
	{
		// 상태 0 = "처리 여부 모름" 쪽 ― 인증이 붙으면 랭킹 매니저가 같은 저널을 다시 보낸다
		FCloudOpResult NotReady;
		NotReady.Code = CloudErr::AuthRequired;
		NotReady.Message = TEXT("firebase auth is not ready");
		UE_LOG(LogTemp, Warning, TEXT("[CloudEconomy] ranking.report fail code=%s op=%s ms=0 (인증 대기 ― 요청 미전송)"),
			*NotReady.Code.ToString(), *Transaction.OpId.Left(8));
		Done.ExecuteIfBound(NotReady);
		return;
	}

	// 저널의 바디를 그대로 보낸다 ― 다시 만들면 같은 opId 에 다른 지문이 되어 409 OP_ID_MISMATCH 다
	SendEconomyOp(TEXT("/ranking/report"), TEXT("ranking.report"), Transaction.OpId, Transaction.Body,
		MoveTemp(Done), /*bAllowAuthRetry=*/true);
}

bool UCloudEconomySubsystem::IsJournaledAction(const FString& Action)
{
	return Action == TEXT("facility.instantFinish") || Action == TEXT("reward.claim") || Action == TEXT("operation.accelerate")
		|| Action == TEXT("operation.rerun") || Action == TEXT("shop.purchase") || Action == TEXT("ranking.report") || Action == TEXT("recruit.refund");
}

bool UCloudEconomySubsystem::IsJournaledOpForCurrentAccount(const FString& Action, const FString& OpId) const
{
	if (!IsJournaledAction(Action)) return true;
	UGameInstance* GI = GetGameInstance();
	if (Action == TEXT("recruit.refund"))
	{
		// 채용 환급 저널은 세이브가 아니라 세션 메모리에 있다
		const UFirebaseAuthSubsystem* RefundAuth = GI ? GI->GetSubsystem<UFirebaseAuthSubsystem>() : nullptr;
		const FCloudRecruitRefundRequest* Entry = PendingRecruitRefunds.FindByPredicate(
			[&OpId](const FCloudRecruitRefundRequest& Value) { return Value.OpId == OpId; });
		return Entry && RefundAuth && !Entry->Pid.IsEmpty() && RefundAuth->GetPid() == Entry->Pid;
	}
	USaveLoadManager* Save = GI ? GI->GetSubsystem<USaveLoadManager>() : nullptr;
	const USaveGame_GameData* SaveData = Save ? Save->GetCurrentSaveData() : nullptr;
	const UFirebaseAuthSubsystem* Auth = GI ? GI->GetSubsystem<UFirebaseAuthSubsystem>() : nullptr;
	if (!SaveData || !Auth) return false;
	const FGameSaveData& Data = SaveData->GameData;
	const FString* JournalPid = nullptr;
	if (Action == TEXT("facility.instantFinish"))
	{
		const FFacilityInstantFinishTransaction* Entry = Data.PendingFacilityInstantFinishes.FindByPredicate(
			[&OpId](const FFacilityInstantFinishTransaction& Value) { return Value.OpId == OpId; });
		JournalPid = Entry ? &Entry->Pid : nullptr;
	}
	else if (Action == TEXT("reward.claim"))
	{
		const FRewardClaimTransaction* Entry = Data.PendingRewardClaims.FindByPredicate(
			[&OpId](const FRewardClaimTransaction& Value) { return Value.OpId == OpId; });
		JournalPid = Entry ? &Entry->Pid : nullptr;
	}
	else if (Action == TEXT("shop.purchase"))
	{
		const FShopPurchaseTransaction* Entry = Data.PendingShopPurchases.FindByPredicate(
			[&OpId](const FShopPurchaseTransaction& Value) { return Value.OpId == OpId; });
		JournalPid = Entry ? &Entry->Pid : nullptr;
	}
	else if (Action == TEXT("ranking.report"))
	{
		JournalPid = Data.PendingRankingReport.OpId == OpId ? &Data.PendingRankingReport.Pid : nullptr;
	}
	else if (Action == TEXT("operation.rerun"))
	{
		const FOperationRerunTransaction* Entry = Data.PendingOperationReruns.FindByPredicate(
			[&OpId](const FOperationRerunTransaction& Value) { return Value.OpId == OpId; });
		JournalPid = Entry ? &Entry->Pid : nullptr;
	}
	else
	{
		const FOperationAccelerationTransaction* Entry = Data.PendingOperationAccelerations.FindByPredicate(
			[&OpId](const FOperationAccelerationTransaction& Value) { return Value.OpId == OpId; });
		JournalPid = Entry ? &Entry->Pid : nullptr;
	}
	return JournalPid && !JournalPid->IsEmpty() && Auth->GetPid() == *JournalPid;
}

void UCloudEconomySubsystem::RequestSpend(FName Currency, int64 Amount, FName Reason, const FCloudMeta& Meta, FOnCloudOp Done,
	const FString& ReuseScope)
{
	if (Reason == FName(TEXT("mine.instantFinish")) || Reason == FName(TEXT("factory.instantFinish")))
	{
		CompleteLocalOp(Done, false, CloudErr::BadRequest, 400);
		return;
	}
	if (!UCGDevSettings::IsServerEconomy())
	{
		RequestLocalSpend(Currency, Amount, Reason, Meta, MoveTemp(Done));
		return;
	}
	if (RejectWhenNotReady(TEXT("wallet.spend"), Done))
	{
		return;
	}

	// 앞선 같은 지출이 처리 여부를 모른 채 끝났으면(이전 실행 포함) 그 opId 로 다시 보낸다 ― 서버가 이미 차감했다면 영수증 리플레이로 끝난다
	const FString ReuseKey = BuildSpendReuseKey(CurrentAuthPid(), Currency, Reason, Meta, ReuseScope);
	bool bResent = false;
	const FString OpId = AcquireReusableOpId(ReuseKey, Amount, TEXT("wallet.spend"), bResent);

	const TSharedRef<FJsonObject> Body = MakeShared<FJsonObject>();
	Body->SetStringField(TEXT("opId"), OpId);
	Body->SetStringField(TEXT("currency"), Currency.ToString());
	Body->SetNumberField(TEXT("amount"), static_cast<double>(Amount));
	Body->SetStringField(TEXT("reason"), Reason.ToString());
	if (Meta.Num() > 0)
	{
		Body->SetObjectField(TEXT("meta"), BuildMetaObject(Meta));
	}

	SendEconomyOp(TEXT("/wallet/spend"), TEXT("wallet.spend"), OpId, SerializeEconomyJson(Body),
		FOnCloudOp::CreateWeakLambda(this, [this, ReuseKey, OpId, Amount, bResent, Done](const FCloudOpResult& Result)
		{
			SettleReusableOp(ReuseKey, OpId, Amount, Result, TEXT("wallet.spend"));
			Done.ExecuteIfBound(ResolveResentResultForCaller(Result, bResent));
		}), /*bAllowAuthRetry=*/true);
}

FString UCloudEconomySubsystem::BuildSpendReuseKey(const FString& Pid, FName Currency, FName Reason, const FCloudMeta& Meta,
	const FString& Scope)
{
	// 서버 지문은 meta 키를 정렬해 만든다 ― 같은 meta 를 다른 순서로 담아도 같은 행동이다
	TArray<FString> MetaKeys;
	Meta.GetKeys(MetaKeys);
	MetaKeys.Sort();

	// 엔드포인트를 앞에 둔다 ― 소모 키와 한 배열에 섞여도 겹치지 않는다
	FString Key = FString::Printf(TEXT("wallet.spend|%s|%s|%s"), *Pid, *Currency.ToString(), *Reason.ToString());
	for (const FString& MetaKey : MetaKeys)
	{
		const FCloudMetaValue& Value = Meta.FindChecked(MetaKey);
		switch (Value.Kind)
		{
		case FCloudMetaValue::EKind::Number:
			Key += FString::Printf(TEXT("|%s=n:%.17g"), *MetaKey, Value.NumberValue);
			break;
		case FCloudMetaValue::EKind::Bool:
			Key += FString::Printf(TEXT("|%s=b:%d"), *MetaKey, Value.bBoolValue ? 1 : 0);
			break;
		default:
			Key += FString::Printf(TEXT("|%s=s:%s"), *MetaKey, *Value.StringValue);
			break;
		}
	}
	// 대상은 meta 키와 섞이지 않는 표식으로 붙인다 ― 서버 지문에는 없는 키 전용 구분이다
	if (!Scope.IsEmpty())
	{
		Key += FString::Printf(TEXT("|@%s"), *Scope);
	}
	return Key;
}

FString UCloudEconomySubsystem::BuildConsumeReuseKey(const FString& Pid, FName Reason, FName Item)
{
	return FString::Printf(TEXT("item.consume|%s|%s|%s"), *Pid, *Reason.ToString(), *Item.ToString());
}

FString UCloudEconomySubsystem::ClaimUnresolvedOp(const TArray<FCloudUnresolvedOp>& Records, const TSet<FString>& OpsInFlight,
	const FString& Key, int64 Amount)
{
	const FCloudUnresolvedOp* Oldest = nullptr;
	for (const FCloudUnresolvedOp& Entry : Records)
	{
		// 수량이 다르면 같은 opId 에 다른 바디라 409 OP_ID_MISMATCH 다 ― 다시 보낼 수 없지만, 차감됐을 수 있어 결제 상태 조회 몫으로 남긴다.
		// 나가 있는 opId 는 두 요청에 동시에 싣지 않는다 ― 둘 다 성공으로 돌아오면 한 번 치른 값으로 효과가 두 번 적용된다
		if (Entry.ReuseKey != Key || Entry.Amount != Amount || Entry.OpId.IsEmpty() || OpsInFlight.Contains(Entry.OpId))
		{
			continue;
		}
		if (!Oldest || Entry.RecordedUnix < Oldest->RecordedUnix)
		{
			Oldest = &Entry;
		}
	}
	return Oldest ? Oldest->OpId : FString();
}

bool UCloudEconomySubsystem::RememberOutgoingOp(TArray<FCloudUnresolvedOp>& Records, const FString& Key, const FString& OpId,
	int64 Amount, int64 NowUnix)
{
	if (Key.IsEmpty() || OpId.IsEmpty()
		|| Records.ContainsByPredicate([&OpId](const FCloudUnresolvedOp& Entry) { return Entry.OpId == OpId; }))
	{
		return false;
	}
	if (Records.Num() >= MaxUnresolvedOps)
	{
		int32 OldestIndex = 0;
		for (int32 Candidate = 1; Candidate < Records.Num(); ++Candidate)
		{
			if (Records[Candidate].RecordedUnix < Records[OldestIndex].RecordedUnix)
			{
				OldestIndex = Candidate;
			}
		}
		UE_LOG(LogTemp, Warning, TEXT("[CloudEconomy] 미확정 기억 상한(%d) ― 가장 오래된 기억을 버린다 op=%s key=%s"),
			MaxUnresolvedOps, *Records[OldestIndex].OpId.Left(8), *Records[OldestIndex].ReuseKey);
		Records.RemoveAt(OldestIndex);
	}
	FCloudUnresolvedOp& Added = Records.AddDefaulted_GetRef();
	Added.ReuseKey = Key;
	Added.OpId = OpId;
	Added.Amount = Amount;
	Added.RecordedUnix = NowUnix;
	return true;
}

ECloudUnresolvedOpChange UCloudEconomySubsystem::RecordUnresolvedOutcome(TArray<FCloudUnresolvedOp>& Records, const FString& Key,
	const FString& OpId, int64 Amount, const FCloudOpResult& Result, int64 NowUnix)
{
	if (FCloudCommerceRules::Classify(Result) == ECloudOpResolution::Unresolved)
	{
		// 보내기 전에 남긴 기억이 있으면 그대로 ― 처음 기억한 시각을 지킨다(서버 영수증은 첫 처리 때 생겼을 수 있다).
		// 없으면(요청 전에 기억할 캐시가 없었다 등) 지금 남긴다
		return RememberOutgoingOp(Records, Key, OpId, Amount, NowUnix)
			? ECloudUnresolvedOpChange::Remembered : ECloudUnresolvedOpChange::None;
	}
	// 성공·확정 거절 ― 이 opId 의 기억만 지운다. 같은 행동이라도 다른 opId 의 기억은 그 요청의 결과가 정한다
	const int32 Removed = Records.RemoveAll([&OpId](const FCloudUnresolvedOp& Entry) { return Entry.OpId == OpId; });
	return Removed > 0 ? ECloudUnresolvedOpChange::Forgotten : ECloudUnresolvedOpChange::None;
}

int32 UCloudEconomySubsystem::MergeUnresolvedOps(TArray<FCloudUnresolvedOp>& Into, const TArray<FCloudUnresolvedOp>& From)
{
	int32 Changed = 0;
	for (const FCloudUnresolvedOp& Entry : From)
	{
		if (Entry.OpId.IsEmpty())
		{
			continue;
		}
		FCloudUnresolvedOp* Existing = Into.FindByPredicate([&Entry](const FCloudUnresolvedOp& Value) { return Value.OpId == Entry.OpId; });
		if (!Existing)
		{
			Into.Add(Entry);
			++Changed;
		}
		else if (Entry.bChargedReported && !Existing->bChargedReported)
		{
			// 한쪽에만 남은 안내 표시를 잃으면 같은 결제를 다시 묻고 같은 안내를 또 띄운다
			Existing->bChargedReported = true;
			++Changed;
		}
	}
	return Changed;
}

FString UCloudEconomySubsystem::UnresolvedOpsSlotName(const FString& ActiveSaveSlot)
{
	return ActiveSaveSlot + TEXT("_UnresolvedOps");
}

bool UCloudEconomySubsystem::WriteUnresolvedOpsSlot(const FString& SlotName, const TArray<FCloudUnresolvedOp>& Records)
{
	UCloudUnresolvedOpsSave* SlotData = NewObject<UCloudUnresolvedOpsSave>(GetTransientPackage());
	SlotData->Ops = Records;
	return UGameplayStatics::SaveGameToSlot(SlotData, SlotName, 0);
}

bool UCloudEconomySubsystem::ReadUnresolvedOpsSlot(const FString& SlotName, TArray<FCloudUnresolvedOp>& OutRecords)
{
	OutRecords.Reset();
	if (!UGameplayStatics::DoesSaveGameExist(SlotName, 0))
	{
		return true;
	}
	const UCloudUnresolvedOpsSave* SlotData = Cast<UCloudUnresolvedOpsSave>(UGameplayStatics::LoadGameFromSlot(SlotName, 0));
	if (!SlotData)
	{
		return false;
	}
	OutRecords = SlotData->Ops;
	return true;
}

bool UCloudEconomySubsystem::IsUnresolvedOpOwnedBy(const FCloudUnresolvedOp& Record, const FString& Pid)
{
	if (Pid.IsEmpty())
	{
		return false;
	}
	const FString Owner = FString::Printf(TEXT("|%s|"), *Pid);
	return Record.ReuseKey.StartsWith(TEXT("wallet.spend") + Owner, ESearchCase::CaseSensitive)
		|| Record.ReuseKey.StartsWith(TEXT("item.consume") + Owner, ESearchCase::CaseSensitive);
}

TArray<FString> UCloudEconomySubsystem::SelectUnresolvedStatusTargets(const TArray<FCloudUnresolvedOp>& Records, const FString& Pid,
	const TSet<FString>& OpsInFlight, const TSet<FString>& AlreadyAsked, int64 NowUnix, int32 MaxCount)
{
	TArray<const FCloudUnresolvedOp*> Ripe;
	for (const FCloudUnresolvedOp& Entry : Records)
	{
		const int64 Age = NowUnix - Entry.RecordedUnix;
		if (Entry.OpId.IsEmpty() || Entry.bChargedReported || !IsUnresolvedOpOwnedBy(Entry, Pid) || OpsInFlight.Contains(Entry.OpId)
			|| AlreadyAsked.Contains(Entry.OpId) || Age < UnresolvedOpStatusAgeSeconds || Age >= UnresolvedOpRetentionSeconds)
		{
			continue;
		}
		Ripe.Add(&Entry);
	}
	// 오래된 것부터 ― 보존 기간에 먼저 닿는 기억이 먼저 물어야 한다
	Ripe.StableSort([](const FCloudUnresolvedOp& A, const FCloudUnresolvedOp& B) { return A.RecordedUnix < B.RecordedUnix; });
	TArray<FString> Targets;
	for (const FCloudUnresolvedOp* Entry : Ripe)
	{
		if (Targets.Num() >= MaxCount)
		{
			break;
		}
		Targets.Add(Entry->OpId);
	}
	return Targets;
}

FString UCloudEconomySubsystem::BuildUnresolvedStatusBody(const FString& TargetOpId)
{
	const TSharedRef<FJsonObject> Body = MakeShared<FJsonObject>();
	Body->SetStringField(TEXT("targetOpId"), TargetOpId);
	return SerializeEconomyJson(Body);
}

ECloudUnresolvedStatusStep UCloudEconomySubsystem::ClassifyUnresolvedStatus(const FCloudOpResult& Result)
{
	if (Result.bOk)
	{
		FString Outcome;
		if (Result.Result.IsValid())
		{
			Result.Result->TryGetStringField(TEXT("outcome"), Outcome);
		}
		if (Outcome == TEXT("charged"))
		{
			return ECloudUnresolvedStatusStep::MarkCharged;
		}
		if (Outcome == TEXT("noReceipt") || Outcome == TEXT("notCharged") || Outcome == TEXT("alreadyRefunded"))
		{
			return ECloudUnresolvedStatusStep::Forget;
		}
		// 모르는 판정은 기억을 버릴 근거가 아니다
		return ECloudUnresolvedStatusStep::Keep;
	}
	// 404 는 이 경로가 아직 배포되지 않은 서버다(라우트는 404 를 내지 않는다) ― 버리면 차감됐을 수 있는 결제의 기억을 잃는다.
	// 응답을 모르는 실패는 다음 실행에서 다시 묻는다(읽기 전용이라 몇 번 물어도 같다)
	if (Result.HttpStatus == 404 || FCloudCommerceRules::Classify(Result) == ECloudOpResolution::Unresolved)
	{
		return ECloudUnresolvedStatusStep::Keep;
	}
	return ECloudUnresolvedStatusStep::Forget;
}

FString UCloudEconomySubsystem::UnresolvedInquiryCode(const FString& OpId)
{
	return OpId.Left(8);
}

int32 UCloudEconomySubsystem::PruneExpiredUnresolvedOps(TArray<FCloudUnresolvedOp>& Records, int64 NowUnix)
{
	return Records.RemoveAll([NowUnix](const FCloudUnresolvedOp& Entry)
	{
		// 서버가 영수증을 지웠을 수 있는 나이면 같은 opId 로 보내도 리플레이가 보장되지 않는다. 시계가 뒤로 갔으면(음수 나이) 남긴다
		return Entry.ReuseKey.IsEmpty() || Entry.OpId.IsEmpty() || NowUnix - Entry.RecordedUnix >= UnresolvedOpRetentionSeconds;
	});
}

FCloudOpResult UCloudEconomySubsystem::ResolveResentResultForCaller(const FCloudOpResult& Result, bool bResent)
{
	if (!bResent || !Result.bOk || !Result.bReplayed)
	{
		return Result;
	}
	UE_LOG(LogTemp, Log, TEXT("[CloudEconomy] resend replayed op=%s ― 앞선 미확정 시도의 처리를 이번에 확정으로 전달"),
		*Result.OpId.Left(8));
	FCloudOpResult FirstDelivery = Result;
	FirstDelivery.bReplayed = false;
	return FirstDelivery;
}

int32 UCloudEconomySubsystem::GetUnresolvedOpCount() const
{
	const TArray<FCloudUnresolvedOp>* Records = FindUnresolvedOps();
	return Records ? Records->Num() : 0;
}

int64 UCloudEconomySubsystem::CurrentEconomyUnix() const
{
	return UGameClockSubsystem::GetEconomyNowUtcFor(GetGameInstance()).ToUnixTimestamp();
}

TArray<FCloudUnresolvedOp>* UCloudEconomySubsystem::FindUnresolvedOps() const
{
	UGameInstance* GI = GetGameInstance();
	USaveLoadManager* Save = GI ? GI->GetSubsystem<USaveLoadManager>() : nullptr;
	USaveGame_GameData* SaveData = Save ? Save->GetCurrentSaveData() : nullptr;
	return SaveData ? &SaveData->GameData.UnresolvedEconomyOps : nullptr;
}

FString UCloudEconomySubsystem::AcquireReusableOpId(const FString& ReuseKey, int64 Amount, const TCHAR* Action, bool& bOutResent)
{
	bOutResent = false;
	FString OpId;
	// 새 게임은 첫 저장 전이라 캐시가 없을 수 있다 ― 기억을 실을 캐시를 먼저 만든다(캐시가 있으면 저장하지 않는다)
	USaveLoadManager* Save = nullptr;
	EnsureLocalSaveCache(Save);
	if (TArray<FCloudUnresolvedOp>* Records = FindUnresolvedOps())
	{
		const int64 NowUnix = CurrentEconomyUnix();
		const int32 Pruned = PruneExpiredUnresolvedOps(*Records, NowUnix);
		if (Pruned > 0)
		{
			UE_LOG(LogTemp, Warning, TEXT("[CloudEconomy] 서버 영수증 보존 기간이 지난 미확정 기억 %d건을 버린다"), Pruned);
		}
		OpId = ClaimUnresolvedOp(*Records, ReusableOpsInFlight, ReuseKey, Amount);
		bOutResent = !OpId.IsEmpty();
		bool bRemembered = false;
		if (!bOutResent)
		{
			OpId = FCloudEconomyData::MakeOpId();
			bRemembered = RememberOutgoingOp(*Records, ReuseKey, OpId, Amount, NowUnix);
		}
		// 응답 전에 앱이 꺼져도 다음 실행의 같은 행동이 이 opId 로 가도록 보내기 전에 디스크에 남긴다.
		// 본 세이브 전체 저장이 아니라 별도 슬롯이다 ― 호출부의 진행 중 상태를 요청 시점에 끼워 저장하지 않는다
		if (bRemembered || Pruned > 0)
		{
			PersistUnresolvedOpsSlot(Action);
		}
		// 버린 기억은 본 세이브에 늦게 실려도 된다 ― 남아 있어도 다시 쓰지 않는 기억이다
		if (Pruned > 0 && Save)
		{
			Save->RequestDeferredSave();
		}
	}
	else
	{
		OpId = FCloudEconomyData::MakeOpId();
		UE_LOG(LogTemp, Error, TEXT("[CloudEconomy] %s op=%s 기억할 세이브가 없다 ― 응답 전에 앱이 꺼지면 같은 행동이 새 opId 다(이중 차감 가능)"),
			Action, *OpId.Left(8));
	}

	if (bOutResent)
	{
		UE_LOG(LogTemp, Log, TEXT("[CloudEconomy] %s resend op=%s amount=%lld (앞선 시도 미확정)"), Action, *OpId.Left(8), Amount);
	}
	ReusableOpsInFlight.Add(OpId);
	return OpId;
}

void UCloudEconomySubsystem::SettleReusableOp(const FString& ReuseKey, const FString& OpId, int64 Amount,
	const FCloudOpResult& Result, const TCHAR* Action)
{
	ReusableOpsInFlight.Remove(OpId);

	// 기억해야 할 때만 캐시를 만든다(새 게임은 첫 저장 전이라 슬롯이 없을 수 있다)
	const bool bUnresolved = FCloudCommerceRules::Classify(Result) == ECloudOpResolution::Unresolved;
	USaveLoadManager* Save = nullptr;
	if (bUnresolved)
	{
		EnsureLocalSaveCache(Save);
	}
	else if (UGameInstance* GI = GetGameInstance())
	{
		Save = GI->GetSubsystem<USaveLoadManager>();
	}
	TArray<FCloudUnresolvedOp>* Records = Save ? FindUnresolvedOps() : nullptr;
	if (!Records)
	{
		if (bUnresolved)
		{
			UE_LOG(LogTemp, Error, TEXT("[CloudEconomy] %s op=%s 미확정인데 기억할 세이브가 없다 ― 같은 행동을 다시 요청하면 새 opId 다(이중 차감 가능)"),
				Action, *OpId.Left(8));
		}
		return;
	}

	switch (RecordUnresolvedOutcome(*Records, ReuseKey, OpId, Amount, Result, CurrentEconomyUnix()))
	{
	case ECloudUnresolvedOpChange::Remembered:
		// 보내기 전에 남기지 못했던 기억(그때 캐시가 없었다 등) ― 응답을 잃은 직후 앱이 꺼져도 남도록 지금 남긴다
		PersistUnresolvedOpsSlot(Action);
		break;
	case ECloudUnresolvedOpChange::Forgotten:
		// 별도 슬롯에서는 효과를 적용하기 전에 지운다 ― 효과가 본 세이브에 저장된 뒤 남은 사본이 기억을 되살리면
		// 같은 opId 리플레이로 같은 효과를 또 받는다.
		// 본 세이브는 호출부가 효과를 적용하며 남기는 저장에 같이 실린다(저장하지 않는 호출부를 위해 지연 저장)
		PersistUnresolvedOpsSlot(Action);
		Save->RequestDeferredSave();
		break;
	default:
		break;
	}
}

void UCloudEconomySubsystem::PersistUnresolvedOpsSlot(const TCHAR* Why)
{
	UGameInstance* GI = GetGameInstance();
	USaveLoadManager* Save = GI ? GI->GetSubsystem<USaveLoadManager>() : nullptr;
	const TArray<FCloudUnresolvedOp>* Records = Save ? FindUnresolvedOps() : nullptr;
	if (!Records)
	{
		return;
	}
	const FString SlotName = UnresolvedOpsSlotName(Save->GetActiveSaveSlotName());
	if (WriteUnresolvedOpsSlot(SlotName, *Records))
	{
		SlotPersistedOpIds.Reset();
		for (const FCloudUnresolvedOp& Entry : *Records)
		{
			SlotPersistedOpIds.Add(Entry.OpId);
		}
		return;
	}

	bool bDropsPersisted = false;
	for (const FString& PersistedOpId : SlotPersistedOpIds)
	{
		if (!Records->ContainsByPredicate([&PersistedOpId](const FCloudUnresolvedOp& Entry) { return Entry.OpId == PersistedOpId; }))
		{
			bDropsPersisted = true;
			break;
		}
	}
	if (!bDropsPersisted)
	{
		UE_LOG(LogTemp, Warning, TEXT("[CloudEconomy] %s 미확정 기억을 별도 슬롯에 남기지 못했다 ― 본 세이브의 다음 저장에만 실린다"), Why);
		return;
	}
	// 지운 기억이 디스크 사본에 남으면 다음 로드가 되살린다 ― 사본을 통째로 지워 "기억을 잃는" 쪽으로 물러선다(본 세이브의 기억은 그대로)
	const bool bDeleted = UGameplayStatics::DeleteGameInSlot(SlotName, 0) || !UGameplayStatics::DoesSaveGameExist(SlotName, 0);
	if (bDeleted)
	{
		SlotPersistedOpIds.Reset();
	}
	UE_LOG(LogTemp, Error, TEXT("[CloudEconomy] %s 미확정 기억 삭제를 별도 슬롯에 쓰지 못했다 ― 사본 %s"),
		Why, bDeleted ? TEXT("삭제함") : TEXT("삭제도 실패(다음 로드가 지운 기억을 되살릴 수 있다)"));
}

void UCloudEconomySubsystem::RestoreUnresolvedOpsSlot()
{
	UGameInstance* GI = GetGameInstance();
	USaveLoadManager* Save = GI ? GI->GetSubsystem<USaveLoadManager>() : nullptr;
	if (!Save)
	{
		return;
	}
	TArray<FCloudUnresolvedOp> FromSlot;
	if (!ReadUnresolvedOpsSlot(UnresolvedOpsSlotName(Save->GetActiveSaveSlotName()), FromSlot))
	{
		UE_LOG(LogTemp, Error, TEXT("[CloudEconomy] 미확정 기억 별도 슬롯을 읽지 못했다 ― 본 세이브의 기억만 쓴다"));
		return;
	}
	SlotPersistedOpIds.Reset();
	for (const FCloudUnresolvedOp& Entry : FromSlot)
	{
		SlotPersistedOpIds.Add(Entry.OpId);
	}

	TArray<FCloudUnresolvedOp>* Records = FindUnresolvedOps();
	if (!Records)
	{
		// 본 세이브가 아직 없다(새 게임) ― 사본은 그대로 두고 첫 저장 뒤의 다음 로드에서 합친다(로드 직후 저장 금지)
		if (FromSlot.Num() > 0)
		{
			UE_LOG(LogTemp, Warning, TEXT("[CloudEconomy] 미확정 기억 %d건을 실을 세이브 캐시가 없다 ― 다음 로드에서 합친다"), FromSlot.Num());
		}
		return;
	}
	const int32 Added = MergeUnresolvedOps(*Records, FromSlot);
	if (Added > 0)
	{
		UE_LOG(LogTemp, Log, TEXT("[CloudEconomy] 별도 슬롯의 미확정 기억 %d건을 세이브 캐시에 합쳤다"), Added);
	}
	// 본 세이브에만 있던 기억(확정 삭제가 본 세이브에 아직 실리지 않은 것 = 그 효과도 저장되지 않았다)·안내 표시도 사본에 맞춘다
	TArray<FCloudUnresolvedOp> SlotAfterMerge = FromSlot;
	if (MergeUnresolvedOps(SlotAfterMerge, *Records) > 0)
	{
		PersistUnresolvedOpsSlot(TEXT("restore"));
	}
}

void UCloudEconomySubsystem::ForgetUnresolvedOp(const FString& OpId, const TCHAR* Why)
{
	TArray<FCloudUnresolvedOp>* Records = FindUnresolvedOps();
	if (!Records || Records->RemoveAll([&OpId](const FCloudUnresolvedOp& Entry) { return Entry.OpId == OpId; }) == 0)
	{
		return;
	}
	PersistUnresolvedOpsSlot(Why);
	if (USaveLoadManager* Save = GetGameInstance()->GetSubsystem<USaveLoadManager>())
	{
		Save->RequestDeferredSave();
	}
}

void UCloudEconomySubsystem::ResumeUnresolvedStatusChecks()
{
	if (!bEconomyReady || !UCGDevSettings::IsServerEconomy() || !UnresolvedStatusInFlight.IsEmpty() || UnresolvedStatusQueue.Num() > 0)
	{
		return;
	}
	const int32 Room = MaxUnresolvedStatusChecksPerRun - UnresolvedStatusAsked.Num();
	const FString Pid = CurrentAuthPid();
	TArray<FCloudUnresolvedOp>* Records = FindUnresolvedOps();
	if (Room <= 0 || Pid.IsEmpty() || !Records)
	{
		return;
	}
	const int64 NowUnix = CurrentEconomyUnix();
	// 보존 기간이 지난 기억은 묻지 않고 버린다 ― 차감 안내를 이미 한 기억도 다시 안내하지 않는다
	const int32 Pruned = PruneExpiredUnresolvedOps(*Records, NowUnix);
	if (Pruned > 0)
	{
		UE_LOG(LogTemp, Warning, TEXT("[CloudEconomy] 서버 영수증 보존 기간이 지난 미확정 기억 %d건을 버린다"), Pruned);
		PersistUnresolvedOpsSlot(TEXT("prune"));
		if (USaveLoadManager* Save = GetGameInstance()->GetSubsystem<USaveLoadManager>())
		{
			Save->RequestDeferredSave();
		}
	}
	UnresolvedStatusQueue = SelectUnresolvedStatusTargets(*Records, Pid, ReusableOpsInFlight, UnresolvedStatusAsked, NowUnix, Room);
	for (const FString& Target : UnresolvedStatusQueue)
	{
		UnresolvedStatusAsked.Add(Target);
	}
	DispatchNextUnresolvedStatus();
}

void UCloudEconomySubsystem::DispatchNextUnresolvedStatus()
{
	while (UnresolvedStatusInFlight.IsEmpty() && UnresolvedStatusQueue.Num() > 0)
	{
		const FString Target = UnresolvedStatusQueue[0];
		UnresolvedStatusQueue.RemoveAt(0);
		if (!bEconomyReady)
		{
			// 경제가 잠기면 이번에는 그만 묻는다 ― 물은 표시를 풀어 잠금이 풀린 뒤(ResumePendingJournals) 다시 묻게 한다
			UnresolvedStatusAsked.Remove(Target);
			for (const FString& Rest : UnresolvedStatusQueue)
			{
				UnresolvedStatusAsked.Remove(Rest);
			}
			UnresolvedStatusQueue.Reset();
			return;
		}
		// 그 사이 같은 행동이 이 opId 로 다시 나갔거나 확정됐으면 묻지 않는다
		const TArray<FCloudUnresolvedOp>* Records = FindUnresolvedOps();
		if (!Records || ReusableOpsInFlight.Contains(Target)
			|| !Records->ContainsByPredicate([&Target](const FCloudUnresolvedOp& Entry) { return Entry.OpId == Target; }))
		{
			continue;
		}

		UnresolvedStatusInFlight = Target;
		UE_LOG(LogTemp, Log, TEXT("[CloudEconomy] wallet.unresolvedStatus ask target=%s"), *Target.Left(8));
		SendEconomyOp(TEXT("/wallet/unresolvedStatus"), TEXT("wallet.unresolvedStatus"), Target, BuildUnresolvedStatusBody(Target),
			FOnCloudOp::CreateWeakLambda(this, [this, Target](const FCloudOpResult& Result)
			{
				FinishUnresolvedStatus(Target, Result);
			}), /*bAllowAuthRetry=*/true);
	}
}

bool UCloudEconomySubsystem::MarkUnresolvedOpCharged(const FString& OpId)
{
	TArray<FCloudUnresolvedOp>* Records = FindUnresolvedOps();
	FCloudUnresolvedOp* Record = Records
		? Records->FindByPredicate([&OpId](const FCloudUnresolvedOp& Entry) { return Entry.OpId == OpId; })
		: nullptr;
	if (!Record || Record->bChargedReported)
	{
		return false;
	}
	Record->bChargedReported = true;
	PersistUnresolvedOpsSlot(TEXT("wallet.unresolvedStatus"));
	if (USaveLoadManager* Save = GetGameInstance()->GetSubsystem<USaveLoadManager>())
	{
		Save->RequestDeferredSave();
	}
	return true;
}

void UCloudEconomySubsystem::FinishUnresolvedStatus(const FString& TargetOpId, const FCloudOpResult& Result)
{
	UnresolvedStatusInFlight.Reset();

	switch (ClassifyUnresolvedStatus(Result))
	{
	case ECloudUnresolvedStatusStep::Keep:
		UE_LOG(LogTemp, Warning, TEXT("[CloudEconomy] wallet.unresolvedStatus keep target=%s code=%s http=%d ― 다음 실행에서 다시 묻는다"),
			*TargetOpId.Left(8), *Result.Code.ToString(), Result.HttpStatus);
		break;

	case ECloudUnresolvedStatusStep::Forget:
		// 차감이 없었거나(영수증 없음·실패 영수증) 운영자가 이미 돌려줬거나 조회 대상이 아닌 결제 ― 같은 opId 로 받을 효과도 돌려받을 것도 없다
		UE_LOG(LogTemp, Log, TEXT("[CloudEconomy] wallet.unresolvedStatus settled target=%s ok=%d code=%s ― 기억을 버린다"),
			*TargetOpId.Left(8), Result.bOk ? 1 : 0, *Result.Code.ToString());
		ForgetUnresolvedOp(TargetOpId, TEXT("wallet.unresolvedStatus"));
		break;

	case ECloudUnresolvedStatusStep::MarkCharged:
	{
		// 차감됐다 ― 효과 적용 여부는 서버가 모르므로 돌려주기는 운영자만 한다. 기억은 남겨 같은 행동이 리플레이로 효과를 받게 하고,
		// 표시를 디스크에 남긴 뒤에만 한 번 안내한다(남기지 못한 채 안내하면 다음 실행이 같은 안내를 또 띄운다)
		const FString InquiryCode = UnresolvedInquiryCode(TargetOpId);
		UE_LOG(LogTemp, Warning, TEXT("[CloudEconomy] wallet.unresolvedStatus charged op=%s inquiry=%s ― 운영자 환급 대상(경제 감사 wallet.unresolvedCharged)"),
			*TargetOpId, *InquiryCode);
		if (MarkUnresolvedOpCharged(TargetOpId))
		{
			if (UUIManagerSubsystem* UIMgr = GetGameInstance()->GetSubsystem<UUIManagerSubsystem>())
			{
				UIMgr->ShowNotification(FText::Format(
					NSLOCTEXT("CloudEconomy", "UnresolvedCharged", "처리되지 않은 결제가 있어요. 고객센터에 문의 코드 {0} 를 알려 주세요."),
					FText::FromString(InquiryCode)), 8.0f, ENotificationType::Warning);
			}
		}
		break;
	}
	}
	DispatchNextUnresolvedStatus();
}

void UCloudEconomySubsystem::RequestCredit(FName Source, const FString& ClaimKey, int64 Amount, FOnCloudOp Done)
{
	if (!UCGDevSettings::IsServerEconomy())
	{
		RequestLocalCredit(Source, ClaimKey, Amount, MoveTemp(Done));
		return;
	}
	if (RejectWhenNotReady(TEXT("wallet.credit"), Done))
	{
		return;
	}

	// 미확정 재사용 대상이 아니다 ― 코덱스 마일스톤은 서버가 claimKey 로 1회만 지급하고(새 opId 의 재요청 = ALREADY_CLAIMED), 무역 보너스는 다시 보내지 않는다
	const FString OpId = FCloudEconomyData::MakeOpId();

	const TSharedRef<FJsonObject> Body = MakeShared<FJsonObject>();
	Body->SetStringField(TEXT("opId"), OpId);
	Body->SetStringField(TEXT("source"), Source.ToString());
	Body->SetStringField(TEXT("claimKey"), ClaimKey);
	Body->SetNumberField(TEXT("amount"), static_cast<double>(Amount));

	SendEconomyOp(TEXT("/wallet/credit"), TEXT("wallet.credit"), OpId, SerializeEconomyJson(Body), Done, /*bAllowAuthRetry=*/true);
}

void UCloudEconomySubsystem::RequestConsume(FName Reason, FName Item, int32 Amount, FOnCloudOp Done)
{
	if (!UCGDevSettings::IsServerEconomy())
	{
		RequestLocalConsume(Reason, Item, Amount, MoveTemp(Done));
		return;
	}
	if (RejectWhenNotReady(TEXT("item.consume"), Done))
	{
		return;
	}

	// 지출과 같은 규칙 ― 앞선 같은 소모가 미확정이면(이전 실행 포함) 그 opId 로 다시 보내 아이템이 두 번 빠지지 않게 한다
	const FString ReuseKey = BuildConsumeReuseKey(CurrentAuthPid(), Reason, Item);
	bool bResent = false;
	const FString OpId = AcquireReusableOpId(ReuseKey, Amount, TEXT("item.consume"), bResent);

	const TSharedRef<FJsonObject> Body = MakeShared<FJsonObject>();
	Body->SetStringField(TEXT("opId"), OpId);
	Body->SetStringField(TEXT("reason"), Reason.ToString());
	Body->SetStringField(TEXT("item"), Item.ToString());
	Body->SetNumberField(TEXT("amount"), static_cast<double>(Amount));

	SendEconomyOp(TEXT("/item/consume"), TEXT("item.consume"), OpId, SerializeEconomyJson(Body),
		FOnCloudOp::CreateWeakLambda(this, [this, ReuseKey, OpId, Amount, bResent, Done](const FCloudOpResult& Result)
		{
			SettleReusableOp(ReuseKey, OpId, Amount, Result, TEXT("item.consume"));
			Done.ExecuteIfBound(ResolveResentResultForCaller(Result, bResent));
		}), /*bAllowAuthRetry=*/true);
}

void UCloudEconomySubsystem::CompleteLocalOp(FOnCloudOp& Done, bool bOk, FName Code, int32 HttpStatus,
	const TSharedPtr<FJsonObject>& ResultObject) const
{
	FCloudOpResult OpResult;
	OpResult.bOk = bOk;
	OpResult.Code = Code;
	OpResult.HttpStatus = HttpStatus;
	OpResult.Result = ResultObject;
	if (!bOk)
	{
		UE_LOG(LogTemp, Warning, TEXT("[CloudEconomy] offline operation rejected code=%s"), *Code.ToString());
	}
	Done.ExecuteIfBound(OpResult);
}

bool UCloudEconomySubsystem::EnsureLocalSaveCache(USaveLoadManager*& OutSaveManager) const
{
	UGameInstance* GI = GetGameInstance();
	OutSaveManager = GI ? GI->GetSubsystem<USaveLoadManager>() : nullptr;
	if (!OutSaveManager || !bSaveLoaded) return false;
	if (OutSaveManager->GetCurrentSaveData()) return true;
	// A new game has no slot yet. Materialize the cache before recording a claim key.
	return OutSaveManager->SaveGameData() && OutSaveManager->GetCurrentSaveData() != nullptr;
}

void UCloudEconomySubsystem::RefreshLocalState()
{
	UGameInstance* GI = GetGameInstance();
	UResourceItemManager* Resources = GI ? GI->GetSubsystem<UResourceItemManager>() : nullptr;
	UItemInventoryManager* Items = GI ? GI->GetSubsystem<UItemInventoryManager>() : nullptr;
	URecruitmentManagerSubsystem* Recruitment = GI ? GI->GetSubsystem<URecruitmentManagerSubsystem>() : nullptr;
	if (!Resources || !Items || !Recruitment) return;

	LastState.bValid = true;
	LastState.bHasWallet = true;
	LastState.Wallet.Diamond = Resources->GetResourceAmount(EResourceType::Diamond);
	LastState.Wallet.Mileage = Recruitment->GetGachaData().Mileage.CurrentPoints;
	LastState.bHasInventory = true;
	LastState.Inventory.Empty();
	for (const TPair<EItemType, int32>& Pair : Items->GetAllItems())
	{
		if (Pair.Value > 0)
		{
			LastState.Inventory.Add(FCloudEconomyData::ItemTypeToName(Pair.Key), Pair.Value);
		}
	}
}

void UCloudEconomySubsystem::RequestLocalSpend(FName Currency, int64 Amount, FName Reason,
	const FCloudMeta& Meta, FOnCloudOp Done)
{
	if (RejectWhenNotReady(TEXT("wallet.spend"), Done)) return;
	int64 Cap = 0;
	const bool bInstantFinish = Reason == FName(TEXT("mine.instantFinish")) ||
		Reason == FName(TEXT("factory.instantFinish"));
	UGameInstance* CostGI = GetGameInstance();
	const UTableManagerSubsystem* CostTables = CostGI ? CostGI->GetSubsystem<UTableManagerSubsystem>() : nullptr;
	const bool bAllowedSpend = bInstantFinish
		? Currency == CloudCurrency::Diamond && ValidateLocalInstantFinish(Reason, Amount, Meta, CostTables, Cap)
		: LocalSpendLimit(Currency, Reason, Cap);
	if (!bAllowedSpend || Amount <= 0 || Amount > Cap ||
		(Reason == FName(TEXT("gacha.recruit.advanced")) && Amount != Cap) ||
		(Reason == FName(TEXT("gacha.recruit.premium")) && Amount != Cap))
	{
		CompleteLocalOp(Done, false, CloudErr::BadRequest, 400);
		return;
	}
	if (Reason == FName(TEXT("gacha.recruit.premium")))
	{
		const FCloudMetaValue* Count = Meta.Find(TEXT("count"));
		if (!Count || Count->Kind != FCloudMetaValue::EKind::Number || Count->NumberValue != 1.0)
		{
			CompleteLocalOp(Done, false, CloudErr::BadRequest, 400);
			return;
		}
	}

	UGameInstance* GI = GetGameInstance();
	UResourceItemManager* Resources = GI ? GI->GetSubsystem<UResourceItemManager>() : nullptr;
	URecruitmentManagerSubsystem* Recruitment = GI ? GI->GetSubsystem<URecruitmentManagerSubsystem>() : nullptr;
	USaveLoadManager* SaveManager = nullptr;
	if (!Resources || !Recruitment || !EnsureLocalSaveCache(SaveManager))
	{
		CompleteLocalOp(Done, false, CloudErr::Internal, 500);
		return;
	}
	const int32 OriginalMileage = Recruitment->GetGachaData().Mileage.CurrentPoints;
	if (Reason == FName(TEXT("gacha.recruit.premium")) && OriginalMileage == MAX_int32)
	{
		CompleteLocalOp(Done, false, CloudErr::BalanceOverflow, 409);
		return;
	}

	// 허용 규칙(LocalSpendLimit·즉시 완료 견적)이 다이아만 받는다 ― 여기 오는 지출은 전부 다이아다
	if (!Resources->HasResource(EResourceType::Diamond, Amount))
	{
		CompleteLocalOp(Done, false, CloudErr::InsufficientFunds, 409);
		return;
	}
	Resources->SpendResource(EResourceType::Diamond, Amount, false);

	if (Reason == FName(TEXT("gacha.recruit.premium")))
	{
		FGachaRecruitmentData GachaData = Recruitment->GetGachaData();
		++GachaData.Mileage.CurrentPoints;
		Recruitment->SetGachaData(GachaData);
		Recruitment->OnMileageChanged.Broadcast(GachaData.Mileage.CurrentPoints);
	}

	RefreshLocalState();
	if (!SaveManager->SaveGameData())
	{
		// Persist failed: restore the local wallet before reporting failure.
		Resources->StoreResource(EResourceType::Diamond, Amount, false);
		FGachaRecruitmentData GachaData = Recruitment->GetGachaData();
		GachaData.Mileage.CurrentPoints = OriginalMileage;
		Recruitment->SetGachaData(GachaData);
		Recruitment->OnMileageChanged.Broadcast(OriginalMileage);
		RefreshLocalState();
		CompleteLocalOp(Done, false, CloudErr::Internal, 500);
		return;
	}
	CompleteLocalOp(Done, true, NAME_None, 200);
}

void UCloudEconomySubsystem::RequestLocalCredit(FName Source, const FString& ClaimKey, int64 Amount, FOnCloudOp Done)
{
	if (RejectWhenNotReady(TEXT("wallet.credit"), Done)) return;
	const bool bTier = Source == FName(TEXT("codex.tierMilestone"));
	const bool bFull = Source == FName(TEXT("codex.fullMilestone"));
	const bool bTrade = Source == FName(TEXT("trade.diamond"));
	if (ClaimKey.IsEmpty() || Amount <= 0 || (bTier && Amount != 20) ||
		(bFull && Amount != 200) || (bTrade && Amount > 80) || (!bTier && !bFull && !bTrade))
	{
		CompleteLocalOp(Done, false, CloudErr::BadRequest, 400);
		return;
	}

	UGameInstance* GI = GetGameInstance();
	UResourceItemManager* Resources = GI ? GI->GetSubsystem<UResourceItemManager>() : nullptr;
	USaveLoadManager* SaveManager = nullptr;
	if (!Resources || !EnsureLocalSaveCache(SaveManager))
	{
		CompleteLocalOp(Done, false, CloudErr::Internal, 500);
		return;
	}
	USaveGame_GameData* SaveData = SaveManager->GetCurrentSaveData();
	const FString LedgerKey = Source.ToString() + TEXT(":") + ClaimKey;
	if (SaveData->GameData.OfflineEconomyClaimKeys.Contains(LedgerKey))
	{
		CompleteLocalOp(Done, false, CloudErr::AlreadyClaimed, 409);
		return;
	}
	const FString OldTradeDayKey = SaveData->GameData.OfflineTradeDiamondDayKey;
	const int32 OldTradeCredited = SaveData->GameData.OfflineTradeDiamondCreditedToday;
	int64 Credited = Amount;
	if (bTrade)
	{
		const UGameClockSubsystem* Clock = GI->GetSubsystem<UGameClockSubsystem>();
		const FString DayKey = Clock ? Clock->GetDayKey() : FString();
		if (DayKey.IsEmpty())
		{
			CompleteLocalOp(Done, false, CloudErr::Internal, 500);
			return;
		}
		if (SaveData->GameData.OfflineTradeDiamondDayKey != DayKey)
		{
			SaveData->GameData.OfflineTradeDiamondDayKey = DayKey;
			SaveData->GameData.OfflineTradeDiamondCreditedToday = 0;
		}
		Credited = LocalTradeCredit(static_cast<int32>(Amount),
			SaveData->GameData.OfflineTradeDiamondCreditedToday);
	}
	if (Resources->GetResourceAmount(EResourceType::Diamond) > MAX_int64 - Credited)
	{
		SaveData->GameData.OfflineTradeDiamondDayKey = OldTradeDayKey;
		SaveData->GameData.OfflineTradeDiamondCreditedToday = OldTradeCredited;
		CompleteLocalOp(Done, false, CloudErr::BalanceOverflow, 409);
		return;
	}

	SaveData->GameData.OfflineEconomyClaimKeys.Add(LedgerKey);
	if (bTrade) SaveData->GameData.OfflineTradeDiamondCreditedToday += static_cast<int32>(Credited);
	if (Credited > 0) Resources->StoreResource(EResourceType::Diamond, Credited, false);
	if (!SaveManager->SaveGameData())
	{
		if (Credited > 0) Resources->StoreResource(EResourceType::Diamond, -Credited, false);
		SaveData->GameData.OfflineEconomyClaimKeys.Remove(LedgerKey);
		SaveData->GameData.OfflineTradeDiamondDayKey = OldTradeDayKey;
		SaveData->GameData.OfflineTradeDiamondCreditedToday = OldTradeCredited;
		CompleteLocalOp(Done, false, CloudErr::Internal, 500);
		return;
	}
	RefreshLocalState();
	const TSharedPtr<FJsonObject> ResultObject = MakeShared<FJsonObject>();
	ResultObject->SetNumberField(TEXT("credited"), static_cast<double>(Credited));
	CompleteLocalOp(Done, true, NAME_None, 200, ResultObject);
}

void UCloudEconomySubsystem::RequestLocalConsume(FName Reason, FName Item, int32 Amount, FOnCloudOp Done)
{
	if (RejectWhenNotReady(TEXT("item.consume"), Done)) return;
	EItemType ItemType = EItemType::None;
	int32 Cap = 0;
	if (!FCloudEconomyData::ItemTypeFromName(Item, ItemType) || !LocalConsumeLimit(Reason, ItemType, Cap) ||
		Amount <= 0 || Amount > Cap)
	{
		CompleteLocalOp(Done, false, CloudErr::BadRequest, 400);
		return;
	}
	UGameInstance* GI = GetGameInstance();
	UItemInventoryManager* Items = GI ? GI->GetSubsystem<UItemInventoryManager>() : nullptr;
	URecruitmentManagerSubsystem* Recruitment = GI ? GI->GetSubsystem<URecruitmentManagerSubsystem>() : nullptr;
	USaveLoadManager* SaveManager = nullptr;
	if (!Items || !Recruitment || !EnsureLocalSaveCache(SaveManager))
	{
		CompleteLocalOp(Done, false, CloudErr::Internal, 500);
		return;
	}
	const int32 OriginalMileage = Recruitment->GetGachaData().Mileage.CurrentPoints;
	if (ItemType == EItemType::RecruitTicketPremium && OriginalMileage > MAX_int32 - Amount)
	{
		CompleteLocalOp(Done, false, CloudErr::BalanceOverflow, 409);
		return;
	}
	if (!Items->SpendItem(ItemType, Amount, false))
	{
		CompleteLocalOp(Done, false, CloudErr::InsufficientItems, 409);
		return;
	}
	if (ItemType == EItemType::RecruitTicketPremium)
	{
		FGachaRecruitmentData GachaData = Recruitment->GetGachaData();
		GachaData.Mileage.CurrentPoints += Amount;
		Recruitment->SetGachaData(GachaData);
		Recruitment->OnMileageChanged.Broadcast(GachaData.Mileage.CurrentPoints);
	}
	if (!SaveManager->SaveGameData())
	{
		Items->AddItem(ItemType, Amount, false);
		FGachaRecruitmentData GachaData = Recruitment->GetGachaData();
		GachaData.Mileage.CurrentPoints = OriginalMileage;
		Recruitment->SetGachaData(GachaData);
		Recruitment->OnMileageChanged.Broadcast(OriginalMileage);
		RefreshLocalState();
		CompleteLocalOp(Done, false, CloudErr::Internal, 500);
		return;
	}
	RefreshLocalState();
	const TSharedPtr<FJsonObject> ResultObject = MakeShared<FJsonObject>();
	ResultObject->SetNumberField(TEXT("amount"), Amount);
	CompleteLocalOp(Done, true, NAME_None, 200, ResultObject);
}

void UCloudEconomySubsystem::SendEconomyOp(
	const FString& Path,
	const FString& Action,
	const FString& OpId,
	const FString& Body,
	FOnCloudOp Done,
	bool bAllowAuthRetry)
{
	if (!IsJournaledOpForCurrentAccount(Action, OpId))
	{
		if (!JournalAccountMismatchLogged.Contains(OpId))
		{
			JournalAccountMismatchLogged.Add(OpId);
			UE_LOG(LogTemp, Error, TEXT("[CloudEconomy] %s send account mismatch op=%s; request blocked"), *Action, *OpId.Left(8));
		}
		FCloudOpResult Mismatch;
		Mismatch.Code = CloudErr::AuthInvalid;
		Mismatch.HttpStatus = 401;
		Mismatch.OpId = OpId;
		Done.ExecuteIfBound(Mismatch);
		return;
	}
	FCloudRequest Request;
	Request.Verb = TEXT("POST");
	Request.Path = Path;
	Request.Body = Body;
	Request.IdToken = AcquireIdToken();
	Request.Tag = CloudEconomyTag;
	Request.Action = Action;
	Request.OpId = OpId;

	const double StartSeconds = FPlatformTime::Seconds();
	const FString RequestPid = CurrentAuthPid();
	TWeakObjectPtr<UCloudEconomySubsystem> WeakSelf(this);
	FCloudHttp::Send(Request,
		[WeakSelf, Path, Action, OpId, Body, Done, bAllowAuthRetry, StartSeconds, RequestPid](const FCloudResponse& Response)
	{
		if (UCloudEconomySubsystem* Self = WeakSelf.Get())
		{
			Self->HandleOpResponse(Path, Action, OpId, Body, Done, bAllowAuthRetry, StartSeconds, RequestPid, Response);
		}
	});
}

void UCloudEconomySubsystem::ApplyStateFromResponse(const FCloudResponse& Response)
{
	if (!Response.State.IsValid())
	{
		return;
	}
	// 로컬 경제에서 서버로 가는 요청(쿠폰·랭킹)의 state 는 서버 지갑이다 ― 기기 지갑을 덮으면 재화가 바뀐다
	if (!UCGDevSettings::IsServerEconomy())
	{
		return;
	}

	FServerEconomyState Parsed;
	FString ParseError;
	if (!FCloudEconomyData::ParseState(Response.State, Parsed, ParseError))
	{
		UE_LOG(LogTemp, Warning, TEXT("[CloudEconomy] state parse fail msg=%s"), *ParseError);
		return;
	}

	// 지출·소모 응답의 state 는 부분 봉투다(wallet 만 / inventory 만) ― 절 존재 플래그가 나머지를 지킨다
	FString ApplyError;
	if (!ApplyServerEconomyStateTo(Parsed, ResolveTargets(), ApplyError))
	{
		UE_LOG(LogTemp, Error, TEXT("[CloudEconomy] apply fail code=INTERNAL msg=%s"), *ApplyError);
		return;
	}

	// 부분 봉투는 LastState 를 통째로 덮지 않는다 ― 있는 절만 갱신한다
	if (Parsed.bHasWallet)
	{
		LastState.Wallet = Parsed.Wallet;
		LastState.bHasWallet = true;
	}
	if (Parsed.bHasInventory)
	{
		LastState.Inventory = Parsed.Inventory;
		LastState.bHasInventory = true;
	}
	if (Parsed.bHasShop)
	{
		LastState.Shop = Parsed.Shop;
		LastState.bHasShop = true;
	}
	if (Parsed.bHasAttendance)
	{
		LastState.Attendance = Parsed.Attendance;
		LastState.bHasAttendance = true;
	}
	if (Parsed.bHasRanking)
	{
		LastState.Ranking = Parsed.Ranking;
		LastState.bHasRanking = true;
	}
	if (!Parsed.DayKey.IsEmpty())
	{
		LastState.DayKey = Parsed.DayKey;
	}
	if (!Parsed.WeekKey.IsEmpty())
	{
		LastState.WeekKey = Parsed.WeekKey;
	}
	LastState.bValid = true;
}

void UCloudEconomySubsystem::HandleOpResponse(
	const FString& Path,
	const FString& Action,
	const FString& OpId,
	const FString& Body,
	FOnCloudOp Done,
	bool bAllowAuthRetry,
	double StartSeconds,
	const FString& RequestPid,
	const FCloudResponse& Response)
{
	const int32 ElapsedMs = static_cast<int32>((FPlatformTime::Seconds() - StartSeconds) * 1000.0);
	const FString OpShort = OpId.Left(8);

	UGameInstance* GI = GetGameInstance();
	UFirebaseAuthSubsystem* AuthMgr = GI ? GI->GetSubsystem<UFirebaseAuthSubsystem>() : nullptr;
	// 응답은 요청을 보낸 계정에서만 적용한다 ― 계정이 바뀌었으면 state 를 버린다(저널 거래는 저널의 계정으로도 확인한다)
	if (CurrentAuthPid() != RequestPid || !IsJournaledOpForCurrentAccount(Action, OpId))
	{
		UE_LOG(LogTemp, Error, TEXT("[CloudEconomy] %s response account mismatch op=%s; state ignored"), *Action, *OpId.Left(8));
		FCloudOpResult Mismatch;
		Mismatch.Code = CloudErr::AuthInvalid;
		Mismatch.HttpStatus = 401;
		Mismatch.OpId = OpId;
		Done.ExecuteIfBound(Mismatch);
		return;
	}

	// 401 은 같은 opId·같은 바디로 딱 1회 재시도한다 ― 지문이 바뀌면 409 OP_ID_MISMATCH 다
	if (Response.HttpStatus == 401 && bAllowAuthRetry && AuthMgr)
	{
		TWeakObjectPtr<UCloudEconomySubsystem> WeakSelf(this);
		const bool bScheduled = AuthMgr->NotifyAuthRejected(Response.Code,
			[WeakSelf, Path, Action, OpId, Body, Done, RequestPid](bool bRecovered)
		{
			UCloudEconomySubsystem* Self = WeakSelf.Get();
			if (!Self)
			{
				return;
			}

			// 재인증이 다른 계정으로 붙었으면 그 계정 토큰으로 다시 보내지 않는다(아래 포기 경로로 실패를 전달한다)
			if (bRecovered && Self->CurrentAuthPid() == RequestPid)
			{
				Self->SendEconomyOp(Path, Action, OpId, Body, Done, /*bAllowAuthRetry=*/false);
				return;
			}

			// 재인증을 포기했다 ― 호출부가 pending 플래그를 풀 수 있게 실패를 반드시 전달한다
			FCloudOpResult Abandoned;
			Abandoned.Code = CloudErr::AuthInvalid;
			Abandoned.Message = TEXT("re-authentication abandoned");
			Abandoned.HttpStatus = 401;
			Abandoned.OpId = OpId;
			UE_LOG(LogTemp, Warning, TEXT("[CloudEconomy] %s fail code=%s op=%s ms=0 (재인증 포기)"),
				*Action, *Abandoned.Code.ToString(), *OpId.Left(8));
			Done.ExecuteIfBound(Abandoned);
		});

		if (bScheduled)
		{
			return;
		}
	}

	FCloudOpResult Result;
	Result.bOk = Response.bOk;
	Result.Code = Response.Code.IsEmpty() ? NAME_None : FName(*Response.Code);
	Result.Message = Response.Message;
	Result.HttpStatus = Response.HttpStatus;
	Result.Result = Response.Result;
	Result.OpId = OpId;

	if (Response.Root.IsValid())
	{
		const TSharedPtr<FJsonObject>* OpObject = nullptr;
		if (Response.Root->TryGetObjectField(TEXT("op"), OpObject) && OpObject && OpObject->IsValid())
		{
			(*OpObject)->TryGetBoolField(TEXT("replayed"), Result.bReplayed);
		}
	}

	// 실패 응답도 state 를 싣는다(잔액 부족 등) ― 로컬이 서버값으로 정정되는 자가 치유 경로다
	ApplyStateFromResponse(Response);

	if (Result.bOk)
	{
		if (AuthMgr)
		{
			AuthMgr->NotifyAuthAccepted();
		}
		UE_LOG(LogTemp, Log, TEXT("[CloudEconomy] %s ok code=OK op=%s ms=%d replayed=%d"),
			*Action, *OpShort, ElapsedMs, Result.bReplayed ? 1 : 0);
	}
	else
	{
		UE_LOG(LogTemp, Warning, TEXT("[CloudEconomy] %s fail code=%s op=%s ms=%d"),
			*Action, *Result.Code.ToString(), *OpShort, ElapsedMs);
		// 쓰기 영구 거절 ― 호출부가 실패를 처리하기 전에 잠가 둬야 재시도 예약이 멈춘 경제를 보고, 안내가 영구 차단 문구가 된다.
		// 정지(ACCOUNT_BANNED)는 인증 쪽 계정 잠금, 그 밖의 403 FORBIDDEN 은 쓰기 잠금
		NotifyPermanentWriteRejection(Result.HttpStatus, Result.Code, Action);
	}

	Done.ExecuteIfBound(Result);
}

// ===== 지급 응답 해석 =====

bool UCloudEconomySubsystem::IsClaimBenign(FName Code)
{
	return Code == CloudErr::AlreadyClaimed;
}

int32 UCloudEconomySubsystem::ResolveCreditedAmount(int32 Requested, int32 ServerCredited)
{
	return FMath::Clamp(ServerCredited, 0, FMath::Max(0, Requested));
}

int32 UCloudEconomySubsystem::ReadCreditedAmount(const FCloudOpResult& OpResult, int32 Requested)
{
	int32 ServerCredited = 0;
	if (OpResult.Result.IsValid())
	{
		OpResult.Result->TryGetNumberField(TEXT("credited"), ServerCredited);
	}
	return ResolveCreditedAmount(Requested, ServerCredited);
}

// ===== pending 플래그 =====

bool UCloudEconomySubsystem::BeginPendingAction(FName ActionKey)
{
	if (ActionKey.IsNone() || PendingActions.Contains(ActionKey))
	{
		return false;
	}

	PendingActions.Add(ActionKey);
	return true;
}

void UCloudEconomySubsystem::EndPendingAction(FName ActionKey)
{
	PendingActions.Remove(ActionKey);
}
