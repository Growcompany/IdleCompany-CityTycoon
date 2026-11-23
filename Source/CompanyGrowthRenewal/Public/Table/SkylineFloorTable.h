#pragma once

#include "CoreMinimal.h"
#include "Engine/DataTable.h"
#include "SkylineFloorTable.generated.h"

/**
 * 스카이라인 층 밴드 1행 (DT_SkylineFloor). 모든 탑이 같은 밴드를 공유한다.
 * 층 요구치 곡선(Base·Mul·보스 주기·보스 배율)과 드랍표 키는 탑마다 다르므로 DT_SkylineTower 에 있다.
 */
USTRUCT(BlueprintType)
struct FSkylineFloorRow : public FTableRowBase
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadOnly)
	int32 MinFloor = 1;

	/** 마지막 행의 이 값이 곧 최고 층이다 — 코드에 100 을 박지 않는다. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly)
	int32 MaxFloor = 100;

	/** 층 하나를 깰 때 굴리는 드랍 횟수. FSideContentRules::RollLoot 의 Rolls. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly)
	int32 Rolls = 1;

	/** 이 밴드 보스 층의 보스 이름. 일반 층 입주사는 DT_SkylineTenant 에서 굴린다. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly)
	FText TenantName;
};
