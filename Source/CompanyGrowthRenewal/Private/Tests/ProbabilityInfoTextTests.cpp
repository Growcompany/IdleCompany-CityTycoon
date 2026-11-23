#include "Misc/AutomationTest.h"
#include "UI/Element/ProbabilityInfo/ProbabilityGradeCellWidget.h"
#include "UI/Element/ProbabilityInfo/ProbabilityItemRowWidget.h"
#include "UI/Element/ProbabilityInfo/ProbabilityPityRowWidget.h"

#if WITH_DEV_AUTOMATION_TESTS

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCGRProbabilityInfoCellSubLineTest,
	"CGR.UI.ProbabilityInfo.CellSubLine",
	EAutomationTestFlags::ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FCGRProbabilityInfoCellSubLineTest::RunTest(const FString& Parameters)
{
	auto MakeCell = [](float Percent, float Base, float Next)
	{
		FProbabilityGradeCell Cell;
		Cell.Percent = Percent;
		Cell.BasePercent = Base;
		Cell.NextPullPercent = Next;
		return Cell;
	};
	struct FSubLineCase
	{
		const TCHAR* What;
		FProbabilityGradeCell Cell;
		const TCHAR* ExpectedSub;
		const TCHAR* ExpectedUp;
	};
	const FSubLineCase Cases[] = {
		{ TEXT("보정 없음"), MakeCell(40.f, -1.f, -1.f), TEXT(""), TEXT("") },
		{ TEXT("다음 1회가 다름"), MakeCell(2.f, -1.f, 12.5f), TEXT("다음 1회 12.5%"), TEXT("") },
		{ TEXT("다음 1회가 반올림하면 같음"), MakeCell(10.f, -1.f, 10.01f), TEXT(""), TEXT("") },
		{ TEXT("다음 1회가 우선"), MakeCell(25.25f, 25.f, 30.f), TEXT("다음 1회 30%"), TEXT("") },
		{ TEXT("기본보다 오름"), MakeCell(25.25f, 25.f, -1.f), TEXT("기본 25%"), TEXT("▲0.25") },
		{ TEXT("기본보다 내림"), MakeCell(62.6f, 63.f, -1.f), TEXT("기본 63%"), TEXT("") },
		{ TEXT("기본과 같음"), MakeCell(11.f, 11.f, -1.f), TEXT(""), TEXT("") },
		{ TEXT("0% 등급, 기본 0"), MakeCell(0.f, 0.f, -1.f), TEXT(""), TEXT("") },
	};
	for (const FSubLineCase& Case : Cases)
	{
		FText Sub;
		FText Up;
		UProbabilityGradeCellWidget::BuildSubLine(Case.Cell, Sub, Up);
		TestEqual(FString::Printf(TEXT("%s ― 아래 줄"), Case.What), Sub.ToString(), FString(Case.ExpectedSub));
		TestEqual(FString::Printf(TEXT("%s ― ▲"), Case.What), Up.ToString(), FString(Case.ExpectedUp));
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCGRProbabilityInfoItemTextTest,
	"CGR.UI.ProbabilityInfo.ItemText",
	EAutomationTestFlags::ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FCGRProbabilityInfoItemTextTest::RunTest(const FString& Parameters)
{
	FProbabilityItem Plain;
	Plain.Name = FText::FromString(TEXT("풀잎 모자"));
	Plain.Percent = 0.1f;
	TestEqual(TEXT("보통 행 이름"), UProbabilityItemRowWidget::BuildNameText(Plain).ToString(), FString(TEXT("풀잎 모자")));
	TestEqual(TEXT("보통 행 %"), UProbabilityItemRowWidget::BuildPercentText(Plain).ToString(), FString(TEXT("0.1%")));

	FProbabilityItem More;
	More.MoreCount = 23;
	More.Percent = 1.25f;
	TestEqual(TEXT("요약 행 이름"), UProbabilityItemRowWidget::BuildNameText(More).ToString(), FString(TEXT("외 23종")));
	TestEqual(TEXT("요약 행 %"), UProbabilityItemRowWidget::BuildPercentText(More).ToString(), FString(TEXT("각 1.25%")));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCGRProbabilityInfoPityFillTest,
	"CGR.UI.ProbabilityInfo.PityFill",
	EAutomationTestFlags::ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FCGRProbabilityInfoPityFillTest::RunTest(const FString& Parameters)
{
	FProbabilityPity Pity;
	Pity.Current = 12;
	Pity.Max = 60;
	TestEqual(TEXT("12 / 60"), UProbabilityPityRowWidget::GetFillFraction(Pity), 0.2f, KINDA_SMALL_NUMBER);
	Pity.Max = 0;
	TestEqual(TEXT("최대 0 은 빈 막대"), UProbabilityPityRowWidget::GetFillFraction(Pity), 0.f);
	Pity.Current = 90;
	Pity.Max = 80;
	TestEqual(TEXT("넘친 카운터는 가득"), UProbabilityPityRowWidget::GetFillFraction(Pity), 1.f);
	return true;
}

#endif
