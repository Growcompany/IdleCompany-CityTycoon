#pragma once

#include "CoreMinimal.h"
#include "Engine/EngineTypes.h"
#include "Subsystems/WorldSubsystem.h"
#include "Data/GachaRecruitmentData.h"
#include "Enum/ProductionDiscipline.h"
#include "Office/RecruitEntranceHold.h"
#include "OfficeRecruitmentFlowSubsystem.generated.h"

class AWorkstationActorBase;
class AOfficeworker;
class AInteractiveDoorActor;
class UEmployeeGachaPresentationWidget;
class UAudioComponent;
class SWidget;
struct FStreamableHandle;

/** 결제 뒤 고용 확정 시도 1회의 판정 */
enum class ERecruitCommitStep : uint8
{
	// 전원 고용·저장 완료
	Committed,
	// 다음 시도까지 기다린다
	Retry,
	// 시도를 다 썼다 ― 고용된 직원만 공개하고 나머지는 환급한다
	Settle
};

/** 결제 뒤 고용 확정의 재시도 규칙(순수 판정 ― 자동화가 월드 없이 부른다) */
struct FRecruitCommitRules
{
	// 첫 시도를 포함한 총 시도 수. 결제는 이미 끝났으므로 입력막을 이보다 오래 붙들지 않는다
	static constexpr int32 MaxAttempts = 3;
	static constexpr float RetryIntervalSeconds = 1.f;

	// 이번 시도에 고용을 요청할 수 ― 미고용분을 뽑기 순서 앞에서부터 남은 정원만큼(정원 초과 요청은 전원 거절된다)
	static int32 HireRequestCount(int32 UnhiredCount, int32 FreeCapacity)
	{
		return FMath::Clamp(FreeCapacity, 0, FMath::Max(0, UnhiredCount));
	}

	static ERecruitCommitStep Decide(int32 PaidCount, int32 HiredCount, bool bPersisted, int32 AttemptsUsed)
	{
		if (PaidCount > 0 && HiredCount >= PaidCount && bPersisted)
		{
			return ERecruitCommitStep::Committed;
		}
		return AttemptsUsed < MaxAttempts ? ERecruitCommitStep::Retry : ERecruitCommitStep::Settle;
	}
};

/** 빈 좌석 확보, 실제 채용 저장, 좌석별 직원과 카드 공개를 관리한다. */
UCLASS()
class COMPANYGROWTHRENEWAL_API UOfficeRecruitmentFlowSubsystem : public UTickableWorldSubsystem
{
	GENERATED_BODY()
public:
	virtual bool ShouldCreateSubsystem(UObject* Outer) const override;
	virtual void Deinitialize() override;
	virtual void Tick(float DeltaTime) override;
	virtual TStatId GetStatId() const override;
	virtual bool IsTickable() const override;

	int32 GetFreeSeatCount() const;
	bool IsBusy() const { return bBusy; }
	bool IsSeatMutationAllowed() const { return !bBusy || bCommittingSeats; }
	bool ShouldDeferAssignedWorkerSpawns() const { return bCommittingSeats; }
	bool RequestRecruitment(EGachaTier Tier, int32 RequestedCount, EProductionDiscipline PrimaryDiscipline,
		AWorkstationActorBase* PreferredWorkstation = nullptr, bool bHoldEntranceUntilReleased = false);
	// 보류 요청한 쪽(채용 모달)이 퇴장 연출을 마쳤을 때 부른다. 다음 Tick 에 입장을 시작한다.
	void ReleaseEntrance();

	DECLARE_MULTICAST_DELEGATE_TwoParams(FOnRequestFinished, bool, const FName&);
	FOnRequestFinished OnRequestFinished;

private:
	struct FArrival
	{
		TWeakObjectPtr<AOfficeworker> Worker;
		TWeakObjectPtr<AWorkstationActorBase> Workstation;
		int32 SeatIndex = INDEX_NONE;
		FVector Target = FVector::ZeroVector;
		FVector LastLocation = FVector::ZeroVector;
		float MoveElapsed = 0.f;
		float StillElapsed = 0.f;
		float MoveTimeout = 4.f;
		float SeatedAt = 0.f;
		ECollisionResponse PawnCollisionResponse = ECR_Block;
		bool bWorkerPrepared = false;
		bool bStarted = false;
		bool bSettled = false;
		bool bSeatLogged = false;
		bool bCardNotified = false;
		bool bFallbackMove = false;
		bool bPawnCollisionOverridden = false;
	};
	void HandlePull(bool bOk, const TArray<FGachaResultData>& Results);
	bool CommitResults();
	// 뽑기 순서대로 로스터에 이 건물 소속으로 들어간 결과를 표시하고 그 수를 돌려준다
	int32 CollectHiredRolls(TArray<bool>& OutHiredByRoll);
	// PendingResults 가 공개할 직원 목록으로 확정된 뒤 외형 로드·성공 알림·입장 시작을 잇는다
	void CompleteCommit();
	// 재시도를 다 쓴 뒤: 고용분만 남기고 미고용분은 환급한다. 아무도 못 들어갔으면 흐름을 닫는다
	void SettleCommitFailure(const TArray<bool>& HiredByRoll);
	void BeginEntrance();
	void PrepareArrivalWorker(int32 ArrivalIndex);
	void BeginCards();
	void RequestSkipEntrance();
	void TickSkippedEntrance(bool bCanPrepareWorker);
	void SettleArrivalWorker(FArrival& Arrival);
	void FinishEntrance();

	bool bBusy = false;
	bool bPaymentPending = false;
	bool bAppearanceWaitTimedOut = false;
	bool bCommitted = false;
	bool bCardsStarted = false;
	bool bSkippingEntrance = false;
	bool bCommittingSeats = false;
	bool bSaveFailureReported = false;
	// 입장이 시작될 때 띄울 미고용 안내(채용 창이 사라진 뒤라 제목을 가리지 않는다)
	FText SettlementNotice;
	bool bSettlementRefunded = false;
	int32 CommitAttempts = 0;
	float CommitRetryElapsed = 0;
	float Elapsed = 0;
	float CardElapsed = 0;
	float SkipElapsed = 0;
	int32 BuildingIndex = INDEX_NONE;
	EGachaTier SelectedTier = EGachaTier::Normal;
	TArray<FGachaResultData> PendingResults;
	TArray<FSoftObjectPath> AppearanceAssetPaths;
	TSharedPtr<FStreamableHandle> AppearanceLoadHandle;
	TArray<FArrival> Arrivals;
	FRecruitEntranceHold EntranceHold;
	TWeakObjectPtr<AWorkstationActorBase> Preferred;
	TWeakObjectPtr<AInteractiveDoorActor> Door;
	TWeakObjectPtr<UAudioComponent> DoorActionSound;
	UPROPERTY(Transient) TObjectPtr<UEmployeeGachaPresentationWidget> Presentation;
	TSharedPtr<SWidget> InputBlocker;
};
