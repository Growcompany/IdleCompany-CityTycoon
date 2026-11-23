#pragma once

#include "CoreMinimal.h"
#include "RewardClaimTransaction.generated.h"

/**
 * 무작위 드랍 출처 1개에서 클라가 굴린 결과 중 서버 몫(`POST /reward/claim` 의 `rolled`).
 * 서버는 수량을 다시 굴리지 않고 그 출처의 드랍 표로 나올 수 있는 종류·상한인지만 본다.
 */
USTRUCT()
struct FRewardClaimRoll
{
	GENERATED_BODY()

	// 출처 키(`CloudRewardSource::*`) ― 같은 저널의 Sources 중 하나
	UPROPERTY(SaveGame)
	FString Source;

	// 키 = "Diamond" 또는 EItemType 식별자, 값 = 수량
	UPROPERTY(SaveGame)
	TMap<FString, int32> Amounts;
};

/**
 * 서버 보상 수령 1건의 저널 (`POST /reward/claim`).
 * 수령 표시(퀘스트 Claimed 등)와 같은 세이브 스냅샷에 실려야 한다 ― 응답 유실·재시작 뒤 같은 opId 로 다시 보내 리플레이를 받는다.
 */
USTRUCT()
struct FRewardClaimTransaction
{
	GENERATED_BODY()

	UPROPERTY(SaveGame)
	FString OpId;

	// 요청을 만든 계정 ― 계정이 바뀌면 보내지도, 응답을 적용하지도 않는다
	UPROPERTY(SaveGame)
	FString Pid;

	// 보상 출처 키(BACKEND_ARCHITECTURE §4.1c). 고정 몫 수량은 싣지 않는다 ― 서버 카탈로그가 정한다
	UPROPERTY(SaveGame)
	TArray<FString> Sources;

	// 무작위 드랍 출처의 클라 롤 결과 ― 재전송도 같은 바디여야 해서(서버 지문) 저널에 함께 둔다
	UPROPERTY(SaveGame)
	TArray<FRewardClaimRoll> Rolls;
};
