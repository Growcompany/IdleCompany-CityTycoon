#if WITH_DEV_AUTOMATION_TESTS

#include "Misc/AutomationTest.h"
#include "Engine/GameInstance.h"
#include "Manager/CloudEconomySubsystem.h"
#include "Manager/RankingManagerSubsystem.h"

// 방문은 세이브를 멈추고 귀환 때 디스크를 다시 읽는다 ― 응답을 기다리는 경제 요청이 있는 동안에는 방문을 미룬다.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRankingVisitEconomyGateTest, "CGR.Ranking.VisitEconomyGate",
	EAutomationTestFlags::ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FRankingVisitEconomyGateTest::RunTest(const FString& Parameters)
{
	UGameInstance* TestInstance = NewObject<UGameInstance>();
	UCloudEconomySubsystem* Cloud = NewObject<UCloudEconomySubsystem>(TestInstance);

	TestFalse(TEXT("No economy subsystem never blocks a visit"),
		URankingManagerSubsystem::ShouldDeferVisitForEconomy(nullptr));
	TestFalse(TEXT("An idle economy lets the visit start"), Cloud->HasEconomyRequestInFlight());
	TestFalse(TEXT("An idle economy does not defer the visit"),
		URankingManagerSubsystem::ShouldDeferVisitForEconomy(Cloud));

	const FName ExpandKey(TEXT("test.visitgate.expand"));
	const FName InstantKey(TEXT("test.visitgate.instant"));
	if (!TestTrue(TEXT("A waiting spend holds its pending key"), Cloud->BeginPendingAction(ExpandKey))) return false;
	TestTrue(TEXT("A waiting spend counts as in flight"), Cloud->HasEconomyRequestInFlight());
	TestTrue(TEXT("A waiting spend defers the visit"), URankingManagerSubsystem::ShouldDeferVisitForEconomy(Cloud));

	if (!TestTrue(TEXT("A second request holds its own key"), Cloud->BeginPendingAction(InstantKey))) return false;
	Cloud->EndPendingAction(ExpandKey);
	TestTrue(TEXT("The visit stays deferred until every request answers"),
		URankingManagerSubsystem::ShouldDeferVisitForEconomy(Cloud));
	Cloud->EndPendingAction(InstantKey);
	TestFalse(TEXT("The visit opens again once all responses arrived"),
		URankingManagerSubsystem::ShouldDeferVisitForEconomy(Cloud));
	return true;
}

#endif
