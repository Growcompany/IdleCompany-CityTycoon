// Fill out your copyright notice in the Description page of Project Settings.

#pragma once

#include "CoreMinimal.h"
#include "Subsystems/GameInstanceSubsystem.h"
#include "Data/CloudEconomyData.h"
#include "Data/FacilityInstantFinishTransaction.h"
#include "Data/RewardClaimTransaction.h"
#include "Data/OperationAccelerationTransaction.h"
#include "Data/OperationRerunTransaction.h"
#include "Data/CloudUnresolvedOp.h"
#include "Data/CloudCommerceRules.h"
#include "Engine/TimerHandle.h"
#include "CloudEconomySubsystem.generated.h"

class UResourceItemManager;
class UItemInventoryManager;
class UShopManagerSubsystem;
class UAttendanceSubsystem;
class URecruitmentManagerSubsystem;
class USaveLoadManager;
struct FCloudResponse;

/**
 * 경제가 잠긴 이유 3분류 (설계서 §7.2 · §7.7).
 * 세 상태는 **서로 다른 문구**를 받아야 한다 ― "동기화 중" 을 영구 차단에 띄우면 거짓말이고,
 * 아무것도 띄우지 않으면 플레이어가 재화 분실과 구분하지 못한다.
 */
UENUM(BlueprintType)
enum class ECloudBlockState : uint8
{
	// 잠기지 않았다(`bEconomyReady == true`)
	None,
	// 인증·상태조회가 진행 중 ― 기다리면 풀린다
	Syncing,
	// 실패했고 재시도로 풀린다(`MAINTENANCE`·백오프 잠금 포함)
	RetryPending,
	// 재시도로 풀리지 않는다(`FORBIDDEN` = prod 에서 비Shipping 빌드, `ACCOUNT_BANNED` = 운영 차단 계정)
	PermanentlyBlocked
};

/**
 * 채용 미고용분 환급 요청 1건의 저널 (`POST /recruit/refund`).
 * 저널은 세션 단위다 ― 같은 세션 안에서 확정될 때까지 같은 opId 로 재전송한다. 근거인 결제 영수증(FRecruitPullReceipt)은 세이브에 남아,
 * 확정 전에 앱이 꺼지면 다음 실행이 같은 결제로 새 요청을 만든다(서버는 결제당 1회만 환급).
 */
struct FCloudRecruitRefundRequest
{
	FString OpId;
	// 요청을 만든 계정 ― 계정이 바뀌면 보내지도, 응답을 적용하지도 않는다
	FString Pid;
	// 환급 근거인 결제 요청(`/item/consume` 또는 `/wallet/spend`)의 opId
	FString PaymentOpId;
	// 고용하지 못한 뽑기 수 = 환급 단위
	int32 Units = 0;
};

/** 미확정 지출·소모 기억(`FGameSaveData::UnresolvedEconomyOps`)이 응답 하나로 어떻게 바뀌었는가 ― 저장 시점이 갈린다 */
enum class ECloudUnresolvedOpChange : uint8
{
	// 바뀐 것 없음
	None,
	// 기억에 없던 opId 를 새로 남겼다 ― 응답을 잃은 직후 앱이 꺼져도 남도록 별도 슬롯에 바로 남긴다
	Remembered,
	// 그 opId 가 확정돼 기억을 지웠다 ― 별도 슬롯에서는 바로 지우고, 본 세이브는 호출부가 효과를 적용하며 남기는 저장에 같이 실린다
	Forgotten
};

/** 오래된 미확정 기억의 결제 상태 조회 응답 처리 */
enum class ECloudUnresolvedStatusStep : uint8
{
	// 다음 실행에서 다시 묻는다(응답 모름·경로가 없는 옛 서버)
	Keep,
	// 기억을 버린다(차감 없었음·운영자가 이미 돌려줌·조회 대상이 아닌 결제)
	Forget,
	// 차감됐다 ― 기억은 남기고(같은 행동이 리플레이로 효과를 받는다) 문의 코드를 한 번 안내한 뒤 다시 묻지 않는다
	MarkCharged
};

/** 서버 쓰기 응답 중 같은 실행 안의 재시도로는 풀리지 않는 거절 */
enum class ECloudWriteRejection : uint8
{
	None,
	// 403 FORBIDDEN ― 삭제 중·미등록 계정, prod 에 붙은 비Shipping 빌드
	Forbidden,
	// 403 ACCOUNT_BANNED ― 운영이 정지한 계정
	AccountBanned
};

/**
 * 상태 적용 대상 묶음.
 * 매니저 5개를 순차로 건드리므로 "하나라도 없으면 아무것도 적용하지 않는다"를 한곳에서 판정해야 한다(반쪽 상태 방지).
 * 밖으로 뺀 이유 = 자동화가 전용 GameInstance 에 만든 매니저를 주입해 검증한다.
 */
