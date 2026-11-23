#pragma once

#include "CoreMinimal.h"
#include "Subsystems/GameInstanceSubsystem.h"
#include "Containers/Ticker.h"
#include "Data/PlayerSessionRules.h"
#include "PlayerSessionSubsystem.generated.h"

class USaveLoadManager;
struct FCloudOpResult;
struct FCloudResponse;

/**
 * 세션 · 오프라인 초 (2단계 설계 §5.3)
 * - 열기(start/resume) = `POST /session/heartbeat` 영수증 거래. 서버가 LastSync 를 소유하고 오프라인 초(12시간 캡)를 계산한다
 * - 열기 저널을 세이브에 남겨, 응답 적용 전에 앱이 죽어도 다음 실행이 같은 opId 로 리플레이를 받는다
 * - 미동기 온라인 초(서버 기준점 이후 이 기기에서 실제로 게임이 돈 시간)를 보내 오프라인 구간에서 빼게 한다
 * - 오프라인 초 공급 계약(`OnOfflineGainsRequested` · `GetOfflineGainsIntervalEndUtc`)의 소유자
 */
UCLASS()
class COMPANYGROWTHRENEWAL_API UPlayerSessionSubsystem : public UGameInstanceSubsystem
{
	GENERATED_BODY()

public:
	// 오프라인 최대 적립 시간(12시간) ― 서버 `src/lib/session.ts` 와 같은 값. 클라는 개발 로컬 모드 정산과 캡 도달 표시에만 쓴다
	static constexpr int64 OfflineCapSeconds = 12 * 60 * 60;

	// 오프라인 정산 요청 (OfflineSeconds). 사무실·채광소·공장 정산 리스너가 구독한다
	DECLARE_MULTICAST_DELEGATE_OneParam(FOnOfflineGainsRequested, float);
	FOnOfflineGainsRequested OnOfflineGainsRequested;

	virtual void Initialize(FSubsystemCollectionBase& Collection) override;
	virtual void Deinitialize() override;

	/**
	 * 열기 요청. Start 는 부팅·계정 전환 때 게이트(인증 + 최초 로드)가 스스로 보낸다.
	 * Resume = 포그라운드 복귀(≥60초) ― 성공할 때까지 tick 을 잠그고, 다른 열기가 진행 중이면 그 뒤에 이어 보낸다.
	 */
	void Open(ESessionOpenKind Kind);

	// 마지막으로 적용한 열기 응답의 구간 끝(= 서버 intervalEnd). 제조 개발 정산이 오프라인 구간 끝으로 쓴다
	FDateTime GetOfflineGainsIntervalEndUtc() const { return OfflineGainsIntervalEndUtc; }

	// 받을 오프라인 초가 아직 남았다 ― 이번 실행(이 계정)의 start 가 적용 전이거나(인증·최초 로드 전, 이전 실행 저널 리플레이 뒤 포함)
	// 포그라운드 복귀 resume·재전송 중인 열기가 있다. 개발 로컬 모드와 이번 실행에서 열기를 포기한 계정은 false
	bool IsOfflineGainsPending() const;

	// 개발 로컬 모드(기기 시각 정산) 전용 ― 서버 열기 없이 같은 리스너에 경과 초를 방송한다
	void BroadcastLocalOfflineSeconds(float OfflineSeconds);

	// ===== 세이브 연동 ― SaveLoadManager 가 매 스냅샷에 싣고, 최초 로드 때 되돌린다 =====

	const FPlayerSessionOpenJournal& GetPendingOpenJournal() const { return Journal; }
	double GetUnsyncedOnlineSeconds() const { return UnsyncedOnlineSeconds; }
	void RestorePersistedState(const FPlayerSessionOpenJournal& InJournal, double InUnsyncedOnlineSeconds);

	// 치트 SessionStatus 용 상태 한 줄 ― 열린 계정·포기 계정·진행 중 요청·열기 저널·미동기 온라인 초·마지막 오프라인 구간 끝
	FString DescribeStateForDebug() const;

private:
	friend class FPlayerSessionOrderingTest;
	friend class FPlayerSessionRetryAbandonTest;

	// ----- 열기 -----
	void TryBeginOpen();
	void SendOpen();
	void HandleOpenResponse(const FString& OpId, double StartSeconds, const FCloudResponse& Response);
	void ApplyOpenResult(const FCloudOpResult& OpResult, int32 ElapsedMs);
	void ScheduleOpenRetry();
	void HandleOpenRetryTimer();

	// ----- tick (생존 신호) -----
	void HandleTickTimer();
	void HandleTickResponse(const FString& SentPid, double SentUnsynced, const FCloudResponse& Response);

	// ----- 미동기 온라인 초 -----
	bool HandleCoreTick(float DeltaTime);
	void HandleAppWillEnterBackground();
	void HandleAppHasEnteredForeground();

	void HandleAuthReady(bool bReady);
	USaveLoadManager* GetSaveManager() const;
	FString GetCurrentPid() const;
	bool IsOpenGateReady() const;
	bool SaveNow();
	void NotifyAuthRejected(const FCloudResponse& Response);

	// 보내는 중이거나 재시도 대기 중인 열기. 비어 있으면 열기 없음
	FPlayerSessionOpenJournal Journal;

	// 저널이 이전 실행에서 넘어왔다 ― 적용 뒤 이번 실행의 새 start 를 이어 보낸다
	bool bJournalCarriedOver = false;

	bool bOpenRequestInFlight = false;
	int32 OpenRetryAttempt = 0;
	FTimerHandle OpenRetryTimer;

	// 이번 실행에서 열기가 성공한 계정 ― 계정이 바뀌면 다시 start
	FString OpenedPid;

	// 포그라운드 복귀가 resume 을 요청했다(진행 중 열기가 끝나면 이어 보낸다)
	bool bResumeRequested = false;

	// resume 성공 전 ― 늦은 tick 이 백그라운드 구간을 지우는 경합을 막는다
	bool bAwaitingResume = false;

	// 확정 실패·차단으로 이번 실행에서 열기·tick 을 포기한 계정
	FString AbandonedPid;

	double UnsyncedOnlineSeconds = 0.0;
	double LastCoreTickSeconds = 0.0;
	bool bInBackground = false;
	bool bInitialLoadObserved = false;
	FTSTicker::FDelegateHandle CoreTickHandle;
	FDelegateHandle BackgroundHandle;
	FDelegateHandle ForegroundHandle;

	bool bTickInFlight = false;
	FTimerHandle TickTimer;

	FDateTime OfflineGainsIntervalEndUtc;
};
