#pragma once

#include "CoreMinimal.h"
#include "UI/Element/HQ/HQPanelTypes.h"

// 본사 레벨업 축하 창 보상 카드의 두 줄 글자 — 본사 창 「다음 레벨 보상」 칸(FHQRewardSlot)과 같은 목록에서 파생한다
namespace HQCelebrationReward
{
	struct FCardText
	{
		bool bUnlock = false;
		FText Small;
		FText Large;
	};

	inline FCardText MakeCardText(const FHQRewardSlot& Reward)
	{
		FCardText Result;
		switch (Reward.Style)
		{
		case EHQRewardSlotStyle::Industry:
			Result.bUnlock = true;
			Result.Small = NSLOCTEXT("HQCelebration", "NewIndustry", "새 업종");
			Result.Large = Reward.Caption;
			break;
		case EHQRewardSlotStyle::Feature:
			Result.bUnlock = true;
			Result.Small = NSLOCTEXT("HQCelebration", "NewFeature", "새 기능");
			Result.Large = Reward.Caption;
			break;
		case EHQRewardSlotStyle::Menu:
			Result.bUnlock = true;
			Result.Small = NSLOCTEXT("HQCelebration", "NewMenu", "새 메뉴");
			Result.Large = Reward.Caption;
			break;
		case EHQRewardSlotStyle::Building:
			Result.bUnlock = true;
			Result.Small = NSLOCTEXT("HQCelebration", "NewBuilding", "새 빌딩");
			Result.Large = Reward.Count.IsEmpty()
				? Reward.Caption
				: FText::Format(NSLOCTEXT("HQCelebration", "BuildingWithCount", "{0} · {1}"), Reward.Caption, Reward.Count);
			break;
		case EHQRewardSlotStyle::Plain:
			Result.bUnlock = false;
			Result.Small = Reward.Caption;
			Result.Large = Reward.Count;
			break;
		}
		return Result;
	}
}
