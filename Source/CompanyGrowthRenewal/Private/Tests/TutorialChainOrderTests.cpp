#include "Misc/AutomationTest.h"
#include "Table/MissionTable.h"
#include "Table/BuildableCardTable.h"
#include "Table/BuildingData.h"
#include "Manager/MissionGuidePhases.h"
#include "Data/TutorialDerivedMissionRules.h"

#if WITH_DEV_AUTOMATION_TESTS

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FCGRTutorialChainOrderTest,
	"CGR.Tutorial.ChainOrder",
	EAutomationTestFlags::ApplicationContextMask | EAutomationTestFlags::ProductFilter)

namespace
{
	void TestDerivedRules(FAutomationTestBase& Test)
	{
		using FRules = FTutorialDerivedMissionRules;

		Test.TestEqual(TEXT("상태·래치형 Amount 0 은 하나 이상으로 읽는다"), FRules::ResolveTarget(0), 1);
		Test.TestEqual(TEXT("레벨형 Amount 는 목표 레벨 그대로"), FRules::ResolveTarget(2), 2);

		Test.TestFalse(TEXT("공장 작업속도만 Lv2 면 미완"), FRules::AreFactoryStatsReached(2, 1, 2));
		Test.TestTrue(TEXT("공장 작업속도·생산능력 둘 다 Lv2 면 완료"), FRules::AreFactoryStatsReached(2, 2, 2));

		Test.TestFalse(TEXT("빌드업 직후 패널이 열려 있으면 층 상승 연출을 기다린다"),
			FRules::IsFloorRaiseDone(1, 1, /*SignalAt=*/10.0, /*Now=*/11.0, /*bManagePanelOpen=*/true));
		Test.TestTrue(TEXT("빌드업 2초 뒤에는 패널이 열려 있어도 완료"),
			FRules::IsFloorRaiseDone(1, 1, 10.0, 12.0, true));
		Test.TestTrue(TEXT("패널을 닫으면 층이 보이므로 바로 완료"),
			FRules::IsFloorRaiseDone(1, 1, 10.0, 10.5, false));
		Test.TestTrue(TEXT("재접속(신호 없음)은 기다리지 않는다"),
			FRules::IsFloorRaiseDone(1, 1, -1.0, 0.0, true));
		Test.TestFalse(TEXT("층이 모자라면 미완"),
			FRules::IsFloorRaiseDone(0, 1, -1.0, 0.0, false));
		Test.TestTrue(TEXT("맵 이동으로 월드 시계가 되돌아가도 갇히지 않는다"),
			FRules::HasPresentationElapsed(50.0, 3.0, 2.0));

		Test.TestFalse(TEXT("철거 직후는 붕괴 연출을 기다린다"), FRules::IsDemolishDone(true, 5.0, 7.0));
		Test.TestTrue(TEXT("철거 4초 뒤 완료"), FRules::IsDemolishDone(true, 5.0, 9.0));
		Test.TestFalse(TEXT("정리된 회사가 없으면 미완"), FRules::IsDemolishDone(false, -1.0, 100.0));

		Test.TestFalse(TEXT("본사 레벨이 모자라면 미완"), FRules::IsHQLevelUpDone(1, 2, -1.0, 0.0));
		Test.TestFalse(TEXT("레벨업 직후는 축하 연출을 기다린다"), FRules::IsHQLevelUpDone(2, 2, 10.0, 11.0));
		Test.TestTrue(TEXT("레벨업 2초 뒤 완료"), FRules::IsHQLevelUpDone(2, 2, 10.0, 12.0));
		Test.TestTrue(TEXT("재접속(신호 없음)이면 이미 오른 레벨로 바로 완료"), FRules::IsHQLevelUpDone(3, 2, -1.0, 0.0));

		const TArray<int32> Owned = { 7, 2, 2, INDEX_NONE, 11 };
		Test.TestEqual(TEXT("첫 회사 = 가장 작은 BuildingIndex"), FRules::ResolveCompanyIndexByOrder(Owned, 1), 2);
		Test.TestEqual(TEXT("두 번째 회사 = 다음으로 지은 회사(중복 제외)"), FRules::ResolveCompanyIndexByOrder(Owned, 2), 7);
		Test.TestEqual(TEXT("세 번째 회사"), FRules::ResolveCompanyIndexByOrder(Owned, 3), 11);
		Test.TestEqual(TEXT("없는 순서는 INDEX_NONE"), FRules::ResolveCompanyIndexByOrder(Owned, 4), static_cast<int32>(INDEX_NONE));
		Test.TestEqual(TEXT("순서 0 이하는 첫 회사로 읽는다"), FRules::ResolveCompanyIndexByOrder(Owned, 0), 2);
		Test.TestEqual(TEXT("회사가 없으면 INDEX_NONE"), FRules::ResolveCompanyIndexByOrder(TArray<int32>(), 1), static_cast<int32>(INDEX_NONE));

		Test.TestFalse(TEXT("메뉴를 열기 전에는 미완"), FRules::IsMenuTourDone(false, false));
		Test.TestFalse(TEXT("메뉴를 열었어도 프롬프트가 열려 있으면 미완"), FRules::IsMenuTourDone(true, true));
		Test.TestTrue(TEXT("메뉴를 한 번 열고 닫으면 완료"), FRules::IsMenuTourDone(true, false));

		Test.TestTrue(TEXT("본사 축하 창은 아무 데나 눌러 닫는다"),
			FRules::IsTapAnywhereStep(EMissionConditionType::ReachHQLevel, HQLevelUpGuide::WatchLevelUp));
		Test.TestFalse(TEXT("본사 [레벨업]은 그 버튼만 누르게 막는다"),
			FRules::IsTapAnywhereStep(EMissionConditionType::ReachHQLevel, HQLevelUpGuide::PressLevelUp));

		Test.TestTrue(TEXT("M13 책상 [배치]는 배치 확정 걸음"),
			FRules::IsPlacementConfirmStep(EMissionConditionType::PlaceSecondDesk, SecondDeskGuide::Confirm));
		Test.TestTrue(TEXT("M20 그림 [배치]는 배치 확정 걸음"),
			FRules::IsPlacementConfirmStep(EMissionConditionType::PlaceFirstPainting, PaintingGuide::Confirm));
		Test.TestTrue(TEXT("M22 건물 [배치]는 배치 확정 걸음"),
			FRules::IsPlacementConfirmStep(EMissionConditionType::BuildSecondBuilding, SecondBuildingGuide::PlaceBuilding));
		Test.TestTrue(TEXT("M30 IT 건물 [배치]도 배치 확정 걸음"),
			FRules::IsPlacementConfirmStep(EMissionConditionType::BuildIndustry, SecondBuildingGuide::PlaceBuilding));
		const FGuid GiftHat = FGuid::NewGuid();
		const FGuid PulledHat = FGuid::NewGuid();
		const TArray<FName> WornAtStart = { FName(TutorialDerivedLatch::EquipBaseline), FRules::MakeEquipHadLatch(GiftHat) };
		Test.TestEqual(TEXT("M19 같은 부위 [교체]도 새 장비 장착"), FRules::CountNewlyWornEquipment({ PulledHat }, WornAtStart), 1);
		Test.TestEqual(TEXT("M19 시작 때 끼던 장비만이면 아직"), FRules::CountNewlyWornEquipment({ GiftHat }, WornAtStart), 0);
		Test.TestEqual(TEXT("M19 다른 부위에 더 끼면 새 장비 1"), FRules::CountNewlyWornEquipment({ GiftHat, PulledHat }, WornAtStart), 1);
		Test.TestTrue(TEXT("M13 마지막 하나 [배치]도 배치 확정 걸음"),
			FRules::IsPlacementConfirmStep(EMissionConditionType::PlaceSecondDesk, SecondDeskGuide::ConfirmMore));
		Test.TestTrue(TEXT("채용 중 빈 책상 [배치]도 배치 확정 걸음"),
			FRules::IsPlacementConfirmStep(EMissionConditionType::RecruitGoalDiscipline, RecruitDisciplineGuide::ConfirmVacantDesk));
		Test.TestFalse(TEXT("채용 중 책상 카드 고르기는 배치 확정이 아니다"),
			FRules::IsPlacementConfirmStep(EMissionConditionType::RecruitGoalDiscipline, RecruitDisciplineGuide::PickVacantDesk));
		Test.TestFalse(TEXT("카드 고르기는 배치 확정이 아니다"),
			FRules::IsPlacementConfirmStep(EMissionConditionType::PlaceSecondDesk, SecondDeskGuide::PickDesk));
		Test.TestFalse(TEXT("M4 페이즈 경로는 이 규칙을 쓰지 않는다"),
			FRules::IsPlacementConfirmStep(EMissionConditionType::PlaceDesks, DeskGuide::Confirm));

		Test.TestTrue(TEXT("M10 자금 강화 걸음은 구매 걸음"),
			FRules::IsPurchaseStep(EMissionConditionType::EnhanceBuildingStat, EnhanceStatGuide::PressEnhance));
		Test.TestFalse(TEXT("장소 이동 걸음은 구매 걸음이 아니다"),
			FRules::IsPurchaseStep(EMissionConditionType::EnhanceBuildingStat, EnhanceStatGuide::ExitOffice));
		Test.TestTrue(TEXT("M29 [레벨업]은 구매 걸음 ― 꺼져 있으면 부족 문구"),
			FRules::IsPurchaseStep(EMissionConditionType::ReachHQLevel, HQLevelUpGuide::PressLevelUp));
		Test.TestFalse(TEXT("M29 축하 관찰은 구매 걸음이 아니다"),
			FRules::IsPurchaseStep(EMissionConditionType::ReachHQLevel, HQLevelUpGuide::WatchLevelUp));
		Test.TestTrue(TEXT("채용 미션 [빌드업]은 구매 걸음(벽돌) ― 꺼져 있으면 부족 문구"),
			FRules::IsPurchaseStep(EMissionConditionType::RecruitGoalDiscipline, RecruitDisciplineGuide::PressBuildUp));
		Test.TestTrue(TEXT("M30 IT 건물 카드는 구매 걸음(벽돌)"),
			FRules::IsPurchaseStep(EMissionConditionType::BuildIndustry, SecondBuildingGuide::PickBuilding));

		const TArray<FName> Saved = { FName(TutorialDerivedLatch::MenuSeen) };
		Test.TestEqual(TEXT("같은 미션이면 래치 복원"),
			FRules::ResolveRestoredLatches(TEXT("M33_MenuTour"), TEXT("M33_MenuTour"), true, Saved).Num(), 1);
		Test.TestEqual(TEXT("다른 미션(점프)이면 래치 버림"),
			FRules::ResolveRestoredLatches(TEXT("M33_MenuTour"), TEXT("M31_LevelUpHQ"), true, Saved).Num(), 0);
		Test.TestEqual(TEXT("도출형이 아니면 래치 버림"),
			FRules::ResolveRestoredLatches(TEXT("M7_CollectRevenue"), TEXT("M7_CollectRevenue"), false, Saved).Num(), 0);
	}
}

