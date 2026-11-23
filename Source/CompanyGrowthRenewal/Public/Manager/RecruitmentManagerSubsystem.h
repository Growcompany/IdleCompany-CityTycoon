// Fill out your copyright notice in the Description page of Project Settings.

#pragma once

#include "CoreMinimal.h"
#include "Subsystems/GameInstanceSubsystem.h"
#include "Data/RecruitmentData.h"
#include "Data/EmployeeTypes.h"
#include "Data/GachaRecruitmentData.h"
#include "Enum/LootBoxRarity.h"
#include "Enum/GachaTier.h"
#include "Enum/ItemType.h"
#include "Enum/ProductionDiscipline.h"
#include "RecruitmentManagerSubsystem.generated.h"

class UEmployeeManager;
class UTableManagerSubsystem;
class UItemInventoryManager;
class UResourceItemManager;
class UCloudEconomySubsystem;
class AWorkstationActorBase;
struct FGachaPityRuleRow;
struct FCloudOpResult;

/** 일반 채용 확률에 적용되는 건물별 HR 파워의 출처 */
struct FRecruitmentHRPowerBreakdown
{
	int32 EmployeePower = 0;
	int32 TraitPower = 0;

	int32 GetTotalPower() const { return EmployeePower + TraitPower; }
};

/** 고용하지 못한 뽑기의 환급 내역. BuildRefundPlan 이 만든다 */
struct FRecruitRefundPlan
{
	// 영수증과 결과 목록이 같은 뽑기를 가리키는가
	bool bValid = false;
	EGachaTier Tier = EGachaTier::Normal;
	EGachaPullRoute Route = EGachaPullRoute::None;
	// 고용하지 못한 뽑기 수 = 환급 단위 수
	int32 RefundUnits = 0;
	EItemType TicketType = EItemType::None;
	int32 TicketCount = 0;
	int32 DiamondAmount = 0;
	// 결제와 함께 적립된 프리미엄 마일리지 중 환급분에 딸린 몫
	int32 MileageRevoked = 0;
	// 고용된 뽑기만 남겼을 때의 천장 카운터
	bool bRestorePity = false;
	FGachaPityData PityAfterRefund;
};

/** 환급 적용 결과 */
enum class ERecruitRefundOutcome : uint8
{
	// 환급할 몫이 없다(전원 고용)
	None,
	// 기기 경제: 환급을 적용했다 / 서버 경제: 결제에 묶인 환급 요청을 저널에 싣고 보냈다(확정까지 같은 opId 로 재시도)
	Refunded,
	// 서버 경제인데 지금 환급 요청을 만들 수 없다 ― 재화는 그대로다.
	// 계정·클라우드가 아직 없으면 영수증을 남겨 경제가 열릴 때 다시 요청하고, 결제 opId 가 없으면 영수증을 닫는다
	ServerUnavailable,
	// 영수증이 없거나 결과 목록과 맞지 않는다 ― 재화는 그대로다
	Failed
};

/**
 * 채용 시스템 매니저 (가챠 기반)
 * - 채용권 3종 가챠 뽑기 (일반/고급/프리미엄)
 * - 천장(Pity) 시스템 (고급/프리미엄)
 * - 마일리지 시스템 (프리미엄 전용)
 * - HR 파워 → 일반 뽑기 확률 보정
 * - 오피스별 업무공간 자리 관리
 */
UCLASS()
class COMPANYGROWTHRENEWAL_API URecruitmentManagerSubsystem : public UGameInstanceSubsystem
{
	GENERATED_BODY()

public:
	virtual void Initialize(FSubsystemCollectionBase& Collection) override;
	virtual void Deinitialize() override;

	// ========== 가챠 뽑기 ==========

	/** 뽑기 실행 (재화 차감 + 결과 생성). bShouldSave=false면 호출자가 세이브 책임 */
	UFUNCTION(BlueprintCallable, Category = "Gacha")
	bool ExecuteGachaPull(EGachaTier Tier, int32 BuildingIndex, FGachaResultData& OutResult,
		bool bShouldSave = true, bool bAllowDiamondFallback = true);

