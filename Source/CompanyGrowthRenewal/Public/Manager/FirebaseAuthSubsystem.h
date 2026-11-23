// Fill out your copyright notice in the Description page of Project Settings.

#pragma once

#include "CoreMinimal.h"
#include "Subsystems/GameInstanceSubsystem.h"
#include "Data/CloudAuthRetryState.h"
#include "Data/AuthRules.h"
#include "Data/CloudSaveRules.h"

/** 401 로 튕긴 요청의 후처리. NotifyAuthRejected 가 true(예약)를 돌려준 경우에만, 복구되면 true·재인증을 포기하면 false 로 **정확히 1회** 호출된다 */
using FAuthRetryCallback = TFunction<void(bool /*bRecovered*/)>;

#include "FirebaseAuthSubsystem.generated.h"

struct FCloudResponse;
class UConfirmCancelWidget;

/** 인증·계정 안내 창의 종류 ― 전용 위젯은 이것으로 레이아웃·문구를 고른다 */
enum class EAuthNoticeKind : uint8
{
	/** 게스트 토큰이 죽어 새 게스트로 시작한다(세이브는 새 계정에 잇는다) ― 확인 */
	TokenLostNewGuest,
	/** 계정이 서버에서 사라져 새 게스트 + 새 게임 ― 확인 */
	AccountGoneNewGuest,
	/** 새 계정(익명)을 만들 수 없는 프로젝트 ― 확인 */
	GuestProviderDisabled,
	/** Google 로그인이 만료됐다 ― 확인 = 다시 로그인(LinkOrSwitchGoogle), 취소 = 나중에 */
	GoogleRelogin,
	/** Google 연결 실패 ― 확인 */
	GoogleLinkFailed,
	/** 전환 첫 확인(되돌릴 수 없음) ― 확인 = ConfirmSwitch, 취소 = CancelPendingSwitch. SwitchWarning 이 문구를 가른다 */
	SwitchConfirm,
	/** 전환·클라우드 불러오기 진행 중 ― 버튼 없음(다음 안내가 대신한다) */
	SwitchProgress,
	/** 전환·불러오기 실패, 지금 계정 그대로 ― 확인 */
	SwitchFailed,
	/** 클라우드에 이 기기와 다른 진행(설계 §6.3) ― 확인 = 불러오기(다시 시작), 취소 = 이 기기 진행 유지 */
	CloudConflict,
	/** 계정 삭제 요청 중 ― 버튼 없음 */
	AccountDeletionProgress,
	/** 계정 삭제 실패 ― 확인 */
	AccountDeletionFailed,
	/** 삭제를 요청했던 계정이 그대로 있다(요청이 서버에 닿지 않았다) ― 확인 */
	AccountDeletionIncomplete,
	/** 다시 시작 ― 확인 = 앱 종료. 이 뒤로는 어떤 안내도 뜨지 않는다 */
	Restart,
};

COMPANYGROWTHRENEWAL_API const TCHAR* LexToString(EAuthNoticeKind Kind);

enum class EAuthNoticeButtons : uint8
{
	None,
	Ok,
	ConfirmCancel,
};

/** 다시 시작 창의 사유 */
enum class EAuthRestartReason : uint8
{
	None,
	/** 세이브 주인이 이 계정이 아니다(설계 §6.1 Reset) */
	OwnerChanged,
	/** 다른 계정으로 바꿨고 그 계정의 백업을 받았다 */
	SwitchStaged,
	/** 다른 계정으로 바꿨고 그 계정은 새 게임이다 */
	SwitchFresh,
	/** 바꿨지만 백업을 다 받지 못했다 ― 다음 실행이 마저 받는다 */
	SwitchPending,
	/** 같은 계정의 클라우드 진행을 받았다 */
	CloudRestoreStaged,
	/** 같은 계정 불러오기를 부팅에서 이어 가려 했지만 받을 것이 없었다 ― 이 기기 진행으로 다시 시작 */
	CloudRestoreCancelled,
	/** 계정 삭제를 마쳤다 ― 다음 실행은 새 게스트 */
	AccountDeleted,
};

