#include "Data/SkylineResultView.h"

TArray<CGRewardChip::FDisplayEntry> FSkylineResultView::SumRewards(const TArray<FMissionReward>& Rewards)
{
	TArray<CGRewardChip::FDisplayEntry> Sum;
	for (const CGRewardChip::FDisplayEntry& Entry : CGRewardChip::BuildDisplayEntries(Rewards))
	{
		CGRewardChip::FDisplayEntry* Same = Sum.FindByPredicate([&Entry](const CGRewardChip::FDisplayEntry& Existing)
		{
			return Existing.ItemType == Entry.ItemType && Existing.ResourceType == Entry.ResourceType;
		});
		if (Same) Same->Quantity += Entry.Quantity;
		else Sum.Add(Entry);
	}
	return Sum;
}

FSkylineResultView FSkylineResultView::Build(const FSkylineRunResult& Run, int32 BestBefore, int32 MaxFloor)
{
	FSkylineResultView View;
	View.FromFloor = Run.FromFloor;
	View.ReachedFloor = Run.ReachedFloor;
	View.ClimbedFloors = FMath::Max(Run.ReachedFloor - Run.FromFloor, 0);
	View.MaxFloor = MaxFloor;
	View.Band = !Run.DidClimb() ? ESkylineResultBand::NoClimb
		: Run.ReachedFloor > BestBefore ? ESkylineResultBand::NewRecord : ESkylineResultBand::Climbed;

	// Climb 은 최고 층에 닿으면 StopFloor 를 0 으로 둔다
	View.bSummit = MaxFloor > 0 && (Run.ReachedFloor >= MaxFloor || Run.StopFloor <= 0);
	if (!View.bSummit)
	{
		View.StopFloor = Run.StopFloor;
		View.StopRequirement = Run.StopRequirement;
		View.StopPower = Run.TeamPower;
		if (Run.Floors.Num() > 0 && Run.Floors.Last().Floor == Run.StopFloor)
		{
			const FSkylineFloorBeat& Stop = Run.Floors.Last();
			View.bStopBoss = Stop.bBoss;
			View.StopRequirement = Stop.Requirement;
			View.StopPower = Stop.EffectivePower;
		}
		View.Shortfall = FMath::Max(View.StopRequirement - View.StopPower, 0.0f);
	}

	View.Rewards = SumRewards(Run.Rewards);
	return View;
}
