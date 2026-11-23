// Fill out your copyright notice in the Description page of Project Settings.


#include "Manager/SaveLoadManager.h"
#include "Manager/ManufacturingDevelopmentManager.h"
#include "Kismet/GameplayStatics.h"
#include "Manager/EmployeeManager.h"
#include "Manager/TableManagerSubsystem.h"
#include "Table/CompanyInfoTable.h"
#include "Manager/RecruitmentManagerSubsystem.h"
#include "Manager/BuildingTraitManagerSubsystem.h"
#include "Enum/BuildingTraitTarget.h"
#include "Manager/BuildingSkinManagerSubsystem.h"
#include "Manager/ItemInventoryManager.h"
#include "Manager/ShopManagerSubsystem.h"
#include "Manager/QuestSubsystem.h"
#include "Manager/AttendanceSubsystem.h"
#include "Manager/SideContentSubsystem.h"
#include "Manager/MailboxSubsystem.h"
#include "Manager/LiveOpsSubsystem.h"
#include "Manager/EmployeeEquipmentManagerSubsystem.h"
#include "Utils/EmployeeEquipmentTransactionRules.h"
#include "Manager/OfficeStageProgressManager.h"
#include "Manager/ProjectOperationManager.h"
#include "Manager/ProductionOrderManager.h"
#include "Manager/RankingManagerSubsystem.h"
#include "Manager/WorldMapManager.h"
#include "Manager/MineManager.h"
#include "Manager/WorldFactoryManager.h"
#include "Manager/CountryMarketManager.h"
#include "Manager/TradeOrderManager.h"
#include "Manager/GameClockSubsystem.h"
#include "Manager/PlayerSessionSubsystem.h"
#include "Manager/UIManagerSubsystem.h"
#include "Manager/MissionManagerSubsystem.h"
#include "Manager/GoalBoardSubsystem.h"
#include "Manager/PanelIntroSubsystem.h"
#include "Manager/SettingsManagerSubsystem.h"
#include "Manager/SoundManagerSubsystem.h"
#include "Manager/LaunchLootManagerSubsystem.h"
#include "Global/GlobalUtilFunctions.h"
#include "Global/CGDevSettings.h"
#include "HAL/FileManager.h"
#include "Misc/Paths.h"
#include "Manager/SpawnManager.h"
#include "Entity/Factory/BrickFactory.h"
#include "Entity/Building/BuildingBaseActor.h"
#include "Office/OfficeInterior.h"
#include "Office/OfficeManager.h"
#include "Core/CGGameInstance.h"
#include "Data/BuildingEnhancementData.h"
#include "Data/HQLevelUpReward.h"
#include "Data/CloudEconomyData.h"
#include "Data/RewardGrant.h"
#include "EngineUtils.h"
#include "Misc/CommandLine.h"
#include "Utils/CF1CaptureSavePolicy.h"
#include "Utils/CGTimerUtils.h"
#include "Manager/FirebaseAuthSubsystem.h"
#include "PlatformFeatures.h"
#include "SaveGameSystem.h"

void USaveLoadManager::Initialize(FSubsystemCollectionBase& Collection)
{
    Super::Initialize(Collection);

    const bool bSuppressCf1CaptureWrites = CGR::CF1CaptureSavePolicy::ShouldSuppressSaveWrites(
        FCommandLine::Get(), FPaths::ProjectSavedDir());
    if (bSuppressCf1CaptureWrites)
    {
        SuppressSaving();
        UE_LOG(LogTemp, Warning, TEXT("[SaveLoadManager] CF1 isolated capture: save writes suppressed for this process"));
    }
    // 부스 시연 — LoadGameData 보다 먼저 지워서 매 실행이 "세이브 없음" 분기(=신규 게임)를 타게 한다.
    // CF1은 격리 시드가 장면 권위이므로 wipe 설정과 무관하게 이 분기를 타지 않는다.
    else if (UCGDevSettings::ShouldWipeSaveOnLaunch())
    {
        WipeAllSaveData();
    }

    // 세이브 귀속은 이 아래 어떤 매니저보다 먼저 정한다 ― 설정 매니저가 로그인보다 앞서 GetCurrentSaveData() 로 슬롯을 읽는다(설계 §6.1)
    Collection.InitializeDependency<UFirebaseAuthSubsystem>();
    ResolveOwnershipAtBoot();

    // 세션 열기 응답(서버 경과 초)마다 방송되는 오프라인 정산 요청 수신
    // 생성 순서상 세션이 아직 없으면 구독이 조용히 빠진다 ― 먼저 초기화를 보장한다
    Collection.InitializeDependency<UPlayerSessionSubsystem>();
    if (UPlayerSessionSubsystem* Session = GetGameInstance()->GetSubsystem<UPlayerSessionSubsystem>())
    {
        Session->OnOfflineGainsRequested.AddUObject(this, &USaveLoadManager::CalculateOfflineGains);
        UE_LOG(LogTemp, Log, TEXT("[SaveLoadManager] PlayerSession OnOfflineGainsRequested 바인딩 완료"));
    }

    // 시총 변경 → 호칭 승격 자동 체크 (시총 보고는 랭킹 매니저의 주기 보고가 현재값을 읽어 간다).
    // 주간매출은 Money 변화량이 아니라 사업 매출 지급(UResourceItemManager::StoreRevenue·RecordRevenue)이 직접 누산한다
    if (UResourceItemManager* RMgr = GetGameInstance()->GetSubsystem<UResourceItemManager>())
    {
        RMgr->OnResourceChanged.AddUObject(this, &USaveLoadManager::OnResourceChangedHandler);
        UE_LOG(LogTemp, Log, TEXT("[SaveLoadManager] ResourceItemManager OnResourceChanged 바인딩 완료"));
    }
}

FString USaveLoadManager::GetActiveSaveSlotName() const
{
	return UCGDevSettings::IsOfflineMode() ? TEXT("GameSlot") : TEXT("GameSlot_Server");
}

void USaveLoadManager::Deinitialize()
{
    // 종료 경로 마지막 상태 보장 — 기존엔 3초 debounce 에만 의존해 마지막 변경이 유실될 수 있었음
    SaveGameData();

    if (UPlayerSessionSubsystem* Session = GetGameInstance()->GetSubsystem<UPlayerSessionSubsystem>())
    {
        Session->OnOfflineGainsRequested.RemoveAll(this);
    }

    if (UResourceItemManager* RMgr = GetGameInstance()->GetSubsystem<UResourceItemManager>())
    {
        RMgr->OnResourceChanged.RemoveAll(this);
    }

    Super::Deinitialize();
}

void USaveLoadManager::OnResourceChangedHandler(EResourceType Type, int64 NewValue)
{
    if (Type == EResourceType::MarketCap)
    {
        // 세이브 복원의 시총 세팅은 시총 변화가 아니다 ― 복원 중의 캐시는 곧 교체될 이전 인스턴스라
        // 여기서 올린 호칭은 승격 연출만 남기고 사라진다. 승격 판정은 LoadGameData 가 복원을 마친 뒤 한 번 한다.
        if (bRestoringLoad)
        {
            return;
        }
        // 자동 승격 체크 — 조건 충족 시 연쇄 승격 가능 (시총 급증 시 한 번에 여러 단계).
        // 시총 보고는 랭킹 매니저의 주기 보고가 현재값을 읽어 간다 — 변경마다 보내지 않는다.
        while (TryPromoteTitle())
        {
            // TryPromoteTitle 내부에서 호칭 승격 + 델리게이트 + 저장 수행
        }
    }
}

bool USaveLoadManager::ComputeOfflineGains(float OfflineSeconds, bool bApplyToSave, FOfflineGainsResult& OutResult)
{
    OutResult = FOfflineGainsResult();

    USaveGame_GameData* SaveData = GetCurrentSaveData();
    if (!SaveData)
    {
        return false;
    }

    // BuildingIndex -> FBuildingSaveData* 빠른 조회용 역색인 (TArray 순회 비용 절약)
    TMap<int32, FBuildingSaveData*> BuildingLookup;
    for (FBuildingEntitySaveData& Entry : SaveData->GameData.Buildings)
    {
        BuildingLookup.Add(Entry.BuildingIndex, &Entry.BuildingData);
    }

    // 자동 재출시 ― 비운 동안 남은 재출시 시간이 끝나면 재출시권을 이어 쓴다. 모자라면 벌이가 좋은 건물부터.
    TMap<int32, int32> AutoRerunTickets;
    UProjectOperationManager* PlanOpMgr = GetGameInstance()->GetSubsystem<UProjectOperationManager>();
    const UItemInventoryManager* PlanItems = GetGameInstance()->GetSubsystem<UItemInventoryManager>();
    if (PlanOpMgr && PlanItems && SaveData->GameData.bRerunAutoEnabled && PlanOpMgr->IsRerunUnlocked())
    {
        int32 Pool = PlanItems->GetItemCount(EItemType::RerunTicket) - SaveData->GameData.PendingOfflineRerunTickets;
        TArray<int32> Ranked;
        PlanOpMgr->GetRerunBuildings(Ranked);
        for (const int32 RankedID : Ranked)
        {
            if (Pool <= 0)
            {
                break;
            }
            const FOfficeSaveData* Planned = SaveData->GameData.OfficeDataMap.Find(RankedID);
            if (!Planned || !Planned->bRerunAuto || Planned->bHasActiveOperation || Planned->BestLaunch.OperationSeconds <= 0.0f
                || PlanOpMgr->GetRerunRatePerSecond(RankedID) <= 0.0f)
            {
                continue;
            }
            const float Gap = OfflineSeconds - FMath::Max(0.0f, Planned->RerunRemainingSeconds);
            if (Gap <= 0.0f)
            {
                continue;
            }
            const int32 Used = FMath::Min(FMath::CeilToInt(Gap / Planned->BestLaunch.OperationSeconds), Pool);
            AutoRerunTickets.Add(RankedID, Used);
            Pool -= Used;
        }
    }

    for (TPair<int32, FOfficeSaveData>& OfficePair : SaveData->GameData.OfficeDataMap)
    {
        const int32 BuildingIndex = OfficePair.Key;
        FOfficeSaveData& OfficeData = OfficePair.Value;

        // 운영 중이면 그 운영의 수익, 운영이 없으면 재출시권으로 충전해 둔 남은 시간(+자동 재출시분)만큼 재출시 수익으로 정산한다.
        const bool bOperating = OfficeData.bHasActiveOperation && OfficeData.CurrentOperation.State == EOperationState::Operating;
        if (OfficeData.bHasActiveOperation && !bOperating)
        {
            continue;
        }

        const int32 AutoTickets = bOperating ? 0 : AutoRerunTickets.FindRef(BuildingIndex);
        const float RerunSeconds = FMath::Max(0.0f, OfficeData.RerunRemainingSeconds)
            + static_cast<float>(AutoTickets) * OfficeData.BestLaunch.OperationSeconds;
        float OnlineRatePerSec = OfficeData.CurrentOperation.ActualRevenuePerSecond;
        if (!bOperating)
        {
            OnlineRatePerSec = (PlanOpMgr && RerunSeconds > 0.0f) ? PlanOpMgr->GetRerunRatePerSecond(BuildingIndex) : 0.0f;
        }
        if (OnlineRatePerSec <= 0.0f)
        {
            continue;
        }

        FBuildingSaveData** BuildingPtr = BuildingLookup.Find(BuildingIndex);

        // 운영 남은 시간을 초과한 오프라인 수익은 발생 불가 — 운영 종료 후엔 더 이상 못 벎
        // 재출시은 충전해 둔 남은 시간까지만 번다.
        const float EffectiveSeconds = FMath::Min(OfflineSeconds,
            bOperating ? OfficeData.CurrentOperation.RemainingTime : RerunSeconds);
        // 건물 특성 (Idle → 오프라인 수익 배율)
        float IdleTraitFactor = 1.0f;
        if (UCGGameInstance* CGI = UCGGameInstance::GetInstance())
        {
            if (UBuildingTraitManagerSubsystem* TraitMgr = CGI->GetSubsystem<UBuildingTraitManagerSubsystem>())
            {
                IdleTraitFactor = TraitMgr->GetTraitFactor(BuildingIndex, EBuildingTraitTarget::IdleIncome);
            }
        }
        // 오프라인 정산률은 온라인과 동률(1.0) — 강화 레벨에 연동되는 노브가 아니다.
        // RawIncome 은 실제 벌이(감쇠반영 ActualRevenuePerSecond) 유지 — 용량계산만 시간기반 정본 경유.
        const float RawIncome = OnlineRatePerSec * EffectiveSeconds * IdleTraitFactor;

        // VaultCap — 용량 단일 정본에 위임 (티어 기준레이트 × VaultSeconds, 운영 유무 무관)
        float VaultCap = ABuildingBaseActor::BaseVaultCapacity;
        if (UProjectOperationManager* OpMgr = GetGameInstance()->GetSubsystem<UProjectOperationManager>())
        {
            VaultCap = OpMgr->CalculateWarehouseCapacity(BuildingIndex);
        }
        const float AvailableSpace = FMath::Max(0.0f, VaultCap - OfficeData.StoredRevenue);
        const float ActualGain = FMath::Min(RawIncome, AvailableSpace);

        OutResult.TotalGained += ActualGain;
        ++OutResult.EligibleBuildings;

        // 6-2 정산 내역: 금고 초과 손실(강화 유도)과 운영 수명 만료(정상 종료)를 분리 기록.
        // RemainingTime 은 아래 진행 블록에서 갱신되므로 반드시 그 전에 원본값으로 판정.
        FOfflineGainEntry Entry;
        Entry.BuildingIndex = BuildingIndex;
        Entry.RawGain = RawIncome;
        Entry.ActualGain = ActualGain;
        Entry.LossByVault = FMath::Max(0.0f, RawIncome - ActualGain);
        Entry.VaultLevel = BuildingPtr ? (*BuildingPtr)->EnhancementLevels.FindRef(EBuildingEnhancementType::VaultCapacity) : 0;
        Entry.bLifespanBound = (bOperating ? OfficeData.CurrentOperation.RemainingTime : RerunSeconds) < OfflineSeconds;
        Entry.bRerun = !bOperating;
        Entry.RerunTickets = AutoTickets;
        OutResult.RerunTicketsUsed += AutoTickets;
        OutResult.TotalLostToVaultCap += Entry.LossByVault;
        OutResult.Entries.Add(Entry);

        // 운영 시간도 오프라인 동안 일부 진행 — 수익 정산률(100%)과 분리된 별도 비율
        // 직원이 어느 정도는 일했다는 일관성 확보, 다만 Tick 만료 자연 처리 위해 TotalOperationTime 으로 클램핑
        constexpr float OfflineTimeProgressRate = 0.2f;
        const float TimeProgressed = OfflineSeconds * OfflineTimeProgressRate;
        OutResult.ElapsedAdvance = TimeProgressed;

        // dry-run 은 여기서 멈춘다 — 금고 적립도 운영 경과도 세이브에 쓰지 않는다.
        if (!bApplyToSave)
        {
            continue;
        }

        OfficeData.AccrueStoredRevenue(ActualGain);
        if (!bOperating)
        {
            OfficeData.RerunRemainingSeconds = FMath::Max(0.0f, RerunSeconds - EffectiveSeconds);
            SaveData->GameData.PendingOfflineRerunTickets += AutoTickets;
            continue;
        }
        OfficeData.CurrentOperation.ElapsedTime = FMath::Min(
            OfficeData.CurrentOperation.ElapsedTime + TimeProgressed,
            OfficeData.CurrentOperation.TotalOperationTime);
        OfficeData.CurrentOperation.RemainingTime = FMath::Max(
            0.0f,
            OfficeData.CurrentOperation.TotalOperationTime - OfficeData.CurrentOperation.ElapsedTime);

        // 런타임 운영도 같은 만큼 진행한다 ― 저장 수집이 모든 건물의 세이브 운영을 런타임 운영으로 덮으므로,
        // 세이브 쪽만 진행하면 바로 다음 저장에서 경과가 사라져 운영이 오프라인 동안 끝나지 않는다.
        if (UProjectOperationManager* LiveOpMgr = GetGameInstance()->GetSubsystem<UProjectOperationManager>())
        {
            FOperationData* LiveOperation = LiveOpMgr->GetOperationByBuildingID(BuildingIndex);
            if (LiveOperation && LiveOperation->State == EOperationState::Operating)
            {
                LiveOperation->ElapsedTime = FMath::Min(
                    LiveOperation->ElapsedTime + TimeProgressed,
                    LiveOperation->TotalOperationTime);
                LiveOperation->RemainingTime = FMath::Max(
                    0.0f,
                    LiveOperation->TotalOperationTime - LiveOperation->ElapsedTime);
            }
        }

        UE_LOG(LogTemp, Log, TEXT("[SaveLoadManager] 오프라인 보상 빌딩 %d: Rate=%.2f/s x EffSec=%.0fs (Off=%.0fs, Remain=%.0fs) = Raw=%.1f, Cap=%.1f, Gain=%.1f, TimeAdvanced=%.1fs"),
            BuildingIndex, OnlineRatePerSec, EffectiveSeconds, OfflineSeconds, OfficeData.CurrentOperation.RemainingTime, RawIncome, VaultCap, ActualGain, TimeProgressed);
    }

    return true;
}

