// Fill out your copyright notice in the Description page of Project Settings.

#include "Manager/RecruitmentManagerSubsystem.h"
#include "Utils/CGTimerUtils.h"
#include "Manager/MissionManagerSubsystem.h"
#include "Manager/EmployeeManager.h"
#include "Entity/Officeworker/FunnyOfficeworker.h"  // ResolveGachaTier (코스메틱 등급)
#include "Manager/TableManagerSubsystem.h"
#include "Manager/SaveLoadManager.h"
#include "Manager/ResourceItemManager.h"
#include "Manager/ItemInventoryManager.h"
#include "Manager/UIManagerSubsystem.h"
#include "Manager/EntityManager.h"
#include "Manager/BuildingTraitManagerSubsystem.h"
#include "Entity/Building/BuildingBaseActor.h"
#include "Enum/BuildingTraitTarget.h"
#include "Office/OfficeManager.h"
#include "Office/WorkstationActorBase.h"
#include "Data/GameSaveData.h"
#include "Data/EmployeeTypes.h"
#include "Data/EmployeePotentialData.h"
#include "Data/RecruitmentCapacityTicketRules.h"
#include "Data/RewardGrant.h"
#include "Table/BuildingData.h"
#include "Table/GachaOddsTable.h"
#include "Table/MissionTable.h"
#include "Utils/GachaBatchMath.h"
#include "Utils/GachaOddsMath.h"
#include "Manager/CloudEconomySubsystem.h"
#include "Data/CloudEconomyData.h"
#include "Global/CGDevSettings.h"
#include "Dom/JsonObject.h"
#include "TimerManager.h"

namespace
{
	// 서버 카탈로그 reason ― `consumeRules.json`/`spendRules.json` 과 바이트 단위로 같아야 한다(다르면 400)
	const FName ConsumeReason_RecruitPull(TEXT("recruit.pull"));
	const FName SpendReason_RecruitAdvanced(TEXT("gacha.recruit.advanced"));
	const FName SpendReason_RecruitPremium(TEXT("gacha.recruit.premium"));

	// `/wallet/spend` 프리미엄은 meta.count 만큼 마일리지를 준다. 다이아는 단일 전용이라 항상 1
	const int32 PremiumSpendMileageCount = 1;

	// 저장된 영수증을 환급 판정이 받는 결과 목록 모양으로 펼친다(직원 ID·등급·티어·건물만 쓴다)
	TArray<FGachaResultData> MakePaidResultsFromReceipt(const FRecruitPullReceipt& Receipt)
	{
		TArray<FGachaResultData> PaidResults;
		PaidResults.Reserve(Receipt.EmployeeIDs.Num());
		for (int32 RollIndex = 0; RollIndex < Receipt.EmployeeIDs.Num(); ++RollIndex)
		{
			FGachaResultData& Result = PaidResults.AddDefaulted_GetRef();
			Result.ResultEmployee.EmployeeID = Receipt.EmployeeIDs[RollIndex];
			Result.PotentialRarity = Receipt.Rarities.IsValidIndex(RollIndex) ? Receipt.Rarities[RollIndex] : ELootBoxRarity::Common;
			Result.UsedTier = Receipt.Tier;
			Result.TargetBuildingIndex = Receipt.BuildingIndex;
		}
		return PaidResults;
	}
}

void URecruitmentManagerSubsystem::Initialize(FSubsystemCollectionBase& Collection)
{
	Super::Initialize(Collection);
	Collection.InitializeDependency<USaveLoadManager>();
	Collection.InitializeDependency<UCloudEconomySubsystem>();

	if (UGameInstance* GI = GetGameInstance())
	{
		if (USaveLoadManager* SaveMgr = GI->GetSubsystem<USaveLoadManager>())
		{
			SaveMgr->OnGameDataLoaded.AddUObject(this, &URecruitmentManagerSubsystem::HandleGameDataLoaded);
		}
		if (UCloudEconomySubsystem* Cloud = GI->GetSubsystem<UCloudEconomySubsystem>())
		{
			Cloud->OnEconomyReady.AddUObject(this, &URecruitmentManagerSubsystem::HandleEconomyReady);
		}
	}
	UE_LOG(LogTemp, Log, TEXT("[RecruitmentManager] Initialized (Gacha System)"));
}

void URecruitmentManagerSubsystem::Deinitialize()
{
	if (UGameInstance* GI = GetGameInstance())
	{
		if (USaveLoadManager* SaveMgr = GI->GetSubsystem<USaveLoadManager>())
		{
			SaveMgr->OnGameDataLoaded.RemoveAll(this);
		}
		if (UCloudEconomySubsystem* Cloud = GI->GetSubsystem<UCloudEconomySubsystem>())
		{
			Cloud->OnEconomyReady.RemoveAll(this);
		}
		if (FTimerManager* Timers = CGTimer::GetLive(GI)) Timers->ClearAllTimersForObject(this);
	}
	Super::Deinitialize();
}

// ========== 캐시된 서브시스템 ==========

UEmployeeManager* URecruitmentManagerSubsystem::GetEmployeeManager() const
{
	if (!EmployeeManager)
	{
		EmployeeManager = GetGameInstance()->GetSubsystem<UEmployeeManager>();
	}
	return EmployeeManager;
}

UTableManagerSubsystem* URecruitmentManagerSubsystem::GetTableManager() const
{
	if (!TableManager)
	{
		TableManager = GetGameInstance()->GetSubsystem<UTableManagerSubsystem>();
	}
	return TableManager;
}

bool URecruitmentManagerSubsystem::SaveGameData()
{
	if (USaveLoadManager* SaveMgr = GetGameInstance()->GetSubsystem<USaveLoadManager>())
	{
		return SaveMgr->SaveGameData();
	}
	return false;
}

int32 URecruitmentManagerSubsystem::GetTotalPermanentEmployeeCapacity(bool& bOutComplete) const
{
	bOutComplete = false;

	UWorld* CurrentWorld = GetWorld();
	UEntityManager* EntityMgr = CurrentWorld ? CurrentWorld->GetSubsystem<UEntityManager>() : nullptr;
	UTableManagerSubsystem* TableMgr = GetTableManager();
	if (!EntityMgr || !TableMgr)
	{
		UE_LOG(LogTemp, Warning, TEXT("[RecruitCapacity] EntityManager or TableManager is unavailable"));
		return 0;
	}

	static const FName CompletedBuildingTag(TEXT("Building"));
	int64 TotalCapacity = 0;
	for (ABuildingBaseActor* Building : EntityMgr->GetBuildings())
	{
		if (!IsValid(Building)
			|| Building->GetCompanyType() == ECompanyType::None
			|| !Building->Tags.Contains(CompletedBuildingTag))
		{
			continue;
		}

		bool bFoundBuildingData = false;
		const FBuildingData BuildingData = TableMgr->GetBuildingData(Building->GetBuildingID(), bFoundBuildingData);
		if (!bFoundBuildingData)
		{
			UE_LOG(LogTemp, Warning, TEXT("[RecruitCapacity] Missing BuildingData row: %s"),
				*Building->GetBuildingID().ToString());
			return 0;
		}

		const int32 AddedFloors = Building->GetEnhancementLevel(EBuildingEnhancementType::BuildingFloor);
		TotalCapacity += FMath::Max(0, BuildingData.GetEmployeeCapacity(AddedFloors));
		if (TotalCapacity > MAX_int32)
		{
			UE_LOG(LogTemp, Error, TEXT("[RecruitCapacity] Total permanent capacity exceeds int32"));
			return 0;
		}
	}

	bOutComplete = true;
	return static_cast<int32>(TotalCapacity);
}

int32 URecruitmentManagerSubsystem::ReconcilePermanentCapacityTickets(bool bShouldSave, bool bShowRewardToast)
{
	UGameInstance* GameInstance = GetGameInstance();
	USaveLoadManager* SaveMgr = GameInstance ? GameInstance->GetSubsystem<USaveLoadManager>() : nullptr;
	USaveGame_GameData* SaveData = SaveMgr ? SaveMgr->GetCurrentSaveData() : nullptr;
	UItemInventoryManager* ItemMgr = GameInstance ? GameInstance->GetSubsystem<UItemInventoryManager>() : nullptr;
	if (!SaveMgr || !SaveData || !ItemMgr)
	{
		UE_LOG(LogTemp, Warning, TEXT("[RecruitCapacity] SaveData or ItemInventoryManager is unavailable"));
		return 0;
	}

	bool bCapacityComplete = false;
	const int32 CurrentCapacity = GetTotalPermanentEmployeeCapacity(bCapacityComplete);
	if (!bCapacityComplete)
	{
		return 0;
	}

	const int32 OldCreditedCapacity = SaveData->GameData.CreditedPermanentEmployeeCapacity;
	const FRecruitmentCapacityTicketDecision Decision =
		FRecruitmentCapacityTicketRules::Evaluate(CurrentCapacity, OldCreditedCapacity);
	if (Decision.GrantCount <= 0)
	{
		return 0;
	}

	FMissionReward TicketReward;
	TicketReward.ItemType = EItemType::RecruitTicketNormal;
	TicketReward.ItemAmount = Decision.GrantCount;
	const TArray<FMissionReward> Rewards{TicketReward};

	// 서버 경제는 늘어난 정원 구간 (기존 적립, 새 적립] 을 출처로 받는다 ― 서버는 자기 적립 수위를 넘는 몫만 준다
	SaveData->GameData.CreditedPermanentEmployeeCapacity = Decision.NewCreditedCapacity;
	FRewardGrant::Commit(GameInstance, Rewards,
		{ CloudRewardSource::RecruitCapacity(FMath::Max(0, OldCreditedCapacity), Decision.NewCreditedCapacity) });

	if (bShouldSave)
	{
		SaveGameData();
	}

	if (bShowRewardToast)
	{
		const FText ToastTitle = NSLOCTEXT("RecruitCapacity", "GrantToast", "일반 채용권 획득");
		if (UUIManagerSubsystem* UIManager = GameInstance->GetSubsystem<UUIManagerSubsystem>())
		{
			UIManager->ShowRewardToast(Rewards, ToastTitle, true);
		}
	}

	UE_LOG(LogTemp, Log,
		TEXT("[RecruitCapacity] Current=%d, Credited=%d->%d, Granted=%d"),
		CurrentCapacity, OldCreditedCapacity, Decision.NewCreditedCapacity, Decision.GrantCount);
	return Decision.GrantCount;
}