/** 안내 창 한 장 ― 기본 문구(NSLOCTEXT)와 화면이 쓸 데이터. 전용 위젯은 Kind 로 자체 문구를 골라도 된다 */
struct COMPANYGROWTHRENEWAL_API FAuthNoticeView
{
	/** ResolveNotice 로 돌려줄 번호 */
	int32 Id = 0;
	EAuthNoticeKind Kind = EAuthNoticeKind::GoogleLinkFailed;
	EAuthNoticeButtons Buttons = EAuthNoticeButtons::Ok;
	FText Title;
	FText Body;
	/** 비어 있으면 위젯 기본 라벨 */
	FText ConfirmLabel;
	FText CancelLabel;
	/** SwitchConfirm */
	EAuthSwitchWarning SwitchWarning = EAuthSwitchWarning::GuestProgressLost;
	/** Restart */
	EAuthRestartReason RestartReason = EAuthRestartReason::None;
	/** Restart(받은 백업 요약) · CloudConflict(클라우드 쪽 요약) */
	bool bHasBackupMeta = false;
	FCloudBackupMeta BackupMeta;
	/** 실패 종류의 코드(없으면 빈 문자열) */
	FString Code;
};

/** 표시 이름 변경 결과 (설계 §4.2) */
struct COMPANYGROWTHRENEWAL_API FDisplayNameChangeResult
{
	bool bOk = false;
	/** 성공했지만 같은 이름이라 바뀐 것이 없다 */
	bool bUnchanged = false;
	/** 실패 코드: NAME_INVALID · NAME_TAKEN · FORBIDDEN · ACCOUNT_BANNED · AUTH_REQUIRED · INTERNAL … */
	FString Code;
	/** NAME_INVALID 의 사유(사전 검사 또는 서버 reason) */
	EDisplayNameReject Reject = EDisplayNameReject::None;
	/** 성공 = 서버가 정리한 최종 이름 */
	FString AppliedName;
};

/** 「Google 계정 연결 / 불러오기」 한 번의 결과 (설계 §3.4) */
enum class EGoogleLinkOutcome : uint8
{
	/** 게스트가 Google 계정이 됐다(같은 pid) */
	Linked,
	/** 만료된 Google 로그인을 같은 계정으로 다시 붙였다(같은 pid) */
	Relogged,
	/** 이 Google 계정은 다른 플레이어다 ― 전환 확인 창을 띄웠다 */
	NeedsSwitchConfirm,
	/** 사용자가 계정 선택 창을 닫았다 ― 아무 안내도 하지 않는다 */
	Cancelled,
	/** 기기에 고를 수 있는 Google 계정이 없다 */
	NoCredential,
	/** 이 플랫폼·빌드에서 Google 로그인을 쓸 수 없다 */
	Unsupported,
	/** 다른 연결·전환이 진행 중이거나 아직 로그인 전이다 */
	Busy,
	Failed,
};

COMPANYGROWTHRENEWAL_API const TCHAR* LexToString(EGoogleLinkOutcome Outcome);

/**
 * Firebase 인증 매니저 (설계 2026-11-09 3단계 §3)
 * - 게스트 = Firebase Anonymous(accounts:signUp 1회) → refreshToken 을 기기 저장소(FAuthTokenStore)에 두고 이후 실행은 갱신만
 * - 매 부팅 `POST /auth/session` 이 등록·로그인 기록·차단 확인을 하고 pid·표시 이름·계정 종류를 돌려준다
 * - idToken 수명 관리(50분 선갱신)와 401 복구 경로를 한곳에 모은다. 서버를 부르는 모든 매니저는 `GetIdToken()` 으로 Bearer 를 얻는다
 * - Google 연결/전환(Android Credential Manager) · 세이브 귀속 2차 확인 · 계정 전환 절차(§6.4) · 같은 계정 클라우드 진행 불러오기(§6.3)
 * - 표시 이름 변경(§4 ― 사전 검사 포함) · 계정 삭제(§7)
 * - 계정 안내 창 ― 전용 위젯이 SetNoticePresenter 로 붙으면 OnAuthNotice 로 넘기고, 없으면 공용 확인 창으로 띄운다
 */