struct COMPANYGROWTHRENEWAL_API FCloudEconomyApplyTargets
{
	UResourceItemManager* Resources = nullptr;
	UItemInventoryManager* Items = nullptr;
	UShopManagerSubsystem* Shop = nullptr;
	UAttendanceSubsystem* Attendance = nullptr;
	URecruitmentManagerSubsystem* Recruitment = nullptr;

	/** 적용 성공 뒤 캐시 미러 저장 1회. null 이면 저장을 건너뛴다(테스트) */
	USaveLoadManager* Save = nullptr;
};

/**
 * 서버 경제 상태 클라 레일 (설계서 §6.3 · §7.2).
 * - `FetchState()` → `GET /player/state` → `ApplyServerEconomyState()` → `bEconomyReady`
 * - 지출/크레딧/소모 요청의 단일 관문. 호출부 재배선은 1-B-4 다.
 * - `bEconomyReady == false` 동안 세 `Request*` 는 **요청을 보내지 않고** 즉시 실패한다.
 */
UCLASS()
class COMPANYGROWTHRENEWAL_API UCloudEconomySubsystem : public UGameInstanceSubsystem
{
	GENERATED_BODY()

public:
	// 경제 잠금/해제. UI 가 구독해 버튼을 비활성화한다(§7.2)
	DECLARE_MULTICAST_DELEGATE_OneParam(FOnEconomyReady, bool);
	FOnEconomyReady OnEconomyReady;

	// 변경 요청 1건의 완료. 성공·실패 어느 쪽이든 정확히 1회 호출된다(빈 콜백 금지)
	DECLARE_DELEGATE_OneParam(FOnCloudOp, const FCloudOpResult&);

	virtual void Initialize(FSubsystemCollectionBase& Collection) override;
	virtual void Deinitialize() override;

	/** `GET /player/state`. 인증·세이브 로드가 모두 끝난 뒤에만 실제로 보낸다(§7.2 ③) */
	void FetchState();

	UFUNCTION(BlueprintPure, Category = "CloudEconomy")
	bool IsEconomyReady() const { return bEconomyReady; }

	const FServerEconomyState& GetLastState() const { return LastState; }

	/** 검증 → 매니저 주입 → `SaveGameData()` 1회. 검증 실패면 매니저를 건드리지 않고 false */
	bool ApplyServerEconomyState(const FServerEconomyState& State);

	/** 위와 같은 규칙으로 주어진 대상에 적용한다(자동화 주입 경로) */
	static bool ApplyServerEconomyStateTo(
		const FServerEconomyState& State,
		const FCloudEconomyApplyTargets& Targets,
		FString& OutError);

	// ===== 변경 요청 (호출부는 1-B-4) =====

	/**
	 * `POST /wallet/spend`. Currency = `CloudCurrency::Diamond`(지금 클라가 보내는 지출 reason 은 전부 다이아), Reason = `spendRules` 허용목록.
	 * 보내기 전에 (계정·통화·reason·meta·ReuseScope)별 opId·금액을 세이브 기억(`UnresolvedEconomyOps` + 별도 슬롯)에 남기고 확정 응답이 지운다.
	 * 미확정(전송 실패·401·403·408·429·5xx)으로 끝났거나 응답 전에 앱이 꺼졌으면 같은 행동을 같은 금액으로 다시 요청할 때(앱을 다시 켠 뒤 포함)
	 * 그 opId 로 보낸다. 그 재전송의 리플레이 성공은 앞선 시도에서 효과를 적용하지 않은 첫 확정이라 `bReplayed=false` 로 전달한다.
	 * ReuseScope = 같은 행동을 가르는 대상 식별자(건물 등) ― meta 에 대상이 없는 지출이 다른 대상의 기억을 쓰지 않게 키에만 넣는다(바디·서버 지문 불변).
	 */
	void RequestSpend(FName Currency, int64 Amount, FName Reason, const FCloudMeta& Meta, FOnCloudOp Done,
		const FString& ReuseScope = FString());
	void RequestFacilityInstantFinish(FName Reason, int64 Amount, const FCloudMeta& Meta, FOnCloudOp Done);
	bool HasPendingFacilityInstantFinish(FName Reason, int32 Country, int32 Identity) const;

	/** `POST /wallet/credit`. `trade.diamond` 는 캡 초과를 클램프하므로 표시엔 `result.credited` 를 쓸 것 */
	void RequestCredit(FName Source, const FString& ClaimKey, int64 Amount, FOnCloudOp Done);

	/**
	 * `POST /item/consume`. reason↔item 결속은 서버가 400 으로 지킨다(§6.3).
	 * 소모도 지출과 같은 규칙으로 (계정·reason·item)별 opId·수량을 보내기 전에 기억해 같은 소모의 재요청에 재사용한다.
	 * 대상(직원 등)은 키에 넣지 않는다 ― 같은 아이템 같은 수량의 소모는 대상이 달라도 대가가 같아, 앞선 미확정 결제가 다음 대상의 효과로 한 번만 쓰인다.
	 * 재출시권(`operation.rerun`)은 이 경로가 아니다 ― 자기 저널(`RequestOperationRerun`)의 opId 로 다시 보낸다.
	 */
	void RequestConsume(FName Reason, FName Item, int32 Amount, FOnCloudOp Done);