void USaveLoadManager::CalculateOfflineGains(float OfflineSeconds)
{
	// 랭킹 방문 중에 온 오프라인 초(방문 중 백그라운드) ― 지금 금고·운영에 쌓으면 귀환 로드가 디스크 값으로 덮는다. 귀환 정산에 더한다
	if (UCGGameInstance* AwayInstance = Cast<UCGGameInstance>(GetGameInstance()); AwayInstance && AwayInstance->IsAwayOnVisit())
	{
		AwayInstance->DeferOfflineSecondsUntilVisitReturn(OfflineSeconds);
		UE_LOG(LogTemp, Log, TEXT("[SaveLoadManager] 방문 중 오프라인 %.0f초 ― 귀환 정산으로 미룬다"), OfflineSeconds);
		return;
	}
	const UPlayerSessionSubsystem* Session = GetGameInstance()->GetSubsystem<UPlayerSessionSubsystem>();
	const FDateTime IntervalEndUtc = UCGDevSettings::IsOfflineMode()
		? FDateTime::UtcNow() : Session ? Session->GetOfflineGainsIntervalEndUtc() : FDateTime();
	ApplyOfflineGains(OfflineSeconds, IntervalEndUtc);
}

void USaveLoadManager::SettleVisitAwayGains(float AwaySeconds)
{
	// 방문은 앱을 켠 채 비운 구간이다 ― 제조 개발도 백그라운드 진입 없이 이 구간의 오프라인 진행을 받는다
	if (UManufacturingDevelopmentManager* Development = GetGameInstance()->GetSubsystem<UManufacturingDevelopmentManager>())
	{
		Development->MarkOfflineIntervalPending();
	}
	ApplyOfflineGains(AwaySeconds, FDateTime::UtcNow());
	// 정산을 일으킨 쪽이 리스너(공장·인수)까지 끝난 뒤 한 스냅샷으로 저장한다
	SaveGameData();
}

void USaveLoadManager::ApplyOfflineGains(float OfflineSeconds, const FDateTime& IntervalEndUtc)
{
	if (UManufacturingDevelopmentManager* Development = GetGameInstance()->GetSubsystem<UManufacturingDevelopmentManager>())
	{
		Development->ApplyOfflineProgress(OfflineSeconds, IntervalEndUtc);
	}
    // 구독자(공장)가 이번 정산분을 올리기 전에 비운다 — 2회차 정산에 지난 값이 섞이지 않게
    PendingOfflineBricks = 0;

    // 60초 미만은 네트워크/재접속 오차로 간주, 무시
    if (OfflineSeconds < MinOfflineSettleSeconds)
    {
        UE_LOG(LogTemp, Log, TEXT("[SaveLoadManager] 오프라인 시간 짧음 (%.0f초) — 보상 스킵"), OfflineSeconds);
        OnOfflineGainsApplied.Broadcast(0.0f, OfflineSeconds);
        return;
    }

    FOfflineGainsResult GainsResult;
    if (!ComputeOfflineGains(OfflineSeconds, /*bApplyToSave=*/true, GainsResult))
    {
        UE_LOG(LogTemp, Warning, TEXT("[SaveLoadManager] 오프라인 보상 계산 실패: 세이브 데이터 없음"));
        return;
    }

    const float TotalGained = GainsResult.TotalGained;
    const int32 EligibleBuildings = GainsResult.EligibleBuildings;
    const float TotalLostToVaultCap = GainsResult.TotalLostToVaultCap;
    TArray<FOfflineGainEntry> Entries = MoveTemp(GainsResult.Entries);

    // 여기서는 디스크에 쓰지 않는다 ― 정산을 일으킨 쪽(세션 열기 적용 ApplyOpenResult·로컬 정산 SettleLocalOfflineGains·
    // 방문 귀환 SettleVisitAwayGains·프리셋 시드)이 아래 방송의 리스너(공장·인수)와 채광소·공장 정산까지 끝난 뒤 한 스냅샷으로 저장한다.

    UE_LOG(LogTemp, Log, TEXT("[SaveLoadManager] 오프라인 보상 완료: %d개 빌딩, 총 %.1f원, %.0f초"),
        EligibleBuildings, TotalGained, OfflineSeconds);

    OnOfflineGainsApplied.Broadcast(TotalGained, OfflineSeconds);

    // 정산 보고는 보관만, 인라인 Broadcast 금지 (로그인 = UIBase 부재, 복귀 = Consume과 이중 표시)
    // → 두 경로 모두 UI 준비 확인 시 Consume 1회. CapReached = 12h 상한(OfflineCapSeconds) 도달
    // 벽돌만 있고 돈은 0인 정산도 보고 대상이다 — 위 Broadcast 에서 공장이 PendingOfflineBricks 를 채웠다
    bHasPendingOfflineReport = (TotalGained > 0.0f || Entries.Num() > 0 || PendingOfflineBricks > 0);
    PendingOfflineTotal = TotalGained;
    PendingOfflineSeconds = OfflineSeconds;
    bPendingOfflineCapReached = (OfflineSeconds >= static_cast<float>(UPlayerSessionSubsystem::OfflineCapSeconds));
    PendingOfflineEntries = MoveTemp(Entries);

    UE_LOG(LogTemp, Log, TEXT("[SaveLoadManager] 오프라인 정산 상세 보관: 금고초과 손실합=%.1f원, 캡도달=%s, 내역 %d건, 벽돌 %lld개 (Consume 대기)"),
        TotalLostToVaultCap, bPendingOfflineCapReached ? TEXT("Y") : TEXT("N"), PendingOfflineEntries.Num(), PendingOfflineBricks);

    // 로그인 시 토스트 알림 (블로킹 없는 피드백) — 운영 중 빌딩이 없으면 스킵
    if (TotalGained > 0.0f)
    {
        if (UUIManagerSubsystem* UIMgr = GetGameInstance()->GetSubsystem<UUIManagerSubsystem>())
        {
            const int32 TotalMinutes = FMath::FloorToInt(OfflineSeconds / 60.0f);
            const int32 Hours = TotalMinutes / 60;
            const int32 Minutes = TotalMinutes % 60;

            // 시간 한글화 + 안내톤 + 실제 귀속처('금고 적립', 지급 아님) 명시
            FString TimeStr = (Hours > 0)
                ? FString::Printf(TEXT("%d시간 %d분"), Hours, Minutes)
                : FString::Printf(TEXT("%d분"), FMath::Max(1, Minutes));

            const FString Msg = FString::Printf(TEXT("%s 동안 %s원이 금고에 적립되었습니다"), *TimeStr,
                *UGlobalUtilFunctions::AbbreviateNumber(static_cast<int64>(TotalGained),
                    ENumberAbbrevStyle::Auto, ENumberRoundMode::Floor).ToString());

            UIMgr->ShowNotification(FText::FromString(Msg), 4.0f, ENotificationType::Success);
        }
    }

    // 정산 모달 표시 시도 — 포그라운드 복귀 경로(UI 이미 준비)를 커버. 로그인 경로는 UIBase 가 아직
    // 없어 여기서 조용히 무시되고, ShowMainMapUI 끝의 동일 호출이 flush 한다(멱등).
    if (UUIManagerSubsystem* UIMgr = GetGameInstance()->GetSubsystem<UUIManagerSubsystem>())
    {
        UIMgr->TryShowOfflineReport();
    }
}

void USaveLoadManager::SettleLocalOfflineGains()
{
    if (!UCGDevSettings::IsOfflineMode() || !bInitialLoadComplete)
    {
        return;
    }

    USaveGame_GameData* SaveData = GetCurrentSaveData();
    if (!SaveData)
    {
        return;
    }

    const FDateTime LastSaveUtc = PendingLocalOfflineLastSaveUtc.GetTicks() > 0
        ? PendingLocalOfflineLastSaveUtc : SaveData->GameData.OfflineLastSaveUtc;
    PendingLocalOfflineLastSaveUtc = FDateTime();
    if (LastSaveUtc.GetTicks() <= 0) return;
    const double ElapsedSeconds = (FDateTime::UtcNow() - LastSaveUtc).GetTotalSeconds();
    if (ElapsedSeconds < 60.0)
    {
        return;
    }

    const float CappedSeconds = static_cast<float>(FMath::Min(ElapsedSeconds,
        static_cast<double>(UPlayerSessionSubsystem::OfflineCapSeconds)));
    if (UPlayerSessionSubsystem* Session = GetGameInstance()->GetSubsystem<UPlayerSessionSubsystem>())
    {
        // 기존 정산 리스너(사무실·채광소·공장)에 동일한 경과 시간을 전달한다.
        Session->BroadcastLocalOfflineSeconds(CappedSeconds);
        // 채광소·공장 리스너가 사무실 리스너 뒤에 실행될 수 있으므로 마지막에 함께 저장한다.
        SaveGameData();
    }
}

void USaveLoadManager::DebugSetPendingOfflineReport(float InTotal, float InSeconds,
    const TArray<FOfflineGainEntry>& InEntries, bool bInCapReached, int64 InBricks)
{
    bHasPendingOfflineReport = true;
    PendingOfflineTotal = InTotal;
    PendingOfflineSeconds = InSeconds;
    bPendingOfflineCapReached = bInCapReached;
    PendingOfflineEntries = InEntries;
    PendingOfflineBricks = InBricks;
}

void USaveLoadManager::ConsumePendingOfflineReport()
{
    // 보류 없으면 무동작. 여러 진입점에서 불려도 안전 (멱등)
    if (!bHasPendingOfflineReport)
    {
        return;
    }

    // MainMap UI 준비 시점 재발화 (로그인 콜백 때 UIBase 부재로 놓친 모달)
    OnOfflineGainsDetailed.Broadcast(PendingOfflineTotal, PendingOfflineSeconds, PendingOfflineEntries, bPendingOfflineCapReached, PendingOfflineBricks);

    // 1회성 소비 — 재바인딩/재진입으로 중복 표시되지 않도록 상태 초기화
    bHasPendingOfflineReport = false;
    PendingOfflineTotal = 0.0f;
    PendingOfflineSeconds = 0.0f;
    bPendingOfflineCapReached = false;
    PendingOfflineEntries.Reset();
    PendingOfflineBricks = 0;
}

void USaveLoadManager::AddPendingOfflineBrickGain(int64 Bricks)
{
    if (Bricks <= 0)
    {
        return;
    }

    PendingOfflineBricks += Bricks;
}

float USaveLoadManager::GetOfflineCapSeconds()
{
    return static_cast<float>(UPlayerSessionSubsystem::OfflineCapSeconds);
}

// 모든 저장의 단일 관문. 아래 게이트 2개 통과 후 디스크 기록
bool USaveLoadManager::SaveGameData()
{
    if (bSnapshotCommitInProgress || bRestoringLoad)
    {
        RequestDeferredSave();
        return false;
    }
    if (UManufacturingDevelopmentManager* Development = GetGameInstance()->GetSubsystem<UManufacturingDevelopmentManager>())
    {
        Development->AccrueOnline();
    }
    FGameSaveData Snapshot;
    if (!BuildCurrentSnapshot(Snapshot)) return false;
    return EmployeeEquipmentRules::CommitCandidate(bSnapshotCommitInProgress, Snapshot,
        [this](const FGameSaveData& Value) { return PersistSnapshot(Value); },
        [](const FGameSaveData&) {},
        [this](const FGameSaveData&) { PublishPersistedSnapshot(); });
}

bool USaveLoadManager::CanCommitEquipmentTransaction() const
{
    if (bSnapshotCommitInProgress || bSaveSuppressed || !bInitialLoadComplete) return false;
    const UCGGameInstance* GameInst = Cast<UCGGameInstance>(GetGameInstance());
    if (!GameInst || GameInst->IsVisitMode()) return false;
    UWorld* GameWorld = GetWorld();
    if (GameWorld && GameWorld->GetMapName().Contains(TEXT("OfficeMap")))
    {
        const UOfficeManager* OfficeMgr = GameWorld->GetSubsystem<UOfficeManager>();
        if (!OfficeMgr || !OfficeMgr->IsInteriorRestored()) return false;
    }
    return true;
}

bool USaveLoadManager::CommitPreparedSnapshot(const FGameSaveData& Snapshot)
{
    if (!CanCommitEquipmentTransaction()) return false;
    return EmployeeEquipmentRules::CommitCandidate(bSnapshotCommitInProgress, Snapshot,
        [this](const FGameSaveData& Value) { return PersistSnapshot(Value); },
        [](const FGameSaveData&) {},
        [this](const FGameSaveData&) { PublishPersistedSnapshot(); });
}

