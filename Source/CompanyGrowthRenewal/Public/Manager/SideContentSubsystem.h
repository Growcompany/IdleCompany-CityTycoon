#pragma once

#include "CoreMinimal.h"
#include "Subsystems/GameInstanceSubsystem.h"
#include "Data/SideContentSaveData.h"
#include "Data/SideSkylineTypes.h"
#include "Data/SideTrainingTypes.h"
#include "Table/MissionTable.h"
#include "SideContentSubsystem.generated.h"

/** 출발을 막는 이유. UI 가 문구를 고르는 단일 기준 — 화면마다 다른 문장을 쓰지 않는다. */
UENUM(BlueprintType)
enum class EDispatchBlockReason : uint8
{
	None = 0,
	NoCard,
	SlotBusy,
	CompanyLocked,
	CrewCountMismatch,
	CrewUnavailable,
	DisciplineShort
};

class UTableManagerSubsystem;
struct FEmployeeInstance;
struct FSkylineTowerRow;

/** 스카이라인 판정이 읽는 바깥 상태 한 묶음. 게임에서는 매니저에서 모으고, 테스트는 직접 채운다. */
struct FSkylineEnv
{
	UTableManagerSubsystem* Tables = nullptr;
	const TArray<FEmployeeInstance>* Roster = nullptr;
	/** 직원의 AssignedBuildingIndex → 그 건물의 산업. */
	TMap<int32, ECompanyType> BuildingIndustry;
	TSet<ECompanyType> AvailableIndustries;
	TSet<ECompanyType> UnlockedIndustries;
	int32 HQLevel = 0;
	/** 메뉴 타일 해금과 같은 값(DT_MenuUnlock SkylineTile). 행이 없으면 0 = 메뉴처럼 열림. */
	int32 RequiredHQLevel = 0;
	/** 시험 주입 전용 주 키·권위 여부 — 게임 경로는 ReadSkylineWeekKey 가 시계를 직접 읽는다. */
	FString WeekKey;
	bool bServerTimeValid = false;
};

/**
 * 사이드 컨텐츠 3모듈(기술 연구소·스카이라인·출장)의 상태를 소유하는 단일 서브시스템(설계 §1.2).
 * 새 매니저·새 재화·새 상점을 만들지 않는다. 시간은 UGameClockSubsystem, 지급은 FRewardGrant 가 권위.
 */
UCLASS()
class COMPANYGROWTHRENEWAL_API USideContentSubsystem : public UGameInstanceSubsystem
{
	GENERATED_BODY()

public:
	DECLARE_MULTICAST_DELEGATE(FOnSideContentChanged);
	FOnSideContentChanged OnSideContentChanged;

	virtual void Initialize(FSubsystemCollectionBase& Collection) override;
	virtual void Deinitialize() override;

	// ── SaveLoadManager 핸드오프 (평구조체) ──
	const FSideContentSaveData& GetSideContentData() const { return Save; }
	void SetSideContentData(const FSideContentSaveData& InData);

	// ── 건물 축 공통 ──
	const FSideBuildingState* FindBuilding(int32 BuildingIndex) const;

	/** 현재 보유 회사 건물의 레벨과 DT 요구치를 비교한다. 행 누락 시 잠금 상태와 빈 표시명을 반환한다. */
	bool GetCompanyFeatureUnlock(int32 BuildingIndex, FName FeatureKey, int32& OutRequiredLevel, FText& OutDisplayName) const;

	// ── 출장 ──

	/** 오늘 카드 3장. 날이 바뀌었으면 여기서 다시 뽑는다. */
	UFUNCTION(BlueprintCallable, Category = "SideContent|Trip")
	TArray<FName> GetDispatchCards(int32 BuildingIndex);

	UFUNCTION(BlueprintPure, Category = "SideContent|Trip")
	bool IsDispatchActive(int32 BuildingIndex) const;

	/** 남은 초. 진행 중이 아니면 0. */
	UFUNCTION(BlueprintPure, Category = "SideContent|Trip")
	int32 GetDispatchRemainingSeconds(int32 BuildingIndex) const;

	/** 도착했고 서버 시각이 유효할 때만 true. */
	UFUNCTION(BlueprintPure, Category = "SideContent|Trip")
	bool IsDispatchClaimable(int32 BuildingIndex) const;

	/** [자동 선발] 기본값 — 벤치 우선. 플레이어가 그대로 쓰거나 직접 바꾼다. */
	UFUNCTION(BlueprintCallable, Category = "SideContent|Trip")
	TArray<int32> AutoPickDispatchCrew(int32 BuildingIndex, FName CardKey) const;

