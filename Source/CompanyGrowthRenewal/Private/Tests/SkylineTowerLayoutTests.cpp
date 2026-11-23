#include "Entity/Skyline/SkylineTowerLayout.h"
#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FCGRSkylineTowerLayoutTest,
	"CGR.SideContent.Skyline.TowerLayout",
	EAutomationTestFlags::ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FCGRSkylineTowerLayoutTest::RunTest(const FString& Parameters)
{
	constexpr float H = 220.0f;
	constexpr float Setback = 0.047f;

	TestEqual(TEXT("1층 가운데 = 0.5H"), FSkylineTowerLayout::FloorZ(1, H), 0.5f * H);
	TestEqual(TEXT("100층 가운데 = 99.5H"), FSkylineTowerLayout::FloorZ(100, H), 99.5f * H);
	TestEqual(TEXT("1층 바닥 = 0"), FSkylineTowerLayout::FloorBaseZ(1, H), 0.0f);
	TestEqual(TEXT("11층 바닥 = 10H"), FSkylineTowerLayout::FloorBaseZ(11, H), 10.0f * H);

	TestEqual(TEXT("1층 섹션 배율 = 1"), FSkylineTowerLayout::SectionScale(1, Setback), 1.0f);
	TestEqual(TEXT("10층까지 같은 섹션"), FSkylineTowerLayout::SectionScale(10, Setback), 1.0f);
	TestEqual(TEXT("11층 = 1 - 셋백"), FSkylineTowerLayout::SectionScale(11, Setback), 1.0f - Setback);
	TestTrue(TEXT("100층 = 9섹션 축소"),
		FMath::IsNearlyEqual(FSkylineTowerLayout::SectionScale(100, Setback), 1.0f - 9.0f * Setback, KINDA_SMALL_NUMBER));
	TestEqual(TEXT("셋백 0 이면 끝까지 1"), FSkylineTowerLayout::SectionScale(100, 0.0f), 1.0f);
	TestTrue(TEXT("과한 셋백도 폭이 0 이하로 안 감"), FSkylineTowerLayout::SectionScale(100, 0.5f) > 0.0f);

	TestTrue(TEXT("10층 = 띠 층"), FSkylineTowerLayout::IsBandFloor(10));
	TestFalse(TEXT("11층 = 띠 아님"), FSkylineTowerLayout::IsBandFloor(11));
	TestTrue(TEXT("100층 = 띠 층"), FSkylineTowerLayout::IsBandFloor(100));
	TestFalse(TEXT("0층 = 띠 아님"), FSkylineTowerLayout::IsBandFloor(0));

	TArray<int32> Lit;
	TArray<int32> Dark;
	FSkylineTowerLayout::SplitLit(37, 100, Lit, Dark);
	TestEqual(TEXT("37층 켜짐 개수"), Lit.Num(), 37);
	TestEqual(TEXT("63층 꺼짐 개수"), Dark.Num(), 63);
	if (Lit.Num() == 37 && Dark.Num() == 63)
	{
		TestEqual(TEXT("켜진 첫 인덱스 0"), Lit[0], 0);
		TestEqual(TEXT("켜진 끝 인덱스 36"), Lit.Last(), 36);
		TestEqual(TEXT("꺼진 첫 인덱스 37"), Dark[0], 37);
		TestEqual(TEXT("꺼진 끝 인덱스 99"), Dark.Last(), 99);
	}

	FSkylineTowerLayout::SplitLit(-3, 100, Lit, Dark);
	TestEqual(TEXT("음수 = 전부 꺼짐"), Dark.Num(), 100);
	TestEqual(TEXT("음수 = 켜짐 없음"), Lit.Num(), 0);
	FSkylineTowerLayout::SplitLit(150, 100, Lit, Dark);
	TestEqual(TEXT("초과 = 전부 켜짐"), Lit.Num(), 100);
	TestEqual(TEXT("초과 = 꺼짐 없음"), Dark.Num(), 0);

	return true;
}

#endif
