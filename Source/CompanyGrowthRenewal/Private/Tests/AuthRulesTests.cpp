#if WITH_DEV_AUTOMATION_TESTS

#include "Misc/AutomationTest.h"

#include "Data/AuthRules.h"
#include "Utils/AuthTokenStore.h"

#include "Dom/JsonObject.h"
#include "HAL/FileManager.h"
#include "Misc/Base64.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"

namespace
{
	TSharedPtr<FJsonObject> AuthTestParseJson(const FString& Json)
	{
		TSharedPtr<FJsonObject> Root;
		const TSharedRef<TJsonReader<>> Reader = TJsonReaderFactory<>::Create(Json);
		FJsonSerializer::Deserialize(Reader, Root);
		return Root;
	}

	// 서명 없는 JWT ― 클레임 판정은 페이로드만 본다
	FString AuthTestMakeJwt(const FString& PayloadJson)
	{
		FTCHARToUTF8 Utf8(*PayloadJson);
		const FString Payload = FBase64::Encode(reinterpret_cast<const uint8*>(Utf8.Get()), Utf8.Length(), EBase64Mode::UrlSafe)
			.Replace(TEXT("="), TEXT(""));
		return FString::Printf(TEXT("eyJhbGciOiJSUzI1NiJ9.%s.c2ln"), *Payload);
	}

	FAuthTokenRecord AuthTestFullRecord()
	{
		FAuthTokenRecord Record;
		Record.RefreshToken = TEXT("AMf-refresh-token-value-0123456789");
		Record.Uid = TEXT("firebase-uid-abcdef");
		Record.LastPid = TEXT("0123456789ABCDEF");
		Record.Provider = TEXT("google.com");
		Record.bDeletionPending = true;
		Record.GuestOrigin = EAuthGuestOrigin::Rebind;
		Record.Switch.FromPid = TEXT("AAAAAAAAAAAAAAAA");
		Record.Switch.ToPid = TEXT("0123456789ABCDEF");
		Record.Switch.Stage = EAuthSwitchStage::Staged;
		// double 정밀도 밖의 세대 ― 문자열 저장이 그대로 돌아오는지
		Record.Switch.Generation = 9007199254740993LL;
		Record.GuestSinceUnix = 1763400000LL;
		return Record;
	}

	bool AuthTestRecordsEqual(const FAuthTokenRecord& A, const FAuthTokenRecord& B)
	{
		return A.RefreshToken == B.RefreshToken && A.Uid == B.Uid && A.LastPid == B.LastPid && A.Provider == B.Provider
			&& A.bDeletionPending == B.bDeletionPending && A.GuestOrigin == B.GuestOrigin
			&& A.Switch.FromPid == B.Switch.FromPid && A.Switch.ToPid == B.Switch.ToPid
			&& A.Switch.Stage == B.Switch.Stage && A.Switch.Generation == B.Switch.Generation
			&& A.GuestSinceUnix == B.GuestSinceUnix;
	}
}

