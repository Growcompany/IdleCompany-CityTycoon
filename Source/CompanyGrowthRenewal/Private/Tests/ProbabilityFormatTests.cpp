#include "Misc/AutomationTest.h"
#include "Global/GlobalUtilFunctions.h"

#if WITH_DEV_AUTOMATION_TESTS

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCGRProbabilityFormatTest,
	"CGR.UI.ProbabilityFormat",
	EAutomationTestFlags::ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FCGRProbabilityFormatTest::RunTest(const FString& Parameters)
{
	struct FProbabilityFormatCase
	{
		float Percent;
		const TCHAR* Expected;
	};
	const FProbabilityFormatCase Cases[] = {
		{ 62.6f, TEXT("62.6%") },
		{ 25.25f, TEXT("25.3%") },
		{ 45.f, TEXT("45%") },
		{ 11.1f, TEXT("11.1%") },
		{ 1.05f, TEXT("1.05%") },
		{ 7.317f, TEXT("7.32%") },
		{ 0.5294f, TEXT("0.529%") },
		{ 0.1f, TEXT("0.1%") },
		{ 0.05f, TEXT("0.05%") },
		{ 0.f, TEXT("―") },
		{ -1.f, TEXT("―") },
		{ 100.f, TEXT("100%") },
	};
	for (const FProbabilityFormatCase& Case : Cases)
	{
		TestEqual(FString::Printf(TEXT("확률 %g 표기"), Case.Percent),
			UGlobalUtilFunctions::FormatProbabilityPercent(Case.Percent).ToString(), FString(Case.Expected));
	}

	TestEqual(TEXT("숫자부만 62.6"), UGlobalUtilFunctions::FormatProbabilityNumber(62.6f), FString(TEXT("62.6")));
	return true;
}

#endif