bool USaveLoadManager::BuildCurrentSnapshot(FGameSaveData& OutSnapshot)
{
    if (bSnapshotCommitInProgress || bRestoringLoad || bSaveSuppressed || !bInitialLoadComplete) return false;
    UCGGameInstance* CurrentGameInst = Cast<UCGGameInstance>(GetGameInstance());
    if (CurrentGameInst && CurrentGameInst->IsVisitMode()) return false;
    if (CurrentGameInst && !CurrentGameInst->AccrueAwayFactoryProduction()) return false;
    USaveGame_GameData* SaveGameInstance = NewObject<USaveGame_GameData>(this);
    if (const USaveGame_GameData* Existing = GetCurrentSaveData()) SaveGameInstance->GameData = Existing->GameData;
    else SaveGameInstance->GameData.OwnedBuildingSkins.Add(FBuildingSkinInstance(100));
    // EmployeeManager에서 NextEmployeeID만 저장 (전역 관리)
    // 직원 목록은 건물별로 FOfficeSaveData에 저장됨
    UEmployeeManager* EmployeeManager = GetGameInstance()->GetSubsystem<UEmployeeManager>();
    if (EmployeeManager)
    {
        SaveGameInstance->GameData.NextEmployeeID = EmployeeManager->GetNextInstanceID();
    }

    // 광산 시계와 원자재 보유량이 같은 순간을 담도록 자원을 읽기 전에 입고를 정산한다.
    if (UMineManager* IntakeMine = GetGameInstance()->GetSubsystem<UMineManager>())
    {
        IntakeMine->SettleAllIntake();
    }

    // ResourceItemManager에서 데이터 가져오기
    UResourceItemManager* ResourceManager = GetGameInstance()->GetSubsystem<UResourceItemManager>();
    if (ResourceManager)
    {
        SaveGameInstance->GameData.ResourceBank = ResourceManager->GetAllResources();
    }

    // ItemInventoryManager에서 아이템 데이터 가져오기
    UItemInventoryManager* ItemInvMgr = GetGameInstance()->GetSubsystem<UItemInventoryManager>();
    if (ItemInvMgr)
    {
        SaveGameInstance->GameData.ItemInventory = ItemInvMgr->GetAllItems();
        UE_LOG(LogTemp, Log, TEXT("[SaveLoadManager] Saved ItemInventory: %d types"),
            SaveGameInstance->GameData.ItemInventory.Num());
    }

    // RecruitmentManagerSubsystem에서 오피스 채용 + 가챠 데이터 가져오기
    URecruitmentManagerSubsystem* RecruitmentMgr = GetGameInstance()->GetSubsystem<URecruitmentManagerSubsystem>();
    if (RecruitmentMgr)
    {
        SaveGameInstance->GameData.OfficeRecruitmentMap = RecruitmentMgr->GetOfficeRecruitmentMap();
        SaveGameInstance->GameData.GachaRecruitmentData = RecruitmentMgr->GetGachaData();

        UE_LOG(LogTemp, Log, TEXT("[SaveLoadManager] Saved OfficeRecruitmentMap: %d entries, GachaData: AdvPity=%d, PremPity=%d, Mileage=%d"),
            SaveGameInstance->GameData.OfficeRecruitmentMap.Num(),
            SaveGameInstance->GameData.GachaRecruitmentData.AdvancedPity.PullsSinceLastGuaranteed,
            SaveGameInstance->GameData.GachaRecruitmentData.PremiumPity.PullsSinceLastGuaranteed,
            SaveGameInstance->GameData.GachaRecruitmentData.Mileage.CurrentPoints);
    }

    // ShopManagerSubsystem에서 상점 구매 상태 가져오기
    if (UShopManagerSubsystem* ShopMgr = GetGameInstance()->GetSubsystem<UShopManagerSubsystem>())
    {
        SaveGameInstance->GameData.ShopSaveData = ShopMgr->GetShopData();
    }

    // QuestSubsystem 퀘스트 원장 (평구조체)
    if (UQuestSubsystem* QuestMgr = GetGameInstance()->GetSubsystem<UQuestSubsystem>())
    {
        SaveGameInstance->GameData.QuestSaveData = QuestMgr->GetQuestData();
    }

    // AttendanceSubsystem 출석 이력 (평구조체)
    if (UAttendanceSubsystem* AttendMgr = GetGameInstance()->GetSubsystem<UAttendanceSubsystem>())
    {
        SaveGameInstance->GameData.AttendanceSaveData = AttendMgr->GetAttendanceData();
    }
    if (USideContentSubsystem* SideMgr = GetGameInstance()->GetSubsystem<USideContentSubsystem>())
    {
        SaveGameInstance->GameData.SideContentSaveData = SideMgr->GetSideContentData();
    }

    // MailboxSubsystem 우편함 (평구조체)
    if (UMailboxSubsystem* MailMgr = GetGameInstance()->GetSubsystem<UMailboxSubsystem>())
    {
        SaveGameInstance->GameData.MailboxSaveData = MailMgr->GetMailboxData();
    }

    // LiveOpsSubsystem 이벤트 진행 / 읽은 공지 (평구조체)
    if (ULiveOpsSubsystem* LiveOpsMgr = GetGameInstance()->GetSubsystem<ULiveOpsSubsystem>())
    {
        SaveGameInstance->GameData.LiveOpsSaveData = LiveOpsMgr->GetLiveOpsData();
    }
    if (const UUIManagerSubsystem* EntryUI = GetGameInstance()->GetSubsystem<UUIManagerSubsystem>())
    {
        SaveGameInstance->GameData.EntryPopupSaveData = EntryUI->GetEntryPopupData();
    }

    // BuildingTraitManager에서 글로벌 특성 인벤토리 가져오기
    UBuildingTraitManagerSubsystem* TraitMgr = GetGameInstance()->GetSubsystem<UBuildingTraitManagerSubsystem>();
    if (TraitMgr)
    {
        SaveGameInstance->GameData.BuildingTraitInventory = TraitMgr->GetInventory();
        UE_LOG(LogTemp, Log, TEXT("[SaveLoadManager] Saved BuildingTraitInventory: %d traits owned, %d encyclopedia, mileage=%d"),
            SaveGameInstance->GameData.BuildingTraitInventory.OwnedTraits.Num(),
            SaveGameInstance->GameData.BuildingTraitInventory.EncyclopediaUnlocked.Num(),
            SaveGameInstance->GameData.BuildingTraitInventory.GachaData.MileagePoints);
    }

    // BuildingSkinManager 에서 스킨 가챠 천장/마일리지 (소유 스킨은 OwnedBuildingSkins 가 직접 저장)
    UBuildingSkinManagerSubsystem* SkinMgr = GetGameInstance()->GetSubsystem<UBuildingSkinManagerSubsystem>();
    if (SkinMgr)
    {
        SaveGameInstance->GameData.BuildingSkinGachaInventory = SkinMgr->GetInventory();
    }

    // NextBuildingIndex 저장 (CGGameInstance에서 가져오기)
    UCGGameInstance* GameInst = Cast<UCGGameInstance>(GetGameInstance());
    if (GameInst)
    {
        SaveGameInstance->GameData.NextBuildingIndex = GameInst->GetNextBuildingIndex();
        UE_LOG(LogTemp, Log, TEXT("[SaveLoadManager] Saved NextBuildingIndex: %d"),
            SaveGameInstance->GameData.NextBuildingIndex);
    }

    // MissionManager에서 현재 미션 진행 수집
    if (UMissionManagerSubsystem* MissionMgr = GetGameInstance()->GetSubsystem<UMissionManagerSubsystem>())
    {
        SaveGameInstance->GameData.CurrentMissionID = MissionMgr->GetActiveMissionID();
        SaveGameInstance->GameData.CurrentMissionProgress = 0;
        if (MissionMgr->GetActiveConditionType() == EMissionConditionType::PlaceDesks)
        {
            int64 CurrentProgress = 0;
            int64 TargetProgress = 0;
            if (MissionMgr->GetMissionProgress(CurrentProgress, TargetProgress))
            {
                SaveGameInstance->GameData.CurrentMissionProgress = static_cast<int32>(FMath::Clamp(
                    CurrentProgress,
                    static_cast<int64>(0),
                    static_cast<int64>(MAX_int32)));
            }
        }
        SaveGameInstance->GameData.DerivedMissionLatches = MissionMgr->GetDerivedMissionLatches();
        SaveGameInstance->GameData.DerivedMissionLatchID = SaveGameInstance->GameData.DerivedMissionLatches.Num() > 0
            ? MissionMgr->GetActiveMissionID() : NAME_None;
        SaveGameInstance->GameData.bCurrentMissionReadyToClaim = MissionMgr->IsReadyToClaim();
        SaveGameInstance->GameData.bTutorialCompleted = MissionMgr->IsTutorialCompleted();
    }

    // GoalBoard(미션판) 상태 수집
    if (UGoalBoardSubsystem* GoalMgr = GetGameInstance()->GetSubsystem<UGoalBoardSubsystem>())
    {
        GoalMgr->CollectSaveData(SaveGameInstance->GameData);
    }

    // 패널 최초 진입 코치마크 — 본 패널 목록 수집
    if (UPanelIntroSubsystem* IntroMgr = GetGameInstance()->GetSubsystem<UPanelIntroSubsystem>())
    {
        IntroMgr->CollectSaveData(SaveGameInstance->GameData);
    }

    // 그래픽·모션·오디오 설정 — 첫 실행에는 캐시가 없어 Push* 가 no-op 하므로 여기서 직접 받아간다.
    if (USettingsManagerSubsystem* SettingsMgr = GetGameInstance()->GetSubsystem<USettingsManagerSubsystem>())
    {
        SettingsMgr->CollectSaveData(SaveGameInstance->GameData);
    }
    if (USoundManagerSubsystem* SoundMgr = GetGameInstance()->GetSubsystem<USoundManagerSubsystem>())
    {
        SoundMgr->CollectSaveData(SaveGameInstance->GameData);
    }

    // EntityManager에서 데이터 가져오기 (MainMap에서만 업데이트)
    if (UWorld* World = GetWorld())
    {
        FString CurrentLevelName = World->GetMapName();

        // MainMap에서만 Building 데이터 업데이트 (다른 레벨에는 EntityManager 빌딩이 없어 덮어쓰면 유실)
        if (CurrentLevelName.Contains("MainMap") || CurrentLevelName.Contains("GameLevel"))
        {
            UEntityManager* EntityManager = World->GetSubsystem<UEntityManager>();
            if (EntityManager)
            {
                // EntityManager가 내부 데이터를 수집하도록 요청
                EntityManager->CollectEntityDataForSave();

                // 종료 창에서는 액터가 이미 파괴돼 수집이 0건으로 나온다 — 빈 값으로 도시를 지우지 않는다(부지 수집과 동일 규칙)
                const TArray<FBuildingEntitySaveData>& GatheredBuildings = EntityManager->GetBuildingsData();
                if (GatheredBuildings.Num() > 0)
                {
                    SaveGameInstance->GameData.Buildings = GatheredBuildings;
                }
                else if (SaveGameInstance->GameData.Buildings.Num() > 0)
                {
                    UE_LOG(LogTemp, Warning, TEXT("[SaveLoadManager] 건물 수집 0건 — 기존 %d건을 유지한다(종료 경로 추정)"),
                        SaveGameInstance->GameData.Buildings.Num());
                }

                // 건설 레벨 저장
                SaveGameInstance->GameData.UnlockedConstructionLevel = EntityManager->GetUnlockedConstructionLevel();

                UE_LOG(LogTemp, Log, TEXT("[SaveLoadManager] SaveGameData - Buildings updated in %s: %d, ConstructionLevel: %d"),
                    *CurrentLevelName, SaveGameInstance->GameData.Buildings.Num(),
                    SaveGameInstance->GameData.UnlockedConstructionLevel);
            }

            // Factory 데이터 수집 — 먼저 모으고 나서 교체한다. 종료 창(액터 파괴 후)에 Empty 만 남으면 공장이 사라진다.
            TMap<FName, FFactorySaveData> GatheredFactories;
            for (TActorIterator<ABrickFactory> It(World); It; ++It)
            {
                ABrickFactory* Factory = *It;
                if (Factory)
                {
                    FFactorySaveData FactoryData = Factory->GetFactoryData();
                    GatheredFactories.Add(FactoryData.FactoryID, FactoryData);
                    UE_LOG(LogTemp, Log, TEXT("[SaveLoadManager] Saved Factory: %s"), *FactoryData.FactoryID.ToString());
                }
            }
            if (GatheredFactories.Num() > 0 || SaveGameInstance->GameData.FactoryData.Num() == 0)
            {
                SaveGameInstance->GameData.FactoryData = MoveTemp(GatheredFactories);
            }
            else
            {
                UE_LOG(LogTemp, Warning, TEXT("[SaveLoadManager] 공장 수집 0건 — 기존 %d건을 유지한다(종료 경로 추정)"),
                    SaveGameInstance->GameData.FactoryData.Num());
            }

            // 도시 부지 소유 직렬화 — SpawnedPlots 중 IsOwned() 인 것을 단일 소스로 수집한다.
            // (구매 부지 + bOwnedAtStart 부지 모두 SetOwnedState(true) 라 한 번에 채워진다.)
            // 부지가 아직 스폰되기 전(빈 SpawnedPlots)에는 디스크의 기존 OwnedPlotIds 를 덮어쓰지 않는다.
            if (USpawnManager* SpawnManager = World->GetSubsystem<USpawnManager>())
            {
                TArray<FName> GatheredOwnedPlots;
                SpawnManager->GatherOwnedPlotIds(GatheredOwnedPlots);
                if (GatheredOwnedPlots.Num() > 0)
                {
                    SaveGameInstance->GameData.OwnedPlotIds = GatheredOwnedPlots;
                    UE_LOG(LogTemp, Log, TEXT("[SaveLoadManager] SaveGameData - OwnedPlots: %d"),
                        SaveGameInstance->GameData.OwnedPlotIds.Num());
                }
            }
        }
        // OfficeMap에서만 Office 데이터 업데이트 (OfficeDataMap에 별도 저장)
        else if (CurrentLevelName.Contains("OfficeMap"))
        {
            // 현재 관리 중인 건물 Index 가져오기 (위에서 선언한 GameInst 재사용)
            int32 ManagedBuildingIndex = GameInst ? GameInst->GetCurrentManagedBuildingIndex() : -1;

            if (ManagedBuildingIndex < 0)
            {
                UE_LOG(LogTemp, Warning, TEXT("[SaveLoadManager] OfficeMap save skipped - No managed building index"));
            }
            else
            {
                // OfficeDataMap에서 해당 건물의 Office 데이터 가져오기 (없으면 새로 생성)
                FOfficeSaveData& OfficeData = SaveGameInstance->GameData.OfficeDataMap.FindOrAdd(ManagedBuildingIndex);

                // ApplyOfficeSaveData 완료 전엔 월드가 빈 기본값 → 인테리어 수집 시 디스크 데이터가 0으로 덮임
                // (재진입 시 결산 모달이 복원 전 SaveGameData 호출). 복원 전이면 인테리어 수집 생략
                UOfficeManager* OfficeMgr = World->GetSubsystem<UOfficeManager>();
                const bool bOfficeInteriorRestored = OfficeMgr && OfficeMgr->IsInteriorRestored();

                if (bOfficeInteriorRestored)
                {
                    // Office 확장/타일 데이터 수집
                    AOfficeInterior* OfficeInterior = Cast<AOfficeInterior>(
                        UGameplayStatics::GetActorOfClass(World, AOfficeInterior::StaticClass()));
                    if (OfficeInterior)
                    {
                        OfficeData.TileCountX = OfficeInterior->GetTileCount().X;
                        OfficeData.TileCountY = OfficeInterior->GetTileCount().Y;
                        OfficeData.CurrentFloorTileRowName = OfficeInterior->GetCurrentFloorTileRowName();
                    }

                    // Decoration + Workstation 데이터 수집 (OfficeManager에서 통합 관리)
                    OfficeMgr->FillOfficeSaveData(OfficeData);

                    // StageProgress 데이터 수집 (WorldSubsystem이므로 World에서 가져옴)
                    UOfficeStageProgressManager* StageMgr = World->GetSubsystem<UOfficeStageProgressManager>();
                    UE_LOG(LogTemp, Warning, TEXT("[SaveLoadManager] StageProgress Save - StageMgr: %s"), StageMgr ? TEXT("Valid") : TEXT("NULL"));
                    if (StageMgr)
                    {
                        OfficeData.StageProgress = StageMgr->GetProgressData();
                        UE_LOG(LogTemp, Warning, TEXT("[SaveLoadManager] Saved StageProgress: Step=%d"),
                            OfficeData.StageProgress.CurrentStep);
                    }
                    else
                    {
                        UE_LOG(LogTemp, Error, TEXT("[SaveLoadManager] StageProgress Save FAILED - StageMgr is NULL!"));
                    }

                    // Operation 데이터 수집
                    if (UProjectOperationManager* OpMgr = GameInst->GetSubsystem<UProjectOperationManager>())
                    {
                        FOperationData* Op = OpMgr->GetOperationByBuildingID(ManagedBuildingIndex);
                        if (Op)
                        {
                            OfficeData.CurrentOperation = *Op;
                            OfficeData.bHasActiveOperation = true;
                            UE_LOG(LogTemp, Log, TEXT("[SaveLoadManager] Saved Operation: %s, State=%d"),
                                *Op->ProjectName, (int32)Op->State);
                        }
                        else
                        {
                            OfficeData.bHasActiveOperation = false;
                        }
                    }
                }
                else
                {
                    UE_LOG(LogTemp, Warning, TEXT("[SaveLoadManager] OfficeMap save - 인테리어 복원 전이라 인테리어/데코/책상/스테이지 수집 건너뜀 (기존 데이터 보존). Building %d"),
                        ManagedBuildingIndex);
                }

                // 직원은 인테리어 복원과 무관하게 항상 수집 (채용·해고는 복원 전에도 발생). 건물별 저장
                if (EmployeeManager)
                {
                    OfficeData.EmployeeList = EmployeeManager->GetEmployeesByBuilding(ManagedBuildingIndex);
                    UE_LOG(LogTemp, Log, TEXT("[SaveLoadManager] Saved Employees for Building %d: Count=%d"),
                        ManagedBuildingIndex, OfficeData.EmployeeList.Num());
                }

                UE_LOG(LogTemp, Log, TEXT("[SaveLoadManager] SaveGameData - Office data for Building %d: TileX=%d, TileY=%d, Decorations=%d, Workstations=%d, Employees=%d"),
                    ManagedBuildingIndex,
                    OfficeData.TileCountX,
                    OfficeData.TileCountY,
                    OfficeData.PlacedDecorations.Num(),
                    OfficeData.OfficeWorkstations.Num(),
                    OfficeData.EmployeeList.Num());
            }
        }
        else
        {
            // MainMap 외 레벨에서는 EntityManager를 건드리지 않음 (기존 데이터 자동 유지)
            UE_LOG(LogTemp, Log, TEXT("[SaveLoadManager] SaveGameData - Skipping building update in %s, preserving existing data: %d"),
                *CurrentLevelName, SaveGameInstance->GameData.Buildings.Num());
        }
    }

    // 공용 교육은 현재 방문한 회사 밖의 직원도 갱신할 수 있다.
    if (EmployeeManager)
    {
        for (auto& OfficePair : SaveGameInstance->GameData.OfficeDataMap)
        {
            for (FEmployeeInstance& SavedEmployee : OfficePair.Value.EmployeeList)
            {
                const FEmployeeInstance* LiveEmployee = EmployeeManager->FindEmployee(SavedEmployee.EmployeeID);
                if (LiveEmployee && LiveEmployee->AssignedBuildingIndex == OfficePair.Key)
                {
                    SavedEmployee = *LiveEmployee;
                }
            }
        }
    }

    // 운영은 GameInstance 틱이라 어느 맵에서든 진행하며 Money 를 지급한다.
    // 지급된 Money 와 같은 저장에 모든 건물의 진행도를 실어야 재시작 뒤 같은 구간을 다시 지급하지 않고,
    // 오프라인 정산도 마지막 남은 시간·수익률을 쓴다.
    if (const UProjectOperationManager* OpMgr = GetGameInstance()->GetSubsystem<UProjectOperationManager>())
    {
        for (const FOperationData& LiveOperation : OpMgr->GetActiveOperations())
        {
            if (FOfficeSaveData* OfficeData = SaveGameInstance->GameData.OfficeDataMap.Find(LiveOperation.BuildingID))
            {
                OfficeData->CurrentOperation = LiveOperation;
                OfficeData->bHasActiveOperation = true;
            }
        }
    }

    // ProductionOrderManager 데이터 저장
    if (UProductionOrderManager* OrderMgr = GetGameInstance()->GetSubsystem<UProductionOrderManager>())
    {
        SaveGameInstance->GameData.ProductionOrders = OrderMgr->GetAllOrders();
        SaveGameInstance->GameData.NextProductionOrderID = OrderMgr->GetNextOrderID();
        UE_LOG(LogTemp, Log, TEXT("[SaveLoadManager] Saved %d production orders"),
            SaveGameInstance->GameData.ProductionOrders.Num());
    }

    // WorldMapManager 데이터 저장 (완성품 창고)
    if (UWorldMapManager* WorldMapMgr = GetGameInstance()->GetSubsystem<UWorldMapManager>())
    {
        WorldMapMgr->SerializeForSave(
            SaveGameInstance->GameData.WorldMap_ProductInventory,
            SaveGameInstance->GameData.WorldMap_ProductGrades);
        UE_LOG(LogTemp, Log, TEXT("[SaveLoadManager] Saved WorldMap: Products=%d"),
            SaveGameInstance->GameData.WorldMap_ProductInventory.Num());
    }

    // 채광·공장 라인 시각과 주문 만료 시각이 놓인 경제 시각 ― 다음 실행의 첫 로드가 여기서 이어 간다
    SaveGameInstance->GameData.EconomyClockUtc = UGameClockSubsystem::GetEconomyNowUtcFor(GetGameInstance());

    // CountryMarketManager 데이터 저장 (시장 수요 게이지)
    if (UCountryMarketManager* MarketMgr = GetGameInstance()->GetSubsystem<UCountryMarketManager>())
    {
        SaveGameInstance->GameData.WorldMap_CountryMarketStates = MarketMgr->GetAllStates();
        UE_LOG(LogTemp, Log, TEXT("[SaveLoadManager] Saved CountryMarketStates: %d cells"),
            SaveGameInstance->GameData.WorldMap_CountryMarketStates.Num());
    }

    // MineManager (신규 채광 시스템) 데이터 저장 — catchup 은 세션 서브시스템(서버 경과 초) 권위
    if (UMineManager* MineMgr = GetGameInstance()->GetSubsystem<UMineManager>())
    {
        MineMgr->SerializeForSave(SaveGameInstance->GameData.WorldMap_MineData);
        UE_LOG(LogTemp, Log, TEXT("[SaveLoadManager] Saved Mine: %d countries"),
            SaveGameInstance->GameData.WorldMap_MineData.Num());
    }

    // WorldFactoryManager 데이터 저장 (LineElapsedSec 누적 모델 — 자체 LastTick 없음, catchup 은 세션 서브시스템 권위)
    if (UWorldFactoryManager* FactoryMgr = GetGameInstance()->GetSubsystem<UWorldFactoryManager>())
    {
        FactoryMgr->SerializeForSave(SaveGameInstance->GameData.WorldMap_FactoryData);
        int32 TotalLines = 0;
        for (const auto& Pair : SaveGameInstance->GameData.WorldMap_FactoryData)
        {
            TotalLines += Pair.Value.ActiveLines.Num();
        }
        UE_LOG(LogTemp, Log, TEXT("[SaveLoadManager] Saved WorldFactory: %d countries, %d lines"),
            SaveGameInstance->GameData.WorldMap_FactoryData.Num(), TotalLines);
    }

    // TradeOrderManager 데이터 저장 (활성 주문서)
    if (UTradeOrderManager* TradeMgr = GetGameInstance()->GetSubsystem<UTradeOrderManager>())
    {
        TradeMgr->SerializeForSave(
            SaveGameInstance->GameData.TradeOrders_Active,
            SaveGameInstance->GameData.TradeOrders_NextOrderId,
            SaveGameInstance->GameData.TradeOrders_ComboCount);
        UE_LOG(LogTemp, Log, TEXT("[SaveLoadManager] Saved TradeOrders: %d active"),
            SaveGameInstance->GameData.TradeOrders_Active.Num());
    }

    if (const UEmployeeEquipmentManagerSubsystem* EquipmentMgr = GetGameInstance()->GetSubsystem<UEmployeeEquipmentManagerSubsystem>())
        SaveGameInstance->GameData.EmployeeEquipmentState = EquipmentMgr->GetState();
    // 세션 열기 저널·미동기 초는 서브시스템이 런타임 정본이다 ― 열기 전·적용 직후 저장이 그 순간 값을 그대로 담아야 한다
    if (const UPlayerSessionSubsystem* Session = GetGameInstance()->GetSubsystem<UPlayerSessionSubsystem>())
    {
        SaveGameInstance->GameData.PendingSessionOpen = Session->GetPendingOpenJournal();
        SaveGameInstance->GameData.UnsyncedOnlineSeconds = Session->GetUnsyncedOnlineSeconds();
    }
    if (CurrentGameInst)
    {
        CurrentGameInst->CopyAwayFactoryProductionFractions(SaveGameInstance->GameData.FactoryData);
    }
    // 수집용 임시 객체는 여기서 버려지므로 복사 대신 옮긴다
    OutSnapshot = MoveTemp(SaveGameInstance->GameData);
    return true;
}

