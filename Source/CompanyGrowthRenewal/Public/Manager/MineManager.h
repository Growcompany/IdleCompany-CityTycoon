// Fill out your copyright notice in the Description page of Project Settings.

#pragma once

#include "CoreMinimal.h"
#include "Subsystems/GameInstanceSubsystem.h"
#include "Containers/Ticker.h"
#include "Enum/CountryType.h"
#include "Enum/ResourceType.h"
#include "Data/CloudEconomyData.h"
#include "MineManager.generated.h"

class UTexture2D;
struct FEconomyTimeRebase;

/**
 * 채광 강화 종류. UIE_UpgradeSlotHorizon 슬롯 이름과 매핑.
 * GDD_FACTORY.md A-1 (자동 채취 속도) + A-2 (저장 한도) 2종.
 * 메타데이터/밸런스는 DT_MineUpgradeDefinition (FMineUpgradeDefinition) 단일 진실 원천.
 */
UENUM(BlueprintType)
enum class EMineUpgradeType : uint8
{
	None                   UMETA(Hidden),
	MiningRate             UMETA(DisplayName = "채광 속도"),
	MiningStorage          UMETA(DisplayName = "창고 한도"),
	LineExpansion          UMETA(DisplayName = "라인 증설"),
	OfflineCatchupBoost    UMETA(DisplayName = "오프라인 효율"),
};

/**
 * 영구 채광 라인 1개의 상태. 같은 자원의 라인을 여러 개 설치할 수 있다.
 * 공장 라인과 달리 영구 상시 라인 — 한도 도달 시 정지하지만 사라지지 않음.
 */
USTRUCT(BlueprintType)
struct FMineLineState
{
	GENERATED_BODY()

	UPROPERTY(SaveGame, BlueprintReadOnly)
	EResourceType Resource = EResourceType::None;

	// 영구 라인 배열의 자리. 조회/생성 시 채우며 저장된 배열 순서가 식별 기준이다.
	UPROPERTY(BlueprintReadOnly)
	int32 LineIndex = INDEX_NONE;

	// 분당 기본 채취량 / 60. 강화로 배율 적용된 실효치는 매니저의 GetEffectiveRatePerMinute 참조.
	UPROPERTY(SaveGame, BlueprintReadOnly)
	float BaseRatePerSecond = 0.0f;

	// 경제 시각 lazy 모델의 핵심 — 라인 진행의 기준 시각(UGameClockSubsystem::GetEconomyNowUtc 축, 기기 시계 무관).
	// GetLineState 호출 시 (경제 시각 - StartWallUtc) * Rate 로 CurrentQty 동적 계산.
	// SaveGame 마킹 → 재시작 후 경제 시각 차이만큼 자동 catch-up (서버 공백은 오프라인 상한까지).
	UPROPERTY(SaveGame, BlueprintReadOnly)
	FDateTime StartWallUtc = FDateTime(0);

	// 정산 전 공백 뒤에 새로 출발한 라인 ― 서버 시각 동기·오프라인 정산이 끝나기 전(실행 직후·비행기 모드·포그라운드 복귀 직후)에
	// 설치되거나 창고 가득·즉시 채움으로 시계가 지금으로 당겨졌다. 그 공백 동안 돌지 않았으므로 공백이 드러나도 생산하지 않는다
	// (시계가 건너뛴 폭 전체를 함께 옮기고 오프라인 보너스도 받지 않음). 진행을 보존하는 재표현(강화·홀드·정산 소비)은 바꾸지 않는다.
	// 공백 정산이 끝나면 내린다. 정산 전에 껐다 켜도 이어지도록 저장한다
	UPROPERTY(SaveGame)
	bool bStartedAfterUnsettledGap = false;

	// ── 아래 3개는 GetLineState 의 OutState 채우기용 (lazy 계산 결과). 직접 저장 안 함. ──

