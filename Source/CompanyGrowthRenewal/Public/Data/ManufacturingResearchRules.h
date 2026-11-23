#pragma once

#include "CoreMinimal.h"
#include "Data/ManufacturingWorkData.h"
#include "Data/StageProgressData.h"

enum class EManufacturingResearchStep : uint8
{
    Paused,
    Running,
    Succeeded,
    Failed
};

namespace ManufacturingResearchRules
{
    inline bool HasValidDefinition(const TArray<int32>& Required, double DurationSeconds)
    {
        if (Required.Num() != 3 || !FMath::IsFinite(DurationSeconds) || DurationSeconds <= 0.0) return false;
        bool bAnyRequired = false;
        for (const int32 Value : Required)
        {
            if (Value < 0) return false;
            bAnyRequired |= Value > 0;
        }
        return bAnyRequired;
    }

    inline bool HasCapability(const TArray<int32>& Team, const TArray<int32>& Required)
    {
        if (Team.Num() != 3 || Required.Num() != 3) return false;
        for (int32 Field = 0; Field < 3; ++Field)
            if (Team[Field] < 0 || Required[Field] < 0 || Team[Field] < Required[Field]) return false;
        return true;
    }

    // 게임 프로젝트와 같은 규모식을 쓰고, 프로젝트 출시 최소선(목표의 절반)을 제조 개발의 통과선으로 삼는다.
    inline TArray<double> ComputeTargets(const TArray<int32>& Weights, int32 Score1, int32 Score2, int32 Score3)
    {
        TArray<double> Targets = {0., 0., 0.};
        if (Weights.Num() != 3) return Targets;
        const int32 MaxWeight = FMath::Max3(Weights[0], Weights[1], Weights[2]);
        const float Base = FStageProgressData::ComputeDisciplineTargetBase(Score1, Score2, Score3);
        for (int32 Field = 0; Field < 3; ++Field)
            Targets[Field] = FStageProgressData::ComputeDisciplineTarget(Weights[Field], MaxWeight, Base)
                * FStageProgressData::MinimumScoreRatio;
        return Targets;
    }

    inline bool HasReachedTargets(const TArray<double>& Scores, const TArray<double>& Targets)
    {
        if (Scores.Num() != 3 || Targets.Num() != 3) return false;
        for (int32 Field = 0; Field < 3; ++Field)
            if (!FMath::IsFinite(Scores[Field]) || Scores[Field] + KINDA_SMALL_NUMBER < Targets[Field]) return false;
        return true;
    }

    // 시간은 휴식과 무관하게 흐르고, 팀 능력이 모자라면 시간과 점수가 함께 멈춘다.
    inline EManufacturingResearchStep Advance(FManufacturingResearchState& State, const TArray<int32>& Team,
        const TArray<int32>& Required, const TArray<double>& Targets, double DurationSeconds, double StepSeconds)
    {
        if (State.ProjectIndex <= 0 || !HasValidDefinition(Required, DurationSeconds) || !HasCapability(Team, Required)
            || !FMath::IsFinite(StepSeconds) || StepSeconds <= 0.0
            || !FMath::IsFinite(State.ElapsedSeconds) || State.ElapsedSeconds < 0.0) return EManufacturingResearchStep::Paused;
        State.ElapsedSeconds = FMath::Min(DurationSeconds, State.ElapsedSeconds + StepSeconds);
        if (State.ElapsedSeconds < DurationSeconds) return EManufacturingResearchStep::Running;
        return HasReachedTargets(State.Scores, Targets) ? EManufacturingResearchStep::Succeeded : EManufacturingResearchStep::Failed;
    }
}
