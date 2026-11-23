#pragma once

#include "CoreMinimal.h"
#include "Table/CountryInfoTable.h"

namespace ManufacturingGuideCountryRules
{
	inline TArray<EResourceType> MissingMaterials(const TArray<TPair<EResourceType, int32>>& RecipeMaterials,
		const TMap<EResourceType, int64>& Inventory, int32 ProductQuantity)
	{
		TArray<EResourceType> Missing;
		for (const TPair<EResourceType, int32>& Material : RecipeMaterials)
		{
			const int64 Available = Inventory.FindRef(Material.Key);
			if (Available < static_cast<int64>(Material.Value) * ProductQuantity) { Missing.Add(Material.Key); }
		}
		return Missing;
	}

	inline bool ShouldRecoverMaterials(bool bHasMatchingFactoryLine, bool bHasPendingOrder,
		bool bHasRecipe, const TArray<EResourceType>& Missing)
	{
		return !bHasMatchingFactoryLine && bHasPendingOrder && bHasRecipe && !Missing.IsEmpty();
	}

	inline bool SupportsFactoryIndustry(const FCountryInfoTable& Country, ECompanyType Industry)
	{
		return Country.bSupportsFactory && (Industry == ECompanyType::None
			|| Country.SupportedIndustries.IsEmpty() || Country.SupportedIndustries.Contains(Industry));
	}

	inline TArray<EResourceType> MaterialsWithoutMiningLines(const TArray<EResourceType>& NeededMaterials,
		const TArray<EResourceType>& ActiveResources)
	{
		TArray<EResourceType> MissingLines;
		for (const EResourceType Resource : NeededMaterials)
		{
			if (!ActiveResources.Contains(Resource)) { MissingLines.AddUnique(Resource); }
		}
		return MissingLines;
	}

	inline EResourceType NextMineMaterial(const FCountryInfoTable& Country,
		const TArray<EResourceType>& NeededMaterials, const TArray<EResourceType>& MissingLines)
	{
		if (!Country.bSupportsMine) { return EResourceType::None; }
		for (const EResourceType Resource : MissingLines)
		{
			if (Country.MinableResources.Contains(Resource)) { return Resource; }
		}
		for (const EResourceType Resource : NeededMaterials)
		{
			if (Country.MinableResources.Contains(Resource)) { return Resource; }
		}
		return EResourceType::None;
	}

	inline bool ShouldLeaveMineForInstallation(const FCountryInfoTable& Country,
		const TArray<EResourceType>& MissingLines)
	{
		return !MissingLines.IsEmpty() && NextMineMaterial(Country, MissingLines, MissingLines) == EResourceType::None;
	}

	// 필요한 설비를 모두 설치한 뒤 기존 라인에서 함께 기다린다.
	inline int32 MinePriority(const FCountryInfoTable& Country,
		const TArray<TPair<EResourceType, int32>>& RecipeMaterials,
		const TArray<EResourceType>& NeededMaterials,
		const TArray<EResourceType>& ActiveResources,
		const TArray<EResourceType>& MissingLines)
	{
		if (!Country.bSupportsMine) { return INDEX_NONE; }
		bool bHasRecipeResource = false;
		bool bHasNeededResource = false;
		bool bHasRelevantLine = false;
		bool bHasMissingLine = false;
		for (const TPair<EResourceType, int32>& Material : RecipeMaterials)
		{
			if (!Country.MinableResources.Contains(Material.Key)) { continue; }
			bHasRecipeResource = true;
			const bool bNeeded = NeededMaterials.Contains(Material.Key);
			bHasNeededResource |= bNeeded;
			bHasRelevantLine |= ActiveResources.Contains(Material.Key) && (bNeeded || NeededMaterials.IsEmpty());
			bHasMissingLine |= MissingLines.Contains(Material.Key);
		}
		if (!bHasRecipeResource) { return INDEX_NONE; }
		return bHasMissingLine ? 5 : bHasNeededResource ? (bHasRelevantLine ? 4 : 3) : (bHasRelevantLine ? 2 : 1);
	}

	struct FGoalMineWaitSource
	{
		EResourceType Resource;
		double RatePerSecond;
		double Room;
		double Pending;
		double Delay = 0.0;
	};