void USaveLoadManager::LockSavesForDevMode()
{
    if (bDevModeSaveLocked) return;
    bDevModeSaveLocked = true;

    // 이미 예약된 지연 저장은 그대로 둔다 — 발화 시점의 PersistSnapshot 이 잠금을 보고 캐시만 갱신한다.
    UE_LOG(LogTemp, Warning, TEXT("[SaveLoadManager] DevMode — 이 세션의 세이브를 봉인했다 (앱 재시작 시 해제)"));
}

bool USaveLoadManager::PersistSnapshot(const FGameSaveData& Candidate)
{
    if (bSaveSuppressed || !bInitialLoadComplete) return false;
    const UCGGameInstance* CurrentGameInst = Cast<UCGGameInstance>(GetGameInstance());
    if (CurrentGameInst && CurrentGameInst->IsVisitMode()) return false;
    // 캐시 객체를 교체하면 저장 경계 너머로 GetCurrentSaveData() 포인터를 들고 있던 호출부가 고아에 쓴다.
    USaveGame_GameData* SaveGameInstance = CachedSaveData ? CachedSaveData : NewObject<USaveGame_GameData>(this);
    const FString ActiveSlot = GetActiveSaveSlotName();

    // 방금 스냅샷을 확정했으므로 대기 중인 지연 저장은 불필요 — 해제해 중복 수집/디스크 쓰기를 막는다
    // Deinitialize 의 마지막 저장에서도 불린다 ― GameInstance 가 먼저 파괴된 경로는 CGTimer::GetLive 가 거른다
    const auto ClearPendingDeferredSave = [this]()
    {
        if (FTimerManager* Timers = CGTimer::GetLive(GetGameInstance()))
        {
            Timers->ClearTimer(DeferredSaveTimerHandle);
        }
    };

    // DevMode 치트 — 디스크는 건너뛰고 세션 캐시만 갱신한 뒤 성공으로 돌려준다. 이 캐시가 세션의 진실이라
    // 맵 전환 로드(LoadGameData)도 디스크 대신 이걸 읽는다. false 를 주면 호출부가 "저장 실패" 롤백 경로를
    // 타서 장비 장착/미션 완료 같은 인메모리 커밋까지 되돌아간다(세션 플레이가 망가짐).
    // 계정 전환 정지·귀속 보류도 같은 방식이다 ― 디스크에는 남의 계정 진행도, 바뀌는 도중의 진행도 쓰지 않는다
    if (bDevModeSaveLocked || bAccountSwitchFrozen || bOwnershipHeld)
    {
        SaveGameInstance->GameData = Candidate;
        SaveGameInstance->SaveSlotName = ActiveSlot;
        CachedSaveData = SaveGameInstance;
        ClearPendingDeferredSave();
        return true;
    }

    // 후보를 한 번만 복사해 캐시와 맞바꾼다 ― 맞바꾼 뒤 PreviousData 에는 실패 때 되돌릴 이전 값이 남는다.
    // 후보가 캐시 자신을 가리켜도 사본을 먼저 뜨므로 안전하다.
    FGameSaveData PreviousData = Candidate;
    Swap(SaveGameInstance->GameData, PreviousData);
    const FString PreviousSlot = SaveGameInstance->SaveSlotName;
    SaveGameInstance->SaveSlotName = ActiveSlot;
    if (UCGDevSettings::IsOfflineMode())
    {
        SaveGameInstance->GameData.OfflineLastSaveUtc = FDateTime::UtcNow();
    }
    else
    {
        // 주인이 확정됐으면 매 저장에 표시한다(설계 §6.1). 미확정(표시 없음)이면 세이브의 값을 그대로 둔다
        if (!ConfirmedOwnerPid.IsEmpty())
        {
            SaveGameInstance->GameData.OwnerPid = ConfirmedOwnerPid;
        }
        ApplyPendingCloudGeneration(SaveGameInstance->GameData);
    }
    bool bSuccess = UGameplayStatics::SaveGameToSlot(SaveGameInstance, ActiveSlot, 0);

    // 저장 성공 시 캐시 유지 (다른 시스템이 수정한 데이터 보존)
    if (bSuccess)
    {
        CachedSaveData = SaveGameInstance;
        UE_LOG(LogTemp, Warning, TEXT("[SaveLoadManager] Game saved successfully!"));
        ClearPendingDeferredSave();

        // 대기 세대가 디스크에 실렸다 ― 이제부터는 디스크·캐시 값이 정본이다
        bHasPendingCloudGeneration = false;
        // 전환으로 갈아 끼운 슬롯이 새 주인 표시·세대와 함께 디스크에 실렸다 ― 이제 전환 기록을 지워도 다음 부팅이 같은 상태를 읽는다
        if (bClearSwitchRecordAfterSave)
        {
            bClearSwitchRecordAfterSave = false;
            if (UFirebaseAuthSubsystem* Auth = GetGameInstance()->GetSubsystem<UFirebaseAuthSubsystem>())
            {
                Auth->ClearAppliedSwitchRecord();
            }
        }

        if (!UCGDevSettings::IsOfflineMode())
        {
            OnSaveCommittedToDisk.Broadcast();
        }
    }
    else
    {
        SaveGameInstance->GameData = MoveTemp(PreviousData);
        SaveGameInstance->SaveSlotName = PreviousSlot;
        UE_LOG(LogTemp, Error, TEXT("[SaveLoadManager] Failed to save game!"));
    }

    return bSuccess;
}

bool USaveLoadManager::CommitEquipmentSnapshot(const FGameSaveData& Candidate)
{
    return CommitEquipmentSnapshot(Candidate, []() {}, []() {});
}

void USaveLoadManager::PublishPersistedSnapshot()
{
    if (bLeaderboardUploadSuppressed) return;
    // 도시 스냅샷은 전체 상태 적용 후 공개하며 기존 60초 쓰로틀을 유지한다.
    if (URankingManagerSubsystem* RankingMgr = GetGameInstance()->GetSubsystem<URankingManagerSubsystem>())
        RankingMgr->UploadCitySnapshot();
}

bool USaveLoadManager::CommitEquipmentSnapshot(const FGameSaveData& Candidate, TFunctionRef<void()> ApplyEmployeeState, TFunctionRef<void()> PublishEmployeeChanges)
{
    if (!CanCommitEquipmentTransaction()) return false;
    UResourceItemManager* ResourceMgr = GetGameInstance()->GetSubsystem<UResourceItemManager>();
    UItemInventoryManager* ItemMgr = GetGameInstance()->GetSubsystem<UItemInventoryManager>();
    UShopManagerSubsystem* ShopMgr = GetGameInstance()->GetSubsystem<UShopManagerSubsystem>();
    UEmployeeEquipmentManagerSubsystem* EquipmentMgr = GetGameInstance()->GetSubsystem<UEmployeeEquipmentManagerSubsystem>();
    if (!ResourceMgr || !ItemMgr || !ShopMgr || !EquipmentMgr) return false;
    const TMap<EResourceType, int64> OldResources = ResourceMgr->GetAllResources();
    const TMap<EItemType, int32> OldItems = ItemMgr->GetAllItems();
    return EmployeeEquipmentRules::CommitCandidate(bSnapshotCommitInProgress, Candidate,
        [this](const FGameSaveData& Snapshot) { return PersistSnapshot(Snapshot); },
        [ResourceMgr, ItemMgr, ShopMgr, EquipmentMgr, ApplyEmployeeState](const FGameSaveData& Snapshot)
        {
            ResourceMgr->SetAllResources(Snapshot.ResourceBank, false);
            ItemMgr->SetAllItems(Snapshot.ItemInventory, false);
            ShopMgr->SetShopData(Snapshot.ShopSaveData);
            EquipmentMgr->RestoreState(Snapshot.EmployeeEquipmentState);
            ApplyEmployeeState();
        },
        [this, ResourceMgr, ItemMgr, ShopMgr, &OldResources, &OldItems, PublishEmployeeChanges](const FGameSaveData& Snapshot)
        {
            PublishEmployeeChanges();
            for (const auto& Pair : Snapshot.ResourceBank)
                if (OldResources.FindRef(Pair.Key) != Pair.Value) ResourceMgr->OnResourceChanged.Broadcast(Pair.Key, Pair.Value);
            for (const auto& Pair : Snapshot.ItemInventory)
                if (OldItems.FindRef(Pair.Key) != Pair.Value) ItemMgr->OnItemChanged.Broadcast(Pair.Key, Pair.Value, Pair.Value - OldItems.FindRef(Pair.Key));
            ShopMgr->OnShopStockChanged.Broadcast();
            PublishPersistedSnapshot();
        });
}

void USaveLoadManager::RequestDeferredSave()
{
    // 다른 서브시스템의 Deinitialize 에서도 불린다 ― 월드가 없거나 GameInstance 가 먼저 파괴됐으면 예약하지 않는다
    UWorld* World = GetGameInstance() ? GetGameInstance()->GetWorld() : nullptr;
    FTimerManager* LiveTimers = CGTimer::GetLive(World);
    if (!LiveTimers)
    {
        return;
    }

    // 스로틀: 이미 대기 중이면 유지 — 디바운스(매번 리셋)면 홀드 연타 중 저장이 무한 연기됨
    FTimerManager& TimerMgr = *LiveTimers;
    if (TimerMgr.IsTimerActive(DeferredSaveTimerHandle))
    {
        return;
    }

    TimerMgr.SetTimer(DeferredSaveTimerHandle, this, &USaveLoadManager::OnDeferredSaveTimer, DeferredSaveDelaySeconds, false);
}

void USaveLoadManager::OnDeferredSaveTimer()
{
    SaveGameData();
}

void USaveLoadManager::WipeAllSaveData()
{
    const bool bSlotDeleted = UGameplayStatics::DeleteGameInSlot(GetActiveSaveSlotName(), 0);

    // 초상화는 세이브와 같은 EmployeeID 공간을 쓴다 — 한쪽만 지우면 얼굴이 다음 플레이어에게 상속된다.
    const FString PortraitDir = FPaths::ProjectSavedDir() / UCGDevSettings::GetPortraitFolderName();
    const bool bPortraitsDeleted = IFileManager::Get().DeleteDirectory(*PortraitDir, false, true);

    UE_LOG(LogTemp, Warning, TEXT("[SaveLoadManager] 세이브 전체 삭제 — 슬롯:%s 초상화:%s (%s)"),
        bSlotDeleted ? TEXT("삭제됨") : TEXT("없음"),
        bPortraitsDeleted ? TEXT("삭제됨") : TEXT("없음"),
        *PortraitDir);
}

