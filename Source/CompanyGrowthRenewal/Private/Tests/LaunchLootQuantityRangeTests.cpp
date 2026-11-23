#include "Misc/AutomationTest.h"
#include "Manager/LaunchLootManagerSubsystem.h"
#include "Table/LaunchLootTable.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace
{
	FLaunchLootTable MakeLootQuantityRow(EItemType Item, int64 AmountMin, int64 AmountMax, int32 MinTier = 0, int32 Weight = 10)
	{
		FLaunchLootTable Row;
		Row.TableKey = TEXT("High");
		Row.ItemType = Item;
		Row.AmountMin = AmountMin;
		Row.AmountMax = AmountMax;
		Row.MinTier = MinTier;
		Row.Weight = Weight;
		return Row;
	}
}

// 본사 보상 카드의 「랜덤 보상」은 롤 1회가 아니라 지급 개수 범위를 보여 준다 ― 롤 수·후보·수량 칸이 RollLoot 와 같아야 한다.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FCGRLaunchLootQuantityRangeTest,
	"CGR.Launch.LootQuantityRange",
	EAutomationTestFlags::ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FCGRLaunchLootQuantityRangeTest::RunTest(const FString& Parameters)
{
	const FName High(TEXT("High"));
	const FName Low(TEXT("Low"));

	// 롤 수 = 기본(High 3, 그 밖 2) + 티어 보너스(Low 제외) + 추가 롤
	TestEqual(TEXT("High 티어1 = 3롤"), ULaunchLootManagerSubsystem::GetRollCount(High, 1), 3);
	TestEqual(TEXT("High 티어4 = 4롤"), ULaunchLootManagerSubsystem::GetRollCount(High, 4), 4);
	TestEqual(TEXT("High 티어7 = 5롤"), ULaunchLootManagerSubsystem::GetRollCount(High, 7), 5);
	TestEqual(TEXT("Low 는 티어 보너스가 없다"), ULaunchLootManagerSubsystem::GetRollCount(Low, 7), 2);
	TestEqual(TEXT("추가 롤을 더한다"), ULaunchLootManagerSubsystem::GetRollCount(High, 1, 2), 5);

	// DT_LaunchLoot High 와 같은 모양 ― 1개짜리 행들 + 2개 뭉치 행 1개, 티어 게이트 행
	TArray<FLaunchLootTable> Entries;
	Entries.Add(MakeLootQuantityRow(EItemType::BuildingTraitTicketNormal, 1, 1));
	Entries.Add(MakeLootQuantityRow(EItemType::RecruitTicketNormal, 1, 1));
	Entries.Add(MakeLootQuantityRow(EItemType::RecruitTicketNormal, 2, 2));
	Entries.Add(MakeLootQuantityRow(EItemType::RecruitTicketPremium, 5, 5, /*MinTier=*/7));

	int64 Min = 0;
	int64 Max = 0;
	TestTrue(TEXT("티어1 범위 계산"), ULaunchLootManagerSubsystem::ComputeItemQuantityRange(Entries, High, 1, 0, Min, Max));
	TestEqual(TEXT("티어1 최소 = 3롤 × 1개"), Min, 3LL);
	TestEqual(TEXT("티어1 최대 = 3롤 × 뭉치 2개"), Max, 6LL);

	TestTrue(TEXT("티어7 범위 계산"), ULaunchLootManagerSubsystem::ComputeItemQuantityRange(Entries, High, 7, 0, Min, Max));
	TestEqual(TEXT("티어7 최소 = 5롤 × 1개"), Min, 5LL);
	TestEqual(TEXT("티어7 최대 = 5롤 × 티어 게이트가 열린 5개 행"), Max, 25LL);

	// 가중치 0 행은 후보가 아니다(롤과 같은 판정)
	TArray<FLaunchLootTable> ZeroWeight;
	ZeroWeight.Add(MakeLootQuantityRow(EItemType::RecruitTicketNormal, 1, 1));
	ZeroWeight.Add(MakeLootQuantityRow(EItemType::RecruitTicketNormal, 9, 9, 0, /*Weight=*/0));
	TestTrue(TEXT("가중치 0 행 제외"), ULaunchLootManagerSubsystem::ComputeItemQuantityRange(ZeroWeight, High, 1, 0, Min, Max));
	TestEqual(TEXT("가중치 0 행의 수량은 최대에 들지 않는다"), Max, 3LL);

	// 범위가 뒤집힌 행은 롤처럼 하한으로 모은다
	TArray<FLaunchLootTable> Reversed;
	Reversed.Add(MakeLootQuantityRow(EItemType::RecruitTicketNormal, 2, 1));
	TestTrue(TEXT("뒤집힌 범위 계산"), ULaunchLootManagerSubsystem::ComputeItemQuantityRange(Reversed, High, 1, 0, Min, Max));
	TestEqual(TEXT("뒤집힌 범위 = 하한 고정"), Min, Max);

	// 개수로 셀 수 없는 후보가 섞이면 범위를 내지 않는다
	TArray<FLaunchLootTable> WithResource = Entries;
	FLaunchLootTable MoneyRow = MakeLootQuantityRow(EItemType::None, 1000, 2000);
	MoneyRow.ResourceType = EResourceType::Money;
	WithResource.Add(MoneyRow);
	TestFalse(TEXT("재화 행이 섞이면 개수 범위 없음"), ULaunchLootManagerSubsystem::ComputeItemQuantityRange(WithResource, High, 1, 0, Min, Max));

	TestFalse(TEXT("후보가 없으면 범위 없음"),
		ULaunchLootManagerSubsystem::ComputeItemQuantityRange(TArray<FLaunchLootTable>(), High, 1, 0, Min, Max));
	return true;
}

#endif
