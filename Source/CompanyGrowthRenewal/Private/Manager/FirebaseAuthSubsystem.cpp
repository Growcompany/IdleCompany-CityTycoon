// Fill out your copyright notice in the Description page of Project Settings.

#include "Manager/FirebaseAuthSubsystem.h"
#include "Utils/CGTimerUtils.h"
#include "Global/CGDevSettings.h"

#include "Core/CGGameInstance.h"
#include "Data/CloudEconomyData.h"
#include "Manager/CloudEconomySubsystem.h"
#include "Manager/CloudSaveSubsystem.h"
#include "Manager/SaveLoadManager.h"
#include "Manager/UIManagerSubsystem.h"
#include "UI/Element/Common/ConfirmCancelWidget.h"
#include "Platform/GoogleSignInBridge.h"
#include "Utils/AuthTokenStore.h"
#include "Utils/CloudHttp.h"
#include "Utils/CF1CaptureSavePolicy.h"

#include "Dom/JsonObject.h"
#include "Engine/GameInstance.h"
#include "Engine/World.h"
#include "GameFramework/PlayerController.h"
#include "GenericPlatform/GenericPlatformHttp.h"
#include "Kismet/KismetSystemLibrary.h"
#include "Misc/CommandLine.h"
#include "Misc/ConfigCacheIni.h"
#include "Misc/CoreDelegates.h"
#include "Misc/Paths.h"
#include "Serialization/JsonSerializer.h"
#include "Serialization/JsonWriter.h"
#include "TimerManager.h"

namespace
{
	const TCHAR* const AuthIniSection = TEXT("/Script/CompanyGrowthRenewal.FirebaseAuthSubsystem");
	const TCHAR* const AuthLogTag = TEXT("FirebaseAuth");

	// 전환 ⑤ 백업 받기 재시도 간격(초) ― 다 쓰면 기록을 그대로 두고 다시 시작한다(다음 부팅이 이어 간다)
	constexpr float AuthSwitchRetryDelays[] = { 5.0f, 10.0f, 30.0f };

	// 안내 창을 띄울 화면이 준비될 때까지 다시 볼 간격(초)
	constexpr float AuthNoticeRetrySeconds = 1.0f;

	// 익명 네임스페이스라도 유니티 빌드에서 같은 blob 에 묶이면 전역처럼 충돌한다 - 파일별 고유 이름을 쓴다
	FString SerializeAuthJson(const TSharedRef<FJsonObject>& JsonObject)
	{
		FString Serialized;
		const TSharedRef<TJsonWriter<>> Writer = TJsonWriterFactory<>::Create(&Serialized);
		FJsonSerializer::Serialize(JsonObject, Writer);
		return Serialized;
	}

	const FString& AuthEmptyToken()
	{
		static const FString Empty;
		return Empty;
	}
}

const TCHAR* LexToString(EGoogleLinkOutcome Outcome)
{
	switch (Outcome)
	{
	case EGoogleLinkOutcome::Linked:             return TEXT("Linked");
	case EGoogleLinkOutcome::Relogged:           return TEXT("Relogged");
	case EGoogleLinkOutcome::NeedsSwitchConfirm: return TEXT("NeedsSwitchConfirm");
	case EGoogleLinkOutcome::Cancelled:          return TEXT("Cancelled");
	case EGoogleLinkOutcome::NoCredential:       return TEXT("NoCredential");
	case EGoogleLinkOutcome::Unsupported:        return TEXT("Unsupported");
	case EGoogleLinkOutcome::Busy:               return TEXT("Busy");
	default:                                     return TEXT("Failed");
	}
}

const TCHAR* LexToString(EAuthNoticeKind Kind)
{
	switch (Kind)
	{
	case EAuthNoticeKind::TokenLostNewGuest:         return TEXT("TokenLostNewGuest");
	case EAuthNoticeKind::AccountGoneNewGuest:       return TEXT("AccountGoneNewGuest");
	case EAuthNoticeKind::GuestProviderDisabled:     return TEXT("GuestProviderDisabled");
	case EAuthNoticeKind::GoogleRelogin:             return TEXT("GoogleRelogin");
	case EAuthNoticeKind::GoogleLinkFailed:          return TEXT("GoogleLinkFailed");
	case EAuthNoticeKind::SwitchConfirm:             return TEXT("SwitchConfirm");
	case EAuthNoticeKind::SwitchProgress:            return TEXT("SwitchProgress");
	case EAuthNoticeKind::SwitchFailed:              return TEXT("SwitchFailed");
	case EAuthNoticeKind::CloudConflict:             return TEXT("CloudConflict");
	case EAuthNoticeKind::AccountDeletionProgress:   return TEXT("AccountDeletionProgress");
	case EAuthNoticeKind::AccountDeletionFailed:     return TEXT("AccountDeletionFailed");
	case EAuthNoticeKind::AccountDeletionIncomplete: return TEXT("AccountDeletionIncomplete");
	default:                                         return TEXT("Restart");
	}
}

// ============================================================================
// 수명
// ============================================================================

void UFirebaseAuthSubsystem::Initialize(FSubsystemCollectionBase& Collection)
{
	Super::Initialize(Collection);

	if (GConfig)
	{
		GConfig->GetString(AuthIniSection, TEXT("WebApiKey"), WebApiKey, GGameIni);
		GConfig->GetString(AuthIniSection, TEXT("GoogleServerClientId"), GoogleServerClientId, GGameIni);
#if !UE_BUILD_SHIPPING
		GConfig->GetString(AuthIniSection, TEXT("AuthEmulatorHost"), AuthEmulatorHost, GGameIni);
#endif
	}

	UE_LOG(LogTemp, Log, TEXT("[FirebaseAuth] 초기화 완료 (WebApiKey %s)"),
		WebApiKey.IsEmpty() ? TEXT("미설정") : TEXT("설정됨"));
	if (!AuthEmulatorHost.IsEmpty())
	{
		UE_LOG(LogTemp, Warning, TEXT("[FirebaseAuth] Auth 에뮬레이터 사용 host=%s ― Identity Toolkit·securetoken 을 실서버 대신 에뮬레이터로 보낸다"),
			*AuthEmulatorHost);
	}

	// 백오프 잠금은 스스로 풀리지 않는다 ― 포그라운드 복귀를 해제 계기로 쓴다(헤더가 약속한 동작).
	ForegroundHandle = FCoreDelegates::ApplicationHasEnteredForegroundDelegate.AddUObject(
		this, &UFirebaseAuthSubsystem::ClearAuthBackoff);
}

void UFirebaseAuthSubsystem::Deinitialize()
{
	FCoreDelegates::ApplicationHasEnteredForegroundDelegate.Remove(ForegroundHandle);
	ForegroundHandle.Reset();
	if (FTimerManager* Timers = CGTimer::GetLive(GetGameInstance()))
	{
		Timers->ClearTimer(RefreshTimerHandle);
		Timers->ClearTimer(SwitchRetryTimerHandle);
		Timers->ClearTimer(NoticeTimerHandle);
	}
	PendingRetries.Empty();
	PendingNotices.Empty();
	bHasActiveNotice = false;
	ActiveNotice = FAuthNotice();
	NoticePresenter.Reset();

	Super::Deinitialize();
}

const FString& UFirebaseAuthSubsystem::GetIdToken() const
{
	// 전환 도중·삭제 요청 중·다시 시작 대기 중에는 어떤 매니저도 토큰을 얻지 못한다 ― 떠나는 계정의 진행을 새 계정 이름으로 보고하지 않게(설계 §6.4 ①)
	return SwitchFlow.SuppressesOutbound() || bHalted || bDeletionInFlight ? AuthEmptyToken() : IdToken;
}

EAuthConnectionState UFirebaseAuthSubsystem::GetConnectionState() const
{
	FAuthConnectionInputs In;
	In.bLocal = UCGDevSettings::IsOfflineMode() || (bCaptureIsolationEvaluated && bSuppressHttpRequestsForCapture);
	In.bHalted = bHalted;
	In.bBanned = bAccountBanned;
	In.bAwaitingGoogleRelogin = bAwaitingGoogleRelogin;
	In.bGuestProviderDisabled = bGuestProviderDisabled;
	In.bReady = bAuthReady && !Pid.IsEmpty();
	In.bFailureLocked = RetryState.bBackoffLocked || (!bRequestInFlight && ConsecutiveFailures >= FailureThreshold);
	return FAuthRules::ResolveConnectionState(In);
}

bool UFirebaseAuthSubsystem::ShouldOfferGoogleLinkBanner() const
{
	if (!bAuthReady || bHalted || !bRecordLoaded)
	{
		return false;
	}
	return FAuthRules::ShouldOfferLinkBanner(AccountKind, IsGoogleSignInSupported(), StoredRecord.GuestSinceUnix,
		FDateTime::UtcNow().ToUnixTimestamp());
}

void UFirebaseAuthSubsystem::BroadcastAccountState()
{
	OnAccountStateChanged.Broadcast();
}

bool UFirebaseAuthSubsystem::IsGoogleSignInSupported() const
{
#if PLATFORM_ANDROID
	return !GoogleServerClientId.IsEmpty() && !UCGDevSettings::IsOfflineMode();
#else
	return false;
#endif
}

bool UFirebaseAuthSubsystem::IsCaptureIsolated()
{
	if (!bCaptureIsolationEvaluated)
	{
		bSuppressHttpRequestsForCapture =
			CGR::CF1CaptureSavePolicy::ShouldSuppressOnlineRequests(
				FCommandLine::Get(), FPaths::ProjectSavedDir());
		bCaptureIsolationEvaluated = true;

		if (bSuppressHttpRequestsForCapture)
		{
			UE_LOG(LogTemp, Warning, TEXT("[CF1Isolation] AUTH_HTTP_SUPPRESSED"));
		}
	}
	return bSuppressHttpRequestsForCapture;
}

bool UFirebaseAuthSubsystem::ShouldSuppressRequests(bool bIgnoreBackoffLock)
{
	if (UCGDevSettings::IsOfflineMode())
	{
		ClearRefreshTimer();
		const bool bWasReady = bAuthReady;
		bAuthReady = false;
		IdToken.Empty();
		RefreshToken.Empty();
		bRequestInFlight = false;
		FlushPendingRetries(/*bRecovered=*/false);
		if (bWasReady) OnAuthReady.Broadcast(false);
		return true;
	}

	// 다시 시작만 남았다 ― 이 실행에서는 어떤 인증 요청도 보내지 않는다
	if (bHalted)
	{
		return true;
	}

	// 계정 전환 도중에는 지금 계정의 갱신·세션을 시작하지도, 늦게 온 응답을 적용하지도 않는다 ― 정지(①)가 풀리기 전에 인증 준비가 다시 방송되면 안 된다.
	// 삭제 요청 중도 같다 ― 응답이 오기 전에 인증 준비가 다시 방송되면 지워지는 계정 이름으로 보고가 나간다
	if (SwitchFlow.SuppressesOutbound() || bDeletionInFlight)
	{
		return true;
	}

	// 차단 계정은 어떤 계기로도 다시 두드리지 않는다 ― 세션이 매번 403 이라 재시도는 서버 부하일 뿐이다
	if (bAccountBanned)
	{
		return true;
	}

	// 백오프 잠금 중에는 갱신·세션을 아예 보내지 않는다 ― 3초 폴링이 401 마다 재진입해 영구 루프가 된다
	if (!bIgnoreBackoffLock && RetryState.bBackoffLocked)
	{
		return true;
	}

	return IsCaptureIsolated();
}

void UFirebaseAuthSubsystem::EnsureRecordLoaded()
{
	if (bRecordLoaded)
	{
		return;
	}
	bRecordLoaded = true;
	StoredRecord = FAuthTokenRecord();
	// 로컬 개발 모드·격리 캡처는 계정을 쓰지 않는다 ― 저장소도 읽지 않는다
	if (UCGDevSettings::IsOfflineMode() || IsCaptureIsolated())
	{
		return;
	}
	if (!FAuthTokenStore::Load(StoredRecord))
	{
		// 저장소를 못 읽었다고 새 게스트를 만들지 않는다(반목표 1) ― 다음 실행에서 다시 읽는다
		UE_LOG(LogTemp, Error, TEXT("[FirebaseAuth] 토큰 저장소를 읽지 못해 이번 실행은 서버에 붙지 않는다"));
		StoredRecord = FAuthTokenRecord();
		bHalted = true;
	}
}

const FAuthTokenRecord& UFirebaseAuthSubsystem::GetStoredRecord()
{
	EnsureRecordLoaded();
	return StoredRecord;
}

bool UFirebaseAuthSubsystem::PersistRecord(const FAuthTokenRecord& Next, const TCHAR* Why)
{
	if (!FAuthTokenStore::Save(Next))
	{
		UE_LOG(LogTemp, Error, TEXT("[FirebaseAuth] token store save fail where=%s why=%s"), FAuthTokenStore::WhereName(), Why);
		return false;
	}
	StoredRecord = Next;
	bRecordLoaded = true;
	return true;
}

void UFirebaseAuthSubsystem::ClearAppliedSwitchRecord()
{
	EnsureRecordLoaded();
	if (!StoredRecord.Switch.IsActive())
	{
		return;
	}
	FAuthTokenRecord Next = StoredRecord;
	Next.Switch = FAuthSwitchRecord();
	PersistRecord(Next, TEXT("switch.applied"));
}

FString UFirebaseAuthSubsystem::IdentityToolkitUrl(const TCHAR* Method) const
{
	const FString Host = AuthEmulatorHost.IsEmpty()
		? FString(TEXT("https://identitytoolkit.googleapis.com"))
		: FString::Printf(TEXT("http://%s/identitytoolkit.googleapis.com"), *AuthEmulatorHost);
	return FString::Printf(TEXT("%s/v1/accounts:%s?key=%s"), *Host, Method, *WebApiKey);
}

FString UFirebaseAuthSubsystem::SecureTokenUrl() const
{
	const FString Host = AuthEmulatorHost.IsEmpty()
		? FString(TEXT("https://securetoken.googleapis.com"))
		: FString::Printf(TEXT("http://%s/securetoken.googleapis.com"), *AuthEmulatorHost);
	return FString::Printf(TEXT("%s/v1/token?key=%s"), *Host, *WebApiKey);
}

