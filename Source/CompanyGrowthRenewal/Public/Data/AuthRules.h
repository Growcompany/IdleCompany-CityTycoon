// Fill out your copyright notice in the Description page of Project Settings.

#pragma once

#include "CoreMinimal.h"

class FJsonObject;

/** 계정 종류 ― 세션 응답의 provider(서버 저장값)를 따른다. 토큰의 sign_in_provider 로 판단하지 않는다(연결 전 게스트 토큰이 연결 뒤에도 살아 있다) */
enum class EAuthAccountKind : uint8
{
	None,
	Guest,
	Google,
};

/** 갱신(securetoken) 실패 분류 (설계 §3.5). 확정 3종 밖의 응답은 전부 일시 장애다 */
enum class EAuthRefreshFailure : uint8
{
	Transient,
	TokenInvalid,
	UserNotFound,
	UserDisabled,
};

/** 갱신 실패에 계정 종류별로 할 일 (설계 §3.5 표) */
enum class EAuthRecoveryAction : uint8
{
	/** 일시 장애 ― 같은 토큰으로 다시 시도하고 새 계정을 만들지 않는다 */
	Retry,
	/** 게스트 토큰이 죽었다 ― 새 게스트를 만들고 세이브를 새 pid 로 재표식한다 */
	NewGuestRebind,
	/** 계정이 삭제됐다 ― 새 게스트 + 새 게임(삭제한 진행을 새 계정으로 옮기지 않는다) */
	NewGuestFresh,
	/** Google 계정 토큰이 죽었다 ― Google 로 다시 로그인한다(새 게스트를 자동으로 만들지 않는다) */
	GoogleRelogin,
	/** 비활성 계정 ― 차단과 같은 영구 잠금(새 게스트를 만들면 차단 회피 경로가 된다) */
	Lock,
	/** 삭제를 요청한 계정의 토큰이 죽었다 = 삭제가 끝났다 ― 로컬 진행을 지우고 다시 시작(새 게스트는 다음 실행) */
	FinishDeletion,
};

/** 표시 이름 규칙 위반 (설계 §4.1 ― 서버 `checkDisplayName` 의 reason 과 같다, 판정 순서 길이 → 문자 → 예약어) */
enum class EDisplayNameReject : uint8
{
	None,
	Length,
	Chars,
	Reserved,
};

/** `POST /account/delete` 응답 분류 (설계 §7) */
enum class EAccountDeleteOutcome : uint8
{
	/** 끝까지 지웠다(이미 지워진 계정의 재요청 포함) */
	Deleted,
	/** 전송 실패·401·429·5xx·점검 ― 서버가 지웠는지 모른다. 삭제 표식을 남겨 다음 갱신이 판정한다 */
	Retryable,
	/** 400·403(빌드 게이트·주인 아님) ― 지우지 않았다. 삭제 표식을 지운다 */
	Rejected,
};

/** 전환 첫 확인 창의 경고 종류 (설계 §3.4 표) */
enum class EAuthSwitchWarning : uint8
{
	/** 게스트 → 다른 계정: 이 기기 진행은 사라지고 되돌릴 수 없다 */
	GuestProgressLost,
	/** Google(클라우드 백업 있음) → 다른 계정: 진행은 이 Google 계정에 남아 다시 불러올 수 있다 */
	GoogleProgressKept,
	/** Google(백업 없음·충돌·막힘) → 다른 계정: 아직 백업되지 않은 진행은 사라진다 */
	GoogleNotBackedUp,
};

/** 서버 연결 상태 ― 설정 탭 계정 칩·안내 문구의 입력 */
enum class EAuthConnectionState : uint8
{
	/** 로컬 개발 모드·격리 캡처 ― 서버를 쓰지 않는다 */
	Local,
	/** 로그인·세션 진행 중 */
	Connecting,
	Ready,
	/** 연속 실패·백오프 잠금 ― 포그라운드 복귀 때 다시 시도한다 */
	Retrying,
	/** 이 프로젝트에서 새 계정(익명)을 만들 수 없다 */
	GuestUnavailable,
	/** Google 로그인이 만료돼 다시 로그인을 기다린다 */
	GoogleRelogin,
	Banned,
	/** 다시 시작만 남았다(계정 전환·세이브 주인 변경·계정 삭제 완료) */
	RestartPending,
};

