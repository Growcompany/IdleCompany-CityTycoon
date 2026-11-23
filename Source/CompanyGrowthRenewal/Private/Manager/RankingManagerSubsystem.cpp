#include "Manager/RankingManagerSubsystem.h"
#include "Utils/CGTimerUtils.h"
#include "Global/CGDevSettings.h"
#include "Manager/SaveLoadManager.h"
#include "Manager/CloudEconomySubsystem.h"
#include "Manager/FirebaseAuthSubsystem.h"
#include "Manager/ResourceItemManager.h"
#include "Data/CloudCommerceRules.h"
#include "Data/RankingReadRules.h"
#include "Utils/CloudHttp.h"
#include "Misc/CoreDelegates.h"
#include "Core/CGGameInstance.h"
#include "Data/GameSaveData.h"
#include "Data/EntitySaveData.h"
#include "Data/BuildingSaveData.h"
#include "Manager/CityAcquisitionManager.h"
#include "Manager/UIManagerSubsystem.h"
#include "Dom/JsonObject.h"
#include "Engine/World.h"
#include "TimerManager.h"

namespace
{
	// 유니티 빌드에서 익명 네임스페이스도 묶음 전체에 보인다 ― 파일 고유 접두를 붙인다
	const TCHAR* const RankingManagerTag = TEXT("RankingManager");

	int32 RankingManagerElapsedMs(double StartSeconds)
	{
		return static_cast<int32>((FPlatformTime::Seconds() - StartSeconds) * 1000.0);
	}

	bool RankingManagerIsTab(int32 TabIndex)
	{
		return TabIndex == FRankingReadRules::MarketCapTab || TabIndex == FRankingReadRules::WeeklyRevenueTab;
	}

	const TCHAR* const RankingManagerVisitEconomyBusyMessage = TEXT("처리 중인 작업이 끝난 뒤 방문할 수 있어요");

	// 방문은 랭킹 창이 그리지 않는다 ― 누른 사람에게 실패 사유를 토스트로 알린다
	void RankingManagerNotifyVisitFailure(const UGameInstance* GI, const FString& Message)
	{
		if (UUIManagerSubsystem* UIMgr = GI ? GI->GetSubsystem<UUIManagerSubsystem>() : nullptr)
		{
			UIMgr->ShowRejectNotification(FText::FromString(Message));
		}
	}
}

void URankingManagerSubsystem::Initialize(FSubsystemCollectionBase& Collection)
{
	Super::Initialize(Collection);

	// 보고·조회는 인증 준비를 기다린다 ― 바인딩 전에 인증 서브시스템이 있어야 한다
	Collection.InitializeDependency<UFirebaseAuthSubsystem>();
	Collection.InitializeDependency<USaveLoadManager>();

	UGameInstance* GI = GetGameInstance();
	if (UFirebaseAuthSubsystem* AuthMgr = GI->GetSubsystem<UFirebaseAuthSubsystem>())
	{
		AuthMgr->OnAuthReady.AddUObject(this, &URankingManagerSubsystem::HandleAuthReady);
	}
	if (USaveLoadManager* SaveMgr = GI->GetSubsystem<USaveLoadManager>())
	{
		SaveMgr->OnGameDataLoaded.AddUObject(this, &URankingManagerSubsystem::HandleGameDataLoaded);
	}
	ForegroundHandle = FCoreDelegates::ApplicationHasEnteredForegroundDelegate.AddUObject(
		this, &URankingManagerSubsystem::HandleAppForeground);
	GI->GetTimerManager().SetTimer(ReportTimer, this, &URankingManagerSubsystem::HandleReportTimer,
		ReportIntervalSeconds, /*bLoop=*/true);

	UE_LOG(LogTemp, Log, TEXT("[RankingManager] 초기화 완료"));
}

void URankingManagerSubsystem::Deinitialize()
{
	CancelPendingVisit();

	// 종료 중에는 응답을 받을 수 없다 ― 마지막 보고를 쏘지 않는다(저널이 있으면 다음 실행이 같은 바디로 다시 보낸다)
	FCoreDelegates::ApplicationHasEnteredForegroundDelegate.Remove(ForegroundHandle);
	ForegroundHandle.Reset();
	if (UGameInstance* GI = GetGameInstance())
	{
		if (FTimerManager* Timers = CGTimer::GetLive(GI))
		{
			Timers->ClearTimer(ReportTimer);
			Timers->ClearTimer(ReportRetryTimer);
		}
		if (UFirebaseAuthSubsystem* AuthMgr = GI->GetSubsystem<UFirebaseAuthSubsystem>())
		{
			AuthMgr->OnAuthReady.RemoveAll(this);
		}
		if (USaveLoadManager* SaveMgr = GI->GetSubsystem<USaveLoadManager>())
		{
			SaveMgr->OnGameDataLoaded.RemoveAll(this);
		}
	}

	Super::Deinitialize();
}

// ===== 점수 보고 (POST /ranking/report) =====

void URankingManagerSubsystem::AccumulateWeeklyRevenue(int64 Delta)
{
	UGameInstance* GI = GetGameInstance();
	USaveLoadManager* SaveMgr = GI ? GI->GetSubsystem<USaveLoadManager>() : nullptr;
	// 최초 로드 전의 캐시는 로드가 통째로 갈아 끼운다 ― 그 전에는 읽지도 쓰지도 않는다
	USaveGame_GameData* SaveData = SaveMgr && SaveMgr->IsInitialLoadComplete() ? SaveMgr->GetCurrentSaveData() : nullptr;
	if (SaveData)
	{
		AccumulateWeeklyRevenue(SaveData->GameData, Delta);
	}
}

void URankingManagerSubsystem::AccumulateWeeklyRevenue(FGameSaveData& Target, int64 Delta) const
{
	if (UCGDevSettings::IsOfflineMode() || Delta <= 0)
	{
		return;
	}
	const UGameInstance* GI = GetGameInstance();
	const USaveLoadManager* SaveMgr = GI ? GI->GetSubsystem<USaveLoadManager>() : nullptr;
	// dev 프리셋 시드의 지급은 번 돈이 아니다 ― 실제 랭킹을 오염시키지 않는다
	if (!SaveMgr || !SaveMgr->IsInitialLoadComplete() || SaveMgr->IsLeaderboardUploadSuppressed())
	{
		return;
	}
	Target.UnreportedWeeklyRevenue = FCloudCommerceRules::AddWeeklyRevenue(Target.UnreportedWeeklyRevenue, Delta);
}