	/** 고른 직원들의 요구 직능 점수 합. 판정에 보이는 유일한 수치. */
	UFUNCTION(BlueprintPure, Category = "SideContent|Trip")
	int32 GetDispatchCrewScore(FName CardKey, const TArray<int32>& CrewIDs) const;

	EDispatchBlockReason GetDispatchBlockReason(int32 BuildingIndex, FName CardKey, const TArray<int32>& CrewIDs) const;

	UFUNCTION(BlueprintCallable, Category = "SideContent|Trip")
	bool Depart(int32 BuildingIndex, FName CardKey, const TArray<int32>& CrewIDs);

	/** 도착한 슬롯을 정산한다. 드랍은 OutRewards 로 돌려줘 UI 가 결과 카드에 그린다. */
	UFUNCTION(BlueprintCallable, Category = "SideContent|Trip")
	bool ClaimDispatch(int32 BuildingIndex, TArray<FMissionReward>& OutRewards);

	// ── 기술 연구소 ──
	// 판정이 즉시·결정적이라 UI 는 누르기 전에 아래 조회만으로 화면을 다 그린다.

	/** 과정 k 요구치 = Base x Mul^(k-1). 밴드가 없으면 0. */
	UFUNCTION(BlueprintPure, Category = "SideContent|Training")
	float GetCourseRequirement(int32 Course) const;

	/** 지금 도전 중인 과정 = CourseBest + 1. 최종 과정을 넘지 않는다. */
	UFUNCTION(BlueprintPure, Category = "SideContent|Training")
	int32 GetCurrentCourse(int32 BuildingIndex) const;

	/** 이미 깬 최고 과정 = 소탕 보상의 기준. */
	UFUNCTION(BlueprintPure, Category = "SideContent|Training")
	int32 GetCourseBest(int32 BuildingIndex) const;

	UFUNCTION(BlueprintPure, Category = "SideContent|Training")
	int32 GetTrainingEntries(int32 BuildingIndex) const;

	/** 그 건물 배치 직원 전원의 파워 합. 기술 연구소는 선발이 없다 — 출장 중인 직원도 포함한다. */
	UFUNCTION(BlueprintPure, Category = "SideContent|Training")
	float GetTrainingTeamPower(int32 BuildingIndex) const;

	/** 요구치를 넘는가. 판정 밴드 색·CTA 노출·[전체 시작] 분기가 전부 이 하나를 본다. */
	UFUNCTION(BlueprintPure, Category = "SideContent|Training")
	bool CanAdvance(int32 BuildingIndex) const;

	ETrainingBlockReason GetTrainingBlockReason(int32 BuildingIndex) const;

	/** 도전. 성공해야 과정 +1 하고 입장권 1 차감 — 미달이면 아무것도 안 바뀐다(설계 §0-4). */
	UFUNCTION(BlueprintCallable, Category = "SideContent|Training")
	bool Challenge(int32 BuildingIndex, TArray<FMissionReward>& OutRewards);

	/** 소탕. 판정 없이 최고 과정 보상. 입장권 1 은 무조건 차감된다. */
	UFUNCTION(BlueprintCallable, Category = "SideContent|Training")
	bool SweepTraining(int32 BuildingIndex, TArray<FMissionReward>& OutRewards);


	/** 검수 전용 — 과정·입장권을 직접 세운다(음수 = 그대로). 최종 과정 화면은 정상 플레이로 못 만든다.
	 *  BlueprintCallable 이 아니다: 치트만 부르는 디버그 통로를 게임 로직에 노출하지 않는다. */
	void DebugSetTraining(int32 BuildingIndex, int32 CourseBest, int32 Entries);

	// ── 스카이라인 ──
	// 판정은 Climb 한 번이 전부다. 로비·등반·결과 화면은 아래 조회와 Climb 이 돌려준 결과를 그릴 뿐 다시 판정하지 않는다.

	UFUNCTION(BlueprintPure, Category = "SideContent|Skyline")
	int32 GetSkylineMaxFloor() const;

	/** 보스 층 이름 = 층 밴드의 TenantName(일반 층 입주사는 FSkylineFloorBeat::TenantRow). 밴드가 없으면 빈 FText. */
	UFUNCTION(BlueprintPure, Category = "SideContent|Skyline")
	FText GetFloorTenantName(int32 Floor) const;

	UFUNCTION(BlueprintPure, Category = "SideContent|Skyline")
	int32 GetSkylineEntries() const { return Save.SkylineEntries; }

	/** 입장권 상한. UI 가 "n/5" 의 5 를 따로 들고 있으면 수치를 고칠 때 화면만 옛말을 한다. */
	UFUNCTION(BlueprintPure, Category = "SideContent|Skyline")
	static int32 GetSkylineEntryCap() { return SkylineEntryCap; }

