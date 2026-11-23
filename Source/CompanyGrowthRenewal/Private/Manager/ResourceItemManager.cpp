// ResourceItemManager.cpp

#include "Manager/ResourceItemManager.h"
#include "Utils/CGTimerUtils.h"
#include "Manager/TableManagerSubsystem.h"
#include "Manager/SaveLoadManager.h"
#include "Manager/ItemInventoryManager.h"
#include "Table/TestResourceScenarioTable.h"
#include "Engine/DataTable.h"
#include "Core/CGGameInstance.h"
#include "Data/AmbientAircraftBonusRules.h"
#include "Manager/GameClockSubsystem.h"
#include "Manager/ProjectOperationManager.h"
#include "Manager/QuestSubsystem.h"
#include "Manager/RankingManagerSubsystem.h"
#include "Data/GameSaveData.h"

void UResourceItemManager::Initialize(FSubsystemCollectionBase& Collection)
{
    Super::Initialize(Collection);

    // TableManagerSubsystem이 먼저 초기화되도록 의존성 선언
    Collection.InitializeDependency<UTableManagerSubsystem>();
    // SaveLoadManager 도 먼저 init 돼야 OnGameDataLoaded 구독 안전 (Dev 빌드 자동 시나리오 필수)
    Collection.InitializeDependency<USaveLoadManager>();

    // TableManager에서 각 리소스의 초기값 읽어오기
    UTableManagerSubsystem* TableMgr = GetGameInstance()->GetSubsystem<UTableManagerSubsystem>();
    if (TableMgr)
    {
        // Brick, Money, Diamond 초기화
        for (int32 i = 1; i <= 3; ++i)
        {
            EResourceType Type = static_cast<EResourceType>(i);
            bool bSuccess = false;
            FResourceInfo Info = TableMgr->GetResourceInfo(Type, bSuccess);

            if (bSuccess)
            {
                ResourceBank.Add(Type, Info.InitialAmount);
                // UI 업데이트를 위해 OnResourceChanged 브로드캐스트
                OnResourceChanged.Broadcast(Type, Info.InitialAmount);
                UE_LOG(LogTemp, Log, TEXT("[ResourceItemManager] Initialized %d with amount: %lld"),
                    (int32)Type, Info.InitialAmount);
            }
        }
    }

    // 30초마다 재화 변화를 확인해, 바뀐 게 있을 때만 저장한다
    if (UWorld* World = GetWorld())
    {
        World->GetTimerManager().SetTimer(
            PeriodicSaveTimerHandle,
            this,
            &UResourceItemManager::PeriodicSave,
            30.0f,  // 30초
            true    // 반복
        );
        UE_LOG(LogTemp, Log, TEXT("[ResourceItemManager] Periodic auto-save timer started (30s)"));
    }

#if !UE_BUILD_SHIPPING
    // SaveLoad 끝나면 Test 자원 시나리오(Default) 자동 적용
    if (USaveLoadManager* SaveMgr = GetGameInstance()->GetSubsystem<USaveLoadManager>())
    {
        SaveMgr->OnGameDataLoaded.AddUObject(this, &UResourceItemManager::HandleGameDataLoaded);
    }
#endif
}

void UResourceItemManager::HandleGameDataLoaded()
{
#if !UE_BUILD_SHIPPING
    // 일반 모드 기본 — 자동 시나리오 적용 안 함 (오프닝/미션이 실제 신규 게임 흐름으로 검증되도록).
    // 개발 중 재화가 필요하면 콘솔: GrantRes Rich (DT_TestResourceScenarios 행 이름).
    // TODO: 디버그 매니저 도입 시 dev 모드 플래그(전체 해금/재화/레벨 프리셋)로 이 훅을 재구성.
    UE_LOG(LogTemp, Log, TEXT("[ResourceItemManager] Normal mode - no auto resource scenario (console: GrantRes <name>)"));
#endif
}

void UResourceItemManager::Deinitialize()
{
    // 타이머 정리
    if (FTimerManager* Timers = CGTimer::GetLive(GetWorld()))
    {
        Timers->ClearTimer(PeriodicSaveTimerHandle);
    }

    // 종료 시 마지막 저장 + 델리게이트 정리
    if (USaveLoadManager* SaveMgr = GetGameInstance()->GetSubsystem<USaveLoadManager>())
    {
        SaveMgr->OnGameDataLoaded.RemoveAll(this);
        SaveMgr->SaveGameData();
        UE_LOG(LogTemp, Log, TEXT("[ResourceItemManager] Final save on Deinitialize"));
    }

    Super::Deinitialize();
}

