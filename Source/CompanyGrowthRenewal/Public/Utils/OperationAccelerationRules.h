#pragma once

#include "CoreMinimal.h"

struct FOperationData;

namespace OperationAccelerationRules
{
	struct FWindow
	{
		bool bValid = false;
		double Seconds = 0.0;
		int32 TicketCost = 0;
		double GrossRevenue = 0.0;
		double PendingAfter = 0.0;
		int64 Payout = 0;
		double NewElapsed = 0.0;
		bool bCompletes = false;
	};

	// Read-only quote for the operation revenue curve over the requested future interval.
	COMPANYGROWTHRENEWAL_API FWindow Quote(
		const FOperationData& Operation,
		double SecondsPerTicket,
		bool bAllRemaining,
		double UndecayedRate,
		double PendingPayout);

	struct FConfirmWindow
	{
		FWindow Window;
		// 요청 뒤 운영이 진행해 지금 위치에서 다시 견적했다 ― 서버 지급액(요청 때 위치 기준)과 비교하지 않는다
		bool bRequoted = false;
	};

	/**
	 * 서버가 확정한 가속을 적용할 창. 요청 뒤 운영이 진행하지 않았으면 요청 때 입력(경과·속도·잔여 지급)으로 서버와 같은 창을 재현하고,
	 * 진행했으면(재시도 대기 중 오프라인 정산 등) 지금 위치·지금 입력으로 다시 견적한다 ― 요청 때 위치로 재현하면
	 * 그 사이 이미 지급한 구간을 창이 한 번 더 지급한다. 다시 견적한 창의 장수가 확정된 장수보다 많으면 무효다.
	 */
	COMPANYGROWTHRENEWAL_API FConfirmWindow ConfirmWindow(
		const FOperationData& Current,
		double SecondsPerTicket,
		bool bAllRemaining,
		int32 PaidTickets,
		double RequestElapsedSeconds,
		double RequestUndecayedRate,
		double RequestPendingPayout,
		double CurrentUndecayedRate);
}
