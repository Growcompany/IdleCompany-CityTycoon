#include "Misc/AutomationTest.h"
#include "Utils/GachaOddsMath.h"
#include "Manager/BuildingTraitManagerSubsystem.h"
#include "Manager/BuildingSkinManagerSubsystem.h"
#include "Manager/TableManagerSubsystem.h"
#include "Manager/ItemInventoryManager.h"
#include "Data/GachaRecruitmentData.h"
#include "Enum/LootBoxRarity.h"
#include "Engine/GameInstance.h"
#include "HAL/PlatformTime.h"
#include "Table/GachaOddsTable.h"
#include "Tests/GachaOddsTestTables.h"
#include "UObject/StrongObjectPtr.h"

#if WITH_DEV_AUTOMATION_TESTS

// BuildingTraitManagerSubsystem.h · BuildingSkinManagerSubsystem.h 의 friend(이름 고정)
struct FGachaOddsMathTestAccessor
{
	// 서브시스템 컬렉션이 없는 GameInstance 라 GetSubsystem 이 비어 있다 ― 캐시 포인터를 직접 꽂는다
	static void Wire(UBuildingTraitManagerSubsystem& Trait, UTableManagerSubsystem* Tables) { Trait.TableManager = Tables; }
	static void Wire(UBuildingSkinManagerSubsystem& Skin, UTableManagerSubsystem* Tables) { Skin.TableManager = Tables; }
	static void Wire(UBuildingTraitManagerSubsystem& Trait, UTableManagerSubsystem* Tables, UItemInventoryManager* Items)
	{
		Trait.TableManager = Tables;
		Trait.ItemInventoryManager = Items;
	}
	static void Wire(UBuildingSkinManagerSubsystem& Skin, UTableManagerSubsystem* Tables, UItemInventoryManager* Items)
	{
		Skin.TableManager = Tables;
		Skin.ItemInventoryManager = Items;
	}

	static void SetNormalPity(UBuildingTraitManagerSubsystem& Trait, int32 SinceEpic, int32 SinceLegendary)
	{
		Trait.Inventory.GachaData.NormalPity.PullsSinceLastEpic = SinceEpic;
		Trait.Inventory.GachaData.NormalPity.PullsSinceLastLegendary = SinceLegendary;
	}

	static void SetNormalPity(UBuildingSkinManagerSubsystem& Skin, int32 SinceEpic, int32 SinceLegendary)
	{
		Skin.Inventory.GachaData.NormalPity.PullsSinceLastEpic = SinceEpic;
		Skin.Inventory.GachaData.NormalPity.PullsSinceLastLegendary = SinceLegendary;
	}

	static bool Roll(UBuildingTraitManagerSubsystem& Trait, bool bAdvanced, ELootBoxRarity& OutRarity, bool& bOutPityGuaranteed)
	{
		return Trait.RollGachaRarity(bAdvanced, OutRarity, bOutPityGuaranteed);
	}

	static bool Roll(UBuildingSkinManagerSubsystem& Skin, bool bAdvanced, ELootBoxRarity& OutRarity, bool& bOutPityGuaranteed)
	{
		return Skin.RollGachaRarity(bAdvanced, OutRarity, bOutPityGuaranteed);
	}
};

namespace GachaOddsMathTestUtils
{
	float PercentOf(const TArray<FGachaRarityChance>& Rows, ELootBoxRarity Rarity)
	{
		const FGachaRarityChance* Row = Rows.FindByPredicate([Rarity](const FGachaRarityChance& Chance) { return Chance.Rarity == Rarity; });
		return Row ? Row->Percent : 0.f;
	}

	float SumOf(const TArray<FGachaRarityChance>& Rows)
	{
		float Total = 0.f;
		for (const FGachaRarityChance& Row : Rows) Total += Row.Percent;
		return Total;
	}

	// spec 2026-10-23 §3.2 일반 뽑기권
	FGachaRarityOddsRow NormalOdds()
	{
		FGachaRarityOddsRow Row;
		Row.Common = 55.f; Row.Unusual = 28.f; Row.Rare = 13.f; Row.Epic = 3.5f; Row.Legendary = 0.5f;
		return Row;
	}