	/**
	 * `POST /reward/claim` (서버 경제 전용). 출처 키를 현재 세이브 캐시의 저널에 넣고 다음 틱에 보낸다 ―
	 * 호출부가 이어서 저장하는 수령 표시와 같은 스냅샷에 실린다. 지급은 응답 state 가 반영한다.
	 * 저널을 남기지 못하면(계정·세이브 없음) false 이고 아무것도 보내지 않는다.
	 * Rolls = 무작위 드랍 출처의 클라 롤 결과(서버 몫) ― 그 출처가 실린 저널에 함께 남아 재전송도 같은 바디로 간다.
	 */
	bool RequestRewardClaim(const TArray<FString>& Sources, const TArray<FRewardClaimRoll>& Rolls = TArray<FRewardClaimRoll>());

	/** 수령 요청 바디 `{opId, sources[, rolled:{출처:{종류:수량}}]}` (순수 ― 자동화가 계약 키를 고정한다) */
	static FString BuildRewardClaimBody(const FRewardClaimTransaction& Transaction);

	/** `POST /operation/accelerate`. 저널과 운영 적용은 UProjectOperationManager 가 소유한다 */
	void RequestOperationAcceleration(const FOperationAccelerationTransaction& Transaction, FOnCloudOp Done);
	/** 저장된 재출시 거래의 opId 로 기존 /item/consume 계약을 보낸다. */
	void RequestOperationRerun(const FOperationRerunTransaction& Transaction, FOnCloudOp Done);

	/**
	 * `POST /recruit/refund` (서버 경제 전용). 결제 요청의 opId(`FCloudOpResult::OpId`)에 묶어, 고용하지 못한 뽑기 Units 개를
	 * 결제 경로대로 돌려받는다 ― 수량·단가·마일리지 회수는 서버가 결제 영수증과 카탈로그로 정하고, 지급은 응답 state 가 반영한다.
	 * 요청을 세션 저널에 싣고 보낸다: 미확정 실패(HTTP 0/401/403/408/429/5xx)·경제 잠금은 같은 opId 로 5/10/30/60초 재시도하고,
	 * 확정(성공·거절)되면 Done 을 정확히 1회 부른다. 저널을 만들지 못하면(서버 경제 아님·계정 없음·인자 오류·같은 결제 진행 중)
	 * false 이고 Done 을 부르지 않는다.
	 */
	bool RequestRecruitRefund(const FString& PaymentOpId, int32 Units, FOnCloudOp Done);

	/** 환급 요청 바디 `{opId, paymentOpId, units}` (순수 ― 자동화가 계약 키를 고정한다) */
	static FString BuildRecruitRefundBody(const FString& OpId, const FString& PaymentOpId, int32 Units);

	/** 확정 전인 채용 환급 저널 수(자동화·진단용) */
	int32 GetPendingRecruitRefundCount() const { return PendingRecruitRefunds.Num(); }

	// ===== 미확정 직접 지출 · 소모 opId 재사용 (순수 규칙 ― 자동화가 HTTP 없이 부른다) =====

	/**
	 * 기억을 버리는 나이. 서버 영수증 보존 기간(firebase-chat-server `lib/ledger.ts` RECEIPT_TTL_SECONDS = 30일)보다 하루 짧다 ―
	 * 기록 시각(보내기 직전의 클라 경제 시각)과 서버 처리 시각의 어긋남 몫의 여유. 지난 기억은 같은 opId 로 보내도 리플레이가 보장되지 않는다
	 */
	static constexpr int64 UnresolvedOpRetentionSeconds = 29 * 86400;

	/** 세이브에 남기는 기억 상한 ― 넘치면 가장 오래 전에 기억한 것부터 버린다 */
	static constexpr int32 MaxUnresolvedOps = 64;

	/** 직접 지출의 "같은 행동" 키 = 계정 + 통화 + reason + meta(키 정렬) + 대상(Scope, 있으면). 금액은 키가 아니라 재사용 조건이다 */
	static FString BuildSpendReuseKey(const FString& Pid, FName Currency, FName Reason, const FCloudMeta& Meta,
		const FString& Scope = FString());

	/** 아이템 소모의 "같은 행동" 키 = 계정 + reason + item. 수량은 키가 아니라 재사용 조건이다. 지출 키와 겹치지 않는다 */
	static FString BuildConsumeReuseKey(const FString& Pid, FName Reason, FName Item);

	/**
	 * 같은 행동의 기억에서 다시 보낼 opId 를 고른다. 같은 키·같은 수량이고 그 opId 가 지금 나가 있지 않은 가장 오래된 기억의 opId,
	 * 없으면 빈 문자열 = 새 opId 를 만들 것. 수량이 다른 기억은 다시 보낼 수 없지만 지우지 않는다 ― 서버가 이미 차감했을 수 있어
	 * 결제 상태 조회(오래된 기억)가 그 결제를 묻는다.
	 */
	static FString ClaimUnresolvedOp(const TArray<FCloudUnresolvedOp>& Records, const TSet<FString>& OpsInFlight,
		const FString& Key, int64 Amount);