UCLASS()
class COMPANYGROWTHRENEWAL_API UFirebaseAuthSubsystem : public UGameInstanceSubsystem
{
	GENERATED_BODY()

public:
	// 인증 준비/해제. 경제·세션·랭킹·채팅·운영 콘텐츠가 이 신호를 기다린다(true 는 토큰을 새로 받을 때마다 다시 온다)
	DECLARE_MULTICAST_DELEGATE_OneParam(FOnFirebaseAuthReady, bool);
	FOnFirebaseAuthReady OnAuthReady;

	// 표시 이름·계정 종류가 바뀌었다(세션 응답 · 이름 변경 응답 · Google 연결)
	DECLARE_MULTICAST_DELEGATE(FOnFirebaseProfileChanged);
	FOnFirebaseProfileChanged OnProfileChanged;

	// 게스트가 실제로 Google 에 연결됐다(같은 uid, 전환이 아니다) ― 클라우드 세이브 「연결 직후 1회」 업로드의 계기(설계 §6.3 ①)
	DECLARE_MULTICAST_DELEGATE(FOnFirebaseGoogleLinked);
	FOnFirebaseGoogleLinked OnGoogleLinked;

	// 안내 창을 띄울 때(전용 위젯 = 표시자가 붙어 있을 때만 방송). 새 안내는 화면의 이전 안내를 대신한다
	DECLARE_MULTICAST_DELEGATE_OneParam(FOnAuthNotice, const FAuthNoticeView&);
	FOnAuthNotice OnAuthNotice;

	// 계정 상태(연결 상태·계정 종류·삭제 진행·다시 시작 대기)가 바뀌었다 ― 설정 탭이 다시 그린다
	DECLARE_MULTICAST_DELEGATE(FOnAuthAccountStateChanged);
	FOnAuthAccountStateChanged OnAccountStateChanged;

	using FOnGoogleLinkResult = TFunction<void(EGoogleLinkOutcome)>;
	using FOnDisplayNameResult = TFunction<void(const FDisplayNameChangeResult&)>;
	using FOnAccountDeletionResult = TFunction<void(EAccountDeleteOutcome /*Outcome*/, const FString& /*Code*/)>;

	virtual void Initialize(FSubsystemCollectionBase& Collection) override;
	virtual void Deinitialize() override;

	/** 부팅 로그인 ― 저장 토큰이 있으면 갱신, 없으면 게스트 생성. 그 뒤 `/auth/session` (CGGameInstance 가 부른다) */
	void SignIn();

	UFUNCTION(BlueprintPure, Category = "Auth")
	bool IsAuthReady() const { return bAuthReady; }

	const FString& GetIdToken() const;
	const FString& GetPid() const { return Pid; }
	const FString& GetDisplayName() const { return DisplayName; }
	EAuthAccountKind GetAccountKind() const { return AccountKind; }

	/** 이 빌드·플랫폼에서 Google 연결 버튼을 보여도 되는가(Android + 웹 클라이언트 ID 설정) */
	bool IsGoogleSignInSupported() const;

	/** 설정 탭 계정 칩·안내 문구의 입력 */
	EAuthConnectionState GetConnectionState() const;

	/** 연결 유도 배너(원본 Q13) ― 게스트 · Google 지원 · 이 기기에서 게스트를 만든 지 3일 안 */
	bool ShouldOfferGoogleLinkBanner() const;
	/** 이 기기에서 게스트를 만든 시각(unix초, 모르면 0) */
	int64 GetGuestSinceUnix() const { return bRecordLoaded ? StoredRecord.GuestSinceUnix : 0; }

	/** 다시 시작만 남았다(이 실행에서는 서버에 붙지 않는다) */
	bool IsRestartPending() const { return bHalted; }

	/**
	 * 서버 401 을 받은 호출자가 알린다. AUTH_EXPIRED=갱신, 그 외=갱신 + 세션.
	 * 반환값 true = RetryOnce 가 예약됐다(나중에 true/false 로 호출됨). false = 지금 즉시 호출자가 실패 처리해야 한다.
	 */
	bool NotifyAuthRejected(const FString& Code, FAuthRetryCallback RetryOnce = nullptr);

