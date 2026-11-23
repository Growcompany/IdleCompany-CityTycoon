#pragma once

#include "CoreMinimal.h"
#include "Data/GachaRecruitmentData.h"
#include "Enum/LootBoxRarity.h"

struct FGachaRarityOddsRow;
struct FGachaPityRuleRow;

// 채용·특성·스킨 공용 등급 확률 계산 ― 월드 의존 0. 표 단위는 % (FGachaRarityChance.Percent, 합 100)
namespace GachaOddsMath
{
	// 0% 등급은 뺀다. 순서 = 일반 → 레전드
	COMPANYGROWTHRENEWAL_API TArray<FGachaRarityChance> ToChanceArray(const FGachaRarityOddsRow& Row);

	// NextPullSince* = 이번에 굴릴 뽑기의 회차(카운터 증가 뒤 값). 대천장 → 하드(에픽 이상) → 소프트(에픽 가산) → 기본표 순으로 판정
	COMPANYGROWTHRENEWAL_API TArray<FGachaRarityChance> BuildEpicPityNextTable(const FGachaRarityOddsRow& Base,
		const FGachaPityRuleRow& Rule, int32 NextPullSinceEpic, int32 NextPullSinceLegendary);

	// 소프트 천장 보정 ― Target 아래 등급을 일반 → 고급 → … 순으로 깎은 만큼만 Target 에 더한다(합 유지, 다시 나누기 없음). Table 은 등급 오름차순, 0% 칸은 지운다
	COMPANYGROWTHRENEWAL_API void ShiftPercentToRarity(TArray<FGachaRarityChance>& Table, ELootBoxRarity Target, float BonusPercent);

	// true = 대천장 또는 하드 천장 분기 ― BuildEpicPityNextTable 과 같은 조건
	COMPANYGROWTHRENEWAL_API bool IsEpicPityGuaranteed(const FGachaPityRuleRow& Rule, int32 NextPullSinceEpic, int32 NextPullSinceLegendary);

	// Roll01 은 [0, 1]. 누적 비교, 끝을 넘는 값(FRand 의 1.0)은 마지막 행. 빈 표는 일반 등급 ― 호출부가 먼저 막는다
	COMPANYGROWTHRENEWAL_API ELootBoxRarity RollFromTable(const TArray<FGachaRarityChance>& Table, float Roll01);
}
