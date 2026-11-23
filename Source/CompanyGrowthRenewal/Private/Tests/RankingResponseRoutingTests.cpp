#include "Misc/AutomationTest.h"
#include "Manager/RankingManagerSubsystem.h"
#include "Utils/CloudHttp.h"
#include "Dom/JsonObject.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"
#include "Engine/GameInstance.h"
#include "UObject/StrongObjectPtr.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace
{
	// 유니티 빌드에서 익명 네임스페이스도 묶음 전체에 보인다 ― 파일 고유 접두를 붙인다
	FCloudResponse RankingRoutingTestResponse(int32 HttpStatus, const FString& ResultJson, const TCHAR* Code = TEXT(""))
	{
		FCloudResponse Response;
		Response.HttpStatus = HttpStatus;
		Response.bOk = HttpStatus >= 200 && HttpStatus < 300;
		Response.Code = Code;
		if (!ResultJson.IsEmpty())
		{
			TSharedPtr<FJsonObject> Object;
			const TSharedRef<TJsonReader<>> Reader = TJsonReaderFactory<>::Create(ResultJson);
			FJsonSerializer::Deserialize(Reader, Object);
			Response.Result = Object;
		}
		return Response;
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRankingResponseRoutingTest,
	"CGR.Ranking.ResponseRouting.ReversedTabs",
	EAutomationTestFlags::ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FRankingResponseRoutingTest::RunTest(const FString& Parameters)
{
	TStrongObjectPtr<UGameInstance> GameInstance(NewObject<UGameInstance>());
	TStrongObjectPtr<URankingManagerSubsystem> Manager(NewObject<URankingManagerSubsystem>(GameInstance.Get()));
	TArray<int32> DeliveredTabs;
	Manager->OnLeaderboardLoaded.AddLambda([&DeliveredTabs](int32 TabIndex, const TArray<FRankingEntry>& Entries)
	{
		DeliveredTabs.Add(TabIndex);
	});
	int32 ErrorBroadcasts = 0;
	Manager->OnRankingError.AddLambda([&ErrorBroadcasts](const FString&) { ++ErrorBroadcasts; });

	const FString WeeklyJson = TEXT("{\"board\":\"weeklyRevenue\",\"boardKey\":\"weeklyRevenue_2026-11-09\",\"weekKey\":\"2026-11-09\",")
		TEXT("\"builtAt\":1762650000,\"final\":false,\"entries\":[{\"pid\":\"SAMEPLAYER01\",\"rank\":1,\"score\":\"700\",\"dn\":\"Company\",\"hq\":8,\"pi\":3}]}");
	const FString MarketJson = TEXT("{\"board\":\"marketCap\",\"boardKey\":\"marketCap\",\"builtAt\":1762649100,\"final\":false,")
		TEXT("\"entries\":[{\"pid\":\"SAMEPLAYER01\",\"rank\":2,\"score\":\"9000000000\",\"dn\":\"Company\",\"hq\":8,\"pi\":3}]}");
	const double StartSeconds = FPlatformTime::Seconds();

	// 두 탭 요청 후 마지막 요청과 반대 순서로 도착하는 응답 ― 늦은 시총 응답이 주간 탭을 덮으면 안 된다
	Manager->LastRequestedTabIndex = 1;
	Manager->bTopInFlight[0] = true;
	Manager->bTopInFlight[1] = true;
	Manager->HandleTopResponse(1, RankingRoutingTestResponse(200, WeeklyJson), StartSeconds);
	Manager->HandleTopResponse(0, RankingRoutingTestResponse(200, MarketJson), StartSeconds);
	TestEqual(TEXT("Both responses delivered"), DeliveredTabs.Num(), 2);
	if (DeliveredTabs.Num() == 2)
	{
		TestEqual(TEXT("Weekly response goes to weekly tab"), DeliveredTabs[0], 1);
		TestEqual(TEXT("Late market response goes to market tab"), DeliveredTabs[1], 0);
	}
	TestFalse(TEXT("Market request no longer in flight"), Manager->bTopInFlight[0]);
	TestFalse(TEXT("Weekly request no longer in flight"), Manager->bTopInFlight[1]);
	if (!TestEqual(TEXT("Market cache has one row"), Manager->CachedLeaderboards[0].Num(), 1) ||
		!TestEqual(TEXT("Weekly cache has one row"), Manager->CachedLeaderboards[1].Num(), 1))
	{
		return false;
	}
	TestEqual(TEXT("Last requested cache remains weekly"), Manager->GetCachedLeaderboard()[0].TotalRevenue, int64(700));
	TestEqual(TEXT("Market cache keeps int64 score"), Manager->CachedLeaderboards[0][0].TotalRevenue, int64(9000000000LL));
	TestEqual(TEXT("Weekly row carries profile fields from the board"), Manager->CachedLeaderboards[1][0].HQLevel, 8);
	TestEqual(TEXT("Weekly row profile image"), Manager->CachedLeaderboards[1][0].ProfileImageID, 3);
	TestEqual(TEXT("Per-tab rank preserved (market)"), Manager->CachedLeaderboards[0][0].Rank, 2);
	TestEqual(TEXT("Per-tab rank preserved (weekly)"), Manager->CachedLeaderboards[1][0].Rank, 1);
	TestEqual(TEXT("Market builtAt cached per tab"), Manager->GetLeaderboardBuiltAt(0), int64(1762649100));
	TestEqual(TEXT("Weekly builtAt cached per tab"), Manager->GetLeaderboardBuiltAt(1), int64(1762650000));
	TestEqual(TEXT("Out-of-range tab builtAt is 0"), Manager->GetLeaderboardBuiltAt(2), int64(0));

	// 응답 board 가 요청 탭과 달라도 응답 board 로만 반영한다
	DeliveredTabs.Reset();
	const FString EmptyMarketJson = TEXT("{\"board\":\"marketCap\",\"boardKey\":\"marketCap\",\"builtAt\":0,\"entries\":[]}");
	AddExpectedErrorPlain(TEXT("ranking.top 응답 board=marketCap"), EAutomationExpectedErrorFlags::Contains, 1);
	Manager->HandleTopResponse(1, RankingRoutingTestResponse(200, EmptyMarketJson), StartSeconds);
	TestEqual(TEXT("Mismatched response delivered once"), DeliveredTabs.Num(), 1);
	if (DeliveredTabs.Num() == 1)
	{
		TestEqual(TEXT("Mismatched response follows response board"), DeliveredTabs[0], 0);
	}
	TestEqual(TEXT("Market cache replaced by empty board"), Manager->CachedLeaderboards[0].Num(), 0);
	TestEqual(TEXT("Weekly cache untouched"), Manager->CachedLeaderboards[1].Num(), 1);
	TestEqual(TEXT("Empty board builtAt 0 hides the age label"), Manager->GetLeaderboardBuiltAt(0), int64(0));

	// 실패 응답은 캐시를 지우지 않고 오류만 알린다
	DeliveredTabs.Reset();
	AddExpectedErrorPlain(TEXT("ranking.top fail board=weeklyRevenue"), EAutomationExpectedErrorFlags::Contains, 1);
	Manager->HandleTopResponse(1, RankingRoutingTestResponse(503, FString(), TEXT("MAINTENANCE")), StartSeconds);
	TestTrue(TEXT("Failed response broadcasts no list"), DeliveredTabs.IsEmpty());
	TestEqual(TEXT("Failed response broadcasts one error"), ErrorBroadcasts, 1);
	TestEqual(TEXT("Failed response keeps weekly cache"), Manager->CachedLeaderboards[1].Num(), 1);

	// 내 순위 응답도 요청 탭이 아니라 응답 board 로 탭을 정한다
	TArray<TTuple<int32, bool, int32, int64>> OwnRanks;
	Manager->OnOwnRankLoaded.AddLambda([&OwnRanks](int32 TabIndex, bool bRanked, int32 Rank, int64 Score)
	{
		OwnRanks.Emplace(TabIndex, bRanked, Rank, Score);
	});
	Manager->HandleAroundResponse(0, RankingRoutingTestResponse(200,
		TEXT("{\"board\":\"weeklyRevenue\",\"boardKey\":\"weeklyRevenue_2026-11-09\",\"me\":{\"rank\":120,\"score\":\"4500\"},\"above\":[],\"below\":[]}")), StartSeconds);
	Manager->HandleAroundResponse(0, RankingRoutingTestResponse(200,
		TEXT("{\"board\":\"marketCap\",\"boardKey\":\"marketCap\",\"me\":null,\"above\":[],\"below\":[]}")), StartSeconds);
	TestEqual(TEXT("Both own rank responses delivered"), OwnRanks.Num(), 2);
	if (OwnRanks.Num() == 2)
	{
		TestEqual(TEXT("Weekly own rank tab"), OwnRanks[0].Get<0>(), 1);
		TestTrue(TEXT("Weekly own rank ranked"), OwnRanks[0].Get<1>());
		TestEqual(TEXT("Weekly own rank value"), OwnRanks[0].Get<2>(), 120);
		TestEqual(TEXT("Weekly own score"), OwnRanks[0].Get<3>(), int64(4500));
		TestEqual(TEXT("Market own rank tab"), OwnRanks[1].Get<0>(), 0);
		TestFalse(TEXT("me:null is unranked"), OwnRanks[1].Get<1>());
	}

	// 방문 의도 ― 미리보기 응답은 취소된 방문을 되살리지 않는다
	Manager->PendingVisitPid = TEXT("SAMEPLAYER01");
	Manager->PendingVisitDisplayName = TEXT("Company");
	Manager->CancelPendingVisit();
	TestTrue(TEXT("Closing panel clears pending visit ID"), Manager->PendingVisitPid.IsEmpty());
	TestTrue(TEXT("Closing panel clears pending visit name"), Manager->PendingVisitDisplayName.IsEmpty());
	int32 PreviewResponses = 0;
	Manager->OnCitySnapshotLoaded.AddLambda([&PreviewResponses](const FString&, const FCitySnapshot&) { ++PreviewResponses; });
	const FString CityJson = TEXT("{\"pid\":\"SAMEPLAYER01\",\"updatedAt\":1762650000,\"snapshot\":{\"version\":1,\"hQLevel\":8,\"buildings\":[]}}");
	Manager->HandleCitySnapshotResponse(TEXT("SAMEPLAYER01"), RankingRoutingTestResponse(200, CityJson));
	TestEqual(TEXT("Canceled visit still delivers preview snapshot"), PreviewResponses, 1);
	TestTrue(TEXT("Late preview cannot recreate visit intent"), Manager->PendingVisitPid.IsEmpty());

	// 404 ― 시상대 미리보기는 조용히(패널 타임아웃 안내), 기다리던 방문은 즉시 끝난다.
	// 방문 실패는 랭킹 오류로 방송하지 않는다 ― 패널이 진행 중인 목록·미리보기까지 실패로 그린다
	ErrorBroadcasts = 0;
	int32 VisitEndedBroadcasts = 0;
	Manager->OnVisitPendingEnded.AddLambda([&VisitEndedBroadcasts]() { ++VisitEndedBroadcasts; });
	AddExpectedErrorPlain(TEXT("city.get fail pid=OTHERPLA"), EAutomationExpectedErrorFlags::Contains, 2);
	Manager->HandleCitySnapshotResponse(TEXT("OTHERPLAYER2"), RankingRoutingTestResponse(404, FString(), TEXT("NOT_FOUND")));
	TestEqual(TEXT("Preview 404 does not fail the whole panel"), ErrorBroadcasts, 0);
	TestEqual(TEXT("Preview 404 ends no visit"), VisitEndedBroadcasts, 0);
	Manager->PendingVisitPid = TEXT("OTHERPLAYER2");
	Manager->PendingVisitDisplayName = TEXT("Other");
	TestTrue(TEXT("Visit is pending"), Manager->IsVisitPending());
	Manager->HandleCitySnapshotResponse(TEXT("OTHERPLAYER2"), RankingRoutingTestResponse(404, FString(), TEXT("NOT_FOUND")));
	TestEqual(TEXT("Visit 404 is not a ranking error"), ErrorBroadcasts, 0);
	TestEqual(TEXT("Visit 404 ends the pending visit once"), VisitEndedBroadcasts, 1);
	TestTrue(TEXT("Visit 404 clears visit intent"), Manager->PendingVisitPid.IsEmpty());
	TestEqual(TEXT("404 delivers no snapshot"), PreviewResponses, 1);

	Manager->PendingVisitPid = TEXT("SAMEPLAYER01");
	Manager->PendingVisitDisplayName = TEXT("Company");
	AddExpectedError(TEXT("City visit timed out"), EAutomationExpectedErrorFlags::Contains, 1);
	Manager->HandleVisitTimeout();
	TestTrue(TEXT("Timeout clears visit intent"), Manager->PendingVisitPid.IsEmpty());
	TestEqual(TEXT("Timeout is not a ranking error"), ErrorBroadcasts, 0);
	TestEqual(TEXT("Timeout ends the pending visit"), VisitEndedBroadcasts, 2);

	// 패널이 닫히며 직접 취소한 방문은 끝 방송을 내지 않는다(받을 패널이 없다)
	Manager->PendingVisitPid = TEXT("SAMEPLAYER01");
	Manager->CancelPendingVisit();
	TestEqual(TEXT("Panel cancel ends no visit broadcast"), VisitEndedBroadcasts, 2);

	Manager->OnVisitPendingEnded.Clear();
	Manager->OnCitySnapshotLoaded.Clear();
	Manager->OnLeaderboardLoaded.Clear();
	Manager->OnOwnRankLoaded.Clear();
	Manager->OnRankingError.Clear();
	return true;
}

#endif