	/**
	 * 보내기 전에 새 opId 를 기억한다(같은 opId 가 이미 있으면 그대로 ― 처음 기억한 시각을 지킨다). 상한이면 가장 오래된 기억을 버린다.
	 * 새로 남겼으면 true.
	 */
	static bool RememberOutgoingOp(TArray<FCloudUnresolvedOp>& Records, const FString& Key, const FString& OpId,
		int64 Amount, int64 NowUnix);

	/**
	 * 응답으로 기억을 갱신한다(opId 기준). 미확정(`FCloudCommerceRules::Classify`)이면 그 opId 의 기억을 남기고 ― 이미 있으면 처음 기억한 시각을 지킨다 ―
	 * 성공·확정 거절이면 그 opId 의 기억만 지운다(같은 행동의 다른 opId 기억은 건드리지 않는다).
	 */
	static ECloudUnresolvedOpChange RecordUnresolvedOutcome(TArray<FCloudUnresolvedOp>& Records, const FString& Key,
		const FString& OpId, int64 Amount, const FCloudOpResult& Result, int64 NowUnix);

	/**
	 * 기억을 opId 기준으로 합친다 ― Into 에 없는 opId 는 더하고, 같은 opId 의 「차감 안내함」 표시는 어느 쪽이든 켜져 있으면 켠다
	 * (안내를 두 번 하지 않게). 바뀐 수(더한 기억 + 새로 켠 표시)를 돌려준다 ― 본 세이브와 별도 슬롯 사본의 로드 합치기
	 */
	static int32 MergeUnresolvedOps(TArray<FCloudUnresolvedOp>& Into, const TArray<FCloudUnresolvedOp>& From);

	/** 별도 슬롯 이름 = 본 세이브 슬롯 + 접미사(격리 실행·백엔드 모드가 본 세이브와 같이 갈린다) */
	static FString UnresolvedOpsSlotName(const FString& ActiveSaveSlot);

	/** 별도 슬롯 쓰기·읽기 (자동화가 격리 슬롯 이름으로 부른다). 읽기는 슬롯이 없으면 빈 배열로 true */
	static bool WriteUnresolvedOpsSlot(const FString& SlotName, const TArray<FCloudUnresolvedOp>& Records);
	static bool ReadUnresolvedOpsSlot(const FString& SlotName, TArray<FCloudUnresolvedOp>& OutRecords);

	// ===== 오래된 미확정 기억의 결제 상태 조회 (`POST /wallet/unresolvedStatus`, 읽기 전용) =====

	/** 기억이 이만큼 지나도 같은 행동으로 풀리지 않았으면 서버에 그 결제 상태를 묻는다(운영자 환급의 7일 규칙과 같다) */
	static constexpr int64 UnresolvedOpStatusAgeSeconds = 7 * 86400;

	/** 한 번의 실행에서 묻는 기억 수 상한 ― 넘친 기억은 남아 다음 실행에서 묻는다 */
	static constexpr int32 MaxUnresolvedStatusChecksPerRun = 3;

	/** 이 기억이 그 계정의 것인가(키 앞머리 `<엔드포인트>|<pid>|`) */
	static bool IsUnresolvedOpOwnedBy(const FCloudUnresolvedOp& Record, const FString& Pid);

	/**
	 * 상태를 물을 기억의 opId(오래된 순, 최대 MaxCount). 그 계정 것 · 차감 안내 전 · 나가 있지 않음 · 이번 실행에 아직 묻지 않음 ·
	 * 나이 ∈ [UnresolvedOpStatusAgeSeconds, UnresolvedOpRetentionSeconds).
	 */
	static TArray<FString> SelectUnresolvedStatusTargets(const TArray<FCloudUnresolvedOp>& Records, const FString& Pid,
		const TSet<FString>& OpsInFlight, const TSet<FString>& AlreadyAsked, int64 NowUnix, int32 MaxCount);

	/** 상태 조회 바디 `{targetOpId}` (순수 ― 자동화가 계약 키를 고정한다) */
	static FString BuildUnresolvedStatusBody(const FString& TargetOpId);

	/**
	 * 상태 조회 응답이 기억을 어떻게 하는가. noReceipt·notCharged·alreadyRefunded 와 확정 거절(400 = 조회 대상이 아닌 결제)은 Forget,
	 * charged 는 MarkCharged, 미확정·404(경로 미배포 서버)·모르는 outcome 은 Keep.
	 */
	static ECloudUnresolvedStatusStep ClassifyUnresolvedStatus(const FCloudOpResult& Result);

	/** 플레이어에게 알리는 문의 코드 = opId 앞 8자(운영 콘솔 「미확정 결제 환급」이 이 코드로 찾는다) */
	static FString UnresolvedInquiryCode(const FString& OpId);

