#if WITH_DEV_AUTOMATION_TESTS

#include "Misc/AutomationTest.h"
#include "Data/RankingVisitAwayClock.h"

// 방문 = 짧은 자리 비움 ― 귀환 정산 초 = 앱이 앞에 떠 있던 방문 시간 + 방문 중 미룬 세션 오프라인 초(상한 12시간).
// 백그라운드 구간을 앞 시간으로 세면 같은 구간을 세션 열기의 서버 오프라인 초가 한 번 더 준다.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRankingVisitAwayClockTest, "CGR.Ranking.VisitAwayClock",
	EAutomationTestFlags::ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FRankingVisitAwayClockTest::RunTest(const FString& Parameters)
{
	constexpr double Cap = 12.0 * 60.0 * 60.0;

	{
		FRankingVisitAwayClock Clock;
		TestEqual(TEXT("시작 전에는 정산할 시간이 없다"), Clock.End(100.0, Cap), 0.0);
		TestTrue(TEXT("방문 진입이 시계를 켠다"), Clock.Begin(100.0, false));
		TestTrue(TEXT("켜져 있으면 비운 상태"), Clock.bActive);
		TestFalse(TEXT("방문 중 다른 도시로 옮겨도 처음 시작이 기준"), Clock.Begin(150.0, false));
		TestEqual(TEXT("앞에 떠 있던 방문 시간 그대로"), Clock.End(400.0, Cap), 300.0);
		TestFalse(TEXT("정산하면 꺼진다"), Clock.bActive);
		TestEqual(TEXT("두 번 정산하지 않는다"), Clock.End(500.0, Cap), 0.0);
	}
	{
		FRankingVisitAwayClock Clock;
		Clock.Begin(0.0, false);
		Clock.EnterBackground(60.0);
		Clock.EnterForeground(3600.0);
		TestEqual(TEXT("백그라운드 구간은 세지 않는다"), Clock.End(3660.0, Cap), 120.0);
	}
	{
		FRankingVisitAwayClock Clock;
		Clock.Begin(0.0, false);
		Clock.EnterBackground(60.0);
		Clock.EnterForeground(3600.0);
		Clock.DeferOfflineSeconds(3540.0);
		TestEqual(TEXT("방문 중 온 서버 오프라인 초를 귀환 정산에 더한다"), Clock.End(3660.0, Cap), 3660.0);
	}
	{
		FRankingVisitAwayClock Clock;
		Clock.DeferOfflineSeconds(500.0);
		Clock.Begin(0.0, false);
		TestEqual(TEXT("방문 전에 온 오프라인 초는 방문 몫이 아니다"), Clock.End(10.0, Cap), 10.0);
	}
	{
		FRankingVisitAwayClock Clock;
		Clock.Begin(0.0, /*bInBackground=*/true);
		Clock.EnterForeground(50.0);
		TestEqual(TEXT("백그라운드에서 시작하면 앞으로 돌아온 때부터 센다"), Clock.End(80.0, Cap), 30.0);
	}
	{
		FRankingVisitAwayClock Clock;
		Clock.Begin(0.0, false);
		Clock.EnterBackground(10.0);
		TestEqual(TEXT("백그라운드 중 정산은 들어가기 전까지만"), Clock.End(9999.0, Cap), 10.0);
	}
	{
		FRankingVisitAwayClock Clock;
		Clock.Begin(0.0, false);
		Clock.DeferOfflineSeconds(Cap);
		TestEqual(TEXT("합계는 오프라인 상한까지"), Clock.End(600.0, Cap), Cap);
	}
	{
		FRankingVisitAwayClock Clock;
		Clock.Begin(100.0, false);
		TestEqual(TEXT("시계가 뒤로 가면 그 구간은 0"), Clock.End(50.0, Cap), 0.0);
	}
	return true;
}

#endif
