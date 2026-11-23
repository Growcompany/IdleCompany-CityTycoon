// Fill out your copyright notice in the Description page of Project Settings.

#pragma once

#include "CoreMinimal.h"
#include "Subsystems/GameInstanceSubsystem.h"
#include "Containers/Ticker.h"
#include "Enum/CountryType.h"
#include "Enum/CompanyType.h"
#include "Enum/QualityGrade.h"
#include "Data/CloudEconomyData.h"
#include "WorldFactoryManager.generated.h"

class UTexture2D;
struct FEconomyTimeRebase;

/**
 * 공장 업그레이드 종류. UIE_UpgradeSlotHorizon 슬롯 이름과 매핑.
 * 메타데이터/밸런스는 DT_WorldFactoryUpgradeDefinition (FWorldFactoryUpgradeDefinition) 단일 진실 원천.
 */
UENUM(BlueprintType)
enum class EWorldFactoryUpgradeType : uint8
{
	None             UMETA(Hidden),
	LineExpansion    UMETA(DisplayName = "라인 증설"),
	Automation       UMETA(DisplayName = "자동화"),
	QualityControl   UMETA(DisplayName = "품질 관리"),
	StorageExpansion UMETA(DisplayName = "창고 증축"),
	RushProduction   UMETA(DisplayName = "특급 가공"),
};

/**
 * 공장 라인 1개의 상태.
 * Country는 외부 TMap 키로 보관되므로 필드에 없음.
 */
USTRUCT(BlueprintType)
struct FWorldFactoryLineState
{
	GENERATED_BODY()

	UPROPERTY(SaveGame, BlueprintReadOnly)
	int32 LineId = 0;

	// 창고 키 = (CompanyType, ProductIndex)
	UPROPERTY(SaveGame, BlueprintReadOnly)
	ECompanyType CompanyType = ECompanyType::None;

	UPROPERTY(SaveGame, BlueprintReadOnly)
	int32 ProductIndex = 0;

	// 생산 주문서 등급 — 수령한 완제품에 찍힌다(구 WorldMapManager 라인의 StampedGrade 와 같은 규칙).
	UPROPERTY(SaveGame, BlueprintReadOnly)
	EQualityGrade Grade = EQualityGrade::C;

	UPROPERTY(SaveGame, BlueprintReadOnly)
	FText ProductName;

	UPROPERTY(SaveGame, BlueprintReadOnly)
	TSoftObjectPtr<UTexture2D> IconPath;

	UPROPERTY(SaveGame, BlueprintReadOnly)
	float RatePerSecond = 1.0f;

	UPROPERTY(SaveGame, BlueprintReadOnly)
	int64 TargetQty = 0;

	// 경제 시각 lazy 모델의 핵심 — 라인 진행의 기준 시각(UGameClockSubsystem::GetEconomyNowUtc 축, 기기 시계 무관).
	// GetLineState 호출 시 (경제 시각 - StartWallUtc) * RatePerSecond 로 CurrentQty 동적 계산.
	// SaveGame 마킹 → 재시작 후 경제 시각 차이만큼 자동 catch-up (서버 공백은 오프라인 상한까지).
	UPROPERTY(SaveGame, BlueprintReadOnly)
	FDateTime StartWallUtc = FDateTime(0);

	// 정산 전 공백 뒤에 시작한 라인 ― 서버 시각 동기·오프라인 정산이 끝나기 전(실행 직후·비행기 모드·포그라운드 복귀 직후)에 시작했다.
	// 그 공백 동안 돌지 않았으므로 공백이 드러나도 생산하지 않는다(시계가 건너뛴 폭 전체를 함께 옮기고 오프라인 효율 보정도 받지 않음).
	// 진행을 보존하는 재표현(자동화 강화·홀드)은 바꾸지 않는다. 공백 정산이 끝나면 내린다. 정산 전에 껐다 켜도 이어지도록 저장한다
	UPROPERTY(SaveGame)
	bool bStartedAfterUnsettledGap = false;

	// ── 아래 3개는 GetLineState 의 OutState 채우기용 (lazy 계산 결과). 직접 저장 안 함. ──

	UPROPERTY(BlueprintReadOnly)
	int64 CurrentQty = 0;

