#include "Misc/AutomationTest.h"
#include "CommonTextBlock.h"
#include "Global/GlobalUtilFunctions.h"
#include "UI/Element/Common/ResourceWidget.h"

#if WITH_DEV_AUTOMATION_TESTS

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCGROwnedFundsAmountTest,
	"CGR.FundsDisplay.OwnedAmountContract",
	EAutomationTestFlags::ApplicationContextMask | EAutomationTestFlags::ProductFilter)

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCGRResourceWidgetOwnedFundsTest,
	"CGR.FundsDisplay.OwnedResourceWidget",
	EAutomationTestFlags::ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FCGROwnedFundsAmountTest::RunTest(const FString& Parameters)
{
	struct FSample
	{
		int64 Value;
		const TCHAR* Expected;
	};
	const FSample Samples[] = {
		{ 10000, TEXT("1만") },
		{ 571200, TEXT("57.1만") },
		{ 571999, TEXT("57.1만") },
		{ 99999999, TEXT("9990만") },
		{ 100000000, TEXT("1억") },
		{ 134422342, TEXT("1.34억") },
		{ 1234567890123, TEXT("1.23조") },
		{ MAX_int64, TEXT("922경") },
		{ MIN_int64, TEXT("-922경") }
	};
	for (const FSample& Sample : Samples)
	{
		TestEqual(FString::Printf(TEXT("보유 %lld"), Sample.Value),
			UGlobalUtilFunctions::FormatFundsAmount(Sample.Value).ToString(), FString(Sample.Expected));
	}
	for (const int64 SmallValue : { int64(0), int64(9999) })
	{
		TestEqual(TEXT("만 미만은 원래 수치"),
			UGlobalUtilFunctions::FormatFundsAmount(SmallValue).ToString(), FText::AsNumber(SmallValue).ToString());
	}
	TestEqual(TEXT("정확 금액은 축약하지 않는다"),
		UGlobalUtilFunctions::FormatExactNumber(571200).ToString(), FText::AsNumber(int64(571200)).ToString());
	return true;
}

bool FCGRResourceWidgetOwnedFundsTest::RunTest(const FString& Parameters)
{
	UResourceWidget* MoneyChip = NewObject<UResourceWidget>(GetTransientPackage(), NAME_None, RF_Transient);
	UCommonTextBlock* AmountText = NewObject<UCommonTextBlock>(MoneyChip, NAME_None, RF_Transient);
	MoneyChip->ResourceAmountText = AmountText;
	MoneyChip->ResourceType = EResourceType::Money;
	MoneyChip->AmountDetail = EAmountDetail::FitToWidth;
	MoneyChip->AmountRoundMode = ENumberRoundMode::Ceil;
	MoneyChip->SetValueSilent(571200);
	TestEqual(TEXT("비용은 기존 올림 유지"), AmountText->GetText().ToString(), FString(TEXT("57.2만")));

	MoneyChip->SetOwnedValue(571200);
	TestEqual(TEXT("동일 값도 보유 표시로 즉시 갱신"), AmountText->GetText().ToString(), FString(TEXT("57.1만")));
	MoneyChip->SetValueSilent(571999);
	TestEqual(TEXT("무음 갱신도 보유 버림 유지"), AmountText->GetText().ToString(), FString(TEXT("57.1만")));
	MoneyChip->SetValue(100000000);
	TestEqual(TEXT("일반 갱신도 보유 단위 유지"), AmountText->GetText().ToString(), FString(TEXT("1억")));
	MoneyChip->SetAmountStyleOverride(FLinearColor::Transparent, TEXT("+"));
	MoneyChip->SetValueSilent(571200);
	TestEqual(TEXT("지정한 앞글자 유지"), AmountText->GetText().ToString(), FString(TEXT("+57.1만")));
	MoneyChip->SetLabelOverride(FText::FromString(TEXT("무료")));
	TestEqual(TEXT("문구 지정 우선"), AmountText->GetText().ToString(), FString(TEXT("무료")));
	MoneyChip->SetLabelOverride(FText::GetEmpty());
	MoneyChip->SetValueWithMax(571200, 800000);
	TestEqual(TEXT("분수 표시 유지"), AmountText->GetText().ToString(), FString(TEXT("57.2만/80만")));

	UResourceWidget* MarketCapChip = NewObject<UResourceWidget>(GetTransientPackage(), NAME_None, RF_Transient);
	UCommonTextBlock* MarketCapText = NewObject<UCommonTextBlock>(MarketCapChip, NAME_None, RF_Transient);
	MarketCapChip->ResourceAmountText = MarketCapText;
	MarketCapChip->ResourceType = EResourceType::MarketCap;
	MarketCapChip->AmountRoundMode = ENumberRoundMode::Ceil;
	MarketCapChip->SetOwnedValue(571200);
	TestEqual(TEXT("시총의 기존 표시 정책 유지"), MarketCapText->GetText().ToString(), FString(TEXT("57.2만")));
	return true;
}

#endif