	/** 멀티 뽑기 (전량 ×N) — 실행 시점 재클램프(티켓·정원·5), 티켓 전용, 세이브는 끝 1회 */
	UFUNCTION(BlueprintCallable, Category = "Gacha")
	bool ExecuteGachaPullBatch(EGachaTier Tier, int32 RequestedCount, int32 BuildingIndex,
		TArray<FGachaResultData>& OutResults);

	// ========== 서버 권위 뽑기 ==========

	/** 뽑기 1건 완료. bOk=true 라도 Results 가 빌 수 있다(리플레이·서버 인정 0) ― 호출부는 Num() 을 보고 연출을 띄운다 */
	DECLARE_DELEGATE_TwoParams(FOnGachaPullDone, bool /*bOk*/, const TArray<FGachaResultData>& /*Results*/);

	/**
	 * `/item/consume`(티켓) → 409 면 `/wallet/spend`(다이아) 폴백 → **성공 응답 뒤** 로컬 RNG.
	 * 단일 뽑기는 RequestedCount=1. 수량은 GachaBatchMath::MaxBatchPull 로 클램프된다.
	 * 같은 티어의 중복 클릭은 pending 플래그가 막는다(Done 에 bOk=false).
	 * PrimaryDiscipline=Count 면 튜토리얼 강제 주 직능 또는 랜덤 주 직능을 사용한다.
	 */
	void RequestGachaPull(EGachaTier Tier, int32 BuildingIndex, int32 RequestedCount, FOnGachaPullDone Done,
		EProductionDiscipline PrimaryDiscipline = EProductionDiscipline::Count, bool bAllowDiamondFallback = true);

	/** 로컬 캐시로 경로만 고른다 ― 차감은 서버가 한다 */
	static EGachaPullRoute ResolvePullRoute(bool bHasTicket, bool bAllowDiamond);

	/** 로컬 RNG 횟수 = 서버가 인정한 수량과 요청 수량 중 작은 쪽. 응답을 못 읽었으면 0 */
	static int32 ResolveRollCount(int32 Requested, int32 ServerAmount);

	/**
	 * 409 INSUFFICIENT_ITEMS 는 영수증을 남기지 않는 확정 거절이라 폴백이 안전하다.
	 * 타임아웃·5xx 는 서버에서 성공했는데 응답만 유실됐을 수 있고, 폴백은 새 opId 를 쓰므로
	 * 멱등이 막아주지 않는다 ― 티켓과 다이아를 둘 다 내게 된다.
	 */
	static bool ShouldFallbackToDiamond(int32 HttpStatus, FName Code, bool bAllowDiamondFallback);

	/** true = 서버가 영수증을 재생했다. RNG 를 다시 돌리면 플레이어가 본 직원이 바뀐다 */
	static bool ShouldSkipLocalEffect(bool bReplayed);

	/**
	 * 로컬 마일리지 적립 여부. 서버 권위 경로에서는 false ―
	 * `ApplyStateFromResponse` 가 콜백 **전에** 지갑을 적용하므로 로컬이 또 올리면 이중 계상이다.
	 */
	static bool ShouldGrantLocalMileage(bool bServerAuthoritative);

	/** 다이아 폴백 가능 조건 ― 배치는 티켓 전용(bAllowDiamondFallback=false)이라 단일에서만, 일반 티어는 제외 */
	static bool AllowsDiamondFallback(EGachaTier Tier, int32 RequestedCount);

	/** 중복 클릭 차단 키 ― 티어별로 따로 잠근다(고급 대기 중에 프리미엄이 막히면 안 된다) */
	static FName GachaActionKey(EGachaTier Tier);

	/** 티어별 `/wallet/spend` reason. 다이아 경로가 없는 일반은 NAME_None */
	static FName GachaSpendReason(EGachaTier Tier);

	/** 뽑기 가능 여부 (재화 충분?) */
	UFUNCTION(BlueprintPure, Category = "Gacha")
	bool CanExecuteGachaPull(EGachaTier Tier) const;