void URankingManagerSubsystem::ReportToServer(bool bForce)
{
	if (UCGDevSettings::IsOfflineMode())
	{
		return;
	}

	UGameInstance* GI = GetGameInstance();
	const UCGGameInstance* CGInstance = Cast<UCGGameInstance>(GI);
	// 방문 중 화면의 도시는 남의 것이다 ― 내 점수 보고는 복귀 뒤로 미룬다
	if (!GI || (CGInstance && CGInstance->IsVisitMode()))
	{
		return;
	}

	USaveLoadManager* SaveMgr = GI->GetSubsystem<USaveLoadManager>();
	const UFirebaseAuthSubsystem* AuthMgr = GI->GetSubsystem<UFirebaseAuthSubsystem>();
	if (!SaveMgr || !SaveMgr->IsInitialLoadComplete() || SaveMgr->IsLeaderboardUploadSuppressed() ||
		!AuthMgr || !AuthMgr->IsAuthReady() || AuthMgr->GetPid().IsEmpty() || bReportInFlight)
	{
		return;
	}
	// 서버가 이 계정의 쓰기를 영구 거절했다(403 FORBIDDEN) ― 저널은 남겨 두고 잠금이 풀릴 때까지 보내지 않는다(재시도 타이머도 여기서 멈춘다)
	const UCloudEconomySubsystem* WriteGate = GI->GetSubsystem<UCloudEconomySubsystem>();
	if (WriteGate && WriteGate->IsWriteForbidden())
	{
		return;
	}

	USaveGame_GameData* SaveData = SaveMgr->GetCurrentSaveData();
	if (!SaveData)
	{
		return;
	}

	FGameSaveData& GD = SaveData->GameData;
	if (GD.PendingRankingReport.IsPending())
	{
		if (GD.PendingRankingReport.Pid == AuthMgr->GetPid())
		{
			// 앞 보고가 확정되지 않았다 ― 새로 만들지 않고 같은 opId·같은 바디를 다시 보낸다.
			// 방문 중에 확정한 저널이 복귀 로드로 되살아나도 그대로 보낸다: 그 세이브의 누산분에는 이 저널 몫이 없으므로
			// 이미 수락된 것이면 리플레이 수락이 아무것도 바꾸지 않고, 보류·거절된 것이면 이번에 한 번만 집계된다
			const FRankingReportTransaction Pending = GD.PendingRankingReport;
			DispatchRankingReport(Pending);
			return;
		}
		// 다른 계정의 보고는 이 계정 토큰으로 보낼 수 없다 ― 남겨 두면 이 계정의 보고가 영원히 막힌다.
		// 그 몫은 이 세이브가 번 매출이라 누산분으로 돌려 지금 계정의 다음 보고에 싣는다
		UE_LOG(LogTemp, Warning, TEXT("[RankingManager] 다른 계정의 랭킹 보고 저널을 버린다 op=%s ― 주간 몫 %lld 은 누산분으로"),
			*GD.PendingRankingReport.OpId.Left(8), GD.PendingRankingReport.WeeklyDelta);
		GD.UnreportedWeeklyRevenue = FCloudCommerceRules::AddWeeklyRevenue(GD.UnreportedWeeklyRevenue, GD.PendingRankingReport.WeeklyDelta);
		GD.PendingRankingReport = FRankingReportTransaction();
		SaveMgr->RequestDeferredSave();
	}

	const double Now = FPlatformTime::Seconds();
	if (Now - LastReportSendTime < ServerReportThrottleSeconds)
	{
		return;
	}

	FRankingProfileFields Profile;
	if (!BuildRankingProfileFields(Profile))
	{
		return;
	}
	const UResourceItemManager* Resources = GI->GetSubsystem<UResourceItemManager>();
	const int64 MarketCap = Resources ? Resources->GetResourceAmount(EResourceType::MarketCap) : 0;
	const FString ProfileSignature = FCloudCommerceRules::BuildRankingProfileSignature(Profile);

	const int64 WeeklyDelta = GD.UnreportedWeeklyRevenue;
	if (!bForce && bHasReportedSnapshot && WeeklyDelta <= 0 &&
		MarketCap == LastReportedMarketCap && ProfileSignature == LastReportedProfile)
	{
		return;
	}

	FRankingReportTransaction NewJournal;
	NewJournal.OpId = FCloudEconomyData::MakeOpId();
	NewJournal.Pid = AuthMgr->GetPid();
	NewJournal.WeeklyDelta = WeeklyDelta;
	NewJournal.MarketCap = MarketCap;
	NewJournal.ProfileSignature = ProfileSignature;
	NewJournal.Body = FCloudCommerceRules::BuildRankingReportBody(NewJournal.OpId, MarketCap, WeeklyDelta, Profile);
	// 누산분을 통째로 저널로 옮긴다 ― 미보고 합계(누산분 + 저널 몫)는 그대로이고, 보고가 나가 있는 동안의 매출은 누산분에 새로 쌓인다
	GD.PendingRankingReport = NewJournal;
	GD.UnreportedWeeklyRevenue = 0;

	// 저널과 비운 누산분이 디스크에 실린 뒤에만 보낸다. 지연 저장을 기다리다 그 사이 수락 후 앱이 죽으면
	// 디스크의 옛 누산분이 같은 매출을 다음 실행에서 새 opId 로 한 번 더 보낸다(같은 저널 재전송은 서버 영수증이 막는다)
	if (!SaveMgr->SaveGameData())
	{
		if (USaveGame_GameData* AfterSave = SaveMgr->GetCurrentSaveData())
		{
			FGameSaveData& Restore = AfterSave->GameData;
			if (Restore.PendingRankingReport.OpId == NewJournal.OpId)
			{
				Restore.PendingRankingReport = FRankingReportTransaction();
				Restore.UnreportedWeeklyRevenue = FCloudCommerceRules::AddWeeklyRevenue(Restore.UnreportedWeeklyRevenue, NewJournal.WeeklyDelta);
			}
		}
		UE_LOG(LogTemp, Warning, TEXT("[RankingManager] 랭킹 보고 저널을 저장하지 못해 보내지 않는다 op=%s ― 주간 몫 %lld 은 누산분으로"),
			*NewJournal.OpId.Left(8), NewJournal.WeeklyDelta);
		return;
	}

	UE_LOG(LogTemp, Log, TEXT("[RankingManager] 랭킹 보고 op=%s force=%d marketCap=%lld weeklyDelta=%lld"),
		*NewJournal.OpId.Left(8), bForce ? 1 : 0, MarketCap, NewJournal.WeeklyDelta);
	DispatchRankingReport(NewJournal);
}