void UFirebaseAuthSubsystem::SendIdentityToolkit(const TCHAR* Method, const FString& Body, const TCHAR* Action,
	TFunction<void(const FCloudResponse&)> OnDone)
{
	FCloudRequest Request;
	Request.Verb = TEXT("POST");
	Request.AbsoluteUrl = IdentityToolkitUrl(Method);
	Request.Body = Body;
	Request.Tag = AuthLogTag;
	Request.Action = Action;

	TWeakObjectPtr<UFirebaseAuthSubsystem> WeakSelf(this);
	FCloudHttp::Send(Request, [WeakSelf, OnDone = MoveTemp(OnDone)](const FCloudResponse& Response)
	{
		if (WeakSelf.IsValid() && OnDone)
		{
			OnDone(Response);
		}
	});
}

void UFirebaseAuthSubsystem::SendSecureTokenRefresh(const FString& InRefreshToken, TFunction<void(const FCloudResponse&)> OnDone)
{
	FCloudRequest Request;
	Request.Verb = TEXT("POST");
	Request.AbsoluteUrl = SecureTokenUrl();
	Request.ContentType = TEXT("application/x-www-form-urlencoded");
	Request.Body = FString::Printf(TEXT("grant_type=refresh_token&refresh_token=%s"),
		*FGenericPlatformHttp::UrlEncode(InRefreshToken));
	Request.Tag = AuthLogTag;
	Request.Action = TEXT("refresh");

	TWeakObjectPtr<UFirebaseAuthSubsystem> WeakSelf(this);
	FCloudHttp::Send(Request, [WeakSelf, OnDone = MoveTemp(OnDone)](const FCloudResponse& Response)
	{
		if (WeakSelf.IsValid() && OnDone)
		{
			OnDone(Response);
		}
	});
}

void UFirebaseAuthSubsystem::SendSessionRequest(const FString& InIdToken, TFunction<void(const FCloudResponse&)> OnDone)
{
	FCloudRequest Request;
	Request.Verb = TEXT("POST");
	Request.Path = TEXT("/auth/session");
	Request.Body = TEXT("{}");
	Request.IdToken = InIdToken;
	Request.Tag = AuthLogTag;
	Request.Action = TEXT("session");

	TWeakObjectPtr<UFirebaseAuthSubsystem> WeakSelf(this);
	FCloudHttp::Send(Request, [WeakSelf, OnDone = MoveTemp(OnDone)](const FCloudResponse& Response)
	{
		if (WeakSelf.IsValid() && OnDone)
		{
			OnDone(Response);
		}
	});
}

void UFirebaseAuthSubsystem::SendSignInWithIdp(const FString& GoogleIdToken, const FString& LinkToIdToken,
	TFunction<void(const FCloudResponse&)> OnDone)
{
	const TSharedRef<FJsonObject> JsonBody = MakeShared<FJsonObject>();
	JsonBody->SetStringField(TEXT("postBody"),
		FString::Printf(TEXT("id_token=%s&providerId=google.com"), *FGenericPlatformHttp::UrlEncode(GoogleIdToken)));
	JsonBody->SetStringField(TEXT("requestUri"), TEXT("http://localhost"));
	JsonBody->SetBoolField(TEXT("returnSecureToken"), true);
	JsonBody->SetBoolField(TEXT("returnIdpCredential"), true);
	// 현재 게스트의 idToken 을 실으면 연결, 없으면 그 Google 계정으로 로그인(전환)
	if (!LinkToIdToken.IsEmpty())
	{
		JsonBody->SetStringField(TEXT("idToken"), LinkToIdToken);
	}
	SendIdentityToolkit(TEXT("signInWithIdp"), SerializeAuthJson(JsonBody),
		LinkToIdToken.IsEmpty() ? TEXT("signInWithIdp") : TEXT("linkWithIdp"), MoveTemp(OnDone));
}

// ============================================================================
// 부팅 로그인 (설계 §3.2)
// ============================================================================

void UFirebaseAuthSubsystem::SignIn()
{
	if (ShouldSuppressRequests())
	{
		return;
	}
	if (bRequestInFlight || SwitchFlow.IsBusy())
	{
		return;
	}
	if (WebApiKey.IsEmpty())
	{
		LockAuth(TEXT("DefaultGame.ini [/Script/CompanyGrowthRenewal.FirebaseAuthSubsystem] WebApiKey 가 비어 있음"));
		return;
	}

	EnsureRecordLoaded();
	if (bHalted)
	{
		return;
	}

	bNeedSession = true;
	AfterTokens = EAuthAfterTokens::BecomeReady;

	if (RefreshToken.IsEmpty() && StoredRecord.HasToken())
	{
		RefreshToken = StoredRecord.RefreshToken;
		Uid = StoredRecord.Uid;
		AccountKind = FAuthRules::AccountKindFromProvider(StoredRecord.Provider);
	}
	if (!RefreshToken.IsEmpty())
	{
		RefreshIdToken();
		return;
	}

	// 익명 로그인이 꺼진 프로젝트 ― 사용자 계기(포그라운드 복귀) 없이 다시 두드리지 않는다
	if (bGuestProviderDisabled)
	{
		return;
	}
	SignUpGuest(StoredRecord.bDeletionPending ? EAuthGuestOrigin::Fresh : EAuthGuestOrigin::Rebind);
}

void UFirebaseAuthSubsystem::SignUpGuest(EAuthGuestOrigin Origin)
{
	if (ShouldSuppressRequests() || bRequestInFlight)
	{
		return;
	}
	LastStep = EAuthStep::SignUp;
	PendingGuestOrigin = Origin;
	bRequestInFlight = true;

	const TSharedRef<FJsonObject> JsonBody = MakeShared<FJsonObject>();
	JsonBody->SetBoolField(TEXT("returnSecureToken"), true);

	SendIdentityToolkit(TEXT("signUp"), SerializeAuthJson(JsonBody), TEXT("signUp"), [this](const FCloudResponse& Response)
	{
		// in-flight 해제가 억제 검사보다 먼저여야 한다 ― 잠금이 요청 중에 걸리면 플래그가 영구 true 로 남는다.
		bRequestInFlight = false;
		if (ShouldSuppressRequests()) return;

		FAuthTokenGrant Grant;
		if (!Response.bOk || !Response.Root.IsValid() || !FAuthRules::ParseSignUpResponse(*Response.Root, Grant))
		{
			const FString Code = FAuthRules::ErrorCodeOf(Response.Message).IsEmpty()
				? Response.Code : FAuthRules::ErrorCodeOf(Response.Message);
			UE_LOG(LogTemp, Error, TEXT("[FirebaseAuth] signUp fail code=%s http=%d"), *Code, Response.HttpStatus);
			if (FAuthRules::ClassifySignUpFailure(Response.HttpStatus, Response.Message) == EAuthSignUpFailure::ProviderDisabled)
			{
				HandleGuestProviderDisabled(Code);
				return;
			}
			HandleAuthFailure(Code);
			return;
		}

		bGuestProviderDisabled = false;
		UE_LOG(LogTemp, Log, TEXT("[FirebaseAuth] signUp ok origin=%s"), FAuthRules::LexGuestOrigin(PendingGuestOrigin));

		// 응답을 받자마자 저장한다(다음 단계 전에) ― 게스트는 이 refreshToken 이 계정의 유일한 열쇠다.
		// 새 게스트의 이유를 같이 남겨, 세션 전에 앱이 죽어도 다음 실행이 세이브 귀속을 같은 근거로 판정한다
		FAuthTokenRecord Next = StoredRecord;
		Next.RefreshToken = Grant.RefreshToken;
		Next.Uid = Grant.Uid;
		Next.Provider = FAuthRules::ProviderAnonymous();
		Next.GuestOrigin = PendingGuestOrigin;
		// 연결 유도 배너의 「첫 실행 3일」 기준 ― 이 기기에서 이 게스트를 만든 시각
		Next.GuestSinceUnix = FDateTime::UtcNow().ToUnixTimestamp();
		// 떠난 계정의 미완료 전환은 새 게스트와 무관하다
		Next.Switch = FAuthSwitchRecord();
		if (!PersistRecord(Next, TEXT("signUp")))
		{
			// 저장하지 못한 게스트로 진행하면 다음 실행에서 또 새 계정이 생긴다 ― 이번 실행에서는 붙지 않는다
			LockAuth(TEXT("게스트 refreshToken 을 저장하지 못했다"));
			return;
		}

		IdToken = Grant.IdToken;
		RefreshToken = Grant.RefreshToken;
		Uid = Grant.Uid;
		AccountKind = EAuthAccountKind::Guest;
		PendingExpiresIn = Grant.ExpiresInSeconds;
		bNeedSession = true;
		PostSession();
	});
}

void UFirebaseAuthSubsystem::RefreshIdToken()
{
	if (ShouldSuppressRequests() || bRequestInFlight)
	{
		return;
	}
	if (RefreshToken.IsEmpty() || WebApiKey.IsEmpty())
	{
		SignIn();
		return;
	}

	LastStep = EAuthStep::Refresh;
	bRequestInFlight = true;
	SendSecureTokenRefresh(RefreshToken, [this](const FCloudResponse& Response)
	{
		bRequestInFlight = false;
		if (ShouldSuppressRequests()) return;

		FAuthTokenGrant Grant;
		if (!Response.bOk || !Response.Root.IsValid() || !FAuthRules::ParseRefreshResponse(*Response.Root, Grant))
		{
			bAuthReady = false;
			const EAuthRefreshFailure Failure = FAuthRules::ClassifyRefreshFailure(Response.HttpStatus, Response.Message);
			const FString Code = FAuthRules::ErrorCodeOf(Response.Message).IsEmpty()
				? Response.Code : FAuthRules::ErrorCodeOf(Response.Message);
			if (Failure == EAuthRefreshFailure::Transient)
			{
				// 모르는 400 은 확정 근거가 없다 ― 재시도하되 크게 남긴다(키 제한·API 비활성 등 설정 문제의 신호)
				if (Response.HttpStatus == 400)
				{
					UE_LOG(LogTemp, Error, TEXT("[FirebaseAuth] refresh fail class=transient code=%s http=400 ― 모르는 코드, 계정은 그대로 두고 재시도"), *Code);
				}
				else
				{
					UE_LOG(LogTemp, Warning, TEXT("[FirebaseAuth] refresh fail class=transient code=%s http=%d"), *Code, Response.HttpStatus);
				}
				HandleAuthFailure(Code);
				return;
			}
			UE_LOG(LogTemp, Error, TEXT("[FirebaseAuth] refresh fail class=definitive code=%s http=%d"), *Code, Response.HttpStatus);
			HandleRefreshDefinitive(Failure, Code);
			return;
		}

		UE_LOG(LogTemp, Log, TEXT("[FirebaseAuth] refresh ok expiresIn=%lld"), Grant.ExpiresInSeconds);
		ApplyTokens(Grant);
	});
}

void UFirebaseAuthSubsystem::ApplyTokens(const FAuthTokenGrant& Grant)
{
	IdToken = Grant.IdToken;
	PendingExpiresIn = Grant.ExpiresInSeconds;
	// securetoken 은 보통 같은 refreshToken 을 돌려주지만 바뀌면 저장소도 바꾼다
	if (!Grant.RefreshToken.IsEmpty() && Grant.RefreshToken != RefreshToken)
	{
		RefreshToken = Grant.RefreshToken;
		EnsureRecordLoaded();
		FAuthTokenRecord Next = StoredRecord;
		Next.RefreshToken = RefreshToken;
		PersistRecord(Next, TEXT("refresh.rotate"));
	}

	if (bNeedSession)
	{
		PostSession();
		return;
	}
	FinishAfterTokens(Grant.ExpiresInSeconds);
}

void UFirebaseAuthSubsystem::FinishAfterTokens(int64 ExpiresInSeconds)
{
	ConsecutiveFailures = 0;
	// ⚠ 갱신 성공은 "요청 401" 카운터를 리셋하지 않는다 ― 갓 발급된 토큰에도 401 이면 그게 무한 루프였다
	RetryState.OnTokensApplied();
	ScheduleRefresh(ExpiresInSeconds);

	if (AfterTokens == EAuthAfterTokens::ResumeSwitchDownload)
	{
		AfterTokens = EAuthAfterTokens::BecomeReady;
		ResumeSwitchDownload();
		return;
	}

	bAuthReady = true;
	OnAuthReady.Broadcast(true);
	FlushPendingRetries(/*bRecovered=*/true);

	if (bAnnounceLinkWhenReady && AccountKind == EAuthAccountKind::Google)
	{
		bAnnounceLinkWhenReady = false;
		OnGoogleLinked.Broadcast();
	}
}

void UFirebaseAuthSubsystem::ScheduleRefresh(int64 ExpiresInSeconds)
{
	// 만료 10분 전, 최대 50분 뒤 선갱신(설계서 §3.2)
	const float RefreshDelay = FMath::Clamp(static_cast<float>(ExpiresInSeconds) - 600.0f, 60.0f, 3000.0f);
	if (UGameInstance* GI = GetGameInstance())
	{
		FTimerManager& Timers = GI->GetTimerManager();
		Timers.ClearTimer(RefreshTimerHandle);
		Timers.SetTimer(RefreshTimerHandle, this, &UFirebaseAuthSubsystem::RefreshIdToken, RefreshDelay, false);
	}
}

void UFirebaseAuthSubsystem::ClearRefreshTimer()
{
	if (FTimerManager* Timers = CGTimer::GetLive(GetGameInstance()))
	{
		Timers->ClearTimer(RefreshTimerHandle);
	}
}

void UFirebaseAuthSubsystem::PostSession()
{
	if (ShouldSuppressRequests() || bRequestInFlight)
	{
		return;
	}
	LastStep = EAuthStep::Session;
	bRequestInFlight = true;
	SendSessionRequest(IdToken, [this](const FCloudResponse& Response)
	{
		bRequestInFlight = false;
		if (ShouldSuppressRequests()) return;

		const FName Code = Response.Code.IsEmpty() ? NAME_None : FName(*Response.Code);
		if (!Response.bOk || !Response.Root.IsValid())
		{
			UE_LOG(LogTemp, Error, TEXT("[FirebaseAuth] session fail code=%s http=%d"), *Response.Code, Response.HttpStatus);
			if (Code == CloudErr::AccountBanned)
			{
				NotifyAccountBanned();
				return;
			}
			// 삭제를 요청했던 계정이 삭제 중으로 막혔다 ― 앞 요청이 중간에 끊겼다. 같은 요청(멱등)으로 남은 단계를 끝낸다
			EnsureRecordLoaded();
			if (Response.HttpStatus == 403 && StoredRecord.bDeletionPending && !bDeletionResumeTried && !IdToken.IsEmpty())
			{
				bDeletionResumeTried = true;
				UE_LOG(LogTemp, Warning, TEXT("[Account] 삭제 표식이 있는 계정의 세션이 거절됐다(code=%s) ― 삭제를 마저 요청한다"), *Response.Code);
				SendAccountDeletion(/*bResume=*/true, nullptr);
				return;
			}
			// 관리자 계정·삭제 중·연결은 있는데 플레이어가 없음 ― 재시도로 풀리지 않는다
			if (Response.HttpStatus == 403)
			{
				LockAuth(FString::Printf(TEXT("세션 거절 code=%s ― 이 계정으로는 서버를 이용할 수 없다"), *Response.Code));
				return;
			}
			// 토큰이 만료됐거나 검증되지 않았다 ― 갱신부터 다시(세션은 이어서)
			if (Response.HttpStatus == 401)
			{
				bNeedSession = true;
				LastStep = EAuthStep::Refresh;
			}
			HandleAuthFailure(Response.Code);
			return;
		}

		FAuthSessionInfo Info;
		if (!FAuthRules::ParseSessionResponse(*Response.Root, Info))
		{
			UE_LOG(LogTemp, Error, TEXT("[FirebaseAuth] session fail code=INTERNAL ― pid 누락"));
			HandleAuthFailure(TEXT("INTERNAL"));
			return;
		}
		HandleSessionEstablished(Info);
	});
}

