#pragma once

#include "CoreMinimal.h"
#include "Enum/CompanyType.h"
#include "SideSkylineAce.generated.h"

/**
 * 스카이라인 탑의 출전 칸 하나. 업종 탑 = 분야 슬롯의 에이스 직원, 콜라보 타워 = 업종 칸의 빌딩.
 * 후보가 없으면 EmployeeID = INDEX_NONE 인 빈 칸으로 남는다.
 */
USTRUCT(BlueprintType)
struct FSkylineAce
{
	GENERATED_BODY()

	/** 빌딩 칸이면 그 빌딩에서 가장 약한 직원(칸 대표). */
	UPROPERTY(BlueprintReadOnly)
	int32 EmployeeID = INDEX_NONE;

	UPROPERTY(BlueprintReadOnly)
	int32 Slot = INDEX_NONE;

	UPROPERTY(BlueprintReadOnly)
	ECompanyType Industry = ECompanyType::None;

	UPROPERTY(BlueprintReadOnly)
	float Power = 0.f;

	/** 콜라보 타워 빌딩 칸만 — 업종 탑 에이스는 INDEX_NONE. */
	UPROPERTY(BlueprintReadOnly)
	int32 BuildingIndex = INDEX_NONE;

	/** 빌딩 칸의 출전 직원 수(Power 에 합산된 인원). */
	UPROPERTY(BlueprintReadOnly)
	int32 MemberCount = 0;

	bool IsEmpty() const { return EmployeeID == INDEX_NONE; }
	bool IsBuilding() const { return BuildingIndex != INDEX_NONE; }
};
