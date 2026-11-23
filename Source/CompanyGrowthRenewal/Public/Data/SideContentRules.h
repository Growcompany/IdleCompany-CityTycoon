#pragma once

#include "CoreMinimal.h"
#include "Data/EmployeeTypes.h"
#include "Data/SideSkylineAce.h"
#include "Data/SideSkylineTypes.h"
#include "Enum/CompanyType.h"
#include "Enum/ProductionDiscipline.h"
#include "Table/MissionTable.h"
#include "Table/SideDungeonLootTable.h"

/**
 * 사이드 컨텐츠 4모듈이 공유하는 순수 함수 모음 (설계 §1.1).
 * UObject 가 아니라 네임스페이스 — 상태가 없어야 테스트가 싸다.
 */
namespace FSideContentRules
{
	static constexpr int32 DisciplineCount = static_cast<int32>(EProductionDiscipline::Count);

	/** ★ 1개당 파워 가산 (설계 §6). */
	static constexpr float StarBonusPerLevel = 0.03f;

	/** DisciplinePoints 는 비어 있을 수 있다(= 전부 0). 인덱스 가드가 유일한 안전망. */
	COMPANYGROWTHRENEWAL_API int32 GetDisciplinePoints(const FEmployeeInstance& Employee, EProductionDiscipline Discipline);

	/**
	 * 이 시각에 출장 중인가 — **술어일 뿐 호출자 동작을 보장하지 않는다.**
	 * 거르는 것은 부르는 쪽이다: 기여 계열은 UEmployeeManager::GetActiveEmployeesInBuilding,
	 * 공통 축 자동 편성은 AutoPickTeam. ComputeTeamPower 는 받은 TeamIDs 를 그대로 쓴다.
	 */
	COMPANYGROWTHRENEWAL_API bool IsBusy(const FEmployeeInstance& Employee, int64 NowUnix);

	/** 직원 1명이 한 직능에 내는 파워. 잠재·장비·스탯은 넣지 않는다(설계 §1.1). */
	COMPANYGROWTHRENEWAL_API float SoloPower(const FEmployeeInstance& Employee, EProductionDiscipline Discipline);

	/** P[d] = Σ CalculateBaseOutput(Level) × DisciplineAffinity(Points[d]) × (1 + 0.03 × ★) */
	COMPANYGROWTHRENEWAL_API void ComputeTeamPower(const TArray<FEmployeeInstance>& Roster, const TArray<int32>& TeamIDs, TArray<float>& OutPower);

	/** 달성률 R = Σ W[d] × min(P[d]/Required[d], 1) / Σ W. 성공 = R >= 1.0 */
	COMPANYGROWTHRENEWAL_API float Evaluate(const TArray<float>& Power, const TArray<float>& Required, const TArray<float>& Weight);

	/** 공통 축 자동 편성 — 가중 직능 파워 상위 N명. */
	COMPANYGROWTHRENEWAL_API TArray<int32> AutoPickTeam(const TArray<FEmployeeInstance>& Roster, const TArray<float>& Weight, int32 Count, int64 NowUnix);

	/** 고른 직원들의 해당 직능 점수 합 — 출장 판정의 유일한 수치. */
	COMPANYGROWTHRENEWAL_API int32 SumDisciplinePoints(const TArray<FEmployeeInstance>& Roster, const TArray<int32>& EmployeeIDs, EProductionDiscipline Discipline);

	/**
	 * 출장 자동 선발 — 벤치(미배정) 우선, 그 안에서 직능 내림차순. 모자라면 그 건물 배치 팀에서 채운다.
	 * 플레이어가 직접 고를 수 있으므로 이건 [자동 선발] 버튼의 기본값일 뿐이다(사용자 확정 2026-09-24).
	 */
	COMPANYGROWTHRENEWAL_API TArray<int32> AutoPickDispatchCrew(const TArray<FEmployeeInstance>& Roster, int32 BuildingIndex, EProductionDiscipline Discipline, int32 Count, int64 NowUnix);

	/** 선발 가능한 직원 수 (벤치 + 그 건물 배치 팀, 출장 중 제외). */
	COMPANYGROWTHRENEWAL_API int32 CountAvailableCrew(const TArray<FEmployeeInstance>& Roster, int32 BuildingIndex, int64 NowUnix);