void UFirebaseAuthSubsystem::HandleSessionEstablished(const FAuthSessionInfo& Info)
{
	UE_LOG(LogTemp, Log, TEXT("[FirebaseAuth] session ok pid=%s isNew=%d provider=%s claims=%d"),
		*FAuthRules::ShortPid(Info.Pid), Info.bIsNew ? 1 : 0, *Info.Provider, Info.bClaimsUpdated ? 1 : 0);

	// 차단은 계정 단위다 ― 다른 pid 로 세션이 열렸으면 잠금을 푼다
	if (bAccountBanned && !Info.Pid.Equals(BannedPid, ESearchCase::CaseSensitive))
	{
		bAccountBanned = false;
		BannedPid.Empty();
		RetryState.ClearBackoff();
		UE_LOG(LogTemp, Log, TEXT("[FirebaseAuth] 다른 pid 로 전환 — 차단 잠금 해제"));
	}

	Pid = Info.Pid;
	DisplayName = Info.DisplayName;
	AccountKind = FAuthRules::AccountKindFromProvider(Info.Provider);
	bNeedSession = false;
	bAwaitingGoogleRelogin = false;

	EnsureRecordLoaded();
	const EAuthGuestOrigin Origin = StoredRecord.GuestOrigin;

	// 세이브 귀속 2차 확인(설계 §6.1) ― 남의 진행을 이 계정으로 저장·보고하지 않는다
	FString ResetFromOwner;
	ESaveOwnerAtSession Verdict = ESaveOwnerAtSession::Keep;
	if (USaveLoadManager* SaveMgr = GetGameInstance()->GetSubsystem<USaveLoadManager>())
	{
		Verdict = SaveMgr->ConfirmOwnerForSession(Pid, Origin, StoredRecord.bDeletionPending, ResetFromOwner);
	}
	const bool bResumeDownload = StoredRecord.Switch.Stage == EAuthSwitchStage::Downloading
		&& StoredRecord.Switch.ToPid.Equals(Pid, ESearchCase::CaseSensitive);
	// 삭제를 요청했던 그 계정으로 세션이 열렸다 = 서버는 삭제를 시작하지 않았다(시작했으면 세션이 403 이다)
	const bool bDeletionIncomplete = FAuthRules::IsDeletionIncompleteAtSession(StoredRecord.bDeletionPending, Origin, StoredRecord.LastPid, Pid);

	// lastPid·provider·새 게스트 표시 해제(+ 다시 시작이면 전환 기록)를 한 번에 쓴다
	FAuthTokenRecord Next = StoredRecord;
	Next.RefreshToken = RefreshToken;
	Next.Uid = Uid;
	Next.LastPid = Pid;
	Next.Provider = Info.Provider;
	Next.GuestOrigin = EAuthGuestOrigin::None;
	// 세션이 열렸으면 삭제 표식은 할 일을 다 했다 ― 삭제 뒤 새 계정이거나, 삭제가 일어나지 않은 같은 계정이다(귀속 판정은 위에서 표식을 이미 읽었다)
	Next.bDeletionPending = false;
	if (Verdict == ESaveOwnerAtSession::Reset)
	{
		Next.Switch.FromPid = ResetFromOwner;
		Next.Switch.ToPid = Pid;
		Next.Switch.Stage = EAuthSwitchStage::Fresh;
		Next.Switch.Generation = 0;
	}
	PersistRecord(Next, TEXT("session"));
	OnProfileChanged.Broadcast();
	BroadcastAccountState();

	if (Verdict == ESaveOwnerAtSession::Reset)
	{
		HaltForRestart(EAuthRestartReason::OwnerChanged);
		return;
	}

	if (bDeletionIncomplete)
	{
		UE_LOG(LogTemp, Warning, TEXT("[Account] delete fail code=NOT_REACHED pid=%s ― 삭제를 요청했던 계정이 그대로 있다(요청이 서버에 닿지 않았다)"),
			*FAuthRules::ShortPid(Pid));
		FAuthNotice Notice = MakeNotice(EAuthNoticeKind::AccountDeletionIncomplete, EAuthNoticeButtons::Ok,
			NSLOCTEXT("FirebaseAuth", "DeletionIncompleteTitle", "계정 삭제"),
			NSLOCTEXT("FirebaseAuth", "DeletionIncompleteBody", "계정 삭제가 완료되지 않았습니다. 삭제하려면 설정에서 다시 요청해 주세요."));
		PresentNotice(MoveTemp(Notice));
	}

	AfterTokens = bResumeDownload ? EAuthAfterTokens::ResumeSwitchDownload : EAuthAfterTokens::BecomeReady;
	if (bResumeDownload)
	{
		UE_LOG(LogTemp, Warning, TEXT("[FirebaseAuth] 계정 전환 마무리 ― 백업 받기부터 이어 간다 pid=%s"), *FAuthRules::ShortPid(Pid));
	}

	// 클레임이 방금 붙었다 ― 지금 토큰에는 pid 가 없어 플레이어 라우트가 401 이다. 강제 갱신 1회
	if (Info.bClaimsUpdated)
	{
		RefreshIdToken();
		return;
	}
	FinishAfterTokens(PendingExpiresIn);
}

void UFirebaseAuthSubsystem::HandleRefreshDefinitive(EAuthRefreshFailure Failure, const FString& Code)
{
	EnsureRecordLoaded();
	const EAuthAccountKind StoredKind = FAuthRules::AccountKindFromProvider(StoredRecord.Provider);
	const EAuthAccountKind Kind = StoredKind != EAuthAccountKind::None ? StoredKind : AccountKind;

	switch (FAuthRules::RecoveryFor(Failure, Kind, StoredRecord.bDeletionPending))
	{
	case EAuthRecoveryAction::NewGuestRebind:
		IdToken.Empty();
		RefreshToken.Empty();
		Uid.Empty();
		PresentNotice(MakeNotice(EAuthNoticeKind::TokenLostNewGuest, EAuthNoticeButtons::Ok,
			NSLOCTEXT("FirebaseAuth", "TokenInvalidTitle", "계정 확인"),
			NSLOCTEXT("FirebaseAuth", "TokenInvalidBody", "계정 정보를 찾을 수 없어 새로 시작합니다.")));
		SignUpGuest(EAuthGuestOrigin::Rebind);
		return;

	case EAuthRecoveryAction::NewGuestFresh:
		IdToken.Empty();
		RefreshToken.Empty();
		Uid.Empty();
		PresentNotice(MakeNotice(EAuthNoticeKind::AccountGoneNewGuest, EAuthNoticeButtons::Ok,
			NSLOCTEXT("FirebaseAuth", "UserNotFoundTitle", "계정 확인"),
			NSLOCTEXT("FirebaseAuth", "UserNotFoundBody", "계정이 삭제되었습니다. 새 계정으로 시작합니다.")));
		SignUpGuest(EAuthGuestOrigin::Fresh);
		return;

	case EAuthRecoveryAction::FinishDeletion:
		FinishDeletedAccount(TEXT("refresh"));
		return;

	case EAuthRecoveryAction::GoogleRelogin:
		BeginGoogleRelogin();
		return;

	case EAuthRecoveryAction::Lock:
		UE_LOG(LogTemp, Error, TEXT("[FirebaseAuth] refresh fail code=%s ― 비활성 계정. 차단과 같은 영구 잠금(새 게스트를 만들지 않는다)"), *Code);
		NotifyAccountBanned();
		return;

	default:
		HandleAuthFailure(Code);
		return;
	}
}

void UFirebaseAuthSubsystem::HandleGuestProviderDisabled(const FString& Code)
{
	bAuthReady = false;
	bGuestProviderDisabled = true;
	// 포그라운드 복귀 1회마다 한 번 더 시도할 수 있게 실패 잠금 상태로 둔다(자동 재시도 없음)
	ConsecutiveFailures = FailureThreshold;
	UE_LOG(LogTemp, Error,
		TEXT("[FirebaseAuth] signUp fail code=%s ― 이 프로젝트에서 익명 로그인이 꺼져 있다(Firebase 콘솔 Authentication → Anonymous). 자동 재시도 없이 잠근다"),
		*Code);
	FlushPendingRetries(/*bRecovered=*/false);
	OnAuthReady.Broadcast(false);
	BroadcastAccountState();
	if (!bGuestProviderNoticeShown)
	{
		bGuestProviderNoticeShown = true;
		PresentNotice(MakeNotice(EAuthNoticeKind::GuestProviderDisabled, EAuthNoticeButtons::Ok,
			NSLOCTEXT("FirebaseAuth", "GuestDisabledTitle", "서버 연결"),
			NSLOCTEXT("FirebaseAuth", "GuestDisabledBody", "지금은 새 계정을 만들 수 없습니다. 잠시 후 게임을 다시 실행해 주세요.")));
	}
}

void UFirebaseAuthSubsystem::HandleAuthFailure(const FString& Code)
{
	bAuthReady = false;
	++ConsecutiveFailures;

	if (ConsecutiveFailures >= FailureThreshold)
	{
		UE_LOG(LogTemp, Error, TEXT("[FirebaseAuth] auth fail code=%s — %d회 연속 실패로 서버 기능을 잠금(포그라운드 복귀 때 다시 시도)"),
			*Code, ConsecutiveFailures);
		FlushPendingRetries(/*bRecovered=*/false);
		OnAuthReady.Broadcast(false);
		return;
	}

	// 같은 단계를 다시 밟는다 ― 새 계정을 만들지 않는다(일시 장애로 게스트를 버리지 않는다, 반목표 1)
	switch (LastStep)
	{
	case EAuthStep::SignUp:
		SignUpGuest(PendingGuestOrigin);
		return;
	case EAuthStep::Session:
		PostSession();
		return;
	default:
		RefreshIdToken();
		return;
	}
}

void UFirebaseAuthSubsystem::LockAuth(const FString& Reason)
{
	bAuthReady = false;
	ConsecutiveFailures = FMath::Max(ConsecutiveFailures, FailureThreshold);
	UE_LOG(LogTemp, Error, TEXT("[FirebaseAuth] auth locked — %s"), *Reason);
	FlushPendingRetries(/*bRecovered=*/false);
	OnAuthReady.Broadcast(false);
}

bool UFirebaseAuthSubsystem::NotifyAuthRejected(const FString& Code, FAuthRetryCallback RetryOnce)
{
	// false 를 돌려줄 때는 RetryOnce 를 부르지 않는다 ― 호출부가 반환값을 보고 지금 실패를 처리하므로,
	// 콜백까지 부르면 같은 요청의 실패가 두 번 전달된다(완료 콜백 2회·재시도 예약 2회)
	if (ShouldSuppressRequests() || SwitchFlow.IsBusy())
	{
		return false;
	}

	bAuthReady = false;

	// 재인증 직후에 또 401 이면 루프다 ― N회에서 요청을 끊는다(보안 리뷰 낮음13)
	if (RetryState.OnRequestRejected())
	{
		UE_LOG(LogTemp, Error,
			TEXT("[FirebaseAuth] backoff lock code=%s — 갓 발급된 토큰이 %d회 연속 401. 재인증을 중단한다(포그라운드 복귀 시 재시도)"),
			*Code, FCloudAuthRetryState::PostReauthRejectionThreshold);
		FlushPendingRetries(/*bRecovered=*/false);
		OnAuthReady.Broadcast(false);
		return false;
	}

	if (RetryState.bBackoffLocked)
	{
		// 이미 잠겨 있다 ― 재인증을 새로 시작하지 않는다
		return false;
	}

	bool bScheduled = false;
	if (RetryOnce)
	{
		// 상한을 넘긴 요청은 예약하지 않는다 ― false 반환으로 호출부가 pending 을 직접 푼다
		if (PendingRetries.Num() < MaxPendingRetries)
		{
			PendingRetries.Add(RetryOnce);
			bScheduled = true;
		}
	}

	// AUTH_EXPIRED 는 갱신만. AUTH_INVALID·AUTH_REQUIRED 는 클레임이 빠진 토큰일 수 있어 세션까지 다시 연다(설계 §3.2)
	if (Code != TEXT("AUTH_EXPIRED"))
	{
		bNeedSession = true;
	}
	RefreshIdToken();
	return bScheduled;
}

void UFirebaseAuthSubsystem::NotifyAuthAccepted()
{
	RetryState.OnRequestAccepted();
}

void UFirebaseAuthSubsystem::ClearAuthBackoff()
{
	if (ShouldSuppressRequests(/*bIgnoreBackoffLock=*/true)) return;

	// 갱신·가입·세션 연속 실패 잠금(HandleAuthFailure)도 스스로 풀리지 않는다 ― 일시적 끊김 뒤 같은 사용자 계기로 다시 붙는다
	const bool bFailureLocked = !bAuthReady && !bRequestInFlight && ConsecutiveFailures >= FailureThreshold;
	if (!RetryState.bBackoffLocked && !bFailureLocked)
	{
		return;
	}

	RetryState.ClearBackoff();
	ConsecutiveFailures = 0;
	// 익명 로그인이 꺼져 있던 실행도 사용자 계기 1회마다 한 번은 다시 시도한다(그사이 콘솔에서 켰을 수 있다)
	bGuestProviderDisabled = false;
	UE_LOG(LogTemp, Warning, TEXT("[FirebaseAuth] backoff cleared — 재인증을 다시 시도한다"));
	SignIn();
}

