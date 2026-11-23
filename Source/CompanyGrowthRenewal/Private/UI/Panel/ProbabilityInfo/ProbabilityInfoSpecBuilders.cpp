#include "UI/Panel/ProbabilityInfo/ProbabilityInfoSpecBuilders.h"

#include "Data/EmployeePotentialData.h"
#include "Data/EmployeeTypes.h"
#include "Data/GachaRecruitmentData.h"
#include "Engine/Engine.h"
#include "Engine/GameInstance.h"
#include "Engine/World.h"
#include "Enum/EmployeeEquipmentTypes.h"
#include "Enum/LootBoxRarity.h"
#include "Global/GlobalUtilFunctions.h"
#include "Manager/BuildingSkinManagerSubsystem.h"
#include "Manager/BuildingTraitManagerSubsystem.h"
#include "Manager/EmployeeEquipmentManagerSubsystem.h"
#include "Manager/LaunchLootManagerSubsystem.h"
#include "Manager/RecruitmentManagerSubsystem.h"
#include "Manager/TableManagerSubsystem.h"
#include "Table/BuildingSkinData.h"
#include "Table/BuildingTraitTable.h"
#include "Table/EmployeeEquipmentTable.h"
#include "Table/GachaOddsTable.h"
#include "Table/LaunchLootBandTable.h"
#include "Table/LaunchLootTable.h"
#include "Table/ResourceInfo.h"
#include "Table/ShopItemTable.h"
#include "Utils/FirstTraitGachaRules.h"

#define LOCTEXT_NAMESPACE "ProbabilityInfoSpec"

namespace ProbabilityInfoSpecLocal
{
	const ELootBoxRarity GachaRarities[] = {
		ELootBoxRarity::Common, ELootBoxRarity::Unusual, ELootBoxRarity::Rare, ELootBoxRarity::Epic, ELootBoxRarity::Legendary };
	constexpr int32 GachaRarityCount = static_cast<int32>(UE_ARRAY_COUNT(GachaRarities));

	const EItemType BusinessCards[] = { EItemType::BusinessCardPaper, EItemType::BusinessCardGold, EItemType::BusinessCardBlack };
	constexpr int32 BusinessCardCount = static_cast<int32>(UE_ARRAY_COUNT(BusinessCards));

	const UGameInstance* ResolveGameInstance(const UObject* WorldContext)
	{
		if (!WorldContext) return nullptr;
		if (const UGameInstance* Instance = Cast<UGameInstance>(WorldContext)) return Instance;
		const UWorld* ContextWorld = GEngine ? GEngine->GetWorldFromContextObject(WorldContext, EGetWorldErrorMode::LogAndReturnNull) : nullptr;
		return ContextWorld ? ContextWorld->GetGameInstance() : nullptr;
	}

	template <typename TSubsystem>
	TSubsystem* FindSubsystem(const UObject* WorldContext)
	{
		const UGameInstance* Instance = ResolveGameInstance(WorldContext);
		return Instance ? Instance->GetSubsystem<TSubsystem>() : nullptr;
	}

	float PercentOf(const TArray<FGachaRarityChance>& Rows, ELootBoxRarity Rarity)
	{
		const FGachaRarityChance* Found = Rows.FindByPredicate([Rarity](const FGachaRarityChance& Row) { return Row.Rarity == Rarity; });
		return Found ? Found->Percent : 0.f;
	}

	bool Differs(float A, float B)
	{
		return FMath::Abs(A - B) > KINDA_SMALL_NUMBER;
	}

	FText RarityName(ELootBoxRarity Rarity)
	{
		return FText::FromString(FLootBoxRarityUtility::GetKoreanName(Rarity));
	}

	FLinearColor RarityColor(ELootBoxRarity Rarity)
	{
		return FLootBoxRarityUtility::GetRarityColor(Rarity).CopyWithNewOpacity(1.f);
	}

	FText PercentNumber(float Value)
	{
		return FText::FromString(UGlobalUtilFunctions::FormatProbabilityNumber(Value));
	}

	FText RoundingFoot()
	{
		return LOCTEXT("RoundingFoot", "확률은 반올림해 표시합니다");
	}

	// 큰 숫자 = 상시 확률, 천장 때문에 다음 1회가 다를 때만 그 값을 함께 싣는다
	TArray<FProbabilityGradeCell> MakeRaritySummary(const TArray<FGachaRarityChance>& Shown, const TArray<FGachaRarityChance>& Next)
	{
		TArray<FProbabilityGradeCell> Cells;
		for (const ELootBoxRarity Rarity : GachaRarities)
		{
			FProbabilityGradeCell& Cell = Cells.AddDefaulted_GetRef();
			Cell.GradeName = RarityName(Rarity);
			Cell.GradeColor = RarityColor(Rarity);
			Cell.Percent = PercentOf(Shown, Rarity);
			const float NextPercent = PercentOf(Next, Rarity);
			if (Next.Num() > 0 && Differs(NextPercent, Cell.Percent))
			{
				Cell.NextPullPercent = NextPercent;
			}
		}
		return Cells;
	}

