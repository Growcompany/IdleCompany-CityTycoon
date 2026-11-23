#include "Misc/AutomationTest.h"
#include "Manager/RecruitmentManagerSubsystem.h"
#include "Manager/TableManagerSubsystem.h"
#include "Data/GachaRecruitmentData.h"
#include "Enum/LootBoxRarity.h"
#include "Engine/GameInstance.h"
#include "HAL/PlatformTime.h"
#include "Table/GachaOddsTable.h"
#include "Tests/GachaOddsTestTables.h"
#include "UObject/StrongObjectPtr.h"

#if WITH_DEV_AUTOMATION_TESTS

// RecruitmentManagerSubsystem.h 의 friend(이름 고정)
struct FRecruitmentOddsTestAccessor
{
	// 서브시스템 컬렉션이 없는 GameInstance 라 GetSubsystem 이 비어 있다 ― 캐시 포인터를 직접 꽂는다
	static void Wire(URecruitmentManagerSubsystem& Recruitment, UTableManagerSubsystem* Tables)
	{
		Recruitment.TableManager = Tables;
	}

	static ELootBoxRarity Roll(URecruitmentManagerSubsystem& Recruitment, EGachaTier Tier, int32 HRPower)
	{
		return Recruitment.RollPotentialRarity(Tier, HRPower);
	}
};

namespace RecruitmentOddsTestUtils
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

	// DT_GachaRarityOdds·DT_GachaPityRule 만 채운 TableManager 를 꽂는다 ― Tables 는 테스트 끝까지 쥐고 있을 것
	TStrongObjectPtr<URecruitmentManagerSubsystem> MakeRecruitment(UTableManagerSubsystem& Tables)
	{
		TStrongObjectPtr<URecruitmentManagerSubsystem> Recruitment(NewObject<URecruitmentManagerSubsystem>(NewObject<UGameInstance>()));
		FRecruitmentOddsTestAccessor::Wire(*Recruitment, &Tables);
		return Recruitment;
	}

	void SetPityCount(URecruitmentManagerSubsystem& Recruitment, EGachaTier Tier, int32 Count)
	{
		FGachaRecruitmentData Data = Recruitment.GetGachaData();
		FGachaPityData& Pity = Tier == EGachaTier::Premium ? Data.PremiumPity : Data.AdvancedPity;
		Pity.PullsSinceLastGuaranteed = Count;
		Recruitment.SetGachaData(Data);
	}
}

// spec 2026-10-23 §3.1 프리미엄 = 일반 0 · 고급 30 · 레어 45 · 에픽 22 · 레전드 3 (DT_GachaRarityOdds Recruit_Premium)
IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FCGRRecruitmentPremiumOddsTest,
	"CGR.Recruitment.PremiumOddsMatchDesign",
	EAutomationTestFlags::ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FCGRRecruitmentPremiumOddsTest::RunTest(const FString& Parameters)
{
	using namespace RecruitmentOddsTestUtils;
	const TStrongObjectPtr<UTableManagerSubsystem> Tables = GachaOddsTestTables::MakeOddsTables();
	const TStrongObjectPtr<URecruitmentManagerSubsystem> Recruitment = MakeRecruitment(*Tables);
	const TArray<FGachaRarityChance> Premium = Recruitment->GetProbabilityTableForUI(EGachaTier::Premium, 0);
	const TArray<FGachaRarityChance> Advanced = Recruitment->GetProbabilityTableForUI(EGachaTier::Advanced, 0);

	TestEqual(TEXT("프리미엄 일반 0%"), PercentOf(Premium, ELootBoxRarity::Common), 0.f, 0.01f);
	TestEqual(TEXT("프리미엄 고급 30%"), PercentOf(Premium, ELootBoxRarity::Unusual), 30.f, 0.01f);
	TestEqual(TEXT("프리미엄 레어 45%"), PercentOf(Premium, ELootBoxRarity::Rare), 45.f, 0.01f);
	TestEqual(TEXT("프리미엄 에픽 22%"), PercentOf(Premium, ELootBoxRarity::Epic), 22.f, 0.01f);
	TestEqual(TEXT("프리미엄 레전드 3%"), PercentOf(Premium, ELootBoxRarity::Legendary), 3.f, 0.01f);
	TestEqual(TEXT("프리미엄 신화 없음(큐브 전용)"), PercentOf(Premium, ELootBoxRarity::Mythic), 0.f, 0.01f);
	TestEqual(TEXT("프리미엄 합계 100%"), SumOf(Premium), 100.f, 0.01f);

	// 비싼 권종이 아래 권종보다 나쁜 결과를 내지 않는다(레어 이상 누적 확률).
	const auto RareOrBetter = [](const TArray<FGachaRarityChance>& Rows)
	{
		return PercentOf(Rows, ELootBoxRarity::Rare) + PercentOf(Rows, ELootBoxRarity::Epic) + PercentOf(Rows, ELootBoxRarity::Legendary);
	};
	TestTrue(TEXT("프리미엄 레어 이상 ≥ 고급 레어 이상"), RareOrBetter(Premium) >= RareOrBetter(Advanced));
	TestTrue(TEXT("프리미엄 레전드 ≥ 고급 레전드"),
		PercentOf(Premium, ELootBoxRarity::Legendary) >= PercentOf(Advanced, ELootBoxRarity::Legendary));
	return true;
}