	/** 자정 리필. 상한을 넘기지 않는다. */
	COMPANYGROWTHRENEWAL_API int32 RefillEntries(int32 Current, int32 Daily, int32 Cap);

	/** 밴드에 걸리는 행을 가중 추첨해 Rolls 회. 같은 Rng 시드면 같은 결과 — 테스트 가능. */
	COMPANYGROWTHRENEWAL_API TArray<FMissionReward> RollLoot(const TArray<FSideDungeonLootRow>& Rows, int32 Stage, int32 Rolls, int32 HQLevel, FRandomStream& Rng, int32 CompanyLevel = 0);

	/**
	 * 스카이라인 칸 파워 = 정수(반올림 한 번). 화면은 칸·팀·요구치를 전부 정수로 보이므로 판정도 같은 정수로 한다 —
	 * 칸 합 = 팀 파워, 보이는 팀 ≥ 보이는 요구치 ⇔ 통과(DECISION_RECORDS §13.17).
	 */
	COMPANYGROWTHRENEWAL_API float RoundSkylinePower(float Power);

	/** 조건 칸 가산 = round(칸 파워 × (ConditionMul − 1)). 정수 칸이면 칸 + 가산 = round(칸 × ConditionMul) — 「×1.5」 칸을 곱해 더한 값과 같다. */
	COMPANYGROWTHRENEWAL_API float SkylineConditionBonus(float AcePower, float ConditionMul);

	/**
	 * 슬롯 d 의 에이스 = 주 분야가 d 인 후보 중 SoloPower 최대(동률 → Level 높은 쪽 → EmployeeID 작은 쪽). 칸 파워는 RoundSkylinePower.
	 * 결과 길이 = SlotCount, 후보 없는 슬롯은 빈 에이스로 채운다(스펙 §2.2).
	 */
	COMPANYGROWTHRENEWAL_API TArray<FSkylineAce> SelectIndustryAces(const TArray<FEmployeeInstance>& Candidates, ECompanyType Industry, int32 SlotCount);

	/**
	 * 콜라보 타워 출전 — Industries 순서대로 업종마다 빌딩 1곳. 빌딩 파워 = 소속 직원 SoloPower(주 분야) 합을 RoundSkylinePower 한 번,
	 * 가장 큰 빌딩(동률 → 직원 수 많은 쪽 → BuildingIndex 작은 쪽). BuildingIndustry 에 없는 소속·주 분야 없는 직원은 후보가 아니다.
	 * 결과 길이 = Industries 수, 칸 Slot = 업종 순번. 그 업종 빌딩이 없으면 빈 칸. EmployeeID = 그 빌딩에서 가장 약한 직원.
	 */
	COMPANYGROWTHRENEWAL_API TArray<FSkylineAce> SelectCollabBuildings(const TArray<FEmployeeInstance>& Candidates, const TMap<int32, ECompanyType>& BuildingIndustry, const TArray<ECompanyType>& Industries);

	/** 층 요구치 = 곡선 값의 버림 정수(보이는 숫자 그대로 판정). Floor < 1 또는 > MaxFloor 면 0 — 호출자가 범위 가드로 쓴다. */
	COMPANYGROWTHRENEWAL_API float SkylineRequirement(const FSkylineCurve& Curve, int32 Floor);

	COMPANYGROWTHRENEWAL_API bool IsSkylineBoss(const FSkylineCurve& Curve, int32 Floor);

	/**
	 * FromFloor+1 부터 유효 파워 >= 요구치인 동안 오른다. 일반 층마다 Rng 로 조건 칸(비지 않은 칸 중 균등 — 콜라보 타워는 빌딩)과
	 * 입주사를 한 번씩 뽑고, 보스 층은 둘 다 뽑지 않는다. 마지막 원소 = 멈춘 층 또는 MaxFloor 도달. From >= MaxFloor 면 빈 배열.
	 */
	COMPANYGROWTHRENEWAL_API TArray<FSkylineFloorBeat> SimulateSkylineClimb(const TArray<FSkylineAce>& Aces, const FSkylineCurve& Curve, int32 FromFloor, FRandomStream& Rng, const TArray<FName>& TenantPool);
}