void UFirebaseAuthSubsystem::NotifyAccountBanned()
{
	if (bAccountBanned)
	{
		return;
	}

	EnsureRecordLoaded();
	bAccountBanned = true;
	BannedPid = Pid.IsEmpty() ? StoredRecord.LastPid : Pid;

	// 남은 토큰으로 요청이 새지 않게 비운다 ― 정지 계정의 쓰기는 어떤 경로로 보내도 같은 거절이다.
	// 저장소의 refreshToken 은 지우지 않는다 ― 해제되면 다음 실행에 같은 게스트로 돌아와야 한다(설계 §3.7)
	bAuthReady = false;
	IdToken.Empty();
	ClearRefreshTimer();

	UE_LOG(LogTemp, Error,
		TEXT("[FirebaseAuth] account banned code=ACCOUNT_BANNED pid=%s — 서버 기능 영구 잠금(갱신·세션 중단, 다른 pid 로 전환할 때만 해제)"),
		*FAuthRules::ShortPid(BannedPid));
	FlushPendingRetries(/*bRecovered=*/false);
	OnAuthReady.Broadcast(false);
}

void UFirebaseAuthSubsystem::FlushPendingRetries(bool bRecovered)
{
	if (PendingRetries.Num() == 0)
	{
		return;
	}

	TArray<FAuthRetryCallback> Retries = MoveTemp(PendingRetries);
	PendingRetries.Empty();

	for (const FAuthRetryCallback& Retry : Retries)
	{
		if (Retry)
		{
			Retry(bRecovered);
		}
	}
}

// ============================================================================
// Google 연결 · 전환 (설계 §3.4 · §6.4)
// ============================================================================

void UFirebaseAuthSubsystem::LinkOrSwitchGoogle(FOnGoogleLinkResult OnDone)
{
	const auto Finish = [&OnDone](EGoogleLinkOutcome Outcome)
	{
		if (OnDone)
		{
			OnDone(Outcome);
		}
	};

	if (UCGDevSettings::IsOfflineMode() || IsCaptureIsolated() || bHalted)
	{
		Finish(EGoogleLinkOutcome::Unsupported);
		return;
	}
	// 공용 확인 창이 다른 대화상자에 밀려 닫혔으면 그 전환 확인은 결정 없이 끝난 것이다 ― 대기 상태를 먼저 정리한다
	TryFlushNotices();
	if (SwitchFlow.IsBusy() || FGoogleSignInBridge::IsRequestInFlight() || bRequestInFlight || bDeletionInFlight)
	{
		Finish(EGoogleLinkOutcome::Busy);
		return;
	}
	if (GoogleServerClientId.IsEmpty() || WebApiKey.IsEmpty())
	{
		UE_LOG(LogTemp, Error, TEXT("[FirebaseAuth] google link fail code=CONFIG ― DefaultGame.ini [%s] GoogleServerClientId/WebApiKey 미설정"), AuthIniSection);
		Finish(EGoogleLinkOutcome::Failed);
		return;
	}

	EGoogleRequestMode Mode = EGoogleRequestMode::LinkFirst;
	if (bAwaitingGoogleRelogin)
	{
		Mode = EGoogleRequestMode::Relogin;
	}
	else if (bAccountBanned || AccountKind == EAuthAccountKind::Google)
	{
		// 차단된 계정은 연결해도 같은 pid 라 의미가 없다 ― 다른 계정으로 바꾸는 길만 연다
		Mode = EGoogleRequestMode::SwitchOnly;
	}
	else if (!bAuthReady || IdToken.IsEmpty())
	{
		// 게스트로 로그인되기 전에는 연결할 대상이 없다
		Finish(EGoogleLinkOutcome::Busy);
		return;
	}

	TWeakObjectPtr<UFirebaseAuthSubsystem> WeakSelf(this);
	FGoogleSignInBridge::RequestIdToken(GoogleServerClientId, [WeakSelf, Mode, OnDone](const FGoogleIdTokenResult& Result)
	{
		UFirebaseAuthSubsystem* Self = WeakSelf.Get();
		if (!Self)
		{
			return;
		}
		if (!Result.bOk)
		{
			EGoogleLinkOutcome Outcome = EGoogleLinkOutcome::Failed;
			switch (Result.ErrorKind)
			{
			case EGoogleIdTokenErrorKind::Cancelled:    Outcome = EGoogleLinkOutcome::Cancelled; break;
			case EGoogleIdTokenErrorKind::NoCredential: Outcome = EGoogleLinkOutcome::NoCredential; break;
			case EGoogleIdTokenErrorKind::Unsupported:  Outcome = EGoogleLinkOutcome::Unsupported; break;
			default: break;
			}
			if (Outcome == EGoogleLinkOutcome::Cancelled)
			{
				UE_LOG(LogTemp, Log, TEXT("[FirebaseAuth] google link cancel"));
			}
			else
			{
				UE_LOG(LogTemp, Warning, TEXT("[FirebaseAuth] google link fail code=%s"), LexToString(Result.ErrorKind));
			}
			if (OnDone)
			{
				OnDone(Outcome);
			}
			return;
		}
		Self->HandleGoogleIdToken(Mode, Result.IdToken, OnDone);
	});
}

void UFirebaseAuthSubsystem::HandleGoogleIdToken(EGoogleRequestMode Mode, const FString& GoogleIdToken, FOnGoogleLinkResult OnDone)
{
	PendingGoogleIdToken = GoogleIdToken;
	switch (Mode)
	{
	case EGoogleRequestMode::SwitchOnly:
		OfferSwitch(/*bFromGoogle=*/AccountKind == EAuthAccountKind::Google);
		if (OnDone)
		{
			OnDone(EGoogleLinkOutcome::NeedsSwitchConfirm);
		}
		return;

	case EGoogleRequestMode::Relogin:
		SendSignInWithIdp(GoogleIdToken, FString(), [this, OnDone](const FCloudResponse& Response)
		{
			HandleReloginResponse(Response, OnDone);
		});
		return;

	default:
		// 연결 시도 ― 지금 게스트의 idToken 을 실어 같은 사용자에 Google 자격을 붙인다
		SendSignInWithIdp(GoogleIdToken, IdToken, [this, OnDone](const FCloudResponse& Response)
		{
			HandleLinkResponse(Response, OnDone);
		});
		return;
	}
}

void UFirebaseAuthSubsystem::HandleLinkResponse(const FCloudResponse& Response, FOnGoogleLinkResult OnDone)
{
	const FAuthIdpResult Idp = FAuthRules::ParseSignInWithIdpResponse(Response.HttpStatus, Response.Root.Get(), Response.Message);
	const auto Finish = [&OnDone](EGoogleLinkOutcome Outcome)
	{
		if (OnDone)
		{
			OnDone(Outcome);
		}
	};

	if (Idp.Outcome == EAuthIdpOutcome::AlreadyLinked)
	{
		UE_LOG(LogTemp, Log, TEXT("[FirebaseAuth] google link conflict ― 이 Google 계정은 다른 플레이어다. 전환 확인"));
		OfferSwitch(/*bFromGoogle=*/false);
		Finish(EGoogleLinkOutcome::NeedsSwitchConfirm);
		return;
	}
	if (Idp.Outcome != EAuthIdpOutcome::Signed)
	{
		PendingGoogleIdToken.Empty();
		if (Idp.ErrorCode.StartsWith(TEXT("INVALID_IDP_RESPONSE")))
		{
			UE_LOG(LogTemp, Error, TEXT("[FirebaseAuth] google link fail code=%s ― Google 토큰의 aud 가 이 프로젝트의 웹 클라이언트 ID 와 다르다(GoogleServerClientId 확인)"),
				*Idp.ErrorCode);
		}
		else
		{
			UE_LOG(LogTemp, Error, TEXT("[FirebaseAuth] google link fail code=%s http=%d"), *Idp.ErrorCode, Response.HttpStatus);
		}
		FAuthNotice FailNotice = MakeNotice(EAuthNoticeKind::GoogleLinkFailed, EAuthNoticeButtons::Ok,
			NSLOCTEXT("FirebaseAuth", "LinkFailTitle", "Google 계정"),
			NSLOCTEXT("FirebaseAuth", "LinkFailBody", "Google 계정을 연결하지 못했습니다. 잠시 후 다시 시도해 주세요."));
		FailNotice.View.Code = Idp.ErrorCode;
		PresentNotice(MoveTemp(FailNotice));
		Finish(EGoogleLinkOutcome::Failed);
		return;
	}
	// 연결이면 같은 사용자가 돌아온다 ― 다른 사용자면 연결이 아니므로 그 토큰은 버린다
	if (!Idp.Grant.Uid.Equals(Uid, ESearchCase::CaseSensitive))
	{
		PendingGoogleIdToken.Empty();
		UE_LOG(LogTemp, Error, TEXT("[FirebaseAuth] google link fail code=UID_MISMATCH ― 연결 응답이 다른 사용자다. 토큰을 버린다"));
		Finish(EGoogleLinkOutcome::Failed);
		return;
	}

	PendingGoogleIdToken.Empty();
	UE_LOG(LogTemp, Log, TEXT("[FirebaseAuth] google link ok"));
	FAuthTokenRecord Next = StoredRecord;
	Next.RefreshToken = Idp.Grant.RefreshToken;
	Next.Uid = Idp.Grant.Uid;
	Next.Provider = FAuthRules::ProviderGoogle();
	PersistRecord(Next, TEXT("google.link"));

	IdToken = Idp.Grant.IdToken;
	RefreshToken = Idp.Grant.RefreshToken;
	PendingExpiresIn = Idp.Grant.ExpiresInSeconds;
	AccountKind = EAuthAccountKind::Google;
	OnProfileChanged.Broadcast();
	BroadcastAccountState();

	// 서버의 계정 종류를 올린다(google.com, linkedAt). 연결 응답의 토큰에는 이미 pid 클레임이 실려 있다
	bNeedSession = true;
	bAnnounceLinkWhenReady = true;
	AfterTokens = EAuthAfterTokens::BecomeReady;
	PostSession();
	Finish(EGoogleLinkOutcome::Linked);
}

void UFirebaseAuthSubsystem::BeginGoogleRelogin()
{
	bAwaitingGoogleRelogin = true;
	bAuthReady = false;
	IdToken.Empty();
	// 포그라운드 복귀가 같은 안내를 다시 띄울 수 있게 실패 잠금 상태로 둔다
	ConsecutiveFailures = FailureThreshold;
	FlushPendingRetries(/*bRecovered=*/false);
	OnAuthReady.Broadcast(false);
	UE_LOG(LogTemp, Warning, TEXT("[FirebaseAuth] Google 계정 로그인이 만료됐다 ― 다시 로그인을 기다린다(새 게스트를 만들지 않는다)"));

	BroadcastAccountState();

	FAuthNotice Notice = MakeNotice(EAuthNoticeKind::GoogleRelogin, EAuthNoticeButtons::ConfirmCancel,
		NSLOCTEXT("FirebaseAuth", "ReloginTitle", "Google 계정"),
		NSLOCTEXT("FirebaseAuth", "ReloginBody", "Google 계정 로그인이 만료되었습니다. 다시 로그인해 주세요."));
	Notice.View.ConfirmLabel = NSLOCTEXT("FirebaseAuth", "ReloginConfirm", "로그인");
	Notice.View.CancelLabel = NSLOCTEXT("FirebaseAuth", "ReloginCancel", "나중에");
	TWeakObjectPtr<UFirebaseAuthSubsystem> WeakSelf(this);
	Notice.OnConfirm = [WeakSelf]()
	{
		if (UFirebaseAuthSubsystem* Self = WeakSelf.Get())
		{
			Self->LinkOrSwitchGoogle();
		}
	};
	PresentNotice(MoveTemp(Notice));
}

void UFirebaseAuthSubsystem::HandleReloginResponse(const FCloudResponse& Response, FOnGoogleLinkResult OnDone)
{
	PendingGoogleIdToken.Empty();
	const FAuthIdpResult Idp = FAuthRules::ParseSignInWithIdpResponse(Response.HttpStatus, Response.Root.Get(), Response.Message);
	if (Idp.Outcome != EAuthIdpOutcome::Signed)
	{
		UE_LOG(LogTemp, Error, TEXT("[FirebaseAuth] google link fail code=%s http=%d (재로그인)"), *Idp.ErrorCode, Response.HttpStatus);
		if (OnDone)
		{
			OnDone(EGoogleLinkOutcome::Failed);
		}
		return;
	}
	if (FAuthRules::TokenMayCarryAdminClaim(Idp.Grant.IdToken))
	{
		UE_LOG(LogTemp, Error, TEXT("[FirebaseAuth] google link fail code=ADMIN_ACCOUNT ― 운영자 계정은 게임 계정이 될 수 없다. 토큰을 버린다"));
		if (OnDone)
		{
			OnDone(EGoogleLinkOutcome::Failed);
		}
		return;
	}

	EnsureRecordLoaded();
	if (Idp.Grant.Uid.Equals(StoredRecord.Uid, ESearchCase::CaseSensitive))
	{
		UE_LOG(LogTemp, Log, TEXT("[FirebaseAuth] google link ok (재로그인 ― 같은 계정)"));
		FAuthTokenRecord Next = StoredRecord;
		Next.RefreshToken = Idp.Grant.RefreshToken;
		PersistRecord(Next, TEXT("google.relogin"));
		IdToken = Idp.Grant.IdToken;
		RefreshToken = Idp.Grant.RefreshToken;
		Uid = Idp.Grant.Uid;
		PendingExpiresIn = Idp.Grant.ExpiresInSeconds;
		bAwaitingGoogleRelogin = false;
		ConsecutiveFailures = 0;
		bNeedSession = true;
		AfterTokens = EAuthAfterTokens::BecomeReady;
		PostSession();
		if (OnDone)
		{
			OnDone(EGoogleLinkOutcome::Relogged);
		}
		return;
	}

	// 다른 Google 계정을 골랐다 ― ② 는 이미 끝났으니 토큰을 메모리에만 두고 전환 확인을 받는다
	bHasHeldSwitchGrant = true;
	HeldSwitchGrant = Idp.Grant;
	OfferSwitch(/*bFromGoogle=*/true);
	if (OnDone)
	{
		OnDone(EGoogleLinkOutcome::NeedsSwitchConfirm);
	}
}

