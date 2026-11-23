#pragma once

#include "CoreMinimal.h"
#include "Data/SideSkylineTypes.h"
#include "UI/Element/Common/RewardChipUtils.h"

/** 결과 띠 — 색만이 아니라 띠 문구·아이콘이 같이 바뀐다. */
enum class ESkylineResultBand : uint8
{
	NewRecord, // 금색 「신기록 달성 · N개 층 돌파」
	Climbed,   // 회색 「N개 층 돌파」(기록은 못 넘음)
	NoClimb    // 회색 「이번에는 오르지 못했습니다 · 입장권은 그대로입니다」
};

/**
 * 스카이라인 결과 카드 한 장의 값. Climb 결과(FSkylineRunResult)만 읽고 다시 판정하지 않는다.
 * 위젯은 이것만 그린다 — 띠·멈춘 층·부족분·보상 합계가 여기서 정해진다.
 */
struct COMPANYGROWTHRENEWAL_API FSkylineResultView
{
	ESkylineResultBand Band = ESkylineResultBand::NoClimb;
	int32 FromFloor = 0;
	int32 ReachedFloor = 0;
	int32 ClimbedFloors = 0;

	/** 최고 층 도달 — 멈춘 층·부족분 대신 정상 정복 표기. */
	bool bSummit = false;
	int32 MaxFloor = 0;

	int32 StopFloor = 0;
	bool bStopBoss = false;
	float StopRequirement = 0.0f;
	/** 멈춘 층에서 실제로 낸 파워(조건 배율 포함). 그 층 기록이 없으면 팀 파워. */
	float StopPower = 0.0f;
	/** max(0, StopRequirement - StopPower). */
	float Shortfall = 0.0f;

	/** 첫 돌파 보상 합계 — 같은 아이템·자원은 한 칸으로 더한다(처음 나온 순서). */
	TArray<CGRewardChip::FDisplayEntry> Rewards;

	/** BestBefore = 등반 전 최고 층(보통 Run.FromFloor). 이보다 높이 올라야 신기록. */
	static FSkylineResultView Build(const FSkylineRunResult& Run, int32 BestBefore, int32 MaxFloor);

	static TArray<CGRewardChip::FDisplayEntry> SumRewards(const TArray<FMissionReward>& Rewards);
};
