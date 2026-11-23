#pragma once

struct FLaunchGiftRules
{
	static bool CanDeliver(bool bSavedTutorialCompleted, bool bTutorialCompleted)
	{
		return bSavedTutorialCompleted && bTutorialCompleted;
	}

	static bool ShouldShowToast(bool bPending, bool bRewardSplashShown, bool bCityScreenIdle)
	{
		return bPending && !bRewardSplashShown && bCityScreenIdle;
	}
};