void UFirebaseAuthSubsystem::OfferSwitch(bool bFromGoogle)
{
	SwitchFlow.Offer(bFromGoogle);

	// 확인을 두 번 받는다 ― 이 첫 창은 결정만, 불러올 진행은 다시 시작 창이 보여 준다(설계 §3.4).
	// Google 계정의 진행은 클라우드 백업으로 그 계정에 남는다 ― 백업이 실제로 있을 때만 「남아 있습니다」라고 말한다
	UCloudSaveSubsystem* CloudSave = GetGameInstance()->GetSubsystem<UCloudSaveSubsystem>();
	const bool bBackupUsable = bFromGoogle && CloudSave && CloudSave->HasUsableBackup();
	const EAuthSwitchWarning Warning = FAuthRules::SwitchWarningFor(bFromGoogle, bBackupUsable);
	if (bFromGoogle && CloudSave)
	{
		// 마지막 백업 이후 진행도 남기려고 확인을 기다리는 동안 한 번 올린다(확인하면 ① 정지가 다음 업로드를 막는다)
		CloudSave->RequestUploadNow(TEXT("switch"));
	}

	FText Body;
	switch (Warning)
	{
	case EAuthSwitchWarning::GoogleProgressKept:
		Body = NSLOCTEXT("FirebaseAuth", "SwitchConfirmBodyGoogleKept",
			"고른 Google 계정으로 바꿀까요?\n지금 진행은 이 Google 계정에 남아 있어 나중에 다시 불러올 수 있습니다.\n마지막 백업 이후의 진행은 남지 않을 수 있습니다.");
		break;
	case EAuthSwitchWarning::GoogleNotBackedUp:
		Body = NSLOCTEXT("FirebaseAuth", "SwitchConfirmBodyGoogle",
			"고른 Google 계정으로 바꿀까요?\n지금 진행은 아직 이 Google 계정에 백업되지 않아 사라지고 되돌릴 수 없습니다.");
		break;
	default:
		Body = NSLOCTEXT("FirebaseAuth", "SwitchConfirmBodyGuest",
			"이 Google 계정에는 다른 진행이 있습니다. 불러올까요?\n지금 기기의 게스트 진행은 사라지고 되돌릴 수 없습니다.");
		break;
	}

	FAuthNotice Notice = MakeNotice(EAuthNoticeKind::SwitchConfirm, EAuthNoticeButtons::ConfirmCancel,
		NSLOCTEXT("FirebaseAuth", "SwitchConfirmTitle", "계정 불러오기"), Body);
	Notice.View.SwitchWarning = Warning;
	Notice.View.ConfirmLabel = NSLOCTEXT("FirebaseAuth", "SwitchConfirmButton", "불러오기");
	Notice.View.CancelLabel = NSLOCTEXT("FirebaseAuth", "SwitchCancelButton", "취소");
	TWeakObjectPtr<UFirebaseAuthSubsystem> WeakSelf(this);
	Notice.OnConfirm = [WeakSelf]()
	{
		if (UFirebaseAuthSubsystem* Self = WeakSelf.Get())
		{
			Self->ConfirmSwitch();
		}
	};
	const auto Cancel = [WeakSelf]()
	{
		if (UFirebaseAuthSubsystem* Self = WeakSelf.Get())
		{
			Self->CancelPendingSwitch();
		}
	};
	Notice.OnCancel = Cancel;
	// 확인 없이 밀려나면 결정하지 않은 것이다 ― 대기 상태로 남으면 다음 연결 버튼이 Busy 로 막힌다
	Notice.OnSuperseded = Cancel;
	PresentNotice(MoveTemp(Notice));
}

void UFirebaseAuthSubsystem::CancelPendingSwitch()
{
	if (SwitchFlow.Phase != EAuthSwitchPhase::AwaitingConfirm)
	{
		return;
	}
	SwitchFlow.Reset();
	PendingGoogleIdToken.Empty();
	bHasHeldSwitchGrant = false;
	HeldSwitchGrant = FAuthTokenGrant();
	UE_LOG(LogTemp, Log, TEXT("[FirebaseAuth] google switch cancel"));
}

void UFirebaseAuthSubsystem::ConfirmSwitch()
{
	if (!SwitchFlow.Confirm())
	{
		return;
	}

	// ① 정지 ― B 로 로그인하기 전에. 메모리의 진행은 A 의 것이다(랭킹 보고·도시 업로드·저널 전송이 토큰 게이트에서 멈춘다)
	bAuthReadyBeforeSwitch = bAuthReady;
	bAuthReady = false;
	ClearRefreshTimer();
	if (USaveLoadManager* SaveMgr = GetGameInstance()->GetSubsystem<USaveLoadManager>())
	{
		SaveMgr->SetAccountSwitchFrozen(true);
	}
	OnAuthReady.Broadcast(false);
	BroadcastAccountState();
	PresentNotice(MakeNotice(EAuthNoticeKind::SwitchProgress, EAuthNoticeButtons::None,
		NSLOCTEXT("FirebaseAuth", "SwitchProgressTitle", "계정 불러오기"),
		NSLOCTEXT("FirebaseAuth", "SwitchProgressBody", "계정을 바꾸고 있습니다. 잠시만 기다려 주세요.")));

	if (bHasHeldSwitchGrant)
	{
		const FAuthTokenGrant Grant = HeldSwitchGrant;
		bHasHeldSwitchGrant = false;
		HeldSwitchGrant = FAuthTokenGrant();
		ContinueSwitchWithGrant(Grant);
		return;
	}

	// ② 같은 Google ID 토큰으로 idToken 없이 로그인 ― B 토큰은 메모리에만
	const FString GoogleIdToken = PendingGoogleIdToken;
	PendingGoogleIdToken.Empty();
	SendSignInWithIdp(GoogleIdToken, FString(), [this](const FCloudResponse& Response)
	{
		const FAuthIdpResult Idp = FAuthRules::ParseSignInWithIdpResponse(Response.HttpStatus, Response.Root.Get(), Response.Message);
		if (Idp.Outcome != EAuthIdpOutcome::Signed)
		{
			AbortSwitch(Idp.ErrorCode, NSLOCTEXT("FirebaseAuth", "SwitchFailSignIn", "Google 계정으로 로그인하지 못했습니다."));
			return;
		}
		ContinueSwitchWithGrant(Idp.Grant);
	});
}

void UFirebaseAuthSubsystem::ContinueSwitchWithGrant(const FAuthTokenGrant& Grant)
{
	// 운영자 refreshToken 이 기기 저장소·Auto Backup 에 남지 않게 저장소에 닿기 전에 멈춘다(설계 §3.6)
	const bool bAdmin = FAuthRules::TokenMayCarryAdminClaim(Grant.IdToken);
	if (!SwitchFlow.OnSignedIn(/*bOk=*/true, bAdmin))
	{
		UE_LOG(LogTemp, Error, TEXT("[FirebaseAuth] google switch fail code=ADMIN_ACCOUNT ― 운영자 계정은 게임 계정이 될 수 없다. B 토큰을 버린다"));
		AbortSwitch(TEXT("ADMIN_ACCOUNT"), NSLOCTEXT("FirebaseAuth", "SwitchFailAdmin", "이 Google 계정은 게임 계정으로 쓸 수 없습니다."));
		return;
	}
	if (Grant.Uid.Equals(Uid, ESearchCase::CaseSensitive))
	{
		AbortSwitch(TEXT("SAME_ACCOUNT"), NSLOCTEXT("FirebaseAuth", "SwitchSameAccount", "이미 이 계정으로 플레이하고 있습니다."));
		return;
	}

	// ③ B 의 세션 ― 200 일 때만 저장소를 바꾼다
	SendSessionRequest(Grant.IdToken, [this, Grant](const FCloudResponse& Response)
	{
		FAuthSessionInfo Session;
		const bool bOk = Response.bOk && Response.Root.IsValid() && FAuthRules::ParseSessionResponse(*Response.Root, Session);
		if (!bOk)
		{
			const bool bBanned = !Response.Code.IsEmpty() && FName(*Response.Code) == CloudErr::AccountBanned;
			AbortSwitch(Response.Code.IsEmpty() ? FString::Printf(TEXT("HTTP_%d"), Response.HttpStatus) : Response.Code,
				bBanned ? NSLOCTEXT("FirebaseAuth", "SwitchFailBanned", "그 계정은 이용이 제한되어 있습니다.")
				        : NSLOCTEXT("FirebaseAuth", "SwitchFailSession", "서버에 연결하지 못했습니다."));
			return;
		}
		CommitSwitch(Grant, Session);
	});
}

void UFirebaseAuthSubsystem::CommitSwitch(const FAuthTokenGrant& Grant, const FAuthSessionInfo& Session)
{
	if (!SwitchFlow.OnSession(/*bOk=*/true))
	{
		UE_LOG(LogTemp, Warning, TEXT("[FirebaseAuth] google switch fail code=STATE ― 세션 응답이 왔지만 전환이 이미 끝났다"));
		return;
	}

	// ④ B 와 전환 기록을 한 번에 쓴다 ― 여기서부터 되돌릴 수 없다
	EnsureRecordLoaded();
	const FString FromPid = Pid.IsEmpty() ? StoredRecord.LastPid : Pid;
	const FAuthTokenRecord Next = FAuthRules::BuildSwitchCommit(StoredRecord, Grant, Session, FromPid);
	if (!PersistRecord(Next, TEXT("switch.commit")))
	{
		// 저장소가 그대로 A 다 ― 아무 일도 없었던 것이 된다
		AbortSwitch(TEXT("STORE_WRITE"), NSLOCTEXT("FirebaseAuth", "SwitchFailStore", "계정 정보를 저장하지 못했습니다."));
		return;
	}
	UE_LOG(LogTemp, Log, TEXT("[FirebaseAuth] google switch ok pid=%s"), *FAuthRules::ShortPid(Session.Pid));

	IdToken = Grant.IdToken;
	RefreshToken = Grant.RefreshToken;
	Uid = Grant.Uid;
	Pid = Session.Pid;
	DisplayName = Session.DisplayName;
	AccountKind = FAuthRules::AccountKindFromProvider(Session.Provider);
	PendingExpiresIn = Grant.ExpiresInSeconds;

	// ⑤ 백업 받기. 방금 클레임이 붙었으면 그 토큰으로는 플레이어 라우트가 401 이다 ― 갱신 1회 뒤 받는다
	if (Session.bClaimsUpdated)
	{
		SendSecureTokenRefresh(RefreshToken, [this](const FCloudResponse& Response)
		{
			FAuthTokenGrant Refreshed;
			if (Response.bOk && Response.Root.IsValid() && FAuthRules::ParseRefreshResponse(*Response.Root, Refreshed))
			{
				IdToken = Refreshed.IdToken;
				ResumeSwitchDownload();
				return;
			}
			// 받지 못해도 기록은 Downloading 이다 ― 다시 시작하면 다음 부팅이 ⑤ 부터 이어 간다
			UE_LOG(LogTemp, Warning, TEXT("[FirebaseAuth] 전환 뒤 토큰 갱신 실패 http=%d ― 다음 실행에서 백업 받기를 이어 간다"), Response.HttpStatus);
			FinishSwitchWithRestart(nullptr);
		});
		return;
	}
	ResumeSwitchDownload();
}

void UFirebaseAuthSubsystem::ResumeSwitchDownload()
{
	// 부팅 재개 경로도 같은 상태 기계를 쓴다 ― ④ 이후로 본다
	if (SwitchFlow.Phase != EAuthSwitchPhase::Committed)
	{
		SwitchFlow.Phase = EAuthSwitchPhase::Committed;
	}
	EnsureRecordLoaded();
	SwitchFlow.bSamePidRestore = StoredRecord.Switch.IsActive()
		&& StoredRecord.Switch.FromPid.Equals(StoredRecord.Switch.ToPid, ESearchCase::CaseSensitive);
	bAuthReady = false;
	ClearRefreshTimer();

	UCloudSaveSubsystem* CloudSave = GetGameInstance()->GetSubsystem<UCloudSaveSubsystem>();
	if (!CloudSave)
	{
		UE_LOG(LogTemp, Error, TEXT("[CloudSave] restore fail code=NO_SUBSYSTEM ― 클라우드 세이브 매니저가 없다(다음 실행에서 이어 간다)"));
		FinishSwitchWithRestart(nullptr);
		return;
	}
	// 전환 중에는 다른 매니저용 토큰(GetIdToken)이 비어 있다 ― 받을 계정의 토큰을 직접 넘긴다
	TWeakObjectPtr<UFirebaseAuthSubsystem> WeakSelf(this);
	CloudSave->FetchBackupForRestore(IdToken, [WeakSelf](ECloudRestoreFetch Outcome, const FCloudBackupMeta& Meta)
	{
		if (UFirebaseAuthSubsystem* Self = WeakSelf.Get())
		{
			Self->HandleRestoreFetched(Outcome, Meta);
		}
	});
}

void UFirebaseAuthSubsystem::HandleRestoreFetched(ECloudRestoreFetch Outcome, const FCloudBackupMeta& Meta)
{
	if (SwitchFlow.Phase != EAuthSwitchPhase::Committed)
	{
		return;
	}
	switch (Outcome)
	{
	case ECloudRestoreFetch::Retry:
		ScheduleSwitchDownloadRetry();
		return;

	case ECloudRestoreFetch::NoBackup:
	case ECloudRestoreFetch::DecodeFailed:
	{
		// 같은 계정 복원이면 받을 것이 없다는 뜻이다 ― 지금 진행을 그대로 쓴다(새 게임으로 바꾸면 사용자의 진행을 잃는다)
		if (SwitchFlow.bSamePidRestore)
		{
			AbortCloudRestore(Outcome == ECloudRestoreFetch::NoBackup ? TEXT("NO_BACKUP") : TEXT("DECODE"),
				Outcome == ECloudRestoreFetch::NoBackup
					? NSLOCTEXT("FirebaseAuth", "RestoreNoBackup", "클라우드에 불러올 진행이 없습니다.")
					: NSLOCTEXT("FirebaseAuth", "RestoreDecodeFail", "클라우드 진행을 읽지 못했습니다."));
			return;
		}
		// 다른 계정이면 그 계정은 새 게임이다. 깨진 백업은 서버에 남겨 둔다(다음 업로드는 세대 충돌로 덮지 못한다)
		FAuthTokenRecord Next = StoredRecord;
		Next.Switch.Stage = EAuthSwitchStage::Fresh;
		Next.Switch.Generation = 0;
		PersistRecord(Next, TEXT("switch.fresh"));
		UE_LOG(LogTemp, Log, TEXT("[CloudSave] restore fresh pid=%s ― %s"), *FAuthRules::ShortPid(Pid),
			Outcome == ECloudRestoreFetch::NoBackup ? TEXT("이 계정에는 백업이 없다(새 게임)") : TEXT("백업을 해독하지 못해 새 게임으로 시작"));
		FinishSwitchWithRestart(nullptr);
		return;
	}

	default:
		break;
	}

	FAuthTokenRecord Next = StoredRecord;
	Next.Switch.Stage = EAuthSwitchStage::Staged;
	Next.Switch.Generation = Meta.Generation;
	if (!PersistRecord(Next, TEXT("switch.staged")))
	{
		ScheduleSwitchDownloadRetry();
		return;
	}
	UE_LOG(LogTemp, Log, TEXT("[CloudSave] restore staged pid=%s generation=%lld bytes=%lld"),
		*FAuthRules::ShortPid(Pid), Meta.Generation, Meta.RawBytes);
	FinishSwitchWithRestart(&Meta);
}

