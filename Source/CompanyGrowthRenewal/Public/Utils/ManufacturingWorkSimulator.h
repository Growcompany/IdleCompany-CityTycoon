#pragma once

#include "CoreMinimal.h"
#include "Data/ManufacturingWorkData.h"
#include "Utils/EmployeeEquipmentEffectEvaluator.h"

class UFatigueConfig;

struct FManufacturingResearchSimulation
{
    FManufacturingResearchState* State = nullptr;
    TArray<int32> TeamCapability;
    TArray<int32> RequiredCapability;
    TArray<double> TargetScores;
    double DurationSeconds = 0.0;
};

/** 개발 중 한 번의 기여 — 사무실이 같은 시간 간격으로 점수 구슬을 띄운다. */
struct FManufacturingResearchContribution
{
    int32 EmployeeId = INDEX_NONE;
    int32 Field = INDEX_NONE;
    float Score = 0.f;
    bool bCritical = false;
    float TimeOffset = 0.f;
};

struct FManufacturingWorkerInput
{
    int32 EmployeeId = INDEX_NONE;
    int32 Level = 1;
    int32 PrimarySlot = 0;
    TArray<float> Affinities = {1.f, 1.f, 1.f};
    TArray<int32> Capability = {0, 0, 0};
    float BaseOutput = 0;
    float WorkRate = 1;
    float ScoreMultiplier = 1;
    float CritChance = 0;
    float CritPower = 2;
    float Stamina = 0;
    float Composure = 0;
    float Environment = 0;
    float RecoveryMultiplier = 1;
    float ExperienceMultiplier = 1;
    FEquipmentEffectLoadout Loadout;
};

struct FManufacturingWorkResult
{
    TArray<double> Points = {0., 0., 0.};
    double WorkedSeconds = 0.0;
    TMap<int32, double> Experience;
    int32 CompletedResearchProjectIndex = INDEX_NONE;
    FManufacturingResearchState FailedResearch;
    TArray<FManufacturingResearchContribution> ResearchContributions;
};

/** 고정 시간 단위와 저장된 난수 상태를 사용해 맵·프레임·분할 정산에 독립적으로 계산한다. */
class COMPANYGROWTHRENEWAL_API FManufacturingWorkSimulator
{
public:
    static FManufacturingWorkResult Advance(FManufacturingWorkState& State, int32 BuildingId,
        const TArray<FManufacturingWorkerInput>& Workers, const UFatigueConfig& Config,
        float ProjectYield, double Seconds, FManufacturingResearchSimulation* Research = nullptr);
    static TArray<double> EstimateRates(const FManufacturingWorkState& State,
        const TArray<FManufacturingWorkerInput>& Workers, const UFatigueConfig& Config, float ProjectYield);
    // 참가자의 장비 효과는 Workers 원소를 복사 없이 가리키고, Workers 배열의 수명을 함께 붙든다.
    static TArray<FEquipmentParticipant> Participants(const FManufacturingWorkState& State,
        const TSharedRef<const TArray<FManufacturingWorkerInput>>& Workers);
    static float FatigueOutput(float Fatigue, const FEquipmentEffectLoadout& Loadout, const UFatigueConfig& Config);
};
