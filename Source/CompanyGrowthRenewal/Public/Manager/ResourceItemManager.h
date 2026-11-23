#pragma once

#include "CoreMinimal.h"
#include "Subsystems/GameInstanceSubsystem.h"
#include "Enum/ResourceType.h"
#include "Table/ConstructionCost.h"
#include "ResourceItemManager.generated.h"

struct FGameSaveData;

// ResourceItemManager.h
UCLASS()
class COMPANYGROWTHRENEWAL_API UResourceItemManager : public UGameInstanceSubsystem
{
    GENERATED_BODY()


public:
    // 자원 타입과 변경된 값을 전달하는 델리게이트
    DECLARE_MULTICAST_DELEGATE_TwoParams(FOnResourceChanged, EResourceType /*Type*/, int64 /*NewValue*/);

    // 자원이 변경될 때마다 브로드캐스트됩니다
    FOnResourceChanged OnResourceChanged;

    // Subsystem이 처음 초기화될 때 호출됩니다
    virtual void Initialize(FSubsystemCollectionBase& Collection) override;

    // Subsystem이 종료될 때 호출됩니다
    virtual void Deinitialize() override;

    // 현재 보유 중인 자원량을 반환합니다
    int64 GetResourceAmount(EResourceType Type) const;

    // 요구량(Amount)이 충족되는지 여부를 반환합니다
    bool HasResource(EResourceType Type, int64 Amount) const;

    // 비용 목록(건설/배치 등)을 전부 감당할 수 있는지 검사. 하나라도 부족하면 false, 첫 부족 자원을 OutMissingType 에 담는다.
    bool CanAffordCosts(const TArray<FConstructionCost>& Costs, EResourceType& OutMissingType) const;

    // 지정한 양만큼 자원을 보관(+Amount)합니다. 사업 매출로 기록하지 않는다 ― 보상·환급·치트·시드 지급용
    // bShouldSave: true일 때 자동 저장 (기본값: true)
    // bShouldBroadcast: true일 때 변경 델리게이트 발행 (기본값: true)
    void StoreResource(
        EResourceType Type,
        int64 Amount,
        bool bShouldSave = true,
        bool bShouldBroadcast = true);

    // 사업으로 번 Money 를 지급한다 ― 누적 매출(TotalRevenueEarned)과 랭킹 주간매출 누산분에 같은 금액이 함께 잡힌다
    void StoreRevenue(int64 Amount, bool bShouldSave = true);

    // 지급과 별개로 사업 매출만 기록한다(일부만 매출인 지급 ― 인수 회수금의 순이익 등).
    // Target 판은 은행에 직접 더해 커밋할 후보 스냅샷에 같은 규칙으로 기록한다
    void RecordRevenue(int64 Amount);
    void RecordRevenue(FGameSaveData& Target, int64 Amount) const;

    // 공장 수확 지급·퀘스트 집계·지연 저장. 비행 착지와 화면 밖 즉시 적립이 공유한다.
    void CollectFactoryBricks(int32 Amount);

    // 기체별 수령 시각을 저장하고 지급한 Money를 반환한다. 제한 중이거나 지급 불가면 0.
    int64 CollectAmbientAircraftBonus(FName SourceKey);

    // 지정한 양만큼 자원을 소비(-Amount)합니다
    // bShouldSave: true일 때 자동 저장 (기본값: true)
    void SpendResource(EResourceType Type, int64 Amount, bool bShouldSave = true);

    // 요청한 양만큼 자원을 인출하고, 실제 인출된 양을 Withdrawn에 담아 반환합니다 (충분치 않으면 false 반환)
    // bShouldSave: true일 때 자동 저장 (기본값: true)
    bool ExtractResource(EResourceType Type, int64 Requested, int64& Withdrawn, bool bShouldSave = true);

    // 모든 자원 데이터를 반환합니다 (저장용)
    const TMap<EResourceType, int64>& GetAllResources() const { return ResourceBank; }

    // 모든 자원 데이터를 설정합니다 (로드용)
    void SetAllResources(
        const TMap<EResourceType, int64>& InResources,
        bool bShouldBroadcast = true);

    // ===== Test/Debug =====

    /**
     * DT_TestResourceScenarios 의 한 행을 골라 자원 일괄 set.
     * @param ScenarioRowName CSV 의 RowName (예: "Default", "Rich", "Poor", "Empty")
     * @return 적용 성공 여부
     */
    UFUNCTION(BlueprintCallable, Exec, Category = "Resource|Debug")
    bool GrantTestResources(FName ScenarioRowName);

    /**
     * 부팅 자동 적용용 ― Diamond 를 건너뛴다(설계서 §6.3 / §7.6 R3).
     * Diamond 권위는 서버(Firestore)이므로 dev 시나리오가 매 실행 로컬 값을 덮으면 이관 성공/실패를 판별할 수 없다.
     * 콘솔 치트(`GrantRes`)는 위 오버로드를 그대로 써서 Diamond 도 넣는다(개발 편의).
     */
    bool GrantTestResourcesExceptDiamond(FName ScenarioRowName);

private:
    void HandleGameDataLoaded();
    bool ApplyTestResourceScenario(FName ScenarioRowName, bool bIncludeDiamond);

private:
    // 내부적으로 자원별 값을 저장하는 맵
    TMap<EResourceType, int64> ResourceBank;

    // 주기적 자동 저장 타이머
    FTimerHandle PeriodicSaveTimerHandle;

    // 마지막 자동 저장 때의 재화 — 그 뒤 바뀐 게 없으면 주기 저장을 건너뛴다
    TMap<EResourceType, int64> LastPeriodicSaveBank;
    bool bHasPeriodicSaveBaseline = false;

    // 주기적 저장 실행 (재화가 바뀌었을 때만)
    void PeriodicSave();
};