	void AddSoftHardPity(FProbabilityInfoTab& Tab, const FText& Label, const FText& GradeText, const FGachaPityRuleRow& Rule, int32 Count, const FText& HardSuffix)
	{
		if (Rule.HardPity <= 0) return;
		FProbabilityPity& Pity = Tab.Pity.AddDefaulted_GetRef();
		Pity.Label = Label;
		Pity.Max = Rule.HardPity;
		Pity.Current = FMath::Clamp(Count, 0, Rule.HardPity);
		Pity.RuleText = (Rule.SoftPityStart > 0 && Rule.SoftPityBonusPerPull > 0.f)
			? FText::Format(LOCTEXT("SoftHardRule", "{0}회부터 회당 {1} +{2}%p · {3}회째 {4}"),
				FText::AsNumber(Rule.SoftPityStart), GradeText, PercentNumber(Rule.SoftPityBonusPerPull), FText::AsNumber(Rule.HardPity), HardSuffix)
			: FText::Format(LOCTEXT("HardRule", "{0}회째 {1}"), FText::AsNumber(Rule.HardPity), HardSuffix);
	}

	FText AmountText(const FLaunchLootTable& Entry)
	{
		if (Entry.bScaleWithProject) return FText::GetEmpty();
		// RollLoot 와 같은 하한 보정 ― 표시 장수와 지급 장수가 갈라지지 않게
		const int64 AmountLow = FMath::Max<int64>(1, Entry.AmountMin);
		const int64 AmountHigh = FMath::Max<int64>(AmountLow, Entry.AmountMax);
		if (Entry.ResourceType != EResourceType::None)
		{
			return AmountLow == AmountHigh
				? FText::AsNumber(AmountLow)
				: FText::Format(LOCTEXT("ResourceAmountRange", "{0}~{1}"), FText::AsNumber(AmountLow), FText::AsNumber(AmountHigh));
		}
		return AmountLow == AmountHigh
			? FText::Format(LOCTEXT("ItemAmount", "{0}장"), FText::AsNumber(AmountLow))
			: FText::Format(LOCTEXT("ItemAmountRange", "{0}~{1}장"), FText::AsNumber(AmountLow), FText::AsNumber(AmountHigh));
	}

	void DescribeLootReward(const UTableManagerSubsystem& Tables, const FLaunchLootTable& Entry, FProbabilityItem& OutItem)
	{
		if (Entry.ResourceType != EResourceType::None)
		{
			bool bFound = false;
			const FResourceInfo Info = Tables.GetResourceInfo(Entry.ResourceType, bFound);
			if (bFound)
			{
				OutItem.Name = Info.DisplayName;
				OutItem.Icon = Info.Icon;
			}
			else
			{
				UE_LOG(LogTemp, Warning, TEXT("[ProbabilityInfoSpec] DT_Resource 에 재화 %d 행 없음 ― 출시 보상 이름·아이콘이 빕니다"), static_cast<int32>(Entry.ResourceType));
			}
		}
		else
		{
			OutItem.Name = GetItemTypeDisplayName(Entry.ItemType);
			FShopItemTable ShopRow;
			if (Tables.GetShopItemByItemType(Entry.ItemType, ShopRow))
			{
				OutItem.Icon = ShopRow.Icon;
			}
		}
		OutItem.AmountText = AmountText(Entry);
	}

	bool IsSameLootLine(const FLaunchLootTable& A, const FLaunchLootTable& B)
	{
		return A.ResourceType == B.ResourceType && A.ItemType == B.ItemType && A.AmountMin == B.AmountMin
			&& A.AmountMax == B.AmountMax && A.bScaleWithProject == B.bScaleWithProject;
	}

	struct FLootLine
	{
		const FLaunchLootTable* Entry = nullptr;
		int64 Weight = 0;
	};

	void MergeLootLine(TArray<FLootLine>& Lines, const FLaunchLootTable& Entry, bool bMatchMinTier)
	{
		FLootLine* Found = Lines.FindByPredicate([&Entry, bMatchMinTier](const FLootLine& Line)
		{
			return IsSameLootLine(*Line.Entry, Entry) && (!bMatchMinTier || Line.Entry->MinTier == Entry.MinTier);
		});
		if (Found)
		{
			Found->Weight += Entry.Weight;
			return;
		}
		Lines.Add(FLootLine{ &Entry, Entry.Weight });
	}

	int32 EquipmentTicketRank(EItemType Ticket)
	{
		switch (Ticket)
		{
		case EItemType::EmployeeEquipmentTicketNormal:   return 0;
		case EItemType::EmployeeEquipmentTicketAdvanced: return 1;
		case EItemType::EmployeeEquipmentTicketPremium:  return 2;
		default:                                         return 3;
		}
	}
}

namespace ProbabilityInfoSpec
{
	using namespace ProbabilityInfoSpecLocal;

	FProbabilityInfoSpec BuildRecruitment(const UObject* WorldContext, int32 BuildingIndex, EGachaTier SelectedTier)
	{
		const URecruitmentManagerSubsystem* Recruitment = FindSubsystem<URecruitmentManagerSubsystem>(WorldContext);
		if (!Recruitment)
		{
			UE_LOG(LogTemp, Warning, TEXT("[ProbabilityInfoSpec] 채용 매니저 없음 ― 빈 확률 창"));
			return FProbabilityInfoSpec();
		}
		return BuildRecruitmentForHR(WorldContext, Recruitment->GetHRPowerBreakdown(BuildingIndex), SelectedTier);
	}