bool FCGRTutorialChainOrderTest::RunTest(const FString& Parameters)
{
	TestDerivedRules(*this);

	// 아래는 DT_Mission 재임포트 뒤에만 통과한다 — CSV 가 아니라 실제 에셋이 체인을 정한다
	const UDataTable* Missions = LoadObject<UDataTable>(nullptr, TEXT("/Game/CompanyGrowth/Table/Mission/DT_Mission.DT_Mission"));
	if (!TestNotNull(TEXT("DT_Mission"), Missions))
	{
		return false;
	}
	const UDataTable* Buildables = LoadObject<UDataTable>(nullptr,
		TEXT("/Game/CompanyGrowth/Table/Building/BuildableTable.BuildableTable"));
	if (!TestNotNull(TEXT("실제 건설비 DT_BuildableCard"), Buildables)) return false;
	const FMissionTable* Opening = Missions->FindRow<FMissionTable>(TEXT("M1_CollectBricks"), TEXT("TutorialChainOrderTest"), false);
	const FBuildableCardTable* Starter = Buildables->FindRow<FBuildableCardTable>(TEXT("B1"), TEXT("TutorialChainOrderTest"), false);
	if (!TestNotNull(TEXT("M1 벽돌 목표"), Opening) || !TestNotNull(TEXT("B1 첫 건물 카드"), Starter)) return false;
	TestTrue(TEXT("M1 직접 모은 벽돌로 B1 실제 건설비를 감당한다"),
		Opening->ConditionType == EMissionConditionType::CollectBricks
		&& Starter->ConstructionCosts.Num() == 1
		&& Starter->ConstructionCosts[0].ResourceType == EResourceType::Brick
		&& Opening->ConditionAmount >= Starter->ConstructionCosts[0].Cost);
	TestEqual(TEXT("M1 수집 뒤 공장 강화 없이 첫 회사 건설"), Opening->NextMissionID, FName(TEXT("M3_BuildFirstCompany")));
	TestNull(TEXT("M2 공장 강화 행은 체인뿐 아니라 표에서도 제거"),
		Missions->FindRow<FMissionTable>(TEXT("M2_UpgradeFactory"), TEXT("TutorialChainOrderTest"), false));

	// 건설비는 해금 레벨 순으로만 오른다(§8.30) ― 표를 손볼 때 앞뒤가 뒤집히면 건설 창 정렬과 성장 곡선이 함께 깨진다
	const UDataTable* BuildingRows = LoadObject<UDataTable>(nullptr,
		TEXT("/Game/CompanyGrowth/Table/Building/BuildingDataTable.BuildingDataTable"));
	if (!TestNotNull(TEXT("빌딩 해금 표"), BuildingRows)) return false;
	TArray<TPair<int32, int64>> CostByLevel;
	Buildables->ForeachRow<FBuildableCardTable>(TEXT("TutorialChainOrderTest"),
		[&CostByLevel, BuildingRows](const FName& BuildableKey, const FBuildableCardTable& Card)
		{
			const FBuildingData* Building = BuildingRows->FindRow<FBuildingData>(BuildableKey, TEXT("TutorialChainOrderTest"), false);
			if (Building && Card.ConstructionCosts.Num() == 1)
			{
				CostByLevel.Emplace(Building->RequiredHQLevel, static_cast<int64>(Card.ConstructionCosts[0].Cost));
			}
		});
	CostByLevel.Sort([](const TPair<int32, int64>& A, const TPair<int32, int64>& B) { return A.Key < B.Key; });
	TestTrue(TEXT("건물 40종 해금 레벨·건설비가 모두 읽힌다"), CostByLevel.Num() == 40);
	for (int32 CostIndex = 1; CostIndex < CostByLevel.Num(); ++CostIndex)
	{
		TestTrue(*FString::Printf(TEXT("해금 Lv%d 건설비가 앞 단계보다 비싸다"), CostByLevel[CostIndex].Key),
			CostByLevel[CostIndex].Value > CostByLevel[CostIndex - 1].Value);
	}

	TArray<FName> Chain;
	TSet<FName> Visited;
	FName MissionID = TEXT("M1_CollectBricks");
	while (!MissionID.IsNone())
	{
		if (!TestFalse(*FString::Printf(TEXT("체인 순환 없음: %s"), *MissionID.ToString()), Visited.Contains(MissionID)))
		{
			return false;
		}
		Visited.Add(MissionID);
		const FMissionTable* Row = Missions->FindRow<FMissionTable>(MissionID, TEXT("TutorialChainOrderTest"));
		if (!TestNotNull(*FString::Printf(TEXT("체인 행 존재: %s"), *MissionID.ToString()), Row))
		{
			return false;
		}
		Chain.Add(MissionID);
		MissionID = Row->NextMissionID;
	}

	TestEqual(*FString::Printf(TEXT("M1 에서 None 까지 %d미션"), TutorialMissionChainLength), Chain.Num(), TutorialMissionChainLength);
	TestEqual(TEXT("DT 행이 전부 체인에 걸려 있다"), Missions->GetRowNames().Num(), Chain.Num());
	const FName FirstLaunchID(TEXT("M7_InHouseProject"));
	const FName FirstAccelerateID(TEXT("M38_AccelerateFirstOperation"));
	const FName DeskUpgradeID(TEXT("M20_UpgradeDesk"));
	const FName FirstCompanyGameID(TEXT("M22_LaunchGame2"));
	const FName AcquisitionID(TEXT("M27_AcquireCompany"));
	const FName ReinvestID(TEXT("M35_ReinvestFactory"));
	const int32 FirstLaunchIndex = Chain.IndexOfByKey(FirstLaunchID);
	const int32 DeskUpgradeIndex = Chain.IndexOfByKey(DeskUpgradeID);
	const int32 FirstCompanyGameIndex = Chain.IndexOfByKey(FirstCompanyGameID);
	// 첫 출시 직후 가속으로 운영을 끝내고 번 돈으로 공장을 키워 모은 벽돌로 층을 올린다 ― 회사 자금 강화는 시키지 않고 특성으로
	TestTrue(TEXT("M7 뒤 첫 운영 가속 → 공장 다시 키우기 → 층 올리기 → 특성 장착"),
		FirstLaunchIndex != INDEX_NONE
		&& Chain.IndexOfByKey(FirstAccelerateID) == FirstLaunchIndex + 1
		&& Chain.IndexOfByKey(ReinvestID) == FirstLaunchIndex + 2
		&& Chain.IndexOfByKey(FName(TEXT("M9_RaiseFloor"))) == FirstLaunchIndex + 3
		&& Chain.IndexOfByKey(FName(TEXT("M11_EquipTrait"))) == FirstLaunchIndex + 4);
	TestFalse(TEXT("회사 자금 강화 미션은 체인에 없다"), Chain.Contains(FName(TEXT("M10_EnhanceCompany"))));
	// 사무실 장식(그림 걸기)은 성장 목표 G7 이 맡는다 ― 책상 강화 다음 바로 첫 회사의 두 번째 게임
	TestTrue(TEXT("책상 강화 다음 바로 첫 회사의 두 번째 게임"),
		DeskUpgradeIndex != INDEX_NONE && FirstCompanyGameIndex == DeskUpgradeIndex + 1);
	// 두 번째 게임 운영은 가속하지 않는다 ― 도시에서 운영 수익을 짚은 뒤 바로 인수로 이어진다
	TestTrue(TEXT("M22 다음은 바로 인수"),
		FirstCompanyGameIndex != INDEX_NONE && Chain.IndexOfByKey(AcquisitionID) == FirstCompanyGameIndex + 1);
	TestFalse(TEXT("두 번째 운영 가속 미션은 체인에 없다"), Chain.Contains(FName(TEXT("M34_AccelerateOperation"))));
	// 출석·우편함은 튜토리얼이 끝나면 자동 창으로 뜬다 ― 메뉴 둘러보기 없이 IT 회사 세우기에서 클리어 수령
	TestEqual(TEXT("클리어 수령은 마지막 IT 회사 세우기"), Chain.Last(), FName(TEXT("M32_BuildIT")));
	const FMissionTable* FirstLaunch = Missions->FindRow<FMissionTable>(FirstLaunchID, TEXT("TutorialChainOrderTest"), false);
	const FMissionTable* FirstCompanyGame = Missions->FindRow<FMissionTable>(FirstCompanyGameID, TEXT("TutorialChainOrderTest"), false);
	const FMissionTable* FirstAccelerate = Missions->FindRow<FMissionTable>(FirstAccelerateID, TEXT("TutorialChainOrderTest"), false);
	if (!TestNotNull(TEXT("첫 출시 미션"), FirstLaunch) || !TestNotNull(TEXT("첫 회사 두 번째 출시 미션"), FirstCompanyGame)
		|| !TestNotNull(TEXT("첫 운영 가속 미션"), FirstAccelerate)) return false;
	TestEqual(TEXT("M7 예상치 설명 포함 안내 줄 수"), FirstLaunch->GuideLines.Num(), InHouseGuide::StepCount);
	TestEqual(TEXT("M7 예상치 설명 포함 멘토 줄 수"), FirstLaunch->MentorLines.Num(), InHouseGuide::StepCount);
	TestEqual(TEXT("M7 예상치 설명은 한 장"), FirstLaunch->ExplainLines.Num(), 1);
	if (FirstLaunch->GuideLines.IsValidIndex(InHouseGuide::ExplainExpectations) && FirstLaunch->ExplainLines.IsValidIndex(0))
		TestEqual(TEXT("M7 설명 문구는 ExplainLines와 일치"), FirstLaunch->GuideLines[InHouseGuide::ExplainExpectations].ToString(), FirstLaunch->ExplainLines[0].ToString());
	TestTrue(TEXT("두 번째 게임은 첫 회사의 실제 출시를 요구한다"),
		FirstCompanyGame->ConditionType == EMissionConditionType::LaunchGoalProject && FirstCompanyGame->TutorialCompanyOrder == 1);
	TestTrue(TEXT("M38 은 운영 마무리 조건"), FirstAccelerate->ConditionType == EMissionConditionType::AccelerateOperation);

	auto CountTickets = [](const FMissionTable& Mission)
	{
		int32 Tickets = 0;
		for (const FMissionReward& Reward : Mission.Rewards)
		{
			Tickets += Reward.ItemType == EItemType::AccelerationTicket ? Reward.ItemAmount : 0;
		}
		return Tickets;
	};
	// 첫 게임 운영은 등급과 상관없이 3분 → 1분 가속권 3장. 그보다 적으면 [모두 사용]이 꺼진다
	TestTrue(TEXT("M7 보상 가속권으로 첫 운영을 끝까지 가속할 수 있다"), CountTickets(*FirstLaunch) >= 3);
	const FMissionTable* Reinvest = Missions->FindRow<FMissionTable>(ReinvestID, TEXT("TutorialChainOrderTest"), false);
	if (!TestNotNull(TEXT("M35 공장 재투자"), Reinvest)) return false;
	TestTrue(TEXT("M35 는 양수인 벽돌 보유량 목표"), Reinvest->ConditionType == EMissionConditionType::ReinvestFactory
		&& Reinvest->ConditionAmount > 0);

	// 튜토리얼 끝 보상은 클리어 창 한 번 ― 따로 나가던 첫 장비 상자·환영 선물이 마지막 미션 보상에 들어 있다
	const FMissionTable* Finale = Missions->FindRow<FMissionTable>(Chain.Last(), TEXT("TutorialChainOrderTest"), false);
	int32 FinaleEquipmentTickets = 0;
	int32 FinaleAccelerationTickets = 0;
	for (const FMissionReward& Reward : Finale ? Finale->Rewards : TArray<FMissionReward>())
	{
		FinaleEquipmentTickets += Reward.ItemType == EItemType::EmployeeEquipmentTicketNormal ? Reward.ItemAmount : 0;
		FinaleAccelerationTickets += Reward.ItemType == EItemType::AccelerationTicket ? Reward.ItemAmount : 0;
	}
	TestTrue(TEXT("마지막 미션 보상에 첫 장비 상자와 가속권이 함께 있다"), FinaleEquipmentTickets > 0 && FinaleAccelerationTickets > 0);

	// 뽑기 4종(채용·특성·스킨·장비)은 필수 튜토리얼에서 한 번씩 직접 뽑는다 ― 미션 정리 때 빠지면 안 된다(사용자 지시)
	TSet<EMissionConditionType> ChainConditions;
	int32 LaunchMissionCount = 0;
	for (const FName& ChainMissionID : Chain)
	{
		if (const FMissionTable* Row = Missions->FindRow<FMissionTable>(ChainMissionID, TEXT("TutorialChainOrderTest"), false))
		{
			ChainConditions.Add(Row->ConditionType);
			if (Row->ConditionType == EMissionConditionType::LaunchFirstInHouseProject
				|| Row->ConditionType == EMissionConditionType::LaunchGoalProject)
			{
				++LaunchMissionCount;
				TestTrue(TEXT("필수 출시 목표는 첫 회사의 1·2번째 게임"),
					Row->RequiredProjectIndex >= 1 && Row->RequiredProjectIndex <= 2);
			}
		}
	}
	TestEqual(TEXT("필수 튜토리얼의 출시 목표는 두 개"), LaunchMissionCount, 2);
	TestTrue(TEXT("채용 뽑기 미션이 체인에 있다"), ChainConditions.Contains(EMissionConditionType::RecruitEmployees));
	TestTrue(TEXT("특성 뽑기 미션이 체인에 있다"), ChainConditions.Contains(EMissionConditionType::EquipFirstTrait));
	TestTrue(TEXT("스킨 뽑기 미션이 체인에 있다"), ChainConditions.Contains(EMissionConditionType::EquipFirstSkin));
	TestTrue(TEXT("장비 뽑기 미션이 체인에 있다"), ChainConditions.Contains(EMissionConditionType::EquipFirstEquipment));

	for (int32 ChainIndex = 0; ChainIndex < Chain.Num(); ++ChainIndex)
	{
		const FMissionTable* Row = Missions->FindRow<FMissionTable>(Chain[ChainIndex], TEXT("TutorialChainOrderTest"));
		if (!Row)
		{
			continue;
		}
		const FString Label = Chain[ChainIndex].ToString();
		const bool bShouldManualClaim = Chain[ChainIndex] == TEXT("M32_BuildIT");
		TestTrue(*FString::Printf(TEXT("%s 수동 수령은 마지막 M32 만"), *Label), Row->bManualClaim == bShouldManualClaim);
		// 오프닝(M1·M3~M7)만 페이즈 안내, 나머지는 화면 상태로 걸음을 구한다
		static const TSet<FName> PhaseGuided = {
			TEXT("M1_CollectBricks"), TEXT("M3_BuildFirstCompany"), TEXT("M4_EnterOffice"), TEXT("M5_PlaceDesk"),
			TEXT("M6_FirstRecruit"), TEXT("M7_InHouseProject")
		};
		TestTrue(*FString::Printf(TEXT("%s 도출형 여부"), *Label), Row->bDerivedGuide == !PhaseGuided.Contains(Chain[ChainIndex]));
		TestEqual(*FString::Printf(TEXT("%s 대상 회사는 첫 회사"), *Label), Row->TutorialCompanyOrder, 1);
		TestTrue(*FString::Printf(TEXT("%s 사무실 장식은 튜토리얼 밖(성장 목표)"), *Label),
			Row->ConditionType != EMissionConditionType::PlaceFirstPainting);
		const ECompanyType ExpectedIndustry = Chain[ChainIndex] == TEXT("M32_BuildIT") ? ECompanyType::IT : ECompanyType::None;
		TestTrue(*FString::Printf(TEXT("%s 건설 산업 지정"), *Label), Row->RequiredIndustry == ExpectedIndustry);
		if (!Row->bDerivedGuide)
		{
			continue;
		}
		if (Chain[ChainIndex] == TEXT("M31_LevelUpHQ"))
		{
			TestTrue(TEXT("M31 은 본사 Lv2 실제 레벨업"), Row->ConditionType == EMissionConditionType::ReachHQLevel && Row->ConditionAmount == 2);
			TestFalse(TEXT("M31 [레벨업]이 꺼졌을 때의 부족 문구가 있다"), Row->ShortfallLine.IsEmpty());
		}
		if (Chain[ChainIndex] == TEXT("M32_BuildIT"))
		{
			TestTrue(TEXT("M32 는 IT 회사 1채 건설"), Row->ConditionType == EMissionConditionType::BuildIndustry && Row->ConditionAmount == 1);
		}
		const int32 StepCount = GetDerivedStepCount(Row->ConditionType);
		TestTrue(*FString::Printf(TEXT("%s 조건에 걸음표가 있다"), *Label), StepCount > 0);
		TestEqual(*FString::Printf(TEXT("%s GuideLines 줄 수 = 걸음 수"), *Label), Row->GuideLines.Num(), StepCount);
		TestEqual(*FString::Printf(TEXT("%s MentorLines 줄 수 = 걸음 수"), *Label), Row->MentorLines.Num(), StepCount);
	}
	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