// ========================================================================
// 가챠 뽑기 시스템
// ========================================================================

int32 URecruitmentManagerSubsystem::GetDiamondCost(EGachaTier Tier) const
{
	switch (Tier)
	{
	case EGachaTier::Advanced: return AdvancedDiamondCost;
	case EGachaTier::Premium:  return PremiumDiamondCost;
	default:                   return 0;   // 일반은 다이아 폴백 없음
	}
}

EItemType URecruitmentManagerSubsystem::GetTicketTypeForTier(EGachaTier Tier)
{
	switch (Tier)
	{
	case EGachaTier::Normal:   return EItemType::RecruitTicketNormal;
	case EGachaTier::Advanced: return EItemType::RecruitTicketAdvanced;
	default:                   return EItemType::RecruitTicketPremium;
	}
}

bool URecruitmentManagerSubsystem::CanExecuteGachaPull(EGachaTier Tier) const
{
	UItemInventoryManager* ItemMgr = GetGameInstance()->GetSubsystem<UItemInventoryManager>();
	UResourceItemManager* ResourceMgr = GetGameInstance()->GetSubsystem<UResourceItemManager>();

	// 티어별 채용권 타입 매핑
	EItemType TicketType = EItemType::None;
	int32 DiamondCost = 0;

	switch (Tier)
	{
	case EGachaTier::Normal:
		TicketType = EItemType::RecruitTicketNormal;
		break;
	case EGachaTier::Advanced:
		TicketType = EItemType::RecruitTicketAdvanced;
		DiamondCost = AdvancedDiamondCost;
		break;
	case EGachaTier::Premium:
		TicketType = EItemType::RecruitTicketPremium;
		DiamondCost = PremiumDiamondCost;
		break;
	}

	// 채용권이 있으면 OK
	if (ItemMgr && ItemMgr->HasItem(TicketType, 1))
	{
		return true;
	}

	// 고급/프리미엄은 Diamond 폴백
	if (DiamondCost > 0 && ResourceMgr && ResourceMgr->HasResource(EResourceType::Diamond, DiamondCost))
	{
		return true;
	}

	// 일반은 채용권 전용 (Diamond 폴백 없음)
	return false;
}

bool URecruitmentManagerSubsystem::DeductGachaCost(EGachaTier Tier, bool bAllowDiamondFallback)
{
	UItemInventoryManager* ItemMgr = GetGameInstance()->GetSubsystem<UItemInventoryManager>();
	UResourceItemManager* ResourceMgr = GetGameInstance()->GetSubsystem<UResourceItemManager>();

	EItemType TicketType = EItemType::None;
	int32 DiamondCost = 0;

	switch (Tier)
	{
	case EGachaTier::Normal:
		TicketType = EItemType::RecruitTicketNormal;
		break;
	case EGachaTier::Advanced:
		TicketType = EItemType::RecruitTicketAdvanced;
		DiamondCost = AdvancedDiamondCost;
		break;
	case EGachaTier::Premium:
		TicketType = EItemType::RecruitTicketPremium;
		DiamondCost = PremiumDiamondCost;
		break;
	}

	// 채용권 우선 사용
	if (ItemMgr && ItemMgr->HasItem(TicketType, 1))
	{
		return ItemMgr->SpendItem(TicketType, 1, false);
	}

	// Diamond 폴백 (고급/프리미엄만)
	if (bAllowDiamondFallback && DiamondCost > 0 && ResourceMgr && ResourceMgr->HasResource(EResourceType::Diamond, DiamondCost))
	{
		ResourceMgr->SpendResource(EResourceType::Diamond, DiamondCost, false);
		return true;
	}

	return false;
}

bool URecruitmentManagerSubsystem::HasPullOddsData(EGachaTier Tier, int32 BuildingIndex) const
{
	const bool bNeedsPityRule = Tier == EGachaTier::Advanced || Tier == EGachaTier::Premium;
	if (GetNextPullProbabilityTableForUI(Tier, GetHRPower(BuildingIndex)).Num() > 0 && (!bNeedsPityRule || GetPityRule(Tier)))
	{
		return true;
	}
	UE_LOG(LogTemp, Warning, TEXT("[RecruitmentManager] 뽑기 거부 - 확률표·천장 규칙 없음(DT_GachaRarityOdds / DT_GachaPityRule), 재화를 쓰지 않습니다. Tier=%d"),
		static_cast<int32>(Tier));
	return false;
}

bool URecruitmentManagerSubsystem::ExecuteGachaPull(EGachaTier Tier, int32 BuildingIndex, FGachaResultData& OutResult,
	bool bShouldSave, bool bAllowDiamondFallback)
{
	if (!HasPullOddsData(Tier, BuildingIndex))
	{
		return false;
	}

	// 1. 뽑기 가능 여부 확인
	if (!CanExecuteGachaPull(Tier))
	{
		UE_LOG(LogTemp, Warning, TEXT("[RecruitmentManager] Cannot execute gacha pull - insufficient resources. Tier=%d"), static_cast<int32>(Tier));
		return false;
	}

	// 2. 재화 차감
	if (!DeductGachaCost(Tier, bAllowDiamondFallback))
	{
		UE_LOG(LogTemp, Warning, TEXT("[RecruitmentManager] Failed to deduct gacha cost. Tier=%d"), static_cast<int32>(Tier));
		return false;
	}

	ApplyLocalPullEffect(Tier, BuildingIndex, OutResult, /*bGrantMileage=*/true, EProductionDiscipline::Count);

	// 세이브는 로컬 효과 뒤 1회
	if (bShouldSave)
	{
		SaveGameData();
	}

	return true;
}

void URecruitmentManagerSubsystem::ApplyLocalPullEffect(EGachaTier Tier, int32 BuildingIndex, FGachaResultData& OutResult,
	bool bGrantMileage, EProductionDiscipline PrimaryDiscipline)
{
	// 3. HR 파워 계산
	int32 HRPower = GetHRPower(BuildingIndex);

	// 4. 잠재능력 등급 롤 (다음 1회 확률표 = 기본표 + 천장 보정). 회차는 카운터 증가 전에 잡는다
	const int32 PullNumber = GetPityCount(Tier) + 1;
	ELootBoxRarity PotentialRarity = RollPotentialRarity(Tier, HRPower);

	// 5. 직원 인스턴스 생성 (+0 인턴)
	FEmployeeInstance NewEmployee = GenerateGachaEmployee(PotentialRarity, BuildingIndex, PrimaryDiscipline);

	// 6. Pity 카운터 업데이트 — Legendary 획득 시에만 리셋 — RECRUITMENT_SYSTEM v2.2 정합
	const FGachaPityRuleRow* PityRule = GetPityRule(Tier);
	const bool bWasPity = PityRule && PityRule->HardPity > 0 && PullNumber >= PityRule->HardPity;
	if (bWasPity)
	{
		UE_LOG(LogTemp, Log, TEXT("[RecruitmentManager] Hard Pity triggered - Tier=%d, Pull=%d"),
			static_cast<int32>(Tier), PullNumber);
	}

	if (Tier == EGachaTier::Advanced)
	{
		GachaData.AdvancedPity.IncrementPull();
		if (PotentialRarity >= ELootBoxRarity::Legendary)
		{
			GachaData.AdvancedPity.ResetPity();
		}
	}
	else if (Tier == EGachaTier::Premium)
	{
		GachaData.PremiumPity.IncrementPull();
		if (PotentialRarity >= ELootBoxRarity::Legendary)
		{
			GachaData.PremiumPity.ResetPity();
		}

		// 7. 마일리지 적립 (프리미엄 전용) ― 적립량은 상점 안내·서버 카탈로그와 같은 DT 값
		if (bGrantMileage && PityRule && PityRule->MileagePerPull > 0)
		{
			GachaData.Mileage.CurrentPoints += PityRule->MileagePerPull;
			OnMileageChanged.Broadcast(GachaData.Mileage.CurrentPoints);
		}
	}

	// 8. 결과 구성
	OutResult.ResultEmployee = NewEmployee;
	OutResult.PotentialRarity = PotentialRarity;
	OutResult.UsedTier = Tier;
	OutResult.bWasPityGuaranteed = bWasPity;
	OutResult.TargetBuildingIndex = BuildingIndex;

	// 뽑기 시점에 초상화 미리 촬영 → 가챠 연출(수 초) 동안 {ID}.png 준비 완료 → [확인] 시 지연/깜빡임 없음.
	// (확인 안 하고 다시 뽑으면 안 쓰는 PNG 가 남지만 사소함. 확정 캡처는 HireEmployeeFromCard 에서 제거.)
	if (UEmployeeManager* EmpMgr = GetEmployeeManager())
	{
		EmpMgr->CaptureEmployeePortrait(
			FString::FromInt(NewEmployee.EmployeeID),
			UEmployeeTypeHelper::GetRankFromEnhancementLevel(NewEmployee.EnhancementLevel),
			NewEmployee.Gender,
			NewEmployee.Department,
			AFunnyOfficeworker::ResolveGachaTier(NewEmployee)
		);
	}

	UE_LOG(LogTemp, Log, TEXT("[RecruitmentManager] Gacha Pull - Tier=%d, Potential=%d, Building=%d, Pity=%s"),
		static_cast<int32>(Tier), static_cast<int32>(PotentialRarity), BuildingIndex,
		bWasPity ? TEXT("YES") : TEXT("NO"));

	// 9. 델리게이트 브로드캐스트
	OnGachaPullCompleted.Broadcast(OutResult);
}