bool USaveLoadManager::LoadGameData()
{
    USaveGame_GameData* LoadGameInstance = nullptr;
    if (bDevModeSaveLocked && CachedSaveData)
    {
        // DevMode 세션은 디스크에 쓰지 않아 디스크는 DevMode 이전 상태다. 다시 읽으면 맵을 옮길 때마다
        // 자원·HQ·건설·미션이 되돌아가므로, 저장이 갱신해 온 세션 캐시를 디스크 대신 복원 원본으로 쓴다.
        // 디스크 로드처럼 새 인스턴스로 복사한다 — 복원 도중의 저장이 캐시를 다시 써도 아래에서 쥔 포인터가 살아 있게.
        LoadGameInstance = NewObject<USaveGame_GameData>(this);
        LoadGameInstance->GameData = CachedSaveData->GameData;
        LoadGameInstance->SaveSlotName = CachedSaveData->SaveSlotName;
        UE_LOG(LogTemp, Warning, TEXT("[SaveLoadManager] DevMode — 디스크 대신 세션 캐시에서 복원"));
    }
    else
    {
        const FString LoadSlot = GetActiveSaveSlotName();
        // 백업을 받는 중인 전환은 슬롯을 읽지 않는다 ― 지금 슬롯은 떠나는 계정의 진행이다(설계 §6.4). 저장은 이미 막혀 있다
        if (bSlotReadBlocked || !UGameplayStatics::DoesSaveGameExist(LoadSlot, 0))
        {
            // 저장 없는 첫 실행도 OnGameDataLoaded broadcast — Dev 빌드 자동 시나리오 적용
            // (ResourceItemManager.HandleGameDataLoaded 가 Rich/Default 등 즉시 세팅하도록).
            UE_LOG(LogTemp, Log, TEXT("[SaveLoadManager] No save file - broadcasting OnGameDataLoaded with empty state"));
            OnGameDataLoaded.Broadcast();
            // 신규 게임 — 복원 브로드캐스트(미션 M1 시작 등) 이후부터 저장 허용
            bInitialLoadComplete = true;
            bLocalOfflineGainsSettledAfterLoad = true;
            if (UManufacturingDevelopmentManager* Development = GetGameInstance()->GetSubsystem<UManufacturingDevelopmentManager>()) Development->ResetAfterLoad();
            return false;
        }

        LoadGameInstance = Cast<USaveGame_GameData>(UGameplayStatics::LoadGameFromSlot(LoadSlot, 0));
        if (!LoadGameInstance)
        {
            // 로드 실패도 broadcast (자동 시나리오 보장)
            OnGameDataLoaded.Broadcast();
            // 로드 실패 = 빈 상태로 진행 — 이후 저장 허용
            bInitialLoadComplete = true;
            bLocalOfflineGainsSettledAfterLoad = true;
            if (UManufacturingDevelopmentManager* Development = GetGameInstance()->GetSubsystem<UManufacturingDevelopmentManager>()) Development->ResetAfterLoad();
            return false;
        }
    }

    // 아래 복원·방송·후속 로드가 끝날 때까지 저장 요청은 지연 저장으로 돌린다(맵 전환 로드도 포함)
    bRestoringLoad = true;

    // EmployeeManager에 NextEmployeeID만 복원 (전역 관리)
    // 직원 목록은 건물별로 FOfficeSaveData에서 로드됨
    UEmployeeManager* EmployeeManager = GetGameInstance()->GetSubsystem<UEmployeeManager>();
    if (EmployeeManager)
    {
        EmployeeManager->SetNextInstanceID(LoadGameInstance->GameData.NextEmployeeID);

        // NextEmployeeID 무결성 검증: OfficeDataMap 전체의 최대 ID와 대조
        int32 MaxEmployeeID = 0;
        for (const auto& Pair : LoadGameInstance->GameData.OfficeDataMap)
        {
            for (const FEmployeeInstance& Emp : Pair.Value.EmployeeList)
            {
                if (Emp.EmployeeID > MaxEmployeeID)
                {
                    MaxEmployeeID = Emp.EmployeeID;
                }
            }
        }

        int32 SavedNextID = LoadGameInstance->GameData.NextEmployeeID;
        int32 RequiredNextID = MaxEmployeeID + 1;
        if (RequiredNextID > SavedNextID)
        {
            EmployeeManager->SetNextInstanceID(RequiredNextID);
            UE_LOG(LogTemp, Warning,
                TEXT("[SaveLoadManager] NextEmployeeID corrected: saved %d -> %d (max existing ID: %d)"),
                SavedNextID, RequiredNextID, MaxEmployeeID);
        }
    }

    // ResourceItemManager에 데이터 설정
    UResourceItemManager* ResourceManager = GetGameInstance()->GetSubsystem<UResourceItemManager>();
    if (ResourceManager)
    {
        UE_LOG(LogTemp, Warning, TEXT("[SaveLoadManager] ResourceBank in save: Num=%d"),
            LoadGameInstance->GameData.ResourceBank.Num());

        // ResourceBank가 비어있지 않을 때만 로드 (비어있으면 초기값 유지)
        if (LoadGameInstance->GameData.ResourceBank.Num() > 0)
        {
            for (const auto& Pair : LoadGameInstance->GameData.ResourceBank)
            {
                UE_LOG(LogTemp, Warning, TEXT("[SaveLoadManager] Loading Resource: Type=%d, Amount=%lld"),
                    (int32)Pair.Key, Pair.Value);
            }
            ResourceManager->SetAllResources(LoadGameInstance->GameData.ResourceBank);
            UE_LOG(LogTemp, Log, TEXT("[SaveLoadManager] Loaded %d resources from save"),
                LoadGameInstance->GameData.ResourceBank.Num());
        }
        else
        {
            UE_LOG(LogTemp, Warning, TEXT("[SaveLoadManager] ResourceBank is empty in save file, keeping initial values"));
        }
    }

    // NextBuildingIndex 복원 (CGGameInstance에 설정)
    UCGGameInstance* GameInst = Cast<UCGGameInstance>(GetGameInstance());
    if (GameInst)
    {
        GameInst->SetNextBuildingIndex(LoadGameInstance->GameData.NextBuildingIndex);
        UE_LOG(LogTemp, Log, TEXT("[SaveLoadManager] Loaded NextBuildingIndex: %d"),
            LoadGameInstance->GameData.NextBuildingIndex);
    }

    // ItemInventoryManager에 아이템 데이터 설정
    UItemInventoryManager* ItemInvMgr = GetGameInstance()->GetSubsystem<UItemInventoryManager>();
    if (ItemInvMgr && LoadGameInstance->GameData.ItemInventory.Num() > 0)
    {
        ItemInvMgr->SetAllItems(LoadGameInstance->GameData.ItemInventory);
        UE_LOG(LogTemp, Log, TEXT("[SaveLoadManager] Loaded ItemInventory: %d types"),
            LoadGameInstance->GameData.ItemInventory.Num());
    }

    // RecruitmentManagerSubsystem에 오피스 채용 + 가챠 데이터 설정
    URecruitmentManagerSubsystem* RecruitmentMgr = GetGameInstance()->GetSubsystem<URecruitmentManagerSubsystem>();
    if (RecruitmentMgr)
    {
        if (LoadGameInstance->GameData.OfficeRecruitmentMap.Num() > 0)
        {
            RecruitmentMgr->SetOfficeRecruitmentMap(LoadGameInstance->GameData.OfficeRecruitmentMap);
            UE_LOG(LogTemp, Log, TEXT("[SaveLoadManager] Loaded OfficeRecruitmentMap: %d entries"),
                LoadGameInstance->GameData.OfficeRecruitmentMap.Num());
        }

        RecruitmentMgr->SetGachaData(LoadGameInstance->GameData.GachaRecruitmentData);
        UE_LOG(LogTemp, Log, TEXT("[SaveLoadManager] Loaded GachaData: AdvPity=%d, PremPity=%d, Mileage=%d"),
            LoadGameInstance->GameData.GachaRecruitmentData.AdvancedPity.PullsSinceLastGuaranteed,
            LoadGameInstance->GameData.GachaRecruitmentData.PremiumPity.PullsSinceLastGuaranteed,
            LoadGameInstance->GameData.GachaRecruitmentData.Mileage.CurrentPoints);
    }

    // ShopManagerSubsystem에 상점 구매 상태 설정 (평구조체 — 무조건 복원)
    if (UShopManagerSubsystem* ShopMgr = GetGameInstance()->GetSubsystem<UShopManagerSubsystem>())
    {
        ShopMgr->SetShopData(LoadGameInstance->GameData.ShopSaveData);
    }

    // QuestSubsystem 원장 복원 — 롤오버는 OnGameDataLoaded 에서 QuestSubsystem 이 스스로 한다
    if (UQuestSubsystem* QuestMgr = GetGameInstance()->GetSubsystem<UQuestSubsystem>())
    {
        QuestMgr->SetQuestData(LoadGameInstance->GameData.QuestSaveData);
    }

    // AttendanceSubsystem 출석 이력 복원 (평구조체 — 무조건 복원)
    if (UAttendanceSubsystem* AttendMgr = GetGameInstance()->GetSubsystem<UAttendanceSubsystem>())
    {
        AttendMgr->SetAttendanceData(LoadGameInstance->GameData.AttendanceSaveData);
    }
    if (USideContentSubsystem* SideMgr = GetGameInstance()->GetSubsystem<USideContentSubsystem>())
    {
        SideMgr->SetSideContentData(LoadGameInstance->GameData.SideContentSaveData);
    }

    // MailboxSubsystem 우편함 복원 — 만료 정리는 OnGameDataLoaded 에서 우편함이 스스로 한다
    if (UMailboxSubsystem* MailMgr = GetGameInstance()->GetSubsystem<UMailboxSubsystem>())
    {
        MailMgr->SetMailboxData(LoadGameInstance->GameData.MailboxSaveData);
    }

    // LiveOpsSubsystem 복원 — 활성 판정·종료 회수는 OnGameDataLoaded 에서 라이브옵스가 스스로 한다
    if (ULiveOpsSubsystem* LiveOpsMgr = GetGameInstance()->GetSubsystem<ULiveOpsSubsystem>())
    {
        LiveOpsMgr->SetLiveOpsData(LoadGameInstance->GameData.LiveOpsSaveData);
    }
    if (UUIManagerSubsystem* EntryUI = GetGameInstance()->GetSubsystem<UUIManagerSubsystem>())
    {
        EntryUI->SetEntryPopupData(LoadGameInstance->GameData.EntryPopupSaveData);
    }

    // BuildingTraitManager에 글로벌 특성 인벤토리 설정
    UBuildingTraitManagerSubsystem* TraitMgr = GetGameInstance()->GetSubsystem<UBuildingTraitManagerSubsystem>();
    if (TraitMgr)
    {
        TraitMgr->SetInventory(LoadGameInstance->GameData.BuildingTraitInventory);
        UE_LOG(LogTemp, Log, TEXT("[SaveLoadManager] Loaded BuildingTraitInventory: %d traits owned, %d encyclopedia, mileage=%d"),
            LoadGameInstance->GameData.BuildingTraitInventory.OwnedTraits.Num(),
            LoadGameInstance->GameData.BuildingTraitInventory.EncyclopediaUnlocked.Num(),
            LoadGameInstance->GameData.BuildingTraitInventory.GachaData.MileagePoints);
    }

    // BuildingSkinManager 에 스킨 가챠 천장/마일리지 설정
    UBuildingSkinManagerSubsystem* SkinMgr = GetGameInstance()->GetSubsystem<UBuildingSkinManagerSubsystem>();
    if (SkinMgr)
    {
        SkinMgr->SetInventory(LoadGameInstance->GameData.BuildingSkinGachaInventory);
    }

    // EntityManager에 데이터 설정 (MainMap에서만!)
    if (UWorld* World = GetWorld())
    {
        FString CurrentLevelName = World->GetMapName();

        // MainMap/GameLevel에서만 Entity 데이터 복원
        if (CurrentLevelName.Contains("MainMap") || CurrentLevelName.Contains("GameLevel"))
        {
            UEntityManager* EntityManager = World->GetSubsystem<UEntityManager>();
            if (EntityManager)
            {
                // 로드된 건물 데이터를 EntityManager에 설정
                EntityManager->SetBuildingsData(LoadGameInstance->GameData.Buildings);

                // 건설 레벨 복원
                EntityManager->SetUnlockedConstructionLevel(LoadGameInstance->GameData.UnlockedConstructionLevel);

                // EntityManager가 데이터 복원 처리
                EntityManager->RestoreEntityDataFromLoad();

                UE_LOG(LogTemp, Log, TEXT("[SaveLoadManager] LoadGameData - Buildings: %d, ConstructionLevel: %d"),
                    LoadGameInstance->GameData.Buildings.Num(),
                    LoadGameInstance->GameData.UnlockedConstructionLevel);
            }

            // 도시 부지 소유 복원 — 부지 액터는 OnWorldBeginPlay 에서 이미 스폰됨(SpawnManager).
            // 로드된 OwnedPlotIds 로 소유 상태만 갱신한다(건물 복원과 동일 타이밍/맵 게이트).
            if (USpawnManager* SpawnManager = World->GetSubsystem<USpawnManager>())
            {
                SpawnManager->RestorePlotOwnership(LoadGameInstance->GameData.OwnedPlotIds);
                UE_LOG(LogTemp, Log, TEXT("[SaveLoadManager] LoadGameData - OwnedPlots: %d"),
                    LoadGameInstance->GameData.OwnedPlotIds.Num());

                // 부지 가격뷰는 온디맨드(미소유 부지 탭 시에만) — 소유 복원 시점에는 띄울 칩이 없다.
            }

            // MainMap에서도 모든 건물의 직원 데이터를 EmployeeManager에 로드
            if (EmployeeManager)
            {
                for (const auto& Pair : LoadGameInstance->GameData.OfficeDataMap)
                {
                    int32 BIdx = Pair.Key;
                    const FOfficeSaveData& OD = Pair.Value;
                    if (OD.EmployeeList.Num() > 0)
                    {
                        EmployeeManager->SetEmployeesForBuilding(BIdx, OD.EmployeeList);
                    }
                }
                UE_LOG(LogTemp, Log, TEXT("[SaveLoadManager] Loaded employees for all buildings on MainMap"));
            }

            // Factory 데이터 복원 (MainMap에서만)
            for (TActorIterator<ABrickFactory> It(World); It; ++It)
            {
                ABrickFactory* Factory = *It;
                if (Factory)
                {
                    // Factory ID를 키로 저장된 데이터 찾기
                    FFactorySaveData* FoundData = LoadGameInstance->GameData.FactoryData.Find(Factory->GetFactoryData().FactoryID);
                    if (FoundData)
                    {
                        Factory->SetFactoryData(*FoundData);
                        UE_LOG(LogTemp, Log, TEXT("[SaveLoadManager] Loaded Factory: %s"), *FoundData->FactoryID.ToString());
                    }
                }
            }
        }
        else
        {
            UE_LOG(LogTemp, Log, TEXT("[SaveLoadManager] Skipping Entity restore in %s (not MainMap)"), *CurrentLevelName);
        }

        // OfficeMap에서 Office 데이터 복원
        if (CurrentLevelName.Contains("OfficeMap"))
        {
            // 현재 관리 중인 건물 Index 가져오기 (위에서 선언한 GameInst 재사용)
            int32 ManagedBuildingIndex = GameInst ? GameInst->GetCurrentManagedBuildingIndex() : -1;

            UE_LOG(LogTemp, Warning, TEXT("[SaveLoadManager] OfficeMap detected - ManagedBuildingIndex: %d"), ManagedBuildingIndex);
            UE_LOG(LogTemp, Warning, TEXT("[SaveLoadManager] OfficeDataMap count: %d"), LoadGameInstance->GameData.OfficeDataMap.Num());

            if (ManagedBuildingIndex < 0)
            {
                UE_LOG(LogTemp, Warning, TEXT("[SaveLoadManager] OfficeMap load skipped - No managed building index"));
            }
            else
            {
                // OfficeDataMap에서 해당 건물의 Office 데이터 찾기
                FOfficeSaveData* OfficeData = LoadGameInstance->GameData.OfficeDataMap.Find(ManagedBuildingIndex);

                if (OfficeData)
                {
                    // 스타터 프리셋 2단계: Pending이면 데코/바닥타일 데이터를 부풀린 뒤 아래 기존 복원기에 맡김
                    if (!OfficeData->PendingStarterPreset.IsNone())
                    {
                        ECompanyType BuildingCompanyType = ECompanyType::None;
                        for (const FBuildingEntitySaveData& Building : LoadGameInstance->GameData.Buildings)
                        {
                            if (Building.BuildingIndex == ManagedBuildingIndex)
                            {
                                BuildingCompanyType = Building.BuildingData.CompanyType;
                                break;
                            }
                        }
                        if (UOfficeManager* PresetMgr = World->GetSubsystem<UOfficeManager>())
                        {
                            PresetMgr->ApplyStarterPresetToData(*OfficeData, BuildingCompanyType);
                        }
                    }

                    UE_LOG(LogTemp, Warning, TEXT("[SaveLoadManager] Found OfficeData for Building %d: TileX=%d, TileY=%d"),
                        ManagedBuildingIndex, OfficeData->TileCountX, OfficeData->TileCountY);

                    // Office 확장/타일 데이터 복원
                    AOfficeInterior* OfficeInterior = Cast<AOfficeInterior>(
                        UGameplayStatics::GetActorOfClass(World, AOfficeInterior::StaticClass()));
                    if (OfficeInterior)
                    {
                        UE_LOG(LogTemp, Warning, TEXT("[SaveLoadManager] OfficeInterior found, calling ApplyOfficeSaveData..."));
                        OfficeInterior->ApplyOfficeSaveData(*OfficeData);
                        UE_LOG(LogTemp, Warning, TEXT("[SaveLoadManager] ApplyOfficeSaveData completed"));
                    }
                    else
                    {
                        UE_LOG(LogTemp, Error, TEXT("[SaveLoadManager] OfficeInterior NOT FOUND in level!"));
                    }

                    // Decoration + Workstation 데이터 복원 (OfficeManager에서 통합 관리)
                    if (UOfficeManager* OfficeMgr = World->GetSubsystem<UOfficeManager>())
                    {
                        OfficeMgr->ApplyOfficeSaveData(*OfficeData);
                    }

                    // StageProgress 데이터 복원 (WorldSubsystem이므로 World에서 가져옴)
                    // bStageInProgress는 저장하지 않음 - 로드 후 사용자가 수동으로 시작
                    if (UOfficeStageProgressManager* StageMgr = World->GetSubsystem<UOfficeStageProgressManager>())
                    {
                        StageMgr->SetProgressData(OfficeData->StageProgress);
                        UE_LOG(LogTemp, Log, TEXT("[SaveLoadManager] Loaded StageProgress: Step=%d"),
                            OfficeData->StageProgress.CurrentStep);
                    }

                    // 직원 데이터 복원 (건물별 로드)
                    if (EmployeeManager)
                    {
                        EmployeeManager->SetEmployeesForBuilding(ManagedBuildingIndex, OfficeData->EmployeeList);
                        UE_LOG(LogTemp, Log, TEXT("[SaveLoadManager] Loaded Employees for Building %d: Count=%d"),
                            ManagedBuildingIndex, OfficeData->EmployeeList.Num());
                    }

                    UE_LOG(LogTemp, Log, TEXT("[SaveLoadManager] LoadGameData - Office data for Building %d: TileX=%d, TileY=%d, Decorations=%d, Workstations=%d, Employees=%d"),
                        ManagedBuildingIndex,
                        OfficeData->TileCountX,
                        OfficeData->TileCountY,
                        OfficeData->PlacedDecorations.Num(),
                        OfficeData->OfficeWorkstations.Num(),
                        OfficeData->EmployeeList.Num());
                }
                else
                {
                    UE_LOG(LogTemp, Warning, TEXT("[SaveLoadManager] OfficeMap load - No OfficeData found for Building %d, resetting managers"), ManagedBuildingIndex);

                    // 새 건물이므로 StageProgressManager 초기화 (WorldSubsystem이므로 World에서 가져옴)
                    if (UOfficeStageProgressManager* StageMgr = World->GetSubsystem<UOfficeStageProgressManager>())
                    {
                        StageMgr->SetProgressData(FStageProgressData());
                        UE_LOG(LogTemp, Log, TEXT("[SaveLoadManager] Reset StageProgress for new building"));
                    }

                    // OfficeManager 초기화 — 프리셋 도입 후 신규 빌딩은 항상 OfficeData가 있으므로 이 분기는 구 세이브 전용
                    if (UOfficeManager* OfficeMgr = World->GetSubsystem<UOfficeManager>())
                    {
                        OfficeMgr->ApplyOfficeSaveData(FOfficeSaveData());
                        OfficeMgr->SpawnDefaultDecorations();
                    }

                    // 직원 목록 초기화 (새 건물)
                    if (EmployeeManager)
                    {
                        EmployeeManager->ClearEmployeesForBuilding(ManagedBuildingIndex);
                        UE_LOG(LogTemp, Log, TEXT("[SaveLoadManager] Cleared Employees for new Building %d"), ManagedBuildingIndex);
                    }
                }
            }
        }
    }

    // 방송 전에 캐시부터 세운다 — 구독자는 GetCurrentSaveData() 로 이 인스턴스를 읽고 써야 한다. 방송 뒤에 세우면
    // 이전 캐시(첫 로드면 디스크 재로드 사본)를 읽고, 방송 중 쓴 값은 교체와 함께 버려진다.
    // 다음 저장도 이 인스턴스를 재사용해야 런타임 매니저가 안 들고 있는 필드가 살아남는다.
    // 위 복원 구간보다 앞당기지 않는다: 거기서 쥔 OfficeData 포인터·OfficeDataMap 순회가 복원 중 저장(캐시 GameData 대입)에 무효화된다.
    CachedSaveData = LoadGameInstance;
    // 전환으로 복원한 세이브는 받은 백업의 세대를 이어받는다 ― 세이브 안의 값은 그 백업을 올린 기기가 업로드 전에 가졌던 세대다
    ApplyPendingCloudGeneration(LoadGameInstance->GameData);

    // 세션 저널·미동기 초는 프로세스 수명 동안 서브시스템이 쥔다 ― 맵 전환 로드가 진행 중 값을 저장본으로 되돌리지 않게 최초 로드에서만 넘긴다
    if (!bInitialLoadComplete)
    {
        if (UPlayerSessionSubsystem* Session = GetGameInstance()->GetSubsystem<UPlayerSessionSubsystem>())
        {
            Session->RestorePersistedState(LoadGameInstance->GameData.PendingSessionOpen, LoadGameInstance->GameData.UnsyncedOnlineSeconds);
        }
    }

    // 로드 완료 이벤트 발생
    UE_LOG(LogTemp, Warning, TEXT("[SaveLoadManager] Broadcasting OnGameDataLoaded event"));
    OnGameDataLoaded.Broadcast();

#if !UE_BUILD_SHIPPING
    // 디스크에서 세이브를 한 번 더 통째로 읽는 디버그 덤프 — 맵 전환마다 도므로 출시 빌드에서는 뺀다
    DebugPrintSaveData();
#endif

    // 로드 + 복원 브로드캐스트 완료 — 이 시점부터 저장 허용. (브로드캐스트 도중 핸들러가 저장을 시도해도
    // 위 게이트가 막아, 미션 복원 전 None 값이 디스크에 써지는 것을 차단한다.)
    bInitialLoadComplete = true;

    // Operation 복원 (이미 메모리에 있으면 스킵됨 - 레벨 전환 시 중복 로드 방지)
    if (UProjectOperationManager* OpMgr = GameInst->GetSubsystem<UProjectOperationManager>())
    {
        OpMgr->LoadAllOperationsFromSave();
        // PendingReport 는 OfficeDataMap 이 곧 런타임 저장소 — 별도 복원 불필요
    }

    // ProductionOrder 복원
    if (UProductionOrderManager* OrderMgr = GameInst->GetSubsystem<UProductionOrderManager>())
    {
        OrderMgr->LoadOrdersFromSave();
    }

    // WorldMapManager 복원 (완성품 창고)
    if (UWorldMapManager* WorldMapMgr = GameInst->GetSubsystem<UWorldMapManager>())
    {
        WorldMapMgr->LoadFromSave(
            LoadGameInstance->GameData.WorldMap_ProductInventory,
            LoadGameInstance->GameData.WorldMap_ProductGrades);
        UE_LOG(LogTemp, Log, TEXT("[SaveLoadManager] Loaded WorldMap: Products=%d"),
            LoadGameInstance->GameData.WorldMap_ProductInventory.Num());
    }

    // CountryMarketManager 복원 (수요 게이지) — 오프라인 회복은 세션 OnOfflineGainsRequested 가 별도로 트리거
    if (UCountryMarketManager* MarketMgr = GameInst->GetSubsystem<UCountryMarketManager>())
    {
        MarketMgr->LoadStates(LoadGameInstance->GameData.WorldMap_CountryMarketStates);
        UE_LOG(LogTemp, Log, TEXT("[SaveLoadManager] Loaded CountryMarketStates: %d cells"),
            LoadGameInstance->GameData.WorldMap_CountryMarketStates.Num());
    }

    // MineManager (신규 채광 시스템) 복원 — 오프라인 catchup 은 세션 OnOfflineGainsRequested 가 별도로 트리거
    if (UMineManager* MineMgr = GameInst->GetSubsystem<UMineManager>())
    {
        MineMgr->LoadFromSave(LoadGameInstance->GameData.WorldMap_MineData);
        UE_LOG(LogTemp, Log, TEXT("[SaveLoadManager] Loaded Mine: %d countries"),
            LoadGameInstance->GameData.WorldMap_MineData.Num());
    }

    // WorldFactoryManager 복원 — 오프라인 catchup 은 세션 OnOfflineGainsRequested 가 별도로 트리거 (12h 캡 + 0.2x 효율)
    if (UWorldFactoryManager* FactoryMgr = GameInst->GetSubsystem<UWorldFactoryManager>())
    {
        FactoryMgr->LoadFromSave(LoadGameInstance->GameData.WorldMap_FactoryData);
        int32 TotalLines = 0;
        for (const auto& Pair : LoadGameInstance->GameData.WorldMap_FactoryData)
        {
            TotalLines += Pair.Value.ActiveLines.Num();
        }
        UE_LOG(LogTemp, Log, TEXT("[SaveLoadManager] Loaded WorldFactory: %d countries, %d lines"),
            LoadGameInstance->GameData.WorldMap_FactoryData.Num(), TotalLines);
    }

    // TradeOrderManager 복원
    if (UTradeOrderManager* TradeMgr = GameInst->GetSubsystem<UTradeOrderManager>())
    {
        TradeMgr->LoadFromSave(
            LoadGameInstance->GameData.TradeOrders_Active,
            LoadGameInstance->GameData.TradeOrders_NextOrderId,
            LoadGameInstance->GameData.TradeOrders_ComboCount);
        UE_LOG(LogTemp, Log, TEXT("[SaveLoadManager] Loaded TradeOrders: %d active"),
            LoadGameInstance->GameData.TradeOrders_Active.Num());
    }

    // 경제 시계는 라인·주문 기록이 복원된 뒤 이어 붙인다 ― 서버 시각을 이미 받았으면 드러난 공백만큼 방금 복원한 기록을 옮긴다
    if (UGameClockSubsystem* EconomyClock = GameInst->GetSubsystem<UGameClockSubsystem>())
    {
        EconomyClock->RestoreEconomyClock(LoadGameInstance->GameData.EconomyClockUtc);
    }

    bRestoringLoad = false;

    // 복원 중 시총 세팅에서 건너뛴 호칭 승격 판정 — 사무실에서 늘어난 프로젝트 수처럼 시총 밖 조건이 채워졌으면
    // 복원이 끝난 지금(새 캐시·새 월드 기준) 승격하고 저장한다
    while (TryPromoteTitle())
    {
    }

    if (UCGDevSettings::IsOfflineMode() && !bLocalOfflineGainsSettledAfterLoad)
    {
        bLocalOfflineGainsSettledAfterLoad = true;
        PendingLocalOfflineLastSaveUtc = LoadGameInstance->GameData.OfflineLastSaveUtc;
        GetGameInstance()->GetTimerManager().SetTimerForNextTick(
            FTimerDelegate::CreateUObject(this, &USaveLoadManager::SettleLocalOfflineGains));
    }

    if (UManufacturingDevelopmentManager* Development = GetGameInstance()->GetSubsystem<UManufacturingDevelopmentManager>()) Development->ResetAfterLoad();
    return true;
}

