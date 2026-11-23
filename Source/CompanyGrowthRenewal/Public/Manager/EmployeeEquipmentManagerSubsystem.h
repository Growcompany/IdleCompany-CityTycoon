#pragma once
#include "CoreMinimal.h"
#include "Subsystems/GameInstanceSubsystem.h"
#include "Data/EmployeeEquipmentData.h"
#include "Table/EmployeeEquipmentTable.h"
#include "Table/MissionTable.h"
#include "EmployeeEquipmentManagerSubsystem.generated.h"

struct FGameSaveData;
class UTableManagerSubsystem;

UCLASS()
class COMPANYGROWTHRENEWAL_API UEmployeeEquipmentManagerSubsystem : public UGameInstanceSubsystem
{
    GENERATED_BODY()
public:
    virtual void Initialize(FSubsystemCollectionBase& Collection) override;
    virtual void Deinitialize() override;

    const FEmployeeEquipmentState& GetState() const { return State; }
    void RestoreState(const FEmployeeEquipmentState& InState);
    const FEmployeeEquipmentInstance* FindInstance(const FGuid& InstanceId) const;
    const FEmployeeEquipmentInstance* GetEquippedInstance(int32 EmployeeId, EEmployeeEquipmentSlot EquipmentSlot) const;
    int32 GetInstanceEmployee(const FGuid& InstanceId) const;
    FEquipmentAppearanceSelection GetAppearanceSelection(int32 EmployeeId, EEmployeeEquipmentSlot EquipmentSlot) const;
    const FEmployeeEquipmentRuntimeData& GetRuntimeData() const { return State.RuntimeData; }
    void SetRuntimeData(const FEmployeeEquipmentRuntimeData& InData) { State.RuntimeData = InData; }

    FEmployeeEquipmentRequest MakeRequest(EEquipmentCommand Command) const;
    // 동기 실행. 서버 경제에서는 장비 티켓·코어(서버 인벤토리) 증감을 기기 후보에 싣지 않는다 ― 분해 코어·첫 상자는 커밋 뒤
    // 수령 출처로 서버에 받고, 서버 소모가 먼저인 명령(뽑기·코어 강화)은 거절한다(RequestExecute 를 쓸 것)
    FEmployeeEquipmentResult Execute(const FEmployeeEquipmentRequest& Request);

    // 화면용 실행 진입점. 서버 경제의 뽑기·코어 강화는 서버 소모(/item/consume)가 확정된 뒤 기기 효과를 커밋하고,
    // 그 밖의 명령과 로컬 경제는 Execute 와 같다. Done 은 정확히 1회
    DECLARE_DELEGATE_OneParam(FOnEquipmentExecuted, const FEmployeeEquipmentResult&);
    void RequestExecute(const FEmployeeEquipmentRequest& Request, FOnEquipmentExecuted Done);

    // 서버 경제에서 서버 소모가 먼저인 명령인가(장비 뽑기·코어 강화)
    static bool NeedsServerConsume(const FEmployeeEquipmentRequest& Request);
    // 서버 소모 reason ― firebase-chat-server consumeRules.json 과 바이트 단위로 같다
    static FName GetPullConsumeReason();
    static FName GetEnhanceConsumeReason();
    // 첫 장비 상자 보상. 기기 지급과 서버 카탈로그 생성기가 같은 정의를 본다
    static FMissionReward MakeStarterReward(const FEmployeeEquipmentEconomyRow& Economy);
    // 분해 대상의 등급별 개수(EEmployeeEquipmentGrade 순서). 서버 분해 출처의 개수 칸이다
    bool CountDismantleGrades(const TArray<FGuid>& InstanceIds, TArray<int32>& OutGradeCounts) const;

