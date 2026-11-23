#pragma once

#include "CoreMinimal.h"
#include "Engine/DataTable.h"
#include "Enum/LootBoxRarity.h"
#include "GachaOddsTable.generated.h"

// DT_GachaRarityOdds / DT_GachaPityRule 행 이름 ― CSV 의 Name 열과 같아야 한다
namespace GachaOddsRows
{
	inline constexpr const TCHAR* RecruitNormalPrefix = TEXT("Recruit_Normal_HR");
	inline const FName RecruitAdvanced(TEXT("Recruit_Advanced"));
	inline const FName RecruitPremium(TEXT("Recruit_Premium"));
	inline const FName TraitNormal(TEXT("Trait_Normal"));
	inline const FName TraitAdvanced(TEXT("Trait_Advanced"));
	inline const FName SkinNormal(TEXT("Skin_Normal"));
	inline const FName SkinAdvanced(TEXT("Skin_Advanced"));
	inline const FName PotentialMain(TEXT("Potential_Main"));
	inline const FName PotentialAdditional(TEXT("Potential_Additional"));

	inline const FName PityRecruitAdvanced(TEXT("Recruit_Advanced"));
	inline const FName PityRecruitPremium(TEXT("Recruit_Premium"));
	inline const FName PityTrait(TEXT("Trait"));
	inline const FName PitySkin(TEXT("Skin"));
}

// 행 하나 = 확률표 하나. 값 단위는 % (합계 100)
USTRUCT(BlueprintType)
struct FGachaRarityOddsRow : public FTableRowBase
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Gacha|Odds") float Common = 0.f;
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Gacha|Odds") float Unusual = 0.f;
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Gacha|Odds") float Rare = 0.f;
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Gacha|Odds") float Epic = 0.f;
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Gacha|Odds") float Legendary = 0.f;

	// 채용 일반 행만 HR 앵커(0 이상), 그 밖의 표는 -1
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Gacha|Odds") int32 HRAnchor = -1;

	float GetPercent(ELootBoxRarity Rarity) const
	{
		switch (Rarity)
		{
		case ELootBoxRarity::Common:    return Common;
		case ELootBoxRarity::Unusual:   return Unusual;
		case ELootBoxRarity::Rare:      return Rare;
		case ELootBoxRarity::Epic:      return Epic;
		case ELootBoxRarity::Legendary: return Legendary;
		default:                        return 0.f;
		}
	}

	float GetSum() const { return Common + Unusual + Rare + Epic + Legendary; }
};

// 천장·마일리지 규칙. 0 = 그 규칙 없음
USTRUCT(BlueprintType)
struct FGachaPityRuleRow : public FTableRowBase
{
	GENERATED_BODY()

	// 이 회차의 뽑기가 첫 보정(+SoftPityBonusPerPull)을 받는다
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Gacha|Pity") int32 SoftPityStart = 0;
	// %p 단위 (2.0 = 회당 +2%p)
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Gacha|Pity") float SoftPityBonusPerPull = 0.f;
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Gacha|Pity") int32 HardPity = 0;
	// 특성·스킨 레전드 확정 회차
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Gacha|Pity") int32 GrandPity = 0;
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Gacha|Pity") int32 MileageEpicCost = 0;
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Gacha|Pity") int32 MileageLegendaryCost = 0;
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Gacha|Pity") int32 MileagePerPull = 0;
};