	// spec 2026-10-23 §3.2 고급 뽑기권
	FGachaRarityOddsRow AdvancedOdds()
	{
		FGachaRarityOddsRow Row;
		Row.Common = 0.f; Row.Unusual = 40.f; Row.Rare = 45.f; Row.Epic = 13.5f; Row.Legendary = 1.5f;
		return Row;
	}

	FGachaPityRuleRow PityRule()
	{
		FGachaPityRuleRow Rule;
		Rule.SoftPityStart = 50;
		Rule.SoftPityBonusPerPull = 2.f;
		Rule.HardPity = 80;
		Rule.GrandPity = 200;
		return Rule;
	}

	void ExpectTable(FAutomationTestBase& Test, const FString& Label, const TArray<FGachaRarityChance>& Rows,
		const TArray<TPair<ELootBoxRarity, float>>& Expected)
	{
		Test.TestEqual(*FString::Printf(TEXT("%s 행 수(0%% 등급 제외)"), *Label), Rows.Num(), Expected.Num());
		for (const TPair<ELootBoxRarity, float>& Pair : Expected)
		{
			Test.TestEqual(*FString::Printf(TEXT("%s %s"), *Label, *FLootBoxRarityUtility::GetKoreanName(Pair.Key)),
				PercentOf(Rows, Pair.Key), Pair.Value, 0.001f);
		}
		Test.TestEqual(*FString::Printf(TEXT("%s 합 100"), *Label), SumOf(Rows), 100.f, 0.001f);
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FCGRGachaOddsMathBelowSoftTest,
	"CGR.Gacha.OddsMath.BelowSoft",
	EAutomationTestFlags::ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FCGRGachaOddsMathBelowSoftTest::RunTest(const FString& Parameters)
{
	using namespace GachaOddsMathTestUtils;
	const TArray<FGachaRarityChance> Rows = GachaOddsMath::BuildEpicPityNextTable(NormalOdds(), PityRule(), 49, 49);
	ExpectTable(*this, TEXT("일반 49회째"), Rows, {
		{ ELootBoxRarity::Common, 55.f }, { ELootBoxRarity::Unusual, 28.f }, { ELootBoxRarity::Rare, 13.f },
		{ ELootBoxRarity::Epic, 3.5f }, { ELootBoxRarity::Legendary, 0.5f } });
	TestTrue(TEXT("첫 행 = 일반(순서 일반 → 레전드)"), Rows.Num() > 0 && Rows[0].Rarity == ELootBoxRarity::Common);
	TestFalse(TEXT("49회째는 천장 보장 아님"), GachaOddsMath::IsEpicPityGuaranteed(PityRule(), 49, 49));

	const TArray<FGachaRarityChance> Advanced = GachaOddsMath::ToChanceArray(AdvancedOdds());
	TestEqual(TEXT("고급 기본표는 일반 0% 행을 뺀다"), Advanced.Num(), 4);
	TestEqual(TEXT("고급 기본표 첫 행 = 고급"), Advanced.Num() > 0 ? Advanced[0].Rarity : ELootBoxRarity::Mythic, ELootBoxRarity::Unusual);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FCGRGachaOddsMathSoftFirstPullTest,
	"CGR.Gacha.OddsMath.SoftFirstPull",
	EAutomationTestFlags::ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FCGRGachaOddsMathSoftFirstPullTest::RunTest(const FString& Parameters)
{
	using namespace GachaOddsMathTestUtils;
	ExpectTable(*this, TEXT("일반 50회째"), GachaOddsMath::BuildEpicPityNextTable(NormalOdds(), PityRule(), 50, 50), {
		{ ELootBoxRarity::Common, 53.f }, { ELootBoxRarity::Unusual, 28.f }, { ELootBoxRarity::Rare, 13.f },
		{ ELootBoxRarity::Epic, 5.5f }, { ELootBoxRarity::Legendary, 0.5f } });
	TestFalse(TEXT("소프트 구간은 천장 보장 아님"), GachaOddsMath::IsEpicPityGuaranteed(PityRule(), 50, 50));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FCGRGachaOddsMathSoftDrainsCommonFirstTest,
	"CGR.Gacha.OddsMath.SoftDrainsCommonFirst",
	EAutomationTestFlags::ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FCGRGachaOddsMathSoftDrainsCommonFirstTest::RunTest(const FString& Parameters)
{
	using namespace GachaOddsMathTestUtils;
	// 고급 표는 일반이 0 이라 보정 +22 가 고급에서 깎인다
	ExpectTable(*this, TEXT("고급 60회째"), GachaOddsMath::BuildEpicPityNextTable(AdvancedOdds(), PityRule(), 60, 60), {
		{ ELootBoxRarity::Unusual, 18.f }, { ELootBoxRarity::Rare, 45.f },
		{ ELootBoxRarity::Epic, 35.5f }, { ELootBoxRarity::Legendary, 1.5f } });
	// 일반 79회째: +60 이 일반 55 를 모두 깎고 고급에서 5 를 더 깎는다
	ExpectTable(*this, TEXT("일반 79회째"), GachaOddsMath::BuildEpicPityNextTable(NormalOdds(), PityRule(), 79, 79), {
		{ ELootBoxRarity::Unusual, 23.f }, { ELootBoxRarity::Rare, 13.f },
		{ ELootBoxRarity::Epic, 63.5f }, { ELootBoxRarity::Legendary, 0.5f } });
	return true;
}

// 채용 소프트 천장도 같은 함수 ― 레전드 대상이면 에픽까지 아래 등급에서 깎고, 표에 없던 대상 칸은 순서 자리에 넣는다
IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FCGRGachaOddsMathShiftToLegendaryTest,
	"CGR.Gacha.OddsMath.ShiftToLegendary",
	EAutomationTestFlags::ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FCGRGachaOddsMathShiftToLegendaryTest::RunTest(const FString& Parameters)
{
	using namespace GachaOddsMathTestUtils;
	// 일반 뽑기권 표 + 레전드 +90: 일반 55 → 고급 28 → 레어 7 순으로 깎는다
	TArray<FGachaRarityChance> Rows = GachaOddsMath::ToChanceArray(NormalOdds());
	GachaOddsMath::ShiftPercentToRarity(Rows, ELootBoxRarity::Legendary, 90.f);
	ExpectTable(*this, TEXT("레전드 +90"), Rows, {
		{ ELootBoxRarity::Rare, 6.f }, { ELootBoxRarity::Epic, 3.5f }, { ELootBoxRarity::Legendary, 90.5f } });
	TestTrue(TEXT("레전드 +90 마지막 행 = 레전드"), Rows.Num() > 0 && Rows.Last().Rarity == ELootBoxRarity::Legendary);

	// 아래 등급을 다 깎아도 모자라면 있는 만큼만 옮긴다(합 100 유지)
	TArray<FGachaRarityChance> Drained = GachaOddsMath::ToChanceArray(AdvancedOdds());
	GachaOddsMath::ShiftPercentToRarity(Drained, ELootBoxRarity::Legendary, 150.f);
	ExpectTable(*this, TEXT("레전드 +150"), Drained, { { ELootBoxRarity::Legendary, 100.f } });

	// 대상 칸이 없던 표: 에픽 0 인 표에 에픽 +2 → 레어와 레전드 사이에 들어간다
	FGachaRarityOddsRow NoEpic;
	NoEpic.Common = 60.f; NoEpic.Unusual = 30.f; NoEpic.Rare = 9.f; NoEpic.Epic = 0.f; NoEpic.Legendary = 1.f;
	TArray<FGachaRarityChance> Inserted = GachaOddsMath::ToChanceArray(NoEpic);
	GachaOddsMath::ShiftPercentToRarity(Inserted, ELootBoxRarity::Epic, 2.f);
	ExpectTable(*this, TEXT("에픽 칸 추가"), Inserted, {
		{ ELootBoxRarity::Common, 58.f }, { ELootBoxRarity::Unusual, 30.f }, { ELootBoxRarity::Rare, 9.f },
		{ ELootBoxRarity::Epic, 2.f }, { ELootBoxRarity::Legendary, 1.f } });
	TestTrue(TEXT("에픽 칸은 레어 다음 자리"), Inserted.IsValidIndex(3) && Inserted[3].Rarity == ELootBoxRarity::Epic);

	// 보정 0 이하는 표를 그대로 둔다
	TArray<FGachaRarityChance> Untouched = GachaOddsMath::ToChanceArray(NormalOdds());
	GachaOddsMath::ShiftPercentToRarity(Untouched, ELootBoxRarity::Legendary, 0.f);
	TestEqual(TEXT("보정 0 = 레전드 그대로"), PercentOf(Untouched, ELootBoxRarity::Legendary), 0.5f, 0.0001f);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FCGRGachaOddsMathHardEpicOrBetterTest,
	"CGR.Gacha.OddsMath.HardEpicOrBetter",
	EAutomationTestFlags::ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FCGRGachaOddsMathHardEpicOrBetterTest::RunTest(const FString& Parameters)
{
	using namespace GachaOddsMathTestUtils;
	ExpectTable(*this, TEXT("일반 80회째"), GachaOddsMath::BuildEpicPityNextTable(NormalOdds(), PityRule(), 80, 80), {
		{ ELootBoxRarity::Epic, 99.5f }, { ELootBoxRarity::Legendary, 0.5f } });
	ExpectTable(*this, TEXT("고급 80회째"), GachaOddsMath::BuildEpicPityNextTable(AdvancedOdds(), PityRule(), 80, 80), {
		{ ELootBoxRarity::Epic, 98.5f }, { ELootBoxRarity::Legendary, 1.5f } });
	TestTrue(TEXT("80회째 = 천장 보장"), GachaOddsMath::IsEpicPityGuaranteed(PityRule(), 80, 80));
	TestFalse(TEXT("79회째 = 천장 보장 아님"), GachaOddsMath::IsEpicPityGuaranteed(PityRule(), 79, 79));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FCGRGachaOddsMathGrandLegendaryTest,
	"CGR.Gacha.OddsMath.GrandLegendary",
	EAutomationTestFlags::ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FCGRGachaOddsMathGrandLegendaryTest::RunTest(const FString& Parameters)
{
	using namespace GachaOddsMathTestUtils;
	ExpectTable(*this, TEXT("레전드 200회째"), GachaOddsMath::BuildEpicPityNextTable(NormalOdds(), PityRule(), 1, 200), {
		{ ELootBoxRarity::Legendary, 100.f } });
	ExpectTable(*this, TEXT("하드와 겹친 200회째"), GachaOddsMath::BuildEpicPityNextTable(AdvancedOdds(), PityRule(), 80, 200), {
		{ ELootBoxRarity::Legendary, 100.f } });
	TestTrue(TEXT("200회째 = 천장 보장"), GachaOddsMath::IsEpicPityGuaranteed(PityRule(), 1, 200));
	TestEqual(TEXT("199회째는 기본표"), GachaOddsMath::BuildEpicPityNextTable(NormalOdds(), PityRule(), 1, 199).Num(), 5);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FCGRGachaOddsMathRollFromTableEdgesTest,
	"CGR.Gacha.OddsMath.RollFromTableEdges",
	EAutomationTestFlags::ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FCGRGachaOddsMathRollFromTableEdgesTest::RunTest(const FString& Parameters)
{
	using namespace GachaOddsMathTestUtils;
	const TArray<FGachaRarityChance> Normal = GachaOddsMath::ToChanceArray(NormalOdds());
	TestEqual(TEXT("Roll 0 → 첫 행(일반)"), GachaOddsMath::RollFromTable(Normal, 0.f), ELootBoxRarity::Common);
	TestEqual(TEXT("Roll 0.9999999 → 마지막 행(레전드)"), GachaOddsMath::RollFromTable(Normal, 0.9999999f), ELootBoxRarity::Legendary);
	TestEqual(TEXT("Roll 1.0 → 마지막 행(레전드)"), GachaOddsMath::RollFromTable(Normal, 1.f), ELootBoxRarity::Legendary);
	TestEqual(TEXT("Roll 0.55 → 고급(누적 경계는 다음 행)"), GachaOddsMath::RollFromTable(Normal, 0.55f), ELootBoxRarity::Unusual);

	const TArray<FGachaRarityChance> Advanced = GachaOddsMath::ToChanceArray(AdvancedOdds());
	TestEqual(TEXT("고급 표 Roll 0 → 첫 행(고급)"), GachaOddsMath::RollFromTable(Advanced, 0.f), ELootBoxRarity::Unusual);
	TestEqual(TEXT("고급 표 Roll 0.9999999 → 레전드"), GachaOddsMath::RollFromTable(Advanced, 0.9999999f), ELootBoxRarity::Legendary);
	return true;
}

// Review Focus 1 ― 「다음 1회」 표시값 = 실제 뽑기 비율 (DT_GachaRarityOdds Trait_Normal · DT_GachaPityRule Trait)
IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FCGRGachaOddsMathNextPullMatchesRollTest,
	"CGR.Gacha.OddsMath.NextPullMatchesRoll",
	EAutomationTestFlags::ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FCGRGachaOddsMathNextPullMatchesRollTest::RunTest(const FString& Parameters)
{
	using namespace GachaOddsMathTestUtils;
	const TStrongObjectPtr<UTableManagerSubsystem> Tables = GachaOddsTestTables::MakeOddsTables();
	const TStrongObjectPtr<UBuildingTraitManagerSubsystem> Trait(NewObject<UBuildingTraitManagerSubsystem>(NewObject<UGameInstance>()));
	FGachaOddsMathTestAccessor::Wire(*Trait, Tables.Get());
	constexpr int32 RollCount = 20000;
	constexpr float TolerancePercent = 1.5f;

	FGachaOddsMathTestAccessor::SetNormalPity(*Trait, 78, 78);
	const TArray<FGachaRarityChance> Expected = Trait->GetTraitNextPullTableForUI(false);
	const float ExpectedEpicOrBetter = PercentOf(Expected, ELootBoxRarity::Epic) + PercentOf(Expected, ELootBoxRarity::Legendary);
	TestEqual(TEXT("일반 79회째 표시 에픽 이상 = 64%"), ExpectedEpicOrBetter, 64.f, 0.001f);
	TestEqual(TEXT("다음 1회 표는 카운터를 바꾸지 않는다"), Trait->GetPullsSinceEpic(false), 78);
	const TArray<FGachaRarityChance> Base = Trait->GetTraitProbabilityTableForUI(false);
	TestEqual(TEXT("기본표 에픽은 그대로 3.5%"), PercentOf(Base, ELootBoxRarity::Epic), 3.5f, 0.001f);

	FMath::RandInit(1234);
	int32 EpicOrBetterHits = 0;
	int32 FailedRolls = 0;
	for (int32 Index = 0; Index < RollCount; ++Index)
	{
		FGachaOddsMathTestAccessor::SetNormalPity(*Trait, 78, 78);
		ELootBoxRarity Rarity = ELootBoxRarity::Common;
		bool bPityGuaranteed = false;
		if (!FGachaOddsMathTestAccessor::Roll(*Trait, false, Rarity, bPityGuaranteed))
		{
			++FailedRolls;
			continue;
		}
		EpicOrBetterHits += Rarity >= ELootBoxRarity::Epic ? 1 : 0;
	}
	TestEqual(TEXT("79회째 롤 실패 0"), FailedRolls, 0);
	const float Observed = static_cast<float>(EpicOrBetterHits) * 100.f / static_cast<float>(RollCount);
	TestEqual(*FString::Printf(TEXT("79회째 실제 에픽 이상 비율 ≈ 표시 %.3f%%"), ExpectedEpicOrBetter), Observed, ExpectedEpicOrBetter, TolerancePercent);

	int32 HardHits = 0;
	int32 HardGuaranteed = 0;
	for (int32 Index = 0; Index < RollCount; ++Index)
	{
		FGachaOddsMathTestAccessor::SetNormalPity(*Trait, 79, 79);
		ELootBoxRarity Rarity = ELootBoxRarity::Common;
		bool bPityGuaranteed = false;
		if (FGachaOddsMathTestAccessor::Roll(*Trait, false, Rarity, bPityGuaranteed))
		{
			HardHits += Rarity >= ELootBoxRarity::Epic ? 1 : 0;
			HardGuaranteed += bPityGuaranteed ? 1 : 0;
		}
	}
	TestEqual(TEXT("80회째 20000회 전부 에픽 이상"), HardHits, RollCount);
	TestEqual(TEXT("80회째 20000회 전부 천장 보장 표시"), HardGuaranteed, RollCount);

	// 스킨도 같은 계산 ― 같은 카운터면 같은 다음 1회 표
	const TStrongObjectPtr<UBuildingSkinManagerSubsystem> Skin(NewObject<UBuildingSkinManagerSubsystem>(NewObject<UGameInstance>()));
	FGachaOddsMathTestAccessor::Wire(*Skin, Tables.Get());
	FGachaOddsMathTestAccessor::SetNormalPity(*Skin, 79, 79);
	const TArray<FGachaRarityChance> SkinHard = Skin->GetSkinNextPullTableForUI(false);
	TestEqual(TEXT("스킨 80회째 에픽 99.5%"), PercentOf(SkinHard, ELootBoxRarity::Epic), 99.5f, 0.001f);
	TestEqual(TEXT("스킨 80회째 레전드 0.5%"), PercentOf(SkinHard, ELootBoxRarity::Legendary), 0.5f, 0.001f);
	ELootBoxRarity SkinRarity = ELootBoxRarity::Common;
	bool bSkinPity = false;
	TestTrue(TEXT("스킨 80회째 롤 성공"), FGachaOddsMathTestAccessor::Roll(*Skin, false, SkinRarity, bSkinPity));
	TestTrue(TEXT("스킨 80회째 에픽 이상 + 천장 보장"), SkinRarity >= ELootBoxRarity::Epic && bSkinPity);

	// 고정 시드를 남기지 않는다 ― 같은 세션의 다른 뽑기가 매번 같은 결과를 내지 않게
	FMath::RandInit(static_cast<int32>(FPlatformTime::Cycles()));
	return true;
}

// 확률표·천장 행이 없으면 티켓을 쓰기 전에 거부한다 ― 특성·스킨, 로컬 뽑기·서버 요청 모두
IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FCGRGachaOddsRefusePullWithoutOddsTest,
	"CGR.GachaOdds.RefusePullWithoutOdds",
	EAutomationTestFlags::ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FCGRGachaOddsRefusePullWithoutOddsTest::RunTest(const FString& Parameters)
{
	AddExpectedMessagePlain(TEXT("[GachaOdds] DT_GachaRarityOdds 없음"), ELogVerbosity::Warning, EAutomationExpectedMessageFlags::Contains, 1);
	AddExpectedMessagePlain(TEXT("[GachaOdds] DT_GachaPityRule 없음"), ELogVerbosity::Warning, EAutomationExpectedMessageFlags::Contains, 1);
	AddExpectedMessagePlain(TEXT("[GachaOdds] 확률 행 없음"), ELogVerbosity::Warning, EAutomationExpectedMessageFlags::Contains, 0);
	AddExpectedMessagePlain(TEXT("[GachaOdds] 천장 행 없음"), ELogVerbosity::Warning, EAutomationExpectedMessageFlags::Contains, 0);
	AddExpectedMessagePlain(TEXT("[BuildingTraitManager] 뽑기 거부"), ELogVerbosity::Warning, EAutomationExpectedMessageFlags::Contains, 2);
	AddExpectedMessagePlain(TEXT("[BuildingSkinManager] 뽑기 거부"), ELogVerbosity::Warning, EAutomationExpectedMessageFlags::Contains, 2);

	constexpr int32 SeededTickets = 10;
	const TStrongObjectPtr<UTableManagerSubsystem> Tables = GachaOddsTestTables::MakeMissingOddsTables();
	UGameInstance* TestInstance = NewObject<UGameInstance>();
	UItemInventoryManager* Items = NewObject<UItemInventoryManager>(TestInstance);
	UBuildingTraitManagerSubsystem* Trait = NewObject<UBuildingTraitManagerSubsystem>(TestInstance);
	UBuildingSkinManagerSubsystem* Skin = NewObject<UBuildingSkinManagerSubsystem>(TestInstance);
	FGachaOddsMathTestAccessor::Wire(*Trait, Tables.Get(), Items);
	FGachaOddsMathTestAccessor::Wire(*Skin, Tables.Get(), Items);
	const EItemType TraitTicket = UBuildingTraitManagerSubsystem::GetTicketType(false);
	const EItemType SkinTicket = UBuildingSkinManagerSubsystem::GetTicketType(false);
	Items->AddItem(TraitTicket, SeededTickets, /*bShouldSave=*/false);
	Items->AddItem(SkinTicket, SeededTickets, /*bShouldSave=*/false);
	FGachaOddsMathTestAccessor::SetNormalPity(*Trait, 7, 7);
	FGachaOddsMathTestAccessor::SetNormalPity(*Skin, 7, 7);

	FBuildingTraitGachaResult TraitResult;
	TestFalse(TEXT("특성 로컬 뽑기 거부"), Trait->ExecuteGachaPull(false, TraitResult));
	bool bTraitDone = false;
	bool bTraitOk = true;
	int32 TraitResults = INDEX_NONE;
	Trait->RequestGachaPull(false, SeededTickets, UBuildingTraitManagerSubsystem::FOnTraitPullDone::CreateLambda(
		[&bTraitDone, &bTraitOk, &TraitResults](bool bOk, const TArray<FBuildingTraitGachaResult>& Results)
	{
		bTraitDone = true;
		bTraitOk = bOk;
		TraitResults = Results.Num();
	}));
	TestTrue(TEXT("특성 서버 요청은 보내지 않고 Done 즉시 호출"), bTraitDone);
	TestFalse(TEXT("특성 서버 요청 실패로 끝남"), bTraitOk);
	TestEqual(TEXT("특성 결과 0건"), TraitResults, 0);

	FBuildingSkinGachaResult SkinResult;
	TestFalse(TEXT("스킨 로컬 뽑기 거부"), Skin->ExecuteGachaPull(false, SkinResult));
	bool bSkinDone = false;
	bool bSkinOk = true;
	int32 SkinResults = INDEX_NONE;
	Skin->RequestGachaPull(false, SeededTickets, UBuildingSkinManagerSubsystem::FOnSkinPullDone::CreateLambda(
		[&bSkinDone, &bSkinOk, &SkinResults](bool bOk, const TArray<FBuildingSkinGachaResult>& Results)
	{
		bSkinDone = true;
		bSkinOk = bOk;
		SkinResults = Results.Num();
	}));
	TestTrue(TEXT("스킨 서버 요청은 보내지 않고 Done 즉시 호출"), bSkinDone);
	TestFalse(TEXT("스킨 서버 요청 실패로 끝남"), bSkinOk);
	TestEqual(TEXT("스킨 결과 0건"), SkinResults, 0);

	TestEqual(TEXT("특성 티켓 그대로"), Items->GetItemCount(TraitTicket), SeededTickets);
	TestEqual(TEXT("스킨 티켓 그대로"), Items->GetItemCount(SkinTicket), SeededTickets);
	TestEqual(TEXT("특성 에픽 카운터 그대로"), Trait->GetPullsSinceEpic(false), 7);
	TestEqual(TEXT("특성 레전드 카운터 그대로"), Trait->GetPullsSinceLegendary(false), 7);
	TestEqual(TEXT("스킨 에픽 카운터 그대로"), Skin->GetPullsSinceEpic(false), 7);
	TestEqual(TEXT("스킨 레전드 카운터 그대로"), Skin->GetPullsSinceLegendary(false), 7);
	TestEqual(TEXT("특성 마일리지 그대로"), Trait->GetMileagePoints(), 0);
	TestEqual(TEXT("스킨 마일리지 그대로"), Skin->GetMileagePoints(), 0);
	return true;
}

#endif
