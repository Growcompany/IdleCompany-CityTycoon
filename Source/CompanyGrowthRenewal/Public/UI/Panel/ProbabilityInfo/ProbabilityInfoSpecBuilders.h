#pragma once

#include "CoreMinimal.h"
#include "UI/Panel/ProbabilityInfo/ProbabilityInfoTypes.h"
#include "Enum/GachaTier.h"
#include "Enum/ItemType.h"

struct FEmployeeInstance;
struct FRecruitmentHRPowerBreakdown;

// 화면별 확률 창 내용 조립. 모든 % 는 각 매니저가 뽑기에 쓰는 같은 함수에서 읽는다 ― 여기서 확률을 새로 계산하지 않는다.
// WorldContext = GameInstance 또는 월드 안의 아무 UObject. 매니저가 없으면 Warning + 빈 스펙.
namespace ProbabilityInfoSpec
{
	COMPANYGROWTHRENEWAL_API FProbabilityInfoSpec BuildRecruitment(const UObject* WorldContext, int32 BuildingIndex, EGachaTier SelectedTier);

	// HR 출처를 직접 받는 판 ― BuildRecruitment 가 GetHRPowerBreakdown 결과로 부른다
	COMPANYGROWTHRENEWAL_API FProbabilityInfoSpec BuildRecruitmentForHR(const UObject* WorldContext, const FRecruitmentHRPowerBreakdown& HRPower, EGachaTier SelectedTier);

	COMPANYGROWTHRENEWAL_API FProbabilityInfoSpec BuildBuildingGacha(const UObject* WorldContext, bool bSkin, bool bAdvancedSelected);

	COMPANYGROWTHRENEWAL_API FProbabilityInfoSpec BuildEquipment(const UObject* WorldContext, FName SelectedBannerId);

	COMPANYGROWTHRENEWAL_API FProbabilityInfoSpec BuildPotential(const UObject* WorldContext, const FEmployeeInstance& Employee, EItemType SelectedCard);

	// DefaultBandKey = Low/Mid/High, NAME_None 이면 Low
	COMPANYGROWTHRENEWAL_API FProbabilityInfoSpec BuildLaunchLoot(const UObject* WorldContext, int32 BoardTier, FName DefaultBandKey);
}
