#include "Manager/PlayerSessionSubsystem.h"
#include "Utils/CGTimerUtils.h"

#include "Data/CloudCommerceRules.h"
#include "Data/CloudEconomyData.h"
#include "Global/CGDevSettings.h"
#include "Manager/CloudEconomySubsystem.h"
#include "Manager/FirebaseAuthSubsystem.h"
#include "Manager/SaveLoadManager.h"
#include "Utils/CloudHttp.h"
#include "Engine/GameInstance.h"
#include "Misc/CoreDelegates.h"
#include "TimerManager.h"

namespace
{
	// 유니티 빌드에서 익명 네임스페이스도 묶음 전체에 보인다 ― 파일 고유 접두를 붙인다
	const TCHAR* const PlayerSessionLogTag = TEXT("PlayerSession");
	const TCHAR* const PlayerSessionPath = TEXT("/session/heartbeat");

	// 재시도 간격 5/10/30/60초의 마지막 칸
	constexpr int32 PlayerSessionMaxRetryAttempt = 4;

	int32 PlayerSessionElapsedMs(double StartSeconds)
	{
		return static_cast<int32>((FPlatformTime::Seconds() - StartSeconds) * 1000.0);
	}

	// 세션 쓰기의 영구 거절을 경제 요청과 같은 관문으로 넘긴다 ― 403 ACCOUNT_BANNED = 인증 쪽 정지 잠금, 403 FORBIDDEN = 쓰기 잠금
	void PlayerSessionNotifyWriteRejection(UGameInstance* GameInstance, int32 HttpStatus, FName Code, const TCHAR* Source)
	{
		if (UCloudEconomySubsystem* WriteGate = GameInstance ? GameInstance->GetSubsystem<UCloudEconomySubsystem>() : nullptr)
		{
			WriteGate->NotifyPermanentWriteRejection(HttpStatus, Code, Source);
		}
	}
}

void UPlayerSessionSubsystem::Initialize(FSubsystemCollectionBase& Collection)
{
	Super::Initialize(Collection);

	// 열기 게이트가 인증 준비를 기다린다 ― 바인딩 전에 인증 서브시스템이 있어야 한다
	Collection.InitializeDependency<UFirebaseAuthSubsystem>();

	UGameInstance* GI = GetGameInstance();
	if (UFirebaseAuthSubsystem* AuthMgr = GI->GetSubsystem<UFirebaseAuthSubsystem>())
	{
		AuthMgr->OnAuthReady.AddUObject(this, &UPlayerSessionSubsystem::HandleAuthReady);
	}

	LastCoreTickSeconds = FPlatformTime::Seconds();
	CoreTickHandle = FTSTicker::GetCoreTicker().AddTicker(
		FTickerDelegate::CreateUObject(this, &UPlayerSessionSubsystem::HandleCoreTick));
	BackgroundHandle = FCoreDelegates::ApplicationWillEnterBackgroundDelegate.AddUObject(
		this, &UPlayerSessionSubsystem::HandleAppWillEnterBackground);
	ForegroundHandle = FCoreDelegates::ApplicationHasEnteredForegroundDelegate.AddUObject(
		this, &UPlayerSessionSubsystem::HandleAppHasEnteredForeground);

	// 월드 타이머는 레벨 전환 때 월드와 함께 사라진다 ― 세션 내내 돌아야 하므로 GameInstance 타이머를 쓴다
	GI->GetTimerManager().SetTimer(TickTimer, this, &UPlayerSessionSubsystem::HandleTickTimer,
		FPlayerSessionRules::TickIntervalSeconds, /*bLoop=*/true);
}