	UPROPERTY(BlueprintReadOnly)
	int64 CurrentQty = 0;

	UPROPERTY(BlueprintReadOnly)
	bool bSaturated = false;

	// 표시용 — 다음 1개까지 진행도 (0~1).
	UPROPERTY()
	float PendingFraction = 0.0f;
};

/**
 * 자원 1종의 입고 표시값. 원자재 창고 보유량에 아직 옮기지 않은 채광분을 더한 값이다.
 */
USTRUCT(BlueprintType)
struct FMineIntakeState
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly)
	int64 Stock = 0;

	UPROPERTY(BlueprintReadOnly)
	int64 Cap = 0;

	UPROPERTY(BlueprintReadOnly)
	float RatePerMinute = 0.0f;

	UPROPERTY(BlueprintReadOnly)
	bool bFull = false;

	UPROPERTY(BlueprintReadOnly)
	double SecondsToFull = 0.0;
};

/**
 * 국가 1개의 채광 데이터.
 */
USTRUCT(BlueprintType)
struct FCountryMineData
{
	GENERATED_BODY()

	UPROPERTY(SaveGame, BlueprintReadOnly)
	TArray<FMineLineState> ActiveLines;

	UPROPERTY(SaveGame, BlueprintReadOnly)
	TMap<EMineUpgradeType, int32> UpgradeLevels;
};

/**
 * UMineManager
 * 월드맵 국가별 채광 백엔드. 캔 자원은 원자재 창고(ResourceItemManager)로 바로 들어오고,
 * 창고 보유량이 그 자원 라인의 한도에 닿으면 채광이 멈춘다.
 *
 * 국가별 생산·강화 API는 ECountryType으로 해당 국가 채광장을 지정한다.
 * UWorldFactoryManager(배치 모델)와 다른 연속 누적 모델.
 */
UCLASS()
class COMPANYGROWTHRENEWAL_API UMineManager : public UGameInstanceSubsystem
{
	GENERATED_BODY()

public:
	static constexpr int32 MaxLineCount = 9;

	DECLARE_DYNAMIC_MULTICAST_DELEGATE_TwoParams(FOnMineLineCreated,
		ECountryType, Country, FMineLineState, LineState);
	DECLARE_DYNAMIC_MULTICAST_DELEGATE_ThreeParams(FOnMineLineStorageChanged,
		ECountryType, Country, EResourceType, Resource, int64, NewQty);
	DECLARE_DYNAMIC_MULTICAST_DELEGATE_ThreeParams(FOnMineResourceIntake,
		ECountryType, Country, EResourceType, Resource, int64, Qty);
	DECLARE_DYNAMIC_MULTICAST_DELEGATE_ThreeParams(FOnMineIntakeFullChanged,
		ECountryType, Country, EResourceType, Resource, bool, bFull);
	// 라인이 ActiveLines 에서 빠질 때. 현재 방송처가 없다.
	DECLARE_DYNAMIC_MULTICAST_DELEGATE_TwoParams(FOnMineLineRemoved,
		ECountryType, Country, EResourceType, Resource);
	DECLARE_DYNAMIC_MULTICAST_DELEGATE_ThreeParams(FOnMineUpgradeChanged,
		ECountryType, Country, EMineUpgradeType, UpgradeType, int32, NewLevel);

	UPROPERTY(BlueprintAssignable, Category = "Mine|Events")
	FOnMineLineCreated OnLineCreated;

	UPROPERTY(BlueprintAssignable, Category = "Mine|Events")
	FOnMineLineStorageChanged OnLineStorageChanged;

	UPROPERTY(BlueprintAssignable, Category = "Mine|Events")
	FOnMineResourceIntake OnResourceIntake;

	UPROPERTY(BlueprintAssignable, Category = "Mine|Events")
	FOnMineIntakeFullChanged OnIntakeFullChanged;

	UPROPERTY(BlueprintAssignable, Category = "Mine|Events")
	FOnMineLineRemoved OnLineRemoved;

