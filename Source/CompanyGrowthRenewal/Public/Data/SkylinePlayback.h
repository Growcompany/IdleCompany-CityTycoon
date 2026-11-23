#pragma once

#include "CoreMinimal.h"
#include "Data/SideSkylineTypes.h"
#include "Data/SkylineBeatTiming.h"

/**
 * 스카이라인 등반 재생기 — Climb 이 이미 판정·저장한 FSkylineRunResult 를 층 단위로 꺼내 줄 뿐이다.
 * 서브시스템·세이브·보상 지급을 모른다(판정은 Climb 한 번이 전부). 화면의 타이머·연출은 위젯이 들고, 순서와 박자만 여기서 정한다.
 */
class COMPANYGROWTHRENEWAL_API FSkylinePlayback
{
public:
	void Start(const FSkylineRunResult& InResult);

	/** 다음에 보여 줄 Floors 인덱스. 다 꺼냈거나 건너뛰었으면 INDEX_NONE. */
	int32 Advance();

	void SkipToEnd();

	/** 꺼낼 층이 더 없다(마지막 층을 꺼냈거나 건너뛰었다). */
	bool IsFinished() const;

	bool IsStarted() const { return bStarted; }

	/** 방금 Advance 가 돌려준 인덱스. 아직 없으면 INDEX_NONE. */
	int32 GetCurrentIndex() const { return CurrentIndex; }

	const FSkylineRunResult& GetResult() const { return Result; }

	/** Index 번째 층의 두 비트(작업 · 돌파) 길이 = 기존 박자표 그대로(배속 없음 — DECISION_RECORDS §13.13). */
	FSkylineBeatDurations GetBeat(const FSkylineBeatTuning& Tuning, int32 Index) const;

private:
	FSkylineRunResult Result;
	int32 NextIndex = 0;
	int32 CurrentIndex = INDEX_NONE;
	bool bStarted = false;
	bool bSkipped = false;
};