// HR 파워가 한 칸만 늘어도 일반 채용 확률이 움직이고, DT 앵커에서는 앵커 값 그대로다.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FCGRRecruitmentNormalHROddsTest,
	"CGR.Recruitment.NormalHROddsInterpolate",
	EAutomationTestFlags::ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FCGRRecruitmentNormalHROddsTest::RunTest(const FString& Parameters)
{
	using namespace RecruitmentOddsTestUtils;
	const TStrongObjectPtr<UTableManagerSubsystem> Tables = GachaOddsTestTables::MakeOddsTables();
	const TStrongObjectPtr<URecruitmentManagerSubsystem> Recruitment = MakeRecruitment(*Tables);

	struct FExpectedOdds
	{
		int32 HRPower;
		float Common;
		float Unusual;
		float Rare;
		float Epic;
		int32 VisibleRows;
	};
	const FExpectedOdds Cases[] = {
		{-5, 100.f,  0.f,   0.f,    0.f,    1},
		{ 0, 100.f,  0.f,   0.f,    0.f,    1},
		{ 1,  98.8f, 1.f,   0.2f,   0.f,    3},
		{10,  88.f,  10.f,  2.f,    0.f,    3},
		{20,  78.f,  17.f,  5.f,    0.f,    3},
		{30,  70.f,  24.f,  5.5f,   0.5f,   4},
		{31,  69.6f, 24.2f, 5.675f, 0.525f, 4},
		{40,  66.f,  26.f,  7.25f,  0.75f,  4},
		{50,  62.f,  28.f,  9.f,    1.f,    4},
		{75,  62.f,  28.f,  9.f,    1.f,    4}
	};

	float PreviousCommon = 101.f;
	float PreviousRareOrBetter = -1.f;
	for (const FExpectedOdds& Expected : Cases)
	{
		const TArray<FGachaRarityChance> Rows = Recruitment->GetProbabilityTableForUI(EGachaTier::Normal, Expected.HRPower);
		const FString Prefix = FString::Printf(TEXT("HR %d"), Expected.HRPower);
		TestEqual(*(Prefix + TEXT(" Common")), PercentOf(Rows, ELootBoxRarity::Common), Expected.Common, 0.01f);
		TestEqual(*(Prefix + TEXT(" Unusual")), PercentOf(Rows, ELootBoxRarity::Unusual), Expected.Unusual, 0.01f);
		TestEqual(*(Prefix + TEXT(" Rare")), PercentOf(Rows, ELootBoxRarity::Rare), Expected.Rare, 0.01f);
		TestEqual(*(Prefix + TEXT(" Epic")), PercentOf(Rows, ELootBoxRarity::Epic), Expected.Epic, 0.01f);
		TestEqual(*(Prefix + TEXT(" visible rarity count")), Rows.Num(), Expected.VisibleRows);
		TestEqual(*(Prefix + TEXT(" Legendary excluded")), PercentOf(Rows, ELootBoxRarity::Legendary), 0.f, 0.01f);
		TestEqual(*(Prefix + TEXT(" Mythic excluded")), PercentOf(Rows, ELootBoxRarity::Mythic), 0.f, 0.01f);
		TestEqual(*(Prefix + TEXT(" total")), SumOf(Rows), 100.f, 0.01f);

		// 일반 채용에는 천장이 없다 ― 다음 1회 = 기본표
		const TArray<FGachaRarityChance> NextRows = Recruitment->GetNextPullProbabilityTableForUI(EGachaTier::Normal, Expected.HRPower);
		TestEqual(*(Prefix + TEXT(" next pull rarity count")), NextRows.Num(), Rows.Num());
		for (const FGachaRarityChance& Row : Rows)
		{
			TestEqual(*(Prefix + TEXT(" next pull equals base")), PercentOf(NextRows, Row.Rarity), Row.Percent, 0.0001f);
		}

		const float Common = PercentOf(Rows, ELootBoxRarity::Common);
		const float RareOrBetter = PercentOf(Rows, ELootBoxRarity::Rare) + PercentOf(Rows, ELootBoxRarity::Epic)
			+ PercentOf(Rows, ELootBoxRarity::Legendary);
		TestTrue(*(Prefix + TEXT(" Common does not rise")), Common <= PreviousCommon + 0.01f);
		TestTrue(*(Prefix + TEXT(" Rare or better does not fall")), RareOrBetter + 0.01f >= PreviousRareOrBetter);
		PreviousCommon = Common;
		PreviousRareOrBetter = RareOrBetter;
	}
	TestNull(TEXT("일반 채용 천장 규칙 없음"), Recruitment->GetPityRule(EGachaTier::Normal));
	return true;
}