// ============================================================================
// 응답 파싱 ― signUp · securetoken · signInWithIdp(성공·400 충돌·200 충돌·isNewUser) · 세션
// ============================================================================

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAuthResponseParseTest, "CGR.Auth.ResponseParse",
	EAutomationTestFlags::ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FAuthResponseParseTest::RunTest(const FString& Parameters)
{
	// accounts:signUp
	{
		FAuthTokenGrant Grant;
		const TSharedPtr<FJsonObject> Root = AuthTestParseJson(
			TEXT("{\"idToken\":\"a.b.c\",\"refreshToken\":\"r1\",\"expiresIn\":\"3600\",\"localId\":\"uid1\",\"kind\":\"identitytoolkit#SignupNewUserResponse\"}"));
		TestTrue(TEXT("signUp 성공 파싱"), Root.IsValid() && FAuthRules::ParseSignUpResponse(*Root, Grant));
		TestEqual(TEXT("signUp idToken"), Grant.IdToken, FString(TEXT("a.b.c")));
		TestEqual(TEXT("signUp refreshToken"), Grant.RefreshToken, FString(TEXT("r1")));
		TestEqual(TEXT("signUp localId"), Grant.Uid, FString(TEXT("uid1")));
		TestEqual(TEXT("signUp expiresIn 문자열"), Grant.ExpiresInSeconds, static_cast<int64>(3600));

		const TSharedPtr<FJsonObject> NoRefresh = AuthTestParseJson(TEXT("{\"idToken\":\"a.b.c\",\"localId\":\"uid1\"}"));
		TestFalse(TEXT("refreshToken 없는 가입은 받은 것으로 치지 않는다"), FAuthRules::ParseSignUpResponse(*NoRefresh, Grant));
	}

	// securetoken
	{
		FAuthTokenGrant Grant;
		const TSharedPtr<FJsonObject> Root = AuthTestParseJson(
			TEXT("{\"id_token\":\"x.y.z\",\"refresh_token\":\"r2\",\"expires_in\":\"3600\",\"user_id\":\"uid1\",\"token_type\":\"Bearer\"}"));
		TestTrue(TEXT("갱신 성공 파싱"), FAuthRules::ParseRefreshResponse(*Root, Grant));
		TestEqual(TEXT("갱신 id_token"), Grant.IdToken, FString(TEXT("x.y.z")));
		TestEqual(TEXT("갱신 refresh_token"), Grant.RefreshToken, FString(TEXT("r2")));
		TestEqual(TEXT("갱신 user_id"), Grant.Uid, FString(TEXT("uid1")));
		const TSharedPtr<FJsonObject> Empty = AuthTestParseJson(TEXT("{}"));
		TestFalse(TEXT("id_token 없음 = 실패"), FAuthRules::ParseRefreshResponse(*Empty, Grant));
	}

	// signInWithIdp
	{
		const TSharedPtr<FJsonObject> Signed = AuthTestParseJson(
			TEXT("{\"federatedId\":\"https://accounts.google.com/1\",\"providerId\":\"google.com\",\"localId\":\"uidG\",\"idToken\":\"g.h.i\",\"refreshToken\":\"rG\",\"expiresIn\":\"3600\",\"isNewUser\":true}"));
		const FAuthIdpResult Ok = FAuthRules::ParseSignInWithIdpResponse(200, Signed.Get(), FString());
		TestEqual(TEXT("연결·로그인 성공"), Ok.Outcome, EAuthIdpOutcome::Signed);
		TestEqual(TEXT("성공 localId"), Ok.Grant.Uid, FString(TEXT("uidG")));
		TestTrue(TEXT("isNewUser"), Ok.bIsNewUser);

		const TSharedPtr<FJsonObject> Inline = AuthTestParseJson(
			TEXT("{\"federatedId\":\"https://accounts.google.com/1\",\"providerId\":\"google.com\",\"errorMessage\":\"FEDERATED_USER_ID_ALREADY_LINKED\"}"));
		const FAuthIdpResult InlineConflict = FAuthRules::ParseSignInWithIdpResponse(200, Inline.Get(), FString());
		TestEqual(TEXT("200 + errorMessage 충돌"), InlineConflict.Outcome, EAuthIdpOutcome::AlreadyLinked);
		TestTrue(TEXT("충돌 응답에는 토큰이 없다"), InlineConflict.Grant.IdToken.IsEmpty());

		const TSharedPtr<FJsonObject> ErrorBody = AuthTestParseJson(
			TEXT("{\"error\":{\"code\":400,\"message\":\"FEDERATED_USER_ID_ALREADY_LINKED\"}}"));
		const FAuthIdpResult Conflict400 = FAuthRules::ParseSignInWithIdpResponse(400, ErrorBody.Get(), TEXT("FEDERATED_USER_ID_ALREADY_LINKED"));
		TestEqual(TEXT("400 충돌"), Conflict400.Outcome, EAuthIdpOutcome::AlreadyLinked);

		const FAuthIdpResult BadAud = FAuthRules::ParseSignInWithIdpResponse(400, nullptr, TEXT("INVALID_IDP_RESPONSE : Invalid Idp Response: the Google id_token is not allowed to be used with this application."));
		TestEqual(TEXT("aud 불일치 = 실패"), BadAud.Outcome, EAuthIdpOutcome::Failed);
		TestEqual(TEXT("실패 코드 앞부분"), BadAud.ErrorCode, FString(TEXT("INVALID_IDP_RESPONSE")));

		const FAuthIdpResult Transport = FAuthRules::ParseSignInWithIdpResponse(0, nullptr, TEXT("http transport failure"));
		TestEqual(TEXT("전송 실패 = 실패"), Transport.Outcome, EAuthIdpOutcome::Failed);
		TestEqual(TEXT("전송 실패 코드"), Transport.ErrorCode, FString(TEXT("HTTP_0")));

		const TSharedPtr<FJsonObject> NoToken = AuthTestParseJson(TEXT("{\"localId\":\"uidG\"}"));
		TestEqual(TEXT("토큰 없는 200 은 성공이 아니다"),
			FAuthRules::ParseSignInWithIdpResponse(200, NoToken.Get(), FString()).Outcome, EAuthIdpOutcome::Failed);
	}

	// POST /auth/session (봉투 최상위 필드)
	{
		FAuthSessionInfo Info;
		const TSharedPtr<FJsonObject> Root = AuthTestParseJson(
			TEXT("{\"ok\":true,\"serverTime\":1763000000,\"pid\":\"0123456789ABCDEF\",\"displayName\":\"Player_315694\",\"isNew\":true,\"provider\":\"anonymous\",\"claimsUpdated\":true}"));
		TestTrue(TEXT("세션 파싱"), FAuthRules::ParseSessionResponse(*Root, Info));
		TestEqual(TEXT("세션 pid"), Info.Pid, FString(TEXT("0123456789ABCDEF")));
		TestEqual(TEXT("세션 이름"), Info.DisplayName, FString(TEXT("Player_315694")));
		TestTrue(TEXT("세션 isNew"), Info.bIsNew);
		TestTrue(TEXT("세션 claimsUpdated"), Info.bClaimsUpdated);
		TestEqual(TEXT("세션 provider"), Info.Provider, FString(TEXT("anonymous")));

		const TSharedPtr<FJsonObject> NullName = AuthTestParseJson(
			TEXT("{\"ok\":true,\"pid\":\"0123456789ABCDEF\",\"displayName\":null,\"isNew\":false,\"provider\":\"google.com\",\"claimsUpdated\":false}"));
		TestTrue(TEXT("이름 null 은 실패가 아니다"), FAuthRules::ParseSessionResponse(*NullName, Info));
		TestTrue(TEXT("이름 null = 빈 문자열"), Info.DisplayName.IsEmpty());
		TestFalse(TEXT("claimsUpdated false"), Info.bClaimsUpdated);

		const TSharedPtr<FJsonObject> NoPid = AuthTestParseJson(TEXT("{\"ok\":true,\"displayName\":\"x\"}"));
		TestFalse(TEXT("pid 없음 = 실패"), FAuthRules::ParseSessionResponse(*NoPid, Info));
		const TSharedPtr<FJsonObject> BadPid = AuthTestParseJson(TEXT("{\"ok\":true,\"pid\":\"ab/cd\"}"));
		TestFalse(TEXT("경로 문자가 든 pid = 실패"), FAuthRules::ParseSessionResponse(*BadPid, Info));
	}

	// 오류 코드 · 계정 종류 · 관리자 클레임
	TestEqual(TEXT("오류 코드는 접두어"), FAuthRules::ErrorCodeOf(TEXT("TOKEN_EXPIRED : The user's credential is no longer valid.")), FString(TEXT("TOKEN_EXPIRED")));
	TestEqual(TEXT("소문자 문장은 코드가 아니다"), FAuthRules::ErrorCodeOf(TEXT("http transport failure")), FString());
	TestEqual(TEXT("google.com = Google"), FAuthRules::AccountKindFromProvider(TEXT("google.com")), EAuthAccountKind::Google);
	TestEqual(TEXT("anonymous = 게스트"), FAuthRules::AccountKindFromProvider(TEXT("anonymous")), EAuthAccountKind::Guest);
	TestEqual(TEXT("모르는 제공자 = 없음"), FAuthRules::AccountKindFromProvider(TEXT("password")), EAuthAccountKind::None);
	TestTrue(TEXT("admin:true 클레임"), FAuthRules::TokenMayCarryAdminClaim(AuthTestMakeJwt(TEXT("{\"admin\":true,\"email\":\"a@b.c\"}"))));
	TestFalse(TEXT("플레이어 클레임"), FAuthRules::TokenMayCarryAdminClaim(AuthTestMakeJwt(TEXT("{\"pid\":\"0123456789ABCDEF\",\"src\":\"fb\"}"))));
	TestFalse(TEXT("admin:false 는 관리자가 아니다"), FAuthRules::TokenMayCarryAdminClaim(AuthTestMakeJwt(TEXT("{\"admin\":false}"))));
	TestTrue(TEXT("읽지 못하는 토큰은 관리자로 본다"), FAuthRules::TokenMayCarryAdminClaim(TEXT("not-a-jwt")));
	return true;
}