	FProbabilityInfoSpec BuildRecruitmentForHR(const UObject* WorldContext, const FRecruitmentHRPowerBreakdown& HRPower, EGachaTier SelectedTier)
	{
		FProbabilityInfoSpec Spec;
		const URecruitmentManagerSubsystem* Recruitment = FindSubsystem<URecruitmentManagerSubsystem>(WorldContext);
		if (!Recruitment)
		{
			UE_LOG(LogTemp, Warning, TEXT("[ProbabilityInfoSpec] 채용 매니저 없음 ― 빈 확률 창"));
			return Spec;
		}

		Spec.Title = LOCTEXT("RecruitTitle", "채용 확률 정보");
		Spec.FootText = RoundingFoot();
		const int32 TotalPower = HRPower.GetTotalPower();
		const EGachaTier Tiers[] = { EGachaTier::Normal, EGachaTier::Advanced, EGachaTier::Premium };
		for (const EGachaTier Tier : Tiers)
		{
			FProbabilityInfoTab& Tab = Spec.Tabs.AddDefaulted_GetRef();
			Tab.Label = GetItemTypeDisplayName(URecruitmentManagerSubsystem::GetTicketTypeForTier(Tier));
			const TArray<FGachaRarityChance> Shown = Recruitment->GetProbabilityTableForUI(Tier, TotalPower);
			const TArray<FGachaRarityChance> Next = Recruitment->GetNextPullProbabilityTableForUI(Tier, TotalPower);
			if (Shown.IsEmpty())
			{
				UE_LOG(LogTemp, Warning, TEXT("[ProbabilityInfoSpec] 채용 확률표 없음 (Tier=%d)"), static_cast<int32>(Tier));
			}
			Tab.Summary = MakeRaritySummary(Shown, Next);

			if (Tier == EGachaTier::Normal)
			{
				// 칸 아래 「기본」 = 건물 특성 몫을 뺀 HR 로 본 같은 표
				const TArray<FGachaRarityChance> WithoutTrait = Recruitment->GetProbabilityTableForUI(Tier, HRPower.EmployeePower);
				for (int32 Index = 0; Index < Tab.Summary.Num(); ++Index)
				{
					Tab.Summary[Index].BasePercent = PercentOf(WithoutTrait, GachaRarities[Index]);
				}
				Tab.BandText = FText::Format(LOCTEXT("HRBand", "HR {0} 적용 중 · HR이 높을수록 좋은 등급이 잘 나옵니다"), FText::AsNumber(TotalPower));
				Tab.BandChips.Add(FText::Format(LOCTEXT("HREmployeeChip", "직원 {0}"), FText::AsNumber(HRPower.EmployeePower)));
				if (HRPower.TraitPower > 0)
				{
					Tab.BandChips.Add(FText::Format(LOCTEXT("HRTraitChip", "건물 특성 +{0}"), FText::AsNumber(HRPower.TraitPower)));
				}
				Tab.NoteText = LOCTEXT("NormalNoPity", "일반 채용권은 보장이 없습니다. 레전드 직원은 고급·프리미엄 채용권에서만 나옵니다.");
				continue;
			}

			Tab.BandText = LOCTEXT("PaidHRBand", "HR은 일반 채용권에만 적용됩니다");
			if (const FGachaPityRuleRow* Rule = Recruitment->GetPityRule(Tier))
			{
				AddSoftHardPity(Tab, LOCTEXT("LegendaryPity", "레전드 보장"), RarityName(ELootBoxRarity::Legendary), *Rule,
					Recruitment->GetPityCount(Tier), LOCTEXT("LegendaryConfirmed", "레전드 확정"));
			}
			else
			{
				UE_LOG(LogTemp, Warning, TEXT("[ProbabilityInfoSpec] 채용 천장 규칙 없음 (Tier=%d)"), static_cast<int32>(Tier));
			}
		}
		Spec.DefaultTab = FMath::Clamp(static_cast<int32>(SelectedTier), 0, Spec.Tabs.Num() - 1);
		return Spec;
	}