    // 채용 확정 직후 1회. 확률에 걸리면 기본 등급 장비 1점을 지급하고 곧바로 장착한다.
    bool TryGrantRecruitmentGift(int32 EmployeeId);
    // 첫 장비 뽑기권을 계정당 1회 지급한다(튜토리얼을 마친 세이브만).
    bool TryGrantStarterTickets();
    FEmployeeEquipmentResult GetOperation(const FGuid& OperationId) const;
    bool IsCatalogValid(FString& OutError) const;
    bool QuotePull(FName BannerId, int32 Count, FEmployeeEquipmentPullQuote& OutQuote) const;
    TArray<int32> GetNextGradeWeights(FName BannerId) const;
    TMap<FName, float> GetNextDefinitionProbabilities(FName BannerId) const;
    bool QuoteEnhance(const FGuid& InstanceId, EEquipmentMaterialMode Mode, int32& OutCoreCost, int32& OutDuplicateCount) const;
    bool QuoteDismantle(const TArray<FGuid>& InstanceIds, int32& OutCores) const;
    void RemoveEmployeeFromCandidate(int32 EmployeeId, FGameSaveData& Candidate) const;

    DECLARE_MULTICAST_DELEGATE(FOnEquipmentChanged);
    FOnEquipmentChanged OnEquipmentChanged;
    DECLARE_MULTICAST_DELEGATE_OneParam(FOnEquipmentOperation, const FEmployeeEquipmentResult&);
    FOnEquipmentOperation OnOperationCompleted;
    FOnEquipmentOperation OnOperationFailed;

private:
    friend struct FEquipmentThirtyPullValidation;
    friend class UOfficeStageProgressManager;
    UPROPERTY() FEmployeeEquipmentState State;
    bool bExecuting = false;
    // 서버 인벤토리 몫(장비 티켓·코어)을 후보에 싣지 않고 커밋하는 중 ― 서버가 소모를 확정했거나 수령 출처로 지급한다
    bool bServerLedgerItems = false;
    // 서버 소모 응답을 기다리는 중(같은 화면의 연타가 두 번 결제하지 않게)
    bool bServerConsumePending = false;

    FEmployeeEquipmentResult ExecuteCommand(const FEmployeeEquipmentRequest& Request);
    FEmployeeEquipmentResult RejectNow(const FEmployeeEquipmentRequest& Request, FName ErrorCode);
    // 서버 소모 전 사전 검사(실제 커밋과 같은 후보 판정을 저장 없이). 통과하면 소모할 reason·아이템·수량
    FName PreflightServerConsume(const FEmployeeEquipmentRequest& Request, FName& OutReason, EItemType& OutItem, int32& OutAmount);

    // IsCatalogValid 결과 캐시. 카탈로그 TMap 은 TableManager 초기화 때 한 번 채워지므로
    // 같은 테이블 인스턴스·버전·행 수면 아이콘/메시 패키지 존재 검사를 다시 돌지 않는다.
    struct FCatalogValidationKey
    {
        TWeakObjectPtr<const UTableManagerSubsystem> Tables;
        FName CatalogVersion;
        int32 Definitions = 0;
        int32 Effects = 0;
        int32 Appearances = 0;
        int32 Grades = 0;
        int32 Slots = 0;
        int32 Banners = 0;
    };
    mutable FCatalogValidationKey CatalogValidationKey;
    mutable bool bCatalogValidationCached = false;
    mutable bool bCatalogValidationResult = false;
    mutable FString CatalogValidationError;
    bool ValidateCatalog(FString& OutError) const;
    FDelegateHandle StarterNoticeHandle;
    void HandleLoaded();
    void ShowStarterNoticeWhenFree();
    bool EmployeeExists(int32 EmployeeId, const FGameSaveData& Snapshot) const;
    bool BuildCandidate(const FEmployeeEquipmentRequest& Request, FGameSaveData& Candidate, FEmployeeEquipmentResult& OutResult);
    bool GrantDefinition(FName DefinitionId, const FGuid& OperationId, FEmployeeEquipmentState& Candidate, FEmployeeEquipmentResult& OutResult) const;
};