struct COMPANYGROWTHRENEWAL_API FAuthConnectionInputs
{
	bool bLocal = false;
	bool bHalted = false;
	bool bBanned = false;
	bool bAwaitingGoogleRelogin = false;
	bool bGuestProviderDisabled = false;
	bool bReady = false;
	bool bFailureLocked = false;
};

/** 게스트 생성(accounts:signUp) 실패 분류 */
enum class EAuthSignUpFailure : uint8
{
	/** 재시도 대상(전송 실패·쿼터·5xx·모르는 오류) */
	Transient,
	/** 프로젝트에서 익명 로그인이 꺼져 있다(ADMIN_ONLY_OPERATION · OPERATION_NOT_ALLOWED) ― 자동 재시도 없이 안내만 */
	ProviderDisabled,
};

/** 이번 부팅이 새 게스트를 만든 이유 ― 첫 세션 응답의 세이브 귀속 판정 입력 (설계 §6.1) */
enum class EAuthGuestOrigin : uint8
{
	None,
	/** 토큰 없음·토큰 무효 ― 같은 사람의 진행을 새 pid 로 재표식한다 */
	Rebind,
	/** 계정 삭제 ― 진행을 옮기지 않는다 */
	Fresh,
};

/** 계정 전환 기록 단계 (설계 §6.4) */
enum class EAuthSwitchStage : uint8
{
	None,
	/** 저장소에 B 를 썼고 백업을 아직 받지 못했다 ― 다음 부팅은 슬롯을 읽지 않고 인증 뒤 백업 받기부터 다시 한다 */
	Downloading,
	/** `<슬롯>_restore` 에 백업을 받아 두었다 ― 다음 부팅이 슬롯을 갈아 끼운다 */
	Staged,
	/** 백업이 없다 ― 다음 부팅이 슬롯을 `_prev` 로 비키고 새 게임 */
	Fresh,
};

struct COMPANYGROWTHRENEWAL_API FAuthSwitchRecord
{
	FString FromPid;
	FString ToPid;
	EAuthSwitchStage Stage = EAuthSwitchStage::None;
	/** Staged 일 때 받은 백업의 세대 ― 복원한 세이브의 CloudBaseGeneration 이 된다 */
	int64 Generation = 0;

	bool IsActive() const { return Stage != EAuthSwitchStage::None && !ToPid.IsEmpty(); }
};

/**
 * 토큰 저장소 1건 (설계 §3.5). 필드 묶음은 항상 한 번의 쓰기로 같이 바뀐다 ―
 * 토큰만 바뀌고 전환 기록이 빠진 상태가 생기면 다음 부팅이 다른 계정의 진행을 이 계정에 붙인다.
 * idToken 은 담지 않는다(메모리, 1시간).
 */
struct COMPANYGROWTHRENEWAL_API FAuthTokenRecord
{
	FString RefreshToken;
	FString Uid;
	FString LastPid;
	/** 서버 저장값 `anonymous` | `google.com` */
	FString Provider;
	FAuthSwitchRecord Switch;
	/** 계정 삭제 요청을 보냈다(설계 §7) ― 응답 없이 계정이 사라졌으면 세이브를 새 계정에 옮기지 않는다 */
	bool bDeletionPending = false;
	/** 새 게스트를 만든 뒤 첫 세션 응답이 아직 세이브 귀속을 판정하지 않았다 ― 그 사이 앱이 죽어도 판정 근거가 남는다 */
	EAuthGuestOrigin GuestOrigin = EAuthGuestOrigin::None;
	/** 이 기기에서 게스트 계정을 만든 시각(unix초, 모르면 0) ― 연결 유도 배너의 「첫 실행 3일」 기준 */
	int64 GuestSinceUnix = 0;