	/** 보존 기간이 지났거나 키·opId 가 빈 기억을 지운다. 지운 수를 돌려준다 */
	static int32 PruneExpiredUnresolvedOps(TArray<FCloudUnresolvedOp>& Records, int64 NowUnix);

	/**
	 * 호출부에 넘길 결과. 기억한 opId 로 다시 보낸 요청(bResent)의 리플레이 성공은 `bReplayed` 를 내린다 ―
	 * 앞선 시도는 미확정 실패로 끝나 호출부가 효과를 적용하지 않았으므로, 리플레이 플래그를 그대로 두면 값만 치르고 효과를 잃는다.
	 */
	static FCloudOpResult ResolveResentResultForCaller(const FCloudOpResult& Result, bool bResent);

	/** 세이브에 기억 중인 미확정 지출·소모 수(자동화·진단용) */
	int32 GetUnresolvedOpCount() const;

	// ===== 상점 · 쿠폰 · 랭킹 (설계 1-C · 1-E · 1-F) =====

	/** `POST /shop/purchase` (서버 경제 전용). 저널·Money 차감·재시도는 UShopManagerSubsystem 이 소유한다 */
	void RequestShopPurchase(const FShopPurchaseTransaction& Transaction, FOnCloudOp Done);

	DECLARE_DELEGATE_OneParam(FOnCouponRedeemed, const FCouponRedeemOutcome&);

	/**
	 * `POST /coupon/redeem`. 코드는 서버에만 있으므로 온라인이면 경제 모드와 무관하게 서버로 보낸다.
	 * - 서버 경제: 응답 state(지갑·인벤토리)가 지급을 반영한다.
	 * - 로컬 경제(온라인): 응답 rewards 를 기기 보상 경로로 지급하고 저장한다.
	 * - 오프라인: 요청 없이 거절.
	 * Done 은 정확히 1회. 응답을 못 받은 코드를 다시 입력하면 같은 opId 로 보내 영수증 리플레이를 받는다(429 제외).
	 */
	void RequestCouponRedeem(const FString& RawCode, FOnCouponRedeemed Done);

	/** 쿠폰 입력 중복 제출 차단 키 ― UI 는 `IsActionPending(CouponActionKey())` 로 확인 버튼을 잠근다 */
	static FName CouponActionKey();

	/**
	 * `POST /ranking/report`. 경제가 아니라 인증만 필요하다(온라인 + 로컬 경제 개발 기본값도 보고한다).
	 * 저널(바디 원문)·주간매출 버퍼·재시도는 URankingManagerSubsystem 이 소유한다.
	 */
	void RequestRankingReport(const FRankingReportTransaction& Transaction, FOnCloudOp Done);

	// ===== 지급 응답 해석 (순수 판정 ― 자동화가 월드 없이 부른다) =====

	/**
	 * `ALREADY_CLAIMED`(409) 는 오류가 아니다 ― 이미 받은 것이다.
	 * 실패로 다루면 "지급 실패" 안내가 뜨고 플레이어는 버그로 읽는다.
	 */
	static bool IsClaimBenign(FName Code);

	/**
	 * 서버가 실제로 지급한 액수. `trade.diamond` 는 캡 초과를 거절이 아니라 **클램프**하므로
	 * 요청 상수를 표시하면 클램프를 숨긴다. 응답을 못 읽었으면 0 ― 없는 지급을 표시하지 않는다.
	 */
	static int32 ResolveCreditedAmount(int32 Requested, int32 ServerCredited);

	/** 응답 `result.credited` 를 읽어 위 규칙을 적용한다 */
	static int32 ReadCreditedAmount(const FCloudOpResult& OpResult, int32 Requested);

	// ===== 잠금 안내 (순수 판정 ― 자동화가 월드 없이 부른다) =====

	/**
	 * 잠긴 이유를 3분류한다. `FORBIDDEN`·`ACCOUNT_BANNED` 가 최우선 ― 재시도가 진행 중이어도 풀리지 않으므로
	 * "동기화 중" 으로 보이면 거짓말이 된다. 그 다음이 진행 중, 나머지는 재시도 예정.
	 * `MAINTENANCE` 는 영구 차단이 아니다(재시도로 풀린다).
	 * 잠기지 않은 상태는 이 함수가 판정하지 않는다 ― `None` 은 `GetBlockState()` 가 낸다.
	 */
	static ECloudBlockState ClassifyBlock(FName LastFailureCode, bool bQueryInProgress);

	/**
	 * 3상태 안내 문구. `CodeText` = `DT_CloudErrorText` 가 준 코드 문구(영구 차단에서만 앞세운다).
	 * 나머지 두 상태는 코드 문구를 쓰지 않는다 ― `INTERNAL` 행이 "잠시 후 다시 시도해 주세요" 라서
	 * 재시도 문구와 겹쳐 같은 말이 두 번 나온다.
	 */
	static FText BlockStateMessage(ECloudBlockState State, const FText& CodeText);