// ===== 서버 권위 뽑기 =====

UCloudEconomySubsystem* URecruitmentManagerSubsystem::GetCloudEconomy() const
{
	UGameInstance* GI = GetGameInstance();
	return GI ? GI->GetSubsystem<UCloudEconomySubsystem>() : nullptr;
}

EGachaPullRoute URecruitmentManagerSubsystem::ResolvePullRoute(bool bHasTicket, bool bAllowDiamond)
{
	if (bHasTicket)
	{
		return EGachaPullRoute::Ticket;
	}
	return bAllowDiamond ? EGachaPullRoute::Diamond : EGachaPullRoute::None;
}

int32 URecruitmentManagerSubsystem::ResolveRollCount(int32 Requested, int32 ServerAmount)
{
	return FMath::Clamp(ServerAmount, 0, FMath::Max(0, Requested));
}

bool URecruitmentManagerSubsystem::ShouldFallbackToDiamond(int32 HttpStatus, FName Code, bool bAllowDiamondFallback)
{
	return bAllowDiamondFallback && HttpStatus == 409 && Code == CloudErr::InsufficientItems;
}

bool URecruitmentManagerSubsystem::ShouldSkipLocalEffect(bool bReplayed)
{
	return bReplayed;
}

bool URecruitmentManagerSubsystem::ShouldGrantLocalMileage(bool bServerAuthoritative)
{
	return !bServerAuthoritative;
}

bool URecruitmentManagerSubsystem::AllowsDiamondFallback(EGachaTier Tier, int32 RequestedCount)
{
	return RequestedCount == 1 && !GachaSpendReason(Tier).IsNone();
}

FName URecruitmentManagerSubsystem::GachaActionKey(EGachaTier Tier)
{
	return FName(*FString::Printf(TEXT("gacha.recruit.tier%d"), static_cast<int32>(Tier)));
}

FName URecruitmentManagerSubsystem::GachaSpendReason(EGachaTier Tier)
{
	switch (Tier)
	{
	case EGachaTier::Advanced:
		return SpendReason_RecruitAdvanced;
	case EGachaTier::Premium:
		return SpendReason_RecruitPremium;
	default:
		// 일반은 채용권 전용 ― 다이아 경로가 없다
		return NAME_None;
	}
}

void URecruitmentManagerSubsystem::RequestGachaPull(EGachaTier Tier, int32 BuildingIndex, int32 RequestedCount,
	FOnGachaPullDone Done, EProductionDiscipline PrimaryDiscipline, bool bAllowDiamondFallback)
{
	if (static_cast<uint8>(PrimaryDiscipline) > static_cast<uint8>(EProductionDiscipline::Count))
	{
		UE_LOG(LogTemp, Error, TEXT("[RecruitmentManager] Invalid primary discipline for gacha pull: %d"),
			static_cast<int32>(PrimaryDiscipline));
		Done.ExecuteIfBound(false, TArray<FGachaResultData>());
		return;
	}

	// 서버가 재화를 깎은 뒤에는 되돌릴 길이 없다 ― 요청 전에 거절한다
	if (!HasPullOddsData(Tier, BuildingIndex))
	{
		Done.ExecuteIfBound(false, TArray<FGachaResultData>());
		return;
	}

	const int32 Count = FMath::Clamp(RequestedCount, 1, GachaBatchMath::MaxBatchPull);
	const FName ActionKey = GachaActionKey(Tier);

	UCloudEconomySubsystem* Cloud = GetCloudEconomy();
	if (!Cloud)
	{
		UE_LOG(LogTemp, Error, TEXT("[RecruitmentManager] 뽑기 실패 - CloudEconomySubsystem 없음. Tier=%d"),
			static_cast<int32>(Tier));
		Done.ExecuteIfBound(false, TArray<FGachaResultData>());
		return;
	}

	// 중복 클릭 ― 내가 잡은 pending 이 아니므로 풀지 않는다
	if (!Cloud->BeginPendingAction(ActionKey))
	{
		UE_LOG(LogTemp, Log, TEXT("[RecruitmentManager] 뽑기 요청 중복 - 진행 중. Tier=%d"), static_cast<int32>(Tier));
		Done.ExecuteIfBound(false, TArray<FGachaResultData>());
		return;
	}

	// ① 로컬 캐시로 경로만 고른다 ― 차감은 서버가 한다
	const bool bAllowDiamond = bAllowDiamondFallback && AllowsDiamondFallback(Tier, Count);
	UItemInventoryManager* ItemMgr = GetGameInstance()->GetSubsystem<UItemInventoryManager>();
	const bool bHasTicket = ItemMgr && ItemMgr->HasItem(GetTicketTypeForTier(Tier), Count);

	switch (ResolvePullRoute(bHasTicket, bAllowDiamond))
	{
	case EGachaPullRoute::Ticket:
		SendConsumeThenRoll(Tier, BuildingIndex, Count, ActionKey, bAllowDiamond, Done, PrimaryDiscipline);
		break;
	case EGachaPullRoute::Diamond:
		SendSpendThenRoll(Tier, BuildingIndex, ActionKey, Done, PrimaryDiscipline);
		break;
	default:
		UE_LOG(LogTemp, Log, TEXT("[RecruitmentManager] 뽑기 요청 미전송 - 티켓·다이아 모두 불가. Tier=%d Count=%d"),
			static_cast<int32>(Tier), Count);
		FinishServerPull(Tier, BuildingIndex, /*bOk=*/false, /*Rolls=*/0, /*bReplayed=*/false, EGachaPullRoute::None,
			FString(), ActionKey, Done, PrimaryDiscipline);
		break;
	}
}

void URecruitmentManagerSubsystem::SendConsumeThenRoll(EGachaTier Tier, int32 BuildingIndex, int32 RequestedCount,
	FName ActionKey, bool bAllowDiamond, FOnGachaPullDone Done, EProductionDiscipline PrimaryDiscipline)
{
	UCloudEconomySubsystem* Cloud = GetCloudEconomy();
	if (!Cloud)
	{
		FinishServerPull(Tier, BuildingIndex, /*bOk=*/false, /*Rolls=*/0, /*bReplayed=*/false, EGachaPullRoute::Ticket,
			FString(), ActionKey, Done, PrimaryDiscipline);
		return;
	}

	const FName ItemName = FCloudEconomyData::ItemTypeToName(GetTicketTypeForTier(Tier));

	// 응답 전에 서브시스템이 내려가면 CreateLambda 는 죽은 this 를 만진다
	Cloud->RequestConsume(ConsumeReason_RecruitPull, ItemName, RequestedCount,
		UCloudEconomySubsystem::FOnCloudOp::CreateWeakLambda(this,
			[this, Tier, BuildingIndex, RequestedCount, ActionKey, bAllowDiamond, Done, PrimaryDiscipline](const FCloudOpResult& OpResult)
	{
		if (!OpResult.bOk)
		{
			// 409 만 폴백한다 ― 타임아웃에서 폴백하면 티켓과 다이아를 둘 다 낸다(새 opId 라 멱등이 못 막는다)
			if (ShouldFallbackToDiamond(OpResult.HttpStatus, OpResult.Code, bAllowDiamond))
			{
				// pending 을 이어받는다 ― 풀고 다시 잡으면 그 틈에 두 번째 클릭이 들어온다
				SendSpendThenRoll(Tier, BuildingIndex, ActionKey, Done, PrimaryDiscipline);
				return;
			}
			FinishServerPull(Tier, BuildingIndex, /*bOk=*/false, /*Rolls=*/0, OpResult.bReplayed, EGachaPullRoute::Ticket,
				OpResult.OpId, ActionKey, Done, PrimaryDiscipline);
			return;
		}

		// 요청값이 아니라 서버가 인정한 수량만큼 돌린다
		int32 ServerAmount = 0;
		if (OpResult.Result.IsValid())
		{
			OpResult.Result->TryGetNumberField(TEXT("amount"), ServerAmount);
		}

		FinishServerPull(Tier, BuildingIndex, /*bOk=*/true, ResolveRollCount(RequestedCount, ServerAmount),
			OpResult.bReplayed, EGachaPullRoute::Ticket, OpResult.OpId, ActionKey, Done, PrimaryDiscipline);
	}));
}

void URecruitmentManagerSubsystem::SendSpendThenRoll(EGachaTier Tier, int32 BuildingIndex, FName ActionKey,
	FOnGachaPullDone Done, EProductionDiscipline PrimaryDiscipline)
{
	UCloudEconomySubsystem* Cloud = GetCloudEconomy();
	const FName Reason = GachaSpendReason(Tier);
	const int32 Cost = GetDiamondCost(Tier);
	if (!Cloud || Reason.IsNone() || Cost <= 0)
	{
		FinishServerPull(Tier, BuildingIndex, /*bOk=*/false, /*Rolls=*/0, /*bReplayed=*/false, EGachaPullRoute::Diamond,
			FString(), ActionKey, Done, PrimaryDiscipline);
		return;
	}

	// 프리미엄만 부수효과가 있다 ― meta.count 가 없으면 서버가 400 을 준다
	FCloudMeta Meta;
	if (Reason == SpendReason_RecruitPremium)
	{
		Meta.Add(TEXT("count"), FCloudMetaValue::FromInt(PremiumSpendMileageCount));
	}

	Cloud->RequestSpend(CloudCurrency::Diamond, Cost, Reason, Meta,
		UCloudEconomySubsystem::FOnCloudOp::CreateWeakLambda(this,
			[this, Tier, BuildingIndex, ActionKey, Done, PrimaryDiscipline](const FCloudOpResult& OpResult)
	{
		if (!OpResult.bOk)
		{
			FinishServerPull(Tier, BuildingIndex, /*bOk=*/false, /*Rolls=*/0, OpResult.bReplayed, EGachaPullRoute::Diamond,
				OpResult.OpId, ActionKey, Done, PrimaryDiscipline);
			return;
		}

		// 다이아 경로는 단일 뽑기 전용이다(배치는 bAllowDiamondFallback=false)
		FinishServerPull(Tier, BuildingIndex, /*bOk=*/true, /*Rolls=*/1, OpResult.bReplayed, EGachaPullRoute::Diamond,
			OpResult.OpId, ActionKey, Done, PrimaryDiscipline);
	}));
}