	FProbabilityInfoSpec BuildBuildingGacha(const UObject* WorldContext, bool bSkin, bool bAdvancedSelected)
	{
		FProbabilityInfoSpec Spec;
		const UTableManagerSubsystem* Tables = FindSubsystem<UTableManagerSubsystem>(WorldContext);
		const UBuildingTraitManagerSubsystem* Traits = bSkin ? nullptr : FindSubsystem<UBuildingTraitManagerSubsystem>(WorldContext);
		const UBuildingSkinManagerSubsystem* Skins = bSkin ? FindSubsystem<UBuildingSkinManagerSubsystem>(WorldContext) : nullptr;
		if (!Tables || (!Traits && !Skins))
		{
			UE_LOG(LogTemp, Warning, TEXT("[ProbabilityInfoSpec] 특성/스킨 매니저 없음 ― 빈 확률 창 (bSkin=%d)"), bSkin ? 1 : 0);
			return Spec;
		}

		Spec.Title = bSkin ? LOCTEXT("SkinTitle", "스킨 뽑기 확률 정보") : LOCTEXT("TraitTitle", "특성 뽑기 확률 정보");
		const FGachaPityRuleRow* Rule = bSkin ? Skins->GetPityRule() : Traits->GetPityRule();
		if (!Rule)
		{
			UE_LOG(LogTemp, Warning, TEXT("[ProbabilityInfoSpec] 특성/스킨 천장 규칙 없음 (bSkin=%d)"), bSkin ? 1 : 0);
		}
		// 실제 특성 뽑기(PickRandomTraitOfRarity)가 후보 필터에 쓰는 누적 횟수 ― 일반·고급 특성권이 함께 센다
		const int32 TraitPullsAllTime = Traits ? Traits->GetInventory().GachaData.TotalPullsAllTime : 0;

		for (const bool bAdvanced : { false, true })
		{
			FProbabilityInfoTab& Tab = Spec.Tabs.AddDefaulted_GetRef();
			Tab.Label = GetItemTypeDisplayName(bSkin ? UBuildingSkinManagerSubsystem::GetTicketType(bAdvanced)
				: UBuildingTraitManagerSubsystem::GetTicketType(bAdvanced));
			const TArray<FGachaRarityChance> Shown = bSkin ? Skins->GetSkinProbabilityTableForUI(bAdvanced) : Traits->GetTraitProbabilityTableForUI(bAdvanced);
			const TArray<FGachaRarityChance> Next = bSkin ? Skins->GetSkinNextPullTableForUI(bAdvanced) : Traits->GetTraitNextPullTableForUI(bAdvanced);
			Tab.Summary = MakeRaritySummary(Shown, Next);

			// 품목 % = 다음 1회 등급 확률 ÷ 이번 뽑기 후보 수 (뽑기는 후보 중 균등). 스킨은 가진 것이, 특성은 첫 뽑기 필터에 걸린 것이 후보에서 빠져 0%
			for (int32 Index = GachaRarityCount - 1; Index >= 0; --Index)
			{
				const ELootBoxRarity Rarity = GachaRarities[Index];
				const float GroupPercent = PercentOf(Next, Rarity);
				if (GroupPercent <= 0.f) continue;

				TArray<FText> Names;
				TArray<bool> bPickable;
				if (bSkin)
				{
					TArray<FBuildingSkinData> Pool = Skins->GetGachaPoolSkins(Rarity);
					Pool.StableSort([](const FBuildingSkinData& A, const FBuildingSkinData& B) { return A.SkinID < B.SkinID; });
					bool bAllOwned = false;
					TSet<int32> CandidateIds;
					for (const FBuildingSkinData& Candidate : Skins->GetGachaPickCandidates(Rarity, bAllOwned)) CandidateIds.Add(Candidate.SkinID);
					for (const FBuildingSkinData& Skin : Pool)
					{
						Names.Add(Skin.DisplayName);
						bPickable.Add(CandidateIds.Contains(Skin.SkinID));
					}
				}
				else
				{
					TArray<FBuildingTraitTableRow> Pool = Traits->GetGachaPoolTraits(Rarity);
					Pool.StableSort([](const FBuildingTraitTableRow& A, const FBuildingTraitTableRow& B) { return A.SortOrder < B.SortOrder; });
					for (const FBuildingTraitTableRow& Trait : Pool)
					{
						Names.Add(Trait.DisplayName);
						// 실제 뽑기와 같은 첫 뽑기 필터를 행마다 적용한다 ― 첫 뽑기면 수익·효율 후보만 남고 나머지는 0%
						TArray<FBuildingTraitTableRow> Probe = { Trait };
						FirstTraitGachaRules::FilterPool(Probe, TraitPullsAllTime);
						bPickable.Add(Probe.Num() == 1);
					}
				}
				int32 PickableCount = 0;
				for (const bool bCan : bPickable) PickableCount += bCan ? 1 : 0;
				if (PickableCount == 0)
				{
					// 실제 뽑기는 다른 등급으로 다시 굴리지 않고 실패한다(천장 원복, 로컬 차감 경로만 티켓 반환) ― 그래서 품목은 모두 0% 로 둔다
					UE_LOG(LogTemp, Warning, TEXT("[ProbabilityInfoSpec] %s 등급 %d 후보 0개인데 확률 %.3f%% ― 이 등급이 나오면 뽑기가 실패합니다 (첫 특성 뽑기=%d)"),
						bSkin ? TEXT("스킨") : TEXT("특성"), static_cast<int32>(Rarity), GroupPercent, (!bSkin && TraitPullsAllTime == 0) ? 1 : 0);
				}

				FProbabilityGroup& Group = Tab.Groups.AddDefaulted_GetRef();
				Group.GradeName = RarityName(Rarity);
				Group.GradeColor = RarityColor(Rarity);
				Group.Percent = GroupPercent;
				Group.ItemCount = Names.Num();
				for (int32 ItemIndex = 0; ItemIndex < Names.Num(); ++ItemIndex)
				{
					FProbabilityItem& Item = Group.Items.AddDefaulted_GetRef();
					Item.Name = Names[ItemIndex];
					Item.Percent = (bPickable[ItemIndex] && PickableCount > 0) ? GroupPercent / PickableCount : 0.f;
				}
			}

			if (Rule)
			{
				const int32 SinceEpic = bSkin ? Skins->GetPullsSinceEpic(bAdvanced) : Traits->GetPullsSinceEpic(bAdvanced);
				const int32 SinceLegendary = bSkin ? Skins->GetPullsSinceLegendary(bAdvanced) : Traits->GetPullsSinceLegendary(bAdvanced);
				AddSoftHardPity(Tab, LOCTEXT("EpicPity", "에픽 보장"), RarityName(ELootBoxRarity::Epic), *Rule, SinceEpic,
					LOCTEXT("EpicOrBetterConfirmed", "에픽 이상 확정"));
				if (Rule->GrandPity > 0)
				{
					FProbabilityPity& Grand = Tab.Pity.AddDefaulted_GetRef();
					Grand.Label = LOCTEXT("LegendaryPity", "레전드 보장");
					Grand.Max = Rule->GrandPity;
					Grand.Current = FMath::Clamp(SinceLegendary, 0, Rule->GrandPity);
					Grand.RuleText = FText::Format(LOCTEXT("GrandRule", "{0}회째 레전드 확정"), FText::AsNumber(Rule->GrandPity));
				}
			}
		}

		const int32 MythicCount = bSkin ? Tables->GetBuildingSkinsByRarity(ELootBoxRarity::Mythic).Num()
			: Tables->GetBuildingTraitsByRarity(ELootBoxRarity::Mythic).Num();
		Spec.FootText = MythicCount > 0
			? FText::Format(LOCTEXT("MythicFoot", "신화 {0}종은 뽑기에서 나오지 않습니다 · 확률은 반올림해 표시합니다"), FText::AsNumber(MythicCount))
			: RoundingFoot();
		Spec.DefaultTab = bAdvancedSelected ? 1 : 0;
		return Spec;
	}

