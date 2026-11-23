#include "Misc/AutomationTest.h"
#include "Utils/LaunchDiscardConfirmation.h"

#if WITH_DEV_AUTOMATION_TESTS

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCGRLaunchDiscardCancelTest,
	"CGR.Launch.DiscardConfirmation.CancelKeepsResult",
	EAutomationTestFlags::ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FCGRLaunchDiscardCancelTest::RunTest(const FString& Parameters)
{
	FLaunchDiscardConfirmation Confirmation;
	const uint32 FirstRequest = Confirmation.BeginRequest();
	TestFalse(TEXT("취소하면 폐기하지 않는다"), Confirmation.Resolve(FirstRequest, false));
	TestFalse(TEXT("취소한 요청은 뒤늦게 확인해도 폐기하지 않는다"), Confirmation.Resolve(FirstRequest, true));
	const uint32 SecondRequest = Confirmation.BeginRequest();
	TestTrue(TEXT("다시 연 확인 창에서는 폐기할 수 있다"), Confirmation.Resolve(SecondRequest, true));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCGRLaunchDiscardOnceTest,
	"CGR.Launch.DiscardConfirmation.ConfirmOnce",
	EAutomationTestFlags::ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FCGRLaunchDiscardOnceTest::RunTest(const FString& Parameters)
{
	FLaunchDiscardConfirmation Confirmation;
	TestFalse(TEXT("확인 창을 열기 전에는 폐기하지 않는다"), Confirmation.Resolve(0, true));
	const uint32 Request = Confirmation.BeginRequest();
	TestTrue(TEXT("확인한 요청은 한 번 폐기한다"), Confirmation.Resolve(Request, true));
	TestFalse(TEXT("같은 요청의 중복 확인은 폐기하지 않는다"), Confirmation.Resolve(Request, true));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCGRLaunchDiscardStaleTest,
	"CGR.Launch.DiscardConfirmation.StaleRequestIgnored",
	EAutomationTestFlags::ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FCGRLaunchDiscardStaleTest::RunTest(const FString& Parameters)
{
	FLaunchDiscardConfirmation Confirmation;
	const uint32 OldRequest = Confirmation.BeginRequest();
	Confirmation.Reset();
	TestFalse(TEXT("닫힌 결과의 응답은 폐기하지 않는다"), Confirmation.Resolve(OldRequest, true));
	const uint32 CurrentRequest = Confirmation.BeginRequest();
	TestFalse(TEXT("이전 결과 확인이 새 결과를 폐기하지 않는다"), Confirmation.Resolve(OldRequest, true));
	TestFalse(TEXT("이전 결과 취소가 새 요청을 지우지 않는다"), Confirmation.Resolve(OldRequest, false));
	TestTrue(TEXT("새 결과는 자기 확인으로만 폐기한다"), Confirmation.Resolve(CurrentRequest, true));
	const uint32 ReplacedRequest = Confirmation.BeginRequest();
	const uint32 ReplacementRequest = Confirmation.BeginRequest();
	TestFalse(TEXT("교체된 확인 창은 폐기하지 않는다"), Confirmation.Resolve(ReplacedRequest, true));
	TestTrue(TEXT("교체 후 최신 확인 창만 폐기한다"), Confirmation.Resolve(ReplacementRequest, true));
	return true;
}

#endif
