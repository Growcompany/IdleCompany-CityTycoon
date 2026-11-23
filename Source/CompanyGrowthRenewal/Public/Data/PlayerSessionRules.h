#pragma once

#include "CoreMinimal.h"
#include "Data/CloudEconomyData.h"
#include "PlayerSessionRules.generated.h"

class FJsonObject;
struct FCloudResponse;

/**
 * 세션 · 오프라인 초(2단계 설계 §5.2·§5.3)의 순수 규칙.
 * 서버 계약 = `firebase-chat-server/src/routes/session.ts` · `src/lib/session.ts`. 월드·매니저 없이 자동화가 돌린다.
 */

/** 열기 종류. 서버 동작은 같고 로그·분석용 구분이다 */
UENUM()
enum class ESessionOpenKind : uint8
{
	Start,
	Resume
};

/**
 * 응답 적용 전에 앱이 죽어도 다음 실행이 같은 opId 로 영수증 리플레이를 받게 남기는 열기 저널.
 * `FGameSaveData.PendingSessionOpen` 으로 저장된다.
 */
USTRUCT()
struct FPlayerSessionOpenJournal
{
	GENERATED_BODY()

	UPROPERTY(SaveGame)
	FString OpId;

	// 열기를 보낸 계정 ― 다른 계정으로 로그인한 실행은 이 저널을 리플레이하지 않는다
	UPROPERTY(SaveGame)
	FString Pid;

	UPROPERTY(SaveGame)
	ESessionOpenKind Kind = ESessionOpenKind::Start;

	bool IsPending() const { return !OpId.IsEmpty(); }
};

/** `POST /session/heartbeat` 응답 `result` */
struct FSessionHeartbeatResult
{
	// "start" | "resume" | "tick"
	FString Kind;

	bool bAccepted = false;
	double OfflineSeconds = 0.0;

	// 서버가 실제로 뺀 미동기 초 ― 재시도 중 어느 시도가 처리됐든 클라는 이 값만큼 뺀다
	double UnsyncedUsed = 0.0;

	int64 IntervalStart = 0;
	int64 IntervalEnd = 0;
	int64 CapSeconds = 0;
};

/** tick 상태 기계(§5.3)의 입력 */
struct FSessionTickGate
{
	// 지금 인증된 계정(빈 값 = 인증 전)
	FString CurrentPid;

	// 열기가 마지막으로 성공한 계정 ― 계정 전환 직후엔 CurrentPid 와 다르다
	FString OpenedPid;

	// 열기 전송 중이거나 재시도 대기 중
	bool bOpenInFlight = false;

	// 포그라운드 복귀 후 resume 성공 전 ― 늦은 tick 이 백그라운드 구간을 지우는 경합을 막는다
	bool bAwaitingResume = false;
};

/** 열기 응답 처리 결과 */
enum class ESessionOpenStep : uint8
{
	// 서버가 처리했다(리플레이 포함) ― 저널을 메모리에서 먼저 지운 뒤 방송
	Applied,
	// 처리 여부를 모른다 ― 저널 유지, 같은 opId 로 5/10/30/60초 백오프 재전송
	Retry,
	// 확정 실패 또는 계정 차단 ― 저널 제거 + Error 로그
	Abandon
};

struct COMPANYGROWTHRENEWAL_API FPlayerSessionRules
{
	/** 프레임 하나가 더할 수 있는 최대 초 ― 서스펜드·절전·디버거 정지 구간을 거의 세지 않게 */
	static constexpr double MaxUnsyncedStepSeconds = 5.0;

	/** 생존 신호 주기 */
	static constexpr float TickIntervalSeconds = 600.0f;

	static const TCHAR* LexOpenKind(ESessionOpenKind Kind);

	/** `{kind, opId, unsyncedOnlineSeconds}`. 음수·비유한수는 0 으로(서버는 400) */
	static FString BuildOpenBody(ESessionOpenKind Kind, const FString& OpId, double UnsyncedOnlineSeconds);

	/** `{kind:"tick"}` ― tick 은 미동기 초를 받지 않는다 */
	static FString BuildTickBody();

	/** `result` → 구조체. kind·accepted 는 필수, 나머지는 빠지면 0. 음수·비유한 초는 0 으로 */
	static bool ParseHeartbeatResult(const TSharedPtr<FJsonObject>& Result, FSessionHeartbeatResult& Out, FString& OutError);

	/** 미동기 온라인 초 누적 1프레임. min(delta, 5초), 음수·비유한 delta 는 무시 */
	static double AccumulateUnsynced(double Current, double FrameDeltaSeconds);

	/** 열기 응답 `unsyncedUsed` · 수락 tick 의 "보낸 순간 값"을 뺀다. 0 아래로 내려가지 않는다 */
	static double SubtractUnsynced(double Current, double Used);

	/** 열기 성공 전 · 복귀 후 resume 성공 전 · 열기 진행/재시도 중이면 tick 을 보내지 않는다 */
	static bool CanSendTick(const FSessionTickGate& Gate);

	/** 저널이 있고 지금 계정과 같을 때만 리플레이한다 ― 다른 계정의 opId 는 서버에서 다른 문서다 */
	static bool ShouldReplayJournal(const FPlayerSessionOpenJournal& Journal, const FString& CurrentPid);

	/** 1단계 `FCloudCommerceRules::Classify` 그대로 + 코드가 ACCOUNT_BANNED·FORBIDDEN 인 403 은 재시도하지 않는다 */
	static ESessionOpenStep ClassifyOpenOutcome(const FCloudOpResult& Result);

	/** 봉투 응답 → 분류 입력. `op.replayed` 를 읽는다 */
	static FCloudOpResult ToOpResult(const FCloudResponse& Response, const FString& OpId);
};
