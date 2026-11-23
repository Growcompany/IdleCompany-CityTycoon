#pragma once

#include "CoreMinimal.h"
#include "OperationRerunTransaction.generated.h"

/** 서버가 재출시권을 확정할 때까지 같은 opId로 재전송할 구매 기록. */
USTRUCT()
struct FOperationRerunTransaction
{
	GENERATED_BODY()

	UPROPERTY(SaveGame)
	FString OpId;

	UPROPERTY(SaveGame)
	FString Pid;

	UPROPERTY(SaveGame)
	int32 BuildingID = 0;

	// 요청 시점 최고 출시작의 운영 시간 × 장수. 응답 시 기록이 바뀌어도 이 시간을 적용한다.
	// 0 = 자리를 비운 동안 이미 돌린 재출시의 재출시권 차감(BuildingID 는 INDEX_NONE).
	UPROPERTY(SaveGame)
	float AddedSeconds = 0.0f;

	// 한 번에 쓰는 재출시권 수
	UPROPERTY(SaveGame)
	int32 TicketCount = 1;
};