// 일반 채용에만 HR 효과가 적용되어 유료 권종의 확률이 건물 특성에 따라 바뀌지 않는다.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FCGRRecruitmentPaidOddsIgnoreHRTest,
	"CGR.Recruitment.PaidOddsIgnoreHRPower",
	EAutomationTestFlags::ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FCGRRecruitmentPaidOddsIgnoreHRTest::RunTest(const FString& Parameters)
{
	using namespace RecruitmentOddsTestUtils;
	const TStrongObjectPtr<UTableManagerSubsystem> Tables = GachaOddsTestTables::MakeOddsTables();
	const TStrongObjectPtr<URecruitmentManagerSubsystem> Recruitment = MakeRecruitment(*Tables);

	for (const int32 HRPower : { 0, 50 })
	{
		const TArray<FGachaRarityChance> Advanced = Recruitment->GetProbabilityTableForUI(EGachaTier::Advanced, HRPower);
		const FString Prefix = FString::Printf(TEXT("고급 HR %d"), HRPower);
		TestEqual(*(Prefix + TEXT(" Common 20")), PercentOf(Advanced, ELootBoxRarity::Common), 20.f, 0.01f);
		TestEqual(*(Prefix + TEXT(" Unusual 45")), PercentOf(Advanced, ELootBoxRarity::Unusual), 45.f, 0.01f);
		TestEqual(*(Prefix + TEXT(" Rare 28")), PercentOf(Advanced, ELootBoxRarity::Rare), 28.f, 0.01f);
		TestEqual(*(Prefix + TEXT(" Epic 6.5")), PercentOf(Advanced, ELootBoxRarity::Epic), 6.5f, 0.01f);
		TestEqual(*(Prefix + TEXT(" Legendary 0.5")), PercentOf(Advanced, ELootBoxRarity::Legendary), 0.5f, 0.01f);
	}

	const EGachaTier PaidTiers[] = { EGachaTier::Advanced, EGachaTier::Premium };
	const int32 HRPowers[] = { 1, 5, 15, 40, 75 };
	const ELootBoxRarity Rarities[] = {
		ELootBoxRarity::Common, ELootBoxRarity::Unusual, ELootBoxRarity::Rare,
		ELootBoxRarity::Epic, ELootBoxRarity::Legendary, ELootBoxRarity::Mythic
	};
	for (EGachaTier Tier : PaidTiers)
	{
		const TArray<FGachaRarityChance> Baseline = Recruitment->GetProbabilityTableForUI(Tier, 0);
		TestTrue(TEXT("유료 채용 기본표가 비어 있지 않음"), Baseline.Num() > 0);
		for (int32 HRPower : HRPowers)
		{
			const TArray<FGachaRarityChance> Rows = Recruitment->GetProbabilityTableForUI(Tier, HRPower);
			TestEqual(TEXT("유료 채용 표시 등급 수 유지"), Rows.Num(), Baseline.Num());
			TestEqual(TEXT("유료 채용 확률 합계"), SumOf(Rows), 100.f, 0.01f);
			for (ELootBoxRarity Rarity : Rarities)
			{
				TestEqual(TEXT("유료 채용 확률은 HR 파워와 무관"), PercentOf(Rows, Rarity), PercentOf(Baseline, Rarity), 0.01f);
			}
		}
	}
	return true;
}