	/** 인증이 붙은 요청이 실제로 성공했다. **여기서만** 재인증 거절 카운터가 리셋된다(무한 루프 차단) */
	void NotifyAuthAccepted();

	/** 백오프 잠금 여부. true 면 갱신·세션·요청을 모두 중단한 상태다 */
	UFUNCTION(BlueprintPure, Category = "Auth")
	bool IsAuthBackoffLocked() const { return RetryState.bBackoffLocked; }

	/** 포그라운드 복귀 등 사용자 계기로만 잠금을 푼다(설계서 §3.2). 자동 해제는 루프를 되살린다 */
	void ClearAuthBackoff();

	/** 서버가 이 계정을 운영 차단했다(403 ACCOUNT_BANNED) 또는 Firebase 사용자가 비활성이다. 갱신·포그라운드 재시도를 하지 않는다 */
	UFUNCTION(BlueprintPure, Category = "Auth")
	bool IsAccountBanned() const { return bAccountBanned; }

	/**
	 * 차단 응답(403 ACCOUNT_BANNED)을 받은 호출자가 알린다 ― 세션·채팅 전송, 그리고 서버 쓰기 전부(경제 요청·세션 열기/tick·도시 업로드는
	 * `UCloudEconomySubsystem::NotifyPermanentWriteRejection` 을 거친다). 영구 잠금 ― 백오프와 달리 포그라운드 복귀로 풀리지 않고,
	 * 다른 pid 로 전환했을 때만 풀린다(전환은 재시작으로 끝나므로 다음 실행이 새 계정으로 시작한다).
	 */
	void NotifyAccountBanned();

	// ===== Google 연결 · 전환 (설계 §3.4, Android 전용) =====

	/**
	 * 「Google 계정 연결 / 불러오기」. 게스트면 먼저 연결을 시도하고, 그 Google 이 이미 다른 플레이어면 전환 확인 창을 띄운다.
	 * Google 계정 상태면 다른 Google 계정으로 전환을 묻는다. 결과는 게임 스레드에서 정확히 1회.
	 */
	void LinkOrSwitchGoogle(FOnGoogleLinkResult OnDone = nullptr);

	/** 첫 확인 창에서 확인 ― §6.4 ①~⑥. 이후 실패는 ④ 전이면 지금 계정 그대로, ④ 뒤면 다음 부팅이 이어 간다 */
	void ConfirmSwitch();

	/** 첫 확인 창에서 취소 */
	void CancelPendingSwitch();

	bool IsSwitchInProgress() const { return SwitchFlow.IsBusy(); }

	// ===== 클라우드 세이브 충돌 · 같은 계정 복원 (설계 §6.3) =====

	/** 「다른 기기에 더 최근 진행이 있습니다」 창 ― 확인 = 불러오기, 취소 = 이 기기 진행 유지(UCloudSaveSubsystem::ResolveConflict) */
	void PresentCloudConflictNotice(const FCloudBackupMeta& Remote);

	/**
	 * 같은 계정의 클라우드 진행 불러오기 ― 저장소에 전환 기록(같은 pid, downloading)을 쓰고 정지한 뒤 §6.4 ⑤·⑥ 과 같은 절차.
	 * Google 계정 · 인증 준비 · 다른 전환·삭제가 없을 때만. 반환 = 시작했다
	 */
	bool BeginCloudRestore();

	// ===== 계정 삭제 (설계 §7 ― 화면의 2단 확인은 위젯 몫) =====

	/** 지금 삭제를 요청할 수 있는가(인증 준비 · 전환·삭제 진행 없음 · 다시 시작 대기 아님) */
	bool CanRequestAccountDeletion() const;
	bool IsAccountDeletionInProgress() const { return bDeletionInFlight; }

	/**
	 * 토큰 저장소에 삭제 표식 → `POST /account/delete {confirm:"DELETE"}` → 성공이면 로컬 세이브·토큰 정리 후 다시 시작 창(앱 종료 → 다음 실행 새 게스트).
	 * 결과는 정확히 1회(진행·실패 안내 창은 이쪽이 띄운다)
	 */
	void RequestAccountDeletion(FOnAccountDeletionResult OnDone = nullptr);

