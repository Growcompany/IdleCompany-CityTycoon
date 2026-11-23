#if WITH_DEV_AUTOMATION_TESTS

#include "Misc/AutomationTest.h"
#include "Data/EmployeePotentialData.h"
#include "Engine/GameInstance.h"
#include "HAL/PlatformTime.h"
#include "Manager/TableManagerSubsystem.h"
#include "Manager/EmployeeManager.h"
#include "Data/CloudEconomyData.h"
#include "Enum/ItemType.h"
#include "Table/GachaOddsTable.h"
#include "Tests/GachaOddsTestTables.h"
#include "UObject/StrongObjectPtr.h"

// EmployeePotentialData.h 의 friend(이름 고정)
struct FEmployeePotentialTestAccessor
{
	static void SetTableManager(UTableManagerSubsystem* Tables) { UEmployeePotentialHelper::SetTableManagerOverride(Tables); }
};

namespace EmployeePotentialTestUtils
{
	// 정적 헬퍼는 게임 월드의 TableManager 를 찾는다 ― 테스트 동안만 이 표로 바꿔 끼우고 끝나면 반드시 푼다
	struct FScopedPotentialTables
	{
		explicit FScopedPotentialTables(UTableManagerSubsystem* Tables) { FEmployeePotentialTestAccessor::SetTableManager(Tables); }
		~FScopedPotentialTables() { FEmployeePotentialTestAccessor::SetTableManager(nullptr); }
	};
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPotentialValueTextTest, "CGR.Employee.PotentialValueText",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FPotentialValueTextTest::RunTest(const FString& Parameters)
{
	FPotentialOptionLine Line;
	Line.OptionType = EPotentialOptionType::WorkEfficiency; Line.Value = 2.4f;
	TestEqual(TEXT("일반 옵션은 정수 %"), UEmployeePotentialHelper::GetPotentialOptionValueText(Line).ToString(), FString(TEXT("+2%")));

	Line.OptionType = EPotentialOptionType::CriticalChance; Line.Value = 25.f;
	TestEqual(TEXT("크리 확률은 %p 환산"), UEmployeePotentialHelper::GetPotentialOptionValueText(Line).ToString(), FString(TEXT("+1.0%p")));

	Line.OptionType = EPotentialOptionType::CriticalDamage; Line.Value = 25.f;
	TestEqual(TEXT("크리 배율은 배 환산"), UEmployeePotentialHelper::GetPotentialOptionValueText(Line).ToString(), FString(TEXT("+0.5배")));

	TestEqual(TEXT("잠금 줄 1"), UEmployeePotentialHelper::GetLockedLineUnlockText(1), FString(TEXT("★3에 열림")));
	TestEqual(TEXT("잠금 줄 2"), UEmployeePotentialHelper::GetLockedLineUnlockText(2), FString(TEXT("★6에 열림")));
	TestEqual(TEXT("잠금 줄 0 은 없음"), UEmployeePotentialHelper::GetLockedLineUnlockText(0), FString());
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPotentialUpgradeChanceTest, "CGR.Employee.PotentialUpgradeChance",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FPotentialUpgradeChanceTest::RunTest(const FString& Parameters)
{
	using namespace EmployeePotentialTestUtils;
	const TStrongObjectPtr<UTableManagerSubsystem> Tables = GachaOddsTestTables::MakeOddsTables();
	const FScopedPotentialTables ScopedTables(Tables.Get());
	if (!TestNotNull(TEXT("DT_GachaRarityOdds Potential_Main 행"), Tables->FindGachaRarityOdds(GachaOddsRows::PotentialMain)))
	{
		return false;
	}

	// spec 2026-10-23 §3.4 기본표: 레전드 0.1 / 에픽 0.6 / 레어 3 / 고급 12 / 일반 84.3
	TestEqual(TEXT("일반 직원 + 종이(상한 레어) = 15.7%"),
		UEmployeePotentialHelper::GetRarityUpgradeChancePercent(ELootBoxRarity::Common, ELootBoxRarity::Common, ELootBoxRarity::Rare), 15.7f, 0.01f);
	TestEqual(TEXT("일반 직원 + 블랙(상한 레전드) 도 15.7% ― 명함은 상한만 바꾼다"),
		UEmployeePotentialHelper::GetRarityUpgradeChancePercent(ELootBoxRarity::Common, ELootBoxRarity::Common, ELootBoxRarity::Legendary), 15.7f, 0.01f);
	TestEqual(TEXT("고급 달성 + 골드(상한 에픽) = 3.7%"),
		UEmployeePotentialHelper::GetRarityUpgradeChancePercent(ELootBoxRarity::Unusual, ELootBoxRarity::Unusual, ELootBoxRarity::Epic), 3.7f, 0.01f);
	TestEqual(TEXT("레어 달성 + 종이 = 0% (오르지 않음)"),
		UEmployeePotentialHelper::GetRarityUpgradeChancePercent(ELootBoxRarity::Rare, ELootBoxRarity::Rare, ELootBoxRarity::Rare), 0.f, 0.01f);
	TestEqual(TEXT("레어 달성 + 골드(상한 에픽) = 0.7%"),
		UEmployeePotentialHelper::GetRarityUpgradeChancePercent(ELootBoxRarity::Rare, ELootBoxRarity::Rare, ELootBoxRarity::Epic), 0.7f, 0.01f);
	TestEqual(TEXT("에픽 달성 + 블랙 = 0.1%"),
		UEmployeePotentialHelper::GetRarityUpgradeChancePercent(ELootBoxRarity::Epic, ELootBoxRarity::Epic, ELootBoxRarity::Legendary), 0.1f, 0.01f);
	TestEqual(TEXT("레전드 달성 + 블랙 = 0% (최고 등급)"),
		UEmployeePotentialHelper::GetRarityUpgradeChancePercent(ELootBoxRarity::Legendary, ELootBoxRarity::Legendary, ELootBoxRarity::Legendary), 0.f, 0.01f);

	const TArray<FPotentialRarityOdds> CommonResults = UEmployeePotentialHelper::GetEffectiveRarityOdds(
		ELootBoxRarity::Common, ELootBoxRarity::Rare);
	TestEqual(TEXT("일반에서 종이로 재설정하면 일반·고급 두 결과만 가능"), CommonResults.Num(), 2);
	if (CommonResults.Num() == 2)
	{
		TestEqual(TEXT("일반의 상승 결과는 고급 한 단계"), CommonResults[0].Rarity, ELootBoxRarity::Unusual);
		TestEqual(TEXT("일반에서 고급으로 상승할 확률"), CommonResults[0].Percent, 15.7f, 0.01f);
		TestEqual(TEXT("일반 등급 유지"), CommonResults[1].Rarity, ELootBoxRarity::Common);
		TestEqual(TEXT("일반 등급 유지 확률"), CommonResults[1].Percent, 84.3f, 0.01f);
	}

	const TArray<FPotentialRarityOdds> BaseOdds = UEmployeePotentialHelper::GetBaseRarityOdds();
	TestEqual(TEXT("기본표 5등급"), BaseOdds.Num(), 5);
	if (BaseOdds.Num() == 5)
	{
		TestEqual(TEXT("기본표는 높은 등급부터"), BaseOdds[0].Rarity, ELootBoxRarity::Legendary);
		TestEqual(TEXT("기본표 레전드 0.1%"), BaseOdds[0].Percent, 0.1f, 0.001f);
		TestEqual(TEXT("기본표 마지막은 일반"), BaseOdds[4].Rarity, ELootBoxRarity::Common);
		TestEqual(TEXT("기본표 일반 84.3%"), BaseOdds[4].Percent, 84.3f, 0.001f);
	}
	return true;
}

// spec 2026-10-23 §3.4 추가 옵션: 레전드 0.05 / 에픽 0.4 / 레어 2.5 / 고급 12 / 일반 85.05
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPotentialAdditionalOddsFromTableTest, "CGR.Employee.PotentialAdditionalOddsFromTable",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FPotentialAdditionalOddsFromTableTest::RunTest(const FString& Parameters)
{
	using namespace EmployeePotentialTestUtils;
	const TStrongObjectPtr<UTableManagerSubsystem> Tables = GachaOddsTestTables::MakeOddsTables();
	const FScopedPotentialTables ScopedTables(Tables.Get());
	if (!TestNotNull(TEXT("DT_GachaRarityOdds Potential_Additional 행"), Tables->FindGachaRarityOdds(GachaOddsRows::PotentialAdditional)))
	{
		return false;
	}

	constexpr int32 RollCount = 20000;
	int32 LegendaryCount = 0;
	int32 CommonCount = 0;
	FMath::RandInit(20261023);
	for (int32 Index = 0; Index < RollCount; ++Index)
	{
		const ELootBoxRarity Rolled = UEmployeePotentialHelper::RollAdditionalRarity();
		LegendaryCount += Rolled == ELootBoxRarity::Legendary ? 1 : 0;
		CommonCount += Rolled == ELootBoxRarity::Common ? 1 : 0;
	}
	// 고정 시드는 이 테스트 안에서만 ― 뒤 테스트의 난수를 고정하지 않는다
	FMath::RandInit(static_cast<int32>(FPlatformTime::Cycles()));

	TestEqual(TEXT("추가 옵션 레전드 비율 0.05%"), 100.f * LegendaryCount / RollCount, 0.05f, 0.1f);
	TestEqual(TEXT("추가 옵션 일반 비율 85.05%"), 100.f * CommonCount / RollCount, 85.05f, 1.5f);
	return true;
}

// 표가 없으면(재임포트 누락·게임 월드 없음) 재설정은 바꾸지 않고 실패한다 ― 코드 폴백 값 없음
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPotentialResetWithoutTableTest, "CGR.Employee.PotentialResetWithoutTable",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FPotentialResetWithoutTableTest::RunTest(const FString& Parameters)
{
	using namespace EmployeePotentialTestUtils;
	// InitializeGachaOddsTables 를 부르지 않은 매니저 = 확률 행 0개
	const TStrongObjectPtr<UTableManagerSubsystem> Tables(NewObject<UTableManagerSubsystem>(NewObject<UGameInstance>()));
	const FScopedPotentialTables ScopedTables(Tables.Get());

	AddExpectedMessagePlain(TEXT("[GachaOdds] 확률 행 없음: Potential_Main"), ELogVerbosity::Warning, EAutomationExpectedMessageFlags::Contains, 3);
	AddExpectedMessagePlain(TEXT("[GachaOdds] 확률 행 없음: Potential_Additional"), ELogVerbosity::Warning, EAutomationExpectedMessageFlags::Contains, 1);
	AddExpectedMessagePlain(TEXT("[EmployeePotential] 잠재 확률표가 비어 재설정하지 않습니다"), ELogVerbosity::Warning, EAutomationExpectedMessageFlags::Contains, 1);
	AddExpectedMessagePlain(TEXT("[EmployeePotential] 추가 옵션 확률표가 비어 재설정하지 않습니다"), ELogVerbosity::Warning, EAutomationExpectedMessageFlags::Contains, 1);

	FPotentialAbility Potential;
	Potential.CurrentRarity = ELootBoxRarity::Rare;
	Potential.MaxAchievedRarity = ELootBoxRarity::Rare;
	Potential.Options.Add(UEmployeePotentialHelper::GenerateRandomPotentialOption(ELootBoxRarity::Rare));
	TestFalse(TEXT("잠재 재설정 실패"), UEmployeePotentialHelper::ResetPotentialAbility(Potential, 3, ELootBoxRarity::Legendary));
	TestEqual(TEXT("현재 등급 그대로"), Potential.CurrentRarity, ELootBoxRarity::Rare);
	TestEqual(TEXT("달성 등급 그대로"), Potential.MaxAchievedRarity, ELootBoxRarity::Rare);
	TestEqual(TEXT("옵션 줄 그대로"), Potential.Options.Num(), 1);

	FAdditionalOption Additional;
	Additional.CurrentRarity = ELootBoxRarity::Epic;
	TestFalse(TEXT("추가 옵션 재설정 실패"), UEmployeePotentialHelper::ResetAdditionalOption(Additional, 2));
	TestEqual(TEXT("추가 옵션 등급 그대로"), Additional.CurrentRarity, ELootBoxRarity::Epic);
	TestEqual(TEXT("추가 옵션 줄 그대로"), Additional.Options.Num(), 0);

	TestEqual(TEXT("기본표 비어 있음"), UEmployeePotentialHelper::GetBaseRarityOdds().Num(), 0);
	TestEqual(TEXT("표가 없으면 상승 확률 0 (100% 로 보이지 않음)"),
		UEmployeePotentialHelper::GetRarityUpgradeChancePercent(ELootBoxRarity::Common, ELootBoxRarity::Common, ELootBoxRarity::Legendary), 0.f, 0.0001f);
	return true;
}

// 잠재 확률표가 없으면 명함을 쓰기 전에 거부한다 ― 로컬 리롤·서버 요청 모두. 거부가 재고 확인·Cloud 경로보다 먼저다
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPotentialRerollRefusedWithoutTableTest, "CGR.Employee.PotentialRerollRefusedWithoutTable",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FPotentialRerollRefusedWithoutTableTest::RunTest(const FString& Parameters)
{
	using namespace EmployeePotentialTestUtils;
	const TStrongObjectPtr<UTableManagerSubsystem> Tables(NewObject<UTableManagerSubsystem>(NewObject<UGameInstance>()));
	const FScopedPotentialTables ScopedTables(Tables.Get());

	AddExpectedMessagePlain(TEXT("[GachaOdds] 확률 행 없음: Potential_Main"), ELogVerbosity::Warning, EAutomationExpectedMessageFlags::Contains, 2);
	AddExpectedMessagePlain(TEXT("[EmployeeManager] 잠재 리롤 거부"), ELogVerbosity::Warning, EAutomationExpectedMessageFlags::Contains, 2);

	constexpr int32 EmployeeID = 7;
	UGameInstance* TestInstance = NewObject<UGameInstance>();
	UEmployeeManager* Employees = NewObject<UEmployeeManager>(TestInstance);
	FEmployeeInstance Employee;
	Employee.EmployeeID = EmployeeID;
	Employee.PotentialAbility.CurrentRarity = ELootBoxRarity::Rare;
	Employee.PotentialAbility.MaxAchievedRarity = ELootBoxRarity::Rare;
	Employee.PotentialAbility.Options.Add(UEmployeePotentialHelper::GenerateRandomPotentialOption(ELootBoxRarity::Rare));
	Employees->SetEmployeeList({ Employee });

	TestFalse(TEXT("로컬 리롤 거부"), Employees->RerollEmployeePotential(EmployeeID, EItemType::BusinessCardGold));

	bool bDoneCalled = false;
	bool bDoneOk = true;
	FName DoneCode = NAME_None;
	Employees->RequestPotentialReroll(EmployeeID, EItemType::BusinessCardGold, FOnCloudEconomyOpDone::CreateLambda(
		[&bDoneCalled, &bDoneOk, &DoneCode](bool bOk, FName Code)
	{
		bDoneCalled = true;
		bDoneOk = bOk;
		DoneCode = Code;
	}));
	TestTrue(TEXT("서버 요청은 보내지 않고 Done 즉시 호출"), bDoneCalled);
	TestFalse(TEXT("서버 요청 실패로 끝남"), bDoneOk);
	TestTrue(TEXT("실패 코드 = Internal(재고 부족 아님)"), DoneCode == CloudErr::Internal);

	const FEmployeeInstance* After = Employees->FindEmployee(EmployeeID);
	if (TestNotNull(TEXT("직원 그대로"), After))
	{
		TestEqual(TEXT("현재 등급 그대로"), After->PotentialAbility.CurrentRarity, ELootBoxRarity::Rare);
		TestEqual(TEXT("달성 등급 그대로"), After->PotentialAbility.MaxAchievedRarity, ELootBoxRarity::Rare);
		TestEqual(TEXT("옵션 줄 그대로"), After->PotentialAbility.Options.Num(), 1);
	}
	return true;
}

#endif