void UPlayerSessionSubsystem::Deinitialize()
{
	if (CoreTickHandle.IsValid())
	{
		FTSTicker::GetCoreTicker().RemoveTicker(CoreTickHandle);
		CoreTickHandle.Reset();
	}
	FCoreDelegates::ApplicationWillEnterBackgroundDelegate.Remove(BackgroundHandle);
	BackgroundHandle.Reset();
	FCoreDelegates::ApplicationHasEnteredForegroundDelegate.Remove(ForegroundHandle);
	ForegroundHandle.Reset();

	// 종료 중에는 응답을 받을 수 없다 ― 남은 저널은 마지막 저장에 실려 다음 실행이 같은 opId 로 리플레이한다
	if (UGameInstance* GI = GetGameInstance())
	{
		if (FTimerManager* Timers = CGTimer::GetLive(GI))
		{
			Timers->ClearTimer(TickTimer);
			Timers->ClearTimer(OpenRetryTimer);
		}
		if (UFirebaseAuthSubsystem* AuthMgr = GI->GetSubsystem<UFirebaseAuthSubsystem>())
		{
			AuthMgr->OnAuthReady.RemoveAll(this);
		}
	}

	Super::Deinitialize();
}

// ===== 공용 =====

USaveLoadManager* UPlayerSessionSubsystem::GetSaveManager() const
{
	const UGameInstance* GI = GetGameInstance();
	return GI ? GI->GetSubsystem<USaveLoadManager>() : nullptr;
}

FString UPlayerSessionSubsystem::GetCurrentPid() const
{
	const UGameInstance* GI = GetGameInstance();
	const UFirebaseAuthSubsystem* AuthMgr = GI ? GI->GetSubsystem<UFirebaseAuthSubsystem>() : nullptr;
	return AuthMgr && AuthMgr->IsAuthReady() ? AuthMgr->GetPid() : FString();
}

bool UPlayerSessionSubsystem::IsOpenGateReady() const
{
	if (UCGDevSettings::IsOfflineMode())
	{
		return false;
	}
	const UGameInstance* GI = GetGameInstance();
	const UFirebaseAuthSubsystem* AuthMgr = GI ? GI->GetSubsystem<UFirebaseAuthSubsystem>() : nullptr;
	const USaveLoadManager* SaveMgr = GetSaveManager();
	// 로드 전 열기는 저널·미동기 초가 세이브에서 돌아오기 전이라 리플레이를 놓친다
	return AuthMgr && AuthMgr->IsAuthReady() && !AuthMgr->GetPid().IsEmpty() && !AuthMgr->GetIdToken().IsEmpty()
		&& SaveMgr && SaveMgr->IsInitialLoadComplete();
}

bool UPlayerSessionSubsystem::IsOfflineGainsPending() const
{
	if (UCGDevSettings::IsOfflineMode())
	{
		return false;
	}
	const FString Pid = GetCurrentPid();
	if (!Pid.IsEmpty() && Pid.Equals(AbandonedPid, ESearchCase::CaseSensitive))
	{
		return false;
	}
	// 인증이 잠깐 풀린 동안(Pid 비어 있음)은 이미 연 계정을 그대로 열린 것으로 본다
	const bool bStartApplied = !OpenedPid.IsEmpty()
		&& (Pid.IsEmpty() || OpenedPid.Equals(Pid, ESearchCase::CaseSensitive));
	return !bStartApplied || bAwaitingResume || Journal.IsPending();
}

bool UPlayerSessionSubsystem::SaveNow()
{
	USaveLoadManager* SaveMgr = GetSaveManager();
	return SaveMgr && SaveMgr->SaveGameData();
}

void UPlayerSessionSubsystem::NotifyAuthRejected(const FCloudResponse& Response)
{
	UGameInstance* GI = GetGameInstance();
	if (UFirebaseAuthSubsystem* AuthMgr = GI ? GI->GetSubsystem<UFirebaseAuthSubsystem>() : nullptr)
	{
		// 토큰만 복구시킨다 ― 열기는 OnAuthReady(true) 나 재시도 타이머가 같은 opId 로 다시 보낸다
		AuthMgr->NotifyAuthRejected(Response.Code);
	}
}