void URankingManagerSubsystem::DispatchRankingReport(const FRankingReportTransaction& Journal)
{
	UCloudEconomySubsystem* Cloud = GetGameInstance()->GetSubsystem<UCloudEconomySubsystem>();
	if (!Cloud)
	{
		return;
	}

	bReportInFlight = true;
	LastReportSendTime = FPlatformTime::Seconds();
	const FString OpId = Journal.OpId;
	Cloud->RequestRankingReport(Journal, UCloudEconomySubsystem::FOnCloudOp::CreateWeakLambda(this,
		[this, OpId](const FCloudOpResult& Result)
		{
			FinishRankingReport(OpId, Result);
		}));
}

void URankingManagerSubsystem::FinishRankingReport(const FString& OpId, const FCloudOpResult& Result)
{
	bReportInFlight = false;

	USaveLoadManager* SaveMgr = GetGameInstance()->GetSubsystem<USaveLoadManager>();
	USaveGame_GameData* SaveData = SaveMgr ? SaveMgr->GetCurrentSaveData() : nullptr;
	if (!SaveData || SaveData->GameData.PendingRankingReport.OpId != OpId)
	{
		UE_LOG(LogTemp, Warning, TEXT("[RankingManager] 랭킹 보고 저널 없음 op=%s ― 응답을 버린다"), *OpId.Left(8));
		return;
	}

	const FRankingReportTransaction Journal = SaveData->GameData.PendingRankingReport;
	int64& Unreported = SaveData->GameData.UnreportedWeeklyRevenue;
	const int64 UnreportedBefore = Unreported;
	switch (FCloudCommerceRules::ApplyRankingOutcome(Unreported, Journal, Result))
	{
	case ERankingReportStep::Retry:
		ScheduleReportRetry();
		return;

	case ERankingReportStep::Accepted:
		ReportRetryAttempt = 0;
		bHasReportedSnapshot = true;
		LastReportedMarketCap = Journal.MarketCap;
		LastReportedProfile = Journal.ProfileSignature;
		UE_LOG(LogTemp, Log, TEXT("[RankingManager] 랭킹 보고 수락 op=%s replayed=%d weeklyDelta=%lld unreported=%lld"),
			*OpId.Left(8), Result.bReplayed ? 1 : 0, Journal.WeeklyDelta, Unreported);
		break;

	case ERankingReportStep::Throttled:
		// 서버 60초 가드 ― 영수증이 없으므로 저널 몫은 누산분으로 돌아가 다음 보고가 새 opId 로 다시 싣는다
		ReportRetryAttempt = 0;
		UE_LOG(LogTemp, Log, TEXT("[RankingManager] 랭킹 보고 보류(서버 60초 가드) op=%s ― 누산분 %lld -> %lld"),
			*OpId.Left(8), UnreportedBefore, Unreported);
		break;

	default:
		ReportRetryAttempt = 0;
		UE_LOG(LogTemp, Error, TEXT("[RankingManager] 랭킹 보고 거절 op=%s code=%s http=%d msg=%s ― 누산분 %lld -> %lld"),
			*OpId.Left(8), *Result.Code.ToString(), Result.HttpStatus, *Result.Message, UnreportedBefore, Unreported);
		break;
	}

	SaveData->GameData.PendingRankingReport = FRankingReportTransaction();
	SaveMgr->RequestDeferredSave();
}

void URankingManagerSubsystem::ScheduleReportRetry()
{
	ReportRetryAttempt = FMath::Min(ReportRetryAttempt + 1, 4);
	const float DelaySeconds = FCloudCommerceRules::RetryDelaySeconds(ReportRetryAttempt);
	UE_LOG(LogTemp, Warning, TEXT("[RankingManager] 랭킹 보고 미확정 ― %.0f초 뒤 같은 opId 로 재전송"), DelaySeconds);
	GetGameInstance()->GetTimerManager().SetTimer(ReportRetryTimer, this,
		&URankingManagerSubsystem::HandleReportTimer, DelaySeconds, /*bLoop=*/false);
}

void URankingManagerSubsystem::HandleReportTimer()
{
	ReportToServer(/*bForce=*/false);
}

void URankingManagerSubsystem::HandleAuthReady(bool bReady)
{
	if (bReady)
	{
		// 로그인 직후 1회 ― 남은 저널이 있으면 그것부터 보낸다
		ReportToServer(/*bForce=*/false);
	}
}

void URankingManagerSubsystem::HandleGameDataLoaded()
{
	// 브로드캐스트 시점엔 최초 로드 완료 플래그가 아직 내려가 있다 ― 다음 틱에 본다
	if (UGameInstance* GI = GetGameInstance())
	{
		GI->GetTimerManager().SetTimerForNextTick(this, &URankingManagerSubsystem::HandleReportTimer);
	}
}

void URankingManagerSubsystem::HandleAppForeground()
{
	ReportToServer(/*bForce=*/true);
}

void URankingManagerSubsystem::ForceUploadRevenueScore()
{
	ReportToServer(/*bForce=*/true);
}

// ===== 서버 요청 공용 =====

bool URankingManagerSubsystem::IsServerReady() const
{
	const UGameInstance* GI = GetGameInstance();
	const UFirebaseAuthSubsystem* AuthMgr = GI ? GI->GetSubsystem<UFirebaseAuthSubsystem>() : nullptr;
	return AuthMgr && AuthMgr->IsAuthReady() && !AuthMgr->GetPid().IsEmpty() && !AuthMgr->GetIdToken().IsEmpty();
}

