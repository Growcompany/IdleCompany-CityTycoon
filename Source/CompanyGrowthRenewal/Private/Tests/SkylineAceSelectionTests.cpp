#include "Data/SideContentRules.h"
#include "Data/SideSkylineAce.h"
#include "Data/SkylineResultView.h"
#include "Algo/Reverse.h"
#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace
{
	FEmployeeInstance MakeAceCandidate(int32 EmployeeID, int32 Level, int32 Stars, int32 SlotCount, int32 PrimarySlot, int32 PrimaryPoints)
	{
		FEmployeeInstance Employee;
		Employee.EmployeeID = EmployeeID;
		Employee.Level = Level;
		Employee.EnhancementLevel = Stars;
		Employee.DisciplinePoints.Init(0, SlotCount);
		if (Employee.DisciplinePoints.IsValidIndex(PrimarySlot))
		{
			Employee.DisciplinePoints[PrimarySlot] = PrimaryPoints;
		}
		return Employee;
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FCGRSkylineAceSelectionTest,
	"CGR.SideContent.Skyline.AceSelection",
	EAutomationTestFlags::ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FCGRSkylineAceSelectionTest::RunTest(const FString& Parameters)
{
	const int32 PlanSlot = static_cast<int32>(EProductionDiscipline::Plan);
	const int32 DevSlot = static_cast<int32>(EProductionDiscipline::Dev);

	// 주 분야 Plan 2명 → SoloPower 큰 쪽, Dev 후보 0명 → 빈 슬롯
	{
		TArray<FEmployeeInstance> Candidates;
		Candidates.Add(MakeAceCandidate(1, 5, 0, 6, PlanSlot, 10));
		Candidates.Add(MakeAceCandidate(2, 1, 0, 6, PlanSlot, 30));

		const TArray<FSkylineAce> Aces = FSideContentRules::SelectIndustryAces(Candidates, ECompanyType::Game, 6);
		TestEqual(TEXT("결과 길이 = 슬롯 수"), Aces.Num(), 6);
		if (Aces.Num() == 6)
		{
			TestEqual(TEXT("Plan 에이스 = 파워 큰 쪽"), Aces[PlanSlot].EmployeeID, 2);
			TestEqual(TEXT("Plan 에이스 파워 = SoloPower 반올림"), Aces[PlanSlot].Power, FSideContentRules::RoundSkylinePower(FSideContentRules::SoloPower(Candidates[1], EProductionDiscipline::Plan)));
			TestEqual(TEXT("Plan 에이스 슬롯"), Aces[PlanSlot].Slot, PlanSlot);
			TestEqual(TEXT("Plan 에이스 산업"), Aces[PlanSlot].Industry, ECompanyType::Game);
			TestTrue(TEXT("Dev 슬롯은 비어 있다"), Aces[DevSlot].IsEmpty());
			TestEqual(TEXT("빈 슬롯 파워 0"), Aces[DevSlot].Power, 0.f);
			TestEqual(TEXT("빈 슬롯도 자기 슬롯 번호"), Aces[DevSlot].Slot, DevSlot);
		}
	}

	// 동률(같은 점수·★) → Level 높은 쪽, Level 도 같으면 EmployeeID 작은 쪽
	// 기대 승자가 ID 는 더 크게 두어 ID 규칙만으로는 못 맞히게 하고, 입력 순서를 양방향으로 돌려 "먼저/나중 온 쪽" 규칙을 걸러낸다
	{
		TArray<FEmployeeInstance> Candidates;
		Candidates.Add(MakeAceCandidate(4, 3, 2, 6, PlanSlot, 20));
		Candidates.Add(MakeAceCandidate(7, 9, 2, 6, PlanSlot, 20));
		Candidates.Add(MakeAceCandidate(5, 4, 1, 6, DevSlot, 15));
		Candidates.Add(MakeAceCandidate(9, 4, 1, 6, DevSlot, 15));

		for (int32 Pass = 0; Pass < 2; ++Pass)
		{
			if (Pass == 1)
			{
				Algo::Reverse(Candidates);
			}
			const TArray<FSkylineAce> Aces = FSideContentRules::SelectIndustryAces(Candidates, ECompanyType::IT, 6);
			if (TestEqual(TEXT("동률 결과 길이"), Aces.Num(), 6))
			{
				TestEqual(*FString::Printf(TEXT("동률이면 Level 높은 쪽 (순서 %d)"), Pass), Aces[PlanSlot].EmployeeID, 7);
				TestEqual(*FString::Printf(TEXT("Level 도 같으면 ID 작은 쪽 (순서 %d)"), Pass), Aces[DevSlot].EmployeeID, 5);
			}
		}
	}

	// 분야 점수 전부 0 인 직원은 어느 슬롯에도 없다
	{
		TArray<FEmployeeInstance> Candidates;
		Candidates.Add(MakeAceCandidate(11, 10, 5, 6, INDEX_NONE, 0));

		FEmployeeInstance NoProfile;
		NoProfile.EmployeeID = 12;
		Candidates.Add(NoProfile);

		const TArray<FSkylineAce> Aces = FSideContentRules::SelectIndustryAces(Candidates, ECompanyType::Game, 6);
		for (const FSkylineAce& Ace : Aces)
		{
			TestTrue(TEXT("분야 없는 직원은 슬롯을 차지하지 않는다"), Ace.IsEmpty());
		}
	}

	// 제조(SlotCount 3) → 길이 3, 슬롯 3~5 가 주 분야인 직원은 무시
	{
		TArray<FEmployeeInstance> Candidates;
		Candidates.Add(MakeAceCandidate(21, 1, 0, 3, 0, 8));
		Candidates.Add(MakeAceCandidate(22, 1, 0, 6, 4, 50));

		const TArray<FSkylineAce> Aces = FSideContentRules::SelectIndustryAces(Candidates, ECompanyType::Electronics, 3);
		if (TestEqual(TEXT("제조 결과 길이 3"), Aces.Num(), 3))
		{
			TestEqual(TEXT("제조 슬롯 0 에이스"), Aces[0].EmployeeID, 21);
			for (const FSkylineAce& Ace : Aces)
			{
				TestNotEqual(TEXT("슬롯 범위 밖 직원은 뽑히지 않는다"), Ace.EmployeeID, 22);
			}
		}
	}

	// 한 직원이 두 슬롯에 나타나지 않는다
	{
		TArray<FEmployeeInstance> Candidates;
		FEmployeeInstance Generalist = MakeAceCandidate(31, 3, 0, 6, PlanSlot, 40);
		Generalist.DisciplinePoints[DevSlot] = 39;
		Candidates.Add(Generalist);

		const TArray<FSkylineAce> Aces = FSideContentRules::SelectIndustryAces(Candidates, ECompanyType::Game, 6);
		int32 Appearances = 0;
		for (const FSkylineAce& Ace : Aces)
		{
			if (Ace.EmployeeID == 31) ++Appearances;
		}
		TestEqual(TEXT("한 직원은 한 슬롯에만"), Appearances, 1);
	}

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FCGRSkylineCollabBuildingsTest,
	"CGR.SideContent.Skyline.CollabBuildings",
	EAutomationTestFlags::ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FCGRSkylineCollabBuildingsTest::RunTest(const FString& Parameters)
{
	auto InBuilding = [](FEmployeeInstance Employee, int32 BuildingIndex)
	{
		Employee.AssignedBuildingIndex = BuildingIndex;
		return Employee;
	};
	const TArray<ECompanyType> Launch = { ECompanyType::Game, ECompanyType::IT, ECompanyType::Electronics, ECompanyType::Automobile };

	// 업종마다 합산 파워가 가장 큰 빌딩 1곳 — 1인 에이스가 센 빌딩보다 여럿이 합친 빌딩이 이긴다
	{
		TMap<int32, ECompanyType> BuildingIndustry;
		BuildingIndustry.Add(10, ECompanyType::Game);
		BuildingIndustry.Add(11, ECompanyType::Game);
		BuildingIndustry.Add(20, ECompanyType::IT);
		BuildingIndustry.Add(40, ECompanyType::Automobile);

		TArray<FEmployeeInstance> Candidates;
		Candidates.Add(InBuilding(MakeAceCandidate(1, 5, 0, 6, 0, 30), 10));
		Candidates.Add(InBuilding(MakeAceCandidate(2, 3, 0, 6, 1, 25), 10));
		Candidates.Add(InBuilding(MakeAceCandidate(3, 2, 1, 6, 0, 12), 10));
		Candidates.Add(InBuilding(MakeAceCandidate(4, 9, 0, 6, 2, 40), 11));
		Candidates.Add(InBuilding(MakeAceCandidate(5, 4, 0, 6, 3, 20), 20));
		// 주 분야가 없는 직원만 있는 자동차 빌딩, 무소속·업종 모르는 빌딩 소속의 센 직원
		Candidates.Add(InBuilding(MakeAceCandidate(6, 9, 5, 3, INDEX_NONE, 0), 40));
		Candidates.Add(InBuilding(MakeAceCandidate(7, 20, 6, 6, 0, 90), INDEX_NONE));
		Candidates.Add(InBuilding(MakeAceCandidate(8, 20, 6, 6, 0, 90), 99));

		auto Solo = [&Candidates](int32 Index)
		{
			return FSideContentRules::SoloPower(Candidates[Index], static_cast<EProductionDiscipline>(GetPrimaryDisciplineSlot(Candidates[Index])));
		};
		const float Building10 = Solo(0) + Solo(1) + Solo(2);
		const float Building11 = Solo(3);
		TestTrue(TEXT("전제: 3명 빌딩 합산 > 1명 에이스 빌딩"), Building10 > Building11);
		TestTrue(TEXT("전제: 1명 에이스가 3명 빌딩의 누구보다 세다"), Building11 > Solo(0));

		const TArray<FSkylineAce> Teams = FSideContentRules::SelectCollabBuildings(Candidates, BuildingIndustry, Launch);
		if (TestEqual(TEXT("결과 길이 = 업종 수"), Teams.Num(), 4))
		{
			TestEqual(TEXT("게임 칸 = 합산 큰 빌딩"), Teams[0].BuildingIndex, 10);
			TestEqual(TEXT("게임 칸 파워 = 소속 직원 SoloPower 합의 반올림 한 번"), Teams[0].Power, FSideContentRules::RoundSkylinePower(Building10));
			TestEqual(TEXT("게임 칸 직원 수"), Teams[0].MemberCount, 3);
			TestEqual(TEXT("게임 칸 대표 = 그 빌딩에서 가장 약한 직원"), Teams[0].EmployeeID, 3);
			TestEqual(TEXT("게임 칸 업종"), Teams[0].Industry, ECompanyType::Game);
			TestEqual(TEXT("게임 칸 순번"), Teams[0].Slot, 0);
			TestTrue(TEXT("게임 칸은 빌딩 칸"), Teams[0].IsBuilding() && !Teams[0].IsEmpty());

			TestEqual(TEXT("IT 칸 = 유일한 IT 빌딩"), Teams[1].BuildingIndex, 20);
			TestEqual(TEXT("IT 칸 1명"), Teams[1].MemberCount, 1);
			TestEqual(TEXT("IT 칸 대표"), Teams[1].EmployeeID, 5);
			TestEqual(TEXT("IT 칸 순번"), Teams[1].Slot, 1);

			TestTrue(TEXT("전자 = 빌딩 없음 → 빈 칸"), Teams[2].IsEmpty() && !Teams[2].IsBuilding());
			TestEqual(TEXT("빈 칸도 자기 업종"), Teams[2].Industry, ECompanyType::Electronics);
			TestEqual(TEXT("빈 칸도 자기 순번"), Teams[2].Slot, 2);
			TestEqual(TEXT("빈 칸 파워 0"), Teams[2].Power, 0.f);
			TestEqual(TEXT("빈 칸 직원 0"), Teams[2].MemberCount, 0);

			TestTrue(TEXT("자동차 = 출전 가능 직원 0 → 빈 칸"), Teams[3].IsEmpty() && !Teams[3].IsBuilding());
			TestEqual(TEXT("자동차 빈 칸 업종"), Teams[3].Industry, ECompanyType::Automobile);
		}
		for (const FSkylineAce& Team : Teams)
		{
			TestNotEqual(TEXT("무소속 직원은 출전하지 않는다"), Team.EmployeeID, 7);
			TestNotEqual(TEXT("업종 모르는 빌딩 직원은 출전하지 않는다"), Team.EmployeeID, 8);
			TestNotEqual(TEXT("업종 모르는 빌딩은 칸이 아니다"), Team.BuildingIndex, 99);
		}
	}

	// 합산·인원 동률 → BuildingIndex 작은 쪽, 가장 약한 직원 동률 → EmployeeID 작은 쪽. 입력 순서와 무관.
	{
		TMap<int32, ECompanyType> BuildingIndustry;
		BuildingIndustry.Add(51, ECompanyType::Game);
		BuildingIndustry.Add(50, ECompanyType::Game);

		TArray<FEmployeeInstance> Candidates;
		Candidates.Add(InBuilding(MakeAceCandidate(64, 2, 0, 6, 0, 20), 51));
		Candidates.Add(InBuilding(MakeAceCandidate(63, 2, 0, 6, 1, 10), 51));
		Candidates.Add(InBuilding(MakeAceCandidate(62, 2, 0, 6, 0, 20), 50));
		Candidates.Add(InBuilding(MakeAceCandidate(65, 2, 0, 6, 2, 10), 50));
		Candidates.Add(InBuilding(MakeAceCandidate(61, 2, 0, 6, 3, 10), 50));
		Candidates.Add(InBuilding(MakeAceCandidate(66, 2, 0, 6, 4, 10), 51));

		for (int32 Pass = 0; Pass < 2; ++Pass)
		{
			if (Pass == 1) Algo::Reverse(Candidates);
			const TArray<FSkylineAce> Teams = FSideContentRules::SelectCollabBuildings(Candidates, BuildingIndustry, { ECompanyType::Game });
			if (TestEqual(TEXT("동률 결과 길이"), Teams.Num(), 1))
			{
				TestEqual(*FString::Printf(TEXT("합산·인원 동률이면 BuildingIndex 작은 쪽 (순서 %d)"), Pass), Teams[0].BuildingIndex, 50);
				TestEqual(*FString::Printf(TEXT("가장 약한 직원 동률이면 ID 작은 쪽 (순서 %d)"), Pass), Teams[0].EmployeeID, 61);
				TestEqual(*FString::Printf(TEXT("동률 빌딩 직원 수 (순서 %d)"), Pass), Teams[0].MemberCount, 3);
			}
		}
	}

	// 합산 동률·인원 다름 → 직원 많은 쪽(그 빌딩의 BuildingIndex 가 더 커도). 인덱스 규칙만으로는 못 맞히게 많은 쪽을 큰 번호로 둔다.
	// 합산이 정확히 같아지도록 큰 파워(약 1.1억, float 칸 폭 8)에 작은 파워(약 2.9)를 더해 부동소수 반올림으로 흡수시킨다
	{
		TMap<int32, ECompanyType> BuildingIndustry;
		BuildingIndustry.Add(80, ECompanyType::Game);
		BuildingIndustry.Add(81, ECompanyType::Game);

		TArray<FEmployeeInstance> Candidates;
		Candidates.Add(InBuilding(MakeAceCandidate(91, 1, 0, 6, 0, 290), 80));
		Candidates.Add(InBuilding(MakeAceCandidate(92, 1, 0, 6, 0, 290), 81));
		Candidates.Add(InBuilding(MakeAceCandidate(93, 1, 0, 6, 1, 1), 81));

		const float Big = FSideContentRules::SoloPower(Candidates[0], EProductionDiscipline::Plan);
		const float Small = FSideContentRules::SoloPower(Candidates[2], EProductionDiscipline::Dev);
		TestTrue(TEXT("전제: 큰 파워 + 작은 파워 = 큰 파워(정확히 같은 합산)"), Small > 0.f && Big + Small == Big && Small + Big == Big);

		for (int32 Pass = 0; Pass < 2; ++Pass)
		{
			if (Pass == 1) Algo::Reverse(Candidates);
			const TArray<FSkylineAce> Teams = FSideContentRules::SelectCollabBuildings(Candidates, BuildingIndustry, { ECompanyType::Game });
			if (TestEqual(TEXT("인원 동률 시험 결과 길이"), Teams.Num(), 1))
			{
				TestEqual(*FString::Printf(TEXT("합산 동률이면 직원 많은 빌딩(번호가 커도) (순서 %d)"), Pass), Teams[0].BuildingIndex, 81);
				TestEqual(*FString::Printf(TEXT("직원 많은 빌딩 인원 2 (순서 %d)"), Pass), Teams[0].MemberCount, 2);
			}
		}
	}

	// 칸 순서 = 넘겨준 업종 순서, 업종이 없으면 빈 결과
	{
		TMap<int32, ECompanyType> BuildingIndustry;
		BuildingIndustry.Add(70, ECompanyType::Game);
		const TArray<FEmployeeInstance> Candidates = { InBuilding(MakeAceCandidate(71, 1, 0, 6, 0, 5), 70) };

		const TArray<FSkylineAce> Teams = FSideContentRules::SelectCollabBuildings(Candidates, BuildingIndustry, { ECompanyType::Automobile, ECompanyType::Game });
		if (TestEqual(TEXT("업종 2개 = 칸 2개"), Teams.Num(), 2))
		{
			TestEqual(TEXT("첫 칸 = 넘긴 첫 업종"), Teams[0].Industry, ECompanyType::Automobile);
			TestTrue(TEXT("첫 칸은 빈 칸"), Teams[0].IsEmpty());
			TestEqual(TEXT("둘째 칸 = 게임 빌딩"), Teams[1].BuildingIndex, 70);
		}
		TestEqual(TEXT("업종 없음 = 빈 결과"), FSideContentRules::SelectCollabBuildings(Candidates, BuildingIndustry, TArray<ECompanyType>()).Num(), 0);
	}

	return true;
}

#endif