void UPlayerSessionSubsystem::HandleAuthReady(bool bReady)
{
	if (bReady)
	{
		TryBeginOpen();
	}
}

void UPlayerSessionSubsystem::RestorePersistedState(const FPlayerSessionOpenJournal& InJournal, double InUnsyncedOnlineSeconds)
{
	Journal = InJournal;
	bJournalCarriedOver = Journal.IsPending();
	UnsyncedOnlineSeconds = FPlayerSessionRules::SubtractUnsynced(InUnsyncedOnlineSeconds, 0.0);
	if (bJournalCarriedOver)
	{
		UE_LOG(LogTemp, Log, TEXT("[PlayerSession] 이전 실행의 열기 저널 복원 op=%s kind=%s ― 인증 뒤 같은 opId 로 리플레이"),
			*Journal.OpId.Left(8), FPlayerSessionRules::LexOpenKind(Journal.Kind));
	}
}

FString UPlayerSessionSubsystem::DescribeStateForDebug() const
{
	const FString JournalText = Journal.IsPending()
		? FString::Printf(TEXT("%s/%s pid=%s"), FPlayerSessionRules::LexOpenKind(Journal.Kind), *Journal.OpId.Left(8), *Journal.Pid)
		: FString(TEXT("none"));
	const FString IntervalEndText = OfflineGainsIntervalEndUtc.GetTicks() == 0 ? FString(TEXT("-")) : OfflineGainsIntervalEndUtc.ToIso8601();
	return FString::Printf(
		TEXT("opened=%s abandoned=%s openInFlight=%d retry=%d resumeRequested=%d awaitingResume=%d tickInFlight=%d background=%d journal=%s unsynced=%.1fs intervalEnd=%s"),
		OpenedPid.IsEmpty() ? TEXT("-") : *OpenedPid,
		AbandonedPid.IsEmpty() ? TEXT("-") : *AbandonedPid,
		bOpenRequestInFlight ? 1 : 0,
		OpenRetryAttempt,
		bResumeRequested ? 1 : 0,
		bAwaitingResume ? 1 : 0,
		bTickInFlight ? 1 : 0,
		bInBackground ? 1 : 0,
		*JournalText,
		UnsyncedOnlineSeconds,
		*IntervalEndText);
}

// ===== 열기 (start · resume) =====

void UPlayerSessionSubsystem::Open(ESessionOpenKind Kind)
{
	if (UCGDevSettings::IsOfflineMode())
	{
		return;
	}
	if (Kind == ESessionOpenKind::Resume)
	{
		bAwaitingResume = true;
		bResumeRequested = true;
	}
	TryBeginOpen();
}

void UPlayerSessionSubsystem::TryBeginOpen()
{
	// tick 응답을 먼저 반영해야 열기가 보내는 미동기 초가 tick 몫을 두 번 빼지 않는다
	if (bOpenRequestInFlight || bTickInFlight || !IsOpenGateReady())
	{
		return;
	}
	const FString Pid = GetCurrentPid();
	if (Pid.Equals(AbandonedPid, ESearchCase::CaseSensitive))
	{
		return;
	}

	if (Journal.IsPending())
	{
		if (FPlayerSessionRules::ShouldReplayJournal(Journal, Pid))
		{
			SendOpen();
			return;
		}
		// 다른 계정의 opId 는 서버에서 다른 문서다 ― 남겨 두면 이 계정의 열기가 영원히 막힌다
		UE_LOG(LogTemp, Warning, TEXT("[PlayerSession] 다른 계정의 열기 저널을 버린다 op=%s"), *Journal.OpId.Left(8));
		Journal = FPlayerSessionOpenJournal();
		bJournalCarriedOver = false;
		SaveNow();
	}

	const bool bNeedStart = !OpenedPid.Equals(Pid, ESearchCase::CaseSensitive);
	if (!bNeedStart && !bResumeRequested)
	{
		return;
	}

	Journal.OpId = FCloudEconomyData::MakeOpId();
	Journal.Pid = Pid;
	// 이 계정으로 아직 열지 않았으면 start 가 복귀 구간까지 덮는다
	Journal.Kind = bNeedStart ? ESessionOpenKind::Start : ESessionOpenKind::Resume;
	bJournalCarriedOver = false;
	bResumeRequested = false;
	OpenRetryAttempt = 0;

	// 서버가 처리했는데 응답 전에 앱이 죽어도 다음 실행이 같은 opId 로 받게 보내기 전에 남긴다
	if (!SaveNow())
	{
		UE_LOG(LogTemp, Warning, TEXT("[PlayerSession] %s 저널 저장 실패 op=%s ― 그대로 보낸다(응답 유실 시 이 구간만 잃는다)"),
			FPlayerSessionRules::LexOpenKind(Journal.Kind), *Journal.OpId.Left(8));
	}
	SendOpen();
}