	UPROPERTY(BlueprintReadOnly)
	double LineElapsedSec = 0.0;

	UPROPERTY(BlueprintReadOnly)
	bool bCompleted = false;
};

/**
 * 국가 1개의 공장 데이터. 라인 배열 + 강화 레벨 + LineId 시퀀스.
 */
USTRUCT(BlueprintType)
struct FCountryFactoryData
{
	GENERATED_BODY()

	UPROPERTY(SaveGame, BlueprintReadOnly)
	TArray<FWorldFactoryLineState> ActiveLines;

	UPROPERTY(SaveGame, BlueprintReadOnly)
	TMap<EWorldFactoryUpgradeType, int32> UpgradeLevels;

	// (회사 타입, 제품 번호, 품질 등급)별로 아직 한 개가 되지 않은 수령 보너스.
	UPROPERTY(SaveGame)
	TMap<FIntVector, double> QualityBonusCarry;

	// 국가별로 LineId 독립 시퀀스
	UPROPERTY(SaveGame)
	int32 NextLineId = 1;
};

/**
 * UWorldFactoryManager
 * 월드맵 국가별 배치 생산 백엔드. 국가마다 독립된 라인/강화 데이터를 관리.
 *
 * 모든 API는 ECountryType을 첫 인자로 받아 해당 국가 공장을 조작.
 * 델리게이트도 국가 정보 포함하여 브로드캐스트.
 */
UCLASS()
class COMPANYGROWTHRENEWAL_API UWorldFactoryManager : public UGameInstanceSubsystem
{
	GENERATED_BODY()

public:
	DECLARE_DYNAMIC_MULTICAST_DELEGATE_TwoParams(FOnWorldFactoryLineStarted,
		ECountryType, Country, FWorldFactoryLineState, LineState);
	DECLARE_DYNAMIC_MULTICAST_DELEGATE_ThreeParams(FOnWorldFactoryLineProgressed,
		ECountryType, Country, int32, LineId, int64, CurrentQty);
	DECLARE_DYNAMIC_MULTICAST_DELEGATE_TwoParams(FOnWorldFactoryLineCompleted,
		ECountryType, Country, int32, LineId);
	DECLARE_DYNAMIC_MULTICAST_DELEGATE_ThreeParams(FOnWorldFactoryLineClaimed,
		ECountryType, Country, int32, LineId, int64, FinalQty);
	DECLARE_DYNAMIC_MULTICAST_DELEGATE_TwoParams(FOnWorldFactoryLineRemoved,
		ECountryType, Country, int32, LineId);
	DECLARE_DYNAMIC_MULTICAST_DELEGATE_ThreeParams(FOnWorldFactoryUpgradeChanged,
		ECountryType, Country, EWorldFactoryUpgradeType, UpgradeType, int32, NewLevel);

	UPROPERTY(BlueprintAssignable, Category = "WorldFactory|Events")
	FOnWorldFactoryLineStarted OnLineStarted;

	UPROPERTY(BlueprintAssignable, Category = "WorldFactory|Events")
	FOnWorldFactoryLineProgressed OnLineProgressed;

	UPROPERTY(BlueprintAssignable, Category = "WorldFactory|Events")
	FOnWorldFactoryLineCompleted OnLineCompleted;

	// 수령 성공 시 해당 배치를 소진하고 라인을 비운다.
	UPROPERTY(BlueprintAssignable, Category = "WorldFactory|Events")
	FOnWorldFactoryLineClaimed OnLineClaimed;

	UPROPERTY(BlueprintAssignable, Category = "WorldFactory|Events")
	FOnWorldFactoryLineRemoved OnLineRemoved;

	UPROPERTY(BlueprintAssignable, Category = "WorldFactory|Events")
	FOnWorldFactoryUpgradeChanged OnUpgradeChanged;

	// UE5 기본 자동 등록이 일부 환경에서 skip 되는 케이스 차단 — 명시적 true 반환으로 강제 등록.
	// (프로젝트 컨벤션: ProjectOperationManager / ProductionOrderManager 와 동일 패턴)
	virtual bool ShouldCreateSubsystem(UObject* Outer) const override { return true; }
	virtual void Initialize(FSubsystemCollectionBase& Collection) override;
	virtual void Deinitialize() override;

