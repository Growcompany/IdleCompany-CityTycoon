#if WITH_DEV_AUTOMATION_TESTS

#include "Misc/AutomationTest.h"
#include "Data/CloudCommerceRules.h"
#include "Data/PlayerSessionRules.h"
#include "Dom/JsonObject.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"
#include "Utils/CloudHttp.h"

#include <limits>

namespace
{
	// 유니티 빌드에서 익명 네임스페이스도 묶음 전체에 보인다 ― 파일 고유 접두를 붙인다
	TSharedPtr<FJsonObject> SessionRulesTestParse(const FString& Json)
	{
		TSharedPtr<FJsonObject> Object;
		const TSharedRef<TJsonReader<>> Reader = TJsonReaderFactory<>::Create(Json);
		FJsonSerializer::Deserialize(Reader, Object);
		return Object;
	}

	FCloudOpResult SessionRulesTestResult(bool bOk, int32 HttpStatus, FName Code = NAME_None)
	{
		FCloudOpResult Result;
		Result.bOk = bOk;
		Result.HttpStatus = HttpStatus;
		Result.Code = Code;
		return Result;
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPlayerSessionRulesTest, "CGR.Session.Rules",
	EAutomationTestFlags::ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FPlayerSessionRulesTest::RunTest(const FString& Parameters)
{
	TestEqual(TEXT("프레임당 상한 5초"), FPlayerSessionRules::MaxUnsyncedStepSeconds, 5.0);
	TestEqual(TEXT("tick 주기 600초"), FPlayerSessionRules::TickIntervalSeconds, 600.0f);

	// ===== 요청 바디 =====
	{
		const FString Body = FPlayerSessionRules::BuildOpenBody(ESessionOpenKind::Start, TEXT("op-start-1"), 1234.7);
		TestFalse(TEXT("열기 바디는 압축 JSON"), Body.Contains(TEXT("\n")) || Body.Contains(TEXT(" ")));
		const TSharedPtr<FJsonObject> Json = SessionRulesTestParse(Body);
		if (TestTrue(TEXT("열기 바디 파싱"), Json.IsValid()))
		{
			TestEqual(TEXT("열기 바디 키 3개"), Json->Values.Num(), 3);
			FString Kind;
			FString OpId;
			double Unsynced = -1.0;
			TestTrue(TEXT("kind=start"), Json->TryGetStringField(TEXT("kind"), Kind) && Kind == TEXT("start"));
			TestTrue(TEXT("opId"), Json->TryGetStringField(TEXT("opId"), OpId) && OpId == TEXT("op-start-1"));
			TestTrue(TEXT("unsyncedOnlineSeconds 는 숫자"), Json->HasTypedField<EJson::Number>(TEXT("unsyncedOnlineSeconds")));
			Json->TryGetNumberField(TEXT("unsyncedOnlineSeconds"), Unsynced);
			TestEqual(TEXT("정수 초로 내려 보낸다"), Unsynced, 1234.0);
		}

		const TSharedPtr<FJsonObject> Resume = SessionRulesTestParse(
			FPlayerSessionRules::BuildOpenBody(ESessionOpenKind::Resume, TEXT("op-resume"), -50.0));
		FString Kind;
		double Unsynced = -1.0;
		TestTrue(TEXT("kind=resume"), Resume.IsValid() && Resume->TryGetStringField(TEXT("kind"), Kind) && Kind == TEXT("resume"));
		TestTrue(TEXT("음수 미동기 초는 0(서버는 400)"), Resume.IsValid() && Resume->TryGetNumberField(TEXT("unsyncedOnlineSeconds"), Unsynced) && Unsynced == 0.0);

		const TSharedPtr<FJsonObject> NotFinite = SessionRulesTestParse(
			FPlayerSessionRules::BuildOpenBody(ESessionOpenKind::Start, TEXT("op-nan"), std::numeric_limits<double>::quiet_NaN()));
		TestTrue(TEXT("비유한 미동기 초는 0"), NotFinite.IsValid() && NotFinite->TryGetNumberField(TEXT("unsyncedOnlineSeconds"), Unsynced) && Unsynced == 0.0);

		TestEqual(TEXT("tick 바디"), FPlayerSessionRules::BuildTickBody(), FString(TEXT("{\"kind\":\"tick\"}")));
		TestEqual(TEXT("열기 종류 문자열 start"), FString(FPlayerSessionRules::LexOpenKind(ESessionOpenKind::Start)), FString(TEXT("start")));
		TestEqual(TEXT("열기 종류 문자열 resume"), FString(FPlayerSessionRules::LexOpenKind(ESessionOpenKind::Resume)), FString(TEXT("resume")));
	}

	// ===== 응답 파싱 =====
	{
		FSessionHeartbeatResult Open;
		FString Error;
		TestTrue(TEXT("열기 결과 파싱"), FPlayerSessionRules::ParseHeartbeatResult(SessionRulesTestParse(TEXT(
			"{\"kind\":\"start\",\"accepted\":true,\"offlineSeconds\":5400,\"unsyncedUsed\":1800,"
			"\"intervalStart\":1762644600,\"intervalEnd\":1762650000,\"capSeconds\":43200,\"extra\":1}")), Open, Error));
		TestEqual(TEXT("kind"), Open.Kind, FString(TEXT("start")));
		TestTrue(TEXT("accepted"), Open.bAccepted);
		TestEqual(TEXT("offlineSeconds"), Open.OfflineSeconds, 5400.0);
		TestEqual(TEXT("unsyncedUsed"), Open.UnsyncedUsed, 1800.0);
		TestEqual(TEXT("intervalStart"), Open.IntervalStart, (int64)1762644600);
		TestEqual(TEXT("intervalEnd"), Open.IntervalEnd, (int64)1762650000);
		TestEqual(TEXT("capSeconds"), Open.CapSeconds, (int64)43200);

		FSessionHeartbeatResult Tick;
		TestTrue(TEXT("tick 결과 파싱(필드 일부만)"), FPlayerSessionRules::ParseHeartbeatResult(SessionRulesTestParse(
			TEXT("{\"kind\":\"tick\",\"accepted\":false}")), Tick, Error));
		TestFalse(TEXT("열기 전 tick = accepted:false"), Tick.bAccepted);
		TestEqual(TEXT("빠진 offlineSeconds 는 0"), Tick.OfflineSeconds, 0.0);
		TestEqual(TEXT("빠진 unsyncedUsed 는 0"), Tick.UnsyncedUsed, 0.0);

		FSessionHeartbeatResult Negative;
		TestTrue(TEXT("음수 초 결과 파싱"), FPlayerSessionRules::ParseHeartbeatResult(SessionRulesTestParse(
			TEXT("{\"kind\":\"resume\",\"accepted\":true,\"offlineSeconds\":-3,\"unsyncedUsed\":-1}")), Negative, Error));
		TestEqual(TEXT("음수 offlineSeconds 는 0"), Negative.OfflineSeconds, 0.0);
		TestEqual(TEXT("음수 unsyncedUsed 는 0"), Negative.UnsyncedUsed, 0.0);

		FSessionHeartbeatResult Kept = Open;
		TestFalse(TEXT("kind 없음 거절"), FPlayerSessionRules::ParseHeartbeatResult(SessionRulesTestParse(
			TEXT("{\"accepted\":true}")), Kept, Error));
		TestFalse(TEXT("모르는 kind 거절"), FPlayerSessionRules::ParseHeartbeatResult(SessionRulesTestParse(
			TEXT("{\"kind\":\"open\",\"accepted\":true}")), Kept, Error));
		TestFalse(TEXT("accepted 없음 거절"), FPlayerSessionRules::ParseHeartbeatResult(SessionRulesTestParse(
			TEXT("{\"kind\":\"start\",\"offlineSeconds\":10}")), Kept, Error));
		TestFalse(TEXT("result 없음 거절"), FPlayerSessionRules::ParseHeartbeatResult(nullptr, Kept, Error));
		TestEqual(TEXT("실패해도 Out 유지"), Kept.OfflineSeconds, 5400.0);
	}

	// ===== 미동기 온라인 초 =====
	{
		TestEqual(TEXT("한 프레임 누적"), FPlayerSessionRules::AccumulateUnsynced(0.0, 0.016), 0.016);
		TestEqual(TEXT("긴 프레임은 5초로 자른다(서스펜드·디버거 정지)"), FPlayerSessionRules::AccumulateUnsynced(10.0, 7200.0), 15.0);
		TestEqual(TEXT("정확히 5초"), FPlayerSessionRules::AccumulateUnsynced(1.0, 5.0), 6.0);
		TestEqual(TEXT("음수 delta 무시"), FPlayerSessionRules::AccumulateUnsynced(10.0, -3.0), 10.0);
		TestEqual(TEXT("비유한 delta 무시"), FPlayerSessionRules::AccumulateUnsynced(10.0, std::numeric_limits<double>::infinity()), 10.0);
		TestEqual(TEXT("깨진 현재값은 0 에서 시작"), FPlayerSessionRules::AccumulateUnsynced(std::numeric_limits<double>::quiet_NaN(), 1.0), 1.0);

		// 열기: 서버가 쓴 unsyncedUsed 만큼만 뺀다
		TestEqual(TEXT("열기 unsyncedUsed 차감"), FPlayerSessionRules::SubtractUnsynced(2000.0, 1800.0), 200.0);
		TestEqual(TEXT("0 아래로 안 내려간다"), FPlayerSessionRules::SubtractUnsynced(10.0, 30.0), 0.0);
		TestEqual(TEXT("음수 사용값은 빼지 않는다"), FPlayerSessionRules::SubtractUnsynced(10.0, -5.0), 10.0);

		// tick: 보낸 순간 50 → 응답 도착까지 60 으로 쌓임 → 보낸 값만 빼고 10 은 남긴다
		double Unsynced = 50.0;
		const double SentAtTick = Unsynced;
		Unsynced = FPlayerSessionRules::AccumulateUnsynced(Unsynced, 5.0);
		Unsynced = FPlayerSessionRules::AccumulateUnsynced(Unsynced, 5.0);
		Unsynced = FPlayerSessionRules::SubtractUnsynced(Unsynced, SentAtTick);
		TestEqual(TEXT("tick 은 보낸 값만큼 빼고 그 뒤 몫은 남긴다"), Unsynced, 10.0);

		// 저널 리플레이도 영수증의 unsyncedUsed 만큼 저장값에서 뺀다 ― 안 빼면 다음 열기가 같은 시간을 두 번 뺀다
		double Saved = 2400.0;
		FSessionHeartbeatResult Replay;
		FString Error;
		FPlayerSessionRules::ParseHeartbeatResult(SessionRulesTestParse(
			TEXT("{\"kind\":\"start\",\"accepted\":true,\"offlineSeconds\":3600,\"unsyncedUsed\":900}")), Replay, Error);
		Saved = FPlayerSessionRules::SubtractUnsynced(Saved, Replay.UnsyncedUsed);
		TestEqual(TEXT("리플레이도 unsyncedUsed 만큼 뺀다"), Saved, 1500.0);
	}

	// ===== tick 상태 기계 =====
	{
		FSessionTickGate Gate;
		TestFalse(TEXT("인증 전 = 안 보냄"), FPlayerSessionRules::CanSendTick(Gate));

		Gate.CurrentPid = TEXT("PIDA");
		TestFalse(TEXT("이 pid 로 열기 성공 전 = 안 보냄"), FPlayerSessionRules::CanSendTick(Gate));

		Gate.OpenedPid = TEXT("PIDA");
		TestTrue(TEXT("열기 성공 후 = 보냄"), FPlayerSessionRules::CanSendTick(Gate));

		Gate.bOpenInFlight = true;
		TestFalse(TEXT("열기 진행·재시도 중 = 안 보냄"), FPlayerSessionRules::CanSendTick(Gate));
		Gate.bOpenInFlight = false;

		Gate.bAwaitingResume = true;
		TestFalse(TEXT("복귀 후 resume 성공 전 = 안 보냄"), FPlayerSessionRules::CanSendTick(Gate));
		Gate.bAwaitingResume = false;

		Gate.CurrentPid = TEXT("PIDB");
		TestFalse(TEXT("계정 전환 직후 = 안 보냄"), FPlayerSessionRules::CanSendTick(Gate));
		Gate.CurrentPid = TEXT("pida");
		TestFalse(TEXT("pid 비교는 대소문자 구분"), FPlayerSessionRules::CanSendTick(Gate));
	}

	// ===== 저널 =====
	{
		FPlayerSessionOpenJournal Journal;
		TestFalse(TEXT("빈 저널은 대기 아님"), Journal.IsPending());
		TestFalse(TEXT("빈 저널은 리플레이 안 함"), FPlayerSessionRules::ShouldReplayJournal(Journal, TEXT("PIDA")));

		Journal.OpId = TEXT("op-journal");
		Journal.Pid = TEXT("PIDA");
		Journal.Kind = ESessionOpenKind::Resume;
		TestTrue(TEXT("저널 대기"), Journal.IsPending());
		TestTrue(TEXT("같은 pid = 리플레이"), FPlayerSessionRules::ShouldReplayJournal(Journal, TEXT("PIDA")));
		TestFalse(TEXT("다른 pid = 무시"), FPlayerSessionRules::ShouldReplayJournal(Journal, TEXT("PIDB")));
		TestFalse(TEXT("인증 전 = 무시"), FPlayerSessionRules::ShouldReplayJournal(Journal, FString()));
	}

	// ===== 재시도 분류 =====
	{
		TestTrue(TEXT("성공 = 적용"), FPlayerSessionRules::ClassifyOpenOutcome(SessionRulesTestResult(true, 200)) == ESessionOpenStep::Applied);
		FCloudOpResult Replayed = SessionRulesTestResult(true, 200);
		Replayed.bReplayed = true;
		TestTrue(TEXT("리플레이도 적용"), FPlayerSessionRules::ClassifyOpenOutcome(Replayed) == ESessionOpenStep::Applied);
		for (const int32 Status : {0, 401, 403, 408, 429, 500, 503})
		{
			TestTrue(*FString::Printf(TEXT("HTTP %d = 같은 opId 재시도"), Status),
				FPlayerSessionRules::ClassifyOpenOutcome(SessionRulesTestResult(false, Status)) == ESessionOpenStep::Retry);
		}
		TestTrue(TEXT("400 = 포기"), FPlayerSessionRules::ClassifyOpenOutcome(SessionRulesTestResult(false, 400, CloudErr::BadRequest)) == ESessionOpenStep::Abandon);
		TestTrue(TEXT("409 = 포기"), FPlayerSessionRules::ClassifyOpenOutcome(SessionRulesTestResult(false, 409, CloudErr::OpIdMismatch)) == ESessionOpenStep::Abandon);
		TestTrue(TEXT("ACCOUNT_BANNED 는 403 이어도 재시도 안 함"),
			FPlayerSessionRules::ClassifyOpenOutcome(SessionRulesTestResult(false, 403, CloudErr::AccountBanned)) == ESessionOpenStep::Abandon);
		TestTrue(TEXT("FORBIDDEN(차단·빌드 게이트) 403 도 재시도 안 함"),
			FPlayerSessionRules::ClassifyOpenOutcome(SessionRulesTestResult(false, 403, CloudErr::Forbidden)) == ESessionOpenStep::Abandon);
		TestEqual(TEXT("재시도 간격은 1단계 값 재사용"), FCloudCommerceRules::RetryDelaySeconds(3), 30.0f);
	}

	// ===== 봉투 → 분류 입력 =====
	{
		FCloudResponse Response;
		FCloudHttp::ParseEnvelope(200, TEXT(
			"{\"ok\":true,\"serverTime\":1762650000,\"op\":{\"id\":\"op-1\",\"replayed\":true},"
			"\"result\":{\"kind\":\"start\",\"accepted\":true,\"offlineSeconds\":60,\"unsyncedUsed\":0}}"), Response);
		const FCloudOpResult Converted = FPlayerSessionRules::ToOpResult(Response, TEXT("op-1"));
		TestTrue(TEXT("변환 ok"), Converted.bOk);
		TestTrue(TEXT("op.replayed 읽음"), Converted.bReplayed);
		TestEqual(TEXT("opId 보존"), Converted.OpId, FString(TEXT("op-1")));
		TestEqual(TEXT("HTTP 상태"), Converted.HttpStatus, 200);
		TestTrue(TEXT("result 전달"), Converted.Result.IsValid());

		FCloudResponse Banned;
		FCloudHttp::ParseEnvelope(403, TEXT("{\"ok\":false,\"serverTime\":1762650000,\"code\":\"ACCOUNT_BANNED\",\"message\":\"banned\"}"), Banned);
		TestTrue(TEXT("봉투의 ACCOUNT_BANNED 도 포기"),
			FPlayerSessionRules::ClassifyOpenOutcome(FPlayerSessionRules::ToOpResult(Banned, TEXT("op-2"))) == ESessionOpenStep::Abandon);
	}
	return true;
}

#endif