void UPlayerSessionSubsystem::SendOpen()
{
	UGameInstance* GI = GetGameInstance();
	const UFirebaseAuthSubsystem* AuthMgr = GI ? GI->GetSubsystem<UFirebaseAuthSubsystem>() : nullptr;
	if (!AuthMgr || !Journal.IsPending())
	{
		return;
	}
	GI->GetTimerManager().ClearTimer(OpenRetryTimer);

	FCloudRequest Request;
	Request.Verb = TEXT("POST");
	Request.Path = PlayerSessionPath;
	// 재전송마다 그 순간의 미동기 초를 싣는다 ― 서버는 지문에서 빼고 실제로 쓴 값(unsyncedUsed)을 돌려준다
	Request.Body = FPlayerSessionRules::BuildOpenBody(Journal.Kind, Journal.OpId, UnsyncedOnlineSeconds);
	Request.IdToken = AuthMgr->GetIdToken();
	Request.Tag = PlayerSessionLogTag;
	Request.Action = FPlayerSessionRules::LexOpenKind(Journal.Kind);
	Request.OpId = Journal.OpId;

	bOpenRequestInFlight = true;
	const FString OpId = Journal.OpId;
	const double StartSeconds = FPlatformTime::Seconds();
	TWeakObjectPtr<UPlayerSessionSubsystem> WeakSelf(this);
	FCloudHttp::Send(Request, [WeakSelf, OpId, StartSeconds](const FCloudResponse& Response)
	{
		if (UPlayerSessionSubsystem* Self = WeakSelf.Get())
		{
			Self->HandleOpenResponse(OpId, StartSeconds, Response);
		}
	});
}