	// ── 생산 라인 (Country별) ──
	UFUNCTION(BlueprintCallable, Category = "WorldFactory")
	int32 StartProduction(ECountryType Country, ECompanyType CompanyType, int32 ProductIndex, const FText& ProductName,
		const TSoftObjectPtr<UTexture2D>& IconPath, float BaseRatePerSecond, int64 TargetQty,
		EQualityGrade Grade = EQualityGrade::C);

	UFUNCTION(BlueprintCallable, Category = "WorldFactory")
	bool InstantFinishLine(ECountryType Country, int32 LineId);

	int64 GetInstantFinishCost(ECountryType Country, int32 LineId) const;
	bool IsInstantFinishPending(ECountryType Country, int32 LineId) const;
	void RequestInstantFinish(ECountryType Country, int32 LineId, int64 MaxAcceptedCost,
		FOnCloudEconomyOpDone Done);

	// [dev 프리셋] 라인 진행도를 임의 비율로 되돌린다.
	// 진행도의 유일한 원천이 시작 시각이라 백데이트 말고는 중간 % 를 만들 방법이 없다
	// (StartProduction 은 항상 UtcNow 를 박고, InstantFinishLine 은 100% 로만 점프).
	bool SeedLineProgress(ECountryType Country, int32 LineId, float ProgressRatio);

	// 완료 라인의 수량을 완제품 창고에 한 번만 넣고 라인을 비운다.
	UFUNCTION(BlueprintCallable, Category = "WorldFactory")
	bool ClaimLine(ECountryType Country, int32 LineId);

	// 수령한 실제 완제품 수량(품질 보너스 포함). 실패하거나 이미 수령한 라인은 0.
	// bShouldSave=false 면 창고 지급만 하고 저장은 호출부가 일괄 수령 끝에 1회 건다.
	int64 ClaimLineAndGetQuantity(ECountryType Country, int32 LineId, bool bShouldSave = true);

	// 수령 없이 라인을 걷어낸다(현재 치트 Fac_ClearLines).
	bool RemoveLine(ECountryType Country, int32 LineId);

	UFUNCTION(BlueprintPure, Category = "WorldFactory")
	TArray<FWorldFactoryLineState> GetActiveLines(ECountryType Country) const;

	UFUNCTION(BlueprintPure, Category = "WorldFactory")
	int32 GetActiveLineCount(ECountryType Country) const;

	// 공장 데이터가 등록된 모든 국가 반환 — CollectAll 같은 전역 순회에 사용.
	UFUNCTION(BlueprintPure, Category = "WorldFactory")
	TArray<ECountryType> GetActiveCountries() const;

	UFUNCTION(BlueprintPure, Category = "WorldFactory")
	bool GetLineState(ECountryType Country, int32 LineId, FWorldFactoryLineState& OutState) const;

	// ── 강화 (Country별) ──
	UFUNCTION(BlueprintPure, Category = "WorldFactory|Upgrade")
	int32 GetUpgradeLevel(ECountryType Country, EWorldFactoryUpgradeType UpgradeType) const;

	UFUNCTION(BlueprintCallable, Category = "WorldFactory|Upgrade")
	bool UpgradeLevelUp(ECountryType Country, EWorldFactoryUpgradeType UpgradeType);

	UFUNCTION(BlueprintPure, Category = "WorldFactory|Upgrade")
	int32 GetMaxLines(ECountryType Country) const;

	UFUNCTION(BlueprintPure, Category = "WorldFactory|Upgrade")
	float GetSpeedMultiplier(ECountryType Country) const;

	UFUNCTION(BlueprintPure, Category = "WorldFactory|Production")
	float GetSpecialtySpeedMultiplier(ECountryType Country, ECompanyType CompanyType, int32 ProductIndex) const;

	// 영구 자동화와 제품 특화의 합성 배율. 홀드 가속은 라인 조회 시 별도로 적용한다.
	UFUNCTION(BlueprintPure, Category = "WorldFactory|Production")
	float GetProductSpeedMultiplier(ECountryType Country, ECompanyType CompanyType, int32 ProductIndex) const;