void URecruitmentManagerSubsystem::FinishServerPull(EGachaTier Tier, int32 BuildingIndex, bool bOk, int32 Rolls,
	bool bReplayed, EGachaPullRoute Route, const FString& PaymentOpId, FName ActionKey, FOnGachaPullDone Done,
	EProductionDiscipline PrimaryDiscipline)
{
	TArray<FGachaResultData> Results;

	if (bOk && !ShouldSkipLocalEffect(bReplayed) && Rolls > 0)
	{
		// 마일리지는 서버가 적립하고 이 콜백 전에 지갑이 적용됐다 ― 로컬이 또 올리면 이중 계상이다
		const bool bGrantMileage = ShouldGrantLocalMileage(/*bServerAuthoritative=*/true);

		// 고용하지 못한 몫을 환급할 때 결제 경로와 천장 직전 값이 필요하다
		FRecruitPullReceipt Receipt;
		Receipt.Tier = Tier;
		Receipt.Route = Route;
		Receipt.BuildingIndex = BuildingIndex;
		Receipt.PaymentOpId = PaymentOpId;
		Receipt.PityBefore = GetPityData(Tier);

		Results.Reserve(Rolls);
		Receipt.EmployeeIDs.Reserve(Rolls);
		Receipt.Rarities.Reserve(Rolls);
		for (int32 i = 0; i < Rolls; ++i)
		{
			FGachaResultData Rolled;
			ApplyLocalPullEffect(Tier, BuildingIndex, Rolled, bGrantMileage, PrimaryDiscipline);
			Receipt.EmployeeIDs.Add(Rolled.ResultEmployee.EmployeeID);
			Receipt.Rarities.Add(Rolled.PotentialRarity);
			Results.Add(Rolled);
		}
		Receipt.PityAfter = GetPityData(Tier);
		// 천장·직원 번호와 같은 저장에 싣는다 ― 고용 확정 전에 앱이 꺼져도 다음 실행이 이 영수증으로 환급한다
		GachaData.PendingPullReceipts.Add(MoveTemp(Receipt));

		SaveGameData();
	}

	if (UCloudEconomySubsystem* Cloud = GetCloudEconomy())
	{
		Cloud->EndPendingAction(ActionKey);
	}

	// 결과를 받을 채용 흐름이 이미 내려갔다(레벨 전환 등) ― 아무도 고용하지 않으므로 결제분 전부를 환급한다
	if (!Done.ExecuteIfBound(bOk, Results) && Results.Num() > 0)
	{
		TArray<bool> NoneHired;
		NoneHired.Init(false, Results.Num());
		FRecruitRefundPlan Plan;
		const ERecruitRefundOutcome Outcome = RefundUnhiredPulls(Results, NoneHired, Plan);
		UE_LOG(LogTemp, Warning, TEXT("[RecruitmentManager] Pull result had no receiver; refunding all: tier=%d units=%d outcome=%d"),
			static_cast<int32>(Tier), Plan.RefundUnits, static_cast<int32>(Outcome));
	}
}

int32 URecruitmentManagerSubsystem::GetFreeCapacity(int32 BuildingIndex) const
{
	UEmployeeManager* EmpMgr = GetEmployeeManager();
	if (!EmpMgr)
	{
		return 0;
	}

	const int32 Capacity = EmpMgr->GetBuildingEmployeeCapacity(BuildingIndex, /*bLogIfZero=*/false);
	return FMath::Max(0, Capacity - EmpMgr->GetEmployeeCountInBuilding(BuildingIndex));
}

bool URecruitmentManagerSubsystem::ExecuteGachaPullBatch(EGachaTier Tier, int32 RequestedCount, int32 BuildingIndex,
	TArray<FGachaResultData>& OutResults)
{
	OutResults.Reset();

	UItemInventoryManager* ItemMgr = GetGameInstance() ? GetGameInstance()->GetSubsystem<UItemInventoryManager>() : nullptr;
	if (!ItemMgr)
	{
		return false;
	}

	// 실행 시점 재클램프 — 라벨 계산과 클릭 사이의 상태 변화 방어
	const int32 Count = GachaBatchMath::ComputeBatchPullCount(
		ItemMgr->GetItemCount(GetTicketTypeForTier(Tier)), GetFreeCapacity(BuildingIndex),
		FMath::Min(RequestedCount, GachaBatchMath::MaxBatchPull));

	for (int32 i = 0; i < Count; ++i)
	{
		FGachaResultData Result;
		// 티켓 전용(다이아 폴백 차단) — 클램프가 있어 정상 경로에선 폴백 조건이 안 되지만 이중 방어
		if (!ExecuteGachaPull(Tier, BuildingIndex, Result, /*bShouldSave=*/false, /*bAllowDiamondFallback=*/false))
		{
			break;   // 성공분만 반환
		}
		OutResults.Add(Result);
	}

	if (OutResults.Num() > 0)
	{
		SaveGameData();
	}
	return OutResults.Num() > 0;
}

bool URecruitmentManagerSubsystem::ConfirmGachaHire(const FGachaResultData& ResultData, AWorkstationActorBase* PreferredWorkstation,
	bool bShouldSave)
{
	return ConfirmGachaHireInternal(ResultData, PreferredWorkstation, bShouldSave, false);
}

bool URecruitmentManagerSubsystem::ConfirmGachaHireInternal(const FGachaResultData& ResultData,
	AWorkstationActorBase* PreferredWorkstation, bool bShouldSave, bool bBatchHire)
{
	UEmployeeManager* EmpManager = GetEmployeeManager();
	if (!EmpManager)
	{
		UE_LOG(LogTemp, Warning, TEXT("[RecruitmentManager] ConfirmGachaHire failed - EmployeeManager is null"));
		return false;
	}

	const int32 BuildingIndex = ResultData.TargetBuildingIndex;

	// pull-to-pool: 좌석을 점유하지 않고 건물 미배치 풀에 적립.
	// (좌석 배정은 책상 패널(WorkstationInfoWidget)에서 별도로 수행 → 좌석수 카운터도 거기서 관리)
	if (!EmpManager->HireEmployeeFromCardInternal(ResultData.ResultEmployee, BuildingIndex, bShouldSave, bBatchHire))
	{
		UE_LOG(LogTemp, Warning, TEXT("[RecruitmentManager] ConfirmGachaHire failed - HireEmployeeFromCard returned false"));
		return false;
	}

	UE_LOG(LogTemp, Log, TEXT("[RecruitmentManager] Gacha hire confirmed - Employee %d benched in building %d (pool)"),
		ResultData.ResultEmployee.EmployeeID, BuildingIndex);

	// 사원증 사번 — 건물별 누적 채용 순번 (단조 증가, SaveGame)
	if (FOfficeRecruitmentData* OfficeData = GetOrCreateOfficeData(BuildingIndex))
	{
		++OfficeData->TotalHiredCount;
	}

	// M4 RecruitEmployees 진행 신호 (튜토리얼 가이드). bCurrentBanked 가드로 정확히 1회.
	if (UMissionManagerSubsystem* MissionMgr = GetGameInstance()->GetSubsystem<UMissionManagerSubsystem>())
	{
		MissionMgr->NotifyHireConfirmed(ResultData);
	}

	// 자동 착석 — 미션 페이즈 전이(NotifyHireConfirmed) 후에 착석 신호가 나가도록 순서 고정.
	// 실패(만석/오피스 밖)는 벤치 유지 = 기존 pull-to-pool 폴백.
	if (UWorld* CurrentWorld = GetGameInstance() ? GetGameInstance()->GetWorld() : nullptr)
	{
		if (UOfficeManager* OfficeMgr = CurrentWorld->GetSubsystem<UOfficeManager>())
		{
			OfficeMgr->AutoSeatEmployee(ResultData.ResultEmployee.EmployeeID, PreferredWorkstation, bShouldSave);
		}
	}

	return true;
}