USaveGame_GameData* USaveLoadManager::GetCurrentSaveData()
{
    // 캐시가 없으면 로드 ― 백업을 받는 중인 전환이면 떠나는 계정의 슬롯을 읽지 않는다
    if (!CachedSaveData && !bSlotReadBlocked)
    {
        const FString ExistingSlot = GetActiveSaveSlotName();
        if (UGameplayStatics::DoesSaveGameExist(ExistingSlot, 0))
        {
            CachedSaveData = Cast<USaveGame_GameData>(
                UGameplayStatics::LoadGameFromSlot(ExistingSlot, 0));

            if (CachedSaveData)
            {
                UE_LOG(LogTemp, Log, TEXT("[SaveLoadManager] Save data loaded and cached"));
            }
        }
        else
        {
            UE_LOG(LogTemp, Warning, TEXT("[SaveLoadManager] No save file exists"));
        }
    }

    return CachedSaveData;
}

void USaveLoadManager::InvalidateCache()
{
    CachedSaveData = nullptr;
    UE_LOG(LogTemp, Log, TEXT("[SaveLoadManager] Cache invalidated"));
}

// ========== 계정 귀속 · 계정 전환 (Firebase 3단계 §6.1 · §6.4) ==========

FString USaveLoadManager::SlotFilePath(const FString& SlotName)
{
    // 기본 세이브 시스템(Windows·Android)의 슬롯 경로와 같다 ― 이름 바꾸기는 저장 API 가 없어 파일로 한다
    return FString::Printf(TEXT("%sSaveGames/%s.sav"), *FPaths::ProjectSavedDir(), *SlotName);
}

bool USaveLoadManager::MoveSlotFile(const FString& FromSlot, const FString& ToSlot) const
{
    const FString FromPath = SlotFilePath(FromSlot);
    if (!IFileManager::Get().FileExists(*FromPath))
    {
        return true;
    }
    return IFileManager::Get().Move(*SlotFilePath(ToSlot), *FromPath, /*Replace=*/true, /*EvenIfReadOnly=*/true);
}

FString USaveLoadManager::ReadSlotOwnerPid(const FString& SlotName)
{
    if (!UGameplayStatics::DoesSaveGameExist(SlotName, 0))
    {
        return FString();
    }
    const USaveGame_GameData* SlotData = Cast<USaveGame_GameData>(UGameplayStatics::LoadGameFromSlot(SlotName, 0));
    return SlotData ? SlotData->GameData.OwnerPid : FString();
}

void USaveLoadManager::ApplyPendingCloudGeneration(FGameSaveData& Data) const
{
    if (bHasPendingCloudGeneration)
    {
        Data.CloudBaseGeneration = PendingCloudGeneration;
    }
}