	bool HasToken() const { return !RefreshToken.IsEmpty(); }
};

/** Identity Toolkit · securetoken 응답에서 꺼낸 토큰 */
struct COMPANYGROWTHRENEWAL_API FAuthTokenGrant
{
	FString IdToken;
	FString RefreshToken;
	FString Uid;
	int64 ExpiresInSeconds = 3600;
};

enum class EAuthIdpOutcome : uint8
{
	/** 로그인(또는 연결) 성공 ― 토큰이 있다 */
	Signed,
	/** 이 Google 계정은 이미 다른 Firebase 사용자에 연결돼 있다(400 또는 200 + errorMessage) */
	AlreadyLinked,
	Failed,
};

struct COMPANYGROWTHRENEWAL_API FAuthIdpResult
{
	EAuthIdpOutcome Outcome = EAuthIdpOutcome::Failed;
	FAuthTokenGrant Grant;
	bool bIsNewUser = false;
	/** 실패 사유의 대문자 코드(예: FEDERATED_USER_ID_ALREADY_LINKED, INVALID_IDP_RESPONSE) */
	FString ErrorCode;
};

/** `POST /auth/session` 응답 (설계 §3.3, 봉투 최상위 필드) */
struct COMPANYGROWTHRENEWAL_API FAuthSessionInfo
{
	FString Pid;
	FString DisplayName;
	FString Provider;
	bool bIsNew = false;
	bool bClaimsUpdated = false;
};

/** 첫 로드(USaveLoadManager::Initialize) 시점의 세이브 귀속 판정 (설계 §6.1 표 위 4행) */
enum class ESaveOwnerFirstLoad : uint8
{
	/** 미완료 전환(백업 받는 중) ― 슬롯을 읽지 않고 저장을 막는다 */
	SkipRead,
	/** 표시 없음 ― 그대로 읽고 세션 응답 때 그 pid 로 표시한다 */
	ReadUnmarked,
	/** 표시가 마지막 계정과 같다 ― 그대로 */
	ReadOwned,
	/** 다른 계정 표시 ― 그대로 읽되 저장·서버 보고를 세션 응답까지 보류한다 */
	ReadAndHold,
};

/** 세션 응답 시점의 세이브 귀속 판정 (설계 §6.1 표 아래 3행) */
enum class ESaveOwnerAtSession : uint8
{
	/** 표시가 이 pid 와 같다 */
	Keep,
	/** 표시가 없다 ― 이 pid 로 표시한다 */
	Bind,
	/** 새로 만든 게스트이고 세이브는 옛 계정 표시 ― 진행을 유지하고 새 pid 로 재표시한다 */
	Rebind,
	/** 남의 진행이다 ― 저장·보고를 멈추고 전환 기록(Fresh)을 남겨 다시 시작한다 */
	Reset,
};

/** 다음 부팅이 전환 기록을 보고 할 일 (설계 §6.4 「다음 부팅」) */
enum class EAuthSwitchBootAction : uint8
{
	None,
	/** 기록의 toPid 가 저장소의 lastPid 와 다르다(한 번의 쓰기로는 생길 수 없는 상태) ― 기록을 버린다 */
	Discard,
	/** 백업을 아직 못 받았다 ― 슬롯을 읽지 않고 인증 뒤 ⑤ 부터 */
	ResumeDownload,
	/** `<슬롯>` → `<슬롯>_prev`, `<슬롯>_restore` → `<슬롯>` */
	ApplyStaged,
	/** `<슬롯>` → `<슬롯>_prev`, 새 게임 */
	ApplyFresh,
	/** 이전 부팅이 이미 갈아 끼웠다(첫 저장 전에 앱이 죽었다) ― 슬롯을 그대로 쓰고 기록만 마저 지운다 */
	AlreadyApplied,
};