	/** 티어별 다이아 폴백 비용 (UI 라벨용 — 하드코딩 중복 방지). 폴백 없으면 0(일반). */
	UFUNCTION(BlueprintPure, Category = "Gacha")
	int32 GetDiamondCost(EGachaTier Tier) const;

	/** 티어별 전용 채용권 타입 (UI 라벨용 — 하드코딩 중복 방지). 라벨과 배치 API가 같은 티켓을 봐야 한다. */
	UFUNCTION(BlueprintPure, Category = "Gacha")
	static EItemType GetTicketTypeForTier(EGachaTier Tier);

	/** 뽑기 결과 고용 확정 + 자동 착석 (만석이면 벤치 유지). PreferredWorkstation = 채용 진입 책상(1순위) */
	UFUNCTION(BlueprintCallable, Category = "Gacha")
	bool ConfirmGachaHire(const FGachaResultData& ResultData, AWorkstationActorBase* PreferredWorkstation = nullptr,
		bool bShouldSave = true);

	/**
	 * 일괄 채용 — 뽑기 순서 유지(사번 정합), 첫 명만 preferred 책상, 세이브 끝 1회.
	 * 중복 ID·정원 검사는 전원 단위로 먼저 막지만, 개별 등록이 실패하면 일부만 고용된 채 false 를 돌려준다 ―
	 * 호출자는 로스터를 다시 읽어 고용되지 않은 결과만 다시 넘겨야 한다(이미 고용된 ID 는 중복으로 거절된다).
	 */
	UFUNCTION(BlueprintCallable, Category = "Gacha")
	bool ConfirmGachaHireBatch(const TArray<FGachaResultData>& Results,
		AWorkstationActorBase* PreferredWorkstation, int32& OutSeatedCount, int32& OutBenchedCount,
		bool bAllowPortraitCaptureInProgress = false);

	/** 남은 정원 (멀티 수량 클램프 분모) — 패널 라벨과 배치 API가 같은 값을 봐야 한다. */
	UFUNCTION(BlueprintPure, Category = "Gacha")
	int32 GetFreeCapacity(int32 BuildingIndex) const;

	/** 뽑기 결과 폐기 */
	UFUNCTION(BlueprintCallable, Category = "Gacha")
	void DiscardGachaResult();

	// ========== 고용 실패분 환급 ==========

	/** 결제 1단위에 딸려 적립되는 마일리지 ― 프리미엄은 티켓·다이아 경로 모두 1회당 1 */
	static int32 MileagePerPaidUnit(EGachaTier Tier);

	/** 천장 카운터를 고용된 뽑기만으로 다시 쌓는다(레전드 이상이면 초기화) */
	static FGachaPityData ReplayPity(const FGachaPityData& Before, const TArray<ELootBoxRarity>& HiredRarities);

	/**
	 * 고용하지 못한 뽑기의 환급 내역(순수 판정). HiredByRoll 은 PaidResults 와 같은 순서·길이.
	 * 결과 목록이 영수증의 직원 ID 순서와 다르면 bValid=false 다.
	 */
	static FRecruitRefundPlan BuildRefundPlan(const FRecruitPullReceipt& Receipt,
		const TArray<FGachaResultData>& PaidResults, const TArray<bool>& HiredByRoll,
		int32 DiamondUnitCost, int32 MileagePerUnit);