int64 UResourceItemManager::GetResourceAmount(EResourceType Type) const
{
    if (const int64* Found = ResourceBank.Find(Type))
    {
        return *Found;
    }
    return 0;
}

bool UResourceItemManager::HasResource(EResourceType Type, int64 Amount) const
{
    return GetResourceAmount(Type) >= Amount;
}

bool UResourceItemManager::CanAffordCosts(const TArray<FConstructionCost>& Costs, EResourceType& OutMissingType) const
{
    // 같은 자원 타입이 여러 항목으로 쪼개져 있어도 합산해 판정 — 개별 비교 시 중복 타입이 통과해 underpay 되는 것 방지
    TMap<EResourceType, int64> Needed;
    for (const FConstructionCost& Cost : Costs)
    {
        Needed.FindOrAdd(Cost.ResourceType) += Cost.Cost;
    }
    for (const TPair<EResourceType, int64>& Pair : Needed)
    {
        if (!HasResource(Pair.Key, Pair.Value))
        {
            OutMissingType = Pair.Key;
            return false;
        }
    }
    OutMissingType = EResourceType::None;
    return true;
}

void UResourceItemManager::StoreResource(
    EResourceType Type,
    int64 Amount,
    bool bShouldSave,
    bool bShouldBroadcast)
{
    int64& Curr = ResourceBank.FindOrAdd(Type);
    Curr += Amount;
    // Verbose — 방치 수익이 초당 여러 번 부르므로 Warning 이면 실제 경고가 로그에서 묻힌다.
    UE_LOG(LogTemp, Verbose, TEXT("[ResourceItemManager] StoreResource: Type=%d, Added=%lld, NewTotal=%lld, Save=%d"),
        (int32)Type, Amount, Curr, bShouldSave);
    if (bShouldBroadcast)
    {
        OnResourceChanged.Broadcast(Type, Curr);
    }

    // 이벤트성 변경이면 즉시 저장 (자동 생산은 30초 타이머로 저장)
    if (bShouldSave)
    {
        if (USaveLoadManager* SaveMgr = GetGameInstance()->GetSubsystem<USaveLoadManager>())
        {
            SaveMgr->SaveGameData();
            UE_LOG(LogTemp, Log, TEXT("[ResourceItemManager] Immediate save after StoreResource"));
        }
    }
}

void UResourceItemManager::StoreRevenue(int64 Amount, bool bShouldSave)
{
    if (Amount <= 0)
    {
        return;
    }
    // 지급 방송의 리스너가 저장을 일으켜도 Money 와 매출이 같은 스냅샷에 실리도록 은행 반영 전에 기록한다
    RecordRevenue(Amount);
    StoreResource(EResourceType::Money, Amount, bShouldSave);
}

void UResourceItemManager::RecordRevenue(int64 Amount)
{
    if (Amount <= 0)
    {
        return;
    }
    USaveLoadManager* SaveMgr = GetGameInstance()->GetSubsystem<USaveLoadManager>();
    if (USaveGame_GameData* SaveData = SaveMgr ? SaveMgr->GetCurrentSaveData() : nullptr)
    {
        RecordRevenue(SaveData->GameData, Amount);
    }
}

void UResourceItemManager::RecordRevenue(FGameSaveData& Target, int64 Amount) const
{
    if (Amount <= 0)
    {
        return;
    }
    // 누적 매출(퀘스트·랭킹 프로필)과 주간매출은 같은 사업 매출 정의를 쓴다
    Target.TotalRevenueEarned += Amount;
    if (const URankingManagerSubsystem* Ranking = GetGameInstance()->GetSubsystem<URankingManagerSubsystem>())
    {
        Ranking->AccumulateWeeklyRevenue(Target, Amount);
    }
}

void UResourceItemManager::CollectFactoryBricks(int32 Amount)
{
    if (Amount <= 0) return;

    StoreResource(EResourceType::Brick, Amount, /*bShouldSave=*/false);
    if (UQuestSubsystem* QuestManager = GetGameInstance()->GetSubsystem<UQuestSubsystem>())
    {
        QuestManager->ReportCounter(EQuestCounter::BrickCollect, Amount);
    }
    if (USaveLoadManager* SaveManager = GetGameInstance()->GetSubsystem<USaveLoadManager>())
    {
        SaveManager->RequestDeferredSave();
    }
}

