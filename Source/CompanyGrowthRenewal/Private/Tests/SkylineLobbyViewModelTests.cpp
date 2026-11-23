#include "Misc/AutomationTest.h"
#include "Data/EmployeeTypes.h"
#include "Data/SideContentRules.h"
#include "Data/SkylineLobbyView.h"
#include "Engine/GameInstance.h"
#include "Manager/SideContentSubsystem.h"
#include "Manager/TableManagerSubsystem.h"
#include "Table/SkylineTowerTable.h"
#include "Table/CompanyInfoTable.h"
#include "Tests/SkylineSubsystemTestAccessor.h"
#include "UI/Element/Skyline/SkylineTowerTabWidget.h"
#include "UObject/StrongObjectPtr.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace CGRSkylineLobbyViewTests
{
	const FName GameTower(TEXT("Game"));
	constexpr int32 GameBuilding = 710001;

	FEmployeeInstance MakeGameEmployee(int32 EmployeeID, int32 PrimarySlot, int32 Points)
	{
		FEmployeeInstance Employee;
		Employee.EmployeeID = EmployeeID;
		Employee.AssignedBuildingIndex = GameBuilding;
		Employee.bIsAssigned = true;
		Employee.EmployeeName = TEXT("테스트");
		Employee.DisciplinePoints.Init(0, GetDisciplineCountForCompany(ECompanyType::Game));
		if (Employee.DisciplinePoints.IsValidIndex(PrimarySlot)) Employee.DisciplinePoints[PrimarySlot] = Points;
		return Employee;
	}

	float PowerAt(int32 Points)
	{
		return FSideContentRules::RoundSkylinePower(FSideContentRules::SoloPower(MakeGameEmployee(0, 0, Points), EProductionDiscipline::Plan));
	}

	/** 목표 파워에 가장 가까운 분야 점수(1 이상). 곡선은 라이브 공식에서 매번 다시 구한다. */
	int32 ClosestPoints(float TargetPower)
	{
		int32 Best = 1;
		for (int32 Points = 1; Points <= 400; ++Points)
		{
			if (FMath::Abs(PowerAt(Points) - TargetPower) < FMath::Abs(PowerAt(Best) - TargetPower)) Best = Points;
		}
		return Best;
	}

	template <typename PredicateType>
	int32 FindPoints(PredicateType Predicate)
	{
		for (int32 Points = 1; Points <= 400; ++Points)
		{
			if (Predicate(PowerAt(Points))) return Points;
		}
		return INDEX_NONE;
	}

	struct FFixture
	{
		TStrongObjectPtr<UGameInstance> GameInstance;
		TStrongObjectPtr<USideContentSubsystem> Side;
		TStrongObjectPtr<UTableManagerSubsystem> Tables;
		TArray<FEmployeeInstance> Roster;
		FSkylineEnv Env;

		FFixture()
		{
			GameInstance.Reset(NewObject<UGameInstance>());
			Side.Reset(NewObject<USideContentSubsystem>(GameInstance.Get()));
			Tables.Reset(NewObject<UTableManagerSubsystem>(GameInstance.Get()));
			FSkylineSubsystemTestAccessor::InitTables(*Tables);

			Env.Tables = Tables.Get();
			Env.HQLevel = 10;
			for (ECompanyType Industry : { ECompanyType::Game, ECompanyType::IT, ECompanyType::Electronics, ECompanyType::Automobile })
			{
				Env.AvailableIndustries.Add(Industry);
				Env.UnlockedIndustries.Add(Industry);
			}
			Env.BuildingIndustry.Add(GameBuilding, ECompanyType::Game);
		}

		void Apply(int32 Entries, int32 BestFloor)
		{
			Env.Roster = &Roster;
			FSkylineSubsystemTestAccessor::SetEnv(*Side, Env);
			FSideContentSaveData Save;
			Save.SkylineEntries = Entries;
			Save.LastRefillDayKey = TEXT("2026-10-25");
			Side->SetSideContentData(Save);
			Side->DebugSetSkyline(GameTower, BestFloor, -1);
		}

		FSkylineLobbyView View() const { return FSkylineLobbyView::Build(*Side, GameTower); }
	};
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FCGRSkylineLobbyViewGateTest,
	"CGR.SideContent.Skyline.LobbyView.NextGate",
	EAutomationTestFlags::ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FCGRSkylineLobbyViewGateTest::RunTest(const FString& Parameters)
{
	using namespace CGRSkylineLobbyViewTests;
	FFixture Fixture;
	if (!TestNotNull(TEXT("탑 DT 로드"), Fixture.Tables->GetSkylineTower(GameTower))) return false;

	Fixture.Roster = { MakeGameEmployee(1, 0, 60) };
	Fixture.Apply(2, 37);
	FSkylineLobbyView View = Fixture.View();
	TestEqual(TEXT("탑 키"), View.Tower, GameTower);
	TestEqual(TEXT("최고 37층"), View.BestFloor, 37);
	TestEqual(TEXT("다음 층 38"), View.NextFloor, 38);
	TestEqual(TEXT("다음 관문 40"), View.NextGate, 40);
	TestEqual(TEXT("최고 층 = DT 마지막 밴드"), View.MaxFloor, Fixture.Side->GetSkylineMaxFloor());

	// 최고 층이면 관문·요구치가 없고 막힘 사유가 MaxFloor
	Fixture.Apply(2, View.MaxFloor);
	View = Fixture.View();
	TestEqual(TEXT("최고 층 = 관문 없음"), View.NextGate, 0);
	TestEqual(TEXT("최고 층 = MaxFloor"), View.Block, ESkylineBlockReason::MaxFloor);
	TestEqual(TEXT("최고 층 = 판정 Blocked"), View.Verdict, ESkylineLobbyVerdict::Blocked);
	TestEqual(TEXT("최고 층 다음 요구치 0"), View.NextRequirement, 0.0f);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FCGRSkylineLobbyViewPowerShortTest,
	"CGR.SideContent.Skyline.LobbyView.PowerShort",
	EAutomationTestFlags::ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FCGRSkylineLobbyViewPowerShortTest::RunTest(const FString& Parameters)
{
	using namespace CGRSkylineLobbyViewTests;
	FFixture Fixture;
	if (!TestNotNull(TEXT("탑 DT 로드"), Fixture.Tables->GetSkylineTower(GameTower))) return false;

	// 최고 9층 + 팀 파워 ≈ 보스 요구치의 88% → 10층 보스(조건 없음)에서 막힌다. 요구치는 DT 곡선에서 읽는다
	Fixture.Apply(2, 9);
	const float BossRequired = Fixture.Side->GetSkylineRequirement(GameTower, 10);
	if (!TestTrue(TEXT("10층 요구치 > 0"), BossRequired > 0.0f)) return false;
	Fixture.Roster = { MakeGameEmployee(1, 0, ClosestPoints(BossRequired * 0.88f)) };
	Fixture.Apply(2, 9);
	const FSkylineLobbyView View = Fixture.View();
	TestTrue(FString::Printf(TEXT("팀 파워 < 보스 요구치 (팀 %.2f, 요구 %.2f)"), View.TeamPower, BossRequired), View.TeamPower < BossRequired);
	TestTrue(TEXT("10층 = 보스"), View.bNextFloorBoss);
	TestEqual(TEXT("막힘 = PowerShort"), View.Block, ESkylineBlockReason::PowerShort);
	TestEqual(TEXT("판정 = Blocked"), View.Verdict, ESkylineLobbyVerdict::Blocked);
	TestTrue(FString::Printf(TEXT("다음 요구치 = 10층 보스 요구치 (실제 %.2f)"), View.NextRequirement), FMath::IsNearlyEqual(View.NextRequirement, BossRequired, 0.01f));
	TestTrue(TEXT("부족분 = 요구치 - 팀 파워"), FMath::IsNearlyEqual(View.Shortfall, View.NextRequirement - View.TeamPower, 0.01f));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FCGRSkylineLobbyViewVerdictTest,
	"CGR.SideContent.Skyline.LobbyView.Verdict",
	EAutomationTestFlags::ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FCGRSkylineLobbyViewVerdictTest::RunTest(const FString& Parameters)
{
	using namespace CGRSkylineLobbyViewTests;
	FFixture Fixture;
	const FSkylineTowerRow* Tower = Fixture.Tables->GetSkylineTower(GameTower);
	if (!TestNotNull(TEXT("탑 DT 로드"), Tower)) return false;

	// 15층(일반 층)을 기준으로 — 에이스 1명이면 조건 대상이 곧 그 사람이다
	constexpr int32 Best = 14;
	// 곡선 조회도 주입한 표를 본다 — 요구치를 읽기 전에 한 번 적용한다
	Fixture.Apply(2, Best);
	const float Required = Fixture.Side->GetSkylineRequirement(GameTower, Best + 1);
	const float Mul = Tower->ConditionMul;
	if (!TestFalse(TEXT("15층은 보스가 아니다"), Fixture.Side->IsSkylineBossFloor(GameTower, Best + 1))) return false;

	const int32 PassPoints = FindPoints([Required](float Power) { return Power >= Required; });
	const int32 LuckyPoints = FindPoints([Required, Mul](float Power) { return Power < Required && Power + FSideContentRules::SkylineConditionBonus(Power, Mul) >= Required; });
	const int32 ShortPoints = FindPoints([Required, Mul](float Power) { return Power + FSideContentRules::SkylineConditionBonus(Power, Mul) < Required; });
	if (!TestTrue(TEXT("세 구간 점수가 모두 있다"), PassPoints != INDEX_NONE && LuckyPoints != INDEX_NONE && ShortPoints != INDEX_NONE)) return false;

	Fixture.Roster = { MakeGameEmployee(1, 0, PassPoints) };
	Fixture.Apply(2, Best);
	FSkylineLobbyView View = Fixture.View();
	TestEqual(TEXT("팀 파워 ≥ 요구 → Pass"), View.Verdict, ESkylineLobbyVerdict::Pass);
	TestEqual(TEXT("Pass 는 막힘 없음"), View.Block, ESkylineBlockReason::None);
	TestEqual(TEXT("Pass 부족분 0"), View.Shortfall, 0.0f);

	Fixture.Roster = { MakeGameEmployee(1, 0, LuckyPoints) };
	Fixture.Apply(2, Best);
	View = Fixture.View();
	TestEqual(TEXT("조건이 맞아야 넘음 → Lucky"), View.Verdict, ESkylineLobbyVerdict::Lucky);
	TestEqual(TEXT("Lucky 는 도전 가능(막힘 없음)"), View.Block, ESkylineBlockReason::None);
	TestTrue(TEXT("Lucky 부족분 > 0"), View.Shortfall > 0.0f);

	Fixture.Roster = { MakeGameEmployee(1, 0, ShortPoints) };
	Fixture.Apply(2, Best);
	View = Fixture.View();
	TestEqual(TEXT("조건으로도 못 넘음 → PowerShort"), View.Block, ESkylineBlockReason::PowerShort);
	TestEqual(TEXT("PowerShort → Blocked"), View.Verdict, ESkylineLobbyVerdict::Blocked);

	// 순수 결정 함수
	TestEqual(TEXT("막힘 우선"), FSkylineLobbyView::DecideVerdict(ESkylineBlockReason::NoEntry, 999.0f, 1.0f), ESkylineLobbyVerdict::Blocked);
	TestEqual(TEXT("같으면 Pass"), FSkylineLobbyView::DecideVerdict(ESkylineBlockReason::None, 10.0f, 10.0f), ESkylineLobbyVerdict::Pass);
	TestEqual(TEXT("모자라면 Lucky"), FSkylineLobbyView::DecideVerdict(ESkylineBlockReason::None, 9.0f, 10.0f), ESkylineLobbyVerdict::Lucky);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FCGRSkylineLobbyViewEntryAndSlotsTest,
	"CGR.SideContent.Skyline.LobbyView.EntryAndSlots",
	EAutomationTestFlags::ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FCGRSkylineLobbyViewEntryAndSlotsTest::RunTest(const FString& Parameters)
{
	using namespace CGRSkylineLobbyViewTests;
	FFixture Fixture;
	if (!TestNotNull(TEXT("탑 DT 로드"), Fixture.Tables->GetSkylineTower(GameTower))) return false;

	// 넘고도 남는 파워인데 입장권 0 → NoEntry
	Fixture.Roster = { MakeGameEmployee(1, 0, 200) };
	Fixture.Apply(0, 3);
	FSkylineLobbyView View = Fixture.View();
	TestEqual(TEXT("입장권 0 → NoEntry"), View.Block, ESkylineBlockReason::NoEntry);
	TestEqual(TEXT("NoEntry → Blocked"), View.Verdict, ESkylineLobbyVerdict::Blocked);

	// 에이스 2명(슬롯 0·3) → 나머지는 빈 슬롯, 길이 = 게임 분야 수
	Fixture.Roster = { MakeGameEmployee(1, 0, 60), MakeGameEmployee(2, 3, 40) };
	Fixture.Apply(2, 3);
	View = Fixture.View();
	TestEqual(TEXT("빈 슬롯 포함 길이 = 분야 수"), View.Aces.Num(), GetDisciplineCountForCompany(ECompanyType::Game));
	TestEqual(TEXT("에이스 수 = 2"), View.AceCount, 2);
	int32 Empty = 0;
	for (const FSkylineAce& Ace : View.Aces) { if (Ace.IsEmpty()) ++Empty; }
	TestEqual(TEXT("빈 슬롯 = 분야 수 - 2"), Empty, GetDisciplineCountForCompany(ECompanyType::Game) - 2);
	TestTrue(TEXT("팀 파워 = 에이스 합"), FMath::IsNearlyEqual(View.TeamPower, PowerAt(60) + PowerAt(40), 0.01f));

	// 아무도 없으면 NoAce
	Fixture.Roster.Reset();
	Fixture.Apply(2, 3);
	View = Fixture.View();
	TestEqual(TEXT("에이스 0명 → NoAce"), View.Block, ESkylineBlockReason::NoAce);
	TestEqual(TEXT("에이스 0명 → AceCount 0"), View.AceCount, 0);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FCGRSkylineLobbyViewWeeklyResetTextTest,
	"CGR.SideContent.Skyline.LobbyView.WeeklyResetText",
	EAutomationTestFlags::ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FCGRSkylineLobbyViewWeeklyResetTextTest::RunTest(const FString& Parameters)
{
	// 하루 이상 = 일·시간, 하루 미만 = 시간·분, 한 시간 미만 = 분. 보이는 단위로 올림 — 남은 시간을 실제보다 짧게 약속하지 않는다.
	const int64 Day = 86400, Hour = 3600, Minute = 60;
	TestEqual(TEXT("3일 3시간 10분 = 3일 4시간(시간 올림)"), FSkylineLobbyView::MakeWeeklyResetText(3 * Day + 3 * Hour + 10 * Minute).ToString(), FString(TEXT("초기화까지 3일 4시간")));
	TestEqual(TEXT("2일 23시간 1초 = 3일"), FSkylineLobbyView::MakeWeeklyResetText(2 * Day + 23 * Hour + 1).ToString(), FString(TEXT("초기화까지 3일")));
	TestEqual(TEXT("딱 3일"), FSkylineLobbyView::MakeWeeklyResetText(3 * Day).ToString(), FString(TEXT("초기화까지 3일")));
	TestEqual(TEXT("5시간 12분"), FSkylineLobbyView::MakeWeeklyResetText(5 * Hour + 11 * Minute + 30).ToString(), FString(TEXT("초기화까지 5시간 12분")));
	TestEqual(TEXT("딱 5시간"), FSkylineLobbyView::MakeWeeklyResetText(5 * Hour).ToString(), FString(TEXT("초기화까지 5시간")));
	TestEqual(TEXT("40분"), FSkylineLobbyView::MakeWeeklyResetText(39 * Minute + 1).ToString(), FString(TEXT("초기화까지 40분")));
	TestEqual(TEXT("1초도 1분"), FSkylineLobbyView::MakeWeeklyResetText(1).ToString(), FString(TEXT("초기화까지 1분")));
	TestEqual(TEXT("23시간 59분 30초 = 1일"), FSkylineLobbyView::MakeWeeklyResetText(Day - 30).ToString(), FString(TEXT("초기화까지 1일")));
	TestEqual(TEXT("23:59:01 = 1일(하루 경계 올림)"), FSkylineLobbyView::MakeWeeklyResetText(Day - 59).ToString(), FString(TEXT("초기화까지 1일")));
	TestEqual(TEXT("24:00:01 = 1일 1시간"), FSkylineLobbyView::MakeWeeklyResetText(Day + 1).ToString(), FString(TEXT("초기화까지 1일 1시간")));
	TestEqual(TEXT("0 이하 = 곧 초기화"), FSkylineLobbyView::MakeWeeklyResetText(0).ToString(), FString(TEXT("곧 초기화됩니다")));
	return true;
}

// 탭 글리프·면 색은 탑 종류로만 정한다 — 본사 레벨 잠금이 산업 탭의 아이콘을 지우거나, 열린 콜라보 탭이 산업 행을 찾으면 안 된다(2026-10-28 회귀)
IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FCGRSkylineLobbyViewTowerTabTest,
	"CGR.SideContent.Skyline.LobbyView.TowerTabs",
	EAutomationTestFlags::ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FCGRSkylineLobbyViewTowerTabTest::RunTest(const FString& Parameters)
{
	CGRSkylineLobbyViewTests::FFixture Fixture;
	const FSkylineTowerRow* Game = Fixture.Tables->GetSkylineTower(TEXT("Game"));
	const FSkylineTowerRow* Collab = Fixture.Tables->GetSkylineTower(TEXT("AllStar"));
	if (!TestNotNull(TEXT("Game 탑 행"), Game) || !TestNotNull(TEXT("AllStar 탑 행"), Collab)) return false;

	FCompanyInfoTable Info;
	Info.GlyphIcon = TSoftObjectPtr<UTexture2D>(FSoftObjectPath(TEXT("/Game/Test/T_TestGlyph.T_TestGlyph")));
	Info.ButtonFaceColor = FLinearColor(0.1f, 0.4f, 0.8f, 1.f);

	const FSkylineTowerTabData IndustryLocked = FSkylineTowerTabData::Make(TEXT("Game"), *Game, &Info, ESkylineBlockReason::HQLocked, 7, 4);
	TestTrue(TEXT("전체 잠금 산업 탭 = 잠김"), IndustryLocked.bLocked);
	TestEqual(TEXT("전체 잠금 산업 탭도 산업 글리프"), IndustryLocked.Glyph.ToSoftObjectPath().ToString(), Info.GlyphIcon.ToSoftObjectPath().ToString());
	TestTrue(TEXT("전체 잠금 산업 탭도 산업 면 색"), IndustryLocked.FaceColor.Equals(Info.ButtonFaceColor));
	TestEqual(TEXT("전체 잠금 산업 탭 둘째 줄 = 본사 레벨"), IndustryLocked.Tagline.ToString(), FString(TEXT("본사 Lv.7부터")));

	const FSkylineTowerTabData IndustryOpen = FSkylineTowerTabData::Make(TEXT("Game"), *Game, &Info, ESkylineBlockReason::None, 0, 4);
	TestFalse(TEXT("열린 산업 탭 = 안 잠김"), IndustryOpen.bLocked);
	TestEqual(TEXT("열린 산업 탭 = 산업 글리프"), IndustryOpen.Glyph.ToSoftObjectPath().ToString(), Info.GlyphIcon.ToSoftObjectPath().ToString());
	TestTrue(TEXT("열린 산업 탭 둘째 줄 접힘"), IndustryOpen.Tagline.IsEmpty());

	// 산업 행이 없는 콜라보 타워는 IndustryInfo 없이(nullptr) 탑 DT 글리프·면 색으로 선다
	const FSkylineTowerTabData CollabOpen = FSkylineTowerTabData::Make(TEXT("AllStar"), *Collab, nullptr, ESkylineBlockReason::None, Collab->RequiredHQLevel, 4);
	TestFalse(TEXT("열린 콜라보 탭 = 안 잠김"), CollabOpen.bLocked);
	TestFalse(TEXT("열린 콜라보 탭 글리프 있음"), CollabOpen.Glyph.IsNull());
	TestEqual(TEXT("열린 콜라보 탭 = 탑 DT 글리프"), CollabOpen.Glyph.ToSoftObjectPath().ToString(), Collab->GlyphIcon.ToSoftObjectPath().ToString());
	TestTrue(TEXT("열린 콜라보 탭 = 탑 DT 면 색"), CollabOpen.FaceColor.Equals(Collab->FaceColor));
	TestEqual(TEXT("열린 콜라보 탭 둘째 줄"), CollabOpen.Tagline.ToString(), FString(TEXT("업종별 빌딩 4곳")));

	const FSkylineTowerTabData CollabLocked = FSkylineTowerTabData::Make(TEXT("AllStar"), *Collab, nullptr, ESkylineBlockReason::HQLocked, Collab->RequiredHQLevel, 4);
	TestTrue(TEXT("본사 레벨 잠금 콜라보 탭 = 잠김"), CollabLocked.bLocked);
	TestEqual(TEXT("본사 레벨 잠금 콜라보 탭도 탑 DT 글리프"), CollabLocked.Glyph.ToSoftObjectPath().ToString(), Collab->GlyphIcon.ToSoftObjectPath().ToString());
	TestEqual(TEXT("본사 레벨 잠금 콜라보 탭 둘째 줄 = DT 레벨"), CollabLocked.Tagline.ToString(),
		FString::Printf(TEXT("본사 Lv.%d부터"), Collab->RequiredHQLevel));
	return true;
}

#endif