	/**
	 * 접점 고유 "부족합니다" 문구를 유지할 코드인가. 잔액·재고 부족만 true ―
	 * 나머지(네트워크·게이트·서버 내부)에 부족 문구를 쓰면 거짓 원인을 안내한다.
	 */
	static bool ShouldKeepShortfallText(FName Code);

	/** 지금 잠겼는가 + 왜. 준비됐으면 `None` */
	UFUNCTION(BlueprintPure, Category = "CloudEconomy")
	ECloudBlockState GetBlockState() const;

	/** 마지막 잠금 원인 코드(성공으로 풀리면 비워진다) */
	FName GetLastBlockCode() const { return LastBlockCode; }

	/** 인증 교환 또는 `/player/state` 가 진행 중인가 = "기다리면 풀린다" */
	bool IsCloudQueryInProgress() const;

	// ===== 쓰기 영구 거절 (403 FORBIDDEN · 403 ACCOUNT_BANNED) =====

	/**
	 * 쓰기 응답의 영구 거절을 계정 잠금으로 넘기는 단일 관문 ― 경제 요청·세션 열기/tick·도시 업로드가 모두 이것을 부른다.
	 * - ACCOUNT_BANNED: 인증 쪽 정지 잠금(`UFirebaseAuthSubsystem::NotifyAccountBanned` ― 메모리 토큰 폐기, 갱신·세션 중단, 다른 pid 로 전환할 때만 해제).
	 *   서버 경제는 그 인증 해제 방송으로 경제가 ACCOUNT_BANNED 영구 차단 안내로 잠긴다. 저널은 지우지 않는다.
	 * - FORBIDDEN: `NotifyWriteForbidden`
	 * 반환 = 판정 결과(None 이면 아무것도 하지 않았다).
	 */
	ECloudWriteRejection NotifyPermanentWriteRejection(int32 HttpStatus, FName Code, const FString& Source);

	/**
	 * 서버가 이 계정의 쓰기를 403 `FORBIDDEN` 으로 거절했다(삭제 중·미등록 계정, prod 에 붙은 비Shipping 빌드 ―
	 * 어느 쪽인지 코드로는 구분되지 않지만 모두 같은 실행 안의 재시도로는 풀리지 않는다. 정지는 ACCOUNT_BANNED 로 따로 온다).
	 * 서버 경제면 `/player/state` 의 FORBIDDEN 과 같은 영구 잠금(LastBlockCode=FORBIDDEN + 경제 잠금)으로 바꿔
	 * 저널 재시도(Resume*)를 멈추고 3상태 안내가 영구 차단 문구를 내게 한다. 저널은 지우지 않는다 ―
	 * `/player/state` 재적용으로 잠금이 풀리거나(인증 갱신·맵 로드) 다음 실행에서 같은 opId 로 다시 보낸다.
	 * 경제 밖 쓰기(랭킹 보고·도시 업로드·세션 tick)는 `IsWriteForbidden` 으로 같은 잠금을 본다.
	 */
	void NotifyWriteForbidden(const FString& Source);

	/** 지금 계정의 서버 쓰기가 영구 거절 상태인가(경제 모드와 무관 ― 로컬 경제의 랭킹 보고도 멈춘다) */
	bool IsWriteForbidden() const;

	/** 쓰기 응답 판정 ― 403 + `FORBIDDEN` / 403 + `ACCOUNT_BANNED` 만 영구 거절이다 (순수) */
	static ECloudWriteRejection ClassifyWriteRejection(int32 HttpStatus, FName Code);

	/** 쓰기 영구 거절 응답 = HTTP 403 + 코드 `FORBIDDEN` (순수) */
	static bool IsWriteForbiddenResponse(int32 HttpStatus, FName Code);

	/** 정지 계정 응답 = HTTP 403 + 코드 `ACCOUNT_BANNED` (순수) */
	static bool IsAccountBannedResponse(int32 HttpStatus, FName Code);

	/**
	 * 요청을 보내기 전에 거절할 영구 차단 코드 (순수). 정지(ACCOUNT_BANNED)가 최우선, 다음이 쓰기 거절(FORBIDDEN),
	 * 그다음 경제 잠금 원인이 영구 차단(`ClassifyBlock`)이면 그 코드. 셋 다 아니면 None = 영구 차단이 아니다.
	 */
	static FName ResolvePermanentBlockCode(bool bAccountBanned, bool bWriteForbidden, FName EconomyBlockCode);

	/** 거절을 받은 계정과 지금 계정이 같을 때만 막는다 ― 다른 계정으로 바꾸면 그 계정은 처음부터 보낸다 (순수) */
	static bool IsWriteForbiddenForPid(const FString& ForbiddenPid, const FString& CurrentPid);

	// ===== 중복 클릭 차단 (§6.3 "pending 플래그") =====