// ============================================================================
// 갱신 실패 분류 (설계 §3.5 표 전 행 × 게스트/Google)
// ============================================================================

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAuthRefreshFailureClassifyTest, "CGR.Auth.RefreshFailureClassify",
	EAutomationTestFlags::ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FAuthRefreshFailureClassifyTest::RunTest(const FString& Parameters)
{
	// 확정 3행에 해당하지 않는 모든 응답 = 일시(기본값)
	for (const int32 Status : { 0, 401, 403, 404, 408, 429, 500, 503 })
	{
		TestEqual(*FString::Printf(TEXT("HTTP %d 는 일시"), Status),
			FAuthRules::ClassifyRefreshFailure(Status, TEXT("TOKEN_EXPIRED")), EAuthRefreshFailure::Transient);
	}
	TestEqual(TEXT("API 키 제한 403 은 일시"), FAuthRules::ClassifyRefreshFailure(403, TEXT("PERMISSION_DENIED")), EAuthRefreshFailure::Transient);
	TestEqual(TEXT("모르는 400 은 일시"), FAuthRules::ClassifyRefreshFailure(400, TEXT("INVALID_GRANT_TYPE")), EAuthRefreshFailure::Transient);
	TestEqual(TEXT("빈 400 은 일시"), FAuthRules::ClassifyRefreshFailure(400, FString()), EAuthRefreshFailure::Transient);

	// 확정
	TestEqual(TEXT("TOKEN_EXPIRED"), FAuthRules::ClassifyRefreshFailure(400, TEXT("TOKEN_EXPIRED")), EAuthRefreshFailure::TokenInvalid);
	TestEqual(TEXT("TOKEN_EXPIRED 접두어"), FAuthRules::ClassifyRefreshFailure(400, TEXT("TOKEN_EXPIRED : credential is no longer valid")), EAuthRefreshFailure::TokenInvalid);
	TestEqual(TEXT("INVALID_REFRESH_TOKEN"), FAuthRules::ClassifyRefreshFailure(400, TEXT("INVALID_REFRESH_TOKEN")), EAuthRefreshFailure::TokenInvalid);
	TestEqual(TEXT("USER_NOT_FOUND"), FAuthRules::ClassifyRefreshFailure(400, TEXT("USER_NOT_FOUND")), EAuthRefreshFailure::UserNotFound);
	TestEqual(TEXT("USER_DISABLED"), FAuthRules::ClassifyRefreshFailure(400, TEXT("USER_DISABLED")), EAuthRefreshFailure::UserDisabled);

	// 계정 종류별 처리
	TestEqual(TEXT("일시 × 게스트 = 재시도"), FAuthRules::RecoveryFor(EAuthRefreshFailure::Transient, EAuthAccountKind::Guest), EAuthRecoveryAction::Retry);
	TestEqual(TEXT("일시 × Google = 재시도"), FAuthRules::RecoveryFor(EAuthRefreshFailure::Transient, EAuthAccountKind::Google), EAuthRecoveryAction::Retry);
	TestEqual(TEXT("토큰 무효 × 게스트 = 새 게스트 + 재표식"), FAuthRules::RecoveryFor(EAuthRefreshFailure::TokenInvalid, EAuthAccountKind::Guest), EAuthRecoveryAction::NewGuestRebind);
	TestEqual(TEXT("토큰 무효 × 모름 = 게스트처럼"), FAuthRules::RecoveryFor(EAuthRefreshFailure::TokenInvalid, EAuthAccountKind::None), EAuthRecoveryAction::NewGuestRebind);
	TestEqual(TEXT("토큰 무효 × Google = 다시 로그인(새 게스트 금지)"), FAuthRules::RecoveryFor(EAuthRefreshFailure::TokenInvalid, EAuthAccountKind::Google), EAuthRecoveryAction::GoogleRelogin);
	TestEqual(TEXT("삭제됨 × 게스트 = 새 게임"), FAuthRules::RecoveryFor(EAuthRefreshFailure::UserNotFound, EAuthAccountKind::Guest), EAuthRecoveryAction::NewGuestFresh);
	TestEqual(TEXT("삭제됨 × Google = 새 게임"), FAuthRules::RecoveryFor(EAuthRefreshFailure::UserNotFound, EAuthAccountKind::Google), EAuthRecoveryAction::NewGuestFresh);
	TestEqual(TEXT("비활성 × 게스트 = 잠금"), FAuthRules::RecoveryFor(EAuthRefreshFailure::UserDisabled, EAuthAccountKind::Guest), EAuthRecoveryAction::Lock);
	TestEqual(TEXT("비활성 × Google = 잠금"), FAuthRules::RecoveryFor(EAuthRefreshFailure::UserDisabled, EAuthAccountKind::Google), EAuthRecoveryAction::Lock);
	TestEqual(TEXT("로그 분류 문구"), FString(FAuthRules::LexRefreshFailure(EAuthRefreshFailure::UserDisabled)), FString(TEXT("definitive")));

	// 삭제 요청 표식이 있으면 토큰 무효·사용자 없음 = 삭제가 끝난 것(설계 §7) ― 진행을 새 계정에 잇지도, Google 재로그인을 묻지도 않는다
	TestEqual(TEXT("삭제 표식 + 토큰 무효 × 게스트 = 삭제 마무리"),
		FAuthRules::RecoveryFor(EAuthRefreshFailure::TokenInvalid, EAuthAccountKind::Guest, true), EAuthRecoveryAction::FinishDeletion);
	TestEqual(TEXT("삭제 표식 + 토큰 무효 × Google = 삭제 마무리"),
		FAuthRules::RecoveryFor(EAuthRefreshFailure::TokenInvalid, EAuthAccountKind::Google, true), EAuthRecoveryAction::FinishDeletion);
	TestEqual(TEXT("삭제 표식 + 사용자 없음 = 삭제 마무리"),
		FAuthRules::RecoveryFor(EAuthRefreshFailure::UserNotFound, EAuthAccountKind::Guest, true), EAuthRecoveryAction::FinishDeletion);
	TestEqual(TEXT("삭제 표식이 있어도 일시 장애는 재시도"),
		FAuthRules::RecoveryFor(EAuthRefreshFailure::Transient, EAuthAccountKind::Guest, true), EAuthRecoveryAction::Retry);
	TestEqual(TEXT("삭제 표식이 있어도 비활성은 잠금(새 게스트 금지)"),
		FAuthRules::RecoveryFor(EAuthRefreshFailure::UserDisabled, EAuthAccountKind::Guest, true), EAuthRecoveryAction::Lock);
	return true;
}

// ============================================================================
// 게스트 생성 실패 분류 ― 익명 제공자가 꺼진 프로젝트는 자동 재시도하지 않는다
// ============================================================================

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAuthSignUpFailureClassifyTest, "CGR.Auth.SignUpFailureClassify",
	EAutomationTestFlags::ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FAuthSignUpFailureClassifyTest::RunTest(const FString& Parameters)
{
	TestEqual(TEXT("ADMIN_ONLY_OPERATION = 제공자 꺼짐"),
		FAuthRules::ClassifySignUpFailure(400, TEXT("ADMIN_ONLY_OPERATION")), EAuthSignUpFailure::ProviderDisabled);
	TestEqual(TEXT("OPERATION_NOT_ALLOWED 접두어 = 제공자 꺼짐"),
		FAuthRules::ClassifySignUpFailure(400, TEXT("OPERATION_NOT_ALLOWED : Anonymous user sign-in is disabled for this project.")), EAuthSignUpFailure::ProviderDisabled);
	TestEqual(TEXT("쿼터는 재시도"), FAuthRules::ClassifySignUpFailure(400, TEXT("TOO_MANY_ATTEMPTS_TRY_LATER")), EAuthSignUpFailure::Transient);
	TestEqual(TEXT("전송 실패는 재시도"), FAuthRules::ClassifySignUpFailure(0, TEXT("http transport failure")), EAuthSignUpFailure::Transient);
	TestEqual(TEXT("5xx 는 재시도"), FAuthRules::ClassifySignUpFailure(503, FString()), EAuthSignUpFailure::Transient);
	TestEqual(TEXT("키 문제는 재시도(설정 신호는 로그로)"), FAuthRules::ClassifySignUpFailure(400, TEXT("API_KEY_INVALID")), EAuthSignUpFailure::Transient);
	return true;
}

