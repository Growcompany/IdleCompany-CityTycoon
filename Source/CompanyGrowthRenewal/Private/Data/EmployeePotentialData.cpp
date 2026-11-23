#include "Data/EmployeePotentialData.h"
#include "Manager/TableManagerSubsystem.h"
#include "Engine/Engine.h"
#include "Engine/World.h"
#include "Engine/GameInstance.h"
#include "Table/GachaOddsTable.h"
#include "Utils/GachaOddsMath.h"

#if WITH_DEV_AUTOMATION_TESTS
// 파일 고유 네임스페이스 — 익명 ns 는 유니티 빌드 TU 병합 시 타 cpp 와 재정의 충돌한다
namespace PotentialOdds
{
	static TWeakObjectPtr<UTableManagerSubsystem> TableManagerOverride;
}

void UEmployeePotentialHelper::SetTableManagerOverride(UTableManagerSubsystem* Tables)
{
	PotentialOdds::TableManagerOverride = Tables;
}
#endif

namespace
{
	// 크리 줄 환산 스케일 (Live Coding 튜닝) — 값 1~25 → 확률 +0.04~1%p / 배수 +0.02~0.5
	constexpr float CritChancePerValue = 0.0004f;
	constexpr float CritDamagePerValue = 0.02f;

	ELootBoxRarity LimitPotentialRarityIncrease(ELootBoxRarity RolledRarity, ELootBoxRarity MaxAchievedRarity)
	{
		const uint8 Achieved = static_cast<uint8>(MaxAchievedRarity);
		const uint8 Next = Achieved < static_cast<uint8>(ELootBoxRarity::Mythic)
			? static_cast<uint8>(Achieved + 1) : Achieved;
		const uint8 Result = FMath::Min(FMath::Max(static_cast<uint8>(RolledRarity), Achieved), Next);
		return static_cast<ELootBoxRarity>(Result);
	}

	// BlueprintFunctionLibrary static 함수에서 GameInstance/Subsystem 접근 헬퍼
	UTableManagerSubsystem* GetTableMgrForPotential()
	{
#if WITH_DEV_AUTOMATION_TESTS
		if (UTableManagerSubsystem* Override = PotentialOdds::TableManagerOverride.Get())
		{
			return Override;
		}
#endif
		if (!GEngine) return nullptr;
		for (const FWorldContext& Ctx : GEngine->GetWorldContexts())
		{
			if (Ctx.WorldType != EWorldType::Game && Ctx.WorldType != EWorldType::PIE) continue;
			if (UWorld* World = Ctx.World())
			{
				if (UGameInstance* GI = World->GetGameInstance())
				{
					if (UTableManagerSubsystem* Mgr = GI->GetSubsystem<UTableManagerSubsystem>())
					{
						return Mgr;
					}
				}
			}
		}
		return nullptr;
	}
}

namespace PotentialOdds
{
	// 일반 → 레전드 순, 0% 등급 제외. 매니저·행이 없으면 빈 표 + Warning ― 코드 폴백 값 없음
	TArray<FGachaRarityChance> LoadTable(FName RowId)
	{
		const UTableManagerSubsystem* Mgr = GetTableMgrForPotential();
		if (!Mgr)
		{
			UE_LOG(LogTemp, Warning, TEXT("[EmployeePotential] TableManager 없음 ― %s 확률표가 비어 있습니다"), *RowId.ToString());
			return {};
		}
		const FGachaRarityOddsRow* Row = Mgr->FindGachaRarityOdds(RowId);
		return Row ? GachaOddsMath::ToChanceArray(*Row) : TArray<FGachaRarityChance>();
	}

	ELootBoxRarity RollMain(const TArray<FGachaRarityChance>& MainTable, ELootBoxRarity MaxAchievedRarity)
	{
		return LimitPotentialRarityIncrease(GachaOddsMath::RollFromTable(MainTable, FMath::FRand()), MaxAchievedRarity);
	}
}

EEmployeeRank UEmployeePotentialHelper::GetRankFromEnhancementLevel(int32 EnhancementLevel)
{
	return UEmployeeTypeHelper::GetRankFromEnhancementLevel(EnhancementLevel);
}

int32 UEmployeePotentialHelper::GetPotentialSlotsForRank(EEmployeeRank Rank)
{
	uint8 RankValue = static_cast<uint8>(Rank);

	if (RankValue <= 2) return 1;
	if (RankValue <= 5) return 2;
	return 3;
}

int32 UEmployeePotentialHelper::GetAdditionalSlotsForRank(EEmployeeRank Rank)
{
	uint8 RankValue = static_cast<uint8>(Rank);

	if (RankValue < 5) return 0;
	if (RankValue <= 6) return 1;
	return 2;
}