	UPROPERTY(BlueprintAssignable, Category = "Mine|Events")
	FOnMineUpgradeChanged OnUpgradeChanged;

	// UE5 기본 자동 등록이 일부 환경에서 skip 되는 케이스 차단 — 명시적 true 반환으로 강제 등록.
	// (프로젝트 컨벤션: ProjectOperationManager / ProductionOrderManager 와 동일 패턴)
	virtual bool ShouldCreateSubsystem(UObject* Outer) const override { return true; }
	virtual void Initialize(FSubsystemCollectionBase& Collection) override;
	virtual void Deinitialize() override;

	// 국가 데이터 초기화 (라인은 자동 생성하지 않음, 사용자가 CreateMineLine 으로 명시 추가).
	UFUNCTION(BlueprintCallable, Category = "Mine")
	void EnsureCountryLines(ECountryType Country);

	// 라인 신규 생성. 열린 슬롯과 국가 자원 풀을 검사하며 같은 자원도 추가할 수 있다.
	// 각 라인의 저장 한도는 현재 국가 MiningStorage 강화 값을 사용한다.
	UFUNCTION(BlueprintCallable, Category = "Mine")
	bool CreateMineLine(ECountryType Country, EResourceType Resource);

	// 빈 슬롯에 추가 설치할 수 있는 국가 자원 목록. 설치된 자원도 포함한다.
	UFUNCTION(BlueprintPure, Category = "Mine")
	TArray<EResourceType> GetAvailableResources(ECountryType Country) const;

	// 채광 데이터가 등록된 모든 국가 반환 — CollectAll 같은 전역 순회에 사용.
	UFUNCTION(BlueprintPure, Category = "Mine")
	TArray<ECountryType> GetActiveCountries() const;

	// 라인이 캔 양을 원자재 창고로 옮긴다(한도까지). 넣은 양을 반환한다.
	// 창고가 이미 한도 이상이면 라인 시계를 지금으로 당겨 채광을 멈춘다.
	int64 SettleIntake(ECountryType Country, EResourceType Resource);

	// 모든 나라·라인을 정산한다. 틱·화면 열기·소비 직전·저장 직전에 부른다.
	UFUNCTION(BlueprintCallable, Category = "Mine")
	void SettleAllIntake();

	// 라인이 없으면 false. Stock 은 미정산분을 더한 표시값.
	UFUNCTION(BlueprintPure, Category = "Mine")
	bool GetIntakeState(ECountryType Country, EResourceType Resource, FMineIntakeState& Out) const;

	bool IsCountryAnyFull(ECountryType Country) const;
	// 라인이 하나도 없으면 false.
	bool IsCountryAllFull(ECountryType Country) const;

	// 창고를 한도까지 즉시 채움 (다이아 결제 등 비용은 호출자 책임 — 매니저는 상태 변경만).
	// 이미 가득이거나 한도<=0 이면 false 반환.
	UFUNCTION(BlueprintCallable, Category = "Mine")
	bool InstantFinishLine(ECountryType Country, EResourceType Resource);

	// 표시와 결제가 같은 견적(창고 남은 칸을 채우는 시간)을 사용한다. 0이면 가득이거나 구매할 수 없다.
	int64 GetInstantFinishCost(ECountryType Country, EResourceType Resource) const;
	bool IsInstantFinishPending(ECountryType Country, EResourceType Resource) const;
	void RequestInstantFinish(ECountryType Country, EResourceType Resource, int64 MaxAcceptedCost,
		FOnCloudEconomyOpDone Done);

	// 결제로 창고를 채운 직후 CloudEconomy 가 부른다. 입고·가득 상태 방송만 한다.
	void NotifyInstantFill(ECountryType Country, EResourceType Resource, int64 Quantity);

