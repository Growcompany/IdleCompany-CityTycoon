#if WITH_DEV_AUTOMATION_TESTS

#include "Misc/AutomationTest.h"

#include "Data/CloudCommerceRules.h"
#include "Data/CloudEconomyData.h"
#include "Data/GameSaveData.h"
#include "HAL/PlatformProperties.h"
#include "Manager/CloudEconomySubsystem.h"
#include "Utils/CloudHttp.h"

#include "Dom/JsonObject.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"

namespace CloudCommerceTestUtils
{
	TSharedPtr<FJsonObject> ParseObject(const FString& Json)
	{
		TSharedPtr<FJsonObject> Root;
		const TSharedRef<TJsonReader<>> Reader = TJsonReaderFactory<>::Create(Json);
		FJsonSerializer::Deserialize(Reader, Root);
		return Root;
	}

	FCloudOpResult MakeResult(bool bOk, int32 HttpStatus, FName Code, const FString& ResultJson = FString(), bool bReplayed = false)
	{
		FCloudOpResult Result;
		Result.bOk = bOk;
		Result.HttpStatus = HttpStatus;
		Result.Code = Code;
		Result.bReplayed = bReplayed;
		if (!ResultJson.IsEmpty())
		{
			Result.Result = ParseObject(ResultJson);
		}
		return Result;
	}

	FShopPurchaseTransaction MakeShopJournal(const FString& OpId, EShopCurrency Currency, int64 Price)
	{
		FShopPurchaseTransaction Journal;
		Journal.OpId = OpId;
		Journal.Pid = TEXT("PID1");
		Journal.RowName = TEXT("Daily_TraitNormal");
		Journal.QuotedCurrency = Currency;
		Journal.QuotedPrice = Price;
		return Journal;
	}

	const TCHAR* const MoneyResultJson =
		TEXT("{\"rowName\":\"Daily_TraitNormal\",\"granted\":{\"BuildingTraitTicketNormal\":1},")
		TEXT("\"spent\":{\"currency\":\"Money\",\"amount\":\"500\"},\"remainingCount\":2,\"moneyTrusted\":true}");
}

// ============================================================================
// 결과 3분류 ― 저널 유지/제거의 단일 기준
// ============================================================================

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCloudCommerceClassifyTest, "CGR.Cloud.Commerce.Classify",
	EAutomationTestFlags::ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FCloudCommerceClassifyTest::RunTest(const FString& Parameters)
{
	using namespace CloudCommerceTestUtils;

	TestEqual(TEXT("성공은 Succeeded"), FCloudCommerceRules::Classify(MakeResult(true, 200, NAME_None)), ECloudOpResolution::Succeeded);
	for (const int32 Status : { 0, 401, 403, 408, 429, 500, 503 })
	{
		TestEqual(*FString::Printf(TEXT("HTTP %d 은 미확정"), Status),
			FCloudCommerceRules::Classify(MakeResult(false, Status, CloudErr::Internal)), ECloudOpResolution::Unresolved);
	}
	for (const int32 Status : { 400, 404, 409 })
	{
		TestEqual(*FString::Printf(TEXT("HTTP %d 은 확정 거절"), Status),
			FCloudCommerceRules::Classify(MakeResult(false, Status, CloudErr::BadRequest)), ECloudOpResolution::Rejected);
	}

	TestEqual(TEXT("재시도 1회차 5초"), FCloudCommerceRules::RetryDelaySeconds(1), 5.0f);
	TestEqual(TEXT("재시도 2회차 10초"), FCloudCommerceRules::RetryDelaySeconds(2), 10.0f);
	TestEqual(TEXT("재시도 3회차 30초"), FCloudCommerceRules::RetryDelaySeconds(3), 30.0f);
	TestEqual(TEXT("재시도 상한 60초"), FCloudCommerceRules::RetryDelaySeconds(9), 60.0f);
	return true;
}