void USaveLoadManager::ResolveOwnershipAtBoot()
{
    // 로컬 개발 모드 슬롯·저장이 봉인된 격리 캡처·게임 인스턴스가 아닌 자동화 하네스는 계정 귀속 대상이 아니다(슬롯 파일을 옮길 수 있다)
    if (UCGDevSettings::IsOfflineMode() || bSaveSuppressed || !Cast<UCGGameInstance>(GetGameInstance()))
    {
        return;
    }
    UFirebaseAuthSubsystem* Auth = GetGameInstance()->GetSubsystem<UFirebaseAuthSubsystem>();
    if (!Auth)
    {
        UE_LOG(LogTemp, Error, TEXT("[SaveLoadManager] 인증 서브시스템이 없어 세이브 귀속을 판정하지 못했다"));
        return;
    }
    const FAuthTokenRecord& Record = Auth->GetStoredRecord();
    const FString Slot = GetActiveSaveSlotName();
    const FString PrevSlot = PrevSlotName(Slot);
    const FString RestoreSlot = RestoreSlotName(Slot);

    // 1) 미완료 전환 ― 슬롯을 읽기 전에 처리한다
    const bool bSlotExists = UGameplayStatics::DoesSaveGameExist(Slot, 0);
    const FString SlotOwnerForSwitch = Record.Switch.IsActive() && Record.Switch.Stage == EAuthSwitchStage::Fresh && bSlotExists
        ? ReadSlotOwnerPid(Slot) : FString();
    const EAuthSwitchBootAction SwitchAction = FAuthRules::ResolveSwitchAtBoot(Record.Switch, Record.LastPid,
        UGameplayStatics::DoesSaveGameExist(RestoreSlot, 0), bSlotExists, SlotOwnerForSwitch);
    const FString ToPid = Record.Switch.ToPid;

    switch (SwitchAction)
    {
    case EAuthSwitchBootAction::Discard:
        UE_LOG(LogTemp, Error, TEXT("[FirebaseAuth] 전환 기록의 대상(%s)이 저장소 계정(%s)과 다르다 ― 기록을 버린다"),
            *FAuthRules::ShortPid(ToPid), *FAuthRules::ShortPid(Record.LastPid));
        Auth->ClearAppliedSwitchRecord();
        break;

    case EAuthSwitchBootAction::ResumeDownload:
        bSlotReadBlocked = true;
        bAccountSwitchFrozen = true;
        UE_LOG(LogTemp, Warning, TEXT("[FirebaseAuth] save owner hold owner=- pid=%s ― 계정 전환 마무리 중(백업 받기). 슬롯을 읽지 않고 저장을 막는다"),
            *FAuthRules::ShortPid(ToPid));
        return;

    case EAuthSwitchBootAction::ApplyStaged:
        if (!MoveSlotFile(Slot, PrevSlot) || !MoveSlotFile(RestoreSlot, Slot))
        {
            // 떠나는 계정의 진행을 새 계정 이름으로 쓰지 않는다 ― 이 실행은 슬롯을 읽지도 저장하지도 않는다
            bSlotReadBlocked = true;
            bAccountSwitchFrozen = true;
            UE_LOG(LogTemp, Error, TEXT("[FirebaseAuth] save owner restore fail pid=%s ― 슬롯 파일을 옮기지 못했다(다음 실행에서 다시)"),
                *FAuthRules::ShortPid(ToPid));
            return;
        }
        ConfirmedOwnerPid = ToPid;
        bHasPendingCloudGeneration = true;
        PendingCloudGeneration = Record.Switch.Generation;
        bClearSwitchRecordAfterSave = true;
        UE_LOG(LogTemp, Log, TEXT("[FirebaseAuth] save owner restore owner=%s pid=%s generation=%lld"),
            *FAuthRules::ShortPid(Record.Switch.FromPid), *FAuthRules::ShortPid(ToPid), Record.Switch.Generation);
        UE_LOG(LogTemp, Log, TEXT("[CloudSave] restore applied pid=%s"), *FAuthRules::ShortPid(ToPid));
        return;

    case EAuthSwitchBootAction::ApplyFresh:
        if (!MoveSlotFile(Slot, PrevSlot))
        {
            bSlotReadBlocked = true;
            bAccountSwitchFrozen = true;
            UE_LOG(LogTemp, Error, TEXT("[FirebaseAuth] save owner reset fail pid=%s ― 슬롯 파일을 옮기지 못했다(다음 실행에서 다시)"),
                *FAuthRules::ShortPid(ToPid));
            return;
        }
        ConfirmedOwnerPid = ToPid;
        bClearSwitchRecordAfterSave = true;
        UE_LOG(LogTemp, Log, TEXT("[FirebaseAuth] save owner reset owner=%s pid=%s ― 앞 진행은 %s 에 두고 새 게임"),
            *FAuthRules::ShortPid(Record.Switch.FromPid), *FAuthRules::ShortPid(ToPid), *PrevSlot);
        UE_LOG(LogTemp, Log, TEXT("[CloudSave] restore fresh pid=%s"), *FAuthRules::ShortPid(ToPid));
        return;

    case EAuthSwitchBootAction::AlreadyApplied:
        // 앞 부팅이 갈아 끼우고 첫 저장 전에 끝났다 ― 슬롯은 이미 새 계정 것이다
        ConfirmedOwnerPid = ToPid;
        if (Record.Switch.Stage == EAuthSwitchStage::Staged)
        {
            bHasPendingCloudGeneration = true;
            PendingCloudGeneration = Record.Switch.Generation;
        }
        bClearSwitchRecordAfterSave = true;
        UE_LOG(LogTemp, Log, TEXT("[FirebaseAuth] save owner keep owner=%s pid=%s ― 전환은 앞 실행에서 이미 적용됨"),
            *FAuthRules::ShortPid(ToPid), *FAuthRules::ShortPid(ToPid));
        return;

    default:
        break;
    }

    // 2) 첫 로드 판정 ― 여기서 슬롯을 캐시에 올린다(설정 매니저가 곧 같은 캐시를 읽는다)
    const USaveGame_GameData* Existing = GetCurrentSaveData();
    const FString OwnerPid = Existing ? Existing->GameData.OwnerPid : FString();
    switch (FAuthRules::ResolveFirstLoad(/*bSwitchDownloading=*/false, OwnerPid, Record.LastPid))
    {
    case ESaveOwnerFirstLoad::ReadOwned:
        ConfirmedOwnerPid = OwnerPid;
        UE_LOG(LogTemp, Log, TEXT("[FirebaseAuth] save owner keep owner=%s pid=%s"),
            *FAuthRules::ShortPid(OwnerPid), *FAuthRules::ShortPid(Record.LastPid));
        break;
    case ESaveOwnerFirstLoad::ReadAndHold:
        bOwnershipHeld = true;
        UE_LOG(LogTemp, Warning, TEXT("[FirebaseAuth] save owner hold owner=%s pid=%s ― 다른 계정 표시. 세션 응답까지 디스크 저장을 보류한다"),
            *FAuthRules::ShortPid(OwnerPid), Record.LastPid.IsEmpty() ? TEXT("-") : *FAuthRules::ShortPid(Record.LastPid));
        break;
    default:
        UE_LOG(LogTemp, Log, TEXT("[FirebaseAuth] save owner keep owner=- pid=%s ― 표시 없음(세션 응답 때 표시)"),
            Record.LastPid.IsEmpty() ? TEXT("-") : *FAuthRules::ShortPid(Record.LastPid));
        break;
    }
}

ESaveOwnerAtSession USaveLoadManager::ConfirmOwnerForSession(const FString& SessionPid, EAuthGuestOrigin Origin, bool bDeletionPending,
    FString& OutFromOwnerPid)
{
    OutFromOwnerPid.Reset();
    // 로컬 개발 모드·격리 캡처·백업 받는 중(인증 매니저가 전환을 마저 진행한다)은 판정하지 않는다
    if (UCGDevSettings::IsOfflineMode() || bSaveSuppressed || bSlotReadBlocked)
    {
        return ESaveOwnerAtSession::Keep;
    }

    USaveGame_GameData* SaveData = GetCurrentSaveData();
    const FString StoredOwner = SaveData ? SaveData->GameData.OwnerPid : FString();
    // 전환 적용·첫 로드에서 이미 확정한 주인이 있으면 그것이 기준이다
    const FString OwnerPid = ConfirmedOwnerPid.IsEmpty() ? StoredOwner : ConfirmedOwnerPid;
    const ESaveOwnerAtSession Verdict = FAuthRules::ResolveAtSession(OwnerPid, SessionPid, Origin, bDeletionPending);

    if (Verdict == ESaveOwnerAtSession::Reset)
    {
        // 남의 진행을 이 계정으로 저장·보고하지 않는다 ― 재시작이 전환 기록(Fresh)으로 슬롯을 비킨다
        OutFromOwnerPid = OwnerPid;
        bAccountSwitchFrozen = true;
        bOwnershipHeld = false;
        UE_LOG(LogTemp, Warning, TEXT("[FirebaseAuth] save owner reset owner=%s pid=%s ― 다른 계정의 진행. 저장을 멈추고 다시 시작한다"),
            *FAuthRules::ShortPid(OwnerPid), *FAuthRules::ShortPid(SessionPid));
        return Verdict;
    }

    ConfirmedOwnerPid = SessionPid;
    bOwnershipHeld = false;
    const TCHAR* VerdictName = Verdict == ESaveOwnerAtSession::Keep ? TEXT("keep")
        : (Verdict == ESaveOwnerAtSession::Bind ? TEXT("bind") : TEXT("rebind"));
    if (Verdict == ESaveOwnerAtSession::Rebind)
    {
        UE_LOG(LogTemp, Warning, TEXT("[FirebaseAuth] save owner rebind owner=%s pid=%s ― 토큰을 잃은 같은 기기의 진행을 새 계정에 잇는다(서버 상태는 새로 시작)"),
            *FAuthRules::ShortPid(OwnerPid), *FAuthRules::ShortPid(SessionPid));
    }
    else
    {
        UE_LOG(LogTemp, Log, TEXT("[FirebaseAuth] save owner %s owner=%s pid=%s"), VerdictName,
            OwnerPid.IsEmpty() ? TEXT("-") : *FAuthRules::ShortPid(OwnerPid), *FAuthRules::ShortPid(SessionPid));
    }
    // 클라우드 백업 세대는 pid 마다의 계보다 ― 새 pid 로 재표식한 진행은 그 계정의 백업(없음)부터 다시 잇는다
    if (Verdict == ESaveOwnerAtSession::Rebind && SaveData && SaveData->GameData.CloudBaseGeneration != 0)
    {
        SaveData->GameData.CloudBaseGeneration = 0;
        bHasPendingCloudGeneration = false;
    }
    // 표시는 다음 저장에 실린다 ― 로드 직후 저장 금지 함정 때문에 지금 바로 쓰지 않는다(지연 저장은 최초 로드 전이면 스스로 거른다)
    if (SaveData && !SaveData->GameData.OwnerPid.Equals(SessionPid, ESearchCase::CaseSensitive))
    {
        SaveData->GameData.OwnerPid = SessionPid;
        RequestDeferredSave();
    }
    return Verdict;
}

void USaveLoadManager::SetAccountSwitchFrozen(bool bFrozen)
{
    if (bAccountSwitchFrozen == bFrozen)
    {
        return;
    }
    bAccountSwitchFrozen = bFrozen;
    UE_LOG(LogTemp, Log, TEXT("[SaveLoadManager] 계정 전환 정지 %s"), bFrozen ? TEXT("시작 ― 디스크 저장을 멈춘다") : TEXT("해제"));
    if (!bFrozen)
    {
        // 정지 동안 캐시에만 쌓인 진행을 디스크에 싣는다
        RequestDeferredSave();
    }
}

bool USaveLoadManager::StageRestoreBytes(const TArray<uint8>& SaveBytes)
{
    ISaveGameSystem* SaveSystem = IPlatformFeaturesModule::Get().GetSaveGameSystem();
    const FString RestoreSlot = RestoreSlotName(GetActiveSaveSlotName());
    const bool bStaged = SaveSystem && SaveBytes.Num() > 0 && SaveSystem->SaveGame(false, *RestoreSlot, 0, SaveBytes);
    if (bStaged)
    {
        UE_LOG(LogTemp, Log, TEXT("[SaveLoadManager] 복원 슬롯 기록 bytes=%d slot=%s"), SaveBytes.Num(), *RestoreSlot);
    }
    else
    {
        UE_LOG(LogTemp, Error, TEXT("[SaveLoadManager] 복원 슬롯 기록 실패 bytes=%d slot=%s"), SaveBytes.Num(), *RestoreSlot);
    }
    return bStaged;
}

// ========== 클라우드 백업 (Firebase 3단계 §6.2 · §6.3) ==========

int64 USaveLoadManager::GetCloudBaseGeneration()
{
    if (bHasPendingCloudGeneration)
    {
        return PendingCloudGeneration;
    }
    const USaveGame_GameData* SaveData = GetCurrentSaveData();
    return SaveData ? SaveData->GameData.CloudBaseGeneration : 0;
}

void USaveLoadManager::SetCloudBaseGeneration(int64 Generation)
{
    if (UCGDevSettings::IsOfflineMode())
    {
        return;
    }
    if (GetCloudBaseGeneration() == Generation)
    {
        return;
    }
    // 대기 세대로도 둔다 ― 저장 전에 맵 전환 로드가 캐시를 디스크 값으로 바꿔도 로드·저장마다 이 값을 다시 싣는다
    bHasPendingCloudGeneration = true;
    PendingCloudGeneration = Generation;
    if (USaveGame_GameData* SaveData = GetCurrentSaveData())
    {
        SaveData->GameData.CloudBaseGeneration = Generation;
    }
    UE_LOG(LogTemp, Log, TEXT("[SaveLoadManager] 클라우드 세대 = %lld (다음 저장에 싣는다)"), Generation);
    RequestDeferredSave();
}

bool USaveLoadManager::ReadCommittedSlot(TArray<uint8>& OutBytes, int64& OutSavedAtUnix) const
{
    OutBytes.Reset();
    OutSavedAtUnix = 0;
    if (UCGDevSettings::IsOfflineMode())
    {
        return false;
    }
    ISaveGameSystem* SaveSystem = IPlatformFeaturesModule::Get().GetSaveGameSystem();
    const FString ActiveSlot = GetActiveSaveSlotName();
    if (!SaveSystem || !SaveSystem->DoesSaveGameExist(*ActiveSlot, 0))
    {
        return false;
    }
    // 시각을 먼저 읽는다 ― 그 사이 저장이 끼면 시각이 옛 값이라 「이 기기 업로드」 판정이 빗나갈 뿐(충돌 창으로 안전하게 떨어진다)
    OutSavedAtUnix = GetCommittedSlotSavedAtUnix();
    if (!SaveSystem->LoadGame(false, *ActiveSlot, 0, OutBytes) || OutBytes.Num() == 0)
    {
        OutBytes.Reset();
        OutSavedAtUnix = 0;
        UE_LOG(LogTemp, Error, TEXT("[SaveLoadManager] 커밋된 슬롯을 읽지 못했다 slot=%s"), *ActiveSlot);
        return false;
    }
    return true;
}

int64 USaveLoadManager::GetCommittedSlotSavedAtUnix() const
{
    if (UCGDevSettings::IsOfflineMode())
    {
        return 0;
    }
    const FDateTime Stamp = IFileManager::Get().GetTimeStamp(*SlotFilePath(GetActiveSaveSlotName()));
    return Stamp == FDateTime::MinValue() ? 0 : Stamp.ToUnixTimestamp();
}

void USaveLoadManager::DeleteLocalAccountData()
{
    // 순서: 저장 억제 → 지우기. 억제가 먼저여야 캐시 재저장이 지운 슬롯을 되살리지 않는다
    SuppressSaving();
    SetAccountSwitchFrozen(true);
    WipeAllSaveData();
    const FString RestoreSlot = RestoreSlotName(GetActiveSaveSlotName());
    if (UGameplayStatics::DoesSaveGameExist(RestoreSlot, 0))
    {
        UGameplayStatics::DeleteGameInSlot(RestoreSlot, 0);
    }
    UE_LOG(LogTemp, Warning, TEXT("[SaveLoadManager] 계정 삭제 ― 온라인 슬롯·복원 대기 슬롯·초상화를 지웠다(%s 는 남김)"),
        *PrevSlotName(GetActiveSaveSlotName()));
}

// ========== 건물 EXP/레벨 시스템 ==========

FBuildingSaveData* USaveLoadManager::FindBuildingSaveData(int32 BuildingIndex)
{
    USaveGame_GameData* SaveData = GetCurrentSaveData();
    if (!SaveData)
    {
        return nullptr;
    }

    for (FBuildingEntitySaveData& BuildingSave : SaveData->GameData.Buildings)
    {
        if (BuildingSave.BuildingIndex == BuildingIndex)
        {
            return &BuildingSave.BuildingData;
        }
    }

    return nullptr;
}

int32 USaveLoadManager::GetBuildingTier(int32 BuildingIndex)
{
    USaveGame_GameData* SaveData = GetCurrentSaveData();
    if (!SaveData) { return 1; }

    // 오피스에 한 번도 진입하지 않은 신축 빌딩은 OfficeDataMap 에 엔트리가 없다.
    // 0 을 주면 CountBuildingsAtTier(1) 같은 조건에서 신축 빌딩이 통째로 누락된다.
    const FOfficeSaveData* Office = SaveData->GameData.OfficeDataMap.Find(BuildingIndex);
    return Office ? FMath::Max(1, Office->TierProgress.CurrentTier) : 1;
}

int32 USaveLoadManager::GetMaxBuildingTier()
{
    USaveGame_GameData* SaveData = GetCurrentSaveData();
    if (!SaveData) { return 0; }

    int32 MaxTier = 0;
    for (const FBuildingEntitySaveData& Building : SaveData->GameData.Buildings)
    {
        MaxTier = FMath::Max(MaxTier, GetBuildingTier(Building.BuildingIndex));
    }
    return MaxTier;
}

int32 USaveLoadManager::CountBuildingsAtTier(int32 MinTier)
{
    USaveGame_GameData* SaveData = GetCurrentSaveData();
    if (!SaveData) { return 0; }

    int32 Count = 0;
    for (const FBuildingEntitySaveData& Building : SaveData->GameData.Buildings)
    {
        if (GetBuildingTier(Building.BuildingIndex) >= MinTier)
        {
            Count++;
        }
    }
    return Count;
}

ECompanyType USaveLoadManager::GetBuildingCompanyType(int32 BuildingIndex)
{
    const FBuildingSaveData* Building = FindBuildingSaveData(BuildingIndex);
    return Building ? Building->CompanyType : ECompanyType::None;
}

// ========== 본사 레벨 시스템 ==========

int32 USaveLoadManager::GetHQLevel()
{
    USaveGame_GameData* SaveData = GetCurrentSaveData();
    if (!SaveData || SaveData->GameData.HQLevel < 1)
    {
        return 1;
    }
    return SaveData->GameData.HQLevel;
}

