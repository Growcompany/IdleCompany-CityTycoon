#if WITH_DEV_AUTOMATION_TESTS

#include "Manager/ContentGuideStep.h"
#include "Manager/GoalBoardSubsystem.h"
#include "Misc/AutomationTest.h"

namespace CGRGrowthRecommendation
{
FName Select(const TArray<FGoalBoardEntry>& Entries);
FName SelectAfterClaim(const TArray<FGoalBoardEntry>& Entries, FName ClaimedGoalID, int32 PreviousClaimCount);
FName SelectForRefresh(const TArray<FGoalBoardEntry>& Entries, FName ActiveGoalID,
	const TArray<FName>& LastAvailableGoalIDs);
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSkylineGoalRouteTest,
	"CGR.GoalBoard.Skyline.VisitRoute", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FSkylineGoalRouteTest::RunTest(const FString& Parameters)
{
	using CGRGoalGuideStep::ResolveSkylineVisitStep;
	TestEqual(TEXT("Office guidance starts by returning to the city"), ResolveSkylineVisitStep(true, false, false), 0);
	TestEqual(TEXT("City guidance opens the menu"), ResolveSkylineVisitStep(false, false, false), 1);
	TestEqual(TEXT("The open menu points to Skyline instead of its close button"), ResolveSkylineVisitStep(false, true, false), 2);
	TestEqual(TEXT("Closing the menu restores its open step"), ResolveSkylineVisitStep(false, false, false), 1);
	TestEqual(TEXT("The actual lobby ends navigation"), ResolveSkylineVisitStep(false, false, true), INDEX_NONE);
	TestEqual(TEXT("An open lobby overrides stale source widgets"), ResolveSkylineVisitStep(true, true, true), INDEX_NONE);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSkylineGoalOptionalTest,
	"CGR.GoalBoard.Skyline.OptionalRecommendation", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FSkylineGoalOptionalTest::RunTest(const FString& Parameters)
{
	FGoalBoardEntry Skyline;
	Skyline.GoalID = TEXT("G39_VisitSkyline");
	Skyline.Row.ConditionType = EMissionConditionType::OpenSkylineLobby;
	Skyline.Row.RecommendationPriority = 160;
	FGoalBoardEntry HQ;
	HQ.GoalID = TEXT("G_HQ6");
	HQ.Row.ConditionType = EMissionConditionType::ReachHQLevel;
	HQ.Row.RecommendationPriority = 150;
	FGoalBoardEntry Repeat;
	Repeat.GoalID = TEXT("G35_MineLoop");
	Repeat.Row.RepeatLimit = 0;
	Repeat.State = EGoalState::ReadyToClaim;
	Repeat.ClaimCount = 2;
	const TArray<FGoalBoardEntry> Milestones{Skyline, HQ};
	const TArray<FName> Known{Skyline.GoalID, HQ.GoalID, Repeat.GoalID};
	const TArray<FName> BeforeUnlock{HQ.GoalID, Repeat.GoalID};
	TestEqual(TEXT("An unvisited Skyline goal does not hide the next HQ goal"),
		CGRGrowthRecommendation::Select(Milestones), HQ.GoalID);
	TestEqual(TEXT("Repeat backlog still reveals HQ before optional Skyline"),
		CGRGrowthRecommendation::SelectAfterClaim({Repeat, Skyline, HQ}, Repeat.GoalID, 1), HQ.GoalID);
	TestEqual(TEXT("Unlocking Skyline preserves the selected HQ goal"),
		CGRGrowthRecommendation::SelectForRefresh(Milestones, HQ.GoalID, BeforeUnlock), HQ.GoalID);
	TestEqual(TEXT("A manually selected Skyline goal remains selected"),
		CGRGrowthRecommendation::SelectForRefresh(Milestones, Skyline.GoalID, Known), Skyline.GoalID);
	Skyline.bRecommendable = false;
	TestEqual(TEXT("Switching away from Skyline leaves HQ available"),
		CGRGrowthRecommendation::Select({Skyline, HQ}), HQ.GoalID);
	Skyline.bRecommendable = true;
	Skyline.State = EGoalState::Completed;
	TestEqual(TEXT("A claimed visit does not return to the recommendation list"),
		CGRGrowthRecommendation::Select({Skyline, HQ}), HQ.GoalID);
	return true;
}

#endif
