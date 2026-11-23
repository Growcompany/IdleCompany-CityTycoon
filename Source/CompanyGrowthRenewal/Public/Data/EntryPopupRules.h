#pragma once

#include "CoreMinimal.h"
#include "Data/LiveOpsSaveData.h"

// 접속·하루 첫 한가한 순간에 스스로 여는 라이브옵스 창. 한 번에 하나, 앞 창이 닫혀야 다음
enum class EEntryPopup : uint8
{
	None,
	Mailbox,
	Attendance,
	Notice,
};

struct FEntryPopupRules
{
	// 화면이 한가해진 뒤 이만큼 더 한가해야 연다 ― 창을 닫고 다음 창을 여는 사이(메뉴 → 출석)에 끼어들지 않는다
	static constexpr double SettleSeconds = 1.0;

	// 알림 글씨가 창 위에 겹치지 않게 사라질 때까지 기다리되, 알림이 줄줄이 와도 이 이상은 미루지 않는다
	static constexpr double ToastWaitMaxSeconds = 8.0;

	// 튜토리얼 끝 순서(우편 → 소식 → 출석)는 이어서 연다 ― 받기 알림이 사라지길 오래 기다리면 창 사이가 비어 보인다
	static constexpr double TutorialEndSettleSeconds = 0.3;
	static constexpr double TutorialEndToastWaitMaxSeconds = 1.0;

	static double ResolveSettleSeconds(bool bTutorialEndSequence)
	{
		return bTutorialEndSequence ? TutorialEndSettleSeconds : SettleSeconds;
	}

	static double ResolveToastWaitMaxSeconds(bool bTutorialEndSequence)
	{
		return bTutorialEndSequence ? TutorialEndToastWaitMaxSeconds : ToastWaitMaxSeconds;
	}

	static bool ShouldRunTutorialEndSequence(bool bLaunchGiftDelivered, const FEntryPopupSaveData& Save)
	{
		return bLaunchGiftDelivered && !Save.bTutorialEndSequenceDone;
	}

	static bool ShouldDeferForGoalReward(bool bGoalClaimOnScreen, bool bTutorialEndSequence)
	{
		return bGoalClaimOnScreen && !bTutorialEndSequence;
	}

	// 튜토리얼 후속만 우편 → 공지 → 출석, 이후 접속은 출석 → 공지다.
	static EEntryPopup ResolveNext(bool bCanClaimAttendance, bool bUnreadNotice, const FString& TodayKey,
		const FEntryPopupSaveData& Save, bool bTutorialEndSequence, bool bHasLaunchGift = false)
	{
		if (TodayKey.IsEmpty())
		{
			return EEntryPopup::None;
		}
		if (bTutorialEndSequence)
		{
			if (bHasLaunchGift && !Save.bLaunchGiftMailboxShown)
			{
				return EEntryPopup::Mailbox;
			}
			if (bUnreadNotice && Save.LastNoticeDayKey != TodayKey)
			{
				return EEntryPopup::Notice;
			}
		}
		if (bCanClaimAttendance && Save.LastAttendanceDayKey != TodayKey)
		{
			return EEntryPopup::Attendance;
		}
		if (bUnreadNotice && Save.LastNoticeDayKey != TodayKey)
		{
			return EEntryPopup::Notice;
		}
		return EEntryPopup::None;
	}

	static void MarkShown(EEntryPopup Popup, const FString& TodayKey, FEntryPopupSaveData& Save)
	{
		if (Popup == EEntryPopup::Mailbox)
		{
			Save.bLaunchGiftMailboxShown = true;
		}
		else if (Popup == EEntryPopup::Attendance)
		{
			Save.LastAttendanceDayKey = TodayKey;
		}
		else if (Popup == EEntryPopup::Notice)
		{
			Save.LastNoticeDayKey = TodayKey;
		}
	}
};