bool UEmployeePotentialHelper::ResetPotentialAbility(FPotentialAbility& InOutPotential, int32 AvailableSlots, ELootBoxRarity MaxCeiling)
{
	const TArray<FGachaRarityChance> MainTable = PotentialOdds::LoadTable(GachaOddsRows::PotentialMain);
	if (MainTable.IsEmpty())
	{
		UE_LOG(LogTemp, Warning, TEXT("[EmployeePotential] 잠재 확률표가 비어 재설정하지 않습니다"));
		return false;
	}

	ELootBoxRarity NewRarity = PotentialOdds::RollMain(MainTable, InOutPotential.MaxAchievedRarity);

	// 큐브 등급 상한 클램프 — 단 래칫(MaxAchievedRarity) 아래로는 못 내림: 낮은 큐브는 위로 못 밀 뿐, 달성 등급을 하락시키지 않음
	const ELootBoxRarity EffectiveCeiling = static_cast<uint8>(MaxCeiling) > static_cast<uint8>(InOutPotential.MaxAchievedRarity)
		? MaxCeiling : InOutPotential.MaxAchievedRarity;
	if (static_cast<uint8>(NewRarity) > static_cast<uint8>(EffectiveCeiling))
	{
		NewRarity = EffectiveCeiling;
	}

	InOutPotential.CurrentRarity = NewRarity;

	if (static_cast<uint8>(NewRarity) > static_cast<uint8>(InOutPotential.MaxAchievedRarity))
	{
		InOutPotential.MaxAchievedRarity = NewRarity;
	}

	InOutPotential.Options.Empty();
	for (int32 i = 0; i < AvailableSlots; ++i)
	{
		InOutPotential.Options.Add(GenerateRandomPotentialOption(NewRarity));
	}

	return true;
}

bool UEmployeePotentialHelper::ResetAdditionalOption(FAdditionalOption& InOutAdditional, int32 AvailableSlots)
{
	const TArray<FGachaRarityChance> AdditionalTable = PotentialOdds::LoadTable(GachaOddsRows::PotentialAdditional);
	if (AdditionalTable.IsEmpty())
	{
		UE_LOG(LogTemp, Warning, TEXT("[EmployeePotential] 추가 옵션 확률표가 비어 재설정하지 않습니다"));
		return false;
	}

	const ELootBoxRarity NewRarity = GachaOddsMath::RollFromTable(AdditionalTable, FMath::FRand());
	InOutAdditional.CurrentRarity = NewRarity;

	InOutAdditional.Options.Empty();
	for (int32 i = 0; i < AvailableSlots; ++i)
	{
		InOutAdditional.Options.Add(GenerateRandomAdditionalOption(NewRarity));
	}

	return true;
}

ELootBoxRarity UEmployeePotentialHelper::RollPotentialRarity(ELootBoxRarity MaxAchievedRarity)
{
	const TArray<FGachaRarityChance> MainTable = PotentialOdds::LoadTable(GachaOddsRows::PotentialMain);
	// 표가 없으면 달성 등급 그대로 ― 재설정 경로는 ResetPotentialAbility 가 먼저 막는다
	return MainTable.IsEmpty() ? MaxAchievedRarity : PotentialOdds::RollMain(MainTable, MaxAchievedRarity);
}

TArray<FPotentialRarityOdds> UEmployeePotentialHelper::GetBaseRarityOdds()
{
	const TArray<FGachaRarityChance> MainTable = PotentialOdds::LoadTable(GachaOddsRows::PotentialMain);
	TArray<FPotentialRarityOdds> Out;
	Out.Reserve(MainTable.Num());
	for (int32 Index = MainTable.Num() - 1; Index >= 0; --Index)
	{
		FPotentialRarityOdds& Row = Out.AddDefaulted_GetRef();
		Row.Rarity = MainTable[Index].Rarity;
		Row.Percent = MainTable[Index].Percent;
	}
	return Out;
}