void UPlayerSessionSubsystem::HandleOpenResponse(const FString& OpId, double StartSeconds, const FCloudResponse& Response)
{
	bOpenRequestInFlight = false;
	const int32 ElapsedMs = PlayerSessionElapsedMs(StartSeconds);

	if (!Journal.IsPending() || !Journal.OpId.Equals(OpId, ESearchCase::CaseSensitive))
	{
		UE_LOG(LogTemp, Warning, TEXT("[PlayerSession] 열기 저널 없음 op=%s ― 응답을 버린다"), *OpId.Left(8));
		return;
	}

	const FCloudOpResult OpResult = FPlayerSessionRules::ToOpResult(Response, OpId);
	const TCHAR* KindText = FPlayerSessionRules::LexOpenKind(Journal.Kind);
	switch (FPlayerSessionRules::ClassifyOpenOutcome(OpResult))
	{
	case ESessionOpenStep::Applied:
		ApplyOpenResult(OpResult, ElapsedMs);
		return;

	case ESessionOpenStep::Retry:
		UE_LOG(LogTemp, Warning, TEXT("[PlayerSession] %s fail op=%s offline=0 replayed=0 ms=%d code=%s http=%d ― 같은 opId 로 재시도"),
			KindText, *OpId.Left(8), ElapsedMs, *OpResult.Code.ToString(), OpResult.HttpStatus);
		if (Response.HttpStatus == 401)
		{
			NotifyAuthRejected(Response);
		}
		ScheduleOpenRetry();
		return;

	default:
		break;
	}

	// 서버가 기준점을 옮기지 않았다 ― 다음 실행의 열기가 그 구간을 받으므로 손실·이중 지급이 없다
	UE_LOG(LogTemp, Error, TEXT("[PlayerSession] %s fail op=%s offline=0 replayed=0 ms=%d code=%s http=%d msg=%s ― 열기를 포기한다(이 실행은 tick 도 보내지 않는다)"),
		KindText, *OpId.Left(8), ElapsedMs, *OpResult.Code.ToString(), OpResult.HttpStatus, *OpResult.Message);
	if (Journal.Pid.Equals(GetCurrentPid(), ESearchCase::CaseSensitive))
	{
		// 정지·쓰기 영구 거절은 경제 요청과 같은 계정 잠금으로 묶는다(저널 재시도·랭킹·도시 업로드도 함께 멈춘다)
		PlayerSessionNotifyWriteRejection(GetGameInstance(), OpResult.HttpStatus, OpResult.Code, TEXT("session.open"));
	}
	AbandonedPid = Journal.Pid;
	Journal = FPlayerSessionOpenJournal();
	bJournalCarriedOver = false;
	bResumeRequested = false;
	OpenRetryAttempt = 0;
	SaveNow();
}

void UPlayerSessionSubsystem::ApplyOpenResult(const FCloudOpResult& OpResult, int32 ElapsedMs)
{
	const FPlayerSessionOpenJournal Applied = Journal;
	const bool bWasCarriedOver = bJournalCarriedOver;

	FSessionHeartbeatResult Result;
	FString ParseError;
	if (!FPlayerSessionRules::ParseHeartbeatResult(OpResult.Result, Result, ParseError))
	{
		// 서버는 이미 기준점을 옮겼다 ― 다시 보내도 같은 영수증이라 이 구간은 0초로 닫는다
		UE_LOG(LogTemp, Error, TEXT("[PlayerSession] %s ok op=%s 응답 result 를 못 읽었다(%s) ― 이 구간은 0초로 적용"),
			FPlayerSessionRules::LexOpenKind(Applied.Kind), *Applied.OpId.Left(8), *ParseError);
	}

	// 이중 지급 차단: 방송보다 먼저 메모리에서 저널을 지운다 ― 디스크에는 "저널+보상 없음" 또는 "저널 없음+보상" 만 남는다
	Journal = FPlayerSessionOpenJournal();
	bJournalCarriedOver = false;
	OpenRetryAttempt = 0;
	UnsyncedOnlineSeconds = FPlayerSessionRules::SubtractUnsynced(UnsyncedOnlineSeconds, Result.UnsyncedUsed);
	OfflineGainsIntervalEndUtc = Result.IntervalEnd > 0 ? FDateTime::FromUnixTimestamp(Result.IntervalEnd) : FDateTime();

	// 이전 실행의 저널 리플레이는 그 실행의 구간이다 ― 이번 실행의 기준점은 뒤따르는 새 start 가 잡는다
	if (!bWasCarriedOver)
	{
		OpenedPid = Applied.Pid;
		if (!bResumeRequested)
		{
			bAwaitingResume = false;
		}
	}

	UE_LOG(LogTemp, Log, TEXT("[PlayerSession] %s ok op=%s offline=%.0f unsynced=%.1f replayed=%d ms=%d"),
		FPlayerSessionRules::LexOpenKind(Applied.Kind), *Applied.OpId.Left(8), Result.OfflineSeconds,
		Result.UnsyncedUsed, OpResult.bReplayed ? 1 : 0, ElapsedMs);

	OnOfflineGainsRequested.Broadcast(static_cast<float>(Result.OfflineSeconds));

	// 채광소·공장 리스너가 사무실 리스너 뒤에 돌 수 있다 ― 저널 삭제와 정산 전부를 마지막에 한 스냅샷으로 남긴다
	SaveNow();

	TryBeginOpen();
}

