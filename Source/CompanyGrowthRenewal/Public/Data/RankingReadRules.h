#pragma once

#include "CoreMinimal.h"
#include "Data/RankingData.h"

class FJsonObject;

/**
 * 랭킹 읽기 · 도시 방문(2단계 설계 §3·§4)의 순수 규칙.
 * 서버 계약 = `firebase-chat-server/src/routes/{ranking,city}.ts` · `src/lib/citySnapshot.ts`. 월드·매니저 없이 자동화가 돌린다.
 */

/** `GET /ranking/top` 응답 `result` */
struct FRankingTopResult
{
	int32 TabIndex = INDEX_NONE;
	FString Board;
	FString BoardKey;

	// 주간 보드만 싣는다
	FString WeekKey;

	// 보드를 만든 시각(unix초). 0 = 아직 만든 적 없음 ― 「n분 전 기준」 표기를 숨긴다
	int64 BuiltAt = 0;

	bool bFinal = false;
	TArray<FRankingEntry> Entries;
};

/** `GET /ranking/around` 응답 `result` */
struct FRankingAroundResult
{
	int32 TabIndex = INDEX_NONE;
	FString Board;
	FString BoardKey;

	// false = 서버 `me: null`(점수 0·이번 주 기록 없음·차단)
	bool bRanked = false;
	int32 Rank = 0;
	int64 Score = 0;

	// 화면은 쓰지 않는다(radius=0) ― 후속 이웃 목록용
	TArray<FRankingEntry> Above;
	TArray<FRankingEntry> Below;
};

/** `POST /city/snapshot` 응답 `result` */
struct FCitySnapshotUploadResult
{
	// false = 서버 60초 쓰로틀 ― 실패가 아니다. "보낼 것 있음"을 유지하고 다음 판정에서 다시
	bool bAccepted = false;
	int64 UpdatedAt = 0;
	int32 Bytes = 0;
	int32 BuildingCount = 0;
};

enum class ECitySnapshotUploadDecision : uint8
{
	// 지금 보낸다
	Upload,
	// 외형이 바뀌었지만 300초가 안 됐다 ― "보낼 것 있음"만 표시하고 다음 커밋에서 다시 판정
	Defer,
	// 보낼 이유가 없다
	Skip
};

enum class ECitySnapshotUploadReason : uint8
{
	None,
	// 외형 서명이 마지막 수락분과 다르다
	Changed,
	// 같은 서명이지만 30분이 지났다(누적 수익 필드 갱신)
	Refresh,
	// 세션 첫 커밋
	First
};

struct FCitySnapshotUploadVerdict
{
	ECitySnapshotUploadDecision Decision = ECitySnapshotUploadDecision::Skip;
	ECitySnapshotUploadReason Reason = ECitySnapshotUploadReason::None;
};

struct COMPANYGROWTHRENEWAL_API FRankingReadRules
{
	// ===== 보드 =====

	static constexpr int32 MarketCapTab = 0;
	static constexpr int32 WeeklyRevenueTab = 1;

	/** 탭 → 서버 board 값. 범위 밖이면 빈 문자열 */
	static FString BoardNameFromTab(int32 TabIndex);

	/** 서버 board 값 → 탭. 대소문자까지 계약과 같아야 한다(모르면 INDEX_NONE) */
	static int32 TabFromBoardName(const FString& BoardName);

	/** `/ranking/top?board=...`. 범위 밖 탭이면 빈 문자열 */
	static FString BuildTopPath(int32 TabIndex);

	/** `/ranking/around?board=...&radius=...`. radius 는 서버 범위 0..10 으로 자른다 */
	static FString BuildAroundPath(int32 TabIndex, int32 Radius = 0);

	/**
	 * `top` 결과 → 탭·행. score 는 int64 십진 문자열이며 형식이 깨지면 실패한다(0 으로 삼키지 않는다).
	 * 빠진 행 필드는 FRankingEntry 기본값, 빈 표시 이름은 "???", 모르는 필드는 무시한다.
	 */
	static bool ParseTopResult(const TSharedPtr<FJsonObject>& Result, FRankingTopResult& Out, FString& OutError);