void UFirebaseAuthSubsystem::ScheduleSwitchDownloadRetry()
{
	if (SwitchDownloadAttempt >= static_cast<int32>(UE_ARRAY_COUNT(AuthSwitchRetryDelays)))
	{
		// 기록은 Downloading 그대로다 ― 다시 시작하면 다음 부팅이 인증 뒤 ⑤ 부터 다시 한다
		UE_LOG(LogTemp, Warning, TEXT("[CloudSave] restore download 재시도를 다 썼다 ― 다음 실행에서 이어 간다"));
		FinishSwitchWithRestart(nullptr);
		return;
	}
	const float Delay = AuthSwitchRetryDelays[SwitchDownloadAttempt++];
	if (UGameInstance* GI = GetGameInstance())
	{
		GI->GetTimerManager().SetTimer(SwitchRetryTimerHandle, this, &UFirebaseAuthSubsystem::ResumeSwitchDownload, Delay, false);
	}
}

void UFirebaseAuthSubsystem::FinishSwitchWithRestart(const FCloudBackupMeta* Meta)
{
	const bool bSamePid = SwitchFlow.bSamePidRestore;
	SwitchFlow.Finish();
	EAuthRestartReason Reason = EAuthRestartReason::SwitchFresh;
	if (Meta && Meta->bExists)
	{
		Reason = bSamePid ? EAuthRestartReason::CloudRestoreStaged : EAuthRestartReason::SwitchStaged;
	}
	else if (StoredRecord.Switch.Stage == EAuthSwitchStage::Downloading)
	{
		Reason = EAuthRestartReason::SwitchPending;
	}
	HaltForRestart(Reason, Meta);
}

void UFirebaseAuthSubsystem::AbortSwitch(const FString& Code, const FText& Reason)
{
	UE_LOG(LogTemp, Warning, TEXT("[FirebaseAuth] google switch fail code=%s ― 저장소는 그대로, 지금 계정을 계속 쓴다"), *Code);
	SwitchFlow.Reset();
	PendingGoogleIdToken.Empty();
	bHasHeldSwitchGrant = false;
	HeldSwitchGrant = FAuthTokenGrant();

	if (USaveLoadManager* SaveMgr = GetGameInstance()->GetSubsystem<USaveLoadManager>())
	{
		SaveMgr->SetAccountSwitchFrozen(false);
	}

	FAuthNotice Notice = MakeNotice(EAuthNoticeKind::SwitchFailed, EAuthNoticeButtons::Ok,
		NSLOCTEXT("FirebaseAuth", "SwitchFailTitle", "계정 불러오기"),
		FText::Format(NSLOCTEXT("FirebaseAuth", "SwitchFailBody", "{0}\n지금 계정을 그대로 사용합니다."), Reason));
	Notice.View.Code = Code;
	PresentNotice(MoveTemp(Notice));
	BroadcastAccountState();

	// A 의 토큰으로 되돌린다 ― 정지 동안 만료됐을 수 있으니 갱신부터(성공하면 인증 준비가 다시 방송된다)
	if (bAuthReadyBeforeSwitch && !RefreshToken.IsEmpty())
	{
		bNeedSession = false;
		AfterTokens = EAuthAfterTokens::BecomeReady;
		RefreshIdToken();
	}
}

// ============================================================================
// 같은 계정 클라우드 진행 불러오기 (설계 §6.3 [불러오기])
// ============================================================================

void UFirebaseAuthSubsystem::PresentCloudConflictNotice(const FCloudBackupMeta& Remote)
{
	if (bHalted || SwitchFlow.IsBusy())
	{
		return;
	}
	FAuthNotice Notice = MakeNotice(EAuthNoticeKind::CloudConflict, EAuthNoticeButtons::ConfirmCancel,
		NSLOCTEXT("FirebaseAuth", "CloudConflictTitle", "클라우드 진행"),
		Remote.bExists && Remote.HqLevel > 0
			? FText::Format(NSLOCTEXT("FirebaseAuth", "CloudConflictBody",
				"다른 기기에 더 최근 진행이 있습니다(본사 레벨 {0}). 불러올까요?\n불러오면 이 기기의 지금 진행은 사라집니다."), FText::AsNumber(Remote.HqLevel))
			: NSLOCTEXT("FirebaseAuth", "CloudConflictBodyNoSummary",
				"다른 기기에 더 최근 진행이 있습니다. 불러올까요?\n불러오면 이 기기의 지금 진행은 사라집니다."));
	Notice.View.ConfirmLabel = NSLOCTEXT("FirebaseAuth", "CloudConflictLoad", "불러오기");
	Notice.View.CancelLabel = NSLOCTEXT("FirebaseAuth", "CloudConflictKeep", "이 기기 진행 유지");
	Notice.View.bHasBackupMeta = Remote.bExists;
	Notice.View.BackupMeta = Remote;
	TWeakObjectPtr<UFirebaseAuthSubsystem> WeakSelf(this);
	Notice.OnConfirm = [WeakSelf]()
	{
		UFirebaseAuthSubsystem* Self = WeakSelf.Get();
		if (UCloudSaveSubsystem* CloudSave = Self ? Self->GetGameInstance()->GetSubsystem<UCloudSaveSubsystem>() : nullptr)
		{
			CloudSave->ResolveConflict(/*bLoadRemote=*/true);
		}
	};
	Notice.OnCancel = [WeakSelf]()
	{
		UFirebaseAuthSubsystem* Self = WeakSelf.Get();
		if (UCloudSaveSubsystem* CloudSave = Self ? Self->GetGameInstance()->GetSubsystem<UCloudSaveSubsystem>() : nullptr)
		{
			CloudSave->ResolveConflict(/*bLoadRemote=*/false);
		}
	};
	// 결정 없이 밀려나면 충돌 상태 그대로 둔다(업로드 정지) ― 설정 탭에서 다시 고를 수 있다
	PresentNotice(MoveTemp(Notice));
}

bool UFirebaseAuthSubsystem::BeginCloudRestore()
{
	if (!bAuthReady || IdToken.IsEmpty() || Pid.IsEmpty() || AccountKind != EAuthAccountKind::Google
		|| SwitchFlow.IsBusy() || bHalted || bDeletionInFlight)
	{
		UE_LOG(LogTemp, Warning, TEXT("[CloudSave] restore skip ― 지금은 불러올 수 없다(ready=%d kind=%s switch=%d halted=%d deleting=%d)"),
			bAuthReady ? 1 : 0, FAuthRules::LexAccountKind(AccountKind), SwitchFlow.IsBusy() ? 1 : 0, bHalted ? 1 : 0, bDeletionInFlight ? 1 : 0);
		return false;
	}

	// 기록을 먼저 쓴다 ― 받는 도중 앱이 죽어도 다음 부팅이 슬롯을 읽지 않고 ⑤ 부터 이어 간다
	EnsureRecordLoaded();
	if (!PersistRecord(FAuthRules::BuildRestoreCommit(StoredRecord, Pid), TEXT("restore.begin")))
	{
		FAuthNotice Notice = MakeNotice(EAuthNoticeKind::SwitchFailed, EAuthNoticeButtons::Ok,
			NSLOCTEXT("FirebaseAuth", "RestoreFailTitle", "클라우드 진행"),
			NSLOCTEXT("FirebaseAuth", "RestoreFailStore", "계정 정보를 저장하지 못해 불러오지 못했습니다."));
		Notice.View.Code = TEXT("STORE_WRITE");
		PresentNotice(MoveTemp(Notice));
		return false;
	}
	if (!SwitchFlow.BeginRestore())
	{
		ClearAppliedSwitchRecord();
		return false;
	}
	UE_LOG(LogTemp, Log, TEXT("[CloudSave] restore begin pid=%s ― 같은 계정의 클라우드 진행을 받는다"), *FAuthRules::ShortPid(Pid));

	// ① 정지 ― 지금 진행은 받은 백업으로 바뀐다. 저장·보고·업로드를 멈춘다
	bAuthReadyBeforeSwitch = bAuthReady;
	bAuthReady = false;
	ClearRefreshTimer();
	SwitchDownloadAttempt = 0;
	if (USaveLoadManager* SaveMgr = GetGameInstance()->GetSubsystem<USaveLoadManager>())
	{
		SaveMgr->SetAccountSwitchFrozen(true);
	}
	OnAuthReady.Broadcast(false);
	BroadcastAccountState();
	PresentNotice(MakeNotice(EAuthNoticeKind::SwitchProgress, EAuthNoticeButtons::None,
		NSLOCTEXT("FirebaseAuth", "RestoreProgressTitle", "클라우드 진행"),
		NSLOCTEXT("FirebaseAuth", "RestoreProgressBody", "클라우드에 저장된 진행을 받고 있습니다. 잠시만 기다려 주세요.")));
	ResumeSwitchDownload();
	return true;
}

void UFirebaseAuthSubsystem::AbortCloudRestore(const FString& Code, const FText& Reason)
{
	UE_LOG(LogTemp, Warning, TEXT("[CloudSave] restore fail code=%s ― 지금 진행을 그대로 쓴다"), *Code);
	SwitchFlow.Reset();
	if (FTimerManager* Timers = CGTimer::GetLive(GetGameInstance()))
	{
		Timers->ClearTimer(SwitchRetryTimerHandle);
	}
	ClearAppliedSwitchRecord();

	// 부팅 재개 경로는 슬롯을 읽지 않은 채 돌고 있다 ― 여기서 저장을 풀면 빈 메모리가 슬롯을 덮는다. 다시 시작해 슬롯을 정상으로 읽는다
	USaveLoadManager* SaveMgr = GetGameInstance()->GetSubsystem<USaveLoadManager>();
	if (SaveMgr && SaveMgr->IsSlotReadBlocked())
	{
		HaltForRestart(EAuthRestartReason::CloudRestoreCancelled);
		return;
	}
	if (SaveMgr)
	{
		SaveMgr->SetAccountSwitchFrozen(false);
	}

	FAuthNotice Notice = MakeNotice(EAuthNoticeKind::SwitchFailed, EAuthNoticeButtons::Ok,
		NSLOCTEXT("FirebaseAuth", "RestoreFailTitle", "클라우드 진행"),
		FText::Format(NSLOCTEXT("FirebaseAuth", "RestoreFailBody", "{0}\n이 기기의 지금 진행을 그대로 사용합니다."), Reason));
	Notice.View.Code = Code;
	PresentNotice(MoveTemp(Notice));
	BroadcastAccountState();

	// 정지 동안 꺼 둔 인증을 되살린다(토큰은 그대로 ― 갱신부터)
	if (bAuthReadyBeforeSwitch && !RefreshToken.IsEmpty())
	{
		bNeedSession = false;
		AfterTokens = EAuthAfterTokens::BecomeReady;
		RefreshIdToken();
	}
}

void UFirebaseAuthSubsystem::HaltForRestart(EAuthRestartReason Reason, const FCloudBackupMeta* Meta)
{
	bHalted = true;
	bAuthReady = false;
	ClearRefreshTimer();
	if (USaveLoadManager* SaveMgr = GetGameInstance()->GetSubsystem<USaveLoadManager>())
	{
		SaveMgr->SetAccountSwitchFrozen(true);
	}
	FlushPendingRetries(/*bRecovered=*/false);
	BroadcastAccountState();

	FText Title = NSLOCTEXT("FirebaseAuth", "SwitchRestartTitle", "계정 불러오기");
	FText Body;
	switch (Reason)
	{
	case EAuthRestartReason::OwnerChanged:
		Title = NSLOCTEXT("FirebaseAuth", "OwnerChangedTitle", "계정 확인");
		Body = NSLOCTEXT("FirebaseAuth", "OwnerChangedBody", "계정 정보가 바뀌어 게임을 다시 시작합니다.");
		break;
	case EAuthRestartReason::SwitchStaged:
		Body = FText::Format(NSLOCTEXT("FirebaseAuth", "SwitchRestartStaged",
			"계정을 바꿨습니다. 게임을 다시 시작합니다.\n불러올 진행: 본사 레벨 {0}"), FText::AsNumber(Meta ? Meta->HqLevel : 0));
		break;
	case EAuthRestartReason::SwitchPending:
		Body = NSLOCTEXT("FirebaseAuth", "SwitchRestartPending", "계정을 바꿨습니다. 게임을 다시 시작해 진행 불러오기를 마칩니다.");
		break;
	case EAuthRestartReason::CloudRestoreStaged:
		Title = NSLOCTEXT("FirebaseAuth", "RestoreRestartTitle", "클라우드 진행");
		Body = FText::Format(NSLOCTEXT("FirebaseAuth", "RestoreRestartStaged",
			"클라우드에 저장된 진행을 받았습니다. 게임을 다시 시작합니다.\n불러올 진행: 본사 레벨 {0}"), FText::AsNumber(Meta ? Meta->HqLevel : 0));
		break;
	case EAuthRestartReason::CloudRestoreCancelled:
		Title = NSLOCTEXT("FirebaseAuth", "RestoreRestartTitle", "클라우드 진행");
		Body = NSLOCTEXT("FirebaseAuth", "RestoreRestartCancelled", "클라우드에 불러올 진행이 없어 이 기기의 진행으로 다시 시작합니다.");
		break;
	case EAuthRestartReason::AccountDeleted:
		Title = NSLOCTEXT("FirebaseAuth", "DeletedRestartTitle", "계정 삭제");
		Body = NSLOCTEXT("FirebaseAuth", "DeletedRestartBody", "계정을 삭제했습니다. 게임을 종료합니다.\n다시 실행하면 새 게스트로 시작합니다.");
		break;
	default:
		Body = NSLOCTEXT("FirebaseAuth", "SwitchRestartFresh", "계정을 바꿨습니다. 게임을 다시 시작합니다.\n이 계정은 새 게임으로 시작합니다.");
		break;
	}

	FAuthNotice Notice = MakeNotice(EAuthNoticeKind::Restart, EAuthNoticeButtons::Ok, Title, Body);
	Notice.View.RestartReason = Reason;
	Notice.View.ConfirmLabel = NSLOCTEXT("FirebaseAuth", "RestartButton", "다시 시작");
	if (Meta && Meta->bExists)
	{
		Notice.View.bHasBackupMeta = true;
		Notice.View.BackupMeta = *Meta;
	}
	TWeakObjectPtr<UFirebaseAuthSubsystem> WeakSelf(this);
	Notice.OnConfirm = [WeakSelf]()
	{
		if (UFirebaseAuthSubsystem* Self = WeakSelf.Get())
		{
			Self->QuitForRestart();
		}
	};
	PresentNotice(MoveTemp(Notice));
}