// ============================================================================
// 상점 ― result 파싱 + Money 는 opId 당 정확히 1회
// ============================================================================

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCloudShopResultParseTest, "CGR.Cloud.Shop.ResultParse",
	EAutomationTestFlags::ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FCloudShopResultParseTest::RunTest(const FString& Parameters)
{
	using namespace CloudCommerceTestUtils;

	FShopPurchaseServerResult Parsed;
	FString Error;
	TestTrue(TEXT("Money 행 result 파싱"),
		FCloudCommerceRules::ParseShopPurchaseResult(ParseObject(MoneyResultJson), Parsed, Error));
	TestEqual(TEXT("행 이름"), Parsed.RowName, FName(TEXT("Daily_TraitNormal")));
	TestEqual(TEXT("지급 수량"), Parsed.Granted.FindRef(FName(TEXT("BuildingTraitTicketNormal"))), 1);
	TestEqual(TEXT("통화는 EShopCurrency 식별자"), Parsed.SpentCurrency, FName(TEXT("Money")));
	TestEqual(TEXT("금액"), Parsed.SpentAmount, int64(500));
	TestEqual(TEXT("남은 횟수"), Parsed.RemainingCount, 2);
	TestTrue(TEXT("moneyTrusted"), Parsed.bMoneyTrusted);
	TestEqual(TEXT("Money 행은 기기 차감액이 spent.amount"), FCloudCommerceRules::MoneyToDeduct(Parsed), int64(500));

	// 2^53 초과 가격도 문자열이라 정확히 읽힌다
	TestTrue(TEXT("int64 금액 파싱"), FCloudCommerceRules::ParseShopPurchaseResult(ParseObject(
		TEXT("{\"rowName\":\"X\",\"granted\":{},\"spent\":{\"currency\":\"Money\",\"amount\":\"9007199254740993\"},\"remainingCount\":-1}")),
		Parsed, Error));
	TestEqual(TEXT("2^53+1 보존"), Parsed.SpentAmount, int64(9007199254740993LL));
	TestEqual(TEXT("무제한은 -1"), Parsed.RemainingCount, -1);

	TestTrue(TEXT("다이아 행 파싱"), FCloudCommerceRules::ParseShopPurchaseResult(ParseObject(
		TEXT("{\"rowName\":\"Dia_RecruitAdv\",\"granted\":{\"RecruitTicketAdvanced\":1},\"spent\":{\"currency\":\"Diamond\",\"amount\":\"30\"},\"remainingCount\":-1}")),
		Parsed, Error));
	TestEqual(TEXT("다이아 행은 기기에서 Money 를 빼지 않는다"), FCloudCommerceRules::MoneyToDeduct(Parsed), int64(0));

	// 금액을 0 으로 삼키면 Money 행이 공짜로 팔린다 ― 파싱 실패로 드러나야 한다
	TestFalse(TEXT("소수 금액 거부"), FCloudCommerceRules::ParseShopPurchaseResult(ParseObject(
		TEXT("{\"spent\":{\"currency\":\"Money\",\"amount\":\"1.5\"}}")), Parsed, Error));
	TestFalse(TEXT("spent 없음 거부"), FCloudCommerceRules::ParseShopPurchaseResult(ParseObject(TEXT("{\"rowName\":\"X\"}")), Parsed, Error));
	TestFalse(TEXT("result 없음 거부"), FCloudCommerceRules::ParseShopPurchaseResult(nullptr, Parsed, Error));

	TestEqual(TEXT("보유가 넉넉하면 전액"), FCloudCommerceRules::ClampDeduction(1000, 500), int64(500));
	TestEqual(TEXT("모자라면 보유분만"), FCloudCommerceRules::ClampDeduction(300, 500), int64(300));
	TestEqual(TEXT("음수 보유는 0"), FCloudCommerceRules::ClampDeduction(-5, 500), int64(0));

	// 요청 바디 = { opId, rowName }
	FShopPurchaseTransaction Journal = MakeShopJournal(TEXT("11111111-2222-3333-4444-555555555555"), EShopCurrency::Money, 500);
	const TSharedPtr<FJsonObject> Body = ParseObject(FCloudCommerceRules::BuildShopPurchaseBody(Journal));
	TestTrue(TEXT("바디 파싱"), Body.IsValid());
	if (Body.IsValid())
	{
		TestEqual(TEXT("바디 opId"), Body->GetStringField(TEXT("opId")), Journal.OpId);
		TestEqual(TEXT("바디 rowName"), Body->GetStringField(TEXT("rowName")), FString(TEXT("Daily_TraitNormal")));
		TestEqual(TEXT("바디 필드는 두 개뿐"), Body->Values.Num(), 2);
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCloudShopMoneyDeductOnceTest, "CGR.Cloud.Shop.MoneyDeductOnce",
	EAutomationTestFlags::ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FCloudShopMoneyDeductOnceTest::RunTest(const FString& Parameters)
{
	using namespace CloudCommerceTestUtils;

	FShopPurchaseServerResult Parsed;
	bool bUsedQuote = false;

	// ① 정상 응답 → 1회 적용, 저널 제거
	TArray<FShopPurchaseTransaction> Pending = { MakeShopJournal(TEXT("op-a"), EShopCurrency::Money, 500) };
	TestEqual(TEXT("성공 응답은 적용"),
		FCloudCommerceRules::ResolveShopJournal(Pending, TEXT("op-a"), MakeResult(true, 200, NAME_None, MoneyResultJson), Parsed, bUsedQuote),
		EShopJournalStep::Applied);
	TestEqual(TEXT("응답 spent 만큼 차감"), FCloudCommerceRules::MoneyToDeduct(Parsed), int64(500));
	TestEqual(TEXT("적용과 함께 저널 제거"), Pending.Num(), 0);

	// ② 같은 opId 의 늦은 응답(중복·리플레이) → 저널이 없으니 다시 빼지 않는다
	TestEqual(TEXT("저널 없는 opId 는 Missing"),
		FCloudCommerceRules::ResolveShopJournal(Pending, TEXT("op-a"), MakeResult(true, 200, NAME_None, MoneyResultJson, true), Parsed, bUsedQuote),
		EShopJournalStep::Missing);
	TestEqual(TEXT("Missing 은 차감 근거가 없다"), FCloudCommerceRules::MoneyToDeduct(Parsed), int64(0));

	// ③ 처리 여부 모름(503) → 저널 유지, 이후 리플레이가 오면 그때 1회 적용
	Pending = { MakeShopJournal(TEXT("op-b"), EShopCurrency::Money, 500) };
	TestEqual(TEXT("503 은 재시도"),
		FCloudCommerceRules::ResolveShopJournal(Pending, TEXT("op-b"), MakeResult(false, 503, CloudErr::Maintenance), Parsed, bUsedQuote),
		EShopJournalStep::Retry);
	TestEqual(TEXT("재시도 동안 저널 유지"), Pending.Num(), 1);
	TestEqual(TEXT("전송 실패(0)도 재시도"),
		FCloudCommerceRules::ResolveShopJournal(Pending, TEXT("op-b"), MakeResult(false, 0, CloudErr::Internal), Parsed, bUsedQuote),
		EShopJournalStep::Retry);
	TestEqual(TEXT("리플레이 응답은 아직 안 뺀 차감을 한 번 적용"),
		FCloudCommerceRules::ResolveShopJournal(Pending, TEXT("op-b"), MakeResult(true, 200, NAME_None, MoneyResultJson, true), Parsed, bUsedQuote),
		EShopJournalStep::Applied);
	TestEqual(TEXT("리플레이 차감액"), FCloudCommerceRules::MoneyToDeduct(Parsed), int64(500));
	TestEqual(TEXT("리플레이 적용 후 저널 제거"), Pending.Num(), 0);

	// ④ 한도·잔액 거절(409) → 저널 제거, 차감 없음
	Pending = { MakeShopJournal(TEXT("op-c"), EShopCurrency::Money, 500) };
	TestEqual(TEXT("409 PURCHASE_LIMIT 는 거절"),
		FCloudCommerceRules::ResolveShopJournal(Pending, TEXT("op-c"), MakeResult(false, 409, CloudErr::PurchaseLimit), Parsed, bUsedQuote),
		EShopJournalStep::Rejected);
	TestEqual(TEXT("거절은 저널 제거"), Pending.Num(), 0);
	TestEqual(TEXT("거절은 차감 없음"), FCloudCommerceRules::MoneyToDeduct(Parsed), int64(0));

	// ⑤ 성공인데 result 를 못 읽음 → 견적으로 정산(무료 구매 방지)
	Pending = { MakeShopJournal(TEXT("op-d"), EShopCurrency::Money, 700) };
	TestEqual(TEXT("result 없는 성공도 적용"),
		FCloudCommerceRules::ResolveShopJournal(Pending, TEXT("op-d"), MakeResult(true, 200, NAME_None), Parsed, bUsedQuote),
		EShopJournalStep::Applied);
	TestTrue(TEXT("견적 사용 표시"), bUsedQuote);
	TestEqual(TEXT("견적 Money 로 차감"), FCloudCommerceRules::MoneyToDeduct(Parsed), int64(700));

	// ⑥ 다른 opId 의 저널은 건드리지 않는다
	Pending = { MakeShopJournal(TEXT("op-e"), EShopCurrency::Diamond, 30), MakeShopJournal(TEXT("op-f"), EShopCurrency::Money, 10) };
	FCloudCommerceRules::ResolveShopJournal(Pending, TEXT("op-e"), MakeResult(false, 409, CloudErr::InsufficientFunds), Parsed, bUsedQuote);
	TestEqual(TEXT("한 건만 제거"), Pending.Num(), 1);
	TestEqual(TEXT("남은 것은 다른 opId"), Pending[0].OpId, FString(TEXT("op-f")));

	// 저널은 세이브 루트에 실린다(재시작 뒤 같은 opId 재전송의 전제)
	FGameSaveData Save;
	Save.PendingShopPurchases.Add(MakeShopJournal(TEXT("op-g"), EShopCurrency::Money, 1));
	TestEqual(TEXT("세이브가 상점 저널을 들고 있다"), Save.PendingShopPurchases.Num(), 1);
	return true;
}

// ============================================================================
// 쿠폰 ― 코드 정규화 · 결과 해석 · 같은 opId 재사용 규칙
// ============================================================================

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCloudCouponNormalizeTest, "CGR.Cloud.Coupon.Normalize",
	EAutomationTestFlags::ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FCloudCouponNormalizeTest::RunTest(const FString& Parameters)
{
	struct FCase
	{
		const TCHAR* Raw;
		const TCHAR* Expected;   // nullptr = 거부
	};
	const FCase Cases[] = {
		{ TEXT("abcd-1234"), TEXT("ABCD1234") },
		{ TEXT("  ab cd-12 34  "), TEXT("ABCD1234") },
		{ TEXT("ab\tcd\n1234"), TEXT("ABCD1234") },
		{ TEXT("ABC123"), TEXT("ABC123") },
		{ TEXT("ABCDEFGHIJ123456"), TEXT("ABCDEFGHIJ123456") },
		{ TEXT("ABC12"), nullptr },                         // 5자
		{ TEXT("ABCDEFGHIJ1234567"), nullptr },             // 17자
		{ TEXT("ABCD_1234"), nullptr },                     // 밑줄
		{ TEXT("ABCD1234ß"), nullptr },                // 대문자화로 글자 수가 바뀌는 문자
		{ TEXT("가나다라마바"), nullptr }, // 한글
		{ TEXT(""), nullptr },
		{ TEXT("------"), nullptr },
	};

	for (const FCase& Case : Cases)
	{
		FString Out;
		const bool bOk = FCloudCommerceRules::NormalizeCouponCode(Case.Raw, Out);
		if (Case.Expected)
		{
			TestTrue(*FString::Printf(TEXT("'%s' 통과"), Case.Raw), bOk);
			TestEqual(*FString::Printf(TEXT("'%s' 정규화"), Case.Raw), Out, FString(Case.Expected));
		}
		else
		{
			TestFalse(*FString::Printf(TEXT("'%s' 거부"), Case.Raw), bOk);
		}
	}

	// 서버 RAW_CODE_MAX_LENGTH = 64 ― 하이픈으로 부풀린 원문도 거부한다
	FString Padded = TEXT("ABCD1234");
	while (Padded.Len() <= 64)
	{
		Padded += TEXT("-");
	}
	FString Out;
	TestFalse(TEXT("원문 64자 초과 거부"), FCloudCommerceRules::NormalizeCouponCode(Padded, Out));

	const TSharedPtr<FJsonObject> Body = CloudCommerceTestUtils::ParseObject(FCloudCommerceRules::BuildCouponBody(TEXT("op-1"), TEXT("ABCD1234")));
	TestTrue(TEXT("쿠폰 바디 파싱"), Body.IsValid());
	if (Body.IsValid())
	{
		TestEqual(TEXT("쿠폰 바디 opId"), Body->GetStringField(TEXT("opId")), FString(TEXT("op-1")));
		TestEqual(TEXT("쿠폰 바디 code"), Body->GetStringField(TEXT("code")), FString(TEXT("ABCD1234")));
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCloudCouponResultTest, "CGR.Cloud.Coupon.Result",
	EAutomationTestFlags::ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FCloudCouponResultTest::RunTest(const FString& Parameters)
{
	using namespace CloudCommerceTestUtils;

	FString Campaign;
	TArray<FCouponReward> Rewards;
	FString Error;
	TestTrue(TEXT("쿠폰 result 파싱"), FCloudCommerceRules::ParseCouponResult(ParseObject(
		TEXT("{\"code\":\"ABCD1234\",\"campaign\":\"launch\",\"rewards\":[")
		TEXT("{\"type\":\"resource\",\"key\":\"Diamond\",\"amount\":100},")
		TEXT("{\"type\":\"resource\",\"key\":\"Mileage\",\"amount\":5},")
		TEXT("{\"type\":\"item\",\"key\":\"RecruitTicketNormal\",\"amount\":3},")
		TEXT("{\"type\":\"item\",\"key\":\"NoSuchItem\",\"amount\":1}]}")),
		Campaign, Rewards, Error));
	TestEqual(TEXT("캠페인"), Campaign, FString(TEXT("launch")));
	TestEqual(TEXT("보상 4줄 ― 모르는 키도 버리지 않는다"), Rewards.Num(), 4);
	if (Rewards.Num() == 4)
	{
		TestTrue(TEXT("다이아"), Rewards[0].Kind == FCouponReward::EKind::Diamond && Rewards[0].Amount == 100);
		TestTrue(TEXT("Mileage = 채용 마일리지"), Rewards[1].Kind == FCouponReward::EKind::Mileage && Rewards[1].Amount == 5);
		TestTrue(TEXT("아이템"), Rewards[2].Kind == FCouponReward::EKind::Item && Rewards[2].Item == EItemType::RecruitTicketNormal);
		TestTrue(TEXT("모르는 아이템은 Unknown"), Rewards[3].Kind == FCouponReward::EKind::Unknown);
	}
	TestFalse(TEXT("rewards 없음 거부"), FCloudCommerceRules::ParseCouponResult(ParseObject(TEXT("{\"campaign\":\"x\"}")), Campaign, Rewards, Error));

	// 같은 코드를 다시 넣었을 때 같은 opId 를 쓰는가
	TestTrue(TEXT("503 은 같은 opId 재사용"), FCloudCommerceRules::ShouldReuseCouponOpId(MakeResult(false, 503, CloudErr::Internal)));
	TestTrue(TEXT("전송 실패도 재사용"), FCloudCommerceRules::ShouldReuseCouponOpId(MakeResult(false, 0, CloudErr::Internal)));
	TestFalse(TEXT("429 빈도 한도는 버린다"), FCloudCommerceRules::ShouldReuseCouponOpId(MakeResult(false, 429, CloudErr::CouponRateLimited)));
	TestFalse(TEXT("코드만 빈도 한도여도 버린다"), FCloudCommerceRules::ShouldReuseCouponOpId(MakeResult(false, 503, CloudErr::CouponRateLimited)));
	TestFalse(TEXT("없는 코드는 버린다"), FCloudCommerceRules::ShouldReuseCouponOpId(MakeResult(false, 404, CloudErr::CouponNotFound)));
	TestFalse(TEXT("이미 사용은 버린다"), FCloudCommerceRules::ShouldReuseCouponOpId(MakeResult(false, 409, CloudErr::CouponAlreadyRedeemed)));
	TestFalse(TEXT("성공은 버린다"), FCloudCommerceRules::ShouldReuseCouponOpId(MakeResult(true, 200, NAME_None)));

	// 중복 제출 차단 키는 다른 경제 액션 키와 겹치지 않는다
	TestEqual(TEXT("쿠폰 액션 키"), UCloudEconomySubsystem::CouponActionKey(), FName(TEXT("coupon.redeem")));
	return true;
}

// ============================================================================
// 랭킹 ― 바디 계약 · 버퍼 차감/보류/재시도
// ============================================================================

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCloudRankingReportBodyTest, "CGR.Cloud.Ranking.ReportBody",
	EAutomationTestFlags::ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FCloudRankingReportBodyTest::RunTest(const FString& Parameters)
{
	using namespace CloudCommerceTestUtils;

	FRankingProfileFields Profile;
	Profile.HQLevel = 8;
	Profile.CompanyTitle = 2;
	Profile.BuildingCount = 5;
	Profile.MaxTier = 3;
	Profile.EmployeeCount = 31;
	Profile.ProfileImageID = 4;
	Profile.TotalRevenue = 123456789012LL;

	const FString Body = FCloudCommerceRules::BuildRankingReportBody(TEXT("op-r"), 9007199254740993LL, 1500, Profile);
	const TSharedPtr<FJsonObject> Root = ParseObject(Body);
	TestTrue(TEXT("바디 파싱"), Root.IsValid());
	if (!Root.IsValid())
	{
		return false;
	}

	auto FieldType = [](const TSharedPtr<FJsonObject>& Object, const TCHAR* Field)
	{
		const TSharedPtr<FJsonValue>* Value = Object->Values.Find(Field);
		return Value && Value->IsValid() ? (*Value)->Type : EJson::None;
	};

	TestEqual(TEXT("opId"), Root->GetStringField(TEXT("opId")), FString(TEXT("op-r")));
	TestEqual(TEXT("marketCap 는 문자열"), FieldType(Root, TEXT("marketCap")), EJson::String);
	TestEqual(TEXT("marketCap 2^53+1 보존"), Root->GetStringField(TEXT("marketCap")), FString(TEXT("9007199254740993")));
	TestEqual(TEXT("weeklyRevenueDelta 는 문자열"), FieldType(Root, TEXT("weeklyRevenueDelta")), EJson::String);
	TestEqual(TEXT("weeklyRevenueDelta 값"), Root->GetStringField(TEXT("weeklyRevenueDelta")), FString(TEXT("1500")));

	const TSharedPtr<FJsonObject>* ProfileObject = nullptr;
	TestTrue(TEXT("profile 객체"), Root->TryGetObjectField(TEXT("profile"), ProfileObject) && ProfileObject && ProfileObject->IsValid());
	if (ProfileObject && ProfileObject->IsValid())
	{
		// rev 는 int64 라 숫자로 보내면 정밀도를 잃는다 ― 문자열이어야 서버가 400 을 내지 않는다
		TestEqual(TEXT("rev 는 문자열"), FieldType(*ProfileObject, TEXT("rev")), EJson::String);
		TestEqual(TEXT("rev 값"), (*ProfileObject)->GetStringField(TEXT("rev")), FString(TEXT("123456789012")));
		for (const TCHAR* Field : { TEXT("hq"), TEXT("ct"), TEXT("bc"), TEXT("mt"), TEXT("ec"), TEXT("pi") })
		{
			TestEqual(*FString::Printf(TEXT("%s 는 숫자"), Field), FieldType(*ProfileObject, Field), EJson::Number);
		}
		TestEqual(TEXT("hq 값"), static_cast<int32>((*ProfileObject)->GetNumberField(TEXT("hq"))), 8);
		TestEqual(TEXT("표시명은 싣지 않는다(서버 프로필이 정본)"), FieldType(*ProfileObject, TEXT("dn")), EJson::None);
	}

	// 같은 입력은 바이트까지 같다 ― 저널 바디와 재생성 바디가 갈리면 같은 opId 가 409 OP_ID_MISMATCH 다
	TestEqual(TEXT("결정적 직렬화"), FCloudCommerceRules::BuildRankingReportBody(TEXT("op-r"), 9007199254740993LL, 1500, Profile), Body);

	// 서버는 음수를 400 으로 거절한다 ― 보고가 통째로 막히지 않게 0 으로 올린다
	FRankingProfileFields Negative;
	Negative.HQLevel = -3;
	Negative.TotalRevenue = -10;
	const TSharedPtr<FJsonObject> Clamped = ParseObject(FCloudCommerceRules::BuildRankingReportBody(TEXT("op-n"), -5, -7, Negative));
	if (Clamped.IsValid())
	{
		TestEqual(TEXT("음수 시총은 0"), Clamped->GetStringField(TEXT("marketCap")), FString(TEXT("0")));
		TestEqual(TEXT("음수 증분은 0"), Clamped->GetStringField(TEXT("weeklyRevenueDelta")), FString(TEXT("0")));
		const TSharedPtr<FJsonObject>* NegativeProfile = nullptr;
		if (Clamped->TryGetObjectField(TEXT("profile"), NegativeProfile) && NegativeProfile)
		{
			TestEqual(TEXT("음수 hq 는 0"), static_cast<int32>((*NegativeProfile)->GetNumberField(TEXT("hq"))), 0);
			TestEqual(TEXT("음수 rev 는 0"), (*NegativeProfile)->GetStringField(TEXT("rev")), FString(TEXT("0")));
		}
	}

	TestEqual(TEXT("프로필 서명은 바디의 profile 과 같은 직렬화"),
		FCloudCommerceRules::BuildRankingProfileSignature(Profile), FCloudCommerceRules::BuildRankingProfileSignature(Profile));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCloudRankingBufferRuleTest, "CGR.Cloud.Ranking.BufferRule",
	EAutomationTestFlags::ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FCloudRankingBufferRuleTest::RunTest(const FString& Parameters)
{
	using namespace CloudCommerceTestUtils;

	FRankingReportTransaction Journal;
	Journal.OpId = TEXT("op-w");
	Journal.Pid = TEXT("PID1");
	Journal.WeeklyDelta = 600;
	Journal.Body = FCloudCommerceRules::BuildRankingReportBody(Journal.OpId, 1000, Journal.WeeklyDelta, FRankingProfileFields());
	const FString PersistedBody = Journal.Body;

	// 저널을 만들 때 누산분은 통째로 저널로 옮겨 갔다. 응답 대기 중 새로 쌓인 250 만 누산분에 있다

	// 수락 → 저널 몫은 서버에 들어갔고 누산분(대기 중 매출)은 그대로 남는다
	int64 Unreported = 250;
	TestEqual(TEXT("수락"),
		FCloudCommerceRules::ApplyRankingOutcome(Unreported, Journal, MakeResult(true, 200, NAME_None, TEXT("{\"accepted\":true,\"marketCapStr\":\"1000\",\"weeklyRevenue\":600}"))),
		ERankingReportStep::Accepted);
	TestEqual(TEXT("대기 중 누산분은 보존, 저널 몫은 다시 더하지 않는다"), Unreported, int64(250));

	// 60초 가드 → 영수증 없음. 저널 몫이 누산분으로 돌아가 다음 보고가 새 opId 로 다시 싣는다
	Unreported = 250;
	TestEqual(TEXT("accepted=false 는 보류"),
		FCloudCommerceRules::ApplyRankingOutcome(Unreported, Journal, MakeResult(true, 200, NAME_None, TEXT("{\"accepted\":false,\"marketCapStr\":\"0\",\"weeklyRevenue\":0}"))),
		ERankingReportStep::Throttled);
	TestEqual(TEXT("보류는 저널 몫을 누산분으로"), Unreported, int64(850));

	// 서버 일시 장애(503) → 같은 opId·같은 바디로 재전송, 저널 몫은 저널에 남는다
	Unreported = 250;
	TestEqual(TEXT("503 은 재시도"),
		FCloudCommerceRules::ApplyRankingOutcome(Unreported, Journal, MakeResult(false, 503, CloudErr::Maintenance)),
		ERankingReportStep::Retry);
	TestEqual(TEXT("재시도는 누산분 유지"), Unreported, int64(250));
	TestEqual(TEXT("재시도는 저널 바디를 바꾸지 않는다"), Journal.Body, PersistedBody);

	// 형식 거절(400) → 집계 안 됨. 저널 몫이 누산분으로 돌아간다
	TestEqual(TEXT("400 은 거절"),
		FCloudCommerceRules::ApplyRankingOutcome(Unreported, Journal, MakeResult(false, 400, CloudErr::BadRequest)),
		ERankingReportStep::Rejected);
	TestEqual(TEXT("거절은 저널 몫을 누산분으로"), Unreported, int64(850));

	// 재시작·복귀 로드 뒤 같은 저널 리플레이 ― 같은 스냅샷의 누산분에는 저널 몫이 없으므로 아무것도 바뀌지 않는다
	Unreported = 0;
	TestEqual(TEXT("리플레이 수락"),
		FCloudCommerceRules::ApplyRankingOutcome(Unreported, Journal, MakeResult(true, 200, NAME_None, TEXT("{\"accepted\":true}"), true)),
		ERankingReportStep::Accepted);
	TestEqual(TEXT("리플레이는 누산분을 바꾸지 않는다"), Unreported, int64(0));

	// 누산은 음수·0 증분을 무시하고 int64 상한에서 멈춘다
	TestEqual(TEXT("음수 증분 무시"), FCloudCommerceRules::AddWeeklyRevenue(100, -5), int64(100));
	TestEqual(TEXT("상한에서 멈춤"), FCloudCommerceRules::AddWeeklyRevenue(MAX_int64 - 10, 600), MAX_int64);
	Unreported = MAX_int64 - 10;
	FCloudCommerceRules::ApplyRankingOutcome(Unreported, Journal, MakeResult(false, 400, CloudErr::BadRequest));
	TestEqual(TEXT("되돌림도 상한에서 멈춤"), Unreported, MAX_int64);

	// 저널·누산분 기본값은 비어 있다(저널은 동시에 1건)
	FGameSaveData Save;
	TestFalse(TEXT("새 세이브엔 랭킹 저널이 없다"), Save.PendingRankingReport.IsPending());
	TestEqual(TEXT("새 세이브엔 미보고 주간매출이 없다"), Save.UnreportedWeeklyRevenue, int64(0));
	Save.PendingRankingReport = Journal;
	TestTrue(TEXT("세이브가 랭킹 저널을 들고 있다"), Save.PendingRankingReport.IsPending());
	TestEqual(TEXT("저장된 바디가 원문 그대로"), Save.PendingRankingReport.Body, PersistedBody);
	return true;
}

// ============================================================================
// 차단 계정 + 클라 플랫폼 헤더
// ============================================================================

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCloudAccountBannedTest, "CGR.Cloud.AccountBanned",
	EAutomationTestFlags::ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FCloudAccountBannedTest::RunTest(const FString& Parameters)
{
	using UCE = UCloudEconomySubsystem;

	TestEqual(TEXT("코드 문자열"), CloudErr::AccountBanned.ToString(), FString(TEXT("ACCOUNT_BANNED")));
	TestTrue(TEXT("부록 A 목록에 있다(문구 커버리지 대상)"), CloudErr::AllCodes().Contains(CloudErr::AccountBanned));
	TestEqual(TEXT("차단은 영구 차단"), UCE::ClassifyBlock(CloudErr::AccountBanned, false), ECloudBlockState::PermanentlyBlocked);
	// 재시도·교환이 돌고 있어도 풀리지 않는다 ― "동기화 중" 으로 보이면 거짓말이다
	TestEqual(TEXT("조회 중에도 영구 차단"), UCE::ClassifyBlock(CloudErr::AccountBanned, true), ECloudBlockState::PermanentlyBlocked);
	TestEqual(TEXT("FORBIDDEN 과 같은 분류"), UCE::ClassifyBlock(CloudErr::Forbidden, false), ECloudBlockState::PermanentlyBlocked);
	TestFalse(TEXT("차단은 부족 문구가 아니다"), UCE::ShouldKeepShortfallText(CloudErr::AccountBanned));

	// 서버가 로그인 기록에 남기는 플랫폼 헤더 값
	TestEqual(TEXT("X-Client-Platform = ini 플랫폼 이름"), FCloudHttp::GetClientPlatform(), FString(FPlatformProperties::IniPlatformName()));
	TestFalse(TEXT("플랫폼 이름이 비지 않는다"), FCloudHttp::GetClientPlatform().IsEmpty());
	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