	/** 이미 진행 중이면 false. true 를 받았으면 반드시 `EndPendingAction` 으로 짝을 맞출 것 */
	bool BeginPendingAction(FName ActionKey);
	void EndPendingAction(FName ActionKey);
	bool IsActionPending(FName ActionKey) const { return PendingActions.Contains(ActionKey); }
	/** 응답을 기다리는 경제 요청이 하나라도 있는가(중복 클릭 키 · 직접 지출/소모 · 시설 즉시 완료 · 보상 수령 · 채용 환급) ― 세이브를 멈추는 방문 진입 전에 본다 */
	bool HasEconomyRequestInFlight() const
	{
		return !PendingActions.IsEmpty() || !ReusableOpsInFlight.IsEmpty() || !FacilityOpsInFlight.IsEmpty()
			|| !RewardOpsInFlight.IsEmpty() || !RecruitRefundOpsInFlight.IsEmpty();
	}

private:
	void RequestLocalSpend(FName Currency, int64 Amount, FName Reason, const FCloudMeta& Meta, FOnCloudOp Done);
	void DispatchFacilityInstantFinish(const FFacilityInstantFinishTransaction& Transaction, FOnCloudOp Done);
	void FinishFacilityInstantFinish(const FString& OpId, const FCloudOpResult& Result, FOnCloudOp Done);
	void ResumePendingFacilityInstantFinishes();
	void ScheduleFacilityInstantFinishRetry(const FString& OpId);
	void DispatchRewardClaim(const FRewardClaimTransaction& Transaction);
	void FinishRewardClaim(const FString& OpId, const FCloudOpResult& Result);
	void ResumePendingRewardClaims();
	void ScheduleRewardClaimRetry();
	void RemoveRewardClaimJournal(const FString& OpId);
	void ResumePendingRecruitRefunds();
	void DispatchRecruitRefund(const FCloudRecruitRefundRequest& Request);
	void FinishRecruitRefund(const FString& OpId, const FCloudOpResult& Result);
	void ScheduleRecruitRefundRetry();
	/** 저널 거래(시설 즉시 완료·보상 수령·운영 가속·상점·랭킹·채용 환급)인가 + 그렇다면 요청을 만든 계정이 지금 계정인가 */
	static bool IsJournaledAction(const FString& Action);
	bool IsJournaledOpForCurrentAccount(const FString& Action, const FString& OpId) const;
	void RequestLocalCredit(FName Source, const FString& ClaimKey, int64 Amount, FOnCloudOp Done);
	void RequestLocalConsume(FName Reason, FName Item, int32 Amount, FOnCloudOp Done);
	void CompleteLocalOp(FOnCloudOp& Done, bool bOk, FName Code, int32 HttpStatus,
		const TSharedPtr<FJsonObject>& Result = TSharedPtr<FJsonObject>()) const;
	void RefreshLocalState();
	bool EnsureLocalSaveCache(USaveLoadManager*& OutSaveManager) const;

	void HandleAuthReady(bool bReady);
	void HandleGameDataLoaded();
	void SetEconomyReady(bool bReady);
	/** 저널 거래 전부(시설·보상·채용 환급·운영 가속·상점)를 재개한다 ― 진행 중인 opId 는 각 Resume 이 건너뛴다 */
	void ResumePendingJournals();
	/** `/player/state` 의 일시 실패(전송·408·429·5xx) 뒤 같은 백오프(5/10/30/60초)로 다시 조회한다 */
	void ScheduleStateRetry();
	void ApplyStateFromResponse(const FCloudResponse& Response);

	FCloudEconomyApplyTargets ResolveTargets() const;
	FString AcquireIdToken() const;

	/** 게이트 거절 ― 요청을 보내지 않는다. 문구는 `AUTH_REQUIRED`("서버와 다시 연결하고 있습니다") */
	bool RejectWhenNotReady(const TCHAR* Action, FOnCloudOp& Done);

	void SendEconomyOp(
		const FString& Path,
		const FString& Action,
		const FString& OpId,
		const FString& Body,
		FOnCloudOp Done,
		bool bAllowAuthRetry);

	void HandleOpResponse(
		const FString& Path,
		const FString& Action,
		const FString& OpId,
		const FString& Body,
		FOnCloudOp Done,
		bool bAllowAuthRetry,
		double StartSeconds,
		const FString& RequestPid,
		const FCloudResponse& Response);

	/** 지금 인증된 계정 pid(없으면 빈 문자열) */
	FString CurrentAuthPid() const;

	/** 미확정 기억의 시각 축 = 경제 시각(서버 시각 동기 뒤에는 서버 시각) */
	int64 CurrentEconomyUnix() const;

	/** 지금 세이브 캐시의 미확정 기억(캐시가 없으면 null) */
	TArray<FCloudUnresolvedOp>* FindUnresolvedOps() const;

	/**
	 * 직접 지출·소모 1건의 opId 를 정한다 ― 같은 행동의 미확정 기억이 있으면 그 opId(bOutResent=true), 없으면 새 opId 를 만들어
	 * 보내기 전에 기억하고 별도 슬롯에 남긴다(남기지 못해도 요청은 보낸다).
	 * 정한 opId 는 응답이 올 때까지 "나가 있음"으로 표시된다(같은 opId 가 두 요청에 동시에 실리지 않게).
	 */
	FString AcquireReusableOpId(const FString& ReuseKey, int64 Amount, const TCHAR* Action, bool& bOutResent);