	/** 탑의 출전 칸. 산업 탑 = 분야 슬롯 수만큼(빈 슬롯 포함), 콜라보 타워 = 업종마다 합산 1위 빌딩(빈 칸 포함). 로비·등반·결과가 같은 함수를 쓴다. */
	UFUNCTION(BlueprintPure, Category = "SideContent|Skyline")
	TArray<FSkylineAce> GetSkylineAces(FName TowerKey) const;

	/** 에이스 파워 합(조건 배율 없음). */
	UFUNCTION(BlueprintPure, Category = "SideContent|Skyline")
	float GetSkylineTeamPower(FName TowerKey) const;

	UFUNCTION(BlueprintPure, Category = "SideContent|Skyline")
	int32 GetSkylineBestFloor(FName TowerKey) const;

	/** 층 요구치. 탑 행이 없거나 층이 1..최고 층 밖이면 0. */
	UFUNCTION(BlueprintPure, Category = "SideContent|Skyline")
	float GetSkylineRequirement(FName TowerKey, int32 Floor) const;

	UFUNCTION(BlueprintPure, Category = "SideContent|Skyline")
	bool IsSkylineBossFloor(FName TowerKey, int32 Floor) const;

	/** 가장 가까운 미돌파 보스 층 = 로비의 `다음 관문` 자리. 없으면 0. */
	UFUNCTION(BlueprintPure, Category = "SideContent|Skyline")
	int32 GetSkylineNextBossFloor(FName TowerKey) const;

	/**
	 * 검사 순서 = HQLocked(스카이라인 전체 → 탑 RequiredHQLevel) → IndustryLocked → NoAce → MaxFloor → NoEntry → PowerShort.
	 * PowerShort = 가장 유리한 조건으로도 다음 층을 못 넘을 때만(일반 층: 팀 + SkylineConditionBonus(최강 칸), 보스 층: 팀 파워 그대로).
	 * 콜라보 타워 IndustryLocked = 출전 빌딩이 있는 업종이 2개 미만.
	 */
	ESkylineBlockReason GetSkylineBlockReason(FName TowerKey) const;

	/**
	 * 등반. 층별 조건·입주사를 한 번 굴려 닿는 층까지 판정하고, 탑 x 층 1회성 보상을 지급한다.
	 * 막히면 false — 그때도 FromFloor·TeamPower·StopFloor 는 채워 화면이 막힌 이유를 그릴 수 있게 한다.
	 * 막히지 않았어도 굴린 조건이 안 맞으면 한 층도 못 오를 수 있다 — 그때는 true 지만 DidClimb()=false, 입장권·최고 층은 그대로다.
	 */
	UFUNCTION(BlueprintCallable, Category = "SideContent|Skyline")
	bool Climb(FName TowerKey, FSkylineRunResult& OutResult);

	/** 저장값 그대로. 비었거나 지금 없는 탑일 수 있다 — 고르는 쪽이 보이는 탑 목록과 대조한다. */
	UFUNCTION(BlueprintPure, Category = "SideContent|Skyline")
	FName GetLastSkylineTower() const { return Save.LastSkylineTower; }

	/** 값만 바꾼다(저장·방송 없음) — 다음 등반 저장이나 맵 전환 직전 저장에 실린다. */
	UFUNCTION(BlueprintCallable, Category = "SideContent|Skyline")
	void SetLastSkylineTower(FName TowerKey);

	/** 레일에 보이는 탑 = 탑 DT 순서에서 이번 빌드에 없는 산업 탑을 뺀 것(콜라보 타워는 늘 보임). */
	TArray<FName> GetSkylineVisibleTowers() const;

	/** 첫 선택 탑 = 열린 마지막 탑 → 첫 해금 탑 → 첫 탑. 게임 모드(월드)와 화면(탭)이 같이 쓴다. */
	FName ResolveSkylineInitialTower() const;

	/** 스카이라인이 열리는 본사 레벨 — 메뉴 타일 해금과 같은 DT 행. */
	int32 GetSkylineRequiredHQLevel() const;

	/** 그 탑이 열리는 본사 레벨 = max(스카이라인 전체 잠금, 탑 DT RequiredHQLevel). 판정·잠금 문구가 같이 쓴다. */
	int32 GetSkylineTowerRequiredHQLevel(FName TowerKey) const;

	static int32 ReadSkylineRequiredHQLevel(const UTableManagerSubsystem* Tables);

	/** 탭 잠금(딤 + 자물쇠)으로 그리는 사유 = 본사 레벨·산업 해금. 나머지 사유는 열린 탑의 오늘 상태다. */
	static bool IsSkylineTowerLockReason(ESkylineBlockReason Reason)
	{
		return Reason == ESkylineBlockReason::HQLocked || Reason == ESkylineBlockReason::IndustryLocked;
	}

