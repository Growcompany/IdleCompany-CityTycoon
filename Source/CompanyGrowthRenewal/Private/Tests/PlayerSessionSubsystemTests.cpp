#if WITH_DEV_AUTOMATION_TESTS

#include "Misc/AutomationTest.h"
#include "Manager/PlayerSessionSubsystem.h"
#include "Utils/CloudHttp.h"
#include "Dom/JsonObject.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"
#include "Engine/GameInstance.h"
#include "TimerManager.h"
#include "UObject/StrongObjectPtr.h"

namespace
{
	// 유니티 빌드에서 익명 네임스페이스도 묶음 전체에 보인다 ― 파일 고유 접두를 붙인다
	TSharedPtr<FJsonObject> SessionSubsystemTestParse(const FString& Json)
	{
		TSharedPtr<FJsonObject> Object;
		const TSharedRef<TJsonReader<>> Reader = TJsonReaderFactory<>::Create(Json);
		FJsonSerializer::Deserialize(Reader, Object);
		return Object;
	}

	// 봉투 `{ok, op:{replayed}, result}` 를 FCloudHttp 파서를 거친 모양으로 만든다
	FCloudResponse SessionSubsystemTestOk(const FString& ResultJson, bool bReplayed)
	{
		FCloudResponse Response;
		Response.bOk = true;
		Response.HttpStatus = 200;
		Response.Root = SessionSubsystemTestParse(FString::Printf(TEXT("{\"ok\":true,\"op\":{\"replayed\":%s},\"result\":%s}"),
			bReplayed ? TEXT("true") : TEXT("false"), *ResultJson));
		Response.Result = SessionSubsystemTestParse(ResultJson);
		return Response;
	}

	FCloudResponse SessionSubsystemTestFail(int32 HttpStatus, const TCHAR* Code)
	{
		FCloudResponse Response;
		Response.HttpStatus = HttpStatus;
		Response.Code = Code;
		Response.Message = TEXT("test");
		return Response;
	}