	// [dev 프리셋] 채광 라인 적재량을 한도의 임의 비율로 만든다 (InstantFinishLine 은 100% 로만 채움).
	bool SeedLineProgress(ECountryType Country, EResourceType Resource, float ProgressRatio);

	UFUNCTION(BlueprintPure, Category = "Mine")
	TArray<FMineLineState> GetMineLines(ECountryType Country) const;

	// 같은 자원의 미정산 생산/기본 속도 합산. 개별 라인은 GetLineStateByIndex로 조회한다.
	UFUNCTION(BlueprintPure, Category = "Mine")
	bool GetLineState(ECountryType Country, EResourceType Resource, FMineLineState& OutState) const;

	// 개별 라인의 시계·속도·미정산량. 가득 상태는 같은 자원의 공유 창고를 따른다.
	UFUNCTION(BlueprintPure, Category = "Mine")
	bool GetLineStateByIndex(ECountryType Country, int32 LineIndex, FMineLineState& OutState) const;

	UFUNCTION(BlueprintPure, Category = "Mine")
	int32 GetActiveLineCount(ECountryType Country) const;

	// ── 강화 (Country별) ──
	UFUNCTION(BlueprintPure, Category = "Mine|Upgrade")
	int32 GetUpgradeLevel(ECountryType Country, EMineUpgradeType UpgradeType) const;

	UFUNCTION(BlueprintCallable, Category = "Mine|Upgrade")
	bool UpgradeLevelUp(ECountryType Country, EMineUpgradeType UpgradeType);

	UFUNCTION(BlueprintPure, Category = "Mine|Upgrade")
	int64 GetUpgradeCost(ECountryType Country, EMineUpgradeType UpgradeType) const;

	UFUNCTION(BlueprintPure, Category = "Mine|Upgrade")
	float GetRateMultiplier(ECountryType Country) const;

	bool SetHoldBoostActive(ECountryType Country, bool bActive);
	void ClearHoldBoost();
	float GetHoldBoostMultiplier(ECountryType Country) const;

	UFUNCTION(BlueprintPure, Category = "Mine|Upgrade")
	int64 GetMaxStorage(ECountryType Country) const;

	// 같은 자원 라인 수만큼 현재 국가의 1라인 저장 한도를 합산한다.
	// 설치된 라인이 없으면 국가 1라인 한도, Resource==None이면 0이다.
	UFUNCTION(BlueprintPure, Category = "Mine|Upgrade")
	int64 GetEffectiveMaxStorage(ECountryType Country, EResourceType Resource) const;

	// 동시 활성 가능한 라인 수 (LineExpansion 강화로 증가).
	UFUNCTION(BlueprintPure, Category = "Mine|Upgrade")
	int32 GetMaxLines(ECountryType Country) const;

	// 국가 DT에 등록된 서로 다른 채굴 가능 자원 수. 설치 가능한 라인 수와 독립적이다.
	int32 GetResourceLineCap(ECountryType Country) const;

	// 오프라인 catchup 효율 보너스 (0.0~0.5). 1.0x 기본에 곱해짐 → 강화 시 최대 1.5x.
	UFUNCTION(BlueprintPure, Category = "Mine|Upgrade")
	float GetOfflineCatchupBoost(ECountryType Country) const;

	UFUNCTION(BlueprintPure, Category = "Mine")
	float GetEffectiveRatePerMinute(ECountryType Country, EResourceType Resource) const;

	// 라인 설치 비용 = ResourceInfo.BasePrice. 저장 강화와 독립적이며 BasePrice 0 이면 무료.
	// MinePicker 카드 표시 + CreateMineLine 차감 양쪽에서 사용 (단일 진실 원천).
	UFUNCTION(BlueprintPure, Category = "Mine")
	int64 GetCreateLineCost(EResourceType Resource) const;