// ============================================================================
// 토큰 저장소 ― 파일 왕복 · 깨진 파일 = 없음 · 로그에 토큰 없음
// ============================================================================

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAuthTokenStoreRoundTripTest, "CGR.Auth.TokenStoreRoundTrip",
	EAutomationTestFlags::ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FAuthTokenStoreRoundTripTest::RunTest(const FString& Parameters)
{
	const FAuthTokenRecord Record = AuthTestFullRecord();

	// 직렬화 대칭
	FAuthTokenRecord Parsed;
	TestTrue(TEXT("직렬화 → 역직렬화"), FAuthTokenStore::Deserialize(FAuthTokenStore::Serialize(Record), Parsed));
	TestTrue(TEXT("모든 필드가 같은 값으로 돌아온다"), AuthTestRecordsEqual(Record, Parsed));

	FAuthTokenRecord Defaults;
	TestTrue(TEXT("빠진 필드는 기본값"), FAuthTokenStore::Deserialize(TEXT("{\"refreshToken\":\"r\"}"), Defaults));
	TestEqual(TEXT("빠진 필드 ― 토큰만"), Defaults.RefreshToken, FString(TEXT("r")));
	TestFalse(TEXT("빠진 필드 ― 전환 기록 없음"), Defaults.Switch.IsActive());
	TestEqual(TEXT("빠진 필드 ― 새 게스트 표시 없음"), Defaults.GuestOrigin, EAuthGuestOrigin::None);
	TestEqual(TEXT("빠진 필드 ― 게스트 시각 모름"), Defaults.GuestSinceUnix, static_cast<int64>(0));

	FAuthTokenRecord UnknownStage;
	TestTrue(TEXT("모르는 단계도 파싱은 된다"), FAuthTokenStore::Deserialize(
		TEXT("{\"refreshToken\":\"r\",\"switch\":{\"fromPid\":\"A\",\"toPid\":\"B\",\"stage\":\"exploded\"}}"), UnknownStage));
	TestFalse(TEXT("모르는 단계의 전환 기록은 버린다"), UnknownStage.Switch.IsActive());
	TestFalse(TEXT("깨진 JSON 은 false"), FAuthTokenStore::Deserialize(TEXT("{not json"), Parsed));

	// 파일 왕복(실제 저장소 파일과 다른 경로)
	const FString Dir = FPaths::AutomationTransientDir() / TEXT("AuthTokenStoreTest");
	const FString Path = Dir / TEXT("AuthToken.json");
	IFileManager::Get().DeleteDirectory(*Dir, false, true);

	FAuthTokenRecord Missing = Record;
	TestTrue(TEXT("파일 없음은 성공"), FAuthTokenStore::LoadFromFile(Path, Missing));
	TestFalse(TEXT("파일 없음 = 빈 레코드"), Missing.HasToken());

	TestTrue(TEXT("파일 쓰기"), FAuthTokenStore::SaveToFile(Path, Record));
	TestFalse(TEXT("임시 파일이 남지 않는다"), IFileManager::Get().FileExists(*(Path + TEXT(".tmp"))));
	FAuthTokenRecord Loaded;
	TestTrue(TEXT("파일 읽기"), FAuthTokenStore::LoadFromFile(Path, Loaded));
	TestTrue(TEXT("파일 왕복 같은 값"), AuthTestRecordsEqual(Record, Loaded));

	// 덮어쓰기도 한 번에 바뀐다
	FAuthTokenRecord Next = Record;
	Next.RefreshToken = TEXT("AMf-second-token");
	Next.Switch = FAuthSwitchRecord();
	TestTrue(TEXT("덮어쓰기"), FAuthTokenStore::SaveToFile(Path, Next));
	TestTrue(TEXT("덮어쓴 파일 읽기"), FAuthTokenStore::LoadFromFile(Path, Loaded));
	TestTrue(TEXT("덮어쓴 값"), AuthTestRecordsEqual(Next, Loaded));

	// 깨진 파일 = 없음으로 취급
	FFileHelper::SaveStringToFile(TEXT("{\"refreshToken\":"), *Path);
	FAuthTokenRecord Corrupt = Record;
	TestTrue(TEXT("깨진 파일도 읽기는 성공"), FAuthTokenStore::LoadFromFile(Path, Corrupt));
	TestFalse(TEXT("깨진 파일 = 토큰 없음"), Corrupt.HasToken());
	TestFalse(TEXT("깨진 파일 = 전환 기록 없음"), Corrupt.Switch.IsActive());

	TestTrue(TEXT("지우기"), FAuthTokenStore::RemoveFile(Path));
	TestFalse(TEXT("지운 뒤 파일 없음"), IFileManager::Get().FileExists(*Path));
	IFileManager::Get().DeleteDirectory(*Dir, false, true);

	// 로그 문자열에는 토큰·uid 가 들어가지 않는다
	const FString LogText = FAuthTokenStore::DescribeForLog(Record);
	TestFalse(TEXT("로그에 refreshToken 없음"), LogText.Contains(Record.RefreshToken));
	TestFalse(TEXT("로그에 refreshToken 앞부분도 없음"), LogText.Contains(Record.RefreshToken.Left(6)));
	TestFalse(TEXT("로그에 uid 없음"), LogText.Contains(Record.Uid));
	TestFalse(TEXT("로그에 pid 전체 없음(앞 8자만)"), LogText.Contains(Record.LastPid));
	TestTrue(TEXT("로그에 토큰 유무는 있다"), LogText.Contains(TEXT("token=1")));
	return true;
}

