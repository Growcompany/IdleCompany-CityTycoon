#pragma once

#include "CoreMinimal.h"
#include "Data/CloudEconomyData.h"
#include "Data/ShopPurchaseTransaction.h"
#include "Data/RankingReportTransaction.h"
#include "Enum/ItemType.h"

class FJsonObject;

/**
 * 상점 구매·쿠폰·랭킹 보고(설계 1-C · 1-E · 1-F)의 순수 규칙.
 * 서버 계약 = `firebase-chat-server/src/routes/{shop,coupon,ranking}.ts`. 월드·매니저 없이 자동화가 돌린다.
 */

/** 변경 요청 결과 3분류 ― 저널을 지울지, 같은 opId 로 다시 보낼지의 단일 기준 */
enum class ECloudOpResolution : uint8
{
	// 서버가 처리했다(리플레이 포함)
	Succeeded,
	// 서버가 처리하지 않았다고 확정했다(4xx 상태·형식 거절)
	Rejected,
	// 처리 여부를 모른다(전송 실패·401·403·408·429·5xx) ― 같은 opId·같은 바디로만 다시 보낸다
	Unresolved
};

/** `/shop/purchase` 응답 `result` */
struct FShopPurchaseServerResult
{
	FName RowName;

	// 키 = `EItemType` 식별자
	TMap<FName, int32> Granted;

	// `EShopCurrency` 식별자("Diamond"|"Mileage"|"Money") ― 지갑 경로의 소문자 `CloudCurrency` 와 다르다
	FName SpentCurrency;
	int64 SpentAmount = 0;

	// -1 = 무제한
	int32 RemainingCount = -1;

	bool bMoneyTrusted = false;
};

/** 상점 저널 1건을 응답으로 정리한 결과 */
enum class EShopJournalStep : uint8
{
	// 서버가 구매를 확정 ― 저널 제거, 기기 효과(Money 차감·카운터)를 지금 1회 적용
	Applied,
	// 서버가 사지 않았다고 확정 ― 저널 제거, 기기 효과 없음
	Rejected,
	// 처리 여부를 모른다 ― 저널 유지, 같은 opId 재전송
	Retry,
	// 저널이 이미 없다 ― 효과를 이미 적용한 opId 의 늦은 응답
	Missing
};

/** 쿠폰 보상 1줄(`result.rewards[]`) */
struct FCouponReward
{
	enum class EKind : uint8
	{
		Diamond,
		// 채용 마일리지(서버 wallet.mileage)
		Mileage,
		Item,
		// 이 빌드가 모르는 키 ― 서버 enums.json 이 앞서 있다
		Unknown
	};

	EKind Kind = EKind::Unknown;
	FName Key;
	int32 Amount = 0;
	EItemType Item = EItemType::None;
};

/**
 * 쿠폰 사용 1건의 결과 (`UCloudEconomySubsystem::RequestCouponRedeem` 콜백, 정확히 1회).
 * Message 는 바로 띄울 수 있는 안내 문구다 ― 서버 코드 문구는 DT_CloudErrorText 를 지난다.
 */
struct FCouponRedeemOutcome
{
	bool bOk = false;

	// 실패 원인(DT_CloudErrorText 행 = 서버 코드). 성공·오프라인·중복 입력은 NAME_None
	FName Code;

	FText Message;

	// 서버 저장 키(공백·하이픈 제거 + 대문자). 형식 위반이면 빈 문자열
	FString NormalizedCode;

	FString Campaign;
	TArray<FCouponReward> Rewards;

	// 같은 opId 재전송에 대한 영수증 리플레이였다(직전 응답이 유실됐던 경우)
	bool bReplayed = false;
};

/** 랭킹 보고 프로필(compact). 표시명은 서버 프로필이 정본이라 싣지 않는다 */
struct FRankingProfileFields
{
	int32 HQLevel = 0;
	int32 CompanyTitle = 0;
	int32 BuildingCount = 0;
	int32 MaxTier = 0;
	int32 EmployeeCount = 0;
	int32 ProfileImageID = 0;
	int64 TotalRevenue = 0;
};

/** 랭킹 보고 응답을 미보고 누산분·저널에 반영한 결과 */
enum class ERankingReportStep : uint8
{
	// 서버가 집계했다 ― 누산분은 그대로, 저널 제거
	Accepted,
	// 60초 서버 가드(accepted=false, 영수증 없음) ― 저널 몫을 누산분으로 돌리고 저널 제거
	Throttled,
	// 처리 여부를 모른다 ― 누산분·저널 유지, 같은 opId·같은 바디로 재전송
	Retry,
	// 집계하지 않았다고 확정 ― 저널 몫을 누산분으로 돌리고 저널 제거
	Rejected
};