bool URecruitmentManagerSubsystem::ConfirmGachaHireBatch(const TArray<FGachaResultData>& Results,
	AWorkstationActorBase* PreferredWorkstation, int32& OutSeatedCount, int32& OutBenchedCount,
	bool bAllowPortraitCaptureInProgress)
{
	OutSeatedCount = 0;
	OutBenchedCount = 0;

	UEmployeeManager* EmpMgr = GetEmployeeManager();
	if (!EmpMgr || Results.IsEmpty())
	{
		return false;
	}

	// 사진 큐는 ID와 외형값을 복사해 보관한다. 오피스는 사진 완료보다 채용 저장을 우선한다.
	if (!bAllowPortraitCaptureInProgress && EmpMgr->IsPortraitCapturing())
	{
		UE_LOG(LogTemp, Warning, TEXT("[RecruitmentManager] Batch hire blocked: portrait capture in progress"));
		return false;
	}

	TMap<int32, int32> RequestedByBuilding;
	TSet<int32> EmployeeIDs;
	for (const FGachaResultData& Result : Results)
	{
		const int32 EmployeeID = Result.ResultEmployee.EmployeeID;
		if (EmployeeIDs.Contains(EmployeeID) || EmpMgr->GetEmployeeData(EmployeeID))
		{
			UE_LOG(LogTemp, Warning, TEXT("[RecruitmentManager] Batch hire blocked: duplicate employee ID %d"), EmployeeID);
			return false;
		}
		EmployeeIDs.Add(EmployeeID);
		++RequestedByBuilding.FindOrAdd(Result.TargetBuildingIndex);
	}
	for (const TPair<int32, int32>& Request : RequestedByBuilding)
	{
		const int32 CurrentCount = EmpMgr->GetEmployeeCountInBuilding(Request.Key);
		const int32 Capacity = EmpMgr->GetBuildingEmployeeCapacity(Request.Key);
		if (Capacity <= 0 || Request.Value > Capacity - CurrentCount)
		{
			UE_LOG(LogTemp, Warning, TEXT("[RecruitmentManager] Batch hire blocked: building %d capacity %d/%d, requested %d"),
				Request.Key, CurrentCount, Capacity, Request.Value);
			if (UUIManagerSubsystem* UIMgr = GetGameInstance()->GetSubsystem<UUIManagerSubsystem>())
			{
				UIMgr->ShowNotification(UEmployeeManager::GetCapacityFullMessage(), 3.0f, ENotificationType::Failed);
			}
			return false;
		}
	}

	bool bAll = true;

	for (int32 i = 0; i < Results.Num(); ++i)
	{
		// 뽑기 순서 = 사번 순서 (카드 ID NO 표시와 일치해야 함)
		if (!ConfirmGachaHireInternal(Results[i], i == 0 ? PreferredWorkstation : nullptr,
			/*bShouldSave=*/false, /*bBatchHire=*/true))
		{
			bAll = false;
			continue;
		}

		const FEmployeeInstance* HiredEmployee = EmpMgr ? EmpMgr->GetEmployeeData(Results[i].ResultEmployee.EmployeeID) : nullptr;
		if (HiredEmployee && HiredEmployee->bIsAssigned)
		{
			++OutSeatedCount;
		}
		else
		{
			++OutBenchedCount;
		}
	}

	if (OutSeatedCount + OutBenchedCount > 0)
	{
		// 저장 실패에도 이미 바뀐 메모리 로스터는 즉시 갱신한다.
		EmpMgr->OnEmployeeRosterChanged.Broadcast();
		return SaveGameData() && bAll;
	}
	return false;
}

int32 URecruitmentManagerSubsystem::GetTotalHiredCount(int32 BuildingIndex) const
{
	const FOfficeRecruitmentData* Found = OfficeRecruitmentMap.Find(BuildingIndex);
	return Found ? Found->TotalHiredCount : 0;
}

void URecruitmentManagerSubsystem::DiscardGachaResult()
{
	UE_LOG(LogTemp, Log, TEXT("[RecruitmentManager] Gacha result discarded"));
}

// ========================================================================
// 고용 실패분 환급
// ========================================================================

int32 URecruitmentManagerSubsystem::MileagePerPaidUnit(EGachaTier Tier)
{
	// 서버 consumeRules mileagePerItem(RecruitTicketPremium=1)·spendRules meta.count(=1)과 같은 값
	return Tier == EGachaTier::Premium ? PremiumSpendMileageCount : 0;
}

FGachaPityData URecruitmentManagerSubsystem::ReplayPity(const FGachaPityData& Before, const TArray<ELootBoxRarity>& HiredRarities)
{
	FGachaPityData Replayed = Before;
	for (const ELootBoxRarity Rarity : HiredRarities)
	{
		Replayed.IncrementPull();
		if (Rarity >= ELootBoxRarity::Legendary)
		{
			Replayed.ResetPity();
		}
	}
	return Replayed;
}

FRecruitRefundPlan URecruitmentManagerSubsystem::BuildRefundPlan(const FRecruitPullReceipt& Receipt,
	const TArray<FGachaResultData>& PaidResults, const TArray<bool>& HiredByRoll,
	int32 DiamondUnitCost, int32 MileagePerUnit)
{
	FRecruitRefundPlan Plan;
	Plan.Tier = Receipt.Tier;
	Plan.Route = Receipt.Route;
	if (PaidResults.Num() != HiredByRoll.Num() || PaidResults.Num() != Receipt.EmployeeIDs.Num())
	{
		return Plan;
	}
	TArray<ELootBoxRarity> HiredRarities;
	for (int32 RollIndex = 0; RollIndex < PaidResults.Num(); ++RollIndex)
	{
		if (PaidResults[RollIndex].ResultEmployee.EmployeeID != Receipt.EmployeeIDs[RollIndex])
		{
			return Plan;
		}
		if (HiredByRoll[RollIndex])
		{
			HiredRarities.Add(PaidResults[RollIndex].PotentialRarity);
		}
		else
		{
			++Plan.RefundUnits;
		}
	}
	Plan.bValid = true;
	if (Plan.RefundUnits == 0)
	{
		return Plan;
	}

	switch (Receipt.Route)
	{
	case EGachaPullRoute::Ticket:
		Plan.TicketType = GetTicketTypeForTier(Receipt.Tier);
		Plan.TicketCount = Plan.RefundUnits;
		break;
	case EGachaPullRoute::Diamond:
		Plan.DiamondAmount = FMath::Max(0, DiamondUnitCost) * Plan.RefundUnits;
		break;
	default:
		// 결제 경로를 모르면 무엇을 돌려줄지 정할 수 없다
		Plan.bValid = false;
		return Plan;
	}
	Plan.MileageRevoked = FMath::Max(0, MileagePerUnit) * Plan.RefundUnits;
	// 환급된 뽑기는 없던 일이다 ― 천장 진행도 고용된 뽑기만 남긴다
	Plan.bRestorePity = Receipt.Tier == EGachaTier::Advanced || Receipt.Tier == EGachaTier::Premium;
	Plan.PityAfterRefund = ReplayPity(Receipt.PityBefore, HiredRarities);
	return Plan;
}