	// ===== 표시 이름 (설계 §4) =====

	/**
	 * 사전 검사(FAuthRules::PrecheckDisplayName ― 서버와 같은 규칙) 뒤 `POST /profile/displayName`.
	 * 규칙 위반은 요청 없이 NAME_INVALID + 사유. 지금 이름과 같으면 요청 없이 성공(bUnchanged). 성공하면 서버가 정리한 이름을 적용하고 OnProfileChanged
	 */
	void RequestDisplayNameChange(const FString& NewName, FOnDisplayNameResult OnDone);

	// ===== 안내 창 표시자 (전용 위젯) =====

	/**
	 * 전용 안내 위젯이 붙는다 ― 이후 안내는 OnAuthNotice 로만 방송하고 공용 확인 창을 띄우지 않는다.
	 * 이미 떠 있는 안내가 있으면 표시자가 GetActiveNotice 로 가져가 다시 그린다.
	 */
	void SetNoticePresenter(UObject* Presenter);
	/** 표시자가 떨어진다 ― 떠 있던 안내는 공용 확인 창으로 다시 띄운다 */
	void ClearNoticePresenter(UObject* Presenter);
	bool HasNoticePresenter() const { return NoticePresenter.IsValid(); }

	/** 지금 떠 있어야 하는 안내(없으면 false) */
	bool GetActiveNotice(FAuthNoticeView& OutView) const;

	/** 안내 창의 버튼 ― bConfirm = 확인(Ok 한 버튼 포함), false = 취소. 다른 번호(이미 대체된 창)는 무시한다 */
	void ResolveNotice(int32 NoticeId, bool bConfirm);

	// ===== 토큰 저장소 레코드 (세이브 귀속·전환 적용이 읽는다) =====

	/** 저장소 레코드(처음 부를 때 읽는다). 로컬 개발 모드·격리 캡처에서는 읽지 않고 빈 레코드 */
	const FAuthTokenRecord& GetStoredRecord();

	/** 전환 기록을 지운다 ― 다음 부팅이 갈아 끼운 슬롯을 첫 저장으로 확정했을 때(SaveLoadManager) */
	void ClearAppliedSwitchRecord();

	// ===== 진단 (치트) =====

	FString DescribeStatusForDebug() const;

	/** 저장 토큰만 지우고 다시 로그인한다 ― 「게스트 토큰 소실」 재현(새 게스트 + 세이브 재표식). 비Shipping 치트 전용 */
	void DevForgetStoredToken();

	// 포그라운드 복귀 구독 핸들 ― Deinitialize 에서 해제한다.
	FDelegateHandle ForegroundHandle;

private:
	/** 실패 재시도가 다시 밟을 단계 */
	enum class EAuthStep : uint8
	{
		Refresh,
		SignUp,
		Session,
	};

	/** 토큰을 받은 뒤 할 일 */
	enum class EAuthAfterTokens : uint8
	{
		BecomeReady,
		ResumeSwitchDownload,
	};

	/** 연결 버튼 한 번이 무엇을 하는가 */
	enum class EGoogleRequestMode : uint8
	{
		LinkFirst,
		SwitchOnly,
		Relogin,
	};

	// ===== 부팅 · 갱신 · 세션 =====
	void SignUpGuest(EAuthGuestOrigin Origin);
	void RefreshIdToken();
	void PostSession();
	void HandleSessionEstablished(const FAuthSessionInfo& Info);
	void ApplyTokens(const FAuthTokenGrant& Grant);
	void FinishAfterTokens(int64 ExpiresInSeconds);
	void HandleRefreshDefinitive(EAuthRefreshFailure Failure, const FString& Code);
	void HandleGuestProviderDisabled(const FString& Code);
	/** 실패를 센다. 임계값이면 잠그고, 아니면 마지막 단계를 다시 시도한다 */
	void HandleAuthFailure(const FString& Code);
	void LockAuth(const FString& Reason);
	void FlushPendingRetries(bool bRecovered);
	// bIgnoreBackoffLock=true 는 잠금 해제 경로용 ― 잠금 자체를 억제 사유에서 빼야 ClearAuthBackoff 가 도달한다.
	bool ShouldSuppressRequests(bool bIgnoreBackoffLock = false);
	bool IsCaptureIsolated();
	void EnsureRecordLoaded();
	bool PersistRecord(const FAuthTokenRecord& Next, const TCHAR* Why);
	void ScheduleRefresh(int64 ExpiresInSeconds);
	void ClearRefreshTimer();