// 「N회부터 회당 레전드 +2%p」= N번째 뽑기가 첫 보정, 레전드는 정확히 그만큼 오른다. 고급 70회부터·100회 확정, 프리미엄 50회부터·80회 확정(spec §3.1)
IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FCGRRecruitmentSoftPityStartsAtNTest,
	"CGR.Recruitment.SoftPityStartsAtN",
	EAutomationTestFlags::ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FCGRRecruitmentSoftPityStartsAtNTest::RunTest(const FString& Parameters)
{
	using namespace RecruitmentOddsTestUtils;
	const TStrongObjectPtr<UTableManagerSubsystem> Tables = GachaOddsTestTables::MakeOddsTables();
	const TStrongObjectPtr<URecruitmentManagerSubsystem> Recruitment = MakeRecruitment(*Tables);

	const FGachaPityRuleRow* AdvancedRule = Recruitment->GetPityRule(EGachaTier::Advanced);
	const FGachaPityRuleRow* PremiumRule = Recruitment->GetPityRule(EGachaTier::Premium);
	if (!TestNotNull(TEXT("고급 천장 규칙"), AdvancedRule) || !TestNotNull(TEXT("프리미엄 천장 규칙"), PremiumRule))
	{
		return false;
	}
	TestEqual(TEXT("고급 소프트 천장 70회"), AdvancedRule->SoftPityStart, 70);
	TestEqual(TEXT("고급 레전드 확정 100회"), AdvancedRule->HardPity, 100);
	TestEqual(TEXT("프리미엄 소프트 천장 50회"), PremiumRule->SoftPityStart, 50);
	TestEqual(TEXT("프리미엄 레전드 확정 80회"), PremiumRule->HardPity, 80);

	const auto NextLegendary = [&Recruitment](EGachaTier Tier, int32 Counter)
	{
		SetPityCount(*Recruitment, Tier, Counter);
		return PercentOf(Recruitment->GetNextPullProbabilityTableForUI(Tier, 0), ELootBoxRarity::Legendary);
	};

	// 고급: 카운터 68 → 다음 69회 = 보정 없음
	TestEqual(TEXT("고급 69회째 레전드 0.5% 그대로"), NextLegendary(EGachaTier::Advanced, 68), 0.5f, 0.01f);
	// 카운터 69 → 다음 70회 = 첫 +2%p 그대로(일반에서 2 를 뺀다)
	const float Advanced70 = NextLegendary(EGachaTier::Advanced, 69);
	TestEqual(TEXT("고급 70회째 레전드 = 0.5 + 2"), Advanced70, 2.5f, 0.0001f);
	TestEqual(TEXT("고급 70회째 오른 폭 정확히 +2%p"), Advanced70 - 0.5f, 2.f, 0.0001f);
	const TArray<FGachaRarityChance> Advanced70Table = Recruitment->GetNextPullProbabilityTableForUI(EGachaTier::Advanced, 0);
	TestEqual(TEXT("고급 70회째 일반 = 20 - 2"), PercentOf(Advanced70Table, ELootBoxRarity::Common), 18.f, 0.0001f);
	TestEqual(TEXT("고급 70회째 고급 그대로 45"), PercentOf(Advanced70Table, ELootBoxRarity::Unusual), 45.f, 0.0001f);
	TestEqual(TEXT("고급 70회째 표 합계 100"), SumOf(Advanced70Table), 100.f, 0.0001f);
	TestEqual(TEXT("천장은 큰 숫자(기본표)를 바꾸지 않는다"),
		PercentOf(Recruitment->GetProbabilityTableForUI(EGachaTier::Advanced, 0), ELootBoxRarity::Legendary), 0.5f, 0.01f);
	// 카운터 98 → 다음 99회 = +60%p. 일반 20 → 고급 40 순으로 뺀다(다시 나누지 않음)
	SetPityCount(*Recruitment, EGachaTier::Advanced, 98);
	const TArray<FGachaRarityChance> Advanced99 = Recruitment->GetNextPullProbabilityTableForUI(EGachaTier::Advanced, 0);
	TestEqual(TEXT("고급 99회째 표 합계 100"), SumOf(Advanced99), 100.f, 0.001f);
	TestEqual(TEXT("고급 99회째 레전드 = 0.5 + 60"), PercentOf(Advanced99, ELootBoxRarity::Legendary), 60.5f, 0.001f);
	TestEqual(TEXT("고급 99회째 일반 0(표에서 빠짐)"), PercentOf(Advanced99, ELootBoxRarity::Common), 0.f, 0.0001f);
	TestEqual(TEXT("고급 99회째 고급 = 45 - 40"), PercentOf(Advanced99, ELootBoxRarity::Unusual), 5.f, 0.001f);
	TestEqual(TEXT("고급 99회째 레어 그대로 28"), PercentOf(Advanced99, ELootBoxRarity::Rare), 28.f, 0.0001f);
	TestEqual(TEXT("고급 99회째 에픽 그대로 6.5"), PercentOf(Advanced99, ELootBoxRarity::Epic), 6.5f, 0.0001f);
	TestEqual(TEXT("고급 99회째 등급 4개"), Advanced99.Num(), 4);
	// 카운터 99 → 다음 100회 = 확정
	SetPityCount(*Recruitment, EGachaTier::Advanced, 99);
	const TArray<FGachaRarityChance> Advanced100 = Recruitment->GetNextPullProbabilityTableForUI(EGachaTier::Advanced, 0);
	TestEqual(TEXT("고급 100회째 레전드 100%"), PercentOf(Advanced100, ELootBoxRarity::Legendary), 100.f, 0.01f);
	TestEqual(TEXT("고급 100회째 레전드만 남음"), Advanced100.Num(), 1);

	TestEqual(TEXT("프리미엄 49회째 레전드 3% 그대로"), NextLegendary(EGachaTier::Premium, 48), 3.f, 0.01f);
	TestEqual(TEXT("프리미엄 50회째 레전드 = 3 + 2"), NextLegendary(EGachaTier::Premium, 49), 5.f, 0.0001f);
	TestEqual(TEXT("프리미엄 50회째 고급 = 30 - 2(일반 0 이라 고급부터)"),
		PercentOf(Recruitment->GetNextPullProbabilityTableForUI(EGachaTier::Premium, 0), ELootBoxRarity::Unusual), 28.f, 0.0001f);
	// 카운터 78 → 다음 79회 = +60%p. 고급 30 → 레어 30 순으로 뺀다
	SetPityCount(*Recruitment, EGachaTier::Premium, 78);
	const TArray<FGachaRarityChance> Premium79 = Recruitment->GetNextPullProbabilityTableForUI(EGachaTier::Premium, 0);
	TestEqual(TEXT("프리미엄 79회째 레전드 = 3 + 60"), PercentOf(Premium79, ELootBoxRarity::Legendary), 63.f, 0.001f);
	TestEqual(TEXT("프리미엄 79회째 고급 0(표에서 빠짐)"), PercentOf(Premium79, ELootBoxRarity::Unusual), 0.f, 0.0001f);
	TestEqual(TEXT("프리미엄 79회째 레어 = 45 - 30"), PercentOf(Premium79, ELootBoxRarity::Rare), 15.f, 0.001f);
	TestEqual(TEXT("프리미엄 79회째 에픽 그대로 22"), PercentOf(Premium79, ELootBoxRarity::Epic), 22.f, 0.0001f);
	TestEqual(TEXT("프리미엄 79회째 표 합계 100"), SumOf(Premium79), 100.f, 0.001f);
	TestEqual(TEXT("프리미엄 79회째 등급 3개"), Premium79.Num(), 3);
	TestEqual(TEXT("프리미엄 80회째 레전드 100%"), NextLegendary(EGachaTier::Premium, 79), 100.f, 0.01f);
	TestEqual(TEXT("프리미엄 카운터는 고급 카운터와 따로"), Recruitment->GetPityCount(EGachaTier::Advanced), 99);
	return true;
}