// ============================================================================
// 계정 삭제 (설계 §7)
// ============================================================================

bool UFirebaseAuthSubsystem::CanRequestAccountDeletion() const
{
	return bAuthReady && !IdToken.IsEmpty() && !Pid.IsEmpty() && !SwitchFlow.IsBusy() && !bHalted && !bDeletionInFlight;
}

void UFirebaseAuthSubsystem::RequestAccountDeletion(FOnAccountDeletionResult OnDone)
{
	if (!CanRequestAccountDeletion())
	{
		UE_LOG(LogTemp, Warning, TEXT("[Account] delete skip ― 지금은 요청할 수 없다(ready=%d switch=%d halted=%d deleting=%d)"),
			bAuthReady ? 1 : 0, SwitchFlow.IsBusy() ? 1 : 0, bHalted ? 1 : 0, bDeletionInFlight ? 1 : 0);
		if (OnDone)
		{
			OnDone(EAccountDeleteOutcome::Retryable, CloudErr::AuthRequired.ToString());
		}
		return;
	}

	// 표식을 먼저 남긴다 ― 응답을 못 받고 계정이 사라져도 다음 실행이 진행을 새 계정으로 옮기지 않는다
	EnsureRecordLoaded();
	FAuthTokenRecord Next = StoredRecord;
	Next.bDeletionPending = true;
	if (!PersistRecord(Next, TEXT("delete.pending")))
	{
		FAuthNotice Notice = MakeNotice(EAuthNoticeKind::AccountDeletionFailed, EAuthNoticeButtons::Ok,
			NSLOCTEXT("FirebaseAuth", "DeletionFailTitle", "계정 삭제"),
			NSLOCTEXT("FirebaseAuth", "DeletionFailStore", "계정 정보를 저장하지 못해 삭제를 요청하지 못했습니다."));
		Notice.View.Code = TEXT("STORE_WRITE");
		PresentNotice(MoveTemp(Notice));
		if (OnDone)
		{
			OnDone(EAccountDeleteOutcome::Retryable, TEXT("STORE_WRITE"));
		}
		return;
	}
	SendAccountDeletion(/*bResume=*/false, MoveTemp(OnDone));
}

void UFirebaseAuthSubsystem::SendAccountDeletion(bool bResume, FOnAccountDeletionResult OnDone)
{
	// 정지 ― 지워지는 계정 이름으로 저장·보고·업로드가 나가지 않게
	bDeletionInFlight = true;
	ClearRefreshTimer();
	if (USaveLoadManager* SaveMgr = GetGameInstance()->GetSubsystem<USaveLoadManager>())
	{
		SaveMgr->SetAccountSwitchFrozen(true);
	}
	BroadcastAccountState();
	if (!bResume)
	{
		PresentNotice(MakeNotice(EAuthNoticeKind::AccountDeletionProgress, EAuthNoticeButtons::None,
			NSLOCTEXT("FirebaseAuth", "DeletionProgressTitle", "계정 삭제"),
			NSLOCTEXT("FirebaseAuth", "DeletionProgressBody", "계정을 삭제하고 있습니다. 잠시만 기다려 주세요.")));
	}

	const TSharedRef<FJsonObject> JsonBody = MakeShared<FJsonObject>();
	JsonBody->SetStringField(TEXT("confirm"), TEXT("DELETE"));

	FCloudRequest Request;
	Request.Verb = TEXT("POST");
	Request.Path = TEXT("/account/delete");
	Request.Body = SerializeAuthJson(JsonBody);
	Request.IdToken = IdToken;
	Request.Tag = TEXT("Account");
	Request.Action = TEXT("delete");
	// 서버가 채팅·로그인 기록까지 지우는 동안 기다린다
	Request.TimeoutSeconds = 60.0f;

	TWeakObjectPtr<UFirebaseAuthSubsystem> WeakSelf(this);
	FCloudHttp::Send(Request, [WeakSelf, bResume, OnDone = MoveTemp(OnDone)](const FCloudResponse& Response)
	{
		if (UFirebaseAuthSubsystem* Self = WeakSelf.Get())
		{
			Self->HandleAccountDeletionResponse(Response, bResume, OnDone);
		}
	});
}

void UFirebaseAuthSubsystem::HandleAccountDeletionResponse(const FCloudResponse& Response, bool bResume, FOnAccountDeletionResult OnDone)
{
	bDeletionInFlight = false;
	const EAccountDeleteOutcome Outcome = FAuthRules::ClassifyAccountDeleteResponse(Response.HttpStatus, Response.bOk, Response.Code);
	const FString Code = Response.Code.IsEmpty() ? FString::Printf(TEXT("HTTP_%d"), Response.HttpStatus) : Response.Code;

	if (Outcome == EAccountDeleteOutcome::Deleted)
	{
		bool bAlreadyDeleted = false;
		if (Response.Result.IsValid())
		{
			Response.Result->TryGetBoolField(TEXT("alreadyDeleted"), bAlreadyDeleted);
		}
		UE_LOG(LogTemp, Log, TEXT("[Account] delete ok pid=%s resumed=%d alreadyDeleted=%d"),
			*FAuthRules::ShortPid(Pid), bResume ? 1 : 0, bAlreadyDeleted ? 1 : 0);
		FinishDeletedAccount(bResume ? TEXT("resume") : TEXT("request"));
		if (OnDone)
		{
			OnDone(Outcome, FString());
		}
		return;
	}

	UE_LOG(LogTemp, Error, TEXT("[Account] delete fail code=%s http=%d class=%s"),
		*Code, Response.HttpStatus, FAuthRules::LexAccountDeleteOutcome(Outcome));
	EnsureRecordLoaded();
	if (Outcome == EAccountDeleteOutcome::Rejected)
	{
		// 서버가 아무것도 지우지 않았다 ― 표식을 지운다(남기면 다음 토큰 실패를 삭제 완료로 오해한다)
		FAuthTokenRecord Next = StoredRecord;
		Next.bDeletionPending = false;
		PersistRecord(Next, TEXT("delete.rejected"));
	}
	if (USaveLoadManager* SaveMgr = GetGameInstance()->GetSubsystem<USaveLoadManager>())
	{
		SaveMgr->SetAccountSwitchFrozen(false);
	}

	FAuthNotice Notice = MakeNotice(EAuthNoticeKind::AccountDeletionFailed, EAuthNoticeButtons::Ok,
		NSLOCTEXT("FirebaseAuth", "DeletionFailTitle", "계정 삭제"),
		Outcome == EAccountDeleteOutcome::Rejected
			? NSLOCTEXT("FirebaseAuth", "DeletionFailRejected", "지금은 이 계정을 삭제할 수 없습니다.")
			: NSLOCTEXT("FirebaseAuth", "DeletionFailRetry", "계정 삭제를 마치지 못했습니다. 잠시 후 다시 시도해 주세요."));
	Notice.View.Code = Code;
	PresentNotice(MoveTemp(Notice));

	if (bResume)
	{
		// 부팅 세션이 삭제 중으로 막힌 계정 ― 이 실행에서는 서버를 쓸 수 없다
		LockAuth(FString::Printf(TEXT("삭제 마무리 실패 code=%s ― 이 계정으로는 서버를 이용할 수 없다"), *Code));
	}
	else if (Response.HttpStatus == 401)
	{
		// 토큰 문제 ― 인증을 되살려 두면 사용자가 다시 시도할 수 있다
		NotifyAuthRejected(Response.Code);
	}
	else
	{
		// 정지 동안 꺼 둔 선갱신을 되살린다
		ScheduleRefresh(PendingExpiresIn);
	}
	BroadcastAccountState();
	if (OnDone)
	{
		OnDone(Outcome, Code);
	}
}

void UFirebaseAuthSubsystem::FinishDeletedAccount(const TCHAR* Why)
{
	UE_LOG(LogTemp, Warning, TEXT("[Account] 계정 삭제 완료(%s) ― 로컬 진행·토큰을 지우고 다시 시작한다(다음 실행은 새 게스트)"), Why);
	if (USaveLoadManager* SaveMgr = GetGameInstance()->GetSubsystem<USaveLoadManager>())
	{
		SaveMgr->DeleteLocalAccountData();
	}

	// 토큰은 지우고 삭제 표식은 남긴다 ― 세이브 삭제가 실패했어도 다음 실행의 새 게스트가 그 진행을 잇지 않는다(Fresh)
	FAuthTokenRecord Next;
	Next.bDeletionPending = true;
	if (!PersistRecord(Next, TEXT("delete.done")))
	{
		FAuthTokenStore::Clear();
	}
	IdToken.Empty();
	RefreshToken.Empty();
	Uid.Empty();
	const bool bWasReady = bAuthReady;
	bAuthReady = false;
	if (bWasReady)
	{
		OnAuthReady.Broadcast(false);
	}
	HaltForRestart(EAuthRestartReason::AccountDeleted);
}

// ============================================================================
// 표시 이름 (설계 §4.2)
// ============================================================================

void UFirebaseAuthSubsystem::RequestDisplayNameChange(const FString& NewName, FOnDisplayNameResult OnDone)
{
	const auto Finish = [&OnDone](const FDisplayNameChangeResult& Result)
	{
		if (OnDone)
		{
			OnDone(Result);
		}
	};

	// 서버와 같은 규칙으로 먼저 본다(설계 §4.1) ― 위반은 요청을 보내지 않는다
	FString Normalized;
	const EDisplayNameReject Reject = FAuthRules::PrecheckDisplayName(NewName, Normalized);
	if (Reject != EDisplayNameReject::None)
	{
		UE_LOG(LogTemp, Log, TEXT("[Profile] displayName fail code=NAME_INVALID reason=%s (사전 검사)"), FAuthRules::LexDisplayNameReject(Reject));
		FDisplayNameChangeResult Result;
		Result.Code = TEXT("NAME_INVALID");
		Result.Reject = Reject;
		Finish(Result);
		return;
	}
	if (Normalized.Equals(DisplayName, ESearchCase::CaseSensitive))
	{
		FDisplayNameChangeResult Result;
		Result.bOk = true;
		Result.bUnchanged = true;
		Result.AppliedName = DisplayName;
		Finish(Result);
		return;
	}
	if (!bAuthReady || IdToken.IsEmpty() || SwitchFlow.IsBusy() || bHalted || bDeletionInFlight)
	{
		FDisplayNameChangeResult Result;
		Result.Code = CloudErr::AuthRequired.ToString();
		Finish(Result);
		return;
	}

	const TSharedRef<FJsonObject> JsonBody = MakeShared<FJsonObject>();
	JsonBody->SetStringField(TEXT("name"), Normalized);

	FCloudRequest Request;
	Request.Verb = TEXT("POST");
	Request.Path = TEXT("/profile/displayName");
	Request.Body = SerializeAuthJson(JsonBody);
	Request.IdToken = IdToken;
	Request.Tag = TEXT("Profile");
	Request.Action = TEXT("displayName");

	TWeakObjectPtr<UFirebaseAuthSubsystem> WeakSelf(this);
	FCloudHttp::Send(Request, [WeakSelf, NewName, Normalized, OnDone](const FCloudResponse& Response)
	{
		UFirebaseAuthSubsystem* Self = WeakSelf.Get();
		if (!Self)
		{
			return;
		}
		if (Response.HttpStatus == 401)
		{
			const bool bScheduled = Self->NotifyAuthRejected(Response.Code, [WeakSelf, NewName, OnDone](bool bRecovered)
			{
				UFirebaseAuthSubsystem* Retry = WeakSelf.Get();
				if (Retry && bRecovered)
				{
					Retry->RequestDisplayNameChange(NewName, OnDone);
				}
				else if (OnDone)
				{
					FDisplayNameChangeResult Result;
					Result.Code = CloudErr::AuthRequired.ToString();
					OnDone(Result);
				}
			});
			if (!bScheduled && OnDone)
			{
				FDisplayNameChangeResult Result;
				Result.Code = Response.Code;
				OnDone(Result);
			}
			return;
		}
		if (!Response.bOk || !Response.Root.IsValid())
		{
			FString Reason;
			if (Response.Root.IsValid())
			{
				Response.Root->TryGetStringField(TEXT("reason"), Reason);
			}
			UE_LOG(LogTemp, Warning, TEXT("[Profile] displayName fail code=%s reason=%s"), *Response.Code, Reason.IsEmpty() ? TEXT("-") : *Reason);
			if (UCloudEconomySubsystem* WriteGate = Self->GetGameInstance()->GetSubsystem<UCloudEconomySubsystem>())
			{
				WriteGate->NotifyPermanentWriteRejection(Response.HttpStatus, FName(*Response.Code), TEXT("profile.displayName"));
			}
			if (OnDone)
			{
				FDisplayNameChangeResult Result;
				Result.Code = Response.Code.IsEmpty() ? CloudErr::Internal.ToString() : Response.Code;
				Result.Reject = FAuthRules::DisplayNameRejectFromReason(Reason);
				OnDone(Result);
			}
			return;
		}
		Self->NotifyAuthAccepted();
		FString Applied;
		Response.Root->TryGetStringField(TEXT("displayName"), Applied);
		Self->DisplayName = Applied.IsEmpty() ? Normalized : Applied;
		UE_LOG(LogTemp, Log, TEXT("[Profile] displayName ok"));
		Self->OnProfileChanged.Broadcast();
		if (OnDone)
		{
			FDisplayNameChangeResult Result;
			Result.bOk = true;
			Result.AppliedName = Self->DisplayName;
			OnDone(Result);
		}
	});
}

// ============================================================================
// 진단
// ============================================================================

