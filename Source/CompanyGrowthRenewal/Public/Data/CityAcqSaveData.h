#pragma once
#include "CoreMinimal.h"
#include "CityAcqSaveData.generated.h"

USTRUCT()
struct FCityAcqSave
{
    GENERATED_BODY()
    UPROPERTY(SaveGame) uint8 State = 0;   // EAcqState as uint8
    UPROPERTY(SaveGame) int64 RTotal = 0;
    UPROPERTY(SaveGame) int64 RRemaining = 0;
    UPROPERTY(SaveGame) int64 PaidCost = 0;   // 인수 때 실제로 낸 Money ― 회수금 중 이것을 넘는 몫만 사업 매출이다
};