bool USaveLoadManager::CanLevelUpHQ()
{
    USaveGame_GameData* SaveData = GetCurrentSaveData();
    if (!SaveData) return false;

    UTableManagerSubsystem* TableMgr = GetGameInstance()->GetSubsystem<UTableManagerSubsystem>();
    if (!TableMgr) return false;

    int32 CurrentLevel = SaveData->GameData.HQLevel;
    int32 NextLevel = CurrentLevel + 1;

    bool bSuccess = false;
    FHQLevelData NextLevelData = TableMgr->GetHQLevelData(NextLevel, bSuccess);
    if (!bSuccess) return false;

    // 빌딩 수 조건
    if (NextLevelData.RequiredBuildingCount > 0)
    {
        int32 BuildingCount = SaveData->GameData.Buildings.Num();
        if (BuildingCount < NextLevelData.RequiredBuildingCount)
        {
            return false;
        }
    }

    // 티어 조건 (RequiredTier 이상인 빌딩이 RequiredTierBuildingCount 개 이상)
    if (NextLevelData.RequiredTier > 0 && NextLevelData.RequiredTierBuildingCount > 0)
    {
        if (CountBuildingsAtTier(NextLevelData.RequiredTier) < NextLevelData.RequiredTierBuildingCount)
        {
            return false;
        }
    }

    // 직원 수 조건 (전체 빌딩 합산)
    if (NextLevelData.RequiredEmployeeCount > 0)
    {
        int32 TotalEmployees = 0;
        for (const auto& Pair : SaveData->GameData.OfficeDataMap)
        {
            TotalEmployees += Pair.Value.EmployeeList.Num();
        }
        if (TotalEmployees < NextLevelData.RequiredEmployeeCount)
        {
            return false;
        }
    }

    // 시총 조건 (재는 것 — 소비하지 않음)
    if (NextLevelData.RequiredMarketCap > 0)
    {
        UResourceItemManager* ResourceMgr = GetGameInstance()->GetSubsystem<UResourceItemManager>();
        if (!ResourceMgr) return false;

        if (ResourceMgr->GetResourceAmount(EResourceType::MarketCap) < NextLevelData.RequiredMarketCap)
        {
            return false;
        }
    }

    // Money 비용 확인 (소비하지 않고 보유 여부만 체크)
    if (NextLevelData.MoneyCost > 0)
    {
        UResourceItemManager* ResourceMgr = GetGameInstance()->GetSubsystem<UResourceItemManager>();
        if (!ResourceMgr) return false;

        int64 CurrentMoney = ResourceMgr->GetResourceAmount(EResourceType::Money);
        if (CurrentMoney < NextLevelData.MoneyCost)
        {
            return false;
        }
    }

    return true;
}

bool USaveLoadManager::TryLevelUpHQ()
{
    if (!CanLevelUpHQ())
    {
        UE_LOG(LogTemp, Warning, TEXT("[SaveLoadManager] HQ LevelUp failed: conditions not met"));
        return false;
    }

    USaveGame_GameData* SaveData = GetCurrentSaveData();
    if (!SaveData) return false;

    UTableManagerSubsystem* TableMgr = GetGameInstance()->GetSubsystem<UTableManagerSubsystem>();
    if (!TableMgr) return false;

    int32 NextLevel = SaveData->GameData.HQLevel + 1;
    bool bSuccess = false;
    FHQLevelData NextLevelData = TableMgr->GetHQLevelData(NextLevel, bSuccess);
    if (!bSuccess) return false;

    // Money 비용 차감
    if (NextLevelData.MoneyCost > 0)
    {
        UResourceItemManager* ResourceMgr = GetGameInstance()->GetSubsystem<UResourceItemManager>();
        if (ResourceMgr)
        {
            // 여기서 저장하면 레벨 기록 전에 스냅샷이 확정돼 자금만 빠진다 ― 함수 끝의 단일 저장에 맡긴다.
            ResourceMgr->SpendResource(EResourceType::Money, NextLevelData.MoneyCost, /*bShouldSave=*/false);
        }
    }

    // 레벨 증가
    SaveData->GameData.HQLevel = NextLevel;

    // 새로 열린 산업당 보상 — 본사 패널 보상 카드가 같은 규칙(HQLevelUpReward)으로 미리 보여준다.
    // OnHQLevelUp 델리게이트 구독 방식 금지 — 치트/프리셋 3곳이 직접 Broadcast 해 중복 지급된다.
    // 고정 티켓과 업종 전리품을 한 번에 지급한다 ― 서버 경제는 레벨당 1회 출처로 받고 고정 몫은 서버 카탈로그가 정한다
    TArray<FMissionReward> LevelRewards;
    TArray<FMissionReward> IndustryLoot;
    auto AddTicket = [&LevelRewards](EItemType Ticket, int32 Amount)
    {
        FMissionReward& Reward = LevelRewards.AddDefaulted_GetRef();
        Reward.ItemType = Ticket;
        Reward.ItemAmount = Amount;
    };
    ULaunchLootManagerSubsystem* LootMgr = GetGameInstance()->GetSubsystem<ULaunchLootManagerSubsystem>();
    for (const ECompanyType UnlockedType : HQLevelUpReward::GetIndustriesUnlockedAt(*this, NextLevel))
    {
        AddTicket(HQLevelUpReward::IndustryTicketType, HQLevelUpReward::IndustryTicketAmount);
        for (int32 Roll = 0; LootMgr && Roll < HQLevelUpReward::IndustryLootRolls; ++Roll)
        {
            IndustryLoot.Append(LootMgr->RollLoot(FName(HQLevelUpReward::IndustryLootTable), LootMgr->GetProgressionTierContext(), 0));
        }
        UE_LOG(LogTemp, Log, TEXT("[LaunchLoot] 산업 해금 보상: CompanyType=%d (HQ Lv.%d)"), static_cast<int32>(UnlockedType), NextLevel);
    }
    AddTicket(HQLevelUpReward::LevelTraitTicketType, HQLevelUpReward::LevelTraitTicketAmount);
    if (HQLevelUpReward::IsMilestoneLevel(NextLevel))
    {
        AddTicket(HQLevelUpReward::MilestoneTraitTicketType, HQLevelUpReward::MilestoneTraitTicketAmount);
    }
    LevelRewards.Append(IndustryLoot);
    // 저장은 아래 SaveGameData() 한 번으로 — 서버 저널이 레벨 기록과 같은 스냅샷에 실린다
    FRewardGrant::CommitRolled(GetGameInstance(), LevelRewards,
        { FRolledRewardSource{ CloudRewardSource::HQLevel(NextLevel), IndustryLoot } });

    UE_LOG(LogTemp, Log, TEXT("[SaveLoadManager] HQ LEVEL UP! Lv.%d -> Lv.%d"),
        NextLevel - 1, NextLevel);

    // 저장
    SaveGameData();

    // 서버는 랭킹 보고에 실린 본사 레벨로 아이템 해금을 판정한다 ― 주기 보고를 기다리면 방금 열린 아이템의 지급이 그동안 빠진다.
    if (URankingManagerSubsystem* RankingMgr = GetGameInstance()->GetSubsystem<URankingManagerSubsystem>())
    {
        RankingMgr->ReportToServer(/*bForce=*/true);
    }

    // 이벤트 브로드캐스트
    OnHQLevelUp.Broadcast(NextLevel);

    // M15 ReachHQLevel 미션 통지
    if (UMissionManagerSubsystem* M = GetGameInstance()->GetSubsystem<UMissionManagerSubsystem>())
    {
        M->NotifyHQLevelChanged();
    }

    return true;
}

int32 USaveLoadManager::GetIndustryRequiredHQLevel(ECompanyType CompanyType)
{
    UTableManagerSubsystem* TableMgr = GetGameInstance()->GetSubsystem<UTableManagerSubsystem>();
    if (!TableMgr) return 0;

    bool bSuccess = false;
    const FCompanyInfoTable Info = TableMgr->GetCompanyInfo(CompanyType, bSuccess);
    if (!bSuccess)
    {
        // 행 결손 시 0(해금) — 잠그면 DT 누락이 진행을 차단하므로 여는 쪽이 안전. 단 리임포트 누락을 조용히 묻지 않도록 가시화.
        UE_LOG(LogTemp, Warning, TEXT("GetIndustryRequiredHQLevel: DT_CompanyInfo 행 없음 (CompanyType=%d) — 기본 해금(0) 처리"), static_cast<int32>(CompanyType));
        return 0;
    }
    return Info.RequiredHQLevel;
}

bool USaveLoadManager::IsIndustryUnlocked(ECompanyType CompanyType)
{
    return GetHQLevel() >= GetIndustryRequiredHQLevel(CompanyType);
}

bool USaveLoadManager::IsIndustryAvailable(ECompanyType CompanyType)
{
    UGameInstance* GI = GetGameInstance();
    UTableManagerSubsystem* TableMgr = GI ? GI->GetSubsystem<UTableManagerSubsystem>() : nullptr;
    if (!TableMgr) return true;

    bool bSuccess = false;
    const FCompanyInfoTable Info = TableMgr->GetCompanyInfo(CompanyType, bSuccess);
    if (!bSuccess)
    {
        // GetIndustryRequiredHQLevel 과 같은 폴백 규율 — 닫는 쪽으로 실패하면 DT 누락이 업종을 조용히 지운다
        UE_LOG(LogTemp, Warning, TEXT("IsIndustryAvailable: DT_CompanyInfo 행 없음 (CompanyType=%d) — 기본 가용 처리"), static_cast<int32>(CompanyType));
        return true;
    }
    return Info.bAvailableAtLaunch;
}

TArray<ECompanyType> HQLevelUpReward::GetIndustriesUnlockedAt(USaveLoadManager& SaveMgr, int32 HQLevel)
{
    TArray<ECompanyType> Unlocked;
    for (uint8 TypeIdx = 1; TypeIdx < static_cast<uint8>(ECompanyType::Max); ++TypeIdx)
    {
        const ECompanyType Type = static_cast<ECompanyType>(TypeIdx);
        // 미가용 업종(이번 출시 범위 밖)은 보상도 주지 않는다 ― 타일이 안 보이는데 해금 보상이 나가면
        // 지급 건수가 보이는 업종 수와 어긋난다(DT 행은 보존되므로 복귀 시 자동으로 되살아난다).
        if (SaveMgr.GetIndustryRequiredHQLevel(Type) == HQLevel && SaveMgr.IsIndustryAvailable(Type))
        {
            Unlocked.Add(Type);
        }
    }
    return Unlocked;
}

bool USaveLoadManager::HasNextHQLevel()
{
    UTableManagerSubsystem* TableMgr = GetGameInstance() ? GetGameInstance()->GetSubsystem<UTableManagerSubsystem>() : nullptr;
    if (!TableMgr) return false;

    bool bSuccess = false;
    TableMgr->GetHQLevelData(GetHQLevel() + 1, bSuccess);
    return bSuccess;
}

// ========== 회사 등급 시스템 ==========

ECompanyTitle USaveLoadManager::GetCompanyTitle()
{
    USaveGame_GameData* SaveData = GetCurrentSaveData();
    if (!SaveData) return ECompanyTitle::Small;
    return SaveData->GameData.CompanyTitle;
}

bool USaveLoadManager::CanPromoteTitle()
{
    USaveGame_GameData* SaveData = GetCurrentSaveData();
    if (!SaveData) return false;

    ECompanyTitle CurrentTitle = SaveData->GameData.CompanyTitle;

    // 최고 등급이면 승격 불가
    if (CurrentTitle == ECompanyTitle::Elite) return false;

    // 공통 데이터 수집
    const int32 BuildingCount = SaveData->GameData.Buildings.Num();

    // 업종별 빌딩 수 집계
    TSet<ECompanyType> DistinctCompanyTypes;
    int32 TotalEmployees = 0;
    int32 ManagerCount = 0;

    for (const FBuildingEntitySaveData& Building : SaveData->GameData.Buildings)
    {
        if (Building.BuildingData.CompanyType != ECompanyType::None)
        {
            DistinctCompanyTypes.Add(Building.BuildingData.CompanyType);
        }
    }

    // 오피스 데이터에서 직원/매니저 집계 (수익은 시총으로 대체)
    for (const auto& Pair : SaveData->GameData.OfficeDataMap)
    {
        const FOfficeSaveData& Office = Pair.Value;
        TotalEmployees += Office.EmployeeList.Num();

        for (const FEmployeeInstance& Emp : Office.EmployeeList)
        {
            if (Emp.Department == EEmployeeDepartment::Management)
            {
                ManagerCount++;
            }
        }
    }

    // 현재 시총 — 2026-04-24 누적 매출(CumulativeRevenue) 대체. 시총이 더 자연스런 기업 규모 지표
    int64 CurrentMarketCap = 0;
    if (UResourceItemManager* ResourceMgr = GetGameInstance()->GetSubsystem<UResourceItemManager>())
    {
        CurrentMarketCap = ResourceMgr->GetResourceAmount(EResourceType::MarketCap);
    }

    // 누적 통계
    const int32 TotalProjects = SaveData->GameData.TotalProjectsCompleted;
    const int32 AGradeProjects = SaveData->GameData.AGradeProjectsCompleted;
    const int32 SGradeProjects = SaveData->GameData.SGradeProjectsCompleted;

    switch (CurrentTitle)
    {
    case ECompanyTitle::Small:
    {
        // 중견기업 조건
        if (BuildingCount < 3) return false;
        if (DistinctCompanyTypes.Num() < 2) return false;
        if (CountBuildingsAtTier(3) < 1) return false;
        if (CurrentMarketCap < 100'000'000LL) return false;  // 시총 1억
        if (TotalProjects < 10) return false;
        return true;
    }
    case ECompanyTitle::MidSize:
    {
        // 대기업 조건
        if (BuildingCount < 5) return false;
        if (CountBuildingsAtTier(5) < 3) return false;
        if (TotalEmployees < 30) return false;
        if (AGradeProjects < 10) return false;
        if (CurrentMarketCap < 10'000'000'000LL) return false;  // 시총 100억
        return true;
    }
    case ECompanyTitle::Large:
    {
        // 글로벌 기업 조건: 이번 빌드에 열린 업종(DT_CompanyInfo.bAvailableAtLaunch)을 모두 운영
        int32 RequiredIndustries = 0;
        int32 OperatedIndustries = 0;
        for (uint8 TypeValue = static_cast<uint8>(ECompanyType::None) + 1; TypeValue < static_cast<uint8>(ECompanyType::Max); ++TypeValue)
        {
            const ECompanyType Industry = static_cast<ECompanyType>(TypeValue);
            if (!IsIndustryAvailable(Industry)) continue;
            ++RequiredIndustries;
            if (DistinctCompanyTypes.Contains(Industry)) ++OperatedIndustries;
        }
        if (RequiredIndustries == 0 || OperatedIndustries < RequiredIndustries) return false;
        if (CountBuildingsAtTier(7) < 1) return false;
        if (ManagerCount < 10) return false;
        if (SGradeProjects < 5) return false;
        if (CurrentMarketCap < 1'000'000'000'000LL) return false;  // 시총 1조
        return true;
    }
    case ECompanyTitle::Global:
    {
        // 초일류 기업 조건
        if (BuildingCount < 10) return false;
        if (CountBuildingsAtTier(9) < 3) return false;
        if (ManagerCount < 20) return false;
        if (SGradeProjects < 30) return false;
        if (CurrentMarketCap < 100'000'000'000'000LL) return false;  // 시총 100조
        return true;
    }
    default:
        return false;
    }
}

bool USaveLoadManager::TryPromoteTitle()
{
    if (!CanPromoteTitle()) return false;

    USaveGame_GameData* SaveData = GetCurrentSaveData();
    if (!SaveData) return false;

    int32 CurrentIdx = static_cast<int32>(SaveData->GameData.CompanyTitle);
    SaveData->GameData.CompanyTitle = static_cast<ECompanyTitle>(CurrentIdx + 1);

    UE_LOG(LogTemp, Log, TEXT("[SaveLoadManager] Company Title PROMOTED! -> %s"),
        *CompanyTitleToString(SaveData->GameData.CompanyTitle));

    SaveGameData();
    OnCompanyTitleChanged.Broadcast(SaveData->GameData.CompanyTitle);
    return true;
}

void USaveLoadManager::RecordProjectCompletion(bool bIsAGrade, bool bIsSGrade)
{
    USaveGame_GameData* SaveData = GetCurrentSaveData();
    if (!SaveData) return;

    SaveData->GameData.TotalProjectsCompleted++;
    if (bIsAGrade) SaveData->GameData.AGradeProjectsCompleted++;
    if (bIsSGrade) SaveData->GameData.SGradeProjectsCompleted++;

    SaveGameData();
}
