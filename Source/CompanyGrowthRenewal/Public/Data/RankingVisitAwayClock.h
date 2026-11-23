#pragma once

#include "CoreMinimal.h"

/**
 * 랭킹 도시 방문 = 짧은 자리 비움.
 * 방문 중에는 내 도시 세이브를 쓰지 않고 귀환 때 디스크를 다시 읽으므로, 방문 직전 저장부터 귀환 로드까지 운영 틱을 멈추고
 * 그동안 앱이 실제로 앞에 떠 있던 시간을 귀환 때 오프라인 정산과 같은 경로로 한 번 지급한다.
 *
 * - 앞에 떠 있던 시간은 단조 시계(FPlatformTime::Seconds)로 센다. 동기 뒤 경제 시계는 서버 시각 + 이 단조 경과라 포그라운드 동안 둘이 같다.
 *   백그라운드 구간은 세지 않는다 ― 그 몫은 세션 열기의 서버 오프라인 초가 준다(백그라운드 복귀 뒤 경제 시계가 표본으로 따라잡는 공백이 그 몫이다)
 * - 방문 중에 도착한 세션 오프라인 초는 지금 쌓으면 귀환 로드가 버리므로 여기 모았다가 귀환 정산에 더한다
 * - 합계는 오프라인 상한(12시간)까지
 */
struct FRankingVisitAwayClock
{
	bool bActive = false;
	double ForegroundSeconds = 0.0;
	// 지금 세는 포그라운드 구간의 시작. 백그라운드 중이면 음수
	double SpanStartSeconds = -1.0;
	double DeferredOfflineSeconds = 0.0;

	// 이미 시작했으면 false (방문 중 다른 도시로 옮겨 가도 처음 시작이 기준이다)
	bool Begin(double NowSeconds, bool bInBackground)
	{
		if (bActive)
		{
			return false;
		}
		bActive = true;
		ForegroundSeconds = 0.0;
		DeferredOfflineSeconds = 0.0;
		SpanStartSeconds = bInBackground || !FMath::IsFinite(NowSeconds) ? -1.0 : NowSeconds;
		return true;
	}

	void EnterBackground(double NowSeconds)
	{
		CloseSpan(NowSeconds);
	}

	void EnterForeground(double NowSeconds)
	{
		if (bActive && SpanStartSeconds < 0.0 && FMath::IsFinite(NowSeconds))
		{
			SpanStartSeconds = NowSeconds;
		}
	}

	void DeferOfflineSeconds(double Seconds)
	{
		if (bActive && FMath::IsFinite(Seconds) && Seconds > 0.0)
		{
			DeferredOfflineSeconds += Seconds;
		}
	}

	// 끝내고 귀환 정산에 줄 초(0~CapSeconds)를 돌려준다. 시작하지 않았으면 0
	double End(double NowSeconds, double CapSeconds)
	{
		if (!bActive)
		{
			return 0.0;
		}
		CloseSpan(NowSeconds);
		const double Total = ForegroundSeconds + DeferredOfflineSeconds;
		*this = FRankingVisitAwayClock();
		return FMath::Clamp(Total, 0.0, FMath::Max(0.0, CapSeconds));
	}

private:
	void CloseSpan(double NowSeconds)
	{
		if (!bActive || SpanStartSeconds < 0.0)
		{
			return;
		}
		// 단조 시계가 뒤로 가는 일은 없지만 값이 깨졌으면 그 구간은 0 으로 본다
		if (FMath::IsFinite(NowSeconds) && NowSeconds > SpanStartSeconds)
		{
			ForegroundSeconds += NowSeconds - SpanStartSeconds;
		}
		SpanStartSeconds = -1.0;
	}
};