	// 입고는 라인별 정수 단위이므로 소수 진행을 더해 한 개로 앞당기지 않는다.
	inline double EstimateGoalMineWaitSeconds(TArray<FGoalMineWaitSource> Sources, double Remaining)
	{
		if (Remaining <= 0.0) { return 0.0; }
		Sources.RemoveAll([](const FGoalMineWaitSource& Source)
		{
			return !FMath::IsFinite(Source.RatePerSecond) || Source.RatePerSecond <= 0.0
				|| !FMath::IsFinite(Source.Room) || Source.Room <= 0.0 || !FMath::IsFinite(Source.Pending)
				|| !FMath::IsFinite(Source.Delay);
		});
		// 나라마다 창고 한도가 달라도 같은 원료는 한 창고에 쌓인다 ― 라인은 제 나라 한도까지만 보태고 합은 가장 큰 한도까지
		auto ProducedAt = [&Sources](double Seconds)
		{
			double Total = 0.0;
			TSet<EResourceType> Seen;
			for (const FGoalMineWaitSource& First : Sources)
			{
				if (Seen.Contains(First.Resource)) { continue; }
				Seen.Add(First.Resource);
				double Produced = 0.0;
				double Room = 0.0;
				for (const FGoalMineWaitSource& Source : Sources)
				{
					if (Source.Resource != First.Resource) { continue; }
					Produced += FMath::Min(Source.Room, FMath::FloorToDouble(FMath::Max(0.0, Source.Pending)
						+ Source.RatePerSecond * FMath::Max(0.0, Seconds - Source.Delay)));
					Room = FMath::Max(Room, Source.Room);
				}
				Total += FMath::Min(Produced, Room);
			}
			return Total;
		};
		double Upper = 0.0;
		for (const FGoalMineWaitSource& Source : Sources)
		{
			Upper = FMath::Max(Upper, Source.Delay + (Source.Room + 1.0) / Source.RatePerSecond);
		}
		if (ProducedAt(Upper) < Remaining) { return -1.0; }
		double Lower = 0.0;
		for (int32 Iteration = 0; Iteration < 32; ++Iteration)
		{
			const double Middle = (Lower + Upper) * 0.5;
			if (ProducedAt(Middle) >= Remaining) { Upper = Middle; }
			else { Lower = Middle; }
		}
		return Upper;
	}

	inline double EstimateRecipeWaitSeconds(const TArray<FGoalMineWaitSource>& Sources,
		const TArray<TPair<EResourceType, int32>>& RecipeMaterials, const TMap<EResourceType, int64>& Inventory)
	{
		double LongestWait = 0.0;
		for (const TPair<EResourceType, int32>& Material : RecipeMaterials)
		{
			const int64 Remaining = static_cast<int64>(Material.Value) - Inventory.FindRef(Material.Key);
			if (Remaining <= 0) { continue; }
			const TArray<FGoalMineWaitSource> MaterialSources = Sources.FilterByPredicate(
				[&Material](const FGoalMineWaitSource& Source) { return Source.Resource == Material.Key; });
			const double MaterialWait = EstimateGoalMineWaitSeconds(MaterialSources, static_cast<double>(Remaining));
			if (MaterialWait < 0.0) { return -1.0; }
			LongestWait = FMath::Max(LongestWait, MaterialWait);
		}
		return LongestWait;
	}

	// 시간을 못 잴 때 막힌 첫 원료 ― 도는 라인이 있는데도 못 채우면 창고 한도가 모자란 것(bOutStorageShort)
	inline EResourceType FindRecipeWaitBlocker(const TArray<FGoalMineWaitSource>& Sources,
		const TArray<TPair<EResourceType, int32>>& RecipeMaterials, const TMap<EResourceType, int64>& Inventory, bool& bOutStorageShort)
	{
		bOutStorageShort = false;
		for (const TPair<EResourceType, int32>& Material : RecipeMaterials)
		{
			const int64 Remaining = static_cast<int64>(Material.Value) - Inventory.FindRef(Material.Key);
			if (Remaining <= 0) { continue; }
			const TArray<FGoalMineWaitSource> MaterialSources = Sources.FilterByPredicate(
				[&Material](const FGoalMineWaitSource& Source) { return Source.Resource == Material.Key; });
			if (EstimateGoalMineWaitSeconds(MaterialSources, static_cast<double>(Remaining)) >= 0.0) { continue; }
			bOutStorageShort = MaterialSources.ContainsByPredicate([](const FGoalMineWaitSource& Source)
			{
				return FMath::IsFinite(Source.RatePerSecond) && Source.RatePerSecond > 0.0;
			});
			return Material.Key;
		}
		return EResourceType::None;
	}
}
