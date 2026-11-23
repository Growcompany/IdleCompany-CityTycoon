#pragma once

#include "CoreMinimal.h"
#include "RankingReportTransaction.generated.h"

/**
 * 랭킹 점수 보고 1건의 저널 (`POST /ranking/report`).
 * 바디 원문을 opId 와 함께 남긴다 ― 같은 opId 재전송은 바이트까지 같아야 리플레이가 되고(서버 지문),
 * 다르면 409 OP_ID_MISMATCH 다. 주간매출은 Sum 통계라 영수증이 이중 집계를 막는다.
 */
USTRUCT()
struct FRankingReportTransaction
{
	GENERATED_BODY()

	UPROPERTY(SaveGame)
	FString OpId;

	UPROPERTY(SaveGame)
	FString Pid;

	UPROPERTY(SaveGame)
	FString Body;

	// 이 보고가 실어 간 주간매출 증분 ― 수락되면 누산 버퍼에서 정확히 이만큼만 뺀다
	UPROPERTY(SaveGame)
	int64 WeeklyDelta = 0;

	// 수락 시 "변화 없음" 판정 기준으로 남길 값
	UPROPERTY(SaveGame)
	int64 MarketCap = 0;

	UPROPERTY(SaveGame)
	FString ProfileSignature;

	bool IsPending() const { return !OpId.IsEmpty(); }
};
