#pragma once

#include "CoreMinimal.h"
#include "Subsystems/GameInstanceSubsystem.h"
#include "Data/RankingData.h"
#include "RankingManagerSubsystem.generated.h"

class USaveLoadManager;
class UCloudEconomySubsystem;
struct FGameSaveData;
struct FCloudOpResult;
struct FCloudRequest;
struct FCloudResponse;
struct FRankingProfileFields;
struct FRankingReportTransaction;
struct FRankingTopResult;

/**
 * 랭킹 & 도시 방문 매니저
 * - 시총/주간매출 점수는 서버 보고(`POST /ranking/report`)로만 올린다
 * - 상위 100·내 순위·도시 스냅샷 읽기/쓰기는 Firebase 서버(`/ranking/top`·`/ranking/around`·`/city/snapshot`·`/city/{pid}`, 2단계 설계 §3·§4)
 * - 방문 모드 진입/퇴출
 */
UCLASS()
class COMPANYGROWTHRENEWAL_API URankingManagerSubsystem : public UGameInstanceSubsystem
{
	GENERATED_BODY()

public:
	// 리더보드 조회 완료 (TabIndex, Entries). 탭은 응답의 board 로 정한다 ― 마지막 요청 탭이 아니다
	DECLARE_MULTICAST_DELEGATE_TwoParams(FOnLeaderboardLoaded, int32, const TArray<FRankingEntry>&);
	FOnLeaderboardLoaded OnLeaderboardLoaded;

	// 내 순위 조회 완료 (TabIndex, bRanked, Rank, Score). bRanked=false = 점수 0·이번 주 기록 없음·차단
	DECLARE_MULTICAST_DELEGATE_FourParams(FOnOwnRankLoaded, int32, bool, int32, int64);
	FOnOwnRankLoaded OnOwnRankLoaded;

	// 도시 스냅샷 조회 완료 (Pid, Snapshot)
	DECLARE_MULTICAST_DELEGATE_TwoParams(FOnCitySnapshotLoaded, const FString&, const FCitySnapshot&);
	FOnCitySnapshotLoaded OnCitySnapshotLoaded;

	// 목록·시상대 미리보기 조회 에러 (ErrorMessage). 방문 실패는 싣지 않는다 ― 방문은 토스트로 알리고 OnVisitPendingEnded 로 끝을 알린다
	DECLARE_MULTICAST_DELEGATE_OneParam(FOnRankingError, const FString&);
	FOnRankingError OnRankingError;

	// 기다리던 방문이 끝났다(맵 전환 시작·실패·시간 초과). 패널이 직접 취소한 경우(CancelPendingVisit)는 방송하지 않는다
	DECLARE_MULTICAST_DELEGATE(FOnVisitPendingEnded);
	FOnVisitPendingEnded OnVisitPendingEnded;

	virtual void Initialize(FSubsystemCollectionBase& Collection) override;
	virtual void Deinitialize() override;

	// ===== 점수 보고 (서버 `/ranking/report`) =====

	/**
	 * 시총 현재값 + 주간매출 누산분 + compact 프로필을 한 요청으로 보고한다.
	 * bForce=false: 600초 주기 타이머·로그인 직후 ― 바뀐 게 없으면 건너뛴다.
	 * bForce=true : 랭킹 패널 진입·포그라운드 복귀·프로필 변경 ― 변화 여부와 무관하게 보낸다.
	 * 둘 다 서버 60초 가드보다 촘촘히 보내지 않는다. 확정 안 된 앞 보고가 있으면 새로 만들지 않고 그것을 같은 바디로 다시 보낸다.
	 * 온라인(오프라인 모드 아님) + Firebase 인증 + 최초 로드 완료일 때만 보낸다 ― 경제 모드와 무관하다.
	 */
	void ReportToServer(bool bForce);

