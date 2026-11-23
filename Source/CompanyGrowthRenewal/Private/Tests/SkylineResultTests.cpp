#include "Misc/AutomationTest.h"
#include "Data/SkylineLobbyView.h"
#include "Data/SkylineResultView.h"
#include "Enum/ItemType.h"
#include "Enum/ResourceType.h"
#include "Engine/GameInstance.h"
#include "Table/SkylineTowerTable.h"
#include "Tests/SkylineSubsystemTestAccessor.h"
#include "UObject/StrongObjectPtr.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace CGRSkylineResultTests
{
	FSkylineAce MakeAce(int32 EmployeeID, float Power)
	{
		FSkylineAce Ace;
		Ace.EmployeeID = EmployeeID;
		Ace.Power = Power;
		return Ace;
	}

	FMissionReward ItemReward(EItemType Type, int32 Amount)
	{
		FMissionReward Reward;
		Reward.ItemType = Type;
		Reward.ItemAmount = Amount;
		return Reward;
	}

	FMissionReward ResourceReward(EResourceType Type, int64 Amount)
	{
		FMissionReward Reward;
		Reward.ResourceType = Type;
		Reward.Amount = Amount;
		return Reward;
	}

	/** 37층에서 시작해 49층까지 돌파, 50층 보스(요구 1188)에서 실효 파워 760 으로 멈춘 등반(시안 결과 카드 값). */
	FSkylineRunResult MakeRecordRun()
	{
		FSkylineRunResult Run;
		Run.TowerKey = TEXT("Game");
		Run.FromFloor = 37;
		Run.ReachedFloor = 49;
		Run.TeamPower = 700.f;
		Run.StopFloor = 50;
		Run.StopRequirement = 1188.f;
		for (int32 Floor = 38; Floor <= 50; ++Floor)
		{
			FSkylineFloorBeat& Beat = Run.Floors.AddDefaulted_GetRef();
			Beat.Floor = Floor;
			Beat.bBoss = Floor % 10 == 0;
			Beat.bPassed = Floor <= 49;
			Beat.Requirement = Floor == 50 ? 1188.f : 400.f;
			Beat.EffectivePower = Floor == 50 ? 760.f : 700.f;
			if (Beat.bPassed) Run.ClearedFloors.Add(Floor);
		}
		Run.Aces = { MakeAce(5, 300.f), FSkylineAce(), MakeAce(9, 120.f), MakeAce(3, 120.f) };
		Run.Rewards = {
			ItemReward(EItemType::BuildingTraitTicketNormal, 1),
			ResourceReward(EResourceType::Diamond, 25),
			ItemReward(EItemType::RecruitTicketNormal, 1),
			ItemReward(EItemType::BuildingTraitTicketNormal, 2),
			ResourceReward(EResourceType::Diamond, 40),
		};
		return Run;
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FCGRSkylineResultViewTest,
	"CGR.SideContent.Skyline.Result.View",
	EAutomationTestFlags::ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FCGRSkylineResultViewTest::RunTest(const FString& Parameters)
{
	using namespace CGRSkylineResultTests;

	// 신기록 — 띠·층수·멈춘 층(보스)·부족분은 멈춘 층의 실효 파워 기준
	const FSkylineRunResult Run = MakeRecordRun();
	FSkylineResultView View = FSkylineResultView::Build(Run, /*BestBefore*/ 37, /*MaxFloor*/ 100);
	TestEqual(TEXT("기록을 넘으면 금색 신기록 띠"), View.Band, ESkylineResultBand::NewRecord);
	TestEqual(TEXT("37 → 49"), View.FromFloor, 37);
	TestEqual(TEXT("도착 49"), View.ReachedFloor, 49);
	TestEqual(TEXT("12개 층 돌파"), View.ClimbedFloors, 12);
	TestFalse(TEXT("정상 아님"), View.bSummit);
	TestEqual(TEXT("멈춘 층 50"), View.StopFloor, 50);
	TestTrue(TEXT("멈춘 층 = 보스"), View.bStopBoss);
	TestEqual(TEXT("멈춘 층 요구 1188"), View.StopRequirement, 1188.f);
	TestEqual(TEXT("멈춘 층 실효 파워 760"), View.StopPower, 760.f);
	TestEqual(TEXT("부족 428"), View.Shortfall, 428.f);

	// 보상 합계 — 같은 종류는 한 칸, 처음 나온 순서
	if (TestEqual(TEXT("보상 3칸(특성·다이아·채용)"), View.Rewards.Num(), 3))
	{
		TestEqual(TEXT("1칸 = 특성 뽑기권"), View.Rewards[0].ItemType, EItemType::BuildingTraitTicketNormal);
		TestEqual(TEXT("특성 1+2 = 3"), View.Rewards[0].Quantity, static_cast<int64>(3));
		TestEqual(TEXT("2칸 = 다이아"), View.Rewards[1].ResourceType, EResourceType::Diamond);
		TestEqual(TEXT("다이아 25+40 = 65"), View.Rewards[1].Quantity, static_cast<int64>(65));
		TestEqual(TEXT("3칸 = 채용권"), View.Rewards[2].ItemType, EItemType::RecruitTicketNormal);
	}

	// 올랐지만 기록은 못 넘음 → 회색 「N개 층 돌파」
	View = FSkylineResultView::Build(Run, /*BestBefore*/ 60, 100);
	TestEqual(TEXT("기록 아래면 회색 띠"), View.Band, ESkylineResultBand::Climbed);
	TestEqual(TEXT("회색 띠도 돌파 수는 같다"), View.ClimbedFloors, 12);

	// 0층 — 회색 「오르지 못했습니다」, 보상 없음, 멈춘 층 = 첫 층
	FSkylineRunResult Zero;
	Zero.FromFloor = 37;
	Zero.ReachedFloor = 37;
	Zero.TeamPower = 400.f;
	Zero.StopFloor = 38;
	Zero.StopRequirement = 500.f;
	FSkylineFloorBeat& Fail = Zero.Floors.AddDefaulted_GetRef();
	Fail.Floor = 38;
	Fail.Requirement = 500.f;
	Fail.EffectivePower = 450.f;
	Zero.Aces = { MakeAce(4, 400.f) };
	View = FSkylineResultView::Build(Zero, 37, 100);
	TestEqual(TEXT("0층 = NoClimb"), View.Band, ESkylineResultBand::NoClimb);
	TestEqual(TEXT("0층 돌파 수 0"), View.ClimbedFloors, 0);
	TestEqual(TEXT("0층 멈춘 층 38"), View.StopFloor, 38);
	TestFalse(TEXT("38층은 보스 아님"), View.bStopBoss);
	TestEqual(TEXT("0층 부족 50"), View.Shortfall, 50.f);
	TestEqual(TEXT("0층 보상 없음"), View.Rewards.Num(), 0);

	// 최고 층 도달 — 멈춘 층·부족분 대신 정상 정복
	FSkylineRunResult Summit;
	Summit.FromFloor = 94;
	Summit.ReachedFloor = 100;
	Summit.StopFloor = 0;
	for (int32 Floor = 95; Floor <= 100; ++Floor)
	{
		FSkylineFloorBeat& Beat = Summit.Floors.AddDefaulted_GetRef();
		Beat.Floor = Floor;
		Beat.bPassed = true;
	}
	View = FSkylineResultView::Build(Summit, 94, 100);
	TestTrue(TEXT("100층 = 정상 정복"), View.bSummit);
	TestEqual(TEXT("정상이면 멈춘 층 없음"), View.StopFloor, 0);
	TestEqual(TEXT("정상이면 부족분 0"), View.Shortfall, 0.f);
	TestEqual(TEXT("정상도 신기록 띠"), View.Band, ESkylineResultBand::NewRecord);
	TestEqual(TEXT("최고 층 값 전달"), View.MaxFloor, 100);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FCGRSkylineLobbyBlockTitleTest,
	"CGR.SideContent.Skyline.LobbyView.BlockTitle",
	EAutomationTestFlags::ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FCGRSkylineLobbyBlockTitleTest::RunTest(const FString& Parameters)
{
	// 본사 레벨·탑 이름은 라이브 DT 에서 — 메뉴 해금(DT_MenuUnlock)·탑 DT 를 고치면 문구가 같이 따라온다
	const TStrongObjectPtr<UTableManagerSubsystem> Tables(NewObject<UTableManagerSubsystem>(NewObject<UGameInstance>()));
	FSkylineSubsystemTestAccessor::InitTables(*Tables);
	const int32 RequiredHQLevel = USideContentSubsystem::ReadSkylineRequiredHQLevel(Tables.Get());
	TestTrue(TEXT("DT_MenuUnlock SkylineTile 행 = 본사 잠금 레벨 > 0"), RequiredHQLevel > 0);
	const FSkylineTowerRow* AllStarRow = Tables->GetSkylineTower(TEXT("AllStar"));
	const FSkylineTowerRow* GameRow = Tables->GetSkylineTower(TEXT("Game"));
	if (!TestNotNull(TEXT("AllStar 탑 행"), AllStarRow) || !TestNotNull(TEXT("Game 탑 행"), GameRow)) return false;

	FSkylineLobbyView View;
	View.NextFloor = 10;
	View.Shortfall = 18.6f;
	View.Verdict = ESkylineLobbyVerdict::Blocked;
	View.RequiredHQLevel = RequiredHQLevel;

	auto Title = [&View, GameRow](ESkylineBlockReason Block, const FSkylineTowerRow* Tower = nullptr)
	{
		View.Block = Block;
		return FSkylineLobbyView::MakeBlockTitle(View, Tower ? Tower : GameRow).ToString();
	};

	View.bNextFloorBoss = true;
	TestEqual(TEXT("보스 층 파워 부족(반올림)"), Title(ESkylineBlockReason::PowerShort), FString(TEXT("10층 랜드마크 · 파워 19 부족")));
	View.bNextFloorBoss = false;
	TestEqual(TEXT("일반 층 파워 부족"), Title(ESkylineBlockReason::PowerShort), FString(TEXT("10층 · 파워 19 부족")));
	TestEqual(TEXT("입장권"), Title(ESkylineBlockReason::NoEntry), FString(TEXT("입장권이 부족합니다")));
	TestEqual(TEXT("에이스 없음"), Title(ESkylineBlockReason::NoAce), FString(TEXT("출전할 에이스가 없습니다")));
	TestEqual(TEXT("최고 층 = 정상 정복"), Title(ESkylineBlockReason::MaxFloor), FString(TEXT("정상 정복")));
	TestEqual(TEXT("본사 잠금 = DT 레벨"), Title(ESkylineBlockReason::HQLocked),
		FString::Printf(TEXT("본사 Lv.%d에 열립니다"), RequiredHQLevel));
	TestEqual(TEXT("산업 잠금"), Title(ESkylineBlockReason::IndustryLocked), FString(TEXT("아직 열리지 않은 산업입니다")));
	const FString AllStarLocked = Title(ESkylineBlockReason::IndustryLocked, AllStarRow);
	TestTrue(TEXT("콜라보 타워 잠금 = 탑 DT DisplayName 으로 시작"), AllStarLocked.StartsWith(AllStarRow->DisplayName.ToString()));
	TestTrue(TEXT("콜라보 타워 잠금 문구 꼬리"), AllStarLocked.EndsWith(TEXT(" 두 업종 이상의 빌딩이 필요합니다")));

	// 조사는 이름 끝 받침을 따른다
	FSkylineTowerRow Consonant;
	Consonant.bAllStar = true;
	Consonant.DisplayName = FText::FromString(TEXT("스카이탑"));
	TestEqual(TEXT("받침 있음 = 은"), Title(ESkylineBlockReason::IndustryLocked, &Consonant), FString(TEXT("스카이탑은 두 업종 이상의 빌딩이 필요합니다")));
	FSkylineTowerRow Vowel = Consonant;
	Vowel.DisplayName = FText::FromString(TEXT("콜라보 타워"));
	TestEqual(TEXT("받침 없음 = 는"), Title(ESkylineBlockReason::IndustryLocked, &Vowel), FString(TEXT("콜라보 타워는 두 업종 이상의 빌딩이 필요합니다")));
	TestTrue(TEXT("막힘 없음 = 빈 문구"), Title(ESkylineBlockReason::None).IsEmpty());

	View.Block = ESkylineBlockReason::MaxFloor;
	TestTrue(TEXT("MaxFloor = 정상(초록 띠)"), View.IsSummit());
	View.Block = ESkylineBlockReason::NoEntry;
	TestFalse(TEXT("다른 막힘은 정상 아님"), View.IsSummit());

	// 판정 제목 — 조건부 문구는 한 줄(코드로 줄을 나누지 않는다)
	View.Block = ESkylineBlockReason::None;
	View.NextFloor = 38;
	View.Verdict = ESkylineLobbyVerdict::Pass;
	TestEqual(TEXT("돌파 가능"), FSkylineLobbyView::MakeVerdictTitle(View, GameRow).ToString(), FString(TEXT("38층 돌파 가능")));
	View.Verdict = ESkylineLobbyVerdict::Lucky;
	const FString Lucky = FSkylineLobbyView::MakeVerdictTitle(View, GameRow).ToString();
	TestEqual(TEXT("조건부 돌파"), Lucky, FString(TEXT("38층 · 조건부 돌파")));
	TestFalse(TEXT("줄바꿈 하드코딩 없음"), Lucky.Contains(TEXT("\n")));
	View.Verdict = ESkylineLobbyVerdict::Blocked;
	View.Block = ESkylineBlockReason::NoEntry;
	TestEqual(TEXT("막힘이면 사유 문구"), FSkylineLobbyView::MakeVerdictTitle(View, GameRow).ToString(), FString(TEXT("입장권이 부족합니다")));
	return true;
}

#endif