	FProbabilityInfoSpec BuildEquipment(const UObject* WorldContext, FName SelectedBannerId)
	{
		FProbabilityInfoSpec Spec;
		const UTableManagerSubsystem* Tables = FindSubsystem<UTableManagerSubsystem>(WorldContext);
		const UEmployeeEquipmentManagerSubsystem* Equipment = FindSubsystem<UEmployeeEquipmentManagerSubsystem>(WorldContext);
		if (!Tables || !Equipment)
		{
			UE_LOG(LogTemp, Warning, TEXT("[ProbabilityInfoSpec] 장비 매니저 없음 ― 빈 확률 창"));
			return Spec;
		}

		Spec.Title = LOCTEXT("EquipmentTitle", "장비 뽑기 확률 정보");
		Spec.FootText = LOCTEXT("EquipmentFoot", "같은 등급 안의 품목은 모두 같은 확률입니다 · 확률은 반올림해 표시합니다");

		TArray<const FEmployeeEquipmentBannerRow*> Banners;
		for (const TPair<FName, FEmployeeEquipmentBannerRow>& Pair : Tables->GetEmployeeEquipmentBanners())
		{
			Banners.Add(&Pair.Value);
		}
		Banners.StableSort([](const FEmployeeEquipmentBannerRow& A, const FEmployeeEquipmentBannerRow& B)
		{
			const int32 RankA = EquipmentTicketRank(A.TicketType);
			const int32 RankB = EquipmentTicketRank(B.TicketType);
			return RankA != RankB ? RankA < RankB : A.BannerId.LexicalLess(B.BannerId);
		});

		constexpr int32 GradeCount = static_cast<int32>(EEmployeeEquipmentGrade::Count);
		for (const FEmployeeEquipmentBannerRow* Banner : Banners)
		{
			if (Banner->BannerId == SelectedBannerId)
			{
				Spec.DefaultTab = Spec.Tabs.Num();
			}
			FProbabilityInfoTab& Tab = Spec.Tabs.AddDefaulted_GetRef();
			Tab.Label = GetItemTypeDisplayName(Banner->TicketType);

			const TArray<int32> NextWeights = Equipment->GetNextGradeWeights(Banner->BannerId);
			if (NextWeights.Num() != GradeCount || Banner->GradeWeights.Num() != GradeCount)
			{
				UE_LOG(LogTemp, Warning, TEXT("[ProbabilityInfoSpec] 장비 상자 %s 확률표가 올바르지 않음 ― 탭을 비웁니다"), *Banner->BannerId.ToString());
				continue;
			}
			const TMap<FName, float> ItemChances = Equipment->GetNextDefinitionProbabilities(Banner->BannerId);
			if (ItemChances.IsEmpty())
			{
				UE_LOG(LogTemp, Warning, TEXT("[ProbabilityInfoSpec] 장비 상자 %s 품목 확률 없음(정의·등급 풀 DT 확인) ― 품목이 모두 0%%로 보입니다"), *Banner->BannerId.ToString());
			}
			for (const FName DefinitionId : Banner->DefinitionIds)
			{
				if (!Tables->FindEmployeeEquipmentDefinition(DefinitionId))
				{
					UE_LOG(LogTemp, Warning, TEXT("[ProbabilityInfoSpec] 장비 상자 %s 의 정의 %s 가 DT_EmployeeEquipmentDefinition 에 없음 ― 목록에서 빠집니다"),
						*Banner->BannerId.ToString(), *DefinitionId.ToString());
				}
			}

			for (int32 GradeIndex = 0; GradeIndex < GradeCount; ++GradeIndex)
			{
				const FEmployeeEquipmentGradeRow* GradeRow = Tables->FindEmployeeEquipmentGrade(static_cast<EEmployeeEquipmentGrade>(GradeIndex));
				if (!GradeRow)
				{
					UE_LOG(LogTemp, Warning, TEXT("[ProbabilityInfoSpec] DT_EmployeeEquipmentGrade 에 등급 %d 행 없음 ― 등급 이름이 비고 흰색으로 보입니다"), GradeIndex);
				}
				FProbabilityGradeCell& Cell = Tab.Summary.AddDefaulted_GetRef();
				Cell.GradeName = GradeRow ? GradeRow->DisplayName : FText::GetEmpty();
				Cell.GradeColor = GradeRow ? GradeRow->Color : FLinearColor::White;
				Cell.Percent = Banner->GradeWeights[GradeIndex] / 100.f;
				const float NextPercent = NextWeights[GradeIndex] / 100.f;
				if (Differs(NextPercent, Cell.Percent))
				{
					Cell.NextPullPercent = NextPercent;
				}
			}

			for (int32 GradeIndex = GradeCount - 1; GradeIndex >= 0; --GradeIndex)
			{
				const float GroupPercent = NextWeights[GradeIndex] / 100.f;
				if (GroupPercent <= 0.f) continue;
				const EEmployeeEquipmentGrade Grade = static_cast<EEmployeeEquipmentGrade>(GradeIndex);
				FProbabilityGroup& Group = Tab.Groups.AddDefaulted_GetRef();
				Group.GradeName = Tab.Summary[GradeIndex].GradeName;
				Group.GradeColor = Tab.Summary[GradeIndex].GradeColor;
				Group.Percent = GroupPercent;
				for (const FName DefinitionId : Banner->DefinitionIds)
				{
					const FEmployeeEquipmentDefinitionRow* Definition = Tables->FindEmployeeEquipmentDefinition(DefinitionId);
					if (!Definition || Definition->Grade != Grade) continue;
					FProbabilityItem& Item = Group.Items.AddDefaulted_GetRef();
					Item.Name = Definition->DisplayName;
					const FEmployeeEquipmentSlotRow* SlotRow = Tables->FindEmployeeEquipmentSlot(Definition->EquipmentSlot);
					if (!SlotRow)
					{
						UE_LOG(LogTemp, Warning, TEXT("[ProbabilityInfoSpec] DT_EmployeeEquipmentSlot 에 부위 %d 행 없음 ― %s 부위 태그가 빕니다"),
							static_cast<int32>(Definition->EquipmentSlot), *DefinitionId.ToString());
					}
					// 등급 묶음 품목은 아이콘 칸이 없는 UIE_ProbabilityItemRow 로 그린다 ― 아이콘을 싣지 않아 보이지 않는 텍스처를 읽지 않는다
					Item.Tag = SlotRow ? SlotRow->DisplayName : FText::GetEmpty();
					Item.Percent = ItemChances.FindRef(DefinitionId) * 100.f;
				}
				Group.ItemCount = Group.Items.Num();
			}

			const FEmployeeEquipmentPityState PityState = Equipment->GetState().BannerStates.FindRef(Banner->PityGroupId);
			auto AddGuarantee = [&Tab, Banner](EEmployeeEquipmentGrade Grade, const FText& GradeName, int32 Threshold, int32 Since)
			{
				if (Threshold <= 0) return;
				// 이 등급 아래가 전혀 안 나오는 상자는 매번 보장이라 막대를 두지 않는다
				int32 LowerWeight = 0;
				for (int32 Lower = 0; Lower < static_cast<int32>(Grade); ++Lower) LowerWeight += Banner->GradeWeights[Lower];
				if (LowerWeight <= 0) return;

				FProbabilityPity& Pity = Tab.Pity.AddDefaulted_GetRef();
				Pity.Max = Threshold;
				Pity.Current = FMath::Clamp(Since, 0, Threshold);
				if (Grade == EEmployeeEquipmentGrade::Ascendant)
				{
					Pity.Label = FText::Format(LOCTEXT("ExactGuarantee", "{0} 보장"), GradeName);
					Pity.RuleText = FText::Format(LOCTEXT("ExactGuaranteeRule", "{0}회째 {1} 확정"), FText::AsNumber(Threshold), GradeName);
				}
				else
				{
					Pity.Label = FText::Format(LOCTEXT("AtLeastGuarantee", "{0} 이상 보장"), GradeName);
					Pity.RuleText = FText::Format(LOCTEXT("AtLeastGuaranteeRule", "{0}회 안에 {1} 이상 1개"), FText::AsNumber(Threshold), GradeName);
				}
			};
			AddGuarantee(EEmployeeEquipmentGrade::Epic, Tab.Summary[static_cast<int32>(EEmployeeEquipmentGrade::Epic)].GradeName,
				Banner->EpicPity, PityState.SinceEpic);
			AddGuarantee(EEmployeeEquipmentGrade::Legendary, Tab.Summary[static_cast<int32>(EEmployeeEquipmentGrade::Legendary)].GradeName,
				Banner->LegendaryPity, PityState.SinceLegendary);
			AddGuarantee(EEmployeeEquipmentGrade::Ascendant, Tab.Summary[static_cast<int32>(EEmployeeEquipmentGrade::Ascendant)].GradeName,
				Banner->AscendantPity, PityState.SinceAscendant);
		}

		if (!SelectedBannerId.IsNone() && !Tables->FindEmployeeEquipmentBanner(SelectedBannerId))
		{
			UE_LOG(LogTemp, Warning, TEXT("[ProbabilityInfoSpec] 고른 장비 상자 %s 없음 ― 첫 탭으로 엽니다"), *SelectedBannerId.ToString());
		}
		return Spec;
	}