	FPlayerSessionOpenJournal SessionSubsystemTestJournal(const TCHAR* OpId, const TCHAR* Pid, ESessionOpenKind Kind)
	{
		FPlayerSessionOpenJournal Journal;
		Journal.OpId = OpId;
		Journal.Pid = Pid;
		Journal.Kind = Kind;
		return Journal;
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPlayerSessionOrderingTest, "CGR.Session.Subsystem.ApplyOrdering",
	EAutomationTestFlags::ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FPlayerSessionOrderingTest::RunTest(const FString& Parameters)
{
	TStrongObjectPtr<UGameInstance> GameInstance(NewObject<UGameInstance>());
	TStrongObjectPtr<UPlayerSessionSubsystem> Session(NewObject<UPlayerSessionSubsystem>(GameInstance.Get()));

	int32 Broadcasts = 0;
	float BroadcastSeconds = -1.0f;
	bool bJournalPendingAtBroadcast = true;
	double UnsyncedAtBroadcast = -1.0;
	FDateTime IntervalEndAtBroadcast;
	Session->OnOfflineGainsRequested.AddLambda([&](float OfflineSeconds)
	{
		++Broadcasts;
		BroadcastSeconds = OfflineSeconds;
		bJournalPendingAtBroadcast = Session->GetPendingOpenJournal().IsPending();
		UnsyncedAtBroadcast = Session->GetUnsyncedOnlineSeconds();
		IntervalEndAtBroadcast = Session->GetOfflineGainsIntervalEndUtc();
	});

	// ① 이전 실행의 저널 리플레이 ― 방송 시점엔 저널이 이미 지워져 있고, 영수증의 unsyncedUsed 만큼 빠져 있다
	Session->RestorePersistedState(SessionSubsystemTestJournal(TEXT("op-carry"), TEXT("PIDA"), ESessionOpenKind::Start), 1800.0);
	TestTrue(TEXT("복원 저널은 이전 실행 몫"), Session->bJournalCarriedOver);
	TestEqual(TEXT("복원 미동기 초"), Session->GetUnsyncedOnlineSeconds(), 1800.0);
	Session->bOpenRequestInFlight = true;
	Session->HandleOpenResponse(TEXT("op-carry"), FPlatformTime::Seconds(), SessionSubsystemTestOk(
		TEXT("{\"kind\":\"start\",\"accepted\":true,\"offlineSeconds\":7200,\"unsyncedUsed\":600,\"intervalStart\":1762642800,\"intervalEnd\":1762650000,\"capSeconds\":43200}"),
		/*bReplayed=*/true));
	TestEqual(TEXT("리플레이 적용 방송 1회"), Broadcasts, 1);
	TestEqual(TEXT("오프라인 초 전달"), BroadcastSeconds, 7200.0f);
	TestFalse(TEXT("방송보다 먼저 저널을 지운다"), bJournalPendingAtBroadcast);
	TestEqual(TEXT("방송 전에 unsyncedUsed 를 뺀다"), UnsyncedAtBroadcast, 1200.0);
	TestTrue(TEXT("구간 끝 = 서버 intervalEnd"), IntervalEndAtBroadcast == FDateTime::FromUnixTimestamp(1762650000));
	TestFalse(TEXT("요청 진행 플래그 해제"), Session->bOpenRequestInFlight);
	TestTrue(TEXT("이전 실행 리플레이는 이번 실행의 열기 성공이 아니다"), Session->OpenedPid.IsEmpty());

	// ② 이번 실행의 resume ― 성공하면 계정 열기 표식과 tick 잠금 해제, 미동기 초는 0 아래로 내려가지 않는다
	Session->Journal = SessionSubsystemTestJournal(TEXT("op-resume"), TEXT("PIDA"), ESessionOpenKind::Resume);
	Session->bJournalCarriedOver = false;
	Session->bAwaitingResume = true;
	Session->bResumeRequested = false;
	Session->bOpenRequestInFlight = true;
	Session->HandleOpenResponse(TEXT("op-resume"), FPlatformTime::Seconds(), SessionSubsystemTestOk(
		TEXT("{\"kind\":\"resume\",\"accepted\":true,\"offlineSeconds\":300,\"unsyncedUsed\":5000,\"intervalStart\":1762650600,\"intervalEnd\":1762650900,\"capSeconds\":43200}"),
		/*bReplayed=*/false));
	TestEqual(TEXT("resume 방송"), Broadcasts, 2);
	TestEqual(TEXT("resume 오프라인 초"), BroadcastSeconds, 300.0f);
	TestEqual(TEXT("미동기 초는 0 아래로 내려가지 않는다"), Session->GetUnsyncedOnlineSeconds(), 0.0);
	TestEqual(TEXT("열기 성공 계정 기록"), Session->OpenedPid, FString(TEXT("PIDA")));
	TestFalse(TEXT("resume 성공 → tick 잠금 해제"), Session->bAwaitingResume);

	// ③ 진행 중 다시 복귀 요청이 들어왔으면 이어지는 resume 이 성공할 때까지 잠금을 유지한다
	Session->Journal = SessionSubsystemTestJournal(TEXT("op-start2"), TEXT("PIDA"), ESessionOpenKind::Start);
	Session->bAwaitingResume = true;
	Session->bResumeRequested = true;
	Session->bOpenRequestInFlight = true;
	Session->HandleOpenResponse(TEXT("op-start2"), FPlatformTime::Seconds(), SessionSubsystemTestOk(
		TEXT("{\"kind\":\"start\",\"accepted\":true,\"offlineSeconds\":0,\"unsyncedUsed\":0,\"intervalStart\":1762651000,\"intervalEnd\":1762651000,\"capSeconds\":43200}"),
		/*bReplayed=*/false));
	TestTrue(TEXT("대기 중인 resume 이 있으면 잠금 유지"), Session->bAwaitingResume);
	TestEqual(TEXT("0초 열기도 방송한다(정산 리스너가 60초 미만을 거른다)"), Broadcasts, 3);

	// ④ 저널과 다른 opId 의 늦은 응답은 버린다 ― 두 번 적용하지 않는다
	AddExpectedErrorPlain(TEXT("열기 저널 없음 op=op-late"), EAutomationExpectedErrorFlags::Contains, 1);
	Session->HandleOpenResponse(TEXT("op-late"), FPlatformTime::Seconds(), SessionSubsystemTestOk(
		TEXT("{\"kind\":\"start\",\"accepted\":true,\"offlineSeconds\":9999,\"unsyncedUsed\":0,\"intervalStart\":0,\"intervalEnd\":0,\"capSeconds\":43200}"),
		/*bReplayed=*/false));
	TestEqual(TEXT("늦은 응답은 방송하지 않는다"), Broadcasts, 3);

	Session->OnOfflineGainsRequested.Clear();
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPlayerSessionRetryAbandonTest, "CGR.Session.Subsystem.RetryAbandonTick",
	EAutomationTestFlags::ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FPlayerSessionRetryAbandonTest::RunTest(const FString& Parameters)
{
	TStrongObjectPtr<UGameInstance> GameInstance(NewObject<UGameInstance>());
	TStrongObjectPtr<UPlayerSessionSubsystem> Session(NewObject<UPlayerSessionSubsystem>(GameInstance.Get()));
	int32 Broadcasts = 0;
	Session->OnOfflineGainsRequested.AddLambda([&Broadcasts](float) { ++Broadcasts; });

	// 미확정(5xx) ― 저널을 유지하고 같은 opId 로 다시 보낼 준비만 한다
	FPlayerSessionOpenJournal Pending;
	Pending.OpId = TEXT("op-retry");
	Pending.Pid = TEXT("PIDB");
	Pending.Kind = ESessionOpenKind::Start;
	Session->Journal = Pending;
	Session->bOpenRequestInFlight = true;
	// 패턴끼리 겹치면 한 줄이 먼저 등록된 쪽에만 세어진다 ― 줄마다 고유한 문구로 기대한다
	AddExpectedErrorPlain(TEXT("같은 opId 로 재시도"), EAutomationExpectedErrorFlags::Contains, 1);
	AddExpectedErrorPlain(TEXT("열기 미확정"), EAutomationExpectedErrorFlags::Contains, 1);
	Session->HandleOpenResponse(TEXT("op-retry"), FPlatformTime::Seconds(), SessionSubsystemTestFail(503, TEXT("MAINTENANCE")));
	TestTrue(TEXT("미확정이면 저널 유지"), Session->GetPendingOpenJournal().IsPending());
	TestEqual(TEXT("같은 opId 유지"), Session->GetPendingOpenJournal().OpId, FString(TEXT("op-retry")));
	TestEqual(TEXT("재시도 1회차"), Session->OpenRetryAttempt, 1);
	TestTrue(TEXT("재시도 타이머 예약"), GameInstance->GetTimerManager().IsTimerActive(Session->OpenRetryTimer));
	TestEqual(TEXT("미확정은 방송하지 않는다"), Broadcasts, 0);
	GameInstance->GetTimerManager().ClearTimer(Session->OpenRetryTimer);

	// 차단·빌드 게이트(FORBIDDEN) ― 재시도로 풀리지 않는다. 저널을 지우고 이 계정은 이번 실행에서 포기한다
	Session->bOpenRequestInFlight = true;
	AddExpectedErrorPlain(TEXT("열기를 포기한다"), EAutomationExpectedErrorFlags::Contains, 1);
	Session->HandleOpenResponse(TEXT("op-retry"), FPlatformTime::Seconds(), SessionSubsystemTestFail(403, TEXT("FORBIDDEN")));
	TestFalse(TEXT("포기하면 저널 제거"), Session->GetPendingOpenJournal().IsPending());
	TestEqual(TEXT("포기한 계정 기록(이번 실행 tick 금지)"), Session->AbandonedPid, FString(TEXT("PIDB")));
	TestEqual(TEXT("포기도 방송하지 않는다"), Broadcasts, 0);
	TestEqual(TEXT("재시도 카운터 초기화"), Session->OpenRetryAttempt, 0);

	// 수락된 tick 은 보낸 순간의 값만 뺀다 ― 응답을 기다리는 동안 쌓인 몫은 남는다
	Session->UnsyncedOnlineSeconds = 1500.0;
	Session->bTickInFlight = true;
	const FString TickPid = Session->GetCurrentPid();
	Session->HandleTickResponse(TickPid, 1000.0, SessionSubsystemTestOk(
		TEXT("{\"kind\":\"tick\",\"accepted\":true,\"offlineSeconds\":0,\"unsyncedUsed\":0,\"intervalStart\":0,\"intervalEnd\":0,\"capSeconds\":43200}"),
		/*bReplayed=*/false));
	TestFalse(TEXT("tick 진행 플래그 해제"), Session->bTickInFlight);
	TestEqual(TEXT("수락 tick 은 보낸 값만 뺀다"), Session->GetUnsyncedOnlineSeconds(), 500.0);

	// 거절된 tick(열기 전) 은 빼지 않는다
	Session->bTickInFlight = true;
	Session->HandleTickResponse(TickPid, 500.0, SessionSubsystemTestOk(
		TEXT("{\"kind\":\"tick\",\"accepted\":false,\"offlineSeconds\":0,\"unsyncedUsed\":0,\"intervalStart\":0,\"intervalEnd\":0,\"capSeconds\":43200}"),
		/*bReplayed=*/false));
	TestEqual(TEXT("accepted=false tick 은 빼지 않는다"), Session->GetUnsyncedOnlineSeconds(), 500.0);

	Session->OnOfflineGainsRequested.Clear();
	return true;
}

#endif