	/**
	 * 결제가 끝난 뽑기 중 고용하지 못한 몫을 결제 경로 그대로 환급한다(채용권 또는 다이아 + 딸린 마일리지 회수 + 천장 되돌림).
	 * 결과 목록과 직원 ID 순서가 같은 저장 영수증을 근거로 쓰고, 정산이 끝나면 영수증을 닫는다.
	 * - 기기 경제: 재화·마일리지·천장을 즉시 적용하고 영수증을 닫는다. bShouldSave=false 면 호출자가 세이브 책임.
	 * - 서버 경제: 결제 opId 에 묶인 `POST /recruit/refund` 를 보낸다(UCloudEconomySubsystem::RequestRecruitRefund).
	 *   채용권·다이아·마일리지는 서버가 정하고 응답 state 가 반영한다. 천장(기기 소유)은 서버가 환급을 확정한 뒤 되돌린다.
	 *   영수증은 서버가 확정(성공·거절)할 때까지 남아, 그 전에 앱이 꺼지면 다음 실행이 같은 결제로 다시 요청한다.
	 */
	ERecruitRefundOutcome RefundUnhiredPulls(const TArray<FGachaResultData>& PaidResults,
		const TArray<bool>& HiredByRoll, FRecruitRefundPlan& OutPlan, bool bShouldSave = true);

	/** 전원 고용·저장된 뽑기의 영수증을 닫는다. 닫힘은 다음 저장에 실린다 ― 그 전에 꺼져도 재실행 정산이 전원 고용을 보고 닫는다 */
	void CloseCommittedPull(const TArray<FGachaResultData>& PaidResults);

	// ========== 천장 / 마일리지 ==========

	/** 현재 Pity 카운트 반환 */
	UFUNCTION(BlueprintPure, Category = "Gacha|Pity")
	int32 GetPityCount(EGachaTier Tier) const;

	/** 현재 마일리지 포인트 반환 */
	UFUNCTION(BlueprintPure, Category = "Gacha|Mileage")
	int32 GetMileagePoints() const;

	/** 기본 확률표(DT_GachaRarityOdds, 일반은 HR 파워 보간). 천장 미반영, 0% 등급은 빠진다 */
	UFUNCTION(BlueprintCallable, Category = "Gacha|Probability")
	TArray<FGachaRarityChance> GetProbabilityTableForUI(EGachaTier Tier, int32 HRPower) const;

	/** 현재 천장 카운터로 본 다음 1회 확률표 ― RollPotentialRarity 가 굴리는 표와 같다. 일반은 기본표와 같다 */
	UFUNCTION(BlueprintCallable, Category = "Gacha|Probability")
	TArray<FGachaRarityChance> GetNextPullProbabilityTableForUI(EGachaTier Tier, int32 HRPower) const;

	/** 티어의 천장·마일리지 규칙(DT_GachaPityRule). 일반 = nullptr. HardPity = 레전드 확정 회차 */
	const FGachaPityRuleRow* GetPityRule(EGachaTier Tier) const;

	/** 마일리지 차감 (상점 등 외부 결제용, 부족 시 false). bShouldSave=false면 호출자가 세이브 책임 */
	UFUNCTION(BlueprintCallable, Category = "Gacha|Mileage")
	bool SpendMileage(int32 Points, bool bShouldSave = true);

	// ========== HR 파워 ==========

	/** 건물의 HR 직원 강화레벨과 HR 특성 효과를 각각 계산한다. */
	FRecruitmentHRPowerBreakdown GetHRPowerBreakdown(int32 BuildingIndex) const;

	/** 건물의 HR 파워 계산 (HR 직원 강화레벨 + HR 특성 효과) */
	UFUNCTION(BlueprintPure, Category = "Gacha|HR")
	int32 GetHRPower(int32 BuildingIndex) const;

	// ========== 가챠 델리게이트 ==========

	DECLARE_MULTICAST_DELEGATE_OneParam(FOnGachaPullCompleted, const FGachaResultData& /*Result*/);
	FOnGachaPullCompleted OnGachaPullCompleted;

	DECLARE_MULTICAST_DELEGATE_OneParam(FOnMileageChanged, int32 /*NewPoints*/);
	FOnMileageChanged OnMileageChanged;

	// ========== 가챠 세이브/로드 ==========

	const FGachaRecruitmentData& GetGachaData() const { return GachaData; }
	void SetGachaData(const FGachaRecruitmentData& InData) { GachaData = InData; }

	// ========== 오피스 채용 데이터 초기화 ==========

	UFUNCTION(BlueprintCallable, Category = "OfficeRecruitment|Setup")
	void InitializeOfficeRecruitment(int32 BuildingIndex);