	/**
	 * 사업 매출 증분을 주간매출 미보고 누산분(세이브 `UnreportedWeeklyRevenue`)에 더한다. 보내지 않는다 ― 보고 때 한 번에 실린다.
	 * 누산분은 Money·누적 매출과 같은 세이브 캐시에 있어 같은 스냅샷으로 저장·복원된다.
	 * 오프라인 모드·최초 로드 전·dev 프리셋 시드 중에는 더하지 않는다. Target 판은 커밋할 후보 스냅샷에 같은 규칙으로 더한다
	 */
	void AccumulateWeeklyRevenue(int64 Delta);
	void AccumulateWeeklyRevenue(FGameSaveData& Target, int64 Delta) const;

	// 랭킹 패널 진입용 ― 강제 보고(프로필 미러는 보고가 싣는다)
	UFUNCTION(BlueprintCallable, Category = "Ranking")
	void ForceUploadRevenueScore();

	// ===== 리더보드 조회 =====

	// 상위 100 스냅샷 조회 (TabIndex: 0=시총, 1=주간매출) → OnLeaderboardLoaded
	UFUNCTION(BlueprintCallable, Category = "Ranking")
	void FetchLeaderboard(int32 TabIndex);

	// 내 실시간 순위 조회 (radius 0) → OnOwnRankLoaded. 내가 상위 100 보드에 없을 때만 부른다
	UFUNCTION(BlueprintCallable, Category = "Ranking")
	void FetchOwnRank(int32 TabIndex);

	// 마지막 요청 탭의 캐시된 리더보드
	UFUNCTION(BlueprintPure, Category = "Ranking")
	const TArray<FRankingEntry>& GetCachedLeaderboard() const { return CachedLeaderboards[LastRequestedTabIndex]; }

	// 그 탭 보드를 서버가 만든 시각(unix초). 0 = 아직 받은 적 없음·서버가 아직 만들지 않음 ― 「n분 전 기준」 표기를 숨긴다
	UFUNCTION(BlueprintPure, Category = "Ranking")
	int64 GetLeaderboardBuiltAt(int32 TabIndex) const;

	// ===== 도시 스냅샷 =====

	// 스냅샷 커밋마다 호출된다. 외형 서명·간격 정책(설계 §4.4)으로 보낼지 정해 `POST /city/snapshot`
	UFUNCTION(BlueprintCallable, Category = "Ranking")
	void UploadCitySnapshot();

	// 대상 플레이어의 도시 스냅샷 다운로드 (`GET /city/{pid}`)
	UFUNCTION(BlueprintCallable, Category = "Ranking")
	void FetchCitySnapshot(const FString& TargetPid);

	// ===== 방문 모드 =====

	// 방문 모드 진입 (스냅샷 다운로드 → 맵 전환)
	UFUNCTION(BlueprintCallable, Category = "Ranking")
	void EnterVisitMode(const FString& TargetPid, const FString& TargetDisplayName);

	// 아직 완료되지 않은 방문 의도만 취소한다. 미리보기 다운로드와 현재 방문 모드는 유지한다.
	void CancelPendingVisit();

	// 방문할 도시 스냅샷을 기다리는 중인가(최대 15초)
	bool IsVisitPending() const { return !PendingVisitPid.IsEmpty(); }

	// 방문을 미뤄야 하는가 ― 방문 동안은 세이브를 쓰지 않고 귀환 때 디스크를 다시 읽으므로,
	// 응답을 기다리는 경제 요청이 있으면 그 효과(재화를 치르고 받은 것)가 귀환 로드로 사라진다
	static bool ShouldDeferVisitForEconomy(const UCloudEconomySubsystem* Cloud);

	// 방문 모드 퇴출 (정상 MainMap 복귀)
	UFUNCTION(BlueprintCallable, Category = "Ranking")
	void ExitVisitMode();

private:
	friend class FRankingResponseRoutingTest;
	friend class FBuildingLifetimeRevenuePersistenceTest;
	friend class FCitySnapshotClearedCompaniesTest;

