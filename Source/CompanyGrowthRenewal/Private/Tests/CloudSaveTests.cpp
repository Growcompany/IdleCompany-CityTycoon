#if WITH_DEV_AUTOMATION_TESTS

#include "Misc/AutomationTest.h"

#include "Data/CloudSaveRules.h"

#include "Dom/JsonObject.h"
#include "Math/RandomStream.h"
#include "Misc/Base64.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"

namespace
{
	TSharedPtr<FJsonObject> CloudSaveTestParseJson(const FString& Json)
	{
		TSharedPtr<FJsonObject> Root;
		const TSharedRef<TJsonReader<>> Reader = TJsonReaderFactory<>::Create(Json);
		FJsonSerializer::Deserialize(Reader, Root);
		return Root;
	}

	FCloudUploadGateInputs CloudSaveTestOpenGate()
	{
		FCloudUploadGateInputs In;
		In.Kind = EAuthAccountKind::Google;
		In.bSignedIn = true;
		In.bMetaChecked = true;
		In.NowUnix = 1763400000LL;
		return In;
	}

	FCloudBackupMeta CloudSaveTestRemote(int64 Generation, int64 SavedAtUnix)
	{
		FCloudBackupMeta Remote;
		Remote.bExists = true;
		Remote.Generation = Generation;
		Remote.SavedAtUnix = SavedAtUnix;
		return Remote;
	}
}

