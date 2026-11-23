#pragma once

#include "CoreMinimal.h"
#include "Subsystems/GameInstanceSubsystem.h"
#include "Data/GameClockRules.h"
#include "GameClockSubsystem.generated.h"

/**
 * 공용 게임 시계 — 서버 시각 샘플(Firebase 응답 봉투 `serverTime` 관측 훅 `FCloudHttp::OnServerTimeObserved`)의 유일한 소비자.
 * 샘플은 단조 규칙(`FGameClockRules::ShouldAdoptSample`)으로 채택하고, KST 하루/주 키를 소유해 바뀔 때만 방송한다.
 * 상점 리셋·출석·일일/주간 퀘스트·이벤트 활성 판정이 전부 이 시계를 본다 (로컬 기기 시간은 UI 폴백 외 사용 금지).
 */
UCLASS()
class COMPANYGROWTHRENEWAL_API UGameClockSubsystem : public UGameInstanceSubsystem
{
	GENERATED_BODY()

public:
	DECLARE_MULTICAST_DELEGATE_OneParam(FOnDayKeyChanged, const FString& /*NewDayKey*/);
	DECLARE_MULTICAST_DELEGATE_OneParam(FOnWeekKeyChanged, const FString& /*NewWeekKey*/);
	DECLARE_MULTICAST_DELEGATE_OneParam(FOnServerTimeValidityChanged, bool /*bValid*/);
	// 경제 시각에 맞춰 생산·주문 기록을 옮길 양 (양수 = 늦춘다, 음수 = 당긴다). 규칙 = FGameClockRules::MakeEconomyRebase.
	// 시각이 검증되는 순간(첫 동기·포그라운드 복귀 뒤 첫 샘플·동기 뒤 세이브 복원)에는 이동이 0이어도 방송한다 ― 리스너가 공백 뒤 표시를 정리한다
	DECLARE_MULTICAST_DELEGATE_OneParam(FOnEconomyTimeRebased, const FEconomyTimeRebase& /*Rebase*/);

	FOnDayKeyChanged OnDayKeyChanged;
	FOnWeekKeyChanged OnWeekKeyChanged;
	FOnServerTimeValidityChanged OnServerTimeValidityChanged;
	FOnEconomyTimeRebased OnEconomyTimeRebased;

	virtual void Initialize(FSubsystemCollectionBase& Collection) override;
	virtual void Deinitialize() override;

	/**
	 * 채광·공장 생산, 주문 만료처럼 흐른 시간이 경제 결과를 바꾸는 판정의 기준 시각(UTC). 기기 시계를 바꿔서는 움직이지 않는다.
	 * - 개발 로컬 모드: 기기 UTC
	 * - 서버 모드, 서버 시각 동기 뒤: 서버 시각(단조 시계 외삽, 소수 초까지)
	 * - 서버 모드, 동기 전: 세이브의 마지막 경제 시각에서 실제 경과(단조 시계)만큼만 이어 간다
	 * 동기·세이브 복원으로 드러난 공백이 오프라인 상한을 넘거나 시각이 뒤로 가면 OnEconomyTimeRebased 로 기록 이동량을 알린다.
	 * 치트 오프셋(SetDebugOffsetSeconds)은 반영하지 않는다.
	 */
	FDateTime GetEconomyNowUtc() const;

	// 게임 인스턴스의 경제 시각. 시계 서브시스템이 없으면(종료 중) 기기 UTC
	static FDateTime GetEconomyNowUtcFor(const UGameInstance* GameInstance);

	/**
	 * 경제 시각이 아직 드러나지 않은 공백을 품고 있을 수 있다 ― 서버 모드에서 첫 동기 전, 포그라운드 복귀 뒤 첫 샘플 전.
	 * 이 동안 찍은 기록은 공백 뒤에 생긴 것이라 공백이 드러날 때 FEconomyTimeRebase::AfterGapShift 를 받는다. 개발 로컬 모드는 항상 false
	 */
	bool IsEconomyTimeUnverified() const;

	/**
	 * 위 미검증에 더해 그 공백의 오프라인 정산(세션 열기의 오프라인 초)도 아직 오지 않았다.
	 * 생산 라인은 이 동안 새로 출발하면 그 공백 몫(시계 건너뜀·오프라인 보정)을 받지 않는다
	 */
	bool IsOfflineGapUnsettled() const;

	// 게임 인스턴스 기준 조회. 시계 서브시스템이 없으면(종료 중) false
	static bool IsEconomyTimeUnverifiedFor(const UGameInstance* GameInstance);
	static bool IsOfflineGapUnsettledFor(const UGameInstance* GameInstance);