int64 UResourceItemManager::CollectAmbientAircraftBonus(FName SourceKey)
{
    UCGGameInstance* GameInstance = Cast<UCGGameInstance>(GetGameInstance());
    if (!GameInstance || GameInstance->IsVisitMode())
    {
        return 0;
    }
    UGameClockSubsystem* GameClock = GameInstance->GetSubsystem<UGameClockSubsystem>();
    USaveLoadManager* SaveManager = GameInstance->GetSubsystem<USaveLoadManager>();
    UProjectOperationManager* ProjectManager = GameInstance->GetSubsystem<UProjectOperationManager>();
    USaveGame_GameData* SaveData = SaveManager ? SaveManager->GetCurrentSaveData() : nullptr;
    if (!GameClock || !GameClock->IsServerTimeValid() || !ProjectManager || !SaveData)
    {
        return 0;
    }

    double ReferenceRate = 0.0;
    for (const FBuildingEntitySaveData& BuildingData : SaveData->GameData.Buildings)
    {
        const double BuildingRate = ProjectManager->GetVaultReferenceRatePerSecond(BuildingData.BuildingIndex);
        if (FMath::IsFinite(BuildingRate))
        {
            ReferenceRate = FMath::Max(ReferenceRate, BuildingRate);
        }
    }
    if (SaveData->GameData.Buildings.IsEmpty())
    {
        ReferenceRate = ProjectManager->CalculateBaseRevenueForProjectNumber(1);
    }

    const int64 Reward = FAmbientAircraftBonusRules::TryClaim(
        SaveData->GameData.AmbientAircraftBonusLastClaimUnix, SourceKey, GameClock->GetServerNowUnix(),
        ReferenceRate, GetResourceAmount(EResourceType::Money), SaveData->GameData.TotalRevenueEarned);
    if (Reward > 0)
    {
        // 도시 활력 보너스는 누적 매출에 반영한다(CITY_VITALITY 수령 규칙)
        StoreRevenue(Reward);
    }
    return Reward;
}

void UResourceItemManager::SpendResource(EResourceType Type, int64 Amount, bool bShouldSave)
{
    if (!HasResource(Type, Amount))
    {
        UE_LOG(LogTemp, Warning, TEXT("[ResourceItemManager] SpendResource failed: Not enough resources! Type=%d, Requested=%lld"),
            (int32)Type, Amount);
        return;
    }
    int64& Curr = ResourceBank.FindOrAdd(Type);
    Curr -= Amount;
    UE_LOG(LogTemp, Verbose, TEXT("[ResourceItemManager] SpendResource: Type=%d, Spent=%lld, NewTotal=%lld, Save=%d"),
        (int32)Type, Amount, Curr, bShouldSave);
    OnResourceChanged.Broadcast(Type, Curr);

    // 이벤트성 변경이면 즉시 저장 (자동 생산은 30초 타이머로 저장)
    if (bShouldSave)
    {
        if (USaveLoadManager* SaveMgr = GetGameInstance()->GetSubsystem<USaveLoadManager>())
        {
            SaveMgr->SaveGameData();
            UE_LOG(LogTemp, Log, TEXT("[ResourceItemManager] Immediate save after SpendResource"));
        }
    }
}

bool UResourceItemManager::ExtractResource(EResourceType Type, int64 Requested, int64& Withdrawn, bool bShouldSave)
{
    if (!HasResource(Type, Requested))
    {
        Withdrawn = 0;
        return false;
    }
    Withdrawn = Requested;
    SpendResource(Type, Requested, bShouldSave);  // bShouldSave 전달
    return true;
}

void UResourceItemManager::SetAllResources(
    const TMap<EResourceType, int64>& InResources,
    bool bShouldBroadcast)
{
    ResourceBank = InResources;

    if (bShouldBroadcast)
    {
        // 각 자원별로 UI 업데이트 이벤트 발생
        for (const auto& Pair : ResourceBank)
        {
            OnResourceChanged.Broadcast(Pair.Key, Pair.Value);
        }
    }
}

bool UResourceItemManager::GrantTestResources(FName ScenarioRowName)
{
	return ApplyTestResourceScenario(ScenarioRowName, /*bIncludeDiamond=*/true);
}

bool UResourceItemManager::GrantTestResourcesExceptDiamond(FName ScenarioRowName)
{
	return ApplyTestResourceScenario(ScenarioRowName, /*bIncludeDiamond=*/false);
}