// ============================================================================
// 세이브 귀속 (설계 §6.1 표 ― 첫 로드 · 세션 응답 두 시점)
// ============================================================================

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAuthSaveOwnershipTest, "CGR.Auth.SaveOwnership",
	EAutomationTestFlags::ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FAuthSaveOwnershipTest::RunTest(const FString& Parameters)
{
	const FString PidA(TEXT("AAAAAAAAAAAAAAAA"));
	const FString PidB(TEXT("BBBBBBBBBBBBBBBB"));

	// 첫 로드
	TestEqual(TEXT("미완료 전환(백업 받는 중) = 읽지 않는다"), FAuthRules::ResolveFirstLoad(true, PidA, PidA), ESaveOwnerFirstLoad::SkipRead);
	TestEqual(TEXT("표시 없음 = 그대로 읽고 세션 때 표시"), FAuthRules::ResolveFirstLoad(false, FString(), PidA), ESaveOwnerFirstLoad::ReadUnmarked);
	TestEqual(TEXT("표시 없음 · 저장소 비었음"), FAuthRules::ResolveFirstLoad(false, FString(), FString()), ESaveOwnerFirstLoad::ReadUnmarked);
	TestEqual(TEXT("표시 == lastPid = 그대로"), FAuthRules::ResolveFirstLoad(false, PidA, PidA), ESaveOwnerFirstLoad::ReadOwned);
	TestEqual(TEXT("표시 != lastPid = 보류"), FAuthRules::ResolveFirstLoad(false, PidA, PidB), ESaveOwnerFirstLoad::ReadAndHold);
	TestEqual(TEXT("저장소가 비었는데 표시 있음 = 보류"), FAuthRules::ResolveFirstLoad(false, PidA, FString()), ESaveOwnerFirstLoad::ReadAndHold);
	TestEqual(TEXT("대소문자도 다른 계정"), FAuthRules::ResolveFirstLoad(false, TEXT("aaaaaaaaaaaaaaaa"), PidA), ESaveOwnerFirstLoad::ReadAndHold);

	// 세션 응답
	TestEqual(TEXT("표시 없음 = 이 pid 로 표시"), FAuthRules::ResolveAtSession(FString(), PidA, EAuthGuestOrigin::None, false), ESaveOwnerAtSession::Bind);
	TestEqual(TEXT("표시 == pid = 보류 해제"), FAuthRules::ResolveAtSession(PidA, PidA, EAuthGuestOrigin::None, false), ESaveOwnerAtSession::Keep);
	TestEqual(TEXT("새 게스트(토큰 소실) + 옛 표시 = 재표식"), FAuthRules::ResolveAtSession(PidA, PidB, EAuthGuestOrigin::Rebind, false), ESaveOwnerAtSession::Rebind);
	TestEqual(TEXT("새 게스트(계정 삭제) + 옛 표시 = 새 게임"), FAuthRules::ResolveAtSession(PidA, PidB, EAuthGuestOrigin::Fresh, false), ESaveOwnerAtSession::Reset);
	TestEqual(TEXT("삭제 요청 표시가 있으면 재표식하지 않는다"), FAuthRules::ResolveAtSession(PidA, PidB, EAuthGuestOrigin::Rebind, true), ESaveOwnerAtSession::Reset);
	TestEqual(TEXT("그 밖의 불일치 = 다시 시작"), FAuthRules::ResolveAtSession(PidA, PidB, EAuthGuestOrigin::None, false), ESaveOwnerAtSession::Reset);
	TestEqual(TEXT("새 게스트라도 표시가 같으면 그대로"), FAuthRules::ResolveAtSession(PidB, PidB, EAuthGuestOrigin::Rebind, false), ESaveOwnerAtSession::Keep);
	TestEqual(TEXT("새 게스트 + 표시 없음 = 표시"), FAuthRules::ResolveAtSession(FString(), PidB, EAuthGuestOrigin::Fresh, false), ESaveOwnerAtSession::Bind);
	return true;
}