	// ===== HTTP (Identity Toolkit · securetoken · 서버) =====
	FString IdentityToolkitUrl(const TCHAR* Method) const;
	FString SecureTokenUrl() const;
	void SendIdentityToolkit(const TCHAR* Method, const FString& Body, const TCHAR* Action, TFunction<void(const FCloudResponse&)> OnDone);
	void SendSecureTokenRefresh(const FString& InRefreshToken, TFunction<void(const FCloudResponse&)> OnDone);
	void SendSessionRequest(const FString& InIdToken, TFunction<void(const FCloudResponse&)> OnDone);
	void SendSignInWithIdp(const FString& GoogleIdToken, const FString& LinkToIdToken, TFunction<void(const FCloudResponse&)> OnDone);

	// ===== Google · 전환 =====
	void HandleGoogleIdToken(EGoogleRequestMode Mode, const FString& GoogleIdToken, FOnGoogleLinkResult OnDone);
	void HandleLinkResponse(const FCloudResponse& Response, FOnGoogleLinkResult OnDone);
	void HandleReloginResponse(const FCloudResponse& Response, FOnGoogleLinkResult OnDone);
	void BeginGoogleRelogin();
	void OfferSwitch(bool bFromGoogle);
	void ContinueSwitchWithGrant(const FAuthTokenGrant& Grant);
	void CommitSwitch(const FAuthTokenGrant& Grant, const FAuthSessionInfo& Session);
	void ResumeSwitchDownload();
	void HandleRestoreFetched(ECloudRestoreFetch Outcome, const FCloudBackupMeta& Meta);
	void ScheduleSwitchDownloadRetry();
	void FinishSwitchWithRestart(const FCloudBackupMeta* Meta);
	void AbortSwitch(const FString& Code, const FText& Reason);
	/** 같은 계정 복원을 되돌린다(받을 백업이 없거나 깨졌다) ― 기록을 지우고 지금 진행을 계속 쓴다 */
	void AbortCloudRestore(const FString& Code, const FText& Reason);
	void HaltForRestart(EAuthRestartReason Reason, const FCloudBackupMeta* Meta = nullptr);

	// ===== 계정 삭제 =====
	void SendAccountDeletion(bool bResume, FOnAccountDeletionResult OnDone);
	void HandleAccountDeletionResponse(const FCloudResponse& Response, bool bResume, FOnAccountDeletionResult OnDone);
	/** 서버 삭제가 끝났다 ― 로컬 세이브·토큰을 정리하고 다시 시작 창 */
	void FinishDeletedAccount(const TCHAR* Why);

	// ===== 안내 창 (표시자가 없으면 공용 확인 창) =====
	struct FAuthNotice
	{
		FAuthNoticeView View;
		/** 확인(Ok 포함) */
		TFunction<void()> OnConfirm;
		TFunction<void()> OnCancel;
		/** 결정 없이 다른 안내(다시 시작)에 밀려났다 */
		TFunction<void()> OnSuperseded;
	};
	static FAuthNotice MakeNotice(EAuthNoticeKind Kind, EAuthNoticeButtons Buttons, const FText& Title, const FText& Body);
	void PresentNotice(FAuthNotice Notice);
	void TryFlushNotices();
	bool IsNoticeSurfaceReady() const;
	/** 표시자 방송 또는 공용 확인 창 */
	void ShowActiveNotice();
	bool IsActiveNoticeOnScreen() const;
	void QuitForRestart();
	void BroadcastAccountState();

	FString WebApiKey;
	FString GoogleServerClientId;
	// 비Shipping 전용 ― 비어 있지 않으면 Identity Toolkit·securetoken 을 Auth 에뮬레이터(http://<호스트>)로 보낸다
	FString AuthEmulatorHost;

	FString IdToken;
	FString RefreshToken;
	FString Uid;
	FString Pid;
	FString DisplayName;
	EAuthAccountKind AccountKind = EAuthAccountKind::None;