bool UResourceItemManager::ApplyTestResourceScenario(FName ScenarioRowName, bool bIncludeDiamond)
{
	UTableManagerSubsystem* TableMgr = GetGameInstance() ? GetGameInstance()->GetSubsystem<UTableManagerSubsystem>() : nullptr;
	if (!TableMgr) return false;

	UDataTable* DT = TableMgr->GetTestResourceScenariosTable();
	if (!DT)
	{
		UE_LOG(LogTemp, Warning, TEXT("[ResourceItemManager] DT_TestResourceScenarios not loaded"));
		return false;
	}

	const FTestResourceScenarioRow* Row = DT->FindRow<FTestResourceScenarioRow>(ScenarioRowName, TEXT("GrantTestResources"));
	if (!Row)
	{
		UE_LOG(LogTemp, Warning, TEXT("[ResourceItemManager] Scenario not found: %s"), *ScenarioRowName.ToString());
		return false;
	}

	TMap<EResourceType, int64> NewBank;
	NewBank.Add(EResourceType::Money,      Row->Money);
	NewBank.Add(EResourceType::Brick,      Row->Brick);
	NewBank.Add(EResourceType::MarketCap,  Row->MarketCap);
	if (bIncludeDiamond)
	{
		NewBank.Add(EResourceType::Diamond, Row->Diamond);
	}
	else
	{
		// 서버 권위 재화다 ― 자동 적용이 매 실행 덮으면 마이그레이션 성공/실패를 판별할 수 없다(§7.6 R3)
		NewBank.Add(EResourceType::Diamond, GetResourceAmount(EResourceType::Diamond));
	}
	NewBank.Add(EResourceType::IronOre,    Row->IronOre);
	NewBank.Add(EResourceType::Aluminum,   Row->Aluminum);
	NewBank.Add(EResourceType::Copper,     Row->Copper);
	NewBank.Add(EResourceType::Oil,        Row->Oil);
	NewBank.Add(EResourceType::RareEarth,  Row->RareEarth);
	NewBank.Add(EResourceType::Gold,       Row->Gold);
	NewBank.Add(EResourceType::Silicon,    Row->Silicon);
	NewBank.Add(EResourceType::Lithium,    Row->Lithium);
	NewBank.Add(EResourceType::DiamondOre, Row->DiamondOre);

	SetAllResources(NewBank);

	// 뽑기권은 EItemType 이라 ItemInventoryManager 로 별도 일괄 set (재화 bank 와 분리된 저장소)
	if (UItemInventoryManager* ItemMgr = GetGameInstance()->GetSubsystem<UItemInventoryManager>())
	{
		TMap<EItemType, int32> NewItems = ItemMgr->GetAllItems();
		NewItems.Add(EItemType::RecruitTicketNormal,         Row->RecruitTicketNormal);
		NewItems.Add(EItemType::RecruitTicketAdvanced,       Row->RecruitTicketAdvanced);
		NewItems.Add(EItemType::RecruitTicketPremium,        Row->RecruitTicketPremium);
		NewItems.Add(EItemType::BuildingTraitTicketNormal,   Row->BuildingTraitTicketNormal);
		NewItems.Add(EItemType::BuildingTraitTicketAdvanced, Row->BuildingTraitTicketAdvanced);
		NewItems.Add(EItemType::SkinTicketNormal,            Row->SkinTicketNormal);
		NewItems.Add(EItemType::SkinTicketAdvanced,          Row->SkinTicketAdvanced);

		ItemMgr->SetAllItems(NewItems);
	}

	UE_LOG(LogTemp, Log, TEXT("[ResourceItemManager] GrantTestResources: scenario=%s applied (diamond=%s)"),
		*ScenarioRowName.ToString(), bIncludeDiamond ? TEXT("set") : TEXT("kept"));
	return true;
}

void UResourceItemManager::PeriodicSave()
{
    // 지난 자동 저장 뒤 재화가 그대로면 저장하지 않는다 — 재화 밖의 상태는 각 시스템이 바뀔 때 직접(또는 지연) 저장한다.
    // 저장 없이 쌓이는 변화는 운영 수익·벽돌 적립처럼 재화로만 드러나므로 재화 비교로 충분하다.
    if (bHasPeriodicSaveBaseline && ResourceBank.OrderIndependentCompareEqual(LastPeriodicSaveBank))
    {
        return;
    }
    if (USaveLoadManager* SaveMgr = GetGameInstance()->GetSubsystem<USaveLoadManager>())
    {
        // 실패하면 기준을 갱신하지 않아 다음 주기에 다시 시도한다
        if (SaveMgr->SaveGameData())
        {
            LastPeriodicSaveBank = ResourceBank;
            bHasPeriodicSaveBaseline = true;
            UE_LOG(LogTemp, Log, TEXT("[ResourceItemManager] Periodic auto-save executed (resources changed)"));
        }
    }
}