void URankingManagerSubsystem::SendServerRequest(FCloudRequest Request, TFunction<void(const FCloudResponse&)> OnDone, bool bAllowAuthRetry)
{
	// 재전송은 갱신된 토큰을 다시 읽어야 한다 ― 요청에 담긴 옛 토큰을 쓰면 같은 401 이 돌아온다
	{
		const UGameInstance* GI = GetGameInstance();
		const UFirebaseAuthSubsystem* AuthMgr = GI ? GI->GetSubsystem<UFirebaseAuthSubsystem>() : nullptr;
		Request.IdToken = AuthMgr ? AuthMgr->GetIdToken() : FString();
	}

	TWeakObjectPtr<URankingManagerSubsystem> WeakSelf(this);
	FCloudHttp::Send(Request, [WeakSelf, Request, OnDone, bAllowAuthRetry](const FCloudResponse& Response)
	{
		URankingManagerSubsystem* Self = WeakSelf.Get();
		if (!Self)
		{
			return;
		}

		UGameInstance* GI = Self->GetGameInstance();
		UFirebaseAuthSubsystem* AuthMgr = GI ? GI->GetSubsystem<UFirebaseAuthSubsystem>() : nullptr;
		if (Response.HttpStatus == 401 && bAllowAuthRetry && AuthMgr)
		{
			// AUTH_EXPIRED=갱신, 그 외=재교환 뒤 1회만 다시 보낸다(설계서 §3.2)
			const bool bScheduled = AuthMgr->NotifyAuthRejected(Response.Code,
				[WeakSelf, Request, OnDone, Response](bool bRecovered)
			{
				URankingManagerSubsystem* Retry = WeakSelf.Get();
				if (!Retry)
				{
					return;
				}
				if (bRecovered)
				{
					Retry->SendServerRequest(Request, OnDone, /*bAllowAuthRetry=*/false);
					return;
				}
				OnDone(Response);
			});
			if (bScheduled)
			{
				return;
			}
		}
		else if (Response.bOk && AuthMgr)
		{
			AuthMgr->NotifyAuthAccepted();
		}

		OnDone(Response);
	});
}

// ===== 리더보드 조회 (GET /ranking/top · /ranking/around) =====

void URankingManagerSubsystem::FetchLeaderboard(int32 TabIndex)
{
	const FString Path = FRankingReadRules::BuildTopPath(TabIndex);
	if (Path.IsEmpty())
	{
		UE_LOG(LogTemp, Warning, TEXT("[RankingManager] Invalid leaderboard tab: %d"), TabIndex);
		return;
	}

	LastRequestedTabIndex = TabIndex;
	if (UCGDevSettings::IsOfflineMode())
	{
		CachedLeaderboards[TabIndex].Reset();
		CachedBuiltAt[TabIndex] = 0;
		OnLeaderboardLoaded.Broadcast(TabIndex, CachedLeaderboards[TabIndex]);
		return;
	}

	const FString Board = FRankingReadRules::BoardNameFromTab(TabIndex);
	if (!IsServerReady())
	{
		// 15초 패널 타임아웃까지 로딩 점만 돌리지 않는다 ― 지금 실패를 알린다
		UE_LOG(LogTemp, Warning, TEXT("[RankingManager] ranking.top fail board=%s n=0 code=AUTH_REQUIRED ms=0"), *Board);
		OnRankingError.Broadcast(TEXT("서버에 연결되지 않아 랭킹을 불러올 수 없어요"));
		return;
	}
	if (bTopInFlight[TabIndex])
	{
		return;
	}
	bTopInFlight[TabIndex] = true;

	FCloudRequest Request;
	Request.Verb = TEXT("GET");
	Request.Path = Path;
	Request.ContentType.Reset();
	Request.Tag = RankingManagerTag;
	Request.Action = TEXT("ranking.top");

	const double StartSeconds = FPlatformTime::Seconds();
	TWeakObjectPtr<URankingManagerSubsystem> WeakSelf(this);
	SendServerRequest(Request, [WeakSelf, TabIndex, StartSeconds](const FCloudResponse& Response)
	{
		if (URankingManagerSubsystem* Self = WeakSelf.Get())
		{
			Self->HandleTopResponse(TabIndex, Response, StartSeconds);
		}
	});
}

void URankingManagerSubsystem::HandleTopResponse(int32 RequestedTab, const FCloudResponse& Response, double StartSeconds)
{
	if (RankingManagerIsTab(RequestedTab))
	{
		bTopInFlight[RequestedTab] = false;
	}
	const int32 ElapsedMs = RankingManagerElapsedMs(StartSeconds);
	const FString RequestedBoard = FRankingReadRules::BoardNameFromTab(RequestedTab);

	if (!Response.bOk)
	{
		UE_LOG(LogTemp, Warning, TEXT("[RankingManager] ranking.top fail board=%s n=0 code=%s ms=%d"),
			*RequestedBoard, *Response.Code, ElapsedMs);
		OnRankingError.Broadcast(TEXT("랭킹을 불러오지 못했어요"));
		return;
	}

	FRankingTopResult Top;
	FString ParseError;
	if (!FRankingReadRules::ParseTopResult(Response.Result, Top, ParseError))
	{
		UE_LOG(LogTemp, Error, TEXT("[RankingManager] ranking.top fail board=%s n=0 code=INTERNAL ms=%d msg=%s"),
			*RequestedBoard, ElapsedMs, *ParseError);
		OnRankingError.Broadcast(TEXT("랭킹을 불러오지 못했어요"));
		return;
	}

	if (Top.TabIndex != RequestedTab)
	{
		UE_LOG(LogTemp, Warning, TEXT("[RankingManager] ranking.top 응답 board=%s 가 요청 board=%s 와 다르다 ― 응답 board 로 반영한다"),
			*Top.Board, *RequestedBoard);
	}
	UE_LOG(LogTemp, Log, TEXT("[RankingManager] ranking.top ok board=%s n=%d code=OK ms=%d"),
		*Top.Board, Top.Entries.Num(), ElapsedMs);
	ApplyTopResult(Top);
}

void URankingManagerSubsystem::ApplyTopResult(const FRankingTopResult& Top)
{
	if (!RankingManagerIsTab(Top.TabIndex))
	{
		return;
	}
	// 빠른 탭 전환에서 늦은 응답이 다른 탭을 덮지 않게 응답의 board 로만 캐시를 고른다(PLAYBOOK §3.12)
	CachedLeaderboards[Top.TabIndex] = Top.Entries;
	CachedBuiltAt[Top.TabIndex] = Top.BuiltAt;
	OnLeaderboardLoaded.Broadcast(Top.TabIndex, CachedLeaderboards[Top.TabIndex]);
}