void UPlayerSessionSubsystem::ScheduleOpenRetry()
{
	OpenRetryAttempt = FMath::Min(OpenRetryAttempt + 1, PlayerSessionMaxRetryAttempt);
	const float DelaySeconds = FCloudCommerceRules::RetryDelaySeconds(OpenRetryAttempt);
	UE_LOG(LogTemp, Warning, TEXT("[PlayerSession] 열기 미확정 ― %.0f초 뒤 같은 opId 로 재전송 op=%s"),
		DelaySeconds, *Journal.OpId.Left(8));
	if (UGameInstance* GI = GetGameInstance())
	{
		GI->GetTimerManager().SetTimer(OpenRetryTimer, this, &UPlayerSessionSubsystem::HandleOpenRetryTimer,
			DelaySeconds, /*bLoop=*/false);
	}
}

void UPlayerSessionSubsystem::HandleOpenRetryTimer()
{
	// 인증이 아직 복구되지 않았으면 OnAuthReady(true) 가 다시 부른다
	TryBeginOpen();
}

// ===== tick (생존 신호) =====

void UPlayerSessionSubsystem::HandleTickTimer()
{
	if (UCGDevSettings::IsOfflineMode() || bTickInFlight)
	{
		return;
	}

	FSessionTickGate Gate;
	Gate.CurrentPid = GetCurrentPid();
	Gate.OpenedPid = OpenedPid;
	Gate.bOpenInFlight = Journal.IsPending() || bOpenRequestInFlight;
	Gate.bAwaitingResume = bAwaitingResume;
	if (!FPlayerSessionRules::CanSendTick(Gate) || Gate.CurrentPid.Equals(AbandonedPid, ESearchCase::CaseSensitive))
	{
		return;
	}

	UGameInstance* GI = GetGameInstance();
	// 서버가 이 계정의 쓰기를 영구 거절했다 ― 잠금이 풀릴 때까지 기준점 이동을 보내지 않는다(다음 열기가 구간을 받는다)
	const UCloudEconomySubsystem* WriteGate = GI ? GI->GetSubsystem<UCloudEconomySubsystem>() : nullptr;
	if (WriteGate && WriteGate->IsWriteForbidden())
	{
		return;
	}
	const UFirebaseAuthSubsystem* AuthMgr = GI ? GI->GetSubsystem<UFirebaseAuthSubsystem>() : nullptr;
	if (!AuthMgr || AuthMgr->GetIdToken().IsEmpty())
	{
		return;
	}

	FCloudRequest Request;
	Request.Verb = TEXT("POST");
	Request.Path = PlayerSessionPath;
	Request.Body = FPlayerSessionRules::BuildTickBody();
	Request.IdToken = AuthMgr->GetIdToken();
	Request.Tag = PlayerSessionLogTag;
	Request.Action = TEXT("tick");

	// 수락되면 보낸 순간의 값만 뺀다 ― 응답을 기다리는 동안 쌓인 몫은 다음 기준점 몫이다
	const double SentUnsynced = UnsyncedOnlineSeconds;
	const FString SentPid = Gate.CurrentPid;
	bTickInFlight = true;
	TWeakObjectPtr<UPlayerSessionSubsystem> WeakSelf(this);
	FCloudHttp::Send(Request, [WeakSelf, SentPid, SentUnsynced](const FCloudResponse& Response)
	{
		if (UPlayerSessionSubsystem* Self = WeakSelf.Get())
		{
			Self->HandleTickResponse(SentPid, SentUnsynced, Response);
		}
	});
}