	UFUNCTION(BlueprintCallable, Category = "OfficeRecruitment|Setup")
	void RemoveOfficeRecruitment(int32 BuildingIndex);

	/** 현재 월드의 완공된 회사 건물이 제공하는 영구 직원 정원 합계. 계산 실패 시 bOutComplete=false. */
	int32 GetTotalPermanentEmployeeCapacity(bool& bOutComplete) const;

	/** 계정 정원 최고치의 증가분만 일반 채용권으로 지급한다. 반환값은 이번 지급량. bShowRewardToast=false면 호출자가 획득 안내를 담당한다. */
	int32 ReconcilePermanentCapacityTickets(bool bShouldSave = true, bool bShowRewardToast = true);

	// ========== 오피스 데이터 접근 ==========

	FOfficeRecruitmentData* GetOrCreateOfficeData(int32 BuildingIndex);

	const TMap<int32, FOfficeRecruitmentData>& GetOfficeRecruitmentMap() const { return OfficeRecruitmentMap; }
	void SetOfficeRecruitmentMap(const TMap<int32, FOfficeRecruitmentData>& InMap) { OfficeRecruitmentMap = InMap; }

	// 이 건물 누적 채용 수 (사원증 사번용)
	int32 GetTotalHiredCount(int32 BuildingIndex) const;

	// ========== 튜토리얼 직능 보정 ==========

	// 다음 N회 뽑기의 주 직능을 지정한다. 세이브하지 않는다 — 미션 활성화 때마다 재시드된다.
	void SeedForcedPrimaryDisciplines(const TArray<EProductionDiscipline>& InDisciplines);

private:
	friend struct FRecruitmentOddsTestAccessor;

	bool ConfirmGachaHireInternal(const FGachaResultData& ResultData, AWorkstationActorBase* PreferredWorkstation,
		bool bShouldSave, bool bBatchHire);
	// ========== 가챠 내부 로직 ==========

	// PullNumber = 이번에 할 뽑기의 회차(카운터 + 1). 소프트 천장 보정(레전드 +N%p, 아래 등급에서 같은 양을 뺌)·하드 천장 확정을 반영, 합 100 유지
	TArray<FGachaRarityChance> BuildNextPullTable(EGachaTier Tier, int32 HRPower, int32 PullNumber) const;

	// 다음 1회 확률표(BuildNextPullTable)로 잠재능력 등급 롤
	ELootBoxRarity RollPotentialRarity(EGachaTier Tier, int32 HRPower);

	// 재화를 쓰기 전에 굴릴 표가 있는지 본다 ― 없으면 Warning. 고급·프리미엄은 천장 규칙 행도 필요
	bool HasPullOddsData(EGachaTier Tier, int32 BuildingIndex) const;

	// 재화 차감 (채용권 우선 → Diamond 폴백)
	bool DeductGachaCost(EGachaTier Tier, bool bAllowDiamondFallback);

	// 비용 차감 없이 로컬 효과만 적용한다(RNG·피티·초상화·완료 델리게이트).
	// 동기 ExecuteGachaPull 도 차감 뒤 이걸 부른다 ― 결과 생성 경로를 하나로 유지한다.
	// bGrantMileage=false 면 프리미엄 마일리지를 올리지 않는다(서버가 이미 적립한 경로).
	void ApplyLocalPullEffect(EGachaTier Tier, int32 BuildingIndex, FGachaResultData& OutResult, bool bGrantMileage,
		EProductionDiscipline PrimaryDiscipline);

	void SendConsumeThenRoll(EGachaTier Tier, int32 BuildingIndex, int32 RequestedCount, FName ActionKey,
		bool bAllowDiamond, FOnGachaPullDone Done, EProductionDiscipline PrimaryDiscipline);
	void SendSpendThenRoll(EGachaTier Tier, int32 BuildingIndex, FName ActionKey, FOnGachaPullDone Done,
		EProductionDiscipline PrimaryDiscipline);