struct COMPANYGROWTHRENEWAL_API FCloudCommerceRules
{
	static ECloudOpResolution Classify(const FCloudOpResult& Result);

	/** 미확정 재시도 간격 5/10/30/60초(상한). Attempt 는 1부터 */
	static float RetryDelaySeconds(int32 Attempt);

	// ===== 상점 =====

	static FString BuildShopPurchaseBody(const FShopPurchaseTransaction& Transaction);

	/** `result` → 구조체. spent.amount 는 int64 십진 문자열이며 실패를 0 으로 삼키지 않는다 */
	static bool ParseShopPurchaseResult(const TSharedPtr<FJsonObject>& Result, FShopPurchaseServerResult& Out, FString& OutError);

	/** 기기에서 차감할 Money. Money 행만 양수(서버는 Money 를 검사·차감하지 않는다) */
	static int64 MoneyToDeduct(const FShopPurchaseServerResult& Result);

	/** 실제로 뺄 수 있는 양 = min(max(보유,0), 요청) ― SpendResource 는 부족하면 아무것도 빼지 않는다 */
	static int64 ClampDeduction(int64 Balance, int64 Amount);

	/**
	 * 응답으로 저널을 정리한다. Applied/Rejected 면 Pending 에서 그 opId 를 지운다.
	 * Applied 인데 result 를 못 읽었으면 저널 견적으로 OutResult 를 채우고 bOutUsedQuote=true.
	 */
	static EShopJournalStep ResolveShopJournal(
		TArray<FShopPurchaseTransaction>& Pending,
		const FString& OpId,
		const FCloudOpResult& Result,
		FShopPurchaseServerResult& OutResult,
		bool& bOutUsedQuote);

	// ===== 쿠폰 =====

	/** 서버 normalizeCouponCode 와 같은 규칙: 원문 1~64자, 공백·'-' 제거, ASCII 영숫자만, 대문자, 6~16자 */
	static bool NormalizeCouponCode(const FString& Raw, FString& OutCode);

	static FString BuildCouponBody(const FString& OpId, const FString& Code);

	/** `result` → 캠페인 + 보상. 모르는 키는 Unknown 으로 담는다(버리지 않고 알린다) */
	static bool ParseCouponResult(const TSharedPtr<FJsonObject>& Result, FString& OutCampaign, TArray<FCouponReward>& OutRewards, FString& OutError);

	/**
	 * 같은 코드를 다시 입력했을 때 같은 opId 를 써야 하는가 = 서버 처리 여부를 모른다.
	 * 429(빈도 한도)는 제외 ― 영수증이 없고, 같은 opId 로 두드려도 한도만 소모한다.
	 */
	static bool ShouldReuseCouponOpId(const FCloudOpResult& Result);

	// ===== 랭킹 =====

	/** 저장·비교용 프로필 서명(바디의 profile 객체와 같은 직렬화) */
	static FString BuildRankingProfileSignature(const FRankingProfileFields& Profile);

	/** int64 는 십진 문자열(시총·증분·rev), 프로필 정수 6개는 숫자. 음수는 0 으로 올린다(서버는 음수를 400) */
	static FString BuildRankingReportBody(const FString& OpId, int64 MarketCap, int64 WeeklyDelta, const FRankingProfileFields& Profile);

	/** 주간매출 누산분에 증분을 더한다. 0 이하 증분은 무시하고 int64 상한에서 멈춘다(서버도 safe integer 에서 상한을 건다) */
	static int64 AddWeeklyRevenue(int64 Buffer, int64 Delta);

	/**
	 * 응답을 미보고 누산분(저널에 싣지 않은 몫)에 반영한다. 저널을 만들 때 누산분은 저널로 옮겨 갔으므로
	 * 수락·재시도는 누산분을 건드리지 않고, 보류·거절은 서버에 쌓이지 않은 저널 몫을 누산분으로 돌려 다음 보고가 다시 싣는다
	 */
	static ERankingReportStep ApplyRankingOutcome(int64& InOutUnreportedWeekly, const FRankingReportTransaction& Journal, const FCloudOpResult& Result);
};