int64 URankingManagerSubsystem::GetLeaderboardBuiltAt(int32 TabIndex) const
{
	return RankingManagerIsTab(TabIndex) ? CachedBuiltAt[TabIndex] : 0;
}

void URankingManagerSubsystem::FetchOwnRank(int32 TabIndex)
{
	const FString Path = FRankingReadRules::BuildAroundPath(TabIndex, /*Radius=*/0);
	if (Path.IsEmpty())
	{
		UE_LOG(LogTemp, Warning, TEXT("[RankingManager] Invalid own rank tab: %d"), TabIndex);
		return;
	}
	if (UCGDevSettings::IsOfflineMode())
	{
		OnOwnRankLoaded.Broadcast(TabIndex, false, 0, 0);
		return;
	}

	const FString Board = FRankingReadRules::BoardNameFromTab(TabIndex);
	if (!IsServerReady())
	{
		// 패널 오류 경로로 보내면 시상대 미리보기까지 실패로 덮는다 ― 내 카드는 로컬 값으로 남긴다
		UE_LOG(LogTemp, Warning, TEXT("[RankingManager] ranking.around fail board=%s rank=none ms=0 code=AUTH_REQUIRED"), *Board);
		return;
	}
	if (bOwnRankInFlight[TabIndex])
	{
		return;
	}
	bOwnRankInFlight[TabIndex] = true;

	FCloudRequest Request;
	Request.Verb = TEXT("GET");
	Request.Path = Path;
	Request.ContentType.Reset();
	Request.Tag = RankingManagerTag;
	Request.Action = TEXT("ranking.around");

	const double StartSeconds = FPlatformTime::Seconds();
	TWeakObjectPtr<URankingManagerSubsystem> WeakSelf(this);
	SendServerRequest(Request, [WeakSelf, TabIndex, StartSeconds](const FCloudResponse& Response)
	{
		if (URankingManagerSubsystem* Self = WeakSelf.Get())
		{
			Self->HandleAroundResponse(TabIndex, Response, StartSeconds);
		}
	});
}

void URankingManagerSubsystem::HandleAroundResponse(int32 RequestedTab, const FCloudResponse& Response, double StartSeconds)
{
	if (RankingManagerIsTab(RequestedTab))
	{
		bOwnRankInFlight[RequestedTab] = false;
	}
	const int32 ElapsedMs = RankingManagerElapsedMs(StartSeconds);
	const FString RequestedBoard = FRankingReadRules::BoardNameFromTab(RequestedTab);

	if (!Response.bOk)
	{
		UE_LOG(LogTemp, Warning, TEXT("[RankingManager] ranking.around fail board=%s rank=none ms=%d code=%s"),
			*RequestedBoard, ElapsedMs, *Response.Code);
		return;
	}

	FRankingAroundResult Around;
	FString ParseError;
	if (!FRankingReadRules::ParseAroundResult(Response.Result, Around, ParseError))
	{
		UE_LOG(LogTemp, Error, TEXT("[RankingManager] ranking.around fail board=%s rank=none ms=%d code=INTERNAL msg=%s"),
			*RequestedBoard, ElapsedMs, *ParseError);
		return;
	}

	const FString RankText = Around.bRanked ? FString::FromInt(Around.Rank) : FString(TEXT("none"));
	UE_LOG(LogTemp, Log, TEXT("[RankingManager] ranking.around ok board=%s rank=%s ms=%d"),
		*Around.Board, *RankText, ElapsedMs);
	OnOwnRankLoaded.Broadcast(Around.TabIndex, Around.bRanked, Around.Rank, Around.Score);
}

// ===== 도시 스냅샷 (POST /city/snapshot · GET /city/{pid}) =====

