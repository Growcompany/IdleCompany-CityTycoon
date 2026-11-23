#pragma once

#include "CoreMinimal.h"

// 필수 튜토리얼 인수 체험(M27)의 후보 회사 ― 월드·DT 조회는 호출부가 하고 값만 담는다
struct FTutorialAcquireCandidate
{
	int32 Key = INDEX_NONE;
	int64 Cost = 0;
	// 이 맵에 보이고 아직 인수 전. 자금은 보지 않는다 ― 잔액에 따라 지목이 바뀌면 안 된다
	bool bAcquirable = false;
	// 그 부지에 남은 회사가 자신뿐이라 비우면 바로 부지를 살 수 있다
	bool bSoleOccupant = false;
};

// 필수 튜토리얼 부지 구매(M30)의 후보 부지 ― 미소유이고 인접(레벨 배치 부지는 면제)한 부지만 담는다
struct FTutorialPlotOption
{
	FName PlotId;
	int64 Price = 0;
	// 입주 회사가 전원 정리됐다. 자금 부족은 부족 문구가 맡으므로 보지 않는다
	bool bBuyable = false;
};

struct FTutorialAcquisitionRules
{
	// 지정 회사 → 단독 입주 회사 중 최저가 → 최저가. 값이 같으면 키가 작은 쪽. 없으면 INDEX_NONE
	static int32 ResolveAcquireTarget(int32 PreferredKey, const TArray<FTutorialAcquireCandidate>& Candidates)
	{
		if (PreferredKey > 0 && Candidates.ContainsByPredicate([PreferredKey](const FTutorialAcquireCandidate& Candidate)
			{ return Candidate.Key == PreferredKey && Candidate.bAcquirable; }))
		{
			return PreferredKey;
		}
		const int32 SoleKey = FindCheapest(Candidates, true);
		return SoleKey != INDEX_NONE ? SoleKey : FindCheapest(Candidates, false);
	}

	// 철거한 회사의 부지 → 살 수 있는 가장 싼 부지(같으면 PlotId 순). 없으면 NAME_None
	static FName ResolvePlotTarget(FName PrimaryPlotId, const TArray<FTutorialPlotOption>& Options)
	{
		const FTutorialPlotOption* Best = nullptr;
		for (const FTutorialPlotOption& Option : Options)
		{
			if (!Option.bBuyable)
			{
				continue;
			}
			if (!PrimaryPlotId.IsNone() && Option.PlotId == PrimaryPlotId)
			{
				return PrimaryPlotId;
			}
			if (!Best || Option.Price < Best->Price
				|| (Option.Price == Best->Price && Option.PlotId.LexicalLess(Best->PlotId)))
			{
				Best = &Option;
			}
		}
		return Best ? Best->PlotId : NAME_None;
	}

private:
	static int32 FindCheapest(const TArray<FTutorialAcquireCandidate>& Candidates, bool bSoleOccupantOnly)
	{
		const FTutorialAcquireCandidate* Best = nullptr;
		for (const FTutorialAcquireCandidate& Candidate : Candidates)
		{
			if (!Candidate.bAcquirable || (bSoleOccupantOnly && !Candidate.bSoleOccupant))
			{
				continue;
			}
			if (!Best || Candidate.Cost < Best->Cost || (Candidate.Cost == Best->Cost && Candidate.Key < Best->Key))
			{
				Best = &Candidate;
			}
		}
		return Best ? Best->Key : INDEX_NONE;
	}
};