// ============================================================================
// 코덱 ― zlib + base64 + SHA-1 (서버 공유 픽스처 cloudSave/codec.json 과 같은 바이트) · 상한 · 메타 파싱
// ============================================================================

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCloudSaveCodecTest, "CGR.CloudSave.Codec",
	EAutomationTestFlags::ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FCloudSaveCodecTest::RunTest(const FString& Parameters)
{
	// 서버(node zlib.deflateSync · crypto sha1)가 만든 바이트를 그대로 해독한다 ― 서버 cloudsavecodec.test.ts 와 같은 파일
	const FString FixturePath = FPaths::ConvertRelativePathToFull(
		FPaths::ProjectDir() / TEXT("firebase-chat-server/src/test/fixtures/cloudSave/codec.json"));
	FString FixtureJson;
	if (!TestTrue(*FString::Printf(TEXT("공유 픽스처 읽기(%s)"), *FixturePath), FFileHelper::LoadFileToString(FixtureJson, *FixturePath)))
	{
		return false;
	}
	const TSharedPtr<FJsonObject> Fixture = CloudSaveTestParseJson(FixtureJson);
	if (!TestTrue(TEXT("픽스처 JSON"), Fixture.IsValid()))
	{
		return false;
	}
	FString RawBase64;
	FString Data;
	FString Sha1;
	double RawBytesNumber = 0.0;
	Fixture->TryGetStringField(TEXT("rawBase64"), RawBase64);
	Fixture->TryGetStringField(TEXT("data"), Data);
	Fixture->TryGetStringField(TEXT("sha1"), Sha1);
	Fixture->TryGetNumberField(TEXT("rawBytes"), RawBytesNumber);
	const int64 RawBytes = static_cast<int64>(RawBytesNumber);
	TArray<uint8> Original;
	TestTrue(TEXT("원본 base64"), FBase64::Decode(RawBase64, Original));
	TestEqual(TEXT("원본 길이"), static_cast<int64>(Original.Num()), RawBytes);

	TArray<uint8> Decoded;
	FString Error;
	TestTrue(TEXT("서버가 만든 data 해독"), FCloudSaveRules::DecodeBackupData(Data, Sha1, RawBytes, Decoded, Error));
	TestTrue(TEXT("해독 = 원본 바이트"), Decoded == Original);
	TestTrue(TEXT("SHA-1 대소문자 무관"), FCloudSaveRules::DecodeBackupData(Data, Sha1.ToUpper(), RawBytes, Decoded, Error));

	// 이 기기가 보내는 형식 ― 압축 바이트는 구현마다 달라도 해독하면 같고, 해시는 원본 기준이라 같다
	FCloudSaveEncoded Encoded;
	TestTrue(TEXT("업로드 인코딩"), FCloudSaveRules::EncodeUpload(Original, Encoded, Error));
	TestEqual(TEXT("업로드 rawBytes"), Encoded.RawBytes, RawBytes);
	TestTrue(TEXT("업로드 SHA-1 = 서버 픽스처 SHA-1"), Encoded.Sha1Hex.Equals(Sha1, ESearchCase::IgnoreCase));
	TestTrue(TEXT("업로드 data 는 4의 배수 길이(정규 base64)"), Encoded.DataBase64.Len() % 4 == 0);
	TArray<uint8> RoundTrip;
	TestTrue(TEXT("업로드 data 왕복"), FCloudSaveRules::DecodeBackupData(Encoded.DataBase64, Encoded.Sha1Hex, Encoded.RawBytes, RoundTrip, Error));
	TestTrue(TEXT("왕복 = 원본"), RoundTrip == Original);

	// 해독 실패는 바이트를 내지 않는다
	TestFalse(TEXT("SHA-1 불일치"), FCloudSaveRules::DecodeBackupData(Data, FString::ChrN(40, TEXT('0')), RawBytes, Decoded, Error));
	TestTrue(TEXT("불일치면 바이트 없음"), Decoded.Num() == 0);
	TestFalse(TEXT("rawBytes 0"), FCloudSaveRules::DecodeBackupData(Data, Sha1, 0, Decoded, Error));
	TestFalse(TEXT("rawBytes 상한 초과"), FCloudSaveRules::DecodeBackupData(Data, Sha1, FCloudSaveRules::MaxRawBytes + 1, Decoded, Error));
	// 크기를 틀리게 주면 엔진 압축 해제가 Error 로그를 남긴다 ― 이 거절 경로의 의도된 로그다
	AddExpectedError(TEXT("Failed to uncompress memory"), EAutomationExpectedErrorFlags::Contains, 1);
	TestFalse(TEXT("rawBytes 가 실제와 다름"), FCloudSaveRules::DecodeBackupData(Data, Sha1, RawBytes + 1, Decoded, Error));
	TestFalse(TEXT("base64 아님"), FCloudSaveRules::DecodeBackupData(TEXT("@@@@"), Sha1, RawBytes, Decoded, Error));
	TestFalse(TEXT("빈 본문"), FCloudSaveRules::DecodeBackupData(FString(), Sha1, RawBytes, Decoded, Error));

	// 인코딩 상한 ― 빈 세이브 · 해제 상한 초과 · 압축이 안 되는 세이브(data 900,000자 초과)
	TestFalse(TEXT("빈 세이브는 올리지 않는다"), FCloudSaveRules::EncodeUpload(TArray<uint8>(), Encoded, Error));
	{
		TArray<uint8> TooLarge;
		TooLarge.SetNumZeroed(static_cast<int32>(FCloudSaveRules::MaxRawBytes) + 1);
		TestFalse(TEXT("4MB 초과 세이브는 올리지 않는다"), FCloudSaveRules::EncodeUpload(TooLarge, Encoded, Error));
	}
	{
		FRandomStream Random(20261118);
		TArray<uint8> Noise;
		Noise.SetNumUninitialized(700000);
		for (uint8& Byte : Noise)
		{
			Byte = static_cast<uint8>(Random.RandRange(0, 255));
		}
		TestFalse(TEXT("압축이 안 되는 700KB = data 상한 초과"), FCloudSaveRules::EncodeUpload(Noise, Encoded, Error));
		TestTrue(TEXT("상한 초과 사유"), Error.Contains(TEXT("data is")));
		TestTrue(TEXT("실패면 결과를 비운다"), Encoded.DataBase64.IsEmpty());
	}

	// 메타(GET ?meta=1 result · VERSION_CONFLICT state)
	FCloudBackupMeta Meta;
	const TSharedPtr<FJsonObject> Exists = CloudSaveTestParseJson(
		TEXT("{\"exists\":true,\"generation\":3,\"savedAtUnix\":1763000000,\"uploadedAt\":1763000100,\"rawBytes\":716000,\"summary\":{\"hqLevel\":7,\"marketCapStr\":\"123456789012\"}}"));
	TestTrue(TEXT("메타 파싱"), FCloudSaveRules::ParseMeta(*Exists, Meta));
	TestTrue(TEXT("메타 있음"), Meta.bExists);
	TestEqual(TEXT("메타 세대"), Meta.Generation, static_cast<int64>(3));
	TestEqual(TEXT("메타 파일 시각"), Meta.SavedAtUnix, static_cast<int64>(1763000000));
	TestEqual(TEXT("메타 받은 시각"), Meta.UploadedAtUnix, static_cast<int64>(1763000100));
	TestEqual(TEXT("메타 HQ"), Meta.HqLevel, 7);
	TestEqual(TEXT("메타 시총 문자열"), Meta.MarketCapStr, FString(TEXT("123456789012")));
	const TSharedPtr<FJsonObject> NullUploaded = CloudSaveTestParseJson(TEXT("{\"exists\":true,\"generation\":1,\"uploadedAt\":null}"));
	TestTrue(TEXT("uploadedAt null 도 파싱"), FCloudSaveRules::ParseMeta(*NullUploaded, Meta));
	TestEqual(TEXT("uploadedAt null = 0"), Meta.UploadedAtUnix, static_cast<int64>(0));
	const TSharedPtr<FJsonObject> None = CloudSaveTestParseJson(TEXT("{\"exists\":false,\"generation\":0}"));
	TestTrue(TEXT("없음 메타 파싱"), FCloudSaveRules::ParseMeta(*None, Meta));
	TestFalse(TEXT("없음"), Meta.bExists);
	const TSharedPtr<FJsonObject> Broken = CloudSaveTestParseJson(TEXT("{\"generation\":1}"));
	TestFalse(TEXT("exists 없는 메타는 실패"), FCloudSaveRules::ParseMeta(*Broken, Meta));

	// 업로드 결과
	bool bAccepted = false;
	int64 Generation = 0;
	TestTrue(TEXT("결과 파싱"), FCloudSaveRules::ParseUploadResult(*CloudSaveTestParseJson(TEXT("{\"accepted\":true,\"generation\":4}")), bAccepted, Generation));
	TestTrue(TEXT("받음"), bAccepted);
	TestEqual(TEXT("새 세대"), Generation, static_cast<int64>(4));
	TestTrue(TEXT("쓰로틀 결과 파싱"), FCloudSaveRules::ParseUploadResult(*CloudSaveTestParseJson(TEXT("{\"accepted\":false,\"generation\":3}")), bAccepted, Generation));
	TestFalse(TEXT("쓰로틀 = 안 받음"), bAccepted);
	TestFalse(TEXT("generation 없는 결과는 실패"), FCloudSaveRules::ParseUploadResult(*CloudSaveTestParseJson(TEXT("{\"accepted\":true}")), bAccepted, Generation));
	return true;
}

