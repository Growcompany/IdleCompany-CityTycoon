#pragma once

#include "CoreMinimal.h"

namespace HQGrowthGuideRules
{
	struct FFloorCandidate
	{
		int32 BuildingIndex;
		int64 NextFloorCost;
		bool bCanAddSeats;
	};

	inline int32 PickCheapestFloorCompany(const TArray<FFloorCandidate>& Candidates)
	{
		int32 BestIndex = INDEX_NONE;
		int64 BestCost = 0;
		for (const FFloorCandidate& Candidate : Candidates)
		{
			if (!Candidate.bCanAddSeats || Candidate.BuildingIndex < 0 || Candidate.NextFloorCost < 0) { continue; }
			if (BestIndex == INDEX_NONE || Candidate.NextFloorCost < BestCost
				|| (Candidate.NextFloorCost == BestCost && Candidate.BuildingIndex < BestIndex))
			{
				BestIndex = Candidate.BuildingIndex;
				BestCost = Candidate.NextFloorCost;
			}
		}
		return BestIndex;
	}

	enum class EBrickUpgradeChoice : uint8 { None, Speed, Capacity, Laborer };

	struct FBrickUpgradeCandidate
	{
		int64 Cost = 0;
		float BricksPerSecond = 0.f;
		bool bCanPurchase = false;
		bool bMaxed = false;
	};

	inline EBrickUpgradeChoice PickBrickUpgrade(int32 LaborerCount, float CurrentRate,
		const FBrickUpgradeCandidate& Speed, const FBrickUpgradeCandidate& Capacity, const FBrickUpgradeCandidate& Laborer)
	{
		if (!FMath::IsFinite(CurrentRate) || CurrentRate < 0.f) { return EBrickUpgradeChoice::None; }
		const auto CanImprove = [CurrentRate](const FBrickUpgradeCandidate& Candidate)
		{
			return Candidate.bCanPurchase && !Candidate.bMaxed && Candidate.Cost >= 0
				&& FMath::IsFinite(Candidate.BricksPerSecond) && Candidate.BricksPerSecond > CurrentRate;
		};
		if (LaborerCount <= 0) { return CanImprove(Laborer) ? EBrickUpgradeChoice::Laborer : EBrickUpgradeChoice::None; }
		EBrickUpgradeChoice BestChoice = EBrickUpgradeChoice::None;
		const FBrickUpgradeCandidate* BestCandidate = nullptr;
		const FBrickUpgradeCandidate* Candidates[] = {&Speed, &Capacity};
		for (int32 CandidateIndex = 0; CandidateIndex < 2; ++CandidateIndex)
		{
			const FBrickUpgradeCandidate& Candidate = *Candidates[CandidateIndex];
			if (!CanImprove(Candidate)) { continue; }
			const double Gain = static_cast<double>(Candidate.BricksPerSecond) - CurrentRate;
			const double BestGain = BestCandidate ? static_cast<double>(BestCandidate->BricksPerSecond) - CurrentRate : 0.0;
			const bool bBetter = !BestCandidate || (Candidate.Cost == 0
				? BestCandidate->Cost > 0 || Gain > BestGain
				: BestCandidate->Cost > 0 && Gain / static_cast<double>(Candidate.Cost) > BestGain / static_cast<double>(BestCandidate->Cost));
			if (bBetter)
			{
				BestCandidate = &Candidate;
				BestChoice = CandidateIndex == 0 ? EBrickUpgradeChoice::Speed : EBrickUpgradeChoice::Capacity;
			}
		}
		if (BestChoice != EBrickUpgradeChoice::None) { return BestChoice; }
		return Speed.bMaxed && Capacity.bMaxed && CanImprove(Laborer) ? EBrickUpgradeChoice::Laborer : EBrickUpgradeChoice::None;
	}

	struct FBrickUpgradeHint
	{
		bool Update(int32 TargetHQLevel, int64 AvailableBricks, int64 BlockedCost)
		{
			if (HQLevel != TargetHQLevel || (BlockedCost > 0 && BlockedCost != RequiredBricks)
				|| (RequiredBricks > 0 && AvailableBricks >= RequiredBricks)
				|| (BlockedCost > 0 && AvailableBricks >= BlockedCost))
			{
				HQLevel = TargetHQLevel;
				RequiredBricks = 0;
				bDismissed = false;
			}
			if (BlockedCost > AvailableBricks && BlockedCost > 0)
			{
				if (RequiredBricks == 0) { bDismissed = false; }
				RequiredBricks = BlockedCost;
			}
			return IsActive();
		}

		void Dismiss() { if (RequiredBricks > 0) { bDismissed = true; } }
		bool IsActive() const { return RequiredBricks > 0 && !bDismissed; }

	private:
		int32 HQLevel = INDEX_NONE;
		int64 RequiredBricks = 0;
		bool bDismissed = false;
	};
}