void UPlayerSessionSubsystem::HandleTickResponse(const FString& SentPid, double SentUnsynced, const FCloudResponse& Response)
{
	bTickInFlight = false;

	if (!Response.bOk)
	{
		UE_LOG(LogTemp, Warning, TEXT("[PlayerSession] tick fail accepted=0 code=%s http=%d"), *Response.Code, Response.HttpStatus);
		if (Response.HttpStatus == 401)
		{
			NotifyAuthRejected(Response);
		}
		else if (SentPid.Equals(GetCurrentPid(), ESearchCase::CaseSensitive))
		{
			// 열린 뒤 정지(ACCOUNT_BANNED)·삭제(FORBIDDEN)된 계정 ― 600초마다 같은 거절을 받지 않게 경제와 같은 잠금으로 묶는다
			PlayerSessionNotifyWriteRejection(GetGameInstance(), Response.HttpStatus,
				Response.Code.IsEmpty() ? NAME_None : FName(*Response.Code), TEXT("session.tick"));
		}
	}
	else
	{
		FSessionHeartbeatResult Result;
		FString ParseError;
		if (!FPlayerSessionRules::ParseHeartbeatResult(Response.Result, Result, ParseError))
		{
			UE_LOG(LogTemp, Error, TEXT("[PlayerSession] tick fail accepted=0 code=INTERNAL msg=%s"), *ParseError);
		}
		else
		{
			if (Result.bAccepted && SentPid.Equals(GetCurrentPid(), ESearchCase::CaseSensitive))
			{
				UnsyncedOnlineSeconds = FPlayerSessionRules::SubtractUnsynced(UnsyncedOnlineSeconds, SentUnsynced);
			}
			UE_LOG(LogTemp, Log, TEXT("[PlayerSession] tick ok accepted=%d"), Result.bAccepted ? 1 : 0);
		}
	}

	// tick 이 나가 있는 동안 미룬 열기(복귀 resume 등)를 이어 보낸다
	TryBeginOpen();
}

// ===== 미동기 온라인 초 =====

bool UPlayerSessionSubsystem::HandleCoreTick(float /*DeltaTime*/)
{
	// 실제 경과로 센다 ― 게임 시간 배율·일시정지와 무관하게 앱이 돈 시간이다
	const double NowSeconds = FPlatformTime::Seconds();
	const double FrameSeconds = NowSeconds - LastCoreTickSeconds;
	LastCoreTickSeconds = NowSeconds;

	if (bInBackground || UCGDevSettings::IsOfflineMode())
	{
		return true;
	}
	const USaveLoadManager* SaveMgr = GetSaveManager();
	if (!SaveMgr || !SaveMgr->IsInitialLoadComplete())
	{
		return true;
	}
	if (!bInitialLoadObserved)
	{
		// 로드가 끝난 첫 프레임 ― 그 전 구간은 세지 않고 열기 게이트만 연다
		bInitialLoadObserved = true;
		TryBeginOpen();
		return true;
	}

	UnsyncedOnlineSeconds = FPlayerSessionRules::AccumulateUnsynced(UnsyncedOnlineSeconds, FrameSeconds);
	return true;
}

void UPlayerSessionSubsystem::HandleAppWillEnterBackground()
{
	bInBackground = true;
}

void UPlayerSessionSubsystem::HandleAppHasEnteredForeground()
{
	bInBackground = false;
	// 백그라운드 구간이 첫 프레임 경과로 들어오지 않게 기준을 지금으로 옮긴다
	LastCoreTickSeconds = FPlatformTime::Seconds();
}

// ===== 개발 로컬 모드 =====

void UPlayerSessionSubsystem::BroadcastLocalOfflineSeconds(float OfflineSeconds)
{
	// 서버 구간이 없다 ― 구간 끝은 기기 시각
	OfflineGainsIntervalEndUtc = FDateTime::UtcNow();
	OnOfflineGainsRequested.Broadcast(OfflineSeconds);
}