	bool SetHoldBoostActive(ECountryType Country, bool bActive);
	void ClearHoldBoost();
	float GetHoldBoostMultiplier(ECountryType Country) const;

	UFUNCTION(BlueprintPure, Category = "WorldFactory|Upgrade")
	float GetRewardMultiplier(ECountryType Country) const;

	UFUNCTION(BlueprintPure, Category = "WorldFactory|Upgrade")
	int64 GetVaultCapacity(ECountryType Country) const;

	UFUNCTION(BlueprintPure, Category = "WorldFactory|Upgrade")
	float GetInstantFinishDiscount(ECountryType Country) const;

	// 다음 레벨 업그레이드 비용 (DT 의 BaseCost * CostGrowthRate^CurrentLevel)
	UFUNCTION(BlueprintPure, Category = "WorldFactory|Upgrade")
	int64 GetUpgradeCost(ECountryType Country, EWorldFactoryUpgradeType UpgradeType) const;

	// ── SaveLoad 직렬화 ──
	// 저장본의 라인 시각은 항상 기본 속도 기준이다. Serialize 는 홀드 중인 나라의 진행을 기본 속도 timestamp 로 바꿔 내보내고,
	// Load 는 라이브 홀드를 유지한 채 그 나라 라인만 홀드 속도 시계로 되돌린다. 홀드 여부 자체는 저장하지 않는다.
	void SerializeForSave(TMap<ECountryType, FCountryFactoryData>& OutData) const;
	void LoadFromSave(const TMap<ECountryType, FCountryFactoryData>& InData);

	// 세션 OnOfflineGainsRequested 리스너 — 서버 경과 초 기반 catchup. 빌딩과 동일 listener 패턴.
	// EffectiveOffline = OfflineSeconds * 0.2 (빌딩 OfflineTimeProgressRate 와 통일).
	// 시간 캡(12h)은 서버가 이미 적용함 — 여기선 받은 값 그대로 사용.
	// 정산 전 공백 뒤에 시작한 라인은 그 구간에 돌지 않았으므로 보정하지 않는다(보정하면 공백 몫을 받지 않은 라인이 멈춘다).
	void ApplyServerOfflineCatchup(float OfflineSeconds);

private:
	friend class FGameClockEconomyClockTest;

	// 오프라인 효율 — 빌딩 SaveLoadManager.cpp:174 의 OfflineTimeProgressRate 와 통일
	static constexpr double OfflineEfficiencyMultiplier = 0.2;
	// 국가별 공장 데이터 저장
	UPROPERTY()
	TMap<ECountryType, FCountryFactoryData> CountryFactories;
	ECountryType ActiveHoldCountry = ECountryType::None;

	// RushProduction 할인 안전 상한 (전액 무료 차단). 그 외 모든 밸런스는 DT 단일 진실.
	static constexpr float RushDiscountHardCap = 0.95f;

	FCountryFactoryData& GetOrCreateFactory(ECountryType Country);
	const FCountryFactoryData* FindFactory(ECountryType Country) const;

	// DT 행 조회 헬퍼. row 없으면 false → 호출부가 0 / 기본 multiplier 폴백.
	bool GetUpgradeDef(EWorldFactoryUpgradeType Type, struct FWorldFactoryUpgradeDefinition& OutDef) const;

	int32 FindLineIndexById(const FCountryFactoryData& Factory, int32 LineId) const;
	bool BuildInstantFinishQuote(ECountryType Country, int32 LineId, int64& OutCost,
		FCloudMeta& OutMeta) const;
	void RebaseHoldCountry(ECountryType Country, float NewMultiplier);

	// 라인 진행 판정의 기준 시각 = 경제 시계(기기 시계 무관)
	FDateTime GetEconomyNow() const;

	// 경제 시계가 건너뛴 만큼 라인 시각을 옮긴다 ― 정산 전 공백 뒤에 시작한 라인은 건너뛴 폭 전체(GameClock OnEconomyTimeRebased 리스너)
	void HandleEconomyTimeRebased(const FEconomyTimeRebase& Rebase);

	// 시각 동기와 오프라인 정산이 모두 끝났으면 라인의 공백 뒤 표시를 내린다 ― 이후의 공백(다음 복귀)은 이 라인들도 겪는다
	void ReleaseSettledGapMarks();
};