	// 캐시된 리더보드 데이터 (탭별)
	TArray<FRankingEntry> CachedLeaderboards[2];
	int64 CachedBuiltAt[2] = {0, 0};

	// 같은 탭 요청이 나가 있으면 새로 보내지 않는다 ― 그 응답이 곧 방송된다
	bool bTopInFlight[2] = {false, false};
	bool bOwnRankInFlight[2] = {false, false};

	// 도시 스냅샷 업로드 정책 상태(이번 세션·이 계정)
	FString CityUploadPid;
	bool bCityFirstUploadDone = false;
	bool bCityUploadInFlight = false;
	// 외형이 바뀌었는데 아직 수락되지 않았다 ― 다음 커밋에서 다시 판정
	bool bCityUploadPending = false;
	FString LastAcceptedCitySignature;
	double LastCityUploadTime = -1.0e9;

	// 서버 보고 주기/가드 ― 서버는 60초 안 재보고를 accepted=false 로 버린다.
	// 주간매출은 Money 가 오를 때마다 보내지 않고(오피스 31인 방치면 초당 31건) 세이브의 누산분에 모아 보고 때 한 번에 싣는다
	static constexpr float ReportIntervalSeconds = 600.0f;
	static constexpr double ServerReportThrottleSeconds = 60.0;
	double LastReportSendTime = -1.0e9;
	bool bReportInFlight = false;
	int32 ReportRetryAttempt = 0;
	FTimerHandle ReportTimer;
	FTimerHandle ReportRetryTimer;
	FDelegateHandle ForegroundHandle;

	// 마지막으로 수락된 보고 ― 주기 보고에서 "바뀐 게 없음" 판정
	bool bHasReportedSnapshot = false;
	int64 LastReportedMarketCap = 0;
	FString LastReportedProfile;

	void HandleReportTimer();
	void HandleAuthReady(bool bReady);
	void HandleGameDataLoaded();
	void HandleAppForeground();
	void DispatchRankingReport(const FRankingReportTransaction& Journal);
	void FinishRankingReport(const FString& OpId, const FCloudOpResult& Result);
	void ScheduleReportRetry();
	bool BuildRankingProfileFields(FRankingProfileFields& OutFields) const;

	// 인자 없는 캐시 조회 API의 대상 탭. 응답 라우팅에는 사용하지 않는다.
	int32 LastRequestedTabIndex = 0;

	// ===== 서버 읽기·쓰기 =====

	// Firebase 인증이 붙어 서버를 부를 수 있는가
	bool IsServerReady() const;

	// Bearer 를 붙여 보낸다. 401 이면 토큰을 복구한 뒤 같은 요청을 1회만 다시 보낸다
	void SendServerRequest(FCloudRequest Request, TFunction<void(const FCloudResponse&)> OnDone, bool bAllowAuthRetry = true);

	void HandleTopResponse(int32 RequestedTab, const FCloudResponse& Response, double StartSeconds);
	void ApplyTopResult(const FRankingTopResult& Top);
	void HandleAroundResponse(int32 RequestedTab, const FCloudResponse& Response, double StartSeconds);
	void HandleCityUploadResponse(const FString& Signature, const FString& Reason, int32 Bytes, const FCloudResponse& Response);
	void HandleCitySnapshotResponse(const FString& TargetPid, const FCloudResponse& Response);
	void ApplyCitySnapshot(const FString& TargetPid, const FCitySnapshot& Snapshot);

	// 이 pid 를 기다리던 방문이 있으면 접고 오류를 알린다
	void FailCityFetch(const FString& TargetPid, const FString& Message);

	// 스냅샷 빌드 헬퍼
	FCitySnapshot BuildCitySnapshot() const;
	static FCitySnapshot BuildCitySnapshotFromSave(const FGameSaveData& GD);

	// 도시 스냅샷 다운로드 대기 (방문용)
	FString PendingVisitPid;
	FString PendingVisitDisplayName;
	FTimerHandle VisitTimeout;
	void HandleVisitTimeout();
};