TArray<FPotentialRarityOdds> UEmployeePotentialHelper::GetEffectiveRarityOdds(ELootBoxRarity MaxAchievedRarity, ELootBoxRarity CardCeiling)
{
	// ResetPotentialAbility 와 같은 순서로 접는다: 기본 롤 → 하락 방지·한 단계 상승 제한 → 명함 상한.
	// 상한은 래칫 아래로 못 내려가므로 EffectiveCeiling 도 그쪽 계산을 그대로 미러한다.
	const uint8 Achieved = static_cast<uint8>(MaxAchievedRarity);
	const uint8 EffectiveCeiling = FMath::Max(static_cast<uint8>(CardCeiling), Achieved);

	TMap<uint8, float> Folded;
	for (const FGachaRarityChance& Entry : PotentialOdds::LoadTable(GachaOddsRows::PotentialMain))
	{
		const uint8 Progressed = static_cast<uint8>(LimitPotentialRarityIncrease(Entry.Rarity, MaxAchievedRarity));
		Folded.FindOrAdd(FMath::Min(Progressed, EffectiveCeiling)) += Entry.Percent;
	}

	TArray<FPotentialRarityOdds> Out;
	for (const TPair<uint8, float>& Pair : Folded)
	{
		FPotentialRarityOdds Row;
		Row.Rarity = static_cast<ELootBoxRarity>(Pair.Key);
		Row.Percent = Pair.Value;
		Out.Add(Row);
	}
	Out.Sort([](const FPotentialRarityOdds& A, const FPotentialRarityOdds& B)
	{
		return static_cast<uint8>(A.Rarity) > static_cast<uint8>(B.Rarity);
	});
	return Out;
}

ELootBoxRarity UEmployeePotentialHelper::RollAdditionalRarity()
{
	// 빈 표는 일반 등급(RollFromTable) ― 재설정 경로는 ResetAdditionalOption 이 먼저 막는다
	return GachaOddsMath::RollFromTable(PotentialOdds::LoadTable(GachaOddsRows::PotentialAdditional), FMath::FRand());
}

void UEmployeePotentialHelper::GetValueRangeForRarity(ELootBoxRarity Rarity, float& OutMin, float& OutMax)
{
	switch (Rarity)
	{
	case ELootBoxRarity::Common:
		OutMin = 1.0f;
		OutMax = 3.0f;
		break;
	case ELootBoxRarity::Unusual:
		OutMin = 3.0f;
		OutMax = 6.0f;
		break;
	case ELootBoxRarity::Rare:
		OutMin = 6.0f;
		OutMax = 10.0f;
		break;
	case ELootBoxRarity::Epic:
		OutMin = 10.0f;
		OutMax = 15.0f;
		break;
	case ELootBoxRarity::Legendary:
		OutMin = 15.0f;
		OutMax = 25.0f;
		break;
	default:
		OutMin = 1.0f;
		OutMax = 3.0f;
		break;
	}
}

FPotentialOptionLine UEmployeePotentialHelper::GenerateRandomPotentialOption(ELootBoxRarity Rarity)
{
	FPotentialOptionLine Result;
	Result.Rarity = Rarity;

	// 롤 풀 5종 (spec 2026-07-08-potential-cube-wiring) — 나머지 enum 은 풀에서만 제외(재확장 대비 유지)
	TArray<EPotentialOptionType> AvailableOptions = {
		EPotentialOptionType::WorkEfficiency,
		EPotentialOptionType::IncomeBonus,
		EPotentialOptionType::ExpGain
	};

	// Epic+ 잭팟 라인
	if (static_cast<uint8>(Rarity) >= static_cast<uint8>(ELootBoxRarity::Epic))
	{
		AvailableOptions.Add(EPotentialOptionType::CriticalChance);
		AvailableOptions.Add(EPotentialOptionType::CriticalDamage);
	}

	int32 RandomIndex = FMath::RandRange(0, AvailableOptions.Num() - 1);
	Result.OptionType = AvailableOptions[RandomIndex];

	float Min, Max;
	GetValueRangeForRarity(Rarity, Min, Max);
	Result.Value = FMath::FRandRange(Min, Max);

	return Result;
}

FAdditionalOptionLine UEmployeePotentialHelper::GenerateRandomAdditionalOption(ELootBoxRarity Rarity)
{
	FAdditionalOptionLine Result;
	Result.Rarity = Rarity;

	TArray<EAdditionalOptionType> AvailableOptions = {
		EAdditionalOptionType::AllEmployeeBonus,
		EAdditionalOptionType::BuildingIncome,
		EAdditionalOptionType::CompanyMarketCap,
		EAdditionalOptionType::AllProjectBonus,
		EAdditionalOptionType::FactorySpeed,
		EAdditionalOptionType::EmployeeExpBonus,
		EAdditionalOptionType::ResourceGeneration
	};

	int32 RandomIndex = FMath::RandRange(0, AvailableOptions.Num() - 1);
	Result.OptionType = AvailableOptions[RandomIndex];

	float Min, Max;
	GetValueRangeForRarity(Rarity, Min, Max);
	Result.Value = FMath::FRandRange(Min, Max);

	return Result;
}

ELootBoxRarity UEmployeePotentialHelper::GetCubeCeiling(EItemType CubeType)
{
	switch (CubeType)
	{
	case EItemType::BusinessCardPaper: return ELootBoxRarity::Rare;
	case EItemType::BusinessCardGold:  return ELootBoxRarity::Epic;
	case EItemType::BusinessCardBlack: return ELootBoxRarity::Legendary;
	default:                           return ELootBoxRarity::Common;
	}
}