ERecruitRefundOutcome URecruitmentManagerSubsystem::RefundUnhiredPulls(const TArray<FGachaResultData>& PaidResults,
	const TArray<bool>& HiredByRoll, FRecruitRefundPlan& OutPlan, bool bShouldSave)
{
	OutPlan = FRecruitRefundPlan();
	if (PaidResults.IsEmpty())
	{
		return ERecruitRefundOutcome::None;
	}

	const int32 ReceiptIndex = FindPendingReceiptIndex(PaidResults);
	if (ReceiptIndex == INDEX_NONE)
	{
		UE_LOG(LogTemp, Error, TEXT("[RecruitmentManager] Refund skipped: no pull receipt for these results (tier=%d results=%d)"),
			static_cast<int32>(PaidResults[0].UsedTier), PaidResults.Num());
		return ERecruitRefundOutcome::Failed;
	}
	// 아래에서 영수증 목록을 지울 수 있으므로 값으로 잡는다
	const FRecruitPullReceipt Receipt = GachaData.PendingPullReceipts[ReceiptIndex];
	const EGachaTier Tier = Receipt.Tier;

	OutPlan = BuildRefundPlan(Receipt, PaidResults, HiredByRoll, GetDiamondCost(Tier), MileagePerPaidUnit(Tier));
	if (!OutPlan.bValid)
	{
		// 고용 표시가 결과와 맞지 않는다 ― 영수증은 남겨 다음 실행의 정산이 저장된 명단으로 다시 판정하게 한다
		UE_LOG(LogTemp, Error, TEXT("[RecruitmentManager] Refund skipped: receipt does not match results (tier=%d route=%d receipt=%d results=%d hired=%d)"),
			static_cast<int32>(Tier), static_cast<int32>(Receipt.Route), Receipt.EmployeeIDs.Num(), PaidResults.Num(), HiredByRoll.Num());
		return ERecruitRefundOutcome::Failed;
	}
	if (OutPlan.RefundUnits == 0)
	{
		GachaData.PendingPullReceipts.RemoveAt(ReceiptIndex);
		if (bShouldSave)
		{
			SaveGameData();
		}
		return ERecruitRefundOutcome::None;
	}

	if (UCGDevSettings::IsServerEconomy())
	{
		if (Receipt.PaymentOpId.IsEmpty())
		{
			// 가리킬 결제가 없어 서버가 환급할 수 없다 ― 다시 시도해도 같으므로 영수증을 닫는다
			UE_LOG(LogTemp, Error, TEXT("[RecruitmentManager] Server refund impossible: no payment opId (tier=%d route=%d units=%d)"),
				static_cast<int32>(Tier), static_cast<int32>(OutPlan.Route), OutPlan.RefundUnits);
			GachaData.PendingPullReceipts.RemoveAt(ReceiptIndex);
			if (bShouldSave)
			{
				SaveGameData();
			}
			return ERecruitRefundOutcome::ServerUnavailable;
		}

		// 서버 지갑·인벤토리는 다음 상태 동기화가 덮으므로 기기에서 더하지 않는다 ― 결제에 묶인 서버 환급을 요청한다
		UCloudEconomySubsystem* Cloud = GetCloudEconomy();
		const FRecruitRefundPlan Plan = OutPlan;
		const FString PaymentOpId = Receipt.PaymentOpId;
		const FGachaPityData PityAfterPayment = Receipt.PityAfter;
		const bool bQueued = Cloud && Cloud->RequestRecruitRefund(PaymentOpId,
			OutPlan.RefundUnits, UCloudEconomySubsystem::FOnCloudOp::CreateWeakLambda(this,
				[this, Plan, PaymentOpId, PityAfterPayment](const FCloudOpResult& OpResult)
				{
					HandleServerRefundResult(Plan, PaymentOpId, PityAfterPayment, OpResult);
				}));
		if (!bQueued)
		{
			// 계정이 아직 없다 등 ― 영수증을 남기고 경제가 열리면 같은 고용 표시로 다시 요청한다
			DeferredServerRefunds.Add(PaymentOpId, HiredByRoll);
			UE_LOG(LogTemp, Error,
				TEXT("[RecruitmentManager] Server refund deferred: tier=%d route=%d units=%d payment=%s cloud=%d"),
				static_cast<int32>(Tier), static_cast<int32>(OutPlan.Route), OutPlan.RefundUnits,
				*PaymentOpId.Left(8), Cloud ? 1 : 0);
			return ERecruitRefundOutcome::ServerUnavailable;
		}
		DeferredServerRefunds.Remove(PaymentOpId);
		// 천장 되돌림과 영수증 닫기는 서버가 확정한 뒤(HandleServerRefundResult) ― 그 전에 꺼지면 다음 실행이 다시 요청한다
		UE_LOG(LogTemp, Log, TEXT("[RecruitmentManager] Server refund requested: tier=%d route=%d units=%d payment=%s"),
			static_cast<int32>(Tier), static_cast<int32>(OutPlan.Route), OutPlan.RefundUnits, *PaymentOpId.Left(8));
		return ERecruitRefundOutcome::Refunded;
	}

	if (!Receipt.PaymentOpId.IsEmpty())
	{
		// 서버 경제에서 결제한 영수증 ― 기기 재화로 돌려주면 서버 결제와 이중이 된다
		UE_LOG(LogTemp, Error, TEXT("[RecruitmentManager] Refund skipped: server payment receipt in device economy (tier=%d units=%d)"),
			static_cast<int32>(Tier), OutPlan.RefundUnits);
		GachaData.PendingPullReceipts.RemoveAt(ReceiptIndex);
		if (bShouldSave)
		{
			SaveGameData();
		}
		return ERecruitRefundOutcome::Failed;
	}

	UGameInstance* GI = GetGameInstance();
	UItemInventoryManager* ItemMgr = GI ? GI->GetSubsystem<UItemInventoryManager>() : nullptr;
	UResourceItemManager* ResourceMgr = GI ? GI->GetSubsystem<UResourceItemManager>() : nullptr;
	if ((OutPlan.TicketCount > 0 && !ItemMgr) || (OutPlan.DiamondAmount > 0 && !ResourceMgr))
	{
		UE_LOG(LogTemp, Error, TEXT("[RecruitmentManager] Refund skipped: inventory or resource manager is unavailable"));
		return ERecruitRefundOutcome::Failed;
	}
	// 지급과 같은 저장에 닫힘을 싣는다 ― 둘이 갈라지면 다음 실행이 같은 결제를 또 환급한다
	GachaData.PendingPullReceipts.RemoveAt(ReceiptIndex);

	if (OutPlan.TicketCount > 0)
	{
		ItemMgr->AddItem(OutPlan.TicketType, OutPlan.TicketCount, /*bShouldSave=*/false);
	}
	if (OutPlan.DiamondAmount > 0)
	{
		ResourceMgr->StoreResource(EResourceType::Diamond, OutPlan.DiamondAmount, /*bShouldSave=*/false);
	}
	if (OutPlan.MileageRevoked > 0)
	{
		// 그사이 마일리지를 썼으면 남은 만큼만 회수한다(음수 잔액 금지)
		const int32 Revoked = FMath::Min(OutPlan.MileageRevoked, GachaData.Mileage.CurrentPoints);
		GachaData.Mileage.CurrentPoints -= Revoked;
		OutPlan.MileageRevoked = Revoked;
		OnMileageChanged.Broadcast(GachaData.Mileage.CurrentPoints);
	}
	if (OutPlan.bRestorePity)
	{
		OutPlan.bRestorePity = RestorePityForRefund(Tier, Receipt.PityAfter, OutPlan.PityAfterRefund);
	}

	if (bShouldSave)
	{
		SaveGameData();
	}

	UE_LOG(LogTemp, Log, TEXT("[RecruitmentManager] Refunded unhired pulls: tier=%d route=%d units=%d tickets=%d diamond=%d mileageRevoked=%d"),
		static_cast<int32>(Tier), static_cast<int32>(OutPlan.Route), OutPlan.RefundUnits, OutPlan.TicketCount,
		OutPlan.DiamondAmount, OutPlan.MileageRevoked);
	return ERecruitRefundOutcome::Refunded;
}

bool URecruitmentManagerSubsystem::RestorePityForRefund(EGachaTier Tier, const FGachaPityData& PityAfterPayment,
	const FGachaPityData& PityAfterRefund)
{
	// 이 뽑기 뒤에 다른 뽑기가 천장을 움직였으면 되감지 않는다 ― 남의 진행도를 지운다
	const FGachaPityData CurrentPity = GetPityData(Tier);
	if (CurrentPity.PullsSinceLastGuaranteed != PityAfterPayment.PullsSinceLastGuaranteed
		|| CurrentPity.TotalPulls != PityAfterPayment.TotalPulls)
	{
		UE_LOG(LogTemp, Warning, TEXT("[RecruitmentManager] Refund kept pity: tier %d moved after the refunded pull"),
			static_cast<int32>(Tier));
		return false;
	}
	SetPityData(Tier, PityAfterRefund);
	return true;
}

void URecruitmentManagerSubsystem::HandleServerRefundResult(const FRecruitRefundPlan& Plan, const FString& PaymentOpId,
	const FGachaPityData& PityAfterPayment, const FCloudOpResult& OpResult)
{
	// 확정 응답(성공·거절)만 여기 온다 ― 같은 결제를 다시 요청할 일이 없으므로 영수증을 닫는다
	DeferredServerRefunds.Remove(PaymentOpId);
	const int32 ClosedReceipts = GachaData.PendingPullReceipts.RemoveAll([&PaymentOpId](const FRecruitPullReceipt& Receipt)
	{
		return Receipt.PaymentOpId == PaymentOpId;
	});

	// ALREADY_CLAIMED = 이 결제는 이미 환급됐다(앞선 요청의 응답 유실) ― 환급된 것으로 다룬다
	const bool bRefunded = OpResult.bOk || UCloudEconomySubsystem::IsClaimBenign(OpResult.Code);
	if (!bRefunded)
	{
		UE_LOG(LogTemp, Error, TEXT("[RecruitmentManager] Server refund rejected: tier=%d units=%d code=%s http=%d msg=%s"),
			static_cast<int32>(Plan.Tier), Plan.RefundUnits, *OpResult.Code.ToString(), OpResult.HttpStatus, *OpResult.Message);
		if (ClosedReceipts > 0)
		{
			SaveGameData();
		}
		return;
	}

	// 재화·마일리지는 응답 state 가 이미 반영했다 ― 기록만 남긴다
	int32 RefundedDiamond = 0;
	int32 MileageRevoked = 0;
	if (OpResult.Result.IsValid())
	{
		OpResult.Result->TryGetNumberField(TEXT("refundedDiamond"), RefundedDiamond);
		OpResult.Result->TryGetNumberField(TEXT("mileageRevoked"), MileageRevoked);
	}
	UE_LOG(LogTemp, Log, TEXT("[RecruitmentManager] Server refund confirmed: tier=%d units=%d diamond=%d mileageRevoked=%d replayed=%d code=%s"),
		static_cast<int32>(Plan.Tier), Plan.RefundUnits, RefundedDiamond, MileageRevoked, OpResult.bReplayed ? 1 : 0,
		*OpResult.Code.ToString());

	const bool bPityRestored = Plan.bRestorePity && RestorePityForRefund(Plan.Tier, PityAfterPayment, Plan.PityAfterRefund);
	if (bPityRestored || ClosedReceipts > 0)
	{
		SaveGameData();
	}
}

// ========================================================================
// 결제 영수증 영속화
// ========================================================================

int32 URecruitmentManagerSubsystem::FindPendingReceiptIndex(const TArray<FGachaResultData>& PaidResults) const
{
	return GachaData.PendingPullReceipts.IndexOfByPredicate([&PaidResults](const FRecruitPullReceipt& Receipt)
	{
		if (Receipt.EmployeeIDs.Num() != PaidResults.Num())
		{
			return false;
		}
		for (int32 RollIndex = 0; RollIndex < PaidResults.Num(); ++RollIndex)
		{
			if (Receipt.EmployeeIDs[RollIndex] != PaidResults[RollIndex].ResultEmployee.EmployeeID)
			{
				return false;
			}
		}
		return true;
	});
}

void URecruitmentManagerSubsystem::CloseCommittedPull(const TArray<FGachaResultData>& PaidResults)
{
	const int32 ReceiptIndex = FindPendingReceiptIndex(PaidResults);
	if (ReceiptIndex == INDEX_NONE)
	{
		return;
	}
	GachaData.PendingPullReceipts.RemoveAt(ReceiptIndex);
	if (USaveLoadManager* SaveMgr = GetGameInstance() ? GetGameInstance()->GetSubsystem<USaveLoadManager>() : nullptr)
	{
		SaveMgr->RequestDeferredSave();
	}
}

void URecruitmentManagerSubsystem::HandleGameDataLoaded()
{
	// 맵 전환 로드는 세션 메모리가 권위다 ― 앱이 고용 확정 전에 꺼져 남은 영수증은 프로세스의 첫 로드에서만 정산한다
	if (bRestoredReceiptsChecked)
	{
		return;
	}
	bRestoredReceiptsChecked = true;
	if (GachaData.PendingPullReceipts.IsEmpty())
	{
		return;
	}
	// 로드 방송 중에는 저장이 막힌다 ― 지급과 저장은 방송이 끝난 다음 틱에
	if (UGameInstance* GI = GetGameInstance())
	{
		GI->GetTimerManager().SetTimerForNextTick(
			FTimerDelegate::CreateUObject(this, &URecruitmentManagerSubsystem::SettleRestoredReceipts));
	}
}