	// 이번 실행 첫 세이브 로드가 매니저 복원을 마친 뒤 부른다 ― 세이브의 마지막 경제 시각을 출발점으로 삼는다(비어 있으면 무시)
	void RestoreEconomyClock(const FDateTime& SavedEconomyUtc);

	// 서버 모드: 채택 1회 이상 && 마지막 샘플(채택 여부 무관) 24h 이내. 개발 로컬 모드: 기기 UTC 사용 가능.
	UFUNCTION(BlueprintPure, Category = "GameClock")
	bool IsServerTimeValid() const;

	// 유효하면 서버 시각 외삽, 아니면 로컬 UTC (호출부가 IsServerTimeValid 로 권위 여부를 따로 판단)
	UFUNCTION(BlueprintPure, Category = "GameClock")
	int64 GetServerNowUnix() const;

	UFUNCTION(BlueprintPure, Category = "GameClock")
	FString GetDayKey() const;

	UFUNCTION(BlueprintPure, Category = "GameClock")
	FString GetWeekKey() const;

	UFUNCTION(BlueprintPure, Category = "GameClock")
	int64 GetSecondsUntilDayRoll() const;

	UFUNCTION(BlueprintPure, Category = "GameClock")
	int64 GetSecondsUntilWeekRoll() const;

	int32 GetHourKst() const;

	// 치트 전용: 서버 시각에 더하는 오프셋(누적). Shipping 에서는 무시
	void SetDebugOffsetSeconds(int64 InOffset);
	int64 GetDebugOffsetSeconds() const { return DebugOffsetSeconds; }
	bool HasSyncedOnce() const { return bSynced; }

	// 마지막으로 채택한 샘플(외삽 기준점)
	int64 GetLastSyncUnix() const { return ServerUnixAtSync; }

	// 마지막으로 받은 샘플과 출처("cloud") ― 채택하지 않은 샘플도 포함
	int64 GetLastSampleUnix() const { return LastSampleUnix; }
	const FString& GetLastSampleSource() const { return LastSampleSource; }

private:
	friend class FGameClockMonotonicSampleTest;
	friend class FGameClockEconomyClockTest;

	void HandleCloudServerTime(int64 ServerUnix);
	void HandleAppHasEnteredForeground();

	// 모든 샘플이 지나는 단일 경로. 시각을 인자로 받아 자동화가 24h 경계를 재현한다
	void HandleTimeSample(int64 ServerUnix, const TCHAR* Source, double NowPlatformSeconds);

	bool IsSampleFreshAt(double NowPlatformSeconds) const;
	int64 ExtrapolateUnixAt(double NowPlatformSeconds) const;

	// 경제 시각 단일 경로. 시각을 인자로 받아 자동화가 동기 전후·복원 순서를 재현한다
	FDateTime EconomyNowAt(double NowPlatformSeconds) const;
	FDateTime ServerUtcAt(double NowPlatformSeconds) const;
	void RestoreEconomyClockAt(const FDateTime& SavedEconomyUtc, double NowPlatformSeconds);
	// bVerifying = 기록을 서버 시각에 맞춰 검증하는 순간 ― 이동이 0이어도 방송한다
	void RebaseEconomyTime(const FDateTime& Before, const FDateTime& After, bool bVerifying);

	void Poll();
	void BroadcastIfKeysChanged();

	bool bSynced = false;
	bool bLastValidity = false;
	int64 ServerUnixAtSync = 0;
	double PlatformSecondsAtSync = 0.0;
	int64 LastSampleUnix = 0;
	double PlatformSecondsAtLastSample = 0.0;
	FString LastSampleSource;
	int64 DebugOffsetSeconds = 0;
	FString LastDayKey;
	FString LastWeekKey;
	FTimerHandle PollHandle;

	// 동기 전 경제 시각 = 기준 시각 + 기준 이후 단조 경과. 세이브에 경제 시각이 없으면 처음 물을 때 기기 시각으로 한 번 잡는다
	mutable FDateTime EconomyBaseUtc;
	mutable double EconomyBasePlatformSeconds = 0.0;
	mutable bool bHasEconomyBase = false;
	bool bEconomyRestored = false;

	// 포그라운드 복귀 뒤 아직 샘플이 오지 않았다 ― 백그라운드 동안 단조 시계가 멈췄을 수 있어(기기 수면) 경제 시각을 미검증으로 본다
	bool bEconomyAwaitingSample = false;
	FDelegateHandle ForegroundHandle;

	static constexpr float PollIntervalSeconds = 15.0f;
	static constexpr int64 SyncStaleSeconds = 24 * 3600;
};