	// 서버 뽑기의 **유일한** 종료 지점 ― pending 해제가 여기 한 곳이라 짝이 구조적으로 보장된다.
	// 폴백은 여기를 지나지 않는다(pending 을 이어받는다). Route·PaymentOpId = 실제로 결제한 경로와 그 요청 opId(영수증 기록용).
	void FinishServerPull(EGachaTier Tier, int32 BuildingIndex, bool bOk, int32 Rolls, bool bReplayed,
		EGachaPullRoute Route, const FString& PaymentOpId, FName ActionKey, FOnGachaPullDone Done,
		EProductionDiscipline PrimaryDiscipline);

	// 환급된 뽑기의 천장을 되돌린다. 영수증 이후 다른 뽑기가 천장을 움직였으면 되감지 않고 false
	bool RestorePityForRefund(EGachaTier Tier, const FGachaPityData& PityAfterPayment, const FGachaPityData& PityAfterRefund);

	// 서버 환급 확정 콜백 ― 확정(성공·거절)이면 영수증을 닫고, 성공(또는 이미 환급됨)이면 천장도 되돌린 뒤 저장한다
	void HandleServerRefundResult(const FRecruitRefundPlan& Plan, const FString& PaymentOpId,
		const FGachaPityData& PityAfterPayment, const FCloudOpResult& OpResult);

	// 천장이 있는 티어(고급·프리미엄)의 카운터. 일반은 기본값을 돌려주고 쓰기를 무시한다
	FGachaPityData GetPityData(EGachaTier Tier) const;
	void SetPityData(EGachaTier Tier, const FGachaPityData& InPity);

	// ========== 결제 영수증 (GachaData.PendingPullReceipts) ==========

	// 결과 목록과 직원 ID 순서가 같은 영수증의 인덱스. 없으면 INDEX_NONE
	int32 FindPendingReceiptIndex(const TArray<FGachaResultData>& PaidResults) const;

	// 프로세스의 첫 로드에서만 ― 앱이 고용 확정 전에 꺼져 남은 영수증을 다음 틱에 정산하도록 예약한다
	void HandleGameDataLoaded();
	// 저장된 직원 명단으로 고용 여부를 가려 남은 영수증을 정산하고 1회 저장한다
	void SettleRestoredReceipts();
	// 경제가 열리면 계정이 없어 미뤘던 서버 환급을 다시 요청한다
	void HandleEconomyReady(bool bReady);

	bool bRestoredReceiptsChecked = false;

	// 서버 환급을 아직 요청하지 못한 결제(결제 opId → 뽑기 순서 고용 여부). 판정을 다시 하지 않고 이 표시로 재요청한다
	TMap<FString, TArray<bool>> DeferredServerRefunds;

	UCloudEconomySubsystem* GetCloudEconomy() const;

	// 가챠 직원 인스턴스 생성 (+0 인턴, 주 직능 프로필에서 부서 파생)
	FEmployeeInstance GenerateGachaEmployee(ELootBoxRarity PotentialRarity, int32 BuildingIndex,
		EProductionDiscipline PrimaryDiscipline = EProductionDiscipline::Count);

	// ========== 가챠 비용 상수 ==========

	static constexpr int32 AdvancedDiamondCost = 30;
	static constexpr int32 PremiumDiamondCost = 50;

	// ========== 데이터 ==========

	FGachaRecruitmentData GachaData;

	// 튜토리얼 강제 주 직능 — 앞에서부터 소비하고, 비면 기존 랜덤 롤로 복귀한다
	TArray<EProductionDiscipline> ForcedPrimaryQueue;

	UPROPERTY()
	TMap<int32, FOfficeRecruitmentData> OfficeRecruitmentMap;

	// ========== 캐시된 서브시스템 참조 ==========

	UPROPERTY()
	mutable UEmployeeManager* EmployeeManager = nullptr;

	UPROPERTY()
	mutable UTableManagerSubsystem* TableManager = nullptr;

	UEmployeeManager* GetEmployeeManager() const;
	UTableManagerSubsystem* GetTableManager() const;

	bool SaveGameData();
};