int32 UEmployeePotentialHelper::GetAdditionalResetCost()
{
	return 100;
}

FText UEmployeePotentialHelper::GetPotentialOptionValueText(const FPotentialOptionLine& Option)
{
	switch (Option.OptionType)
	{
	case EPotentialOptionType::CriticalChance:
		// 집계 스케일은 0~1 배수라 표기용 %p 로 올린다 — 값 25 = +1.0%p
		return FText::FromString(FString::Printf(TEXT("+%.1f%%p"), Option.Value * CritChancePerValue * 100.f));
	case EPotentialOptionType::CriticalDamage:
		return FText::FromString(FString::Printf(TEXT("+%.1f배"), Option.Value * CritDamagePerValue));
	default:
		return FText::FromString(FString::Printf(TEXT("+%d%%"), FMath::RoundToInt(Option.Value)));
	}
}

FText UEmployeePotentialHelper::GetPotentialOptionDescription(const FPotentialOptionLine& Option)
{
	return FText::Format(FText::FromString(TEXT("{0} {1}")), GetPotentialOptionName(Option.OptionType), GetPotentialOptionValueText(Option));
}

float UEmployeePotentialHelper::GetRarityUpgradeChancePercent(ELootBoxRarity CurrentRarity, ELootBoxRarity MaxAchievedRarity, ELootBoxRarity CardCeiling)
{
	const TArray<FPotentialRarityOdds> Effective = GetEffectiveRarityOdds(MaxAchievedRarity, CardCeiling);
	if (Effective.IsEmpty())
	{
		// 표가 없을 때 100% 로 보이지 않게 한다
		return 0.f;
	}

	float StayOrBelow = 0.f;
	for (const FPotentialRarityOdds& Row : Effective)
	{
		if (static_cast<uint8>(Row.Rarity) <= static_cast<uint8>(CurrentRarity))
		{
			StayOrBelow += Row.Percent;
		}
	}
	return FMath::Clamp(100.f - StayOrBelow, 0.f, 100.f);
}

FString UEmployeePotentialHelper::GetLockedLineUnlockText(int32 LineIndex)
{
	switch (LineIndex)
	{
	case 1:  return TEXT("★3에 열림");
	case 2:  return TEXT("★6에 열림");
	default: return FString();
	}
}

FText UEmployeePotentialHelper::GetAdditionalOptionDescription(const FAdditionalOptionLine& Option)
{
	FText OptionName = GetAdditionalOptionName(Option.OptionType);
	return FText::Format(FText::FromString(TEXT("{0} +{1}%")), OptionName, FText::AsNumber(FMath::RoundToInt(Option.Value)));
}

FText UEmployeePotentialHelper::GetPotentialOptionName(EPotentialOptionType OptionType)
{
	if (UTableManagerSubsystem* Mgr = GetTableMgrForPotential())
	{
		const FText Label = Mgr->GetPotentialOptionDisplayName(OptionType);
		if (!Label.IsEmpty())
		{
			return Label;
		}
	}
	UE_LOG(LogTemp, Warning, TEXT("[EmployeePotential] Missing display name for option %d"), static_cast<int32>(OptionType));
	return FText::GetEmpty();
}

FText UEmployeePotentialHelper::GetAdditionalOptionName(EAdditionalOptionType OptionType)
{
	if (UTableManagerSubsystem* Mgr = GetTableMgrForPotential())
	{
		const FText Label = Mgr->GetAdditionalOptionDisplayName(OptionType);
		if (!Label.IsEmpty())
		{
			return Label;
		}
	}
	return FText::FromString(TEXT("알 수 없음"));
}

FPotentialModifiers UEmployeePotentialHelper::AggregateModifiers(const FPotentialAbility& Potential)
{
	FPotentialModifiers Mods;
	for (const FPotentialOptionLine& Line : Potential.Options)
	{
		switch (Line.OptionType)
		{
		case EPotentialOptionType::WorkEfficiency: Mods.ScoreMult     += Line.Value / 100.0f; break;
		case EPotentialOptionType::IncomeBonus:    Mods.IncomeMult    += Line.Value / 100.0f; break;
		case EPotentialOptionType::ExpGain:        Mods.ExpMult       += Line.Value / 100.0f; break;
		case EPotentialOptionType::CriticalChance: Mods.CritChanceAdd += Line.Value * CritChancePerValue; break;
		case EPotentialOptionType::CriticalDamage: Mods.CritDamageAdd += Line.Value * CritDamagePerValue; break;
		default: break; // 풀 외 enum(재확장 대비 잔존)은 무시
		}
	}
	return Mods;
}