	FAuthTokenRecord StoredRecord;
	bool bRecordLoaded = false;

	bool bAuthReady = false;
	bool bRequestInFlight = false;
	// 다음 토큰을 받으면 세션부터 다시 연다(부팅·AUTH_INVALID 복구·Google 재로그인)
	bool bNeedSession = false;
	EAuthStep LastStep = EAuthStep::Refresh;
	EAuthGuestOrigin PendingGuestOrigin = EAuthGuestOrigin::Rebind;
	EAuthAfterTokens AfterTokens = EAuthAfterTokens::BecomeReady;
	int64 PendingExpiresIn = 3600;

	// 갱신·가입·세션 연속 실패. 임계값에 닿으면 OnAuthReady(false) 로 서버 기능을 잠근다(포그라운드 복귀가 다시 시도)
	int32 ConsecutiveFailures = 0;
	static constexpr int32 FailureThreshold = 2;

	// 401 로 튕긴 요청의 1회 재시도. 폴링이 쌓아 올리지 않게 상한을 둔다
	TArray<FAuthRetryCallback> PendingRetries;
	static constexpr int32 MaxPendingRetries = 4;

	// 재인증 직후의 401 전용 카운터(보안 리뷰 낮음13). 토큰 재발급으로 리셋되지 않는다
	FCloudAuthRetryState RetryState;

	FTimerHandle RefreshTimerHandle;

	bool bCaptureIsolationEvaluated = false;
	bool bSuppressHttpRequestsForCapture = false;

	// 차단은 계정 단위다 ― 같은 pid 면 잠금을 유지하고, 다른 pid 로 전환했을 때만 푼다
	bool bAccountBanned = false;
	FString BannedPid;

	// 익명 로그인이 꺼진 프로젝트 ― 자동으로 다시 두드리지 않는다(포그라운드 복귀 1회씩만). 안내는 실행당 1회
	bool bGuestProviderDisabled = false;
	bool bGuestProviderNoticeShown = false;

	// Google 계정의 토큰이 죽어 다시 로그인을 기다린다 ― 새 게스트를 만들지 않는다
	bool bAwaitingGoogleRelogin = false;

	// 세이브 귀속 판정이 다시 시작을 요구했거나 전환이 끝났다 ― 이 실행에서는 더 이상 인증 준비를 알리지 않는다
	bool bHalted = false;

	// ===== 전환 =====
	FAuthSwitchFlow SwitchFlow;
	FString PendingGoogleIdToken;
	// 재로그인 중 다른 Google 계정을 골랐다 ― ② 를 이미 마친 B 토큰(메모리에만)
	bool bHasHeldSwitchGrant = false;
	FAuthTokenGrant HeldSwitchGrant;
	bool bAuthReadyBeforeSwitch = false;
	int32 SwitchDownloadAttempt = 0;
	FTimerHandle SwitchRetryTimerHandle;

	// 연결 세션이 provider 를 google.com 으로 올린 뒤에 「연결됨」을 알린다(그 전 업로드는 ACCOUNT_NOT_LINKED 다)
	bool bAnnounceLinkWhenReady = false;

	// ===== 계정 삭제 =====
	// 삭제 요청이 나가 있다 ― 그동안 다른 매니저는 토큰을 얻지 못하고 저장은 디스크에 쓰지 않는다
	bool bDeletionInFlight = false;
	// 세션 403 + 삭제 표식으로 삭제를 마저 요청하는 것은 실행당 1회
	bool bDeletionResumeTried = false;

	// ===== 안내 창 =====
	TArray<FAuthNotice> PendingNotices;
	bool bHasActiveNotice = false;
	FAuthNotice ActiveNotice;
	// 공용 확인 창으로 띄운 경우 그 창 ― 다른 코드가 대화상자를 열어 닫혔으면 다음 안내로 넘어간다
	TWeakObjectPtr<UConfirmCancelWidget> ActiveFallbackDialog;
	TWeakObjectPtr<UObject> NoticePresenter;
	int32 NextNoticeId = 1;
	FTimerHandle NoticeTimerHandle;
};