// ============================================================================
// 전환 기록 (설계 §6.4 상태 기계)
// ============================================================================

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAuthSwitchRecordTest, "CGR.Auth.SwitchRecord",
	EAutomationTestFlags::ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FAuthSwitchRecordTest::RunTest(const FString& Parameters)
{
	const FString PidA(TEXT("AAAAAAAAAAAAAAAA"));
	const FString PidB(TEXT("BBBBBBBBBBBBBBBB"));

	// 확인 전에는 아무것도 막지 않고, 확인 없이 정지하지 않는다
	{
		FAuthSwitchFlow Flow;
		TestFalse(TEXT("제안 없이 확인 불가"), Flow.Confirm());
		Flow.Offer(false);
		TestFalse(TEXT("확인 대기 중에는 저장·보고를 막지 않는다"), Flow.SuppressesOutbound());
		TestTrue(TEXT("확인 → ① 정지"), Flow.Confirm());
		TestTrue(TEXT("정지 중 저장·보고·업로드 억제"), Flow.SuppressesOutbound());
		TestFalse(TEXT("정지 중 저장소 쓰기 금지"), Flow.MayWriteStore());
	}

	// ② 실패 = 저장소 불변
	{
		FAuthSwitchFlow Flow;
		Flow.Offer(false);
		Flow.Confirm();
		TestFalse(TEXT("② 실패"), Flow.OnSignedIn(false, false));
		TestEqual(TEXT("② 실패 → 처음으로"), Flow.Phase, EAuthSwitchPhase::Idle);
		TestFalse(TEXT("② 실패 → 저장소 쓰기 없음"), Flow.MayWriteStore());
		TestFalse(TEXT("② 실패 → 억제 해제"), Flow.SuppressesOutbound());
	}

	// 관리자 클레임 = 중단
	{
		FAuthSwitchFlow Flow;
		Flow.Offer(true);
		Flow.Confirm();
		TestFalse(TEXT("관리자 클레임 페이로드는 중단"), Flow.OnSignedIn(true, true));
		TestFalse(TEXT("관리자 → 저장소 쓰기 없음"), Flow.MayWriteStore());
	}

	// ③ 실패 = 저장소 불변
	{
		FAuthSwitchFlow Flow;
		Flow.Offer(false);
		Flow.Confirm();
		TestTrue(TEXT("② 성공"), Flow.OnSignedIn(true, false));
		TestTrue(TEXT("② 뒤에도 억제"), Flow.SuppressesOutbound());
		TestFalse(TEXT("② 뒤에도 저장소 쓰기 금지(B 토큰은 메모리에만)"), Flow.MayWriteStore());
		TestFalse(TEXT("③ 실패(403·네트워크)"), Flow.OnSession(false));
		TestFalse(TEXT("③ 실패 → 저장소 쓰기 없음"), Flow.MayWriteStore());
		TestEqual(TEXT("③ 실패 → 처음으로"), Flow.Phase, EAuthSwitchPhase::Idle);
	}

	// ③ 200 → ④ 단일 쓰기
	{
		FAuthSwitchFlow Flow;
		Flow.Offer(false);
		Flow.Confirm();
		Flow.OnSignedIn(true, false);
		TestTrue(TEXT("③ 200"), Flow.OnSession(true));
		TestTrue(TEXT("④ 저장소 쓰기 허용"), Flow.MayWriteStore());
		TestTrue(TEXT("④ 뒤에도 억제(떠나는 계정 진행을 보내지 않는다)"), Flow.SuppressesOutbound());
		Flow.Finish();
		TestEqual(TEXT("⑥"), Flow.Phase, EAuthSwitchPhase::Finished);
		TestTrue(TEXT("⑥ 에서도 억제"), Flow.SuppressesOutbound());

		FAuthTokenRecord Current;
		Current.RefreshToken = TEXT("refresh-A");
		Current.Uid = TEXT("uid-A");
		Current.LastPid = PidA;
		Current.Provider = TEXT("anonymous");
		Current.GuestOrigin = EAuthGuestOrigin::Rebind;
		FAuthTokenGrant Grant;
		Grant.RefreshToken = TEXT("refresh-B");
		Grant.Uid = TEXT("uid-B");
		FAuthSessionInfo Session;
		Session.Pid = PidB;
		Session.Provider = TEXT("google.com");
		const FAuthTokenRecord Commit = FAuthRules::BuildSwitchCommit(Current, Grant, Session, PidA);
		TestEqual(TEXT("④ 토큰 = B"), Commit.RefreshToken, FString(TEXT("refresh-B")));
		TestEqual(TEXT("④ uid = B"), Commit.Uid, FString(TEXT("uid-B")));
		TestEqual(TEXT("④ lastPid = B"), Commit.LastPid, PidB);
		TestEqual(TEXT("④ provider = B"), Commit.Provider, FString(TEXT("google.com")));
		TestEqual(TEXT("④ 전환 기록 from"), Commit.Switch.FromPid, PidA);
		TestEqual(TEXT("④ 전환 기록 to"), Commit.Switch.ToPid, PidB);
		TestEqual(TEXT("④ 전환 기록 단계"), Commit.Switch.Stage, EAuthSwitchStage::Downloading);
		TestEqual(TEXT("④ 새 게스트 표시는 지운다"), Commit.GuestOrigin, EAuthGuestOrigin::None);
		TestEqual(TEXT("④ 원본은 그대로"), Current.RefreshToken, FString(TEXT("refresh-A")));

		// 한 레코드라 저장소 왕복도 한 번이다
		FAuthTokenRecord RoundTrip;
		TestTrue(TEXT("④ 레코드 직렬화"), FAuthTokenStore::Deserialize(FAuthTokenStore::Serialize(Commit), RoundTrip));
		TestTrue(TEXT("④ 토큰과 전환 기록이 같이 돌아온다"), RoundTrip.RefreshToken == Commit.RefreshToken && RoundTrip.Switch.IsActive());
	}

	// 각 단계에서 재시작했을 때 다음 동작
	FAuthSwitchRecord Record;
	Record.FromPid = PidA;
	Record.ToPid = PidB;
	TestEqual(TEXT("기록 없음"), FAuthRules::ResolveSwitchAtBoot(FAuthSwitchRecord(), PidB, false, true, PidA), EAuthSwitchBootAction::None);

	Record.Stage = EAuthSwitchStage::Downloading;
	TestEqual(TEXT("downloading → 슬롯 읽지 않고 ⑤ 부터"), FAuthRules::ResolveSwitchAtBoot(Record, PidB, false, true, PidA), EAuthSwitchBootAction::ResumeDownload);
	TestEqual(TEXT("대상 != lastPid → 버림"), FAuthRules::ResolveSwitchAtBoot(Record, PidA, false, true, PidA), EAuthSwitchBootAction::Discard);

	Record.Stage = EAuthSwitchStage::Staged;
	TestEqual(TEXT("staged + _restore 있음 → 갈아 끼움"), FAuthRules::ResolveSwitchAtBoot(Record, PidB, true, true, PidA), EAuthSwitchBootAction::ApplyStaged);
	TestEqual(TEXT("staged + 슬롯 없음 + _restore 있음 → 갈아 끼움"), FAuthRules::ResolveSwitchAtBoot(Record, PidB, true, false, FString()), EAuthSwitchBootAction::ApplyStaged);
	TestEqual(TEXT("staged + _restore 없음 → 이미 적용(첫 저장 전에 죽음)"), FAuthRules::ResolveSwitchAtBoot(Record, PidB, false, true, PidB), EAuthSwitchBootAction::AlreadyApplied);

	Record.Stage = EAuthSwitchStage::Fresh;
	TestEqual(TEXT("fresh + 떠난 계정 슬롯 → 비키고 새 게임"), FAuthRules::ResolveSwitchAtBoot(Record, PidB, false, true, PidA), EAuthSwitchBootAction::ApplyFresh);
	TestEqual(TEXT("fresh + 슬롯 없음 → 새 게임"), FAuthRules::ResolveSwitchAtBoot(Record, PidB, false, false, FString()), EAuthSwitchBootAction::ApplyFresh);
	TestEqual(TEXT("fresh + 새 계정 표시 슬롯 → 이미 적용(_prev 를 덮지 않는다)"), FAuthRules::ResolveSwitchAtBoot(Record, PidB, false, true, PidB), EAuthSwitchBootAction::AlreadyApplied);

	// 같은 계정의 클라우드 진행 불러오기(설계 §6.3 [불러오기]) ― ②·③ 없이 ④ 이후와 같은 절차
	{
		FAuthSwitchFlow Flow;
		TestTrue(TEXT("복원 시작"), Flow.BeginRestore());
		TestTrue(TEXT("복원 = 같은 계정 표시"), Flow.bSamePidRestore);
		TestEqual(TEXT("복원은 ④ 이후로 들어간다"), Flow.Phase, EAuthSwitchPhase::Committed);
		TestTrue(TEXT("복원 중 저장·보고·업로드 억제"), Flow.SuppressesOutbound());
		TestFalse(TEXT("진행 중에는 다시 시작하지 않는다"), Flow.BeginRestore());
		Flow.Finish();
		TestEqual(TEXT("복원 ⑥"), Flow.Phase, EAuthSwitchPhase::Finished);
		Flow.Reset();
		TestFalse(TEXT("되돌리면 같은 계정 표시도 지운다"), Flow.bSamePidRestore);

		FAuthSwitchFlow Busy;
		Busy.Offer(false);
		TestFalse(TEXT("전환 확인 대기 중에는 복원을 시작하지 않는다"), Busy.BeginRestore());

		FAuthTokenRecord Current;
		Current.RefreshToken = TEXT("refresh-B");
		Current.Uid = TEXT("uid-B");
		Current.LastPid = PidB;
		Current.Provider = TEXT("google.com");
		const FAuthTokenRecord Commit = FAuthRules::BuildRestoreCommit(Current, PidB);
		TestEqual(TEXT("복원 기록 ― 토큰 그대로"), Commit.RefreshToken, Current.RefreshToken);
		TestEqual(TEXT("복원 기록 from = to = 지금 pid"), Commit.Switch.FromPid, PidB);
		TestEqual(TEXT("복원 기록 to"), Commit.Switch.ToPid, PidB);
		TestEqual(TEXT("복원 기록 단계 = downloading"), Commit.Switch.Stage, EAuthSwitchStage::Downloading);

		TestEqual(TEXT("복원 downloading → 슬롯 읽지 않고 ⑤ 부터"),
			FAuthRules::ResolveSwitchAtBoot(Commit.Switch, PidB, false, true, PidB), EAuthSwitchBootAction::ResumeDownload);
		FAuthSwitchRecord Staged = Commit.Switch;
		Staged.Stage = EAuthSwitchStage::Staged;
		TestEqual(TEXT("복원 staged → 갈아 끼움(이 기기 진행은 _prev)"),
			FAuthRules::ResolveSwitchAtBoot(Staged, PidB, true, true, PidB), EAuthSwitchBootAction::ApplyStaged);
	}
	return true;
}