	// ── SaveLoad (SaveLoadManager 전용) ──
	// 저장본의 라인 시각은 항상 기본 속도 기준이다. Serialize 는 홀드 중인 나라의 진행을 기본 속도 timestamp 로 바꿔 내보내고,
	// Load 는 라이브 홀드를 유지한 채 그 나라 라인만 홀드 속도 시계로 되돌린다. 홀드 여부 자체는 저장하지 않는다.
	// 정산은 SaveLoadManager::BuildCurrentSnapshot 이 자원을 읽기 전에 한다.
	UFUNCTION(BlueprintCallable, Category = "Mine|SaveLoad")
	void SerializeForSave(TMap<ECountryType, FCountryMineData>& OutData);

	UFUNCTION(BlueprintCallable, Category = "Mine|SaveLoad")
	void LoadFromSave(const TMap<ECountryType, FCountryMineData>& InData);

	// 세션 OnOfflineGainsRequested 리스너 — 서버 경과 초 기반 catchup (서버가 12h 캡 이미 적용).
	// Mine 은 Storage 한도 자연 캡 → 1.0x 효율 (빌딩 VaultCap 과 같은 논리). 정산 전 공백 뒤에 출발한 라인은 보너스를 받지 않는다.
	void ApplyServerOfflineCatchup(float OfflineSeconds);

	// ── Debug ──
	// 모든 자원 창고를 한도까지 채움.
	UFUNCTION(BlueprintCallable, Category = "Mine|Debug")
	void DebugFillAllLines(ECountryType Country);

private:
	friend class FGameClockEconomyClockTest;

	UPROPERTY()
	TMap<ECountryType, FCountryMineData> CountryMines;
	ECountryType ActiveHoldCountry = ECountryType::None;

	FTSTicker::FDelegateHandle TickerHandle;

	double IntakeTickAccum = 0.0;

	// 가득 상태가 바뀔 때만 방송하려고 직전 상태를 기억한다. 저장하지 않는다.
	TSet<uint32> FullIntakeKeys;

	static constexpr float MineTickInterval = 0.25f;

	// OfflineCatchupBoost hard cap (50% 보너스 한계)
	static constexpr float OfflineCatchupBoostHardCap = 0.5f;

	FCountryMineData& GetOrCreateMine(ECountryType Country);
	const FCountryMineData* FindMine(ECountryType Country) const;

	bool GetUpgradeDef(EMineUpgradeType Type, struct FMineUpgradeDefinition& OutDef) const;

	bool TickInternal(float DeltaTime);

	// 라인 진행 판정의 기준 시각 = 경제 시계(기기 시계 무관)
	FDateTime GetEconomyNow() const;

	// 경제 시계가 건너뛴 만큼 라인 시각을 옮긴다 ― 정산 전 공백 뒤에 출발한 라인은 건너뛴 폭 전체(GameClock OnEconomyTimeRebased 리스너)
	void HandleEconomyTimeRebased(const FEconomyTimeRebase& Rebase);

	// 시각 동기와 오프라인 정산이 모두 끝났으면 라인의 공백 뒤 표시를 내린다 ― 이후의 공백(다음 복귀)은 이 라인들도 겪는다
	void ReleaseSettledGapMarks();

	// 이 자원의 라인 시계를 지금으로 당겨 새로 출발시킨다(창고 가득·즉시 채움). 정산 전 공백 뒤라면 그 공백을 생산하지 않게 표시한다
	void RestartResourceLines(FCountryMineData& Mine, EResourceType Resource, const FDateTime& Now);

	int32 FindLineIndexByResource(const FCountryMineData& Mine, EResourceType Resource) const;
	int64 GetWarehouseStock(EResourceType Resource) const;
	void UpdateIntakeFull(ECountryType Country, EResourceType Resource, bool bFull);
	void RebaseHoldCountry(ECountryType Country, float NewMultiplier);
	bool BuildInstantFinishQuote(ECountryType Country, EResourceType Resource, int64& OutCost,
		FCloudMeta& OutMeta) const;
};
