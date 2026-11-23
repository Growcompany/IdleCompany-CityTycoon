#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "UI/Element/Gacha/GachaPullLabels.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCGRGachaPullActionLabelTest,
	"CGR.Gacha.PullLabels.Action",
	EAutomationTestFlags::ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FCGRGachaPullActionLabelTest::RunTest(const FString& Parameters)
{
	TestEqual(TEXT("1회 행동"), GachaPullLabels::ActionText(1).ToString(), FString(TEXT("1회 뽑기")));
	TestEqual(TEXT("10회 행동"), GachaPullLabels::ActionText(10).ToString(), FString(TEXT("10회 뽑기")));
	TestEqual(TEXT("30회 행동"), GachaPullLabels::ActionText(30).ToString(), FString(TEXT("30회 뽑기")));
	for (const int32 PullCount : {1, 10, 30})
	{
		TestEqual(TEXT("응답 대기는 행동보다 우선"), GachaPullLabels::ActionText(PullCount, true).ToString(),
			FString(TEXT("처리 중입니다")));
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCGRGachaPullOwnedLabelTest,
	"CGR.Gacha.PullLabels.Owned",
	EAutomationTestFlags::ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FCGRGachaPullOwnedLabelTest::RunTest(const FString& Parameters)
{
	TestEqual(TEXT("보유 없음"), GachaPullLabels::OwnedText(0, 1).ToString(), FString(TEXT("보유 0/1")));
	TestEqual(TEXT("보유와 횟수 분리"), GachaPullLabels::OwnedText(1, 10).ToString(), FString(TEXT("보유 1/10")));
	TestEqual(TEXT("충분해도 보유 줄 유지"), GachaPullLabels::OwnedText(10, 10).ToString(), FString(TEXT("보유 10/10")));
	TestEqual(TEXT("실제 보유량을 필요량에 맞춰 자르지 않음"), GachaPullLabels::OwnedText(31, 30).ToString(),
		FString(TEXT("보유 31/30")));
	TestEqual(TEXT("큰 보유량은 기존 숫자 서식 유지"), GachaPullLabels::OwnedText(1234, 30).ToString(),
		FString::Printf(TEXT("보유 %s/30"), *FText::AsNumber(1234).ToString()));
	return true;
}

#endif