	FProbabilityInfoSpec BuildPotential(const UObject* WorldContext, const FEmployeeInstance& Employee, EItemType SelectedCard)
	{
		FProbabilityInfoSpec Spec;
		Spec.Title = LOCTEXT("PotentialTitle", "명함 등급 상승 확률");
		Spec.PanelWidth = 1120.f;
		Spec.FootText = LOCTEXT("PotentialFoot", "한 번에 한 등급만 오릅니다 · 상한에 닿은 명함은 등급은 그대로 두고 옵션 값만 다시 정합니다");

		const ELootBoxRarity Current = Employee.PotentialAbility.CurrentRarity;
		const ELootBoxRarity MaxAchieved = Employee.PotentialAbility.MaxAchievedRarity;

		FProbabilityMatrix& Matrix = Spec.Matrix;
		for (const EItemType Card : BusinessCards)
		{
			const ELootBoxRarity Ceiling = UEmployeePotentialHelper::GetCubeCeiling(Card);
			Matrix.ColumnTitles.Add(GetItemTypeDisplayName(Card));
			Matrix.ColumnCaptions.Add(FText::Format(LOCTEXT("CardCeiling", "{0}까지"), RarityName(Ceiling)));
			Matrix.ColumnColors.Add(RarityColor(Ceiling));
		}
		Matrix.SelectedColumn = INDEX_NONE;
		for (int32 Column = 0; Column < BusinessCardCount; ++Column)
		{
			if (BusinessCards[Column] == SelectedCard) Matrix.SelectedColumn = Column;
		}
		if (Matrix.SelectedColumn == INDEX_NONE)
		{
			UE_LOG(LogTemp, Warning, TEXT("[ProbabilityInfoSpec] 명함이 아닌 아이템으로 잠재 확률 창 요청 (ItemType=%d)"), static_cast<int32>(SelectedCard));
		}

		for (int32 RowIndex = 0; RowIndex < GachaRarityCount; ++RowIndex)
		{
			const ELootBoxRarity RowRarity = GachaRarities[RowIndex];
			const bool bCurrentRow = RowRarity == Current;
			if (bCurrentRow) Matrix.CurrentRow = RowIndex;

			FProbabilityMatrixRow& MatrixRow = Matrix.Rows.AddDefaulted_GetRef();
			MatrixRow.GradeName = RarityName(RowRarity);
			MatrixRow.GradeColor = RarityColor(RowRarity);
			if (RowRarity == ELootBoxRarity::Legendary)
			{
				MatrixRow.SpanText = LOCTEXT("TopGrade", "최고 등급 · 더 오르지 않습니다");
				continue;
			}
			for (const EItemType Card : BusinessCards)
			{
				const ELootBoxRarity Ceiling = UEmployeePotentialHelper::GetCubeCeiling(Card);
				if (static_cast<uint8>(RowRarity) >= static_cast<uint8>(Ceiling))
				{
					MatrixRow.Cells.Add(-1.f);
					continue;
				}
				// 지금 줄은 이 직원의 하락 방지 기준까지 넣어 결정 띠와 같은 값을 보인다
				MatrixRow.Cells.Add(bCurrentRow
					? UEmployeePotentialHelper::GetRarityUpgradeChancePercent(Current, MaxAchieved, Ceiling)
					: UEmployeePotentialHelper::GetRarityUpgradeChancePercent(RowRarity, RowRarity, Ceiling));
			}
		}

		FProbabilityDecision& Decision = Spec.Decision;
		Decision.Who = FText::FromString(Employee.EmployeeName);
		Decision.FromGrade = RarityName(Current);
		Decision.FromColor = RarityColor(Current);
		if (Matrix.SelectedColumn != INDEX_NONE && static_cast<uint8>(Current) < static_cast<uint8>(ELootBoxRarity::Legendary))
		{
			const ELootBoxRarity NextRarity = static_cast<ELootBoxRarity>(static_cast<uint8>(Current) + 1);
			const ELootBoxRarity SelectedCeiling = UEmployeePotentialHelper::GetCubeCeiling(SelectedCard);
			Decision.Sub = FText::Format(LOCTEXT("DecisionSub", "잠재능력 · {0} 사용"), GetItemTypeDisplayName(SelectedCard));
			if (static_cast<uint8>(Current) >= static_cast<uint8>(SelectedCeiling))
			{
				// 표의 상한 칸과 같은 판정 ― 이 명함으로는 등급이 오르지 않는다
				Decision.bAtCeiling = true;
				Decision.ToGrade = LOCTEXT("DecisionCeiling", "상한");
				Decision.Percent = 0.f;
			}
			else
			{
				Decision.ToGrade = RarityName(NextRarity);
				Decision.ToColor = RarityColor(NextRarity);
				Decision.Percent = UEmployeePotentialHelper::GetRarityUpgradeChancePercent(Current, MaxAchieved, SelectedCeiling);
			}
		}
		return Spec;
	}