	/** 검수 전용 — 탑의 최고 층·공용 입장권을 직접 세운다(음수 = 그대로). 100층 화면은 정상 플레이로 못 만든다. */
	void DebugSetSkyline(FName TowerKey, int32 BestFloor, int32 Entries);

	/** 주가 바뀌었으면 모든 탑 기록·첫 돌파 수령 기록을 지운다(저장 + 방송). 화면 진입 시 부른다 — Climb 은 스스로 확인한다. */
	void EnsureSkylineWeekCurrent();

	/** 다음 주간 초기화까지 남은 초(표시 전용 — 서버 시각이 무효면 시계의 로컬 폴백 값). */
	int64 GetSkylineWeeklyResetSeconds() const;

	/** 검수 전용 — 같은 주라도 주간 초기화를 강제한다(입장권·마지막 탑 유지). */
	void DebugResetSkylineWeek();

private:
	// 리필 수치는 여기가 단일 진실이다 (DECISION_RECORDS §13.2 ― 등반 1회 기준 2/일 · 최대 5)
	static constexpr int32 SkylineEntriesPerDay = 2;
	static constexpr int32 SkylineEntryCap = 5;

	FSideBuildingState& FindOrAddBuilding(int32 BuildingIndex);
	TArray<FMissionReward> RollTrainingLoot(int32 BuildingIndex, int32 Course) const;
	UTableManagerSubsystem* GetSkylineTables() const;
	FSkylineEnv GetSkylineEnv() const;
	/** 행이 없으면 경고를 남기고 nullptr — 탑 데이터 누락이 조용히 0층 탑이 되지 않게 한다. */
	const FSkylineTowerRow* FindSkylineTower(const UTableManagerSubsystem* Tables, FName TowerKey) const;
	FSkylineCurve GetSkylineCurve(const UTableManagerSubsystem* Tables, const FSkylineTowerRow& Tower) const;
	TArray<FSkylineAce> GetIndustryAces(const FSkylineEnv& Env, ECompanyType Industry) const;
	/** 콜라보 타워 업종 칸 = 탑 DT 의 업종 행 중 이번 빌드에 있는 것, ECompanyType 오름차순. */
	TArray<ECompanyType> GetCollabIndustries(const FSkylineEnv& Env) const;
	TArray<FSkylineAce> BuildSkylineAces(const FSkylineEnv& Env, const FSkylineTowerRow& Tower) const;
	ESkylineBlockReason ComputeSkylineBlockReason(const FSkylineEnv& Env, FName TowerKey) const;
	TArray<FName> CollectSkylineVisibleTowers(const FSkylineEnv& Env) const;
	TArray<FMissionReward> RollSkylineLoot(const FSkylineEnv& Env, const FSkylineTowerRow& Tower, FName TowerKey, int32 Floor) const;
	void RefreshDispatchCardsIfNewDay(FSideBuildingState& State);
	void HandleGameDataLoaded();
	void HandleDayKeyChanged(const FString& NewDayKey);
	void HandleWeekKeyChanged(const FString& NewWeekKey);
	void HandleServerTimeValidityChanged(bool bValid);

	/** 권위 주 키가 저장 키와 다르면 탑 진행을 지운다. 빈 저장 키 = 첫 실행, 키만 잡는다. bShouldSave=false = 지연 저장(로드·유효성 전환 경로). */
	bool RolloverSkylineWeekIfNeeded(bool bShouldSave);
	/** 권위 시각일 때만 true. 테스트 주입(SkylineEnvOverride)이 있으면 그 값을 쓴다. */
	bool ReadSkylineWeekKey(FString& OutWeekKey) const;
	void ResetSkylineTowers();

	// 하루 키가 바뀌었으면 입장권을 리필한다. 로드 직후 따라잡기는 bShouldSave=false 로 부른다.
	void RefillEntriesForDay(const FString& NewDayKey, bool bShouldSave);
	void RequestSave();

	int64 NowUnix() const;
	bool IsServerTimeValid() const;
	int32 GetHQLevel() const;

	FSideContentSaveData Save;

	// 테스트 주입(FSkylineSubsystemTestAccessor). 세팅되면 GetSkylineEnv 가 매니저 대신 이 값을 돌려준다.
	TOptional<FSkylineEnv> SkylineEnvOverride;

	// 저장 요청 횟수 — 테스트가 「저장하지 않는다」를 확인하는 창(세이브 매니저 없이 돈다)
	int32 SaveRequestCount = 0;

	// 서버 시각이 세이브 로드보다 먼저 도착할 수 있다 — 기본값 Save 로 정산하면 실제 세이브를 덮는다
	bool bLoaded = false;

	friend struct FSkylineSubsystemTestAccessor;
};