	/** `around` 결과 → 내 순위. `me` 가 null·없음이면 bRanked=false */
	static bool ParseAroundResult(const TSharedPtr<FJsonObject>& Result, FRankingAroundResult& Out, FString& OutError);

	// ===== 도시 스냅샷 =====

	/** 건물 상한 ― 서버 `src/lib/citySnapshot.ts` 와 같은 값이어야 한다(한쪽만 고치지 말 것) */
	static constexpr int32 MaxCitySnapshotBuildings = 1000;

	/**
	 * 남의 스냅샷 건물을 그릴 때(방문 도시 스폰·랭킹 대표 건물 미리보기)의 층 수·스케일 상한.
	 * 서버 정규화(층 0..1000·스케일 ≤100)보다 좁다 ― 정상 플레이로 닿지 않는 크기가 렌더 비용과 카메라 범위를 키우지 않게 한다.
	 */
	static constexpr int32 MaxVisitBodyModuleCopies = 128;
	static constexpr double MinVisitBuildingScale = 0.01;
	static constexpr double MaxVisitBuildingScale = 10.0;

	/** 층 수를 [0, MaxVisitBodyModuleCopies] 로 자른다 */
	static int32 ClampVisitBodyModuleCopies(int32 Copies);

	/** 축마다 절댓값을 [MinVisitBuildingScale, MaxVisitBuildingScale] 로 자른다 */
	static FVector ClampVisitBuildingScale(const FVector& Scale);

	/** 외형이 바뀐 뒤 다음 업로드까지 최소 간격 */
	static constexpr double CityChangedUploadIntervalSeconds = 300.0;

	/** 외형이 같을 때 누적 수익 갱신 간격 */
	static constexpr double CityRefreshUploadIntervalSeconds = 1800.0;

	/** 서버 정규 키 ― `UStructToJsonObject(FCitySnapshot)` 실제 출력과 같아야 한다(자동화가 고정) */
	static const TArray<FString>& CitySnapshotCanonicalKeys();
	static const TArray<FString>& CitySnapshotBuildingCanonicalKeys();

	/** 누적 수익(`LifetimeRevenueEarned`·`TotalRevenueEarned`)을 뺀 외형 서명. 운영 중 매초 바뀌는 값이라 서명에서 뺀다 */
	static FString BuildCitySnapshotVisualSignature(const FCitySnapshot& Snapshot);

	/**
	 * 업로드 판정(§4.4). 방문·오프라인·인증 전 차단은 호출부가 먼저 거른다.
	 * bFirstUploadDone = 이번 세션에 이미 한 번 보냈다 / LastAcceptedSignature = 서버가 마지막으로 수락한 서명(이번 세션)
	 */
	static FCitySnapshotUploadVerdict DecideCitySnapshotUpload(
		bool bFirstUploadDone,
		const FString& Signature,
		const FString& LastAcceptedSignature,
		double SecondsSinceLastUpload);

	/** 로그 계약 `reason=` 값 */
	static const TCHAR* LexUploadReason(ECitySnapshotUploadReason Reason);

	/** `{"snapshot":{...}}` 압축 JSON. 건물이 상한을 넘으면 보내지 않는다(서버가 400 을 준다) */
	static bool BuildCitySnapshotUploadBody(const FCitySnapshot& Snapshot, FString& OutBody, FString& OutError);

	static bool ParseCitySnapshotUploadResult(const TSharedPtr<FJsonObject>& Result, FCitySnapshotUploadResult& Out, FString& OutError);

	/** 서버 pid 규칙 `^[A-Za-z0-9]{1,128}$` ― 어기면 요청 전에 막는다(서버 400) */
	static bool IsValidCityPid(const FString& Pid);

	/** `/city/<pid>`. pid 가 규칙을 어기면 빈 문자열 */
	static FString BuildCityPath(const FString& Pid);

	/**
	 * `GET /city/{pid}` 결과 → 스냅샷. 건물이 상한을 넘으면 거절한다(서버 우회 데이터가 방문자 게임을 멈추지 않게 ― 이중 방어).
	 * 키 대소문자는 UE 가져오기가 무시한다.
	 */
	static bool ParseCitySnapshotResult(const TSharedPtr<FJsonObject>& Result, FString& OutPid, int64& OutUpdatedAt,
		FCitySnapshot& OutSnapshot, FString& OutError);
};