void URankingManagerSubsystem::UploadCitySnapshot()
{
	if (UCGDevSettings::IsOfflineMode())
	{
		return;
	}

	UGameInstance* GI = GetGameInstance();
	const UCGGameInstance* CGInstance = Cast<UCGGameInstance>(GI);
	// 방문 중 화면의 도시는 남의 것이다 ― 복귀 뒤 커밋이 다시 판정한다
	if (!GI || (CGInstance && CGInstance->IsVisitMode()))
	{
		return;
	}
	const USaveLoadManager* SaveMgr = GI->GetSubsystem<USaveLoadManager>();
	const UFirebaseAuthSubsystem* AuthMgr = GI->GetSubsystem<UFirebaseAuthSubsystem>();
	if (!SaveMgr || SaveMgr->IsLeaderboardUploadSuppressed() || !AuthMgr || !IsServerReady())
	{
		return;
	}
	// 서버가 이 계정의 쓰기를 영구 거절했다(403 FORBIDDEN) ― 잠금이 풀린 뒤 커밋이 다시 판정한다
	const UCloudEconomySubsystem* WriteGate = GI->GetSubsystem<UCloudEconomySubsystem>();
	if (WriteGate && WriteGate->IsWriteForbidden())
	{
		return;
	}

	// 정책 상태는 계정 단위다 ― 다른 계정의 수락 서명으로 이 계정의 첫 업로드를 건너뛰지 않는다
	if (CityUploadPid != AuthMgr->GetPid())
	{
		CityUploadPid = AuthMgr->GetPid();
		bCityFirstUploadDone = false;
		bCityUploadPending = false;
		LastAcceptedCitySignature.Reset();
		LastCityUploadTime = -1.0e9;
	}
	if (bCityUploadInFlight)
	{
		bCityUploadPending = true;
		return;
	}

	// 첫 업로드 뒤 변경 간격 안에서는 서명이 무엇이든 보내지 않는다(바뀜 = 보류, 같음 = 생략).
	// 커밋마다 불리므로 이 구간에서는 도시 스냅샷 JSON 직렬화·해시를 만들지 않고 끝낸다.
	static_assert(FRankingReadRules::CityChangedUploadIntervalSeconds <= FRankingReadRules::CityRefreshUploadIntervalSeconds,
		"Early return inside the changed interval assumes the same-signature refresh interval is not shorter");
	const double Now = FPlatformTime::Seconds();
	if (bCityFirstUploadDone && Now - LastCityUploadTime < FRankingReadRules::CityChangedUploadIntervalSeconds)
	{
		return;
	}

	const FCitySnapshot Snapshot = BuildCitySnapshot();
	const FString Signature = FRankingReadRules::BuildCitySnapshotVisualSignature(Snapshot);
	const FCitySnapshotUploadVerdict Verdict = FRankingReadRules::DecideCitySnapshotUpload(
		bCityFirstUploadDone, Signature, LastAcceptedCitySignature, Now - LastCityUploadTime);
	const FString Reason = FRankingReadRules::LexUploadReason(Verdict.Reason);

	if (Verdict.Decision == ECitySnapshotUploadDecision::Skip)
	{
		return;
	}
	if (Verdict.Decision == ECitySnapshotUploadDecision::Defer)
	{
		// 커밋마다 판정하므로 보류 진입 때만 한 줄 남긴다
		if (!bCityUploadPending)
		{
			UE_LOG(LogTemp, Log, TEXT("[RankingManager] city.snapshot skip accepted=0 reason=%s bytes=0"), *Reason);
		}
		bCityUploadPending = true;
		return;
	}

	FString Body;
	FString BuildError;
	if (!FRankingReadRules::BuildCitySnapshotUploadBody(Snapshot, Body, BuildError))
	{
		// 서버가 400 을 줄 본문은 보내지 않는다 ― 같은 실패를 커밋마다 되풀이하지 않게 간격 기준만 옮긴다
		bCityFirstUploadDone = true;
		bCityUploadPending = true;
		LastCityUploadTime = Now;
		UE_LOG(LogTemp, Error, TEXT("[RankingManager] city.snapshot fail accepted=0 reason=%s bytes=0 code=BAD_REQUEST msg=%s"),
			*Reason, *BuildError);
		return;
	}

	bCityFirstUploadDone = true;
	bCityUploadInFlight = true;
	LastCityUploadTime = Now;
	const int32 Bytes = FTCHARToUTF8(*Body).Length();

	FCloudRequest Request;
	Request.Verb = TEXT("POST");
	Request.Path = TEXT("/city/snapshot");
	Request.Body = MoveTemp(Body);
	Request.Tag = RankingManagerTag;
	Request.Action = TEXT("city.snapshot");

	TWeakObjectPtr<URankingManagerSubsystem> WeakSelf(this);
	SendServerRequest(Request, [WeakSelf, Signature, Reason, Bytes](const FCloudResponse& Response)
	{
		if (URankingManagerSubsystem* Self = WeakSelf.Get())
		{
			Self->HandleCityUploadResponse(Signature, Reason, Bytes, Response);
		}
	});
}

void URankingManagerSubsystem::HandleCityUploadResponse(const FString& Signature, const FString& Reason, int32 Bytes, const FCloudResponse& Response)
{
	bCityUploadInFlight = false;

	if (!Response.bOk)
	{
		bCityUploadPending = true;
		UE_LOG(LogTemp, Warning, TEXT("[RankingManager] city.snapshot fail accepted=0 reason=%s bytes=%d code=%s"),
			*Reason, Bytes, *Response.Code);
		// 정지(ACCOUNT_BANNED)·쓰기 영구 거절(FORBIDDEN)은 경제 요청과 같은 계정 잠금으로 묶는다 ― 다음 커밋마다 다시 두드리지 않는다
		const FName FailureCode = Response.Code.IsEmpty() ? NAME_None : FName(*Response.Code);
		if (UCloudEconomySubsystem* WriteGate = GetGameInstance() ? GetGameInstance()->GetSubsystem<UCloudEconomySubsystem>() : nullptr)
		{
			WriteGate->NotifyPermanentWriteRejection(Response.HttpStatus, FailureCode, TEXT("city.snapshot"));
		}
		return;
	}

	FCitySnapshotUploadResult Result;
	FString ParseError;
	if (!FRankingReadRules::ParseCitySnapshotUploadResult(Response.Result, Result, ParseError))
	{
		bCityUploadPending = true;
		UE_LOG(LogTemp, Error, TEXT("[RankingManager] city.snapshot fail accepted=0 reason=%s bytes=%d code=INTERNAL msg=%s"),
			*Reason, Bytes, *ParseError);
		return;
	}

	if (!Result.bAccepted)
	{
		// 서버 60초 쓰로틀 ― 실패가 아니다. 보낼 것 있음을 유지하고 다음 커밋에서 다시 판정한다
		bCityUploadPending = true;
		UE_LOG(LogTemp, Log, TEXT("[RankingManager] city.snapshot ok accepted=0 reason=throttled bytes=%d"), Bytes);
		return;
	}

	LastAcceptedCitySignature = Signature;
	bCityUploadPending = false;
	UE_LOG(LogTemp, Log, TEXT("[RankingManager] city.snapshot ok accepted=1 reason=%s bytes=%d buildings=%d"),
		*Reason, Bytes, Result.BuildingCount);
}

void URankingManagerSubsystem::FetchCitySnapshot(const FString& TargetPid)
{
	if (UCGDevSettings::IsOfflineMode())
	{
		FailCityFetch(TargetPid, TEXT("오프라인 모드에서는 도시 정보를 조회할 수 없어요"));
		return;
	}

	const FString Path = FRankingReadRules::BuildCityPath(TargetPid);
	if (Path.IsEmpty())
	{
		UE_LOG(LogTemp, Error, TEXT("[RankingManager] city.get fail pid=%s buildings=0 code=BAD_REQUEST"), *TargetPid.Left(8));
		FailCityFetch(TargetPid, TEXT("도시 정보를 불러오지 못했어요"));
		return;
	}
	if (!IsServerReady())
	{
		UE_LOG(LogTemp, Warning, TEXT("[RankingManager] city.get fail pid=%s buildings=0 code=AUTH_REQUIRED"), *TargetPid.Left(8));
		FailCityFetch(TargetPid, TEXT("서버에 연결되지 않아 도시 정보를 불러올 수 없어요"));
		return;
	}

	FCloudRequest Request;
	Request.Verb = TEXT("GET");
	Request.Path = Path;
	Request.ContentType.Reset();
	Request.Tag = RankingManagerTag;
	Request.Action = TEXT("city.get");

	TWeakObjectPtr<URankingManagerSubsystem> WeakSelf(this);
	SendServerRequest(Request, [WeakSelf, TargetPid](const FCloudResponse& Response)
	{
		if (URankingManagerSubsystem* Self = WeakSelf.Get())
		{
			Self->HandleCitySnapshotResponse(TargetPid, Response);
		}
	});
}