void URecruitmentManagerSubsystem::SettleRestoredReceipts()
{
	if (GachaData.PendingPullReceipts.IsEmpty())
	{
		return;
	}
	UGameInstance* GI = GetGameInstance();
	USaveLoadManager* SaveMgr = GI ? GI->GetSubsystem<USaveLoadManager>() : nullptr;
	USaveGame_GameData* SaveData = SaveMgr ? SaveMgr->GetCurrentSaveData() : nullptr;
	if (!SaveData)
	{
		UE_LOG(LogTemp, Warning, TEXT("[RecruitmentManager] Restored pull receipts kept: save data is unavailable (%d)"),
			GachaData.PendingPullReceipts.Num());
		return;
	}

	// 직원 ID 는 계정 전체에서 유일하다 ― 저장된 어느 건물 명단에든 있으면 고용된 뽑기다
	TSet<int32> SavedEmployeeIDs;
	for (const auto& OfficePair : SaveData->GameData.OfficeDataMap)
	{
		for (const FEmployeeInstance& Employee : OfficePair.Value.EmployeeList)
		{
			SavedEmployeeIDs.Add(Employee.EmployeeID);
		}
	}

	// 정산이 영수증 목록을 지우므로 사본을 돈다
	const TArray<FRecruitPullReceipt> Restored = GachaData.PendingPullReceipts;
	for (const FRecruitPullReceipt& Receipt : Restored)
	{
		const TArray<FGachaResultData> PaidResults = MakePaidResultsFromReceipt(Receipt);
		TArray<bool> HiredByRoll;
		HiredByRoll.Reserve(Receipt.EmployeeIDs.Num());
		for (const int32 EmployeeID : Receipt.EmployeeIDs)
		{
			HiredByRoll.Add(SavedEmployeeIDs.Contains(EmployeeID));
		}
		FRecruitRefundPlan Plan;
		const ERecruitRefundOutcome Outcome = RefundUnhiredPulls(PaidResults, HiredByRoll, Plan, /*bShouldSave=*/false);
		UE_LOG(LogTemp, Warning, TEXT("[RecruitmentManager] Restored pull receipt settled: tier=%d route=%d rolls=%d units=%d outcome=%d"),
			static_cast<int32>(Receipt.Tier), static_cast<int32>(Receipt.Route), Receipt.EmployeeIDs.Num(), Plan.RefundUnits,
			static_cast<int32>(Outcome));
	}
	SaveGameData();
}

void URecruitmentManagerSubsystem::HandleEconomyReady(bool bReady)
{
	if (!bReady || DeferredServerRefunds.IsEmpty())
	{
		return;
	}
	// 재요청이 표를 고치므로 사본을 돈다
	const TMap<FString, TArray<bool>> Deferred = DeferredServerRefunds;
	for (const TPair<FString, TArray<bool>>& Entry : Deferred)
	{
		const FRecruitPullReceipt* Receipt = GachaData.PendingPullReceipts.FindByPredicate(
			[&Entry](const FRecruitPullReceipt& Candidate) { return Candidate.PaymentOpId == Entry.Key; });
		if (!Receipt)
		{
			DeferredServerRefunds.Remove(Entry.Key);
			continue;
		}
		const TArray<FGachaResultData> PaidResults = MakePaidResultsFromReceipt(*Receipt);
		FRecruitRefundPlan Plan;
		RefundUnhiredPulls(PaidResults, Entry.Value, Plan, /*bShouldSave=*/false);
	}
}

// ========================================================================
// 천장(Pity) / 마일리지
// ========================================================================

int32 URecruitmentManagerSubsystem::GetPityCount(EGachaTier Tier) const
{
	switch (Tier)
	{
	case EGachaTier::Advanced:
		return GachaData.AdvancedPity.PullsSinceLastGuaranteed;
	case EGachaTier::Premium:
		return GachaData.PremiumPity.PullsSinceLastGuaranteed;
	default:
		return 0;
	}
}

FGachaPityData URecruitmentManagerSubsystem::GetPityData(EGachaTier Tier) const
{
	switch (Tier)
	{
	case EGachaTier::Advanced:
		return GachaData.AdvancedPity;
	case EGachaTier::Premium:
		return GachaData.PremiumPity;
	default:
		return FGachaPityData();
	}
}

void URecruitmentManagerSubsystem::SetPityData(EGachaTier Tier, const FGachaPityData& InPity)
{
	if (Tier == EGachaTier::Advanced)
	{
		GachaData.AdvancedPity = InPity;
	}
	else if (Tier == EGachaTier::Premium)
	{
		GachaData.PremiumPity = InPity;
	}
}

int32 URecruitmentManagerSubsystem::GetMileagePoints() const
{
	return GachaData.Mileage.CurrentPoints;
}

bool URecruitmentManagerSubsystem::SpendMileage(int32 Points, bool bShouldSave)
{
	if (Points <= 0 || GachaData.Mileage.CurrentPoints < Points)
	{
		UE_LOG(LogTemp, Warning, TEXT("[RecruitmentManager] SpendMileage failed - Not enough points (%d/%d)"),
			GachaData.Mileage.CurrentPoints, Points);
		return false;
	}

	GachaData.Mileage.CurrentPoints -= Points;
	OnMileageChanged.Broadcast(GachaData.Mileage.CurrentPoints);

	if (bShouldSave)
	{
		SaveGameData();
	}
	return true;
}

// ========================================================================
// HR 파워
// ========================================================================

int32 URecruitmentManagerSubsystem::GetHRPower(int32 BuildingIndex) const
{
	return GetHRPowerBreakdown(BuildingIndex).GetTotalPower();
}

FRecruitmentHRPowerBreakdown URecruitmentManagerSubsystem::GetHRPowerBreakdown(int32 BuildingIndex) const
{
	FRecruitmentHRPowerBreakdown Breakdown;
	UEmployeeManager* EmpManager = GetEmployeeManager();
	if (!EmpManager)
	{
		return Breakdown;
	}

	const TArray<FEmployeeInstance> Employees = EmpManager->GetEmployeesInBuilding(BuildingIndex);

	for (const FEmployeeInstance& Employee : Employees)
	{
		if (Employee.Department == EEmployeeDepartment::HR)
		{
			Breakdown.EmployeePower += Employee.EnhancementLevel;
		}
	}

	// HR 특성 — 개수 가산(FlatCount). 배율이 아니므로 GetTraitFactor 를 쓰지 않는다.
	if (UBuildingTraitManagerSubsystem* HRTraitMgr = GetGameInstance() ? GetGameInstance()->GetSubsystem<UBuildingTraitManagerSubsystem>() : nullptr)
	{
		Breakdown.TraitPower = FMath::RoundToInt(HRTraitMgr->GetAggregatedTraitPercent(BuildingIndex, EBuildingTraitTarget::HRPower));
	}

	return Breakdown;
}

// ========================================================================
// 확률 테이블 & 등급 롤
// ========================================================================

namespace RecruitmentOddsBuild
{
	const ELootBoxRarity RarityOrder[] = {
		ELootBoxRarity::Common, ELootBoxRarity::Unusual, ELootBoxRarity::Rare, ELootBoxRarity::Epic, ELootBoxRarity::Legendary
	};

	void AppendNonZeroChance(TArray<FGachaRarityChance>& Table, ELootBoxRarity Rarity, float Percent)
	{
		if (Percent > 0.f)
		{
			FGachaRarityChance Chance;
			Chance.Rarity = Rarity;
			Chance.Percent = Percent;
			Table.Add(Chance);
		}
	}
}

const FGachaPityRuleRow* URecruitmentManagerSubsystem::GetPityRule(EGachaTier Tier) const
{
	if (Tier != EGachaTier::Advanced && Tier != EGachaTier::Premium)
	{
		return nullptr;
	}
	UTableManagerSubsystem* TableMgr = GetTableManager();
	if (!TableMgr)
	{
		UE_LOG(LogTemp, Warning, TEXT("[RecruitmentManager] TableManager 없음 ― 채용 천장 규칙을 읽지 못했습니다"));
		return nullptr;
	}
	return TableMgr->FindGachaPityRule(Tier == EGachaTier::Advanced
		? GachaOddsRows::PityRecruitAdvanced : GachaOddsRows::PityRecruitPremium);
}

TArray<FGachaRarityChance> URecruitmentManagerSubsystem::GetProbabilityTableForUI(EGachaTier Tier, int32 HRPower) const
{
	TArray<FGachaRarityChance> Table;
	UTableManagerSubsystem* TableMgr = GetTableManager();
	if (!TableMgr)
	{
		UE_LOG(LogTemp, Warning, TEXT("[RecruitmentManager] TableManager 없음 ― 채용 확률표가 비어 있습니다"));
		return Table;
	}

	if (Tier == EGachaTier::Normal)
	{
		// 인접 HR 앵커 사이를 보간해 건물의 HR 특성 +1도 일반 채용 확률에 반영한다.
		const TArray<const FGachaRarityOddsRow*> Anchors = TableMgr->GetRecruitNormalAnchors();
		if (Anchors.Num() == 0)
		{
			return Table;
		}
		const int32 ClampedPower = FMath::Clamp(HRPower, Anchors[0]->HRAnchor, Anchors.Last()->HRAnchor);
		int32 UpperIndex = FMath::Min(1, Anchors.Num() - 1);
		while (UpperIndex < Anchors.Num() - 1 && ClampedPower > Anchors[UpperIndex]->HRAnchor)
		{
			++UpperIndex;
		}
		const FGachaRarityOddsRow& UpperAnchor = *Anchors[UpperIndex];
		const FGachaRarityOddsRow& LowerAnchor = *Anchors[FMath::Max(0, UpperIndex - 1)];
		const int32 AnchorSpan = UpperAnchor.HRAnchor - LowerAnchor.HRAnchor;
		const float Alpha = AnchorSpan > 0
			? static_cast<float>(ClampedPower - LowerAnchor.HRAnchor) / static_cast<float>(AnchorSpan) : 0.f;
		for (const ELootBoxRarity Rarity : RecruitmentOddsBuild::RarityOrder)
		{
			RecruitmentOddsBuild::AppendNonZeroChance(Table, Rarity, FMath::Lerp(LowerAnchor.GetPercent(Rarity), UpperAnchor.GetPercent(Rarity), Alpha));
		}
		return Table;
	}

	const FGachaRarityOddsRow* Row = TableMgr->FindGachaRarityOdds(Tier == EGachaTier::Advanced
		? GachaOddsRows::RecruitAdvanced : GachaOddsRows::RecruitPremium);
	if (Row)
	{
		for (const ELootBoxRarity Rarity : RecruitmentOddsBuild::RarityOrder)
		{
			RecruitmentOddsBuild::AppendNonZeroChance(Table, Rarity, Row->GetPercent(Rarity));
		}
	}
	return Table;
}