// ============================================================================
// 업로드 정책 ― 연결 직후 · 10분 + 커밋 · 백그라운드 미전송 · 게스트 미전송 · 실패 분류 · 세대 판정
// ============================================================================

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCloudSaveUploadPolicyTest, "CGR.CloudSave.UploadPolicy",
	EAutomationTestFlags::ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FCloudSaveUploadPolicyTest::RunTest(const FString& Parameters)
{
	// 자격 ― 순서대로 하나씩 막는다
	TestEqual(TEXT("모두 열림 = 보낸다"), FCloudSaveRules::EvaluateUploadGate(CloudSaveTestOpenGate()), ECloudUploadBlock::None);
	{
		FCloudUploadGateInputs In = CloudSaveTestOpenGate();
		In.Kind = EAuthAccountKind::Guest;
		TestEqual(TEXT("게스트는 보내지 않는다(J15)"), FCloudSaveRules::EvaluateUploadGate(In), ECloudUploadBlock::NotGoogle);
		In.Kind = EAuthAccountKind::None;
		TestEqual(TEXT("계정 모름(로컬 개발 모드)도 보내지 않는다"), FCloudSaveRules::EvaluateUploadGate(In), ECloudUploadBlock::NotGoogle);
	}
	{
		FCloudUploadGateInputs In = CloudSaveTestOpenGate();
		In.bSignedIn = false;
		TestEqual(TEXT("인증 전·전환/삭제 중(토큰 없음)"), FCloudSaveRules::EvaluateUploadGate(In), ECloudUploadBlock::NotSignedIn);
	}
	{
		FCloudUploadGateInputs In = CloudSaveTestOpenGate();
		In.bSaveFrozen = true;
		TestEqual(TEXT("세이브 동결·귀속 보류 중(§6.4 ①)"), FCloudSaveRules::EvaluateUploadGate(In), ECloudUploadBlock::SaveFrozen);
	}
	{
		FCloudUploadGateInputs In = CloudSaveTestOpenGate();
		In.bInBackground = true;
		TestEqual(TEXT("백그라운드는 보내지 않는다"), FCloudSaveRules::EvaluateUploadGate(In), ECloudUploadBlock::Background);
	}
	{
		FCloudUploadGateInputs In = CloudSaveTestOpenGate();
		In.bMetaChecked = false;
		TestEqual(TEXT("메타 확인 전에는 올리지 않는다"), FCloudSaveRules::EvaluateUploadGate(In), ECloudUploadBlock::MetaPending);
	}
	{
		FCloudUploadGateInputs In = CloudSaveTestOpenGate();
		In.bConflict = true;
		TestEqual(TEXT("충돌 = 사용자 결정 대기"), FCloudSaveRules::EvaluateUploadGate(In), ECloudUploadBlock::Conflict);
		In.bConflict = false;
		In.bBlocked = true;
		TestEqual(TEXT("막힘"), FCloudSaveRules::EvaluateUploadGate(In), ECloudUploadBlock::Blocked);
		In.bBlocked = false;
		In.bInFlight = true;
		TestEqual(TEXT("중복 요청 억제"), FCloudSaveRules::EvaluateUploadGate(In), ECloudUploadBlock::InFlight);
		In.bInFlight = false;
		In.RetryAfterUnix = In.NowUnix + 30;
		TestEqual(TEXT("물러난 시각 전"), FCloudSaveRules::EvaluateUploadGate(In), ECloudUploadBlock::Backoff);
		In.RetryAfterUnix = In.NowUnix;
		TestEqual(TEXT("물러난 시각 = 보낸다"), FCloudSaveRules::EvaluateUploadGate(In), ECloudUploadBlock::None);
	}
	{
		// 게스트이면서 백그라운드 ― 계정이 먼저 막는다(로그 사유가 하나로 정해진다)
		FCloudUploadGateInputs In = CloudSaveTestOpenGate();
		In.Kind = EAuthAccountKind::Guest;
		In.bInBackground = true;
		TestEqual(TEXT("막는 순서 = 계정 먼저"), FCloudSaveRules::EvaluateUploadGate(In), ECloudUploadBlock::NotGoogle);
	}

	// 주기 ― 커밋이 있고 마지막 업로드에서 10분
	const int64 Now = 1763400000LL;
	TestFalse(TEXT("커밋 없음 = 올리지 않는다"), FCloudSaveRules::IsIntervalUploadDue(false, Now, 0));
	TestTrue(TEXT("한 번도 안 올렸으면 첫 커밋에"), FCloudSaveRules::IsIntervalUploadDue(true, Now, 0));
	TestFalse(TEXT("599초 = 아직"), FCloudSaveRules::IsIntervalUploadDue(true, Now, Now - FCloudSaveRules::UploadIntervalSeconds + 1));
	TestTrue(TEXT("600초 = 올린다"), FCloudSaveRules::IsIntervalUploadDue(true, Now, Now - FCloudSaveRules::UploadIntervalSeconds));
	TestFalse(TEXT("600초가 지나도 커밋이 없으면 안 올린다"), FCloudSaveRules::IsIntervalUploadDue(false, Now, Now - 3600));

	// 물러남
	TestEqual(TEXT("첫 실패 60초"), FCloudSaveRules::RetryDelaySeconds(1), static_cast<int64>(60));
	TestEqual(TEXT("두 번째 120초"), FCloudSaveRules::RetryDelaySeconds(2), static_cast<int64>(120));
	TestEqual(TEXT("세 번째 300초"), FCloudSaveRules::RetryDelaySeconds(3), static_cast<int64>(300));
	TestEqual(TEXT("상한 600초"), FCloudSaveRules::RetryDelaySeconds(9), static_cast<int64>(600));
	TestEqual(TEXT("0 회도 60초"), FCloudSaveRules::RetryDelaySeconds(0), static_cast<int64>(60));

	// 실패 분류
	TestEqual(TEXT("401 = 인증 복구 뒤 1회"), FCloudSaveRules::ClassifyUploadFailure(401, TEXT("AUTH_EXPIRED")), ECloudUploadFailure::AuthRetry);
	TestEqual(TEXT("409 VERSION_CONFLICT"), FCloudSaveRules::ClassifyUploadFailure(409, TEXT("VERSION_CONFLICT")), ECloudUploadFailure::VersionConflict);
	TestEqual(TEXT("409 ACCOUNT_NOT_LINKED"), FCloudSaveRules::ClassifyUploadFailure(409, TEXT("ACCOUNT_NOT_LINKED")), ECloudUploadFailure::NotLinked);
	TestEqual(TEXT("400 = 이 실행에서 멈춤"), FCloudSaveRules::ClassifyUploadFailure(400, TEXT("BAD_REQUEST")), ECloudUploadFailure::Blocked);
	TestEqual(TEXT("403 빌드 게이트·차단·삭제 중 = 멈춤"), FCloudSaveRules::ClassifyUploadFailure(403, TEXT("FORBIDDEN")), ECloudUploadFailure::Blocked);
	TestEqual(TEXT("403 정지 = 멈춤"), FCloudSaveRules::ClassifyUploadFailure(403, TEXT("ACCOUNT_BANNED")), ECloudUploadFailure::Blocked);
	for (const int32 Status : { 0, 408, 429, 500, 503 })
	{
		TestEqual(*FString::Printf(TEXT("HTTP %d = 일시"), Status), FCloudSaveRules::ClassifyUploadFailure(Status, TEXT("INTERNAL")), ECloudUploadFailure::Transient);
	}
	TestEqual(TEXT("모르는 409 = 일시"), FCloudSaveRules::ClassifyUploadFailure(409, TEXT("OP_ID_MISMATCH")), ECloudUploadFailure::Transient);

	// 세대 판정(J26) ― 다른 기기·옛 세이브가 조용히 덮지 못하고, 이 기기의 잃은 응답만 따라간다
	const int64 SlotAt = 1763300000LL;
	const int64 SentAt = 1763300500LL;
	FCloudBackupMeta Missing;
	TestEqual(TEXT("백업 없음 + 새 세이브 = 맞음"), FCloudSaveRules::ResolveRemoteMeta(0, Missing, SlotAt, 0), ECloudMetaVerdict::InSync);
	TestEqual(TEXT("백업 없음 + 세대를 이어받은 세이브 = 0 부터"), FCloudSaveRules::ResolveRemoteMeta(3, Missing, SlotAt, 0), ECloudMetaVerdict::RemoteMissing);
	TestEqual(TEXT("같은 세대 = 맞음"), FCloudSaveRules::ResolveRemoteMeta(3, CloudSaveTestRemote(3, 1), SlotAt, 0), ECloudMetaVerdict::InSync);
	TestEqual(TEXT("한 세대 앞 + 이 슬롯 파일 = 이 기기 업로드(세대만 따라간다)"),
		FCloudSaveRules::ResolveRemoteMeta(3, CloudSaveTestRemote(4, SlotAt), SlotAt, 0), ECloudMetaVerdict::AdoptOwnUpload);
	TestEqual(TEXT("한 세대 앞 + 이 실행에서 보낸 파일 = 응답을 잃은 업로드"),
		FCloudSaveRules::ResolveRemoteMeta(3, CloudSaveTestRemote(4, SentAt), SlotAt, SentAt), ECloudMetaVerdict::AdoptOwnUpload);
	TestEqual(TEXT("한 세대 앞 + 다른 파일 = 다른 기기 진행(묻는다)"),
		FCloudSaveRules::ResolveRemoteMeta(3, CloudSaveTestRemote(4, SlotAt + 7), SlotAt, SentAt), ECloudMetaVerdict::Conflict);
	TestEqual(TEXT("두 세대 앞 = 묻는다"), FCloudSaveRules::ResolveRemoteMeta(3, CloudSaveTestRemote(5, SlotAt), SlotAt, 0), ECloudMetaVerdict::Conflict);
	TestEqual(TEXT("새 게임(0)이 기존 백업을 만남 = 묻는다"), FCloudSaveRules::ResolveRemoteMeta(0, CloudSaveTestRemote(7, 1), 0, 0), ECloudMetaVerdict::Conflict);
	TestEqual(TEXT("서버가 뒤 = 묻는다"), FCloudSaveRules::ResolveRemoteMeta(5, CloudSaveTestRemote(3, SlotAt), SlotAt, 0), ECloudMetaVerdict::Conflict);
	TestEqual(TEXT("파일 시각 0 은 증거가 아니다"), FCloudSaveRules::ResolveRemoteMeta(3, CloudSaveTestRemote(4, 0), 0, 0), ECloudMetaVerdict::Conflict);
	return true;
}

#endif