void URankingManagerSubsystem::HandleCitySnapshotResponse(const FString& TargetPid, const FCloudResponse& Response)
{
	const FString PidShort = TargetPid.Left(8);
	if (!Response.bOk)
	{
		UE_LOG(LogTemp, Warning, TEXT("[RankingManager] city.get fail pid=%s buildings=0 code=%s"), *PidShort, *Response.Code);
		if (Response.HttpStatus == 404)
		{
			// 올린 적 없음·차단 계정 ― 방문만 바로 알리고, 시상대 미리보기는 패널 타임아웃 안내를 그대로 쓴다
			if (!PendingVisitPid.IsEmpty() && PendingVisitPid == TargetPid)
			{
				FailCityFetch(TargetPid, TEXT("방문할 도시 정보가 아직 없어요"));
			}
			return;
		}
		FailCityFetch(TargetPid, TEXT("도시 정보를 불러오지 못했어요"));
		return;
	}

	FString ResultPid;
	int64 UpdatedAt = 0;
	FCitySnapshot Snapshot;
	FString ParseError;
	if (!FRankingReadRules::ParseCitySnapshotResult(Response.Result, ResultPid, UpdatedAt, Snapshot, ParseError))
	{
		UE_LOG(LogTemp, Error, TEXT("[RankingManager] city.get fail pid=%s buildings=0 code=INTERNAL msg=%s"), *PidShort, *ParseError);
		FailCityFetch(TargetPid, TEXT("도시 정보를 불러오지 못했어요"));
		return;
	}
	if (!ResultPid.IsEmpty() && ResultPid != TargetPid)
	{
		UE_LOG(LogTemp, Warning, TEXT("[RankingManager] city.get 응답 pid=%s 가 요청 pid=%s 와 다르다 ― 요청 pid 로 반영한다"),
			*ResultPid.Left(8), *PidShort);
	}

	UE_LOG(LogTemp, Log, TEXT("[RankingManager] city.get ok pid=%s buildings=%d code=OK"), *PidShort, Snapshot.Buildings.Num());
	ApplyCitySnapshot(TargetPid, Snapshot);
}

void URankingManagerSubsystem::ApplyCitySnapshot(const FString& TargetPid, const FCitySnapshot& Snapshot)
{
	// 방문 요청했던 상대의 스냅샷일 때만 맵 전환
	if (!PendingVisitPid.IsEmpty() && TargetPid == PendingVisitPid)
	{
		const FString VisitPlayerId = PendingVisitPid;
		const FString VisitDisplayName = PendingVisitDisplayName;
		CancelPendingVisit();
		UCGGameInstance* GI = Cast<UCGGameInstance>(GetGameInstance());
		// 스냅샷을 기다리는 사이에 시작된 경제 요청도 진입 때와 같은 이유로 방문을 막는다
		if (ShouldDeferVisitForEconomy(GI ? GI->GetSubsystem<UCloudEconomySubsystem>() : nullptr))
		{
			RankingManagerNotifyVisitFailure(GI, RankingManagerVisitEconomyBusyMessage);
		}
		else if (GI && !GI->IsLevelTransitionActive())
		{
			// 전환 요청 뒤의 방문 상태는 GI가 소스 저장 이후 목적지에 적용한다.
			// 전환이 막히면(채용 연출 중·개발 재시도 응답 대기) 방문 상태를 켜지 않는다 ― 켜면 내 월드에서 저장이 멈추고 운영 틱이 선다
			if (GI->TryTransitionToLevel(TEXT("/Game/CompanyGrowth/Level/MainMap_City")))
			{
				GI->SetVisitMode(true);
				GI->SetVisitData(Snapshot, VisitPlayerId, VisitDisplayName);
			}
			else
			{
				RankingManagerNotifyVisitFailure(GI, TEXT("도시 방문을 시작할 수 없어요"));
			}
		}
		OnVisitPendingEnded.Broadcast();
	}

	OnCitySnapshotLoaded.Broadcast(TargetPid, Snapshot);
}

void URankingManagerSubsystem::FailCityFetch(const FString& TargetPid, const FString& Message)
{
	// 방문 실패는 목록·미리보기 오류가 아니다 ― 패널이 진행 중인 조회까지 실패로 그리지 않게 오류 방송과 나눈다
	if (!PendingVisitPid.IsEmpty() && PendingVisitPid == TargetPid)
	{
		CancelPendingVisit();
		RankingManagerNotifyVisitFailure(GetGameInstance(), Message);
		OnVisitPendingEnded.Broadcast();
		return;
	}
	OnRankingError.Broadcast(Message);
}

FCitySnapshot URankingManagerSubsystem::BuildCitySnapshot() const
{
	FCitySnapshot Snapshot;

	USaveLoadManager* SaveMgr = GetGameInstance()->GetSubsystem<USaveLoadManager>();
	if (!SaveMgr)
	{
		return Snapshot;
	}

	USaveGame_GameData* SaveData = SaveMgr->GetCurrentSaveData();
	if (!SaveData)
	{
		return Snapshot;
	}

	return BuildCitySnapshotFromSave(SaveData->GameData);
}

