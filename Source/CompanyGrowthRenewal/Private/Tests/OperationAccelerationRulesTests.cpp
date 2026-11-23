#include "Misc/AutomationTest.h"
#include "Data/OperationData.h"
#include "Utils/OperationAccelerationRules.h"

#include <limits>

#if WITH_DEV_AUTOMATION_TESTS

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FCGROperationAccelerationRulesTest,
	"CGR.Production.OperationAcceleration.Rules",
	EAutomationTestFlags::ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FCGROperationAccelerationRulesTest::RunTest(const FString& Parameters)
{
	FOperationData Operation;
	Operation.TotalOperationTime = 125.0f;
	Operation.ElapsedTime = 0.0f;
	Operation.HalfLifeFrac = 1.0e20f;
	Operation.Volatility = 0.0f;

	const OperationAccelerationRules::FWindow One = OperationAccelerationRules::Quote(Operation, 60.0, false, 10.0, 0.25);
	TestTrue(TEXT("One ticket is valid"), One.bValid);
	TestEqual(TEXT("One ticket advances 60 seconds"), One.Seconds, 60.0);
	TestEqual(TEXT("One ticket costs one"), One.TicketCost, 1);
	TestEqual(TEXT("One ticket pays integral plus carried fraction"), One.Payout, int64{600});
	TestTrue(TEXT("One ticket preserves fractional carry"), FMath::IsNearlyEqual(One.PendingAfter, 0.25, 1e-7));
	TestFalse(TEXT("Partial acceleration does not finish"), One.bCompletes);

	Operation.ElapsedTime = 66.0f;
	const OperationAccelerationRules::FWindow All = OperationAccelerationRules::Quote(Operation, 60.0, true, 10.0, 0.0);
	TestTrue(TEXT("All remaining is valid"), All.bValid);
	TestEqual(TEXT("59 seconds costs one ticket"), All.TicketCost, 1);
	TestEqual(TEXT("All remaining advances 59 seconds"), All.Seconds, 59.0);
	TestEqual(TEXT("All remaining finishes exactly"), All.NewElapsed, 125.0);
	TestTrue(TEXT("All remaining completes"), All.bCompletes);

	Operation.ElapsedTime = 4.0f;
	const OperationAccelerationRules::FWindow Whole = OperationAccelerationRules::Quote(Operation, 60.0, true, 0.0, 0.0);
	TestTrue(TEXT("121 seconds can be quoted"), Whole.bValid);
	TestEqual(TEXT("121 seconds requires three tickets"), Whole.TicketCost, 3);
	TestEqual(TEXT("Zero rate has zero payout"), Whole.Payout, int64{0});

	Operation.ElapsedTime = 124.75f;
	const OperationAccelerationRules::FWindow Tail = OperationAccelerationRules::Quote(Operation, 60.0, false, 10.0, 0.0);
	TestTrue(TEXT("Fractional last second is valid"), Tail.bValid);
	TestEqual(TEXT("Fractional last second costs one ticket"), Tail.TicketCost, 1);
	TestEqual(TEXT("Fractional last second is clamped"), Tail.Seconds, 0.25);
	TestEqual(TEXT("Fractional last second pays only its interval"), Tail.Payout, int64{2});
	TestTrue(TEXT("Fractional last second completes"), Tail.bCompletes);

	Operation.TotalOperationTime = 120.0f;
	Operation.ElapsedTime = 0.0f;
	Operation.HalfLifeFrac = 0.5f;
	const OperationAccelerationRules::FWindow Decay = OperationAccelerationRules::Quote(Operation, 60.0, false, 100.0, 0.0);
	TestTrue(TEXT("Decaying interval is valid"), Decay.bValid);
	TestTrue(TEXT("Half-life integral is 100 * 30 / ln(2)"), FMath::Abs(Decay.GrossRevenue - 4328.08512266689) < 0.001);

	Operation.TotalOperationTime = 50.0f;
	Operation.HalfLifeFrac = 1.0e20f;
	Operation.Volatility = 0.5f;
	const OperationAccelerationRules::FWindow Osc = OperationAccelerationRules::Quote(Operation, 12.5, false, 100.0, 0.0);
	TestTrue(TEXT("Oscillating interval is valid"), Osc.bValid);
	TestTrue(TEXT("Positive sine half period adds its exact area"), FMath::Abs(Osc.GrossRevenue - 1647.88735772974) < 0.001);

	Operation.Volatility = 0.42f;
	Operation.HalfLifeFrac = 0.4f;
	const OperationAccelerationRules::FWindow First = OperationAccelerationRules::Quote(Operation, 17.0, false, 123.0, 0.37);
	Operation.ElapsedTime = static_cast<float>(First.NewElapsed);
	const OperationAccelerationRules::FWindow Second = OperationAccelerationRules::Quote(Operation, 33.0, false, 123.0, First.PendingAfter);
	Operation.ElapsedTime = 0.0f;
	const OperationAccelerationRules::FWindow Combined = OperationAccelerationRules::Quote(Operation, 50.0, false, 123.0, 0.37);
	TestTrue(TEXT("Split windows are valid"), First.bValid && Second.bValid && Combined.bValid);
	TestTrue(TEXT("Split gross matches whole integral"), FMath::Abs(First.GrossRevenue + Second.GrossRevenue - Combined.GrossRevenue) < 1e-7);
	TestEqual(TEXT("Split integer payouts match whole"), First.Payout + Second.Payout, Combined.Payout);
	TestTrue(TEXT("Split fraction matches whole"), FMath::Abs(Second.PendingAfter - Combined.PendingAfter) < 1e-7);

	Operation.ElapsedTime = 50.0f;
	TestFalse(TEXT("Completed operation cannot be quoted"), OperationAccelerationRules::Quote(Operation, 60.0, true, 1.0, 0.0).bValid);
	Operation.ElapsedTime = 0.0f;
	TestFalse(TEXT("Zero ticket duration is invalid"), OperationAccelerationRules::Quote(Operation, 0.0, false, 1.0, 0.0).bValid);
	TestFalse(TEXT("Negative rate is invalid"), OperationAccelerationRules::Quote(Operation, 60.0, false, -1.0, 0.0).bValid);
	TestFalse(TEXT("NaN rate is invalid"), OperationAccelerationRules::Quote(Operation, 60.0, false, std::numeric_limits<double>::quiet_NaN(), 0.0).bValid);
	TestFalse(TEXT("A full pending unit is invalid"), OperationAccelerationRules::Quote(Operation, 60.0, false, 1.0, 1.0).bValid);
	TestFalse(TEXT("Payout beyond exact double integer range is invalid"), OperationAccelerationRules::Quote(Operation, 60.0, false, 1.0e16, 0.0).bValid);
	Operation.Volatility = 1.01f;
	TestFalse(TEXT("Volatility outside [0,1] is invalid"), OperationAccelerationRules::Quote(Operation, 60.0, false, 1.0, 0.0).bValid);
	Operation.Volatility = 0.0f;
	Operation.TotalOperationTime = 100000.0f;
	TestFalse(TEXT("Ticket count beyond int32 is invalid"), OperationAccelerationRules::Quote(Operation, 1e-8, true, 0.0, 0.0).bValid);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FCGROperationAccelerationConfirmWindowTest,
	"CGR.Production.OperationAcceleration.ConfirmWindow",
	EAutomationTestFlags::ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FCGROperationAccelerationConfirmWindowTest::RunTest(const FString& Parameters)
{
	using namespace OperationAccelerationRules;

	FOperationData Requested;
	Requested.TotalOperationTime = 125.0f;
	Requested.ElapsedTime = 10.0f;
	Requested.HalfLifeFrac = 1.0e20f;
	Requested.Volatility = 0.0f;
	Requested.PendingPayout = 0.25f;
	const FWindow Server = Quote(Requested, 60.0, false, 10.0, 0.25);

	// 응답을 기다리는 동안 운영이 멈춰 있었으면 요청 때 입력으로 서버와 같은 창을 재현한다
	const FConfirmWindow Exact = ConfirmWindow(Requested, 60.0, false, 1, 10.0, 10.0, 0.25, 999.0);
	TestFalse(TEXT("No progress keeps the request basis"), Exact.bRequoted);
	TestEqual(TEXT("Same payout as the server window"), Exact.Window.Payout, Server.Payout);
	TestEqual(TEXT("Same end as the server window"), Exact.Window.NewElapsed, Server.NewElapsed);

	// 재시도 대기 중 오프라인 정산이 20초를 진행·지급했다 ― 그 구간을 창이 다시 지급하지 않게 지금 위치에서 견적한다
	FOperationData Progressed = Requested;
	Progressed.ElapsedTime = 30.0f;
	Progressed.PendingPayout = 0.5f;
	const FConfirmWindow Shifted = ConfirmWindow(Progressed, 60.0, false, 1, 10.0, 10.0, 0.25, 10.0);
	TestTrue(TEXT("Progress requotes"), Shifted.bRequoted);
	TestTrue(TEXT("Requoted window is valid"), Shifted.Window.bValid);
	TestEqual(TEXT("Requoted window starts where the operation is now"), Shifted.Window.NewElapsed, 90.0);
	TestEqual(TEXT("One ticket still buys sixty seconds"), Shifted.Window.Seconds, 60.0);
	const FWindow FromNow = Quote(Progressed, 60.0, false, 10.0, 0.5);
	TestEqual(TEXT("Requoted payout uses the current position and carry"), Shifted.Window.Payout, FromNow.Payout);
	TestTrue(TEXT("The already-paid segment is not paid again"),
		static_cast<double>(Shifted.Window.NewElapsed) - static_cast<double>(Progressed.ElapsedTime) <= Server.Seconds);

	// 남은 시간 전부: 진행한 만큼 장수가 줄 수는 있어도 확정된 장수를 넘지 않는다
	FOperationData AllRequested = Requested;
	AllRequested.ElapsedTime = 4.0f;
	const FWindow AllServer = Quote(AllRequested, 60.0, true, 10.0, 0.0);
	FOperationData AllProgressed = AllRequested;
	AllProgressed.ElapsedTime = 70.0f;
	AllProgressed.PendingPayout = 0.0f;
	const FConfirmWindow AllShifted = ConfirmWindow(AllProgressed, 60.0, true, AllServer.TicketCost, 4.0, 10.0, 0.0, 10.0);
	TestTrue(TEXT("All-remaining requote is valid"), AllShifted.bRequoted && AllShifted.Window.bValid);
	TestTrue(TEXT("All-remaining requote needs no more tickets than paid"), AllShifted.Window.TicketCost <= AllServer.TicketCost);
	TestTrue(TEXT("All-remaining requote still completes"), AllShifted.Window.bCompletes);

	// 단가가 바뀌어 지금 위치의 견적이 확정된 장수보다 비싸면 적용하지 않는다
	const FConfirmWindow Overpriced = ConfirmWindow(AllProgressed, 10.0, true, 1, 4.0, 10.0, 0.0, 10.0);
	TestFalse(TEXT("A requote that costs more tickets than paid is invalid"), Overpriced.Window.bValid);
	return true;
}

#endif
