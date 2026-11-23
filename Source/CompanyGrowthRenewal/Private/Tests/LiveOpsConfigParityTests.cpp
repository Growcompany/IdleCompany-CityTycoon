#if WITH_DEV_AUTOMATION_TESTS

#include "Misc/AutomationTest.h"

#include "Data/LiveOpsRules.h"

#include "Dom/JsonObject.h"
#include "HAL/FileManager.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"

namespace
{
	TSharedPtr<FJsonObject> LiveOpsParityParseJson(const FString& Json)
	{
		TSharedPtr<FJsonObject> Root;
		const TSharedRef<TJsonReader<>> Reader = TJsonReaderFactory<>::Create(Json);
		FJsonSerializer::Deserialize(Reader, Root);
		return Root;
	}

	/** 클라가 받는 값인가 ― 서버 저장 검증과 같은 판단(ParseArray + Validate*). 받으면 Id 를 순서대로 돌려준다 */
	template <typename T>
	bool LiveOpsParityAccepts(const FString& Json, bool (*Validate)(const TArray<T>&, FString&), TArray<FString>& OutIds)
	{
		OutIds.Reset();
		TArray<T> Parsed;
		if (!FLiveOpsRules::ParseArray(Json, Parsed))
		{
			return false;
		}
		FString Error;
		if (!Validate(Parsed, Error))
		{
			return false;
		}
		for (const T& Def : Parsed)
		{
			OutIds.Add(Def.Id);
		}
		return true;
	}

	bool LiveOpsParityAcceptsKey(const FString& Key, const FString& Json, TArray<FString>& OutIds)
	{
		if (Key == TEXT("events"))
		{
			return LiveOpsParityAccepts<FLiveOpsEventDef>(Json, &FLiveOpsRules::ValidateEvents, OutIds);
		}
		if (Key == TEXT("notices"))
		{
			return LiveOpsParityAccepts<FLiveOpsNoticeDef>(Json, &FLiveOpsRules::ValidateNotices, OutIds);
		}
		if (Key == TEXT("mails"))
		{
			return LiveOpsParityAccepts<FLiveOpsMailDef>(Json, &FLiveOpsRules::ValidateMails, OutIds);
		}
		return false;
	}

	template <typename T>
	TArray<FString> LiveOpsParityIds(const TArray<T>& Defs)
	{
		TArray<FString> Ids;
		for (const T& Def : Defs)
		{
			Ids.Add(Def.Id);
		}
		return Ids;
	}
}

/** 거절 픽스처는 엔진 JSON 변환기가 LogJson Error/Warning 을 남기며 실패하는 것이 정상이다 ― 판정은 반환값으로 한다 */
class FLiveOpsParityTestBase : public FAutomationTestBase
{
public:
	FLiveOpsParityTestBase(const FString& InName, const bool bInComplexTask)
		: FAutomationTestBase(InName, bInComplexTask)
	{
	}

	virtual bool SuppressLogErrors() override { return true; }
	virtual bool SuppressLogWarnings() override { return true; }
};

// ============================================================================
// 운영 콘텐츠 검증 동등성 (3단계 설계 §5.5) ― 서버 liveops.parity 와 같은 공유 픽스처 + GET 응답 맵 적용
// ============================================================================