// ============================================================================
// 표시 이름 사전 검사 (설계 §4.1 ― 서버 checkDisplayName 과 같은 공유 픽스처)
// ============================================================================

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FProfileNamePrecheckTest, "CGR.Profile.NamePrecheck",
	EAutomationTestFlags::ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FProfileNamePrecheckTest::RunTest(const FString& Parameters)
{
	// 서버 node --test(displaynameparity.test.ts)와 같은 파일 ― 한쪽 규칙만 바뀌면 다른 쪽이 깨진다
	const FString Dir = FPaths::ConvertRelativePathToFull(FPaths::ProjectDir() / TEXT("firebase-chat-server/src/test/fixtures/displayName"));
	TArray<FString> Files;
	IFileManager::Get().FindFiles(Files, *(Dir / TEXT("*.json")), /*Files=*/true, /*Directories=*/false);
	Files.Sort();
	if (!TestTrue(*FString::Printf(TEXT("공유 픽스처 4종이 있다(%s)"), *Dir), Files.Num() >= 4))
	{
		return false;
	}

	TSet<FString> SeenExpect;
	int32 CaseCount = 0;
	for (const FString& File : Files)
	{
		FString Json;
		if (!TestTrue(*FString::Printf(TEXT("%s 읽기"), *File), FFileHelper::LoadFileToString(Json, *(Dir / File))))
		{
			continue;
		}
		const TSharedPtr<FJsonObject> Root = AuthTestParseJson(Json);
		if (!TestTrue(*FString::Printf(TEXT("%s JSON"), *File), Root.IsValid()))
		{
			continue;
		}
		FString Expect;
		Root->TryGetStringField(TEXT("expect"), Expect);
		const EDisplayNameReject Expected = Expect == TEXT("ok") ? EDisplayNameReject::None : FAuthRules::DisplayNameRejectFromReason(Expect);
		TestTrue(*FString::Printf(TEXT("%s expect 를 안다(%s)"), *File, *Expect), Expect == TEXT("ok") || Expected != EDisplayNameReject::None);
		SeenExpect.Add(Expect);

		const TArray<TSharedPtr<FJsonValue>>* Cases = nullptr;
		if (!TestTrue(*FString::Printf(TEXT("%s cases"), *File), Root->TryGetArrayField(TEXT("cases"), Cases) && Cases != nullptr))
		{
			continue;
		}
		for (int32 Index = 0; Index < Cases->Num(); ++Index)
		{
			const TSharedPtr<FJsonValue>& Value = (*Cases)[Index];
			const TSharedPtr<FJsonObject>* CaseObject = nullptr;
			if (!Value.IsValid() || !Value->TryGetObject(CaseObject) || !CaseObject || !CaseObject->IsValid())
			{
				AddError(FString::Printf(TEXT("%s #%d 는 객체가 아니다"), *File, Index));
				continue;
			}
			FString Input;
			FString ExpectedNormalized;
			(*CaseObject)->TryGetStringField(TEXT("input"), Input);
			(*CaseObject)->TryGetStringField(TEXT("normalized"), ExpectedNormalized);

			FString Normalized;
			const EDisplayNameReject Reject = FAuthRules::PrecheckDisplayName(Input, Normalized);
			TestEqual(*FString::Printf(TEXT("%s #%d 결과(%s)"), *File, Index, FAuthRules::LexDisplayNameReject(Reject)), Reject, Expected);
			TestEqual(*FString::Printf(TEXT("%s #%d 정리 결과"), *File, Index), Normalized, ExpectedNormalized);
			++CaseCount;
		}
	}
	TestEqual(TEXT("결과 종류마다 픽스처 하나(ok·length·chars·reserved)"), SeenExpect.Num(), 4);
	TestTrue(TEXT("케이스를 돌았다"), CaseCount > 0);

	// 서버 NAME_INVALID 봉투 reason ↔ 사유
	TestEqual(TEXT("reason length"), FAuthRules::DisplayNameRejectFromReason(TEXT("length")), EDisplayNameReject::Length);
	TestEqual(TEXT("reason chars"), FAuthRules::DisplayNameRejectFromReason(TEXT("chars")), EDisplayNameReject::Chars);
	TestEqual(TEXT("reason reserved"), FAuthRules::DisplayNameRejectFromReason(TEXT("reserved")), EDisplayNameReject::Reserved);
	TestEqual(TEXT("모르는 reason"), FAuthRules::DisplayNameRejectFromReason(TEXT("profanity")), EDisplayNameReject::None);
	for (const EDisplayNameReject Reject : { EDisplayNameReject::Length, EDisplayNameReject::Chars, EDisplayNameReject::Reserved })
	{
		TestFalse(*FString::Printf(TEXT("사유 안내 문구가 있다(%s)"), FAuthRules::LexDisplayNameReject(Reject)), FAuthRules::DisplayNameRejectText(Reject).IsEmpty());
		TestEqual(TEXT("사유 왕복"), FAuthRules::DisplayNameRejectFromReason(FAuthRules::LexDisplayNameReject(Reject)), Reject);
	}

	// 코드포인트 ― 서로게이트 쌍은 한 글자
	TestEqual(TEXT("이모지 1개 = 1 코드포인트"), FAuthRules::CountCodepoints(FString(TEXT("\U0001F600"))), 1);
	TestEqual(TEXT("한글 3자 = 3"), FAuthRules::CountCodepoints(FString(TEXT("가나다"))), 3);
	TestEqual(TEXT("빈 문자열 = 0"), FAuthRules::CountCodepoints(FString()), 0);
	return true;
}

