#include "Utils/GachaOddsMath.h"
#include "Table/GachaOddsTable.h"

namespace GachaOddsMathDetail
{
	constexpr ELootBoxRarity RarityOrder[] = {
		ELootBoxRarity::Common, ELootBoxRarity::Unusual, ELootBoxRarity::Rare, ELootBoxRarity::Epic, ELootBoxRarity::Legendary };

	void AppendNonZero(TArray<FGachaRarityChance>& Table, ELootBoxRarity Rarity, float Percent)
	{
		if (Percent <= 0.f)
		{
			return;
		}
		FGachaRarityChance& Chance = Table.AddDefaulted_GetRef();
		Chance.Rarity = Rarity;
		Chance.Percent = Percent;
	}
}

TArray<FGachaRarityChance> GachaOddsMath::ToChanceArray(const FGachaRarityOddsRow& Row)
{
	TArray<FGachaRarityChance> Table;
	for (const ELootBoxRarity Rarity : GachaOddsMathDetail::RarityOrder)
	{
		GachaOddsMathDetail::AppendNonZero(Table, Rarity, Row.GetPercent(Rarity));
	}
	return Table;
}

bool GachaOddsMath::IsEpicPityGuaranteed(const FGachaPityRuleRow& Rule, int32 NextPullSinceEpic, int32 NextPullSinceLegendary)
{
	return (Rule.GrandPity > 0 && NextPullSinceLegendary >= Rule.GrandPity)
		|| (Rule.HardPity > 0 && NextPullSinceEpic >= Rule.HardPity);
}

TArray<FGachaRarityChance> GachaOddsMath::BuildEpicPityNextTable(const FGachaRarityOddsRow& Base,
	const FGachaPityRuleRow& Rule, int32 NextPullSinceEpic, int32 NextPullSinceLegendary)
{
	TArray<FGachaRarityChance> Table;

	if (Rule.GrandPity > 0 && NextPullSinceLegendary >= Rule.GrandPity)
	{
		GachaOddsMathDetail::AppendNonZero(Table, ELootBoxRarity::Legendary, 100.f);
		return Table;
	}

	// 하드 천장은 에픽 이상만 보장한다 ― 레전드로 올라갈 몫은 그 뽑기권 표의 레전드 비율 그대로
	if (Rule.HardPity > 0 && NextPullSinceEpic >= Rule.HardPity)
	{
		const float LegendaryPercent = FMath::Clamp(Base.Legendary, 0.f, 100.f);
		GachaOddsMathDetail::AppendNonZero(Table, ELootBoxRarity::Epic, 100.f - LegendaryPercent);
		GachaOddsMathDetail::AppendNonZero(Table, ELootBoxRarity::Legendary, LegendaryPercent);
		return Table;
	}

	Table = ToChanceArray(Base);
	if (Rule.SoftPityStart > 0 && NextPullSinceEpic >= Rule.SoftPityStart)
	{
		// SoftPityStart 회차가 첫 보정을 받는다
		ShiftPercentToRarity(Table, ELootBoxRarity::Epic,
			static_cast<float>(NextPullSinceEpic - Rule.SoftPityStart + 1) * Rule.SoftPityBonusPerPull);
	}
	return Table;
}

void GachaOddsMath::ShiftPercentToRarity(TArray<FGachaRarityChance>& Table, ELootBoxRarity Target, float BonusPercent)
{
	if (BonusPercent <= 0.f)
	{
		return;
	}

	int32 TargetIndex = Table.IndexOfByPredicate([Target](const FGachaRarityChance& Chance) { return Chance.Rarity == Target; });
	if (TargetIndex == INDEX_NONE)
	{
		TargetIndex = Table.IndexOfByPredicate([Target](const FGachaRarityChance& Chance) { return Chance.Rarity > Target; });
		if (TargetIndex == INDEX_NONE)
		{
			TargetIndex = Table.Num();
		}
		FGachaRarityChance Added;
		Added.Rarity = Target;
		Added.Percent = 0.f;
		Table.Insert(Added, TargetIndex);
	}

	float Remaining = BonusPercent;
	for (int32 Index = 0; Index < TargetIndex && Remaining > 0.f; ++Index)
	{
		const float Cut = FMath::Min(Remaining, FMath::Max(0.f, Table[Index].Percent));
		Table[Index].Percent -= Cut;
		Table[TargetIndex].Percent += Cut;
		Remaining -= Cut;
	}
	Table.RemoveAll([](const FGachaRarityChance& Chance) { return Chance.Percent <= 0.f; });
}

ELootBoxRarity GachaOddsMath::RollFromTable(const TArray<FGachaRarityChance>& Table, float Roll01)
{
	float Total = 0.f;
	for (const FGachaRarityChance& Chance : Table)
	{
		Total += FMath::Max(0.f, Chance.Percent);
	}
	if (Table.Num() == 0 || Total <= 0.f)
	{
		return ELootBoxRarity::Common;
	}

	const float Target = FMath::Clamp(Roll01, 0.f, 1.f) * Total;
	float Accumulated = 0.f;
	for (const FGachaRarityChance& Chance : Table)
	{
		Accumulated += FMath::Max(0.f, Chance.Percent);
		if (Target < Accumulated)
		{
			return Chance.Rarity;
		}
	}
	return Table.Last().Rarity;
}