// 표시 = 뽑기: 다음 1회 확률표와 실제 RollPotentialRarity 분포가 같다
IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FCGRRecruitmentNextPullMatchesRollTest,
	"CGR.Recruitment.NextPullMatchesRoll",
	EAutomationTestFlags::ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FCGRRecruitmentNextPullMatchesRollTest::RunTest(const FString& Parameters)
{
	using namespace RecruitmentOddsTestUtils;
	const TStrongObjectPtr<UTableManagerSubsystem> Tables = GachaOddsTestTables::MakeOddsTables();
	const TStrongObjectPtr<URecruitmentManagerSubsystem> Recruitment = MakeRecruitment(*Tables);
	constexpr int32 RollCount = 20000;
	constexpr float TolerancePercent = 1.5f;

	SetPityCount(*Recruitment, EGachaTier::Advanced, 98);
	const TArray<FGachaRarityChance> Expected = Recruitment->GetNextPullProbabilityTableForUI(EGachaTier::Advanced, 0);
	if (!TestTrue(TEXT("고급 99회째 표가 비어 있지 않음"), Expected.Num() > 0))
	{
		return false;
	}

	FMath::RandInit(1234);
	TMap<ELootBoxRarity, int32> Counts;
	for (int32 Index = 0; Index < RollCount; ++Index)
	{
		SetPityCount(*Recruitment, EGachaTier::Advanced, 98);
		++Counts.FindOrAdd(FRecruitmentOddsTestAccessor::Roll(*Recruitment, EGachaTier::Advanced, 0));
	}
	int32 CountedInTable = 0;
	for (const FGachaRarityChance& Row : Expected)
	{
		const int32 Hits = Counts.FindRef(Row.Rarity);
		CountedInTable += Hits;
		const float Observed = static_cast<float>(Hits) * 100.f / static_cast<float>(RollCount);
		TestEqual(*FString::Printf(TEXT("고급 99회째 %s 실제 비율 ≈ 표시 %.3f%%"),
			*FLootBoxRarityUtility::GetKoreanName(Row.Rarity), Row.Percent), Observed, Row.Percent, TolerancePercent);
	}
	TestEqual(TEXT("표에 없는 등급은 나오지 않음"), CountedInTable, RollCount);

	Counts.Reset();
	for (int32 Index = 0; Index < RollCount; ++Index)
	{
		SetPityCount(*Recruitment, EGachaTier::Advanced, 99);
		++Counts.FindOrAdd(FRecruitmentOddsTestAccessor::Roll(*Recruitment, EGachaTier::Advanced, 0));
	}
	TestEqual(TEXT("고급 100회째 20000회 전부 레전드"), Counts.FindRef(ELootBoxRarity::Legendary), RollCount);

	// 고정 시드를 남기지 않는다 ― 같은 세션의 다른 뽑기가 매번 같은 결과를 내지 않게
	FMath::RandInit(static_cast<int32>(FPlatformTime::Cycles()));
	return true;
}