/** 진행 중인 계정 전환의 단계 (설계 §6.4 ①~⑥) */
enum class EAuthSwitchPhase : uint8
{
	Idle,
	/** 이 Google 계정은 다른 플레이어다 ― 첫 확인 창 대기 */
	AwaitingConfirm,
	/** ① 정지 ― 저장·보고·업로드 억제. 저장소는 아직 A */
	Frozen,
	/** ② B 토큰을 메모리에만 받았다 */
	SignedIn,
	/** ④ B 와 전환 기록을 저장소에 한 번에 썼다 ― 여기서부터 되돌릴 수 없다 */
	Committed,
	/** ⑥ 다시 시작 창 */
	Finished,
};

/**
 * 계정 전환 상태 기계 ― 저장소 쓰기는 B 의 세션이 200 일 때 한 번뿐이고, 그 전 실패는 저장소를 건드리지 않는다.
 * 관리자 클레임이 실린 B 토큰은 저장소에 닿기 전에 버린다(운영자 refreshToken 이 게임 기기에 남지 않게).
 */
struct COMPANYGROWTHRENEWAL_API FAuthSwitchFlow
{
	EAuthSwitchPhase Phase = EAuthSwitchPhase::Idle;
	/** 첫 확인 창의 경고 문구를 고르는 기준(지금 계정이 Google 이었나) */
	bool bFromGoogle = false;
	/** 같은 계정의 클라우드 진행 불러오기(설계 §6.3 [불러오기]) ― 계정은 그대로, ⑤ 부터 같은 절차 */
	bool bSamePidRestore = false;

	void Offer(bool bInFromGoogle);
	/** 같은 계정 복원 시작 ― 저장소에 전환 기록(같은 pid, Downloading)을 쓴 뒤 바로 ④ 이후 단계로 간다. 진행 중이면 false */
	bool BeginRestore();
	/** 첫 확인 창 확인 → ① 정지. 대기 중이 아니면 false */
	bool Confirm();
	/** ② 결과. 실패·관리자 클레임이면 중단(저장소 불변) */
	bool OnSignedIn(bool bOk, bool bAdminClaim);
	/** ③ 결과. 200 일 때만 ④ 로 간다 */
	bool OnSession(bool bOk);
	void Finish();
	void Reset();

	bool IsBusy() const { return Phase != EAuthSwitchPhase::Idle; }
	/** 저장·랭킹 보고·도시 업로드·세션 tick·저널 전송·클라우드 업로드를 막아야 하는 구간 */
	bool SuppressesOutbound() const;
	/** 저장소 쓰기가 허용된 구간(④ 이후) */
	bool MayWriteStore() const { return Phase == EAuthSwitchPhase::Committed || Phase == EAuthSwitchPhase::Finished; }
};

/**
 * Firebase 인증 순수 규칙 (설계 §3·§4.1·§6.1·§6.4·§7, 자동화 `CGR.Auth.*` · `CGR.Profile.NamePrecheck`).
 * 응답 파싱 · 갱신/가입 실패 분류 · 세이브 귀속 · 전환 기록 해석 · 표시 이름 사전 검사 · 계정 삭제 분류 · 화면 판단.
 * HTTP·저장소를 만지지 않는다. 백업 코덱·메타는 `FCloudSaveRules`.
 */
struct COMPANYGROWTHRENEWAL_API FAuthRules
{
	static const TCHAR* ProviderAnonymous() { return TEXT("anonymous"); }
	static const TCHAR* ProviderGoogle() { return TEXT("google.com"); }

	static EAuthAccountKind AccountKindFromProvider(const FString& Provider);
	static const TCHAR* LexAccountKind(EAuthAccountKind Kind);
	static const TCHAR* LexRefreshFailure(EAuthRefreshFailure Failure);
	static const TCHAR* LexSwitchStage(EAuthSwitchStage Stage);
	static EAuthSwitchStage SwitchStageFromString(const FString& Value);
	static const TCHAR* LexGuestOrigin(EAuthGuestOrigin Origin);
	static EAuthGuestOrigin GuestOriginFromString(const FString& Value);

