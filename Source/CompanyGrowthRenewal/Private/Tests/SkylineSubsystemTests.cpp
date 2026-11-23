#include "Misc/AutomationTest.h"
#include "Data/EmployeeTypes.h"
#include "Data/GameSaveData.h"
#include "Kismet/GameplayStatics.h"
#include "Data/SideContentRules.h"
#include "Engine/GameInstance.h"
#include "Manager/SideContentSubsystem.h"
#include "Manager/TableManagerSubsystem.h"
#include "Table/SkylineTowerTable.h"
#include "Tests/SkylineSubsystemTestAccessor.h"
#include "UObject/StrongObjectPtr.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace CGRSkylineSubsystemTests
{
	const FName GameTower(TEXT("Game"));
	const FName ITTower(TEXT("IT"));
	const FName AllStarTower(TEXT("AllStar"));

	constexpr int32 GameBuilding = 700001;
	constexpr int32 ITBuilding = 700002;
	constexpr int64 FarFuture = 4102444800; // 2100-01-01 — 출장 중

	FEmployeeInstance MakeEmployee(int32 EmployeeID, int32 BuildingIndex, bool bAssigned, int32 SlotCount, int32 PrimarySlot, int32 Points)
	{
		FEmployeeInstance Employee;
		Employee.EmployeeID = EmployeeID;
		Employee.AssignedBuildingIndex = BuildingIndex;
		Employee.bIsAssigned = bAssigned;
		Employee.DisciplinePoints.Init(0, SlotCount);
		if (Employee.DisciplinePoints.IsValidIndex(PrimarySlot)) Employee.DisciplinePoints[PrimarySlot] = Points;
		return Employee;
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
			Env.RequiredHQLevel = USideContentSubsystem::ReadSkylineRequiredHQLevel(Tables.Get());
			for (ECompanyType Industry : { ECompanyType::Game, ECompanyType::IT, ECompanyType::Electronics, ECompanyType::Automobile })
			{
				Env.AvailableIndustries.Add(Industry);
				Env.UnlockedIndustries.Add(Industry);
			}
			Env.BuildingIndustry.Add(GameBuilding, ECompanyType::Game);
			Env.BuildingIndustry.Add(ITBuilding, ECompanyType::IT);
		}

		void Apply()
		{
			Env.Roster = &Roster;
			FSkylineSubsystemTestAccessor::SetEnv(*Side, Env);
		}

		void LoadSave(int32 Entries)
		{
			FSideContentSaveData Save;
			Save.SkylineEntries = Entries;
			Save.LastRefillDayKey = TEXT("2026-10-25");
			Side->SetSideContentData(Save);
		}
	};

	bool HasAce(const TArray<FSkylineAce>& Aces, int32 EmployeeID)
	{
		return Aces.ContainsByPredicate([EmployeeID](const FSkylineAce& Ace) { return Ace.EmployeeID == EmployeeID; });
	}

	// 수치는 라이브 DT 곡선에서 매번 다시 구한다 — 밸런스를 다시 잡아도 테스트가 옛 숫자를 붙들지 않게 한다
	/** 그 점수 직원 혼자 에이스일 때의 칸 파워(정수, §13.17). */
	float PowerAt(int32 Points)
	{
		return FSideContentRules::RoundSkylinePower(FSideContentRules::SoloPower(MakeEmployee(0, INDEX_NONE, true, 6, 0, Points), EProductionDiscipline::Plan));
	}

	/** 조건을 만족하는 가장 작은 분야 점수(1 이상 — 0 이면 주 분야가 없어 에이스가 안 된다). 없으면 INDEX_NONE. */
	template <typename PredicateType>
	int32 FindPoints(PredicateType Predicate)
	{
		for (int32 Points = 1; Points <= 400; ++Points)
		{
			if (Predicate(PowerAt(Points))) return Points;
		}
		return INDEX_NONE;
	}

	/** 탑의 조건 배율(DT ConditionMul). */
	float ConditionBonus(const FFixture& Fixture, FName TowerKey)
	{
		const FSkylineTowerRow* Tower = Fixture.Tables->GetSkylineTower(TowerKey);
		return Tower ? Tower->ConditionMul : 1.0f;
	}

	/** 조건 칸이 걸렸을 때의 가산 — SimulateSkylineClimb 과 같은 정수 규칙(FSideContentRules::SkylineConditionBonus). */
	float WithCondition(float Power, float ConditionMul)
	{
		return Power + FSideContentRules::SkylineConditionBonus(Power, ConditionMul);
	}

	/** 에이스 1명이면 조건 대상이 늘 그 사람이라 도달 층이 시드와 무관하다 — 같은 규칙으로 기대값을 낸다. */
	int32 ExpectedSoloReach(const FFixture& Fixture, FName TowerKey, float Power, int32 FromFloor)
	{
		const float Bonus = ConditionBonus(Fixture, TowerKey);
		int32 Reached = FromFloor;
		for (int32 Floor = FromFloor + 1; Floor <= Fixture.Side->GetSkylineMaxFloor(); ++Floor)
		{
			const float Required = Fixture.Side->GetSkylineRequirement(TowerKey, Floor);
			const float Effective = Fixture.Side->IsSkylineBossFloor(TowerKey, Floor) ? Power : WithCondition(Power, Bonus);
			if (Required <= 0.0f || Effective < Required) break;
			Reached = Floor;
		}
		return Reached;
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FCGRSkylineSubsystemAcesTest,
	"CGR.SideContent.Skyline.Subsystem.Aces",
	EAutomationTestFlags::ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FCGRSkylineSubsystemAcesTest::RunTest(const FString& Parameters)
{
	using namespace CGRSkylineSubsystemTests;
	FFixture Fixture;
	if (!TestNotNull(TEXT("탑 DT 로드"), Fixture.Tables->GetSkylineTower(GameTower))) return false;

	// 배치·벤치·출장 각 1명, 주 분야가 서로 다르다. IT 직원·무소속 직원은 게임 탑 후보가 아니다.
	FEmployeeInstance Placed = MakeEmployee(1, GameBuilding, true, 6, 0, 50);
	FEmployeeInstance Bench = MakeEmployee(2, GameBuilding, false, 6, 1, 40);
	FEmployeeInstance OnTrip = MakeEmployee(3, GameBuilding, true, 6, 2, 30);
	OnTrip.BusyUntil = FarFuture;
	Fixture.Roster = { Placed, Bench, OnTrip, MakeEmployee(4, ITBuilding, true, 6, 3, 60), MakeEmployee(5, INDEX_NONE, false, 6, 4, 60) };
	Fixture.Apply();
	Fixture.LoadSave(2);

	const TArray<FSkylineAce> Aces = Fixture.Side->GetSkylineAces(GameTower);
	TestEqual(TEXT("게임 탑 슬롯 = 분야 6개"), Aces.Num(), GetDisciplineCountForCompany(ECompanyType::Game));
	if (Aces.Num() == 6)
	{
		TestEqual(TEXT("슬롯 0 = 배치 직원"), Aces[0].EmployeeID, 1);
		TestEqual(TEXT("슬롯 1 = 벤치 직원"), Aces[1].EmployeeID, 2);
		TestEqual(TEXT("슬롯 2 = 출장 중 직원"), Aces[2].EmployeeID, 3);
		TestTrue(TEXT("남은 슬롯은 빈 칸"), Aces[3].IsEmpty() && Aces[4].IsEmpty() && Aces[5].IsEmpty());
	}
	TestFalse(TEXT("IT 직원은 게임 탑 후보가 아니다"), HasAce(Aces, 4));
	TestFalse(TEXT("무소속 직원은 어느 탑 후보도 아니다"), HasAce(Aces, 5));

	// 칸 파워 = 정수(§13.17) — 에이스 칸은 각자 반올림, 빌딩 칸은 소속 합을 한 번 반올림
	const float SoloPlaced = FSideContentRules::SoloPower(Placed, EProductionDiscipline::Plan);
	const float SoloBench = FSideContentRules::SoloPower(Bench, EProductionDiscipline::Dev);
	const float SoloTrip = FSideContentRules::SoloPower(OnTrip, static_cast<EProductionDiscipline>(2));
	const float Expected = FSideContentRules::RoundSkylinePower(SoloPlaced) + FSideContentRules::RoundSkylinePower(SoloBench)
		+ FSideContentRules::RoundSkylinePower(SoloTrip);
	TestEqual(TEXT("팀 파워 = 에이스 칸(정수) 합"), Fixture.Side->GetSkylineTeamPower(GameTower), Expected);
	const float GameBuildingPower = FSideContentRules::RoundSkylinePower(SoloPlaced + SoloBench + SoloTrip);

	// 콜라보 타워 = 출시 업종마다 빌딩 칸 1개(오름차순), 빌딩 파워 = 소속 직원 합(배치·벤치·출장 모두), 무소속 제외
	const TArray<FSkylineAce> Collab = Fixture.Side->GetSkylineAces(AllStarTower);
	if (TestEqual(TEXT("콜라보 타워 = 출시 업종 수만큼 칸"), Collab.Num(), 4))
	{
		TestEqual(TEXT("첫 칸 = 게임 빌딩"), Collab[0].BuildingIndex, GameBuilding);
		TestEqual(TEXT("게임 빌딩 파워 = 소속 3명 합의 반올림"), Collab[0].Power, GameBuildingPower);
		TestEqual(TEXT("게임 빌딩 직원 3명"), Collab[0].MemberCount, 3);
		TestEqual(TEXT("게임 빌딩 대표 = 가장 약한 직원(출장 중 30점)"), Collab[0].EmployeeID, 3);
		// 칸 순서 = ECompanyType 오름차순(게임 · 전자 · IT · 자동차)
		TestEqual(TEXT("셋째 칸 = IT 빌딩"), Collab[2].BuildingIndex, ITBuilding);
		TestEqual(TEXT("셋째 칸 업종 = IT"), Collab[2].Industry, ECompanyType::IT);
		TestTrue(TEXT("전자·자동차 = 빌딩 없음 빈 칸"), Collab[1].IsEmpty() && Collab[3].IsEmpty());
	}
	TestFalse(TEXT("무소속 직원은 콜라보 타워에도 없다"), HasAce(Collab, 5));
	TestEqual(TEXT("콜라보 팀 파워 = 빌딩 칸(정수) 합"), Fixture.Side->GetSkylineTeamPower(AllStarTower),
		GameBuildingPower + FSideContentRules::RoundSkylinePower(FSideContentRules::SoloPower(Fixture.Roster[3], static_cast<EProductionDiscipline>(3))));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FCGRSkylineSubsystemBlockTest,
	"CGR.SideContent.Skyline.Subsystem.BlockReasons",
	EAutomationTestFlags::ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FCGRSkylineSubsystemBlockTest::RunTest(const FString& Parameters)
{
	using namespace CGRSkylineSubsystemTests;

	// 입장권 0 + 돌파 가능 → NoEntry, 아무것도 안 바뀐다
	{
		FFixture Fixture;
		Fixture.Apply();
		const float Required = Fixture.Side->GetSkylineRequirement(GameTower, 1);
		const int32 Points = FindPoints([Required](float Power) { return Power >= Required; });
		if (!TestTrue(TEXT("1층을 넘는 점수가 있다"), Points != INDEX_NONE)) return false;
		Fixture.Roster = { MakeEmployee(1, GameBuilding, true, 6, 0, Points) };
		Fixture.Apply();
		Fixture.LoadSave(0);

		TestTrue(TEXT("전제: 1층은 넘는다"),
			Fixture.Side->GetSkylineTeamPower(GameTower) >= Fixture.Side->GetSkylineRequirement(GameTower, 1));
		TestEqual(TEXT("입장권 0 = NoEntry"), Fixture.Side->GetSkylineBlockReason(GameTower), ESkylineBlockReason::NoEntry);

		FSkylineRunResult Result;
		TestFalse(TEXT("NoEntry 면 Climb false"), Fixture.Side->Climb(GameTower, Result));
		TestEqual(TEXT("입장권 불변"), Fixture.Side->GetSkylineEntries(), 0);
		TestEqual(TEXT("최고 층 불변"), Fixture.Side->GetSkylineBestFloor(GameTower), 0);
		TestEqual(TEXT("막혀도 결과에 탑 키"), Result.TowerKey, GameTower);
		TestEqual(TEXT("막혀도 막힌 층 = 1"), Result.StopFloor, 1);
		TestTrue(TEXT("막혀도 팀 파워를 채운다"), Result.TeamPower > 0.0f);
		TestTrue(TEXT("막혀도 막힌 층 요구치를 채운다"), Result.StopRequirement > 0.0f);
	}

	// 직원은 있으나 전원 분야 점수 0 → NoAce
	{
		FFixture Fixture;
		Fixture.Roster = { MakeEmployee(1, GameBuilding, true, 6, INDEX_NONE, 0), MakeEmployee(2, GameBuilding, false, 6, INDEX_NONE, 0) };
		Fixture.Apply();
		Fixture.LoadSave(3);
		TestEqual(TEXT("분야 점수 0 = NoAce"), Fixture.Side->GetSkylineBlockReason(GameTower), ESkylineBlockReason::NoAce);
	}

	// 콜라보 타워 = 본사 레벨(탑 DT RequiredHQLevel)이 먼저, 그다음 출전 빌딩 두 업종(§13.17)
	{
		FFixture Fixture;
		const FSkylineTowerRow* AllStarRow = Fixture.Tables->GetSkylineTower(AllStarTower);
		if (!TestNotNull(TEXT("콜라보 타워 행"), AllStarRow)) return false;
		const int32 CollabLevel = AllStarRow->RequiredHQLevel;
		Fixture.Apply();
		TestTrue(TEXT("콜라보 타워 본사 잠금 > 스카이라인 전체 잠금"), CollabLevel > Fixture.Env.RequiredHQLevel);
		TestEqual(TEXT("탑 잠금 레벨 조회 = max(전체, 탑 DT)"), Fixture.Side->GetSkylineTowerRequiredHQLevel(AllStarTower), CollabLevel);
		TestEqual(TEXT("업종 탑은 전체 잠금 그대로"), Fixture.Side->GetSkylineTowerRequiredHQLevel(GameTower), Fixture.Env.RequiredHQLevel);

		Fixture.Roster = { MakeEmployee(1, GameBuilding, true, 6, 0, 50), MakeEmployee(2, ITBuilding, true, 6, 0, 50) };
		Fixture.Env.HQLevel = CollabLevel - 1;
		Fixture.Apply();
		Fixture.LoadSave(3);
		TestEqual(TEXT("두 업종이어도 본사 Lv 미달 = HQLocked"), Fixture.Side->GetSkylineBlockReason(AllStarTower), ESkylineBlockReason::HQLocked);
		TestNotEqual(TEXT("같은 본사 Lv 에서 업종 탑은 열림"), Fixture.Side->GetSkylineBlockReason(GameTower), ESkylineBlockReason::HQLocked);

		Fixture.Env.HQLevel = CollabLevel;
		Fixture.Roster = { MakeEmployee(1, GameBuilding, true, 6, 0, 50) };
		Fixture.Apply();
		TestEqual(TEXT("본사 Lv 충족 + 출전 빌딩 업종 1개 = 콜라보 타워 IndustryLocked"),
			Fixture.Side->GetSkylineBlockReason(AllStarTower), ESkylineBlockReason::IndustryLocked);

		Fixture.Roster.Add(MakeEmployee(2, ITBuilding, true, 6, 0, 50));
		Fixture.Apply();
		TestFalse(TEXT("본사 Lv 충족 + 출전 빌딩 업종 2개 = 콜라보 타워 열림"),
			USideContentSubsystem::IsSkylineTowerLockReason(Fixture.Side->GetSkylineBlockReason(AllStarTower)));

		Fixture.Env.UnlockedIndustries.Remove(ECompanyType::IT);
		Fixture.Apply();
		TestEqual(TEXT("미해금 산업 탑 = IndustryLocked"), Fixture.Side->GetSkylineBlockReason(ITTower), ESkylineBlockReason::IndustryLocked);

		TestTrue(TEXT("본사 잠금 레벨 = DT_MenuUnlock SkylineTile(> 0)"), Fixture.Env.RequiredHQLevel > 0);
		TestEqual(TEXT("화면 문구용 레벨 = 판정 레벨"), Fixture.Side->GetSkylineRequiredHQLevel(), Fixture.Env.RequiredHQLevel);
		Fixture.Env.HQLevel = Fixture.Env.RequiredHQLevel;
		Fixture.Apply();
		TestNotEqual(TEXT("해금 레벨 그대로면 HQLocked 아님"), Fixture.Side->GetSkylineBlockReason(ITTower), ESkylineBlockReason::HQLocked);
		Fixture.Env.HQLevel = Fixture.Env.RequiredHQLevel - 1;
		Fixture.Apply();
		TestEqual(TEXT("해금 레벨 미만 = HQLocked 가 먼저"), Fixture.Side->GetSkylineBlockReason(ITTower), ESkylineBlockReason::HQLocked);
	}

	// 최고 층 → MaxFloor, 탑 밖 층 요구치 0
	{
		FFixture Fixture;
		Fixture.Roster = { MakeEmployee(1, GameBuilding, true, 6, 0, 50) };
		Fixture.Apply();
		Fixture.LoadSave(3);
		Fixture.Side->DebugSetSkyline(GameTower, Fixture.Side->GetSkylineMaxFloor(), -1);

		TestTrue(TEXT("최고 층이 있다"), Fixture.Side->GetSkylineMaxFloor() > 0);
		TestEqual(TEXT("Best 100 = MaxFloor"), Fixture.Side->GetSkylineBlockReason(GameTower), ESkylineBlockReason::MaxFloor);
		TestEqual(TEXT("최고 층 + 1 요구치 0"), Fixture.Side->GetSkylineRequirement(GameTower, Fixture.Side->GetSkylineMaxFloor() + 1), 0.0f);
		TestEqual(TEXT("다음 관문 없음"), Fixture.Side->GetSkylineNextBossFloor(GameTower), 0);
		FSkylineRunResult Result;
		TestFalse(TEXT("MaxFloor 면 Climb false"), Fixture.Side->Climb(GameTower, Result));
		TestEqual(TEXT("MaxFloor 결과의 막힌 층 = 0"), Result.StopFloor, 0);
	}

	// 없는 탑 = 크게 실패(경고 + 0)
	{
		FFixture Fixture;
		Fixture.Apply();
		Fixture.LoadSave(3);
		// 정확히 2번 — 요구치 조회 1번 + Climb 1번. 경고를 지우면 이 테스트가 실패해야 한다.
		AddExpectedMessagePlain(TEXT("'NoSuchTower' 행이 없음"), ELogVerbosity::Warning, EAutomationExpectedMessageFlags::Contains, 2);
		TestEqual(TEXT("없는 탑 요구치 0"), Fixture.Side->GetSkylineRequirement(TEXT("NoSuchTower"), 1), 0.0f);
		FSkylineRunResult Result;
		TestFalse(TEXT("없는 탑 Climb false"), Fixture.Side->Climb(TEXT("NoSuchTower"), Result));
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FCGRSkylineSubsystemClimbTest,
	"CGR.SideContent.Skyline.Subsystem.Climb",
	EAutomationTestFlags::ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FCGRSkylineSubsystemClimbTest::RunTest(const FString& Parameters)
{
	using namespace CGRSkylineSubsystemTests;
	FFixture Fixture;
	Fixture.Apply();

	// 탑마다 에이스 1명 — 조건 대상이 늘 그 사람이라 도달 층이 시드와 무관하다. 조건 없이도 1층은 넘는 가장 약한 에이스.
	const float Floor1 = FMath::Max(Fixture.Side->GetSkylineRequirement(GameTower, 1), Fixture.Side->GetSkylineRequirement(ITTower, 1));
	const int32 Points = FindPoints([Floor1](float Power) { return Power >= Floor1; });
	if (!TestTrue(TEXT("1층을 넘는 점수가 있다"), Points != INDEX_NONE)) return false;
	Fixture.Roster = { MakeEmployee(1, GameBuilding, true, 6, 0, Points), MakeEmployee(2, ITBuilding, true, 6, 0, Points) };
	Fixture.Apply();
	Fixture.LoadSave(3);

	const int32 MaxFloor = Fixture.Side->GetSkylineMaxFloor();
	const int32 Expected = ExpectedSoloReach(Fixture, GameTower, PowerAt(Points), 0);
	const int32 ExpectedIT = ExpectedSoloReach(Fixture, ITTower, PowerAt(Points), 0);
	const int32 ExpectedStop = (Expected < MaxFloor) ? Expected + 1 : 0;
	if (!TestTrue(TEXT("전제: 한 층 이상 오른다"), Expected >= 1)) return false;
	TestEqual(TEXT("등반 가능"), Fixture.Side->GetSkylineBlockReason(GameTower), ESkylineBlockReason::None);

	FSkylineRunResult First;
	if (!TestTrue(TEXT("Climb 성공"), Fixture.Side->Climb(GameTower, First))) return false;

	const FSideContentSaveData& Save = Fixture.Side->GetSideContentData();
	TestEqual(TEXT("입장권 -1"), Fixture.Side->GetSkylineEntries(), 2);
	TestEqual(TEXT("도달 층 = 곡선으로 구한 기대값"), First.ReachedFloor, Expected);
	TestEqual(TEXT("결과 탑 키"), First.TowerKey, GameTower);
	const FSkylineTowerProgress* GameProgress = Save.SkylineTowers.Find(GameTower);
	if (TestNotNull(TEXT("게임 탑 진행 저장"), GameProgress))
	{
		TestEqual(TEXT("SkylineTowers[Game].BestFloor == ReachedFloor"), GameProgress->BestFloor, First.ReachedFloor);
		TestEqual(TEXT("1~도달 층 보상 수령 기록"), GameProgress->ClaimedFloorRewards.Num(), Expected);
	}
	TestEqual(TEXT("다른 탑 Best 불변"), Fixture.Side->GetSkylineBestFloor(ITTower), 0);
	TestEqual(TEXT("마지막 탑 저장"), Fixture.Side->GetLastSkylineTower(), GameTower);
	TestEqual(TEXT("처음 깬 층 목록"), First.ClearedFloors.Num(), Expected);
	TestTrue(TEXT("첫 돌파 보상 지급"), First.Rewards.Num() > 0);
	TestEqual(TEXT("에이스 스냅샷 = 게임 분야 슬롯 수"), First.Aces.Num(), GetDisciplineCountForCompany(ECompanyType::Game));
	TestEqual(TEXT("막힌 층 = 도달 층 + 1 (최고 층이면 0)"), First.StopFloor, ExpectedStop);

	const FSkylineFloorBeat* LastPassed = nullptr;
	for (const FSkylineFloorBeat& Beat : First.Floors)
	{
		if (Beat.bPassed) LastPassed = &Beat;
	}
	if (TestNotNull(TEXT("통과한 층이 있다"), LastPassed))
	{
		TestEqual(TEXT("Floors 마지막 통과 층 == ReachedFloor"), LastPassed->Floor, First.ReachedFloor);
	}
	if (ExpectedStop > 0 && TestTrue(TEXT("마지막 원소 = 멈춘 층"), First.Floors.Num() > 0))
	{
		TestEqual(TEXT("멈춘 층 번호"), First.Floors.Last().Floor, ExpectedStop);
		TestFalse(TEXT("멈춘 층은 미통과"), First.Floors.Last().bPassed);
	}

	// 같은 탑 같은 층 = 재지급 없음
	Fixture.Side->DebugSetSkyline(GameTower, 0, -1);
	FSkylineRunResult Second;
	TestTrue(TEXT("두 번째 Climb 성공"), Fixture.Side->Climb(GameTower, Second));
	TestEqual(TEXT("두 번째도 같은 층"), Second.ReachedFloor, Expected);
	TestEqual(TEXT("같은 층 보상은 다시 안 준다"), Second.Rewards.Num(), 0);
	TestEqual(TEXT("오르면 입장권은 또 준다"), Fixture.Side->GetSkylineEntries(), 1);

	// 다른 탑 같은 층 = 지급
	FSkylineRunResult Other;
	TestTrue(TEXT("IT 탑 Climb 성공"), Fixture.Side->Climb(ITTower, Other));
	TestEqual(TEXT("IT 탑 도달 층 = 기대값"), Other.ReachedFloor, ExpectedIT);
	TestTrue(TEXT("다른 탑 같은 층 보상은 준다"), Other.Rewards.Num() > 0);
	TestEqual(TEXT("IT 탑 진행"), Fixture.Side->GetSkylineBestFloor(ITTower), ExpectedIT);
	TestEqual(TEXT("게임 탑 진행은 그대로"), Fixture.Side->GetSkylineBestFloor(GameTower), Expected);
	TestEqual(TEXT("입장권 0"), Fixture.Side->GetSkylineEntries(), 0);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FCGRSkylineSubsystemConditionGateTest,
	"CGR.SideContent.Skyline.Subsystem.ConditionGate",
	EAutomationTestFlags::ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FCGRSkylineSubsystemConditionGateTest::RunTest(const FString& Parameters)
{
	using namespace CGRSkylineSubsystemTests;

	// (a) 일반 층: 팀 파워는 모자라도 최강 에이스 조건이면 넘는다 → 막지 않는다
	{
		FFixture Fixture;
		Fixture.Apply();
		const float Bonus = ConditionBonus(Fixture, GameTower);
		if (!TestFalse(TEXT("전제: 1층은 일반 층"), Fixture.Side->IsSkylineBossFloor(GameTower, 1))) return false;
		const float Required = Fixture.Side->GetSkylineRequirement(GameTower, 1);
		const int32 Points = FindPoints([Required, Bonus](float Power) { return Power < Required && WithCondition(Power, Bonus) >= Required; });
		if (!TestTrue(TEXT("조건으로만 넘는 점수가 있다"), Points != INDEX_NONE)) return false;

		Fixture.Roster = { MakeEmployee(1, GameBuilding, true, 6, 0, Points) };
		Fixture.Apply();
		Fixture.LoadSave(3);
		TestTrue(TEXT("전제: 팀 파워 < 요구치"), Fixture.Side->GetSkylineTeamPower(GameTower) < Required);
		TestEqual(TEXT("일반 층은 최강 조건으로 넘으면 None"), Fixture.Side->GetSkylineBlockReason(GameTower), ESkylineBlockReason::None);

		FSkylineRunResult Result;
		TestTrue(TEXT("Climb 성공"), Fixture.Side->Climb(GameTower, Result));
		TestTrue(TEXT("에이스 1명이라 조건이 늘 걸려 오른다"), Result.DidClimb());
	}

	// (b) 같은 관계(팀 < 요구치 <= 팀 + 조건)라도 다음 층이 보스면 조건이 없다 → PowerShort
	{
		FFixture Fixture;
		Fixture.Apply();
		const float Bonus = ConditionBonus(Fixture, GameTower);
		const int32 Boss = Fixture.Side->GetSkylineNextBossFloor(GameTower);
		if (!TestTrue(TEXT("보스 층이 있다"), Boss > 0)) return false;
		const float Required = Fixture.Side->GetSkylineRequirement(GameTower, Boss);
		const int32 Points = FindPoints([Required, Bonus](float Power) { return Power < Required && WithCondition(Power, Bonus) >= Required; });
		if (!TestTrue(TEXT("조건으로만 넘는 점수가 있다"), Points != INDEX_NONE)) return false;

		Fixture.Roster = { MakeEmployee(1, GameBuilding, true, 6, 0, Points) };
		Fixture.Apply();
		Fixture.LoadSave(3);
		Fixture.Side->DebugSetSkyline(GameTower, Boss - 1, -1);
		TestEqual(TEXT("다음 층 보스 + 팀 < 요구치 = PowerShort"), Fixture.Side->GetSkylineBlockReason(GameTower), ESkylineBlockReason::PowerShort);
		FSkylineRunResult Result;
		TestFalse(TEXT("PowerShort 면 Climb false"), Fixture.Side->Climb(GameTower, Result));
		TestEqual(TEXT("입장권 불변"), Fixture.Side->GetSkylineEntries(), 3);
	}

	// (c) 에이스 2명: 강한 쪽 조건이면 넘고 약한 쪽 조건이면 못 넘는다 → 막지 않지만 0층 등반이 나올 수 있다
	{
		FFixture Fixture;
		Fixture.Apply();
		const float Bonus = ConditionBonus(Fixture, GameTower);
		// 칸 파워가 정수라(§13.17) 1층 요구치 10 근처에서는 두 칸의 가산 차이가 갈리는 조합이 없다 — 조합이 생기는 첫 일반 층에서 시작한다
		int32 WeakPoints = INDEX_NONE;
		int32 StrongPoints = INDEX_NONE;
		int32 From = 0;
		for (; From < 9 && WeakPoints == INDEX_NONE; ++From)
		{
			const float Required = Fixture.Side->GetSkylineRequirement(GameTower, From + 1);
			for (int32 Strong = 1; Strong <= 400 && WeakPoints == INDEX_NONE; ++Strong)
			{
				for (int32 Weak = 1; Weak <= Strong; ++Weak)
				{
					const float Team = PowerAt(Strong) + PowerAt(Weak);
					if (Team - PowerAt(Weak) + WithCondition(PowerAt(Weak), Bonus) < Required && Team - PowerAt(Strong) + WithCondition(PowerAt(Strong), Bonus) >= Required)
					{
						WeakPoints = Weak;
						StrongPoints = Strong;
						break;
					}
				}
			}
		}
		--From;
		if (!TestTrue(TEXT("약한 조건은 실패·강한 조건은 통과하는 조합이 있다(1~9층)"), WeakPoints != INDEX_NONE)) return false;

		Fixture.Roster = { MakeEmployee(1, GameBuilding, true, 6, 0, StrongPoints), MakeEmployee(2, GameBuilding, true, 6, 1, WeakPoints) };
		Fixture.Apply();
		Fixture.LoadSave(5);

		bool bSawZeroFloors = false;
		bool bSawClimb = false;
		for (int32 Attempt = 0; Attempt < 64 && !(bSawZeroFloors && bSawClimb); ++Attempt)
		{
			Fixture.Side->DebugSetSkyline(GameTower, From, 5);
			TestEqual(TEXT("최강 조건으로 넘으니 막지 않는다"), Fixture.Side->GetSkylineBlockReason(GameTower), ESkylineBlockReason::None);

			FSkylineRunResult Result;
			const bool bClimbed = Fixture.Side->Climb(GameTower, Result);
			TestTrue(TEXT("막히지 않았으면 Climb 은 true"), bClimbed);
			if (Result.ReachedFloor == Result.FromFloor)
			{
				bSawZeroFloors = true;
				TestFalse(TEXT("0층 = DidClimb false"), Result.DidClimb());
				TestEqual(TEXT("0층이면 입장권 그대로"), Fixture.Side->GetSkylineEntries(), 5);
				TestEqual(TEXT("0층이면 최고 층 그대로"), Fixture.Side->GetSkylineBestFloor(GameTower), From);
				TestEqual(TEXT("0층이면 깬 층 없음"), Result.ClearedFloors.Num(), 0);
				TestEqual(TEXT("0층이면 보상 없음"), Result.Rewards.Num(), 0);
				TestEqual(TEXT("0층이면 막힌 층 = 시작 층 + 1"), Result.StopFloor, From + 1);
			}
			else
			{
				bSawClimb = true;
				TestEqual(TEXT("오르면 입장권 -1"), Fixture.Side->GetSkylineEntries(), 4);
				TestEqual(TEXT("오르면 최고 층 = 도달 층"), Fixture.Side->GetSkylineBestFloor(GameTower), Result.ReachedFloor);
			}
		}
		TestTrue(TEXT("0층 등반 분기를 실제로 거쳤다"), bSawZeroFloors);
		TestTrue(TEXT("오르는 분기도 거쳤다"), bSawClimb);
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FCGRSkylineSubsystemRefillTest,
	"CGR.SideContent.Skyline.Subsystem.DailyRefill",
	EAutomationTestFlags::ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FCGRSkylineSubsystemRefillTest::RunTest(const FString& Parameters)
{
	using namespace CGRSkylineSubsystemTests;
	FFixture Fixture;
	Fixture.Apply();
	Fixture.LoadSave(1);

	int32 Broadcasts = 0;
	const FDelegateHandle Handle = Fixture.Side->OnSideContentChanged.AddLambda([&Broadcasts]() { ++Broadcasts; });

	FSkylineSubsystemTestAccessor::ChangeDayKey(*Fixture.Side, TEXT("2026-10-26"));
	TestEqual(TEXT("하루 +2"), Fixture.Side->GetSkylineEntries(), 3);
	TestEqual(TEXT("리필 후 방송"), Broadcasts, 1);

	FSkylineSubsystemTestAccessor::ChangeDayKey(*Fixture.Side, TEXT("2026-10-26"));
	TestEqual(TEXT("같은 날 두 번 리필 없음"), Fixture.Side->GetSkylineEntries(), 3);
	TestEqual(TEXT("같은 날은 방송 없음"), Broadcasts, 1);

	FSkylineSubsystemTestAccessor::ChangeDayKey(*Fixture.Side, TEXT("2026-10-27"));
	TestEqual(TEXT("다음 날 +2 = 5"), Fixture.Side->GetSkylineEntries(), 5);

	FSkylineSubsystemTestAccessor::ChangeDayKey(*Fixture.Side, TEXT("2026-10-28"));
	TestEqual(TEXT("최대 5"), Fixture.Side->GetSkylineEntries(), USideContentSubsystem::GetSkylineEntryCap());
	TestEqual(TEXT("날마다 방송"), Broadcasts, 3);

	Fixture.Side->OnSideContentChanged.Remove(Handle);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FCGRSkylineSubsystemLastTowerTest,
	"CGR.SideContent.Skyline.Subsystem.LastTowerQuietSet",
	EAutomationTestFlags::ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FCGRSkylineSubsystemLastTowerTest::RunTest(const FString& Parameters)
{
	using namespace CGRSkylineSubsystemTests;
	FFixture Fixture;
	Fixture.Apply();
	Fixture.LoadSave(3);

	int32 Broadcasts = 0;
	const FDelegateHandle Handle = Fixture.Side->OnSideContentChanged.AddLambda([&Broadcasts]() { ++Broadcasts; });
	const int32 SavesBefore = FSkylineSubsystemTestAccessor::SaveRequestCount(*Fixture.Side);

	Fixture.Side->SetLastSkylineTower(ITTower);
	TestEqual(TEXT("값은 바로 바뀐다"), Fixture.Side->GetLastSkylineTower(), ITTower);
	TestEqual(TEXT("탭 전환은 방송하지 않는다(로비 전체 갱신 없음)"), Broadcasts, 0);
	TestEqual(TEXT("탭 전환은 저장을 요청하지 않는다"), FSkylineSubsystemTestAccessor::SaveRequestCount(*Fixture.Side), SavesBefore);
	Fixture.Side->OnSideContentChanged.Remove(Handle);

	// 다음 저장(등반·맵 전환 직전)이 실제 세이브 직렬화로 싣는다
	USaveGame_GameData* Written = Cast<USaveGame_GameData>(UGameplayStatics::CreateSaveGameObject(USaveGame_GameData::StaticClass()));
	if (!TestNotNull(TEXT("세이브 객체"), Written)) return false;
	Written->GameData.SideContentSaveData = Fixture.Side->GetSideContentData();
	TArray<uint8> Bytes;
	TestTrue(TEXT("세이브 직렬화"), UGameplayStatics::SaveGameToMemory(Written, Bytes));
	const USaveGame_GameData* Read = Cast<USaveGame_GameData>(UGameplayStatics::LoadGameFromMemory(Bytes));
	if (!TestNotNull(TEXT("세이브 역직렬화"), Read)) return false;

	FFixture Reloaded;
	Reloaded.Side->SetSideContentData(Read->GameData.SideContentSaveData);
	TestEqual(TEXT("저장 왕복 후 마지막 탑 유지"), Reloaded.Side->GetLastSkylineTower(), ITTower);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FCGRSkylineSubsystemInitialTowerTest,
	"CGR.SideContent.Skyline.Subsystem.InitialTower",
	EAutomationTestFlags::ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FCGRSkylineSubsystemInitialTowerTest::RunTest(const FString& Parameters)
{
	using namespace CGRSkylineSubsystemTests;
	const FName ElectronicsTower(TEXT("Electronics"));
	const FName AutomobileTower(TEXT("Automobile"));

	FFixture Fixture;
	Fixture.Roster = { MakeEmployee(1, ITBuilding, true, 6, 0, 50) };
	Fixture.Env.AvailableIndustries.Remove(ECompanyType::Automobile);
	Fixture.Env.UnlockedIndustries.Remove(ECompanyType::Game);
	Fixture.Apply();
	Fixture.LoadSave(3);

	const TArray<FName> Visible = Fixture.Side->GetSkylineVisibleTowers();
	TestFalse(TEXT("이번 빌드에 없는 산업 탑은 안 보임"), Visible.Contains(AutomobileTower));
	TestTrue(TEXT("콜라보 타워는 늘 보임"), Visible.Contains(AllStarTower));
	TestTrue(TEXT("미해금 산업 탑도 보임(잠금 표시)"), Visible.Contains(GameTower));

	TestEqual(TEXT("저장 없음 = 첫 해금 탑(잠긴 게임 탑 건너뜀)"), Fixture.Side->ResolveSkylineInitialTower(), ITTower);

	Fixture.Side->SetLastSkylineTower(AutomobileTower);
	TestEqual(TEXT("저장된 탑이 안 보이면 무시"), Fixture.Side->ResolveSkylineInitialTower(), ITTower);

	Fixture.Side->SetLastSkylineTower(ElectronicsTower);
	TestEqual(TEXT("보이는 저장 탑이 우선"), Fixture.Side->ResolveSkylineInitialTower(), ElectronicsTower);

	// 저장된 탑이 지금 잠겼으면(콜라보 타워 본사 Lv 미달) 건너뛴다 — 첫 화면이 잠긴 콜라보 타워가 되지 않는다
	Fixture.Roster.Add(MakeEmployee(2, GameBuilding, true, 6, 0, 50));
	Fixture.Env.UnlockedIndustries.Add(ECompanyType::Game);
	Fixture.Env.HQLevel = Fixture.Side->GetSkylineTowerRequiredHQLevel(AllStarTower) - 1;
	Fixture.Apply();
	Fixture.Side->SetLastSkylineTower(AllStarTower);
	TestEqual(TEXT("전제: 콜라보 타워 = 본사 잠금"), Fixture.Side->GetSkylineBlockReason(AllStarTower), ESkylineBlockReason::HQLocked);
	TestEqual(TEXT("잠긴 저장 탑(콜라보) = 무시하고 첫 열린 탑"), Fixture.Side->ResolveSkylineInitialTower(), GameTower);
	Fixture.Env.HQLevel = Fixture.Side->GetSkylineTowerRequiredHQLevel(AllStarTower);
	Fixture.Apply();
	TestEqual(TEXT("열리면 저장된 콜라보 타워가 우선"), Fixture.Side->ResolveSkylineInitialTower(), AllStarTower);
	return true;
}

// ── 주간 초기화 (DECISION_RECORDS §13 2026-10-26) ──
namespace CGRSkylineWeeklyTests
{
	using namespace CGRSkylineSubsystemTests;

	const FString ThisWeek(TEXT("2026-W43"));
	const FString NextWeek(TEXT("2026-W44"));

	/** 지난 기록이 있는 세이브 — 게임 탑 12층(1~12 수령) · IT 탑 5층 · 입장권 4 · 마지막 탑 IT. */
	FSideContentSaveData MakeProgressSave(const FString& WeekKey)
	{
		FSideContentSaveData Save;
		Save.SkylineWeekKey = WeekKey;
		Save.SkylineEntries = 4;
		Save.LastSkylineTower = ITTower;
		Save.LastRefillDayKey = TEXT("2026-10-25");
		FSkylineTowerProgress& Game = Save.SkylineTowers.Add(GameTower);
		Game.BestFloor = 12;
		for (int32 Floor = 1; Floor <= 12; ++Floor) Game.ClaimedFloorRewards.Add(Floor);
		FSkylineTowerProgress& IT = Save.SkylineTowers.Add(ITTower);
		IT.BestFloor = 5;
		for (int32 Floor = 1; Floor <= 5; ++Floor) IT.ClaimedFloorRewards.Add(Floor);
		return Save;
	}

	void SetClock(FFixture& Fixture, const FString& WeekKey, bool bValid)
	{
		Fixture.Env.WeekKey = WeekKey;
		Fixture.Env.bServerTimeValid = bValid;
		Fixture.Apply();
	}

	bool AllTowersCleared(const USideContentSubsystem& Side)
	{
		for (const TPair<FName, FSkylineTowerProgress>& Pair : Side.GetSideContentData().SkylineTowers)
		{
			if (Pair.Value.BestFloor != 0 || Pair.Value.ClaimedFloorRewards.Num() != 0) return false;
		}
		return true;
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FCGRSkylineWeeklyResetKeysTest,
	"CGR.SideContent.Skyline.WeeklyReset.Keys",
	EAutomationTestFlags::ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FCGRSkylineWeeklyResetKeysTest::RunTest(const FString& Parameters)
{
	using namespace CGRSkylineWeeklyTests;

	// 같은 주 = 기록·보상·저장 그대로
	{
		FFixture Fixture;
		SetClock(Fixture, ThisWeek, true);
		Fixture.Side->SetSideContentData(MakeProgressSave(ThisWeek));
		const int32 SavesBefore = FSkylineSubsystemTestAccessor::SaveRequestCount(*Fixture.Side);
		FSkylineSubsystemTestAccessor::ChangeWeekKey(*Fixture.Side, ThisWeek);
		Fixture.Side->EnsureSkylineWeekCurrent();
		TestEqual(TEXT("같은 주 = 게임 탑 12층 유지"), Fixture.Side->GetSkylineBestFloor(GameTower), 12);
		TestEqual(TEXT("같은 주 = 수령 기록 유지"), Fixture.Side->GetSideContentData().SkylineTowers.FindChecked(GameTower).ClaimedFloorRewards.Num(), 12);
		TestEqual(TEXT("같은 주 = 저장 요청 없음"), FSkylineSubsystemTestAccessor::SaveRequestCount(*Fixture.Side), SavesBefore);
	}

	// 주 키가 바뀌면 = 모든 탑 0층·수령 기록 비움, 입장권·마지막 탑 유지, 저장 + 방송
	{
		FFixture Fixture;
		SetClock(Fixture, ThisWeek, true);
		Fixture.Side->SetSideContentData(MakeProgressSave(ThisWeek));
		int32 Broadcasts = 0;
		const FDelegateHandle Handle = Fixture.Side->OnSideContentChanged.AddLambda([&Broadcasts]() { ++Broadcasts; });
		const int32 SavesBefore = FSkylineSubsystemTestAccessor::SaveRequestCount(*Fixture.Side);

		SetClock(Fixture, NextWeek, true);
		FSkylineSubsystemTestAccessor::ChangeWeekKey(*Fixture.Side, NextWeek);

		TestTrue(TEXT("새 주 = 모든 탑 0층·수령 기록 비움"), AllTowersCleared(*Fixture.Side));
		TestEqual(TEXT("새 주 = 게임 탑 0층"), Fixture.Side->GetSkylineBestFloor(GameTower), 0);
		TestEqual(TEXT("새 주 = IT 탑 0층"), Fixture.Side->GetSkylineBestFloor(ITTower), 0);
		TestEqual(TEXT("입장권은 초기화하지 않는다"), Fixture.Side->GetSkylineEntries(), 4);
		TestEqual(TEXT("마지막 탑은 초기화하지 않는다"), Fixture.Side->GetLastSkylineTower(), ITTower);
		TestEqual(TEXT("저장된 주 키 = 새 주"), Fixture.Side->GetSideContentData().SkylineWeekKey, NextWeek);
		TestEqual(TEXT("리셋은 저장 요청 1회"), FSkylineSubsystemTestAccessor::SaveRequestCount(*Fixture.Side), SavesBefore + 1);
		TestEqual(TEXT("리셋은 방송 1회"), Broadcasts, 1);

		// 같은 방송이 또 와도 두 번 지우지 않는다
		FSkylineSubsystemTestAccessor::ChangeWeekKey(*Fixture.Side, NextWeek);
		TestEqual(TEXT("중복 방송 = 추가 저장 없음"), FSkylineSubsystemTestAccessor::SaveRequestCount(*Fixture.Side), SavesBefore + 1);
		Fixture.Side->OnSideContentChanged.Remove(Handle);
	}

	// 서버 시각 무효 = 판단 보류(퀘스트와 같음) → 유효해지는 순간 따라잡되 즉시 저장하지 않는다(지연 저장)
	{
		FFixture Fixture;
		SetClock(Fixture, ThisWeek, true);
		Fixture.Side->SetSideContentData(MakeProgressSave(ThisWeek));
		SetClock(Fixture, NextWeek, false);
		FSkylineSubsystemTestAccessor::ChangeWeekKey(*Fixture.Side, NextWeek);
		Fixture.Side->EnsureSkylineWeekCurrent();
		TestEqual(TEXT("무효 시각 = 리셋 보류(12층 유지)"), Fixture.Side->GetSkylineBestFloor(GameTower), 12);
		TestEqual(TEXT("무효 시각 = 주 키 그대로"), Fixture.Side->GetSideContentData().SkylineWeekKey, ThisWeek);

		const int32 SavesBefore = FSkylineSubsystemTestAccessor::SaveRequestCount(*Fixture.Side);
		SetClock(Fixture, NextWeek, true);
		FSkylineSubsystemTestAccessor::ServerTimeBecameValid(*Fixture.Side);
		TestTrue(TEXT("유효 전환 = 리셋 따라잡기"), AllTowersCleared(*Fixture.Side));
		TestEqual(TEXT("유효 전환 = 주 키 갱신"), Fixture.Side->GetSideContentData().SkylineWeekKey, NextWeek);
		TestEqual(TEXT("유효 전환 경로는 즉시 저장하지 않는다"), FSkylineSubsystemTestAccessor::SaveRequestCount(*Fixture.Side), SavesBefore);
	}

	// 빈 주 키(첫 실행) = 퀘스트처럼 키만 잡고 지우지 않는다 · 로드 직후 따라잡기는 지연 저장
	{
		FFixture Fixture;
		SetClock(Fixture, NextWeek, true);
		Fixture.Side->SetSideContentData(MakeProgressSave(FString()));
		const int32 SavesBefore = FSkylineSubsystemTestAccessor::SaveRequestCount(*Fixture.Side);
		FSkylineSubsystemTestAccessor::GameDataLoaded(*Fixture.Side);
		TestEqual(TEXT("빈 키 = 기록 유지"), Fixture.Side->GetSkylineBestFloor(GameTower), 12);
		TestEqual(TEXT("빈 키 = 이번 주로 잡는다"), Fixture.Side->GetSideContentData().SkylineWeekKey, NextWeek);
		TestEqual(TEXT("로드 경로는 즉시 저장하지 않는다"), FSkylineSubsystemTestAccessor::SaveRequestCount(*Fixture.Side), SavesBefore);
	}

	// 로드 직후 지난주 세이브 = 리셋
	{
		FFixture Fixture;
		SetClock(Fixture, NextWeek, true);
		Fixture.Side->SetSideContentData(MakeProgressSave(ThisWeek));
		FSkylineSubsystemTestAccessor::GameDataLoaded(*Fixture.Side);
		TestTrue(TEXT("지난주 세이브 로드 = 리셋"), AllTowersCleared(*Fixture.Side));
		TestEqual(TEXT("로드 리셋도 입장권 유지"), Fixture.Side->GetSkylineEntries(), 4);
	}

	// QA 치트 = 같은 주라도 강제 초기화
	{
		FFixture Fixture;
		SetClock(Fixture, ThisWeek, true);
		Fixture.Side->SetSideContentData(MakeProgressSave(ThisWeek));
		Fixture.Side->DebugResetSkylineWeek();
		TestTrue(TEXT("치트 = 강제 초기화"), AllTowersCleared(*Fixture.Side));
		TestEqual(TEXT("치트도 입장권 유지"), Fixture.Side->GetSkylineEntries(), 4);
		TestEqual(TEXT("치트도 마지막 탑 유지"), Fixture.Side->GetLastSkylineTower(), ITTower);
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FCGRSkylineWeeklyResetClimbTest,
	"CGR.SideContent.Skyline.WeeklyReset.Climb",
	EAutomationTestFlags::ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FCGRSkylineWeeklyResetClimbTest::RunTest(const FString& Parameters)
{
	using namespace CGRSkylineWeeklyTests;
	FFixture Fixture;
	Fixture.Apply();
	const float Floor1 = Fixture.Side->GetSkylineRequirement(GameTower, 1);
	const int32 Points = FindPoints([Floor1](float Power) { return Power >= Floor1; });
	if (!TestTrue(TEXT("1층을 넘는 점수가 있다"), Points != INDEX_NONE)) return false;
	Fixture.Roster = { MakeEmployee(1, GameBuilding, true, 6, 0, Points) };
	SetClock(Fixture, ThisWeek, true);
	Fixture.LoadSave(3);
	Fixture.Side->EnsureSkylineWeekCurrent();

	const int32 Expected = ExpectedSoloReach(Fixture, GameTower, PowerAt(Points), 0);
	if (!TestTrue(TEXT("전제: 한 층 이상 오른다"), Expected >= 1)) return false;

	FSkylineRunResult First;
	if (!TestTrue(TEXT("이번 주 첫 등반"), Fixture.Side->Climb(GameTower, First))) return false;
	TestTrue(TEXT("이번 주 첫 돌파 보상"), First.Rewards.Num() > 0);

	// 주 방송이 오기 전에 등반해도 판정은 이번 주 기준이다 — Climb 이 직접 주를 확인한다
	SetClock(Fixture, NextWeek, true);
	FSkylineRunResult Second;
	if (!TestTrue(TEXT("새 주 등반"), Fixture.Side->Climb(GameTower, Second))) return false;
	TestEqual(TEXT("새 주 등반은 0층에서 출발"), Second.FromFloor, 0);
	TestEqual(TEXT("새 주 도달 층 = 같은 곡선 기대값"), Second.ReachedFloor, Expected);
	TestTrue(TEXT("리셋 뒤 같은 층 첫 돌파 보상을 다시 준다"), Second.Rewards.Num() > 0);
	TestEqual(TEXT("새 주 수령 기록 = 1~도달 층"),
		Fixture.Side->GetSideContentData().SkylineTowers.FindChecked(GameTower).ClaimedFloorRewards.Num(), Expected);
	TestEqual(TEXT("입장권은 등반으로만 줄어든다(3 → 1)"), Fixture.Side->GetSkylineEntries(), 1);
	return true;
}

#endif
