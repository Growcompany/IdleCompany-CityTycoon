#pragma once

#include "CoreMinimal.h"

// 경제 시각이 한 번 건너뛰거나 검증될 때 생산·주문 기록을 옮길 양. 기록이 그 공백을 겪었는지에 따라 둘 중 하나를 쓴다
struct FEconomyTimeRebase
{
	// 공백 전부터 있던 기록 ― 상한 안 공백은 흐른 것으로 치고 넘친 몫만 늦춘다(FGameClockRules::EconomyRebaseShift)
	FTimespan Shift;

	// 공백 뒤 미검증 시각(서버 시각 동기 전·포그라운드 복귀 뒤 첫 샘플 전)에 찍힌 기록 ― 건너뛴 폭 전체.
	// 그 기록은 드러난 공백 뒤에 생겼으므로 공백을 진행·만료에 넣지 않고, 찍힌 뒤 실제로 흐른 경과만 남긴다
	FTimespan AfterGapShift;

	const FTimespan& For(bool bAfterGap) const { return bAfterGap ? AfterGapShift : Shift; }
};

// 게임 하루/주 키 = KST(UTC+9) 자정 기준. 장비권 주간 키는 통합 시 이 함수로 연결한다.
struct FGameClockRules
{
	static constexpr int64 KstOffsetSeconds = 9 * 3600;
	static constexpr int64 DaySeconds = 86400;

	// 이만큼 이상 뒤로 간 샘플만 채택한다 ― 응답 지연·초 내림으로 1초 안팎 뒤로 가는 샘플이 하루 키를 되돌리지 않게
	static constexpr int64 BackwardAdoptThresholdSeconds = 30;

	// 외삽값과 샘플 차이가 이보다 크면 드리프트 경고 1줄
	static constexpr int64 DriftWarningSeconds = 60;

	// 단조 규칙: 앞으로 간 샘플은 채택, 뒤로 간 샘플은 30초 이상일 때만(기기 수면 뒤 보정)
	static bool ShouldAdoptSample(int64 Extrapolated, int64 Sample)
	{
		return Sample > Extrapolated || Extrapolated - Sample >= BackwardAdoptThresholdSeconds;
	}

	// 경제 시각이 한 번에 건너뛴 폭(Jump)에 맞춰 생산·주문 기록을 옮길 양.
	// 앞으로는 상한(Cap)까지만 흐른 것으로 치고 넘친 몫만큼 기록을 늦춘다(양수).
	// 뒤로 간 몫은 같은 양만큼 기록을 당겨(음수) 이미 흐른 진행을 그대로 둔다.
	static FTimespan EconomyRebaseShift(const FTimespan& Jump, const FTimespan& Cap)
	{
		if (Jump < FTimespan::Zero())
		{
			return Jump;
		}
		return Jump > Cap ? Jump - Cap : FTimespan::Zero();
	}

	// 건너뛴 폭 하나에서 두 종류 기록의 이동량을 만든다. 공백 뒤에 찍힌 기록은 앞으로든 뒤로든 축과 함께 움직인다
	static FEconomyTimeRebase MakeEconomyRebase(const FTimespan& Jump, const FTimespan& Cap)
	{
		FEconomyTimeRebase Rebase;
		Rebase.Shift = EconomyRebaseShift(Jump, Cap);
		Rebase.AfterGapShift = Jump;
		return Rebase;
	}

	static FDateTime KstFromUnix(int64 Unix)
	{
		return FDateTime::FromUnixTimestamp(Unix) + FTimespan::FromSeconds(static_cast<double>(KstOffsetSeconds));
	}

	static FString DayKeyFromUnix(int64 Unix)
	{
		const FDateTime Kst = KstFromUnix(Unix);
		return FDateTime(Kst.GetYear(), Kst.GetMonth(), Kst.GetDay()).ToString(TEXT("%Y-%m-%d"));
	}

	// EDayOfWeek 는 Monday=0 — 이번 주 월요일 00:00(KST)
	static FString WeekKeyFromUnix(int64 Unix)
	{
		const FDateTime Kst = KstFromUnix(Unix);
		const FDateTime Midnight(Kst.GetYear(), Kst.GetMonth(), Kst.GetDay());
		return (Midnight - FTimespan::FromDays(static_cast<int32>(Kst.GetDayOfWeek()))).ToString(TEXT("%Y-%m-%d"));
	}

	static int64 SecondsIntoKstDay(int64 Unix)
	{
		const int64 Local = Unix + KstOffsetSeconds;
		return ((Local % DaySeconds) + DaySeconds) % DaySeconds;
	}

	static int64 SecondsUntilNextDayKst(int64 Unix)
	{
		return DaySeconds - SecondsIntoKstDay(Unix);
	}

	static int64 SecondsUntilNextWeekKst(int64 Unix)
	{
		const int32 DayOfWeek = static_cast<int32>(KstFromUnix(Unix).GetDayOfWeek());
		const int64 DaysLeft = 7 - DayOfWeek;
		return DaysLeft * DaySeconds - SecondsIntoKstDay(Unix);
	}

	static int32 HourKst(int64 Unix)
	{
		return KstFromUnix(Unix).GetHour();
	}

	// 24h 미만 "HH:MM:SS", 이상 "N일 HH:MM". 음수는 0 으로 클램프
	static FString FormatCountdown(int64 Seconds)
	{
		const int64 S = FMath::Max<int64>(0, Seconds);
		const int64 Days = S / DaySeconds;
		const int64 Rem = S % DaySeconds;
		const int64 H = Rem / 3600;
		const int64 M = (Rem % 3600) / 60;
		const int64 Sec = Rem % 60;
		if (Days > 0)
		{
			return FString::Printf(TEXT("%lld일 %02lld:%02lld"), Days, H, M);
		}
		return FString::Printf(TEXT("%02lld:%02lld:%02lld"), H, M, Sec);
	}
};