	/** 응답으로 기억을 갱신하고 저장 시점을 맞춘다 ― 바뀐 기억은 별도 슬롯에 바로, 본 세이브는 호출부 저장(+ 지연 저장)에 싣는다 */
	void SettleReusableOp(const FString& ReuseKey, const FString& OpId, int64 Amount, const FCloudOpResult& Result, const TCHAR* Action);

	/**
	 * 지금 기억(세이브 캐시)을 별도 슬롯에 쓴다. 실패했는데 디스크 사본에 있던 opId 를 지우는 쓰기였다면 사본 슬롯을 지운다 ―
	 * 지운 기억(효과 적용 전 확정)이 남은 사본으로 되살아나면 같은 opId 리플레이로 같은 효과를 두 번 받는다.
	 */
	void PersistUnresolvedOpsSlot(const TCHAR* Why);

	/** 로드된 세이브 캐시에 별도 슬롯 사본을 합친다(서버 경제, 로드마다) */
	void RestoreUnresolvedOpsSlot();

	/** 오래된 미확정 기억의 결제 상태 조회를 이번 실행에서 아직 묻지 않은 것부터 하나씩 보낸다(경제 준비 때) */
	void ResumeUnresolvedStatusChecks();
	void DispatchNextUnresolvedStatus();
	void FinishUnresolvedStatus(const FString& TargetOpId, const FCloudOpResult& Result);

	/** 차감 안내 표시를 켜고 디스크(별도 슬롯·본 세이브 지연)에 남긴다. 새로 켰으면 true ― 표시를 남긴 뒤에만 안내한다 */
	bool MarkUnresolvedOpCharged(const FString& OpId);

	/** 기억을 opId 로 지우고 별도 슬롯·본 세이브(지연)에 반영한다 */
	void ForgetUnresolvedOp(const FString& OpId, const TCHAR* Why);

	bool bEconomyReady = false;
	bool bAuthReady = false;
	bool bSaveLoaded = false;
	bool bFetchInFlight = false;

	int32 StateRetryAttempt = 0;
	FTimerHandle StateRetryTimer;

	// `/player/state` 를 막은 마지막 코드. 안내 문구가 원인별로 갈리려면 코드가 남아 있어야 한다
	FName LastBlockCode;

	// 쓰기를 403 FORBIDDEN 으로 거절당한 계정(비어 있으면 거절 없음). 서버 경제는 `/player/state` 재적용 때 비운다
	FString WriteForbiddenPid;

	FServerEconomyState LastState;

	// 같은 액션의 중복 클릭 차단 키
	TSet<FName> PendingActions;
	TSet<FString> FacilityOpsInFlight;
	TSet<FString> JournalAccountMismatchLogged;
	TMap<FString, int32> FacilityRetryCounts;
	FTimerHandle FacilityRetryTimer;

	TSet<FString> RewardOpsInFlight;
	int32 RewardRetryAttempt = 0;
	FTimerHandle RewardRetryTimer;

	// 채용 환급 세션 저널 + 확정 시 1회 부를 콜백(opId 별)
	TArray<FCloudRecruitRefundRequest> PendingRecruitRefunds;
	TMap<FString, FOnCloudOp> RecruitRefundCallbacks;
	TSet<FString> RecruitRefundOpsInFlight;
	int32 RecruitRefundRetryAttempt = 0;
	FTimerHandle RecruitRefundRetryTimer;

	void FinishCouponRedeem(const FString& ReuseKey, const FString& OpId, const FString& Code,
		const FCloudOpResult& Result, FOnCouponRedeemed Done);
	void GrantCouponRewardsOnDevice(const TArray<FCouponReward>& Rewards);

	// 응답을 못 받은 쿠폰 시도("pid:코드" → opId) ― 같은 코드를 다시 넣으면 같은 opId 로 리플레이를 받는다
	TMap<FString, FString> UnresolvedCouponOps;

	// 응답을 기다리는 직접 지출·소모(+ 상태 조회 중인 대상)의 opId(세션). 기억 자체는 세이브(`FGameSaveData::UnresolvedEconomyOps`)와 별도 슬롯에 있다
	TSet<FString> ReusableOpsInFlight;

	// 별도 슬롯에 마지막으로 성공해 쓴 opId ― 쓰기가 실패했을 때 지우는 쓰기였는지 판정한다
	TSet<FString> SlotPersistedOpIds;

	// 결제 상태 조회: 이번 실행에서 이미 물은 대상(다시 묻지 않는다) · 보낼 대기열 · 나가 있는 1건
	TSet<FString> UnresolvedStatusAsked;
	TArray<FString> UnresolvedStatusQueue;
	FString UnresolvedStatusInFlight;
};