// ============================================================================
// 계정 삭제 (설계 §7) ― 응답 분류 · 세션 시점의 미완료 판정
// ============================================================================

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAuthAccountDeletionTest, "CGR.Auth.AccountDeletion",
	EAutomationTestFlags::ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FAuthAccountDeletionTest::RunTest(const FString& Parameters)
{
	TestEqual(TEXT("200 = 삭제됨"), FAuthRules::ClassifyAccountDeleteResponse(200, true, FString()), EAccountDeleteOutcome::Deleted);
	TestEqual(TEXT("400 확인 문자열 = 거절(지우지 않았다)"), FAuthRules::ClassifyAccountDeleteResponse(400, false, TEXT("BAD_REQUEST")), EAccountDeleteOutcome::Rejected);
	TestEqual(TEXT("403 빌드 게이트·주인 아님 = 거절"), FAuthRules::ClassifyAccountDeleteResponse(403, false, TEXT("FORBIDDEN")), EAccountDeleteOutcome::Rejected);
	for (const int32 Status : { 0, 401, 408, 429, 500, 503 })
	{
		TestEqual(*FString::Printf(TEXT("HTTP %d = 모름(표식을 남기고 다시)"), Status),
			FAuthRules::ClassifyAccountDeleteResponse(Status, false, TEXT("INTERNAL")), EAccountDeleteOutcome::Retryable);
	}
	TestEqual(TEXT("봉투 ok 가 아닌 200 은 성공으로 보지 않는다"), FAuthRules::ClassifyAccountDeleteResponse(200, false, FString()), EAccountDeleteOutcome::Retryable);
	TestEqual(TEXT("로그 분류"), FString(FAuthRules::LexAccountDeleteOutcome(EAccountDeleteOutcome::Rejected)), FString(TEXT("rejected")));

	const FString PidA(TEXT("AAAAAAAAAAAAAAAA"));
	const FString PidB(TEXT("BBBBBBBBBBBBBBBB"));
	TestTrue(TEXT("표식 + 같은 계정 세션 = 삭제가 일어나지 않았다"),
		FAuthRules::IsDeletionIncompleteAtSession(true, EAuthGuestOrigin::None, PidA, PidA));
	TestFalse(TEXT("표식 + 삭제 뒤 새 게스트 = 정상(표식만 지운다)"),
		FAuthRules::IsDeletionIncompleteAtSession(true, EAuthGuestOrigin::Fresh, PidA, PidB));
	TestFalse(TEXT("표식 없음 = 해당 없음"), FAuthRules::IsDeletionIncompleteAtSession(false, EAuthGuestOrigin::None, PidA, PidA));
	TestFalse(TEXT("저장소에 앞 계정이 없으면 판단하지 않는다"), FAuthRules::IsDeletionIncompleteAtSession(true, EAuthGuestOrigin::None, FString(), PidA));
	TestFalse(TEXT("다른 pid 로 열렸으면 그 계정 일이 아니다"), FAuthRules::IsDeletionIncompleteAtSession(true, EAuthGuestOrigin::None, PidA, PidB));

	// 삭제가 끝난 뒤의 세이브 귀속 ― 표식이 있으면 옛 진행을 새 계정에 재표식하지 않는다(새 게임)
	TestEqual(TEXT("삭제 뒤 새 게스트 + 옛 세이브 = 다시 시작(재표식 안 함)"),
		FAuthRules::ResolveAtSession(PidA, PidB, EAuthGuestOrigin::Fresh, true), ESaveOwnerAtSession::Reset);
	TestEqual(TEXT("삭제 뒤 새 게스트 + 세이브 없음 = 표시"),
		FAuthRules::ResolveAtSession(FString(), PidB, EAuthGuestOrigin::Fresh, true), ESaveOwnerAtSession::Bind);
	return true;
}

// ============================================================================
// 화면 판단 ― 전환 경고 · 연결 유도 배너 · 연결 상태
// ============================================================================

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAuthScreenRulesTest, "CGR.Auth.ScreenRules",
	EAutomationTestFlags::ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FAuthScreenRulesTest::RunTest(const FString& Parameters)
{
	// 설계 §3.4 ― Google 계정의 진행은 클라우드 백업이 있을 때만 「이 Google 계정에 남아 있습니다」
	TestEqual(TEXT("게스트 = 사라지고 되돌릴 수 없다"), FAuthRules::SwitchWarningFor(false, true), EAuthSwitchWarning::GuestProgressLost);
	TestEqual(TEXT("게스트는 백업과 무관"), FAuthRules::SwitchWarningFor(false, false), EAuthSwitchWarning::GuestProgressLost);
	TestEqual(TEXT("Google + 백업 = 남아 있다"), FAuthRules::SwitchWarningFor(true, true), EAuthSwitchWarning::GoogleProgressKept);
	TestEqual(TEXT("Google + 백업 없음 = 사라진다"), FAuthRules::SwitchWarningFor(true, false), EAuthSwitchWarning::GoogleNotBackedUp);

	// 원본 Q13 ― 첫 실행 3일 안의 게스트
	const int64 Now = 1763400000LL;
	TestTrue(TEXT("게스트 1시간 = 배너"), FAuthRules::ShouldOfferLinkBanner(EAuthAccountKind::Guest, true, Now - 3600, Now));
	TestTrue(TEXT("게스트 3일 직전 = 배너"), FAuthRules::ShouldOfferLinkBanner(EAuthAccountKind::Guest, true, Now - FAuthRules::LinkBannerWindowSeconds + 1, Now));
	TestFalse(TEXT("게스트 3일 = 끝"), FAuthRules::ShouldOfferLinkBanner(EAuthAccountKind::Guest, true, Now - FAuthRules::LinkBannerWindowSeconds, Now));
	TestFalse(TEXT("Google 계정 = 없음"), FAuthRules::ShouldOfferLinkBanner(EAuthAccountKind::Google, true, Now - 60, Now));
	TestFalse(TEXT("Google 미지원(Windows·iOS) = 없음"), FAuthRules::ShouldOfferLinkBanner(EAuthAccountKind::Guest, false, Now - 60, Now));
	TestFalse(TEXT("만든 시각 모름 = 없음"), FAuthRules::ShouldOfferLinkBanner(EAuthAccountKind::Guest, true, 0, Now));
	TestFalse(TEXT("기기 시각이 거꾸로 = 없음"), FAuthRules::ShouldOfferLinkBanner(EAuthAccountKind::Guest, true, Now + 600, Now));

	// 연결 상태 우선순위
	FAuthConnectionInputs In;
	TestEqual(TEXT("아무것도 없음 = 연결 중"), FAuthRules::ResolveConnectionState(In), EAuthConnectionState::Connecting);
	In.bFailureLocked = true;
	TestEqual(TEXT("실패 잠금 = 다시 시도 대기"), FAuthRules::ResolveConnectionState(In), EAuthConnectionState::Retrying);
	In.bReady = true;
	TestEqual(TEXT("준비가 실패 잠금보다 먼저"), FAuthRules::ResolveConnectionState(In), EAuthConnectionState::Ready);
	In.bGuestProviderDisabled = true;
	TestEqual(TEXT("새 계정 불가"), FAuthRules::ResolveConnectionState(In), EAuthConnectionState::GuestUnavailable);
	In.bAwaitingGoogleRelogin = true;
	TestEqual(TEXT("Google 재로그인"), FAuthRules::ResolveConnectionState(In), EAuthConnectionState::GoogleRelogin);
	In.bBanned = true;
	TestEqual(TEXT("차단"), FAuthRules::ResolveConnectionState(In), EAuthConnectionState::Banned);
	In.bHalted = true;
	TestEqual(TEXT("다시 시작 대기가 차단보다 먼저"), FAuthRules::ResolveConnectionState(In), EAuthConnectionState::RestartPending);
	In.bLocal = true;
	TestEqual(TEXT("로컬 개발 모드가 가장 먼저"), FAuthRules::ResolveConnectionState(In), EAuthConnectionState::Local);
	TestEqual(TEXT("로그 이름"), FString(FAuthRules::LexConnectionState(EAuthConnectionState::GuestUnavailable)), FString(TEXT("guest-unavailable")));
	return true;
}


#endif