TArray<FGachaRarityChance> URecruitmentManagerSubsystem::GetNextPullProbabilityTableForUI(EGachaTier Tier, int32 HRPower) const
{
	return BuildNextPullTable(Tier, HRPower, GetPityCount(Tier) + 1);
}

TArray<FGachaRarityChance> URecruitmentManagerSubsystem::BuildNextPullTable(EGachaTier Tier, int32 HRPower, int32 PullNumber) const
{
	TArray<FGachaRarityChance> Table = GetProbabilityTableForUI(Tier, HRPower);
	const FGachaPityRuleRow* PityRule = GetPityRule(Tier);
	if (!PityRule || Table.Num() == 0)
	{
		return Table;
	}

	if (PityRule->HardPity > 0 && PullNumber >= PityRule->HardPity)
	{
		Table.Reset();
		RecruitmentOddsBuild::AppendNonZeroChance(Table, ELootBoxRarity::Legendary, 100.f);
		return Table;
	}

	if (PityRule->SoftPityStart <= 0 || PullNumber < PityRule->SoftPityStart)
	{
		return Table;
	}

	// SoftPityStart 회차가 첫 보정(+1회분)을 받는다. 안내 문구 「회당 레전드 +N%p」 그대로 ― 일반 → 고급 → 레어 → 에픽 순으로 깎은 만큼만 레전드에 더한다
	GachaOddsMath::ShiftPercentToRarity(Table, ELootBoxRarity::Legendary,
		static_cast<float>(PullNumber - PityRule->SoftPityStart + 1) * PityRule->SoftPityBonusPerPull);
	return Table;
}

ELootBoxRarity URecruitmentManagerSubsystem::RollPotentialRarity(EGachaTier Tier, int32 HRPower)
{
	const TArray<FGachaRarityChance> Table = BuildNextPullTable(Tier, HRPower, GetPityCount(Tier) + 1);

	float Total = 0.f;
	for (const FGachaRarityChance& Chance : Table)
	{
		Total += Chance.Percent;
	}
	if (Table.Num() == 0 || Total <= 0.f)
	{
		UE_LOG(LogTemp, Warning, TEXT("[RecruitmentManager] 채용 확률표가 비어 일반 등급으로 처리합니다 - Tier=%d (DT_GachaRarityOdds 확인)"),
			static_cast<int32>(Tier));
		return ELootBoxRarity::Common;
	}

	const float Roll = FMath::FRand() * Total;
	float Accumulated = 0.f;
	for (const FGachaRarityChance& Chance : Table)
	{
		Accumulated += Chance.Percent;
		if (Roll < Accumulated)
		{
			return Chance.Rarity;
		}
	}
	// FRand 는 1.0 을 낼 수 있다 ― 그 값은 마지막 칸 몫이다
	return Table.Last().Rarity;
}

void URecruitmentManagerSubsystem::SeedForcedPrimaryDisciplines(const TArray<EProductionDiscipline>& InDisciplines)
{
	ForcedPrimaryQueue = InDisciplines;
}

FEmployeeInstance URecruitmentManagerSubsystem::GenerateGachaEmployee(ELootBoxRarity PotentialRarity, int32 BuildingIndex,
	EProductionDiscipline PrimaryDiscipline)
{
	FEmployeeInstance NewEmployee;

	UEmployeeManager* EmpManager = GetEmployeeManager();
	const int32 DisciplineCount = EmpManager
		? GetDisciplineCountForCompany(EmpManager->GetCompanyTypeForBuilding(BuildingIndex))
		: static_cast<int32>(EProductionDiscipline::Count);

	// 고유 ID 생성
	NewEmployee.EmployeeID = EmpManager ? EmpManager->AllocateNextInstanceID() : FMath::RandRange(10000, 99999);

	// 생산 직능 프로필 롤 — 산업별 3/6 활성 분야 안에서 선택한다.
	EProductionDiscipline PrimaryDisc = PrimaryDiscipline;
	if (PrimaryDisc == EProductionDiscipline::Count && ForcedPrimaryQueue.Num() > 0)
	{
		PrimaryDisc = ForcedPrimaryQueue[0];
		ForcedPrimaryQueue.RemoveAt(0);
	}
	else if (PrimaryDisc == EProductionDiscipline::Count)
	{
		PrimaryDisc = static_cast<EProductionDiscipline>(
			FMath::RandRange(0, DisciplineCount - 1));
	}
	else if (static_cast<int32>(PrimaryDisc) >= DisciplineCount)
	{
		PrimaryDisc = static_cast<EProductionDiscipline>(static_cast<int32>(PrimaryDisc) % DisciplineCount);
	}
	NewEmployee.DisciplinePoints = MakeDisciplineProfile(PrimaryDisc, PotentialRarity, DisciplineCount);
	SyncDerivedDepartment(NewEmployee);

	// 성별 랜덤
	NewEmployee.Gender = FMath::RandBool() ? EEmployeeGender::Male : EEmployeeGender::Female;

	// +0 인턴 (가챠 직원은 항상 +0에서 시작)
	NewEmployee.EnhancementLevel = 0;
	NewEmployee.Level = 1;

	// 고용일 설정
	NewEmployee.HiredDate = FDateTime::Now();

	// 잠재능력 설정 (CurrentRarity = 현재 등급, MaxAchievedRarity = 최고 달성 등급)
	NewEmployee.PotentialAbility.CurrentRarity = PotentialRarity;
	NewEmployee.PotentialAbility.MaxAchievedRarity = PotentialRarity;

	// 입사 시점 레어도 고정 (이름 핸들 tier 의 영구 앵커 — 큐브로 변하는 PotentialAbility 와 분리)
	NewEmployee.SpawnRarity = PotentialRarity;

	// 시작 큐브 줄 — 가챠 등급 그대로 생성 (리롤 티어 굴림 없이, 등급=가챠 로망의 실체)
	{
		const int32 Slots = UEmployeePotentialHelper::GetPotentialSlotsForRank(
			UEmployeeTypeHelper::GetRankFromEnhancementLevel(NewEmployee.EnhancementLevel));
		NewEmployee.PotentialAbility.Options.Empty();
		for (int32 i = 0; i < Slots; ++i)
		{
			NewEmployee.PotentialAbility.Options.Add(
				UEmployeePotentialHelper::GenerateRandomPotentialOption(PotentialRarity));
		}
	}

	// 이름 생성
	if (EmpManager)
	{
		NewEmployee.EmployeeName = EmpManager->GenerateRandomName(NewEmployee.SpawnRarity);
	}
	else
	{
		NewEmployee.EmployeeName = FString::Printf(TEXT("Employee_%d"), NewEmployee.EmployeeID);
	}

	// 초기 스탯 — 총량 30 랜덤 분배(최소 3). 등급은 관여하지 않는다(뾰족함은 직능 총량 전담).
	NewEmployee.Stats = FEmployeeStats();
	ApplyStatProfile(NewEmployee.Stats, MakeStatProfile());

	UE_LOG(LogTemp, Log, TEXT("[RecruitmentManager] Generated gacha employee - ID=%d, Name=%s, Dept=%d, Potential=%d"),
		NewEmployee.EmployeeID, *NewEmployee.EmployeeName,
		static_cast<int32>(NewEmployee.Department), static_cast<int32>(PotentialRarity));

	return NewEmployee;
}

// ========================================================================
// 오피스 채용 데이터 초기화
// ========================================================================

void URecruitmentManagerSubsystem::InitializeOfficeRecruitment(int32 BuildingIndex)
{
	if (OfficeRecruitmentMap.Contains(BuildingIndex))
	{
		UE_LOG(LogTemp, Warning, TEXT("[RecruitmentManager] Office already initialized: %d"), BuildingIndex);
		return;
	}

	FOfficeRecruitmentData NewData(BuildingIndex);
	OfficeRecruitmentMap.Add(BuildingIndex, NewData);

	UE_LOG(LogTemp, Log, TEXT("[RecruitmentManager] Initialized office recruitment: %d"), BuildingIndex);
	SaveGameData();
}

void URecruitmentManagerSubsystem::RemoveOfficeRecruitment(int32 BuildingIndex)
{
	if (OfficeRecruitmentMap.Remove(BuildingIndex) > 0)
	{
		UE_LOG(LogTemp, Log, TEXT("[RecruitmentManager] Removed office recruitment: %d"), BuildingIndex);
		SaveGameData();
	}
}

FOfficeRecruitmentData* URecruitmentManagerSubsystem::GetOrCreateOfficeData(int32 BuildingIndex)
{
	if (FOfficeRecruitmentData* ExistingData = OfficeRecruitmentMap.Find(BuildingIndex))
	{
		return ExistingData;
	}

	UE_LOG(LogTemp, Warning, TEXT("[RecruitmentManager] GetOrCreateOfficeData - Creating NEW data for Index %d"), BuildingIndex);

	FOfficeRecruitmentData NewData(BuildingIndex);
	OfficeRecruitmentMap.Add(BuildingIndex, NewData);

	return OfficeRecruitmentMap.Find(BuildingIndex);
}