	FProbabilityInfoSpec BuildLaunchLoot(const UObject* WorldContext, int32 BoardTier, FName DefaultBandKey)
	{
		FProbabilityInfoSpec Spec;
		const UTableManagerSubsystem* Tables = FindSubsystem<UTableManagerSubsystem>(WorldContext);
		if (!Tables)
		{
			UE_LOG(LogTemp, Warning, TEXT("[ProbabilityInfoSpec] TableManager 없음 ― 빈 출시 보상 확률 창"));
			return Spec;
		}

		Spec.Title = LOCTEXT("LaunchLootTitle", "출시 보상 확률");
		Spec.PanelWidth = 1300.f;
		const FName BandKeys[] = { FName(TEXT("Low")), FName(TEXT("Mid")), FName(TEXT("High")) };
		constexpr int32 BandKeyCount = static_cast<int32>(UE_ARRAY_COUNT(BandKeys));
		for (int32 BandIndex = 0; BandIndex < BandKeyCount; ++BandIndex)
		{
			if (BandKeys[BandIndex] == DefaultBandKey) Spec.DefaultTab = BandIndex;

			FProbabilityInfoTab& Tab = Spec.Tabs.AddDefaulted_GetRef();
			FLaunchLootBandRow BandRow;
			if (Tables->GetLaunchLootBand(BandKeys[BandIndex], BandRow))
			{
				Tab.Label = BandRow.DisplayName;
			}
			else
			{
				UE_LOG(LogTemp, Warning, TEXT("[ProbabilityInfoSpec] DT_LaunchLootBand 에 %s 행 없음 ― 탭 이름이 빕니다"), *BandKeys[BandIndex].ToString());
			}
			Tab.SubLabel = FText::FromString(ULaunchLootManagerSubsystem::GetScoreBandLabel(BandIndex));
			Tab.BandText = FText::Format(LOCTEXT("LootBand", "출시 보상 칸마다 따로 뽑습니다 · 티어 {0} 기준 · 합계 100%"), FText::AsNumber(BoardTier));

			const TArray<FLaunchLootTable>* Entries = Tables->GetLaunchLootEntries(BandKeys[BandIndex]);
			if (!Entries)
			{
				UE_LOG(LogTemp, Warning, TEXT("[ProbabilityInfoSpec] DT_LaunchLoot 에 %s 행 없음"), *BandKeys[BandIndex].ToString());
				continue;
			}

			TArray<FLootLine> OpenLines;
			TArray<FLootLine> LockedLines;
			int64 TotalWeight = 0;
			for (const FLaunchLootTable& Entry : *Entries)
			{
				// 출시 확정 롤이 빼는 비례 행은 분모에도 잠금 줄에도 두지 않는다(같은 판정·같은 스케일 기준)
				if (!ULaunchLootManagerSubsystem::IsEntryScaleUsable(Entry, ULaunchLootManagerSubsystem::LaunchLootScaleBasis))
				{
					continue;
				}
				if (ULaunchLootManagerSubsystem::IsEntryRollable(Entry, BoardTier))
				{
					MergeLootLine(OpenLines, Entry, false);
					TotalWeight += Entry.Weight;
				}
				else if (Entry.Weight > 0 && Entry.MinTier > BoardTier && (Entry.MaxTier <= 0 || Entry.MinTier <= Entry.MaxTier))
				{
					MergeLootLine(LockedLines, Entry, true);
				}
			}

			OpenLines.StableSort([](const FLootLine& A, const FLootLine& B) { return A.Weight > B.Weight; });
			for (const FLootLine& Line : OpenLines)
			{
				FProbabilityItem& Item = Tab.Rows.AddDefaulted_GetRef();
				DescribeLootReward(*Tables, *Line.Entry, Item);
				Item.Percent = TotalWeight > 0 ? static_cast<float>(100.0 * Line.Weight / TotalWeight) : 0.f;
			}

			LockedLines.StableSort([](const FLootLine& A, const FLootLine& B) { return A.Entry->MinTier < B.Entry->MinTier; });
			for (const FLootLine& Line : LockedLines)
			{
				FProbabilityItem& Item = Tab.LockedRows.AddDefaulted_GetRef();
				DescribeLootReward(*Tables, *Line.Entry, Item);
				Item.LockedText = FText::Format(LOCTEXT("LockedTier", "티어 {0}부터"), FText::AsNumber(Line.Entry->MinTier));
			}
			if (!Tab.LockedRows.IsEmpty())
			{
				Tab.LockedHeader = LOCTEXT("LockedHeader", "높은 티어에서 열리는 보상");
			}
		}

		if (!DefaultBandKey.IsNone() && Spec.DefaultTab == 0 && DefaultBandKey != BandKeys[0])
		{
			UE_LOG(LogTemp, Warning, TEXT("[ProbabilityInfoSpec] 출시 보상 구간 키 %s 를 모름 ― 무난 탭으로 엽니다"), *DefaultBandKey.ToString());
		}
		return Spec;
	}
}

#undef LOCTEXT_NAMESPACE