FCitySnapshot URankingManagerSubsystem::BuildCitySnapshotFromSave(const FGameSaveData& GD)
{
	FCitySnapshot Snapshot;
	Snapshot.HQLevel = GD.HQLevel;
	Snapshot.CompanyTitle = GD.CompanyTitle;
	Snapshot.TotalRevenueEarned = GD.TotalRevenueEarned;

	// 직원 수 합산
	int32 TotalEmp = 0;
	for (const auto& Pair : GD.OfficeDataMap)
	{
		TotalEmp += Pair.Value.EmployeeList.Num();
	}
	Snapshot.TotalEmployees = TotalEmp;

	// 빌딩 데이터 추출
	for (const FBuildingEntitySaveData& BuildingEntity : GD.Buildings)
	{
		FCitySnapshotBuilding SnapBuilding;
		SnapBuilding.InteractableName = BuildingEntity.InteractableName;
		SnapBuilding.Location = BuildingEntity.Location;
		SnapBuilding.Rotation = BuildingEntity.Rotation;
		SnapBuilding.Scale = BuildingEntity.Scale;
		SnapBuilding.Body_Module_Copies = BuildingEntity.BuildingData.Body_Module_Copies;
		SnapBuilding.AppliedSkinID = BuildingEntity.BuildingData.AppliedSkinID;
		SnapBuilding.CompanyType = BuildingEntity.BuildingData.CompanyType;
		if (const FOfficeSaveData* OfficeData = GD.OfficeDataMap.Find(BuildingEntity.BuildingIndex))
		{
			SnapBuilding.LifetimeRevenueEarned = OfficeData->LifetimeRevenueEarned;
		}
		Snapshot.Buildings.Add(MoveTemp(SnapBuilding));
	}

	for (const TPair<int32, FCityAcqSave>& Acq : GD.CityAcq)
	{
		if (static_cast<EAcqState>(Acq.Value.State) == EAcqState::Cleared)
		{
			Snapshot.ClearedCompanyKeys.Add(Acq.Key);
		}
	}

	return Snapshot;
}

// ===== 방문 모드 =====

void URankingManagerSubsystem::EnterVisitMode(const FString& TargetPid, const FString& TargetDisplayName)
{
	CancelPendingVisit();
	if (UCGDevSettings::IsOfflineMode())
	{
		RankingManagerNotifyVisitFailure(GetGameInstance(), TEXT("오프라인 모드에서는 도시를 방문할 수 없어요"));
		return;
	}
	if (ShouldDeferVisitForEconomy(GetGameInstance()->GetSubsystem<UCloudEconomySubsystem>()))
	{
		UE_LOG(LogTemp, Log, TEXT("[RankingManager] City visit deferred: economy request in flight (ID: %s)"), *TargetPid);
		RankingManagerNotifyVisitFailure(GetGameInstance(), RankingManagerVisitEconomyBusyMessage);
		return;
	}
	if (TargetPid.IsEmpty() || !IsServerReady() || !GetWorld())
	{
		UE_LOG(LogTemp, Warning, TEXT("[RankingManager] Cannot start city visit (ID: %s)"), *TargetPid);
		RankingManagerNotifyVisitFailure(GetGameInstance(), TEXT("도시 방문을 시작할 수 없어요"));
		return;
	}
	PendingVisitPid = TargetPid;
	PendingVisitDisplayName = TargetDisplayName;
	GetWorld()->GetTimerManager().SetTimer(VisitTimeout, this, &URankingManagerSubsystem::HandleVisitTimeout, 15.f, false);

	// 스냅샷 다운로드 요청 → ApplyCitySnapshot 에서 맵 전환 처리
	FetchCitySnapshot(TargetPid);

	UE_LOG(LogTemp, Log, TEXT("[RankingManager] 방문 모드 진입 요청 (ID: %s, Name: %s)"),
		*TargetPid, *TargetDisplayName);
}

bool URankingManagerSubsystem::ShouldDeferVisitForEconomy(const UCloudEconomySubsystem* Cloud)
{
	return Cloud && Cloud->HasEconomyRequestInFlight();
}

void URankingManagerSubsystem::CancelPendingVisit()
{
	// Deinitialize 에서도 불린다 ― 월드를 거치지 않고 살아 있는 GameInstance 타이머로만 해제한다
	if (FTimerManager* Timers = CGTimer::GetLive(GetGameInstance()))
	{
		Timers->ClearTimer(VisitTimeout);
	}
	PendingVisitPid.Empty();
	PendingVisitDisplayName.Empty();
}

void URankingManagerSubsystem::HandleVisitTimeout()
{
	if (PendingVisitPid.IsEmpty()) return;
	UE_LOG(LogTemp, Warning, TEXT("[RankingManager] City visit timed out (ID: %s)"), *PendingVisitPid);
	CancelPendingVisit();
	RankingManagerNotifyVisitFailure(GetGameInstance(), TEXT("도시를 불러오지 못했어요. 다시 방문해 주세요"));
	OnVisitPendingEnded.Broadcast();
}

void URankingManagerSubsystem::ExitVisitMode()
{
	UCGGameInstance* GI = Cast<UCGGameInstance>(GetGameInstance());
	if (!GI || GI->IsLevelTransitionActive())
	{
		return;
	}

	// GI가 목적지 상태를 예약해 소스 방문 도시의 저장 차단을 월드가 교체될 때까지 유지한다.
	// 전환이 막혔으면 방문 상태를 그대로 둔다 ― 남의 도시 월드에서 방문을 끄면 저장이 그 도시를 내 세이브에 쓴다
	if (!GI->TryTransitionToLevel(TEXT("/Game/CompanyGrowth/Level/MainMap_City")))
	{
		return;
	}
	GI->SetVisitMode(false);
	GI->ClearVisitData();

	UE_LOG(LogTemp, Log, TEXT("[RankingManager] 방문 모드 퇴출 → 정상 MainMap 복귀"));
}

// ===== 보고 프로필 =====

bool URankingManagerSubsystem::BuildRankingProfileFields(FRankingProfileFields& OutFields) const
{
	USaveLoadManager* SaveMgr = GetGameInstance()->GetSubsystem<USaveLoadManager>();
	USaveGame_GameData* SaveData = SaveMgr ? SaveMgr->GetCurrentSaveData() : nullptr;
	if (!SaveData)
	{
		return false;
	}

	const FGameSaveData& GD = SaveData->GameData;

	// 직원 수 합산
	int32 EmpCount = 0;
	for (const auto& Pair : GD.OfficeDataMap)
	{
		EmpCount += Pair.Value.EmployeeList.Num();
	}

	OutFields.HQLevel = GD.HQLevel;
	OutFields.CompanyTitle = static_cast<int32>(GD.CompanyTitle);
	OutFields.BuildingCount = GD.Buildings.Num();
	OutFields.MaxTier = SaveMgr->GetMaxBuildingTier();
	OutFields.EmployeeCount = EmpCount;
	OutFields.ProfileImageID = GD.ProfileImageID;
	OutFields.TotalRevenue = GD.TotalRevenueEarned;
	return true;
}