// 확률표·천장 행이 없으면 재화를 쓰기 전에 거부한다 ― 로컬 뽑기·서버 요청 모두. 거부 Warning 이 차감·Cloud 경로보다 먼저 나와야 한다
IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FCGRRecruitmentRefusesPullWithoutOddsTest,
	"CGR.Recruitment.RefusesPullWithoutOdds",
	EAutomationTestFlags::ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FCGRRecruitmentRefusesPullWithoutOddsTest::RunTest(const FString& Parameters)
{
	using namespace RecruitmentOddsTestUtils;
	AddExpectedMessagePlain(TEXT("[GachaOdds] DT_GachaRarityOdds 없음"), ELogVerbosity::Warning, EAutomationExpectedMessageFlags::Contains, 1);
	AddExpectedMessagePlain(TEXT("[GachaOdds] DT_GachaPityRule 없음"), ELogVerbosity::Warning, EAutomationExpectedMessageFlags::Contains, 2);
	AddExpectedMessagePlain(TEXT("[GachaOdds] 확률 행 없음"), ELogVerbosity::Warning, EAutomationExpectedMessageFlags::Contains, 0);
	AddExpectedMessagePlain(TEXT("[GachaOdds] 천장 행 없음"), ELogVerbosity::Warning, EAutomationExpectedMessageFlags::Contains, 0);
	// 일반·고급 로컬 + 프리미엄 서버 요청(표 없음) + 프리미엄 로컬(천장 행만 없음)
	AddExpectedMessagePlain(TEXT("[RecruitmentManager] 뽑기 거부"), ELogVerbosity::Warning, EAutomationExpectedMessageFlags::Contains, 4);

	const TStrongObjectPtr<UTableManagerSubsystem> MissingTables = GachaOddsTestTables::MakeMissingOddsTables();
	const TStrongObjectPtr<URecruitmentManagerSubsystem> Recruitment = MakeRecruitment(*MissingTables);
	FGachaRecruitmentData Seeded = Recruitment->GetGachaData();
	Seeded.AdvancedPity.PullsSinceLastGuaranteed = 7;
	Seeded.PremiumPity.PullsSinceLastGuaranteed = 11;
	Seeded.Mileage.CurrentPoints = 5;
	Recruitment->SetGachaData(Seeded);

	FGachaResultData Result;
	TestFalse(TEXT("표 없음: 일반 로컬 뽑기 거부"), Recruitment->ExecuteGachaPull(EGachaTier::Normal, 0, Result, /*bShouldSave=*/false));
	TestFalse(TEXT("표 없음: 고급 로컬 뽑기 거부"), Recruitment->ExecuteGachaPull(EGachaTier::Advanced, 0, Result, /*bShouldSave=*/false));

	bool bDoneCalled = false;
	bool bDoneOk = true;
	int32 DoneResults = INDEX_NONE;
	Recruitment->RequestGachaPull(EGachaTier::Premium, 0, 1, URecruitmentManagerSubsystem::FOnGachaPullDone::CreateLambda(
		[&bDoneCalled, &bDoneOk, &DoneResults](bool bOk, const TArray<FGachaResultData>& Results)
	{
		bDoneCalled = true;
		bDoneOk = bOk;
		DoneResults = Results.Num();
	}));
	TestTrue(TEXT("표 없음: 서버 요청은 보내지 않고 Done 즉시 호출"), bDoneCalled);
	TestFalse(TEXT("표 없음: 서버 요청 실패로 끝남"), bDoneOk);
	TestEqual(TEXT("표 없음: 결과 0건"), DoneResults, 0);

	const FGachaRecruitmentData& After = Recruitment->GetGachaData();
	TestEqual(TEXT("고급 천장 카운터 그대로"), After.AdvancedPity.PullsSinceLastGuaranteed, 7);
	TestEqual(TEXT("프리미엄 천장 카운터 그대로"), After.PremiumPity.PullsSinceLastGuaranteed, 11);
	TestEqual(TEXT("마일리지 그대로"), After.Mileage.CurrentPoints, 5);

	// 확률표는 있지만 천장 규칙 행이 없으면 유료 티어도 거부한다
	const TStrongObjectPtr<UTableManagerSubsystem> NoPityTables(NewObject<UTableManagerSubsystem>(NewObject<UGameInstance>()));
	FGachaOddsTableTestAccessor::InitializeWithoutPity(*NoPityTables);
	const TStrongObjectPtr<URecruitmentManagerSubsystem> NoPityRecruitment = MakeRecruitment(*NoPityTables);
	TestTrue(TEXT("천장 행 없음: 확률표 자체는 남아 있음"), NoPityRecruitment->GetNextPullProbabilityTableForUI(EGachaTier::Premium, 0).Num() > 0);
	TestFalse(TEXT("천장 행 없음: 프리미엄 로컬 뽑기 거부"), NoPityRecruitment->ExecuteGachaPull(EGachaTier::Premium, 0, Result, /*bShouldSave=*/false));
	TestEqual(TEXT("천장 행 없음: 프리미엄 카운터 그대로"), NoPityRecruitment->GetGachaData().PremiumPity.PullsSinceLastGuaranteed, 0);
	return true;
}

#endif
