#pragma once

#include "CoreMinimal.h"
#include "Data/MailboxSaveData.h"

struct FMailPackageRules
{
	static bool IsPackage(const FMailEntry& Entry) { return !Entry.PackageTitle.IsEmpty(); }

	static int32 CountRewardKinds(const TArray<FMissionReward>& Rewards)
	{
		TSet<EResourceType> Resources;
		TSet<EItemType> Items;
		for (const FMissionReward& Reward : Rewards)
		{
			if (Reward.ResourceType != EResourceType::None && Reward.Amount > 0)
			{
				Resources.Add(Reward.ResourceType);
			}
			if (Reward.ItemType != EItemType::None && Reward.ItemAmount > 0)
			{
				Items.Add(Reward.ItemType);
			}
		}
		return Resources.Num() + Items.Num();
	}
};