FString UFirebaseAuthSubsystem::DescribeStatusForDebug() const
{
	return FString::Printf(
		TEXT("kind=%s pid=%s state=%s ready=%d banned=%d backoff=%d failures=%d relogin=%d guestDisabled=%d halted=%d switch=%d deleting=%d notice=%s presenter=%d store=%s(%s) emulator=%s"),
		FAuthRules::LexAccountKind(AccountKind),
		Pid.IsEmpty() ? TEXT("-") : *FAuthRules::ShortPid(Pid),
		FAuthRules::LexConnectionState(GetConnectionState()),
		bAuthReady ? 1 : 0,
		bAccountBanned ? 1 : 0,
		RetryState.bBackoffLocked ? 1 : 0,
		ConsecutiveFailures,
		bAwaitingGoogleRelogin ? 1 : 0,
		bGuestProviderDisabled ? 1 : 0,
		bHalted ? 1 : 0,
		static_cast<int32>(SwitchFlow.Phase),
		bDeletionInFlight ? 1 : 0,
		bHasActiveNotice ? LexToString(ActiveNotice.View.Kind) : TEXT("-"),
		NoticePresenter.IsValid() ? 1 : 0,
		FAuthTokenStore::WhereName(),
		bRecordLoaded ? *FAuthTokenStore::DescribeForLog(StoredRecord) : TEXT("not loaded"),
		AuthEmulatorHost.IsEmpty() ? TEXT("-") : *AuthEmulatorHost);
}

void UFirebaseAuthSubsystem::DevForgetStoredToken()
{
#if !UE_BUILD_SHIPPING
	if (UCGDevSettings::IsOfflineMode() || IsCaptureIsolated() || SwitchFlow.IsBusy() || bRequestInFlight)
	{
		UE_LOG(LogTemp, Warning, TEXT("[FirebaseAuth] AuthForgetToken skipped ― 로컬 모드·격리 캡처·전환 중·요청 진행 중"));
		return;
	}
	EnsureRecordLoaded();
	FAuthTokenRecord Next = StoredRecord;
	Next.RefreshToken.Empty();
	Next.Uid.Empty();
	if (!PersistRecord(Next, TEXT("dev.forget")))
	{
		return;
	}
	ClearRefreshTimer();
	IdToken.Empty();
	RefreshToken.Empty();
	Uid.Empty();
	const bool bWasReady = bAuthReady;
	bAuthReady = false;
	ConsecutiveFailures = 0;
	RetryState.ClearBackoff();
	if (bWasReady)
	{
		OnAuthReady.Broadcast(false);
	}
	UE_LOG(LogTemp, Warning, TEXT("[FirebaseAuth] AuthForgetToken ― 저장 토큰을 지웠다. 새 게스트로 다시 로그인한다(세이브는 재표시)"));
	SignIn();
#endif
}

// ============================================================================
// 안내 창 ― 전용 위젯(표시자)이 붙으면 OnAuthNotice 로 넘기고, 없으면 공용 확인 창(ConfirmCancel)으로 띄운다
// ============================================================================

UFirebaseAuthSubsystem::FAuthNotice UFirebaseAuthSubsystem::MakeNotice(EAuthNoticeKind Kind, EAuthNoticeButtons Buttons,
	const FText& Title, const FText& Body)
{
	FAuthNotice Notice;
	Notice.View.Kind = Kind;
	Notice.View.Buttons = Buttons;
	Notice.View.Title = Title;
	Notice.View.Body = Body;
	return Notice;
}

bool UFirebaseAuthSubsystem::IsNoticeSurfaceReady() const
{
	const UCGGameInstance* CGInstance = Cast<UCGGameInstance>(GetGameInstance());
	if (!CGInstance || CGInstance->IsLevelTransitionActive())
	{
		return false;
	}
	const UUIManagerSubsystem* UIMgr = GetGameInstance()->GetSubsystem<UUIManagerSubsystem>();
	return UIMgr && UIMgr->GetUIBase() != nullptr;
}

void UFirebaseAuthSubsystem::PresentNotice(FAuthNotice Notice)
{
	// 다시 시작 창이 떠 있으면 그 뒤로는 아무것도 의미가 없다
	if (bHasActiveNotice && ActiveNotice.View.Kind == EAuthNoticeKind::Restart)
	{
		UE_LOG(LogTemp, Log, TEXT("[FirebaseAuth] notice drop kind=%s ― 다시 시작 창이 떠 있다"), LexToString(Notice.View.Kind));
		return;
	}
	Notice.View.Id = NextNoticeId++;
	PendingNotices.Add(MoveTemp(Notice));
	TryFlushNotices();
}

bool UFirebaseAuthSubsystem::IsActiveNoticeOnScreen() const
{
	if (!bHasActiveNotice)
	{
		return false;
	}
	// 표시자는 ResolveNotice 로 닫는다 ― 떠 있는 것으로 본다
	if (NoticePresenter.IsValid())
	{
		return true;
	}
	// 공용 확인 창은 다른 코드가 새 대화상자를 열면 말없이 닫힌다
	const UConfirmCancelWidget* Dialog = ActiveFallbackDialog.Get();
	return Dialog && Dialog->IsInViewport();
}

void UFirebaseAuthSubsystem::TryFlushNotices()
{
	UGameInstance* GI = GetGameInstance();
	if (!GI)
	{
		return;
	}

	// 밀려난 안내의 뒷정리(전환 대기 취소 등)는 상태를 다 바꾼 뒤에 부른다 ― 그 안에서 새 안내가 와도 꼬이지 않게
	TArray<TFunction<void()>> SupersededCallbacks;
	const auto Supersede = [&SupersededCallbacks](FAuthNotice& Notice)
	{
		if (Notice.OnSuperseded)
		{
			SupersededCallbacks.Add(MoveTemp(Notice.OnSuperseded));
		}
	};

	// 공용 확인 창이 다른 대화상자에 밀려 닫혔다 ― 결정 없이 밀려난 것으로 보고 다음으로
	if (bHasActiveNotice && !IsActiveNoticeOnScreen())
	{
		FAuthNotice Lost = MoveTemp(ActiveNotice);
		bHasActiveNotice = false;
		ActiveNotice = FAuthNotice();
		if (Lost.View.Kind == EAuthNoticeKind::Restart)
		{
			// 다시 시작 창은 사라지면 안 된다 ― 다시 띄운다
			PendingNotices.Insert(MoveTemp(Lost), 0);
		}
		else
		{
			Supersede(Lost);
		}
	}

	if (PendingNotices.Num() > 0)
	{
		// 다시 시작 창이 대기 중이면 그것만 남긴다
		int32 ShowIndex = 0;
		for (int32 Index = 0; Index < PendingNotices.Num(); ++Index)
		{
			if (PendingNotices[Index].View.Kind == EAuthNoticeKind::Restart)
			{
				ShowIndex = Index;
				break;
			}
		}
		const bool bRestartPending = PendingNotices[ShowIndex].View.Kind == EAuthNoticeKind::Restart;

		// 결정이 필요한 창이 떠 있으면 기다린다 ― 진행 표시(버튼 없음)와 다시 시작 대기는 앞 창을 대신한다
		const bool bWaitForDecision = bHasActiveNotice && !bRestartPending && ActiveNotice.View.Buttons != EAuthNoticeButtons::None;
		if (!bWaitForDecision && !IsNoticeSurfaceReady())
		{
			// 부팅 직후(로딩 맵)·레벨 전환 중에는 띄울 화면이 없다 ― 준비될 때까지 기다린다
			if (!GI->GetTimerManager().IsTimerActive(NoticeTimerHandle))
			{
				GI->GetTimerManager().SetTimer(NoticeTimerHandle, this, &UFirebaseAuthSubsystem::TryFlushNotices, AuthNoticeRetrySeconds, true);
			}
		}
		else if (!bWaitForDecision)
		{
			GI->GetTimerManager().ClearTimer(NoticeTimerHandle);
			if (bHasActiveNotice)
			{
				Supersede(ActiveNotice);
				bHasActiveNotice = false;
				ActiveNotice = FAuthNotice();
			}
			ActiveNotice = MoveTemp(PendingNotices[ShowIndex]);
			PendingNotices.RemoveAt(ShowIndex);
			bHasActiveNotice = true;
			if (ActiveNotice.View.Kind == EAuthNoticeKind::Restart)
			{
				for (FAuthNotice& Dropped : PendingNotices)
				{
					Supersede(Dropped);
				}
				PendingNotices.Reset();
			}
			ShowActiveNotice();
		}
	}
	else
	{
		GI->GetTimerManager().ClearTimer(NoticeTimerHandle);
	}

	for (const TFunction<void()>& Callback : SupersededCallbacks)
	{
		Callback();
	}
}

void UFirebaseAuthSubsystem::ShowActiveNotice()
{
	if (!bHasActiveNotice)
	{
		return;
	}
	const FAuthNoticeView View = ActiveNotice.View;
	UE_LOG(LogTemp, Log, TEXT("[FirebaseAuth] notice show id=%d kind=%s presenter=%d"),
		View.Id, LexToString(View.Kind), NoticePresenter.IsValid() ? 1 : 0);

	if (NoticePresenter.IsValid())
	{
		ActiveFallbackDialog.Reset();
		OnAuthNotice.Broadcast(View);
		return;
	}

	UUIManagerSubsystem* UIMgr = GetGameInstance()->GetSubsystem<UUIManagerSubsystem>();
	if (!UIMgr)
	{
		return;
	}
	const int32 NoticeId = View.Id;
	TWeakObjectPtr<UFirebaseAuthSubsystem> WeakSelf(this);
	const auto Resolve = [WeakSelf, NoticeId](bool bConfirm)
	{
		if (UFirebaseAuthSubsystem* Self = WeakSelf.Get())
		{
			Self->ResolveNotice(NoticeId, bConfirm);
		}
	};

	UConfirmCancelWidget* Dialog = nullptr;
	if (View.Buttons == EAuthNoticeButtons::ConfirmCancel)
	{
		Dialog = UIMgr->ShowConfirmDialog(View.Title, View.Body,
			FSimpleDelegate::CreateWeakLambda(this, [Resolve]() { Resolve(true); }),
			FSimpleDelegate::CreateWeakLambda(this, [Resolve]() { Resolve(false); }),
			EConfirmDialogIcon::Warning);
	}
	else
	{
		// 진행 표시도 공용 창에서는 확인 한 버튼이다(누르면 닫히기만 한다)
		Dialog = UIMgr->ShowAlertDialog(View.Title, View.Body,
			FSimpleDelegate::CreateWeakLambda(this, [Resolve]() { Resolve(true); }),
			EConfirmDialogIcon::Info);
	}
	if (Dialog)
	{
		if (!View.ConfirmLabel.IsEmpty())
		{
			Dialog->SetConfirmButtonText(View.ConfirmLabel);
		}
		if (!View.CancelLabel.IsEmpty())
		{
			Dialog->SetCancelButtonText(View.CancelLabel);
		}
	}
	ActiveFallbackDialog = Dialog;
}

void UFirebaseAuthSubsystem::ResolveNotice(int32 NoticeId, bool bConfirm)
{
	if (!bHasActiveNotice || ActiveNotice.View.Id != NoticeId)
	{
		UE_LOG(LogTemp, Verbose, TEXT("[FirebaseAuth] notice resolve ignored id=%d ― 이미 대체됐다"), NoticeId);
		return;
	}
	FAuthNotice Resolved = MoveTemp(ActiveNotice);
	bHasActiveNotice = false;
	ActiveNotice = FAuthNotice();
	ActiveFallbackDialog.Reset();
	UE_LOG(LogTemp, Log, TEXT("[FirebaseAuth] notice resolve id=%d kind=%s choice=%s"),
		NoticeId, LexToString(Resolved.View.Kind), bConfirm ? TEXT("confirm") : TEXT("cancel"));

	// 버튼 없는 진행 표시가 닫혀도 진행은 계속된다 ― 할 일이 없다
	if (bConfirm && Resolved.OnConfirm)
	{
		Resolved.OnConfirm();
	}
	else if (!bConfirm && Resolved.OnCancel)
	{
		Resolved.OnCancel();
	}
	TryFlushNotices();
}

bool UFirebaseAuthSubsystem::GetActiveNotice(FAuthNoticeView& OutView) const
{
	if (!bHasActiveNotice)
	{
		return false;
	}
	OutView = ActiveNotice.View;
	return true;
}

void UFirebaseAuthSubsystem::SetNoticePresenter(UObject* Presenter)
{
	if (!Presenter)
	{
		return;
	}
	NoticePresenter = Presenter;
	UE_LOG(LogTemp, Log, TEXT("[FirebaseAuth] notice presenter set %s"), *Presenter->GetName());
	// 공용 창으로 떠 있던 안내는 표시자가 다시 그린다 ― 공용 창은 닫고 같은 안내를 표시자에게 넘긴다
	if (UConfirmCancelWidget* Dialog = ActiveFallbackDialog.Get())
	{
		if (UUIManagerSubsystem* UIMgr = GetGameInstance()->GetSubsystem<UUIManagerSubsystem>())
		{
			if (Dialog->IsInViewport())
			{
				UIMgr->CloseCurrentDialog();
			}
		}
		ActiveFallbackDialog.Reset();
	}
	if (bHasActiveNotice)
	{
		ShowActiveNotice();
	}
	TryFlushNotices();
}

void UFirebaseAuthSubsystem::ClearNoticePresenter(UObject* Presenter)
{
	if (!Presenter || NoticePresenter.Get() != Presenter)
	{
		return;
	}
	NoticePresenter.Reset();
	UE_LOG(LogTemp, Log, TEXT("[FirebaseAuth] notice presenter cleared %s"), *Presenter->GetName());
	// 떠 있던 안내는 공용 창으로 다시 띄운다(화면이 준비되면)
	if (bHasActiveNotice)
	{
		FAuthNotice Pending = MoveTemp(ActiveNotice);
		bHasActiveNotice = false;
		ActiveNotice = FAuthNotice();
		PendingNotices.Insert(MoveTemp(Pending), 0);
	}
	TryFlushNotices();
}

void UFirebaseAuthSubsystem::QuitForRestart()
{
	UGameInstance* QuitGI = GetGameInstance();
	UWorld* QuitWorld = QuitGI ? QuitGI->GetWorld() : nullptr;
	APlayerController* QuitController = QuitWorld ? QuitWorld->GetFirstPlayerController() : nullptr;
	UE_LOG(LogTemp, Warning, TEXT("[FirebaseAuth] 다시 시작 ― 앱을 종료한다"));
	UKismetSystemLibrary::QuitGame(QuitWorld, QuitController, EQuitPreference::Quit, false);
}