	/** Google 오류 문자열(`TOKEN_EXPIRED : …`)의 앞 대문자 코드. 없으면 빈 문자열 */
	static FString ErrorCodeOf(const FString& ErrorMessage);

	/** 로그용 pid 앞 8자 ― 토큰·uid 는 로그에 남기지 않는다 */
	static FString ShortPid(const FString& Pid) { return Pid.Left(8); }

	// ===== 응답 파싱 =====

	/** accounts:signUp `{ idToken, refreshToken, expiresIn, localId }` */
	static bool ParseSignUpResponse(const FJsonObject& Root, FAuthTokenGrant& OutGrant);
	/** securetoken `{ id_token, refresh_token, expires_in, user_id }` */
	static bool ParseRefreshResponse(const FJsonObject& Root, FAuthTokenGrant& OutGrant);
	/** accounts:signInWithIdp ― 연결 충돌은 400(error.message) 과 200(errorMessage) 두 모양으로 온다 */
	static FAuthIdpResult ParseSignInWithIdpResponse(int32 HttpStatus, const FJsonObject* Root, const FString& ErrorMessage);
	static bool IsLinkConflictCode(const FString& Code);
	/** `POST /auth/session` 봉투 최상위 `{ pid, displayName, isNew, provider, claimsUpdated }` */
	static bool ParseSessionResponse(const FJsonObject& Root, FAuthSessionInfo& OutInfo);
	static bool IsValidPid(const FString& Pid);

	// ===== 실패 분류 (설계 §3.5) =====

	static EAuthRefreshFailure ClassifyRefreshFailure(int32 HttpStatus, const FString& ErrorMessage);
	/** bDeletionPending = 계정 삭제를 요청한 뒤 응답을 확인하지 못했다(설계 §7) ― 토큰이 죽었으면 삭제가 끝난 것이다 */
	static EAuthRecoveryAction RecoveryFor(EAuthRefreshFailure Failure, EAuthAccountKind Kind, bool bDeletionPending = false);
	static EAuthSignUpFailure ClassifySignUpFailure(int32 HttpStatus, const FString& ErrorMessage);

	// ===== 토큰 클레임 =====

	/** ID 토큰 페이로드에 admin 클레임이 있는가 ― 읽지 못하면 있다고 본다(전환을 멈추는 쪽이 안전하다) */
	static bool TokenMayCarryAdminClaim(const FString& IdToken);

	// ===== 세이브 귀속 (설계 §6.1) =====

	static ESaveOwnerFirstLoad ResolveFirstLoad(bool bSwitchDownloading, const FString& OwnerPid, const FString& LastPid);
	static ESaveOwnerAtSession ResolveAtSession(const FString& OwnerPid, const FString& SessionPid, EAuthGuestOrigin Origin, bool bDeletionPending);

	// ===== 전환 기록 (설계 §6.4) =====

	/**
	 * 다음 부팅이 할 일. SlotOwnerPid 는 슬롯이 있을 때만 의미가 있다.
	 * Staged 는 `_restore` 파일이 기준(이미 옮겼으면 없다), Fresh 는 슬롯 표시가 기준(새 게임의 첫 저장은 toPid 로 표시된다).
	 */
	static EAuthSwitchBootAction ResolveSwitchAtBoot(const FAuthSwitchRecord& Switch, const FString& LastPid,
		bool bRestoreFileExists, bool bSlotExists, const FString& SlotOwnerPid);

	/** ④ 저장소 쓰기 1회분 ― B 의 토큰·pid·provider 와 전환 기록(Downloading)을 한 레코드로 */
	static FAuthTokenRecord BuildSwitchCommit(const FAuthTokenRecord& Current, const FAuthTokenGrant& Grant,
		const FAuthSessionInfo& Session, const FString& FromPid);

