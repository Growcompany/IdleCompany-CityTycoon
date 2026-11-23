#pragma once

#include "CoreMinimal.h"
#include "OperationAccelerationTransaction.generated.h"

/**
 * 서버 운영 가속 1건의 저널 (`POST /operation/accelerate`).
 * 견적 입력을 그대로 남긴다 ― 재시도는 같은 opId·같은 바디여야 리플레이가 되고(지문), 확정 시 같은 창을 다시 계산한다.
 */
USTRUCT()
struct FOperationAccelerationTransaction
{
	GENERATED_BODY()

	UPROPERTY(SaveGame)
	FString OpId;

	UPROPERTY(SaveGame)
	FString Pid;

	UPROPERTY(SaveGame)
	int32 BuildingID = 0;

	UPROPERTY(SaveGame)
	FGuid OperationId;

	// 요청 시점의 AccelerationRevision. 확정 때 운영이 이 리비전이 아니면 적용하지 않는다
	UPROPERTY(SaveGame)
	int32 Revision = 0;

	UPROPERTY(SaveGame)
	bool bAllRemaining = false;

	UPROPERTY(SaveGame)
	int32 Tickets = 0;

	UPROPERTY(SaveGame)
	double TotalSeconds = 0.0;

	UPROPERTY(SaveGame)
	double ElapsedSeconds = 0.0;

	UPROPERTY(SaveGame)
	double HalfLifeFrac = 0.0;

	UPROPERTY(SaveGame)
	double Volatility = 0.0;

	UPROPERTY(SaveGame)
	double UndecayedRate = 0.0;

	UPROPERTY(SaveGame)
	double PendingPayout = 0.0;
};