IMPLEMENT_CUSTOM_SIMPLE_AUTOMATION_TEST(FLiveOpsConfigParityTest, FLiveOpsParityTestBase, "CGR.LiveOps.ConfigParity",
	EAutomationTestFlags::ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FLiveOpsConfigParityTest::RunTest(const FString& Parameters)
{
	const FString Dir = FPaths::ConvertRelativePathToFull(FPaths::ProjectDir() / TEXT("firebase-chat-server/src/test/fixtures/liveops"));
	TArray<FString> Files;
	IFileManager::Get().FindFiles(Files, *(Dir / TEXT("*.json")), /*Files=*/true, /*Directories=*/false);
	Files.Sort();
	if (!TestTrue(*FString::Printf(TEXT("공유 픽스처가 있다(%s)"), *Dir), Files.Num() > 0))
	{
		return false;
	}

	int32 AcceptCount = 0;
	int32 RejectCount = 0;
	TMap<FString, FString> FirstAcceptJson;
	TMap<FString, TArray<FString>> FirstAcceptIds;
	TMap<FString, FString> FirstRejectJson;
	for (const FString& File : Files)
	{
		FString Raw;
		if (!TestTrue(*FString::Printf(TEXT("%s 읽기"), *File), FFileHelper::LoadFileToString(Raw, *(Dir / File))))
		{
			continue;
		}
		const TSharedPtr<FJsonObject> Fixture = LiveOpsParityParseJson(Raw);
		if (!TestTrue(*FString::Printf(TEXT("%s JSON"), *File), Fixture.IsValid()))
		{
			continue;
		}
		FString Name;
		FString Key;
		FString Expect;
		FString Json;
		Fixture->TryGetStringField(TEXT("name"), Name);
		Fixture->TryGetStringField(TEXT("key"), Key);
		Fixture->TryGetStringField(TEXT("expect"), Expect);
		Fixture->TryGetStringField(TEXT("json"), Json);
		TestEqual(*FString::Printf(TEXT("%s name = 파일 이름"), *File), Name + TEXT(".json"), File);

		TArray<FString> Ids;
		const bool bAccepted = LiveOpsParityAcceptsKey(Key, Json, Ids);
		if (Expect == TEXT("accept"))
		{
			++AcceptCount;
			TestTrue(*FString::Printf(TEXT("%s 는 클라도 받는다"), *File), bAccepted);
			double Count = -1.0;
			Fixture->TryGetNumberField(TEXT("count"), Count);
			TestEqual(*FString::Printf(TEXT("%s 원소 수"), *File), Ids.Num(), static_cast<int32>(Count));
			TArray<FString> ExpectedIds;
			Fixture->TryGetStringArrayField(TEXT("ids"), ExpectedIds);
			TestTrue(*FString::Printf(TEXT("%s Id 순서(%s)"), *File, *FString::Join(Ids, TEXT(","))), Ids == ExpectedIds);
			if (!FirstAcceptJson.Contains(Key))
			{
				FirstAcceptJson.Add(Key, Json);
				FirstAcceptIds.Add(Key, Ids);
			}
		}
		else if (Expect == TEXT("reject"))
		{
			++RejectCount;
			TestFalse(*FString::Printf(TEXT("%s 는 클라도 버린다"), *File), bAccepted);
			if (!FirstRejectJson.Contains(Key))
			{
				FirstRejectJson.Add(Key, Json);
			}
		}
		else
		{
			AddError(FString::Printf(TEXT("%s expect 를 모른다: %s"), *File, *Expect));
		}
	}
	// 서버 liveops.parity 가 고정한 구성(통과 6 · 거절 8) ― 개수가 어긋나면 두 쪽이 다른 파일을 보고 있다
	TestEqual(TEXT("통과 픽스처 6"), AcceptCount, 6);
	TestEqual(TEXT("거절 픽스처 8"), RejectCount, 8);

	// GET /config/liveops 응답 → 키 단위 적용(바뀐 응답 = 문서 전체: 있는 키는 통째 교체, 없는 키·깨진 키는 기본 정의)
	const FString* EventsJson = FirstAcceptJson.Find(TEXT("events"));
	const FString* MailsRejectJson = FirstRejectJson.Find(TEXT("mails"));
	if (TestTrue(TEXT("응답 조립용 픽스처(통과 이벤트·거절 우편)"), EventsJson != nullptr && MailsRejectJson != nullptr))
	{
		const TSharedRef<FJsonObject> Root = MakeShared<FJsonObject>();
		Root->SetBoolField(TEXT("ok"), true);
		Root->SetNumberField(TEXT("serverTime"), 1763400000.0);
		Root->SetNumberField(TEXT("version"), 5.0);
		const TSharedRef<FJsonObject> LiveOps = MakeShared<FJsonObject>();
		LiveOps->SetStringField(FLiveOpsRules::ConfigKeyEvents(), *EventsJson);
		LiveOps->SetStringField(FLiveOpsRules::ConfigKeyMails(), *MailsRejectJson);
		LiveOps->SetNumberField(TEXT("LiveOps.Unknown"), 1.0);
		Root->SetObjectField(TEXT("liveops"), LiveOps);

		FLiveOpsRules::FConfigResponse Parsed;
		TestTrue(TEXT("응답 파싱"), FLiveOpsRules::ParseConfigResponse(*Root, Parsed));
		TestEqual(TEXT("version"), Parsed.Version, static_cast<int64>(5));
		TestFalse(TEXT("본문 있는 응답"), Parsed.bUnchanged);
		TestEqual(TEXT("문자열 값만 키로 받는다"), Parsed.Values.Num(), 2);

		FLiveOpsEventDef DefaultEvent;
		DefaultEvent.Id = TEXT("EV_DT_Default");
		FLiveOpsNoticeDef DefaultNotice;
		DefaultNotice.Id = TEXT("NT_DT_Default");
		FLiveOpsMailDef DefaultMail;
		DefaultMail.Id = TEXT("GM_DT_Default");
		const TArray<FLiveOpsEventDef> DefaultEvents = { DefaultEvent };
		const TArray<FLiveOpsNoticeDef> DefaultNotices = { DefaultNotice };
		const TArray<FLiveOpsMailDef> DefaultMails = { DefaultMail };

		FString Error;
		TArray<FLiveOpsEventDef> Events;
		TestEqual(TEXT("이벤트 = 통째 교체"),
			FLiveOpsRules::ResolveConfigKey(Parsed.Values, FLiveOpsRules::ConfigKeyEvents(), DefaultEvents, &FLiveOpsRules::ValidateEvents, Events, Error),
			FLiveOpsRules::EConfigKeyResult::Applied);
		TestTrue(TEXT("이벤트 Id = 픽스처 Id"), LiveOpsParityIds(Events) == FirstAcceptIds.FindRef(TEXT("events")));

		TArray<FLiveOpsNoticeDef> Notices;
		TestEqual(TEXT("공지 키 없음 = 기본 정의(운영이 키를 지우면 DT 로 돌아간다)"),
			FLiveOpsRules::ResolveConfigKey(Parsed.Values, FLiveOpsRules::ConfigKeyNotices(), DefaultNotices, &FLiveOpsRules::ValidateNotices, Notices, Error),
			FLiveOpsRules::EConfigKeyResult::Absent);
		TestTrue(TEXT("공지 = DT"), LiveOpsParityIds(Notices) == LiveOpsParityIds(DefaultNotices));

		TArray<FLiveOpsMailDef> Mails;
		const FLiveOpsRules::EConfigKeyResult MailResult =
			FLiveOpsRules::ResolveConfigKey(Parsed.Values, FLiveOpsRules::ConfigKeyMails(), DefaultMails, &FLiveOpsRules::ValidateMails, Mails, Error);
		TestTrue(TEXT("거절 우편 = 파싱·검증 실패"),
			MailResult == FLiveOpsRules::EConfigKeyResult::ParseFailed || MailResult == FLiveOpsRules::EConfigKeyResult::Invalid);
		TestTrue(TEXT("거절 우편 = DT(서버 mergeLiveOps 의 카탈로그 폴백과 같다)"), LiveOpsParityIds(Mails) == LiveOpsParityIds(DefaultMails));

		// 빈 배열도 교체다(운영이 전부 내린 상태)
		TMap<FString, FString> Empty;
		Empty.Add(FLiveOpsRules::ConfigKeyNotices(), TEXT("[]"));
		TestEqual(TEXT("빈 배열 = 교체"),
			FLiveOpsRules::ResolveConfigKey(Empty, FLiveOpsRules::ConfigKeyNotices(), DefaultNotices, &FLiveOpsRules::ValidateNotices, Notices, Error),
			FLiveOpsRules::EConfigKeyResult::Applied);
		TestEqual(TEXT("빈 배열 = 공지 0건"), Notices.Num(), 0);
	}

	// unchanged · 형식
	{
		FLiveOpsRules::FConfigResponse Parsed;
		const TSharedPtr<FJsonObject> Unchanged = LiveOpsParityParseJson(TEXT("{\"ok\":true,\"serverTime\":1,\"version\":5,\"unchanged\":true}"));
		TestTrue(TEXT("unchanged 파싱"), Unchanged.IsValid() && FLiveOpsRules::ParseConfigResponse(*Unchanged, Parsed));
		TestTrue(TEXT("unchanged = 그대로"), Parsed.bUnchanged);
		TestEqual(TEXT("unchanged = 값 없음"), Parsed.Values.Num(), 0);

		const TSharedPtr<FJsonObject> NoDoc = LiveOpsParityParseJson(TEXT("{\"ok\":true,\"serverTime\":1,\"version\":0,\"liveops\":{}}"));
		TestTrue(TEXT("문서 없음 파싱"), NoDoc.IsValid() && FLiveOpsRules::ParseConfigResponse(*NoDoc, Parsed));
		TestEqual(TEXT("문서 없음 = version 0"), Parsed.Version, static_cast<int64>(0));
		TestEqual(TEXT("문서 없음 = 키 없음(전부 DT)"), Parsed.Values.Num(), 0);

		const TSharedPtr<FJsonObject> NoVersion = LiveOpsParityParseJson(TEXT("{\"ok\":true,\"liveops\":{}}"));
		TestFalse(TEXT("version 없는 응답은 실패"), NoVersion.IsValid() && FLiveOpsRules::ParseConfigResponse(*NoVersion, Parsed));
		const TSharedPtr<FJsonObject> NoBody = LiveOpsParityParseJson(TEXT("{\"ok\":true,\"version\":3}"));
		TestFalse(TEXT("unchanged 도 liveops 도 없으면 실패"), NoBody.IsValid() && FLiveOpsRules::ParseConfigResponse(*NoBody, Parsed));

		TestEqual(TEXT("첫 요청은 v 없이"), FLiveOpsRules::ConfigPath(false, 0), FString(TEXT("/config/liveops")));
		TestEqual(TEXT("가진 version 을 v 로"), FLiveOpsRules::ConfigPath(true, 7), FString(TEXT("/config/liveops?v=7")));
		TestEqual(TEXT("문서 없음(0)도 v 로"), FLiveOpsRules::ConfigPath(true, 0), FString(TEXT("/config/liveops?v=0")));

		TestEqual(TEXT("실패 물러남 1"), FLiveOpsRules::ConfigRetryDelaySeconds(1), 30.0f);
		TestEqual(TEXT("실패 물러남 상한"), FLiveOpsRules::ConfigRetryDelaySeconds(9), 600.0f);
	}
	return true;
}

#endif