	/** 같은 계정 복원의 저장소 쓰기 1회분 ― 토큰은 그대로, 전환 기록(같은 pid, Downloading) */
	static FAuthTokenRecord BuildRestoreCommit(const FAuthTokenRecord& Current, const FString& Pid);

	/** 세션이 열렸을 때 삭제 표식을 어떻게 볼까. true = 삭제가 일어나지 않았다(같은 계정이 그대로 살아 있다) ― 사용자에게 알린다 */
	static bool IsDeletionIncompleteAtSession(bool bDeletionPending, EAuthGuestOrigin Origin, const FString& LastPid, const FString& SessionPid);

	// ===== 표시 이름 (설계 §4.1 ― 서버 lib/displayName.ts `checkDisplayName` 과 같은 규칙, 공유 픽스처 displayName/*.json) =====

	static constexpr int32 DisplayNameMinCodepoints = 3;
	static constexpr int32 DisplayNameMaxCodepoints = 20;

	/** C0 제어문자·DEL 제거 → 앞뒤 공백(U+0020) 제거 → 연속 공백 1칸. 다른 유니코드 공백은 문자 검사가 거절한다 */
	static FString NormalizeDisplayName(const FString& Raw);
	/** 코드포인트 수 ― 서로게이트 쌍(이모지)을 한 글자로 센다 */
	static int32 CountCodepoints(const FString& Text);
	/** 정리 → 길이 → 허용 문자(가~힣·A–Z·a–z·0–9·공백·_·-) → 예약어. OutNormalized = 서버가 저장할 문자열 */
	static EDisplayNameReject PrecheckDisplayName(const FString& Raw, FString& OutNormalized);
	/** 정리된 이름이 운영 사칭 예약어를 담는가 ― 한글 = 공백을 뺀 바탕에서 포함, 영문 = 다른 영문자에 붙지 않을 때만 */
	static bool ContainsReservedDisplayName(const FString& Normalized);
	/** 서버 `NAME_INVALID` 봉투의 reason(length|chars|reserved). 모르는 값은 None */
	static EDisplayNameReject DisplayNameRejectFromReason(const FString& Reason);
	static const TCHAR* LexDisplayNameReject(EDisplayNameReject Reject);
	/** 사유별 안내(시스템 문구). DT_CloudErrorText 의 NAME_INVALID 행은 사유를 가리지 않는 공통 문구다 */
	static FText DisplayNameRejectText(EDisplayNameReject Reject);

	// ===== 계정 삭제 (설계 §7) =====

	static EAccountDeleteOutcome ClassifyAccountDeleteResponse(int32 HttpStatus, bool bOk, const FString& Code);
	static const TCHAR* LexAccountDeleteOutcome(EAccountDeleteOutcome Outcome);

	// ===== 화면 판단 =====

	/** 전환 첫 확인 창 경고. bCloudBackupUsable = 지금 Google 계정에 이 기기 진행의 백업이 있고 충돌·막힘이 아니다 */
	static EAuthSwitchWarning SwitchWarningFor(bool bFromGoogle, bool bCloudBackupUsable);

	/** 연결 유도 배너 노출 창(원본 Q13 「첫 실행 3일」) */
	static constexpr int64 LinkBannerWindowSeconds = 3 * 24 * 3600;
	/** 게스트 · Google 로그인 지원 · 게스트를 만든 지 3일 안. 만든 시각을 모르면(0) 보이지 않는다 */
	static bool ShouldOfferLinkBanner(EAuthAccountKind Kind, bool bGoogleSupported, int64 GuestSinceUnix, int64 NowUnix);

	/** 우선순위 = 로컬 → 다시 시작 대기 → 차단 → Google 재로그인 → 새 계정 불가 → 준비 → 실패 잠금 → 연결 중 */
	static EAuthConnectionState ResolveConnectionState(const FAuthConnectionInputs& In);
	static const TCHAR* LexConnectionState(EAuthConnectionState State);
};
