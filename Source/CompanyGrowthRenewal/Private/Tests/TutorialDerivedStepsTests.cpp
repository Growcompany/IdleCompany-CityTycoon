#include "Misc/AutomationTest.h"
#include "Manager/ContentGuideStep.h"
#include "Manager/MissionGuidePhases.h"
#include "Data/TutorialDerivedMissionRules.h"
#include "Manager/GuideGestureRules.h"
#include "Manager/EmployeeManager.h"
#include "Manager/CityAcquisitionManager.h"
#include "Data/EntryPopupRules.h"
#include "Data/SkipCostRules.h"

#if WITH_DEV_AUTOMATION_TESTS

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FCGRTutorialDerivedStepsTest,
	"CGR.Tutorial.DerivedSteps",
	EAutomationTestFlags::ApplicationContextMask | EAutomationTestFlags::ProductFilter)

namespace
{
	void TestPromptFlow(FAutomationTestBase& Test)
	{
		using namespace CGRGoalGuideStep;
		Test.TestTrue(TEXT("창이 없으면 어느 조건이든 흐름 안"),
			IsPromptInFlow(EMissionConditionType::ReinvestFactory, EGuidePromptKind::None));
		Test.TestFalse(TEXT("M35 공장 재투자 중 메뉴 창은 흐름 밖"),
			IsPromptInFlow(EMissionConditionType::ReinvestFactory, EGuidePromptKind::MenuPanel));
		Test.TestTrue(TEXT("M11 특성 뽑기 창은 흐름 안"),
			IsPromptInFlow(EMissionConditionType::EquipFirstTrait, EGuidePromptKind::CompanyGacha));
		Test.TestFalse(TEXT("M11 중 상점 창은 흐름 밖"),
			IsPromptInFlow(EMissionConditionType::EquipFirstTrait, EGuidePromptKind::ShopPanel));
		Test.TestTrue(TEXT("M18 장비 뽑기 창은 흐름 안"),
			IsPromptInFlow(EMissionConditionType::EquipFirstEquipment, EGuidePromptKind::EquipmentGacha));
		Test.TestTrue(TEXT("별 강화 미션에서는 별 강화 창이 흐름 안"),
			IsPromptInFlow(EMissionConditionType::EnhanceFirstEmployee, EGuidePromptKind::StarforceModal));
		Test.TestFalse(TEXT("다음 미션까지 남은 별 강화 창은 먼저 닫는다"),
			IsPromptInFlow(EMissionConditionType::EquipFirstEquipment, EGuidePromptKind::StarforceModal));
		Test.TestFalse(TEXT("M18 중 도시 특성 뽑기 창은 흐름 밖"),
			IsPromptInFlow(EMissionConditionType::EquipFirstEquipment, EGuidePromptKind::CompanyGacha));
		Test.TestTrue(TEXT("M22 건설 모달은 흐름 안"),
			IsPromptInFlow(EMissionConditionType::BuildSecondBuilding, EGuidePromptKind::BuildModal));
		Test.TestTrue(TEXT("M30 IT 건설 모달은 흐름 안"),
			IsPromptInFlow(EMissionConditionType::BuildIndustry, EGuidePromptKind::BuildModal));
		Test.TestFalse(TEXT("M30 시작 때 남은 본사 창은 흐름 밖(닫기로 안내)"),
			IsPromptInFlow(EMissionConditionType::BuildIndustry, EGuidePromptKind::HQPanel));
		Test.TestFalse(TEXT("M30 시작 때 남은 레벨업 축하는 흐름 밖(닫기로 안내)"),
			IsPromptInFlow(EMissionConditionType::BuildIndustry, EGuidePromptKind::HQLevelUpCelebration));
		Test.TestTrue(TEXT("M25 인수 창은 흐름 안"),
			IsPromptInFlow(EMissionConditionType::AcquireFirstCompany, EGuidePromptKind::CompanyInfo));
		Test.TestTrue(TEXT("첫 인수의 도시 지도는 닫기 안내로 밀려나지 않는다"),
			IsPromptInFlow(EMissionConditionType::AcquireFirstCompany, EGuidePromptKind::CityMap));
		Test.TestFalse(TEXT("M25 중 확인 창은 흐름 밖"),
			IsPromptInFlow(EMissionConditionType::AcquireFirstCompany, EGuidePromptKind::ConfirmCancel));
		Test.TestTrue(TEXT("M26 인수 결과 창은 흐름 안"),
			IsPromptInFlow(EMissionConditionType::SkipCompanyRecovery, EGuidePromptKind::CompanyInfo));
		Test.TestTrue(TEXT("M26 즉시 완료 확인 창은 흐름 안"),
			IsPromptInFlow(EMissionConditionType::SkipCompanyRecovery, EGuidePromptKind::ConfirmCancel));
		Test.TestTrue(TEXT("M29 본사 창은 흐름 안"),
			IsPromptInFlow(EMissionConditionType::ReachHQLevel, EGuidePromptKind::HQPanel));
		Test.TestTrue(TEXT("M29 레벨업 축하는 흐름 안(관찰 걸음)"),
			IsPromptInFlow(EMissionConditionType::ReachHQLevel, EGuidePromptKind::HQLevelUpCelebration));
		Test.TestFalse(TEXT("M29 중 메뉴 창은 흐름 밖"),
			IsPromptInFlow(EMissionConditionType::ReachHQLevel, EGuidePromptKind::MenuPanel));
		Test.TestTrue(TEXT("M31 메뉴 창은 흐름 안"),
			IsPromptInFlow(EMissionConditionType::MenuTour, EGuidePromptKind::MenuPanel));
		Test.TestFalse(TEXT("M33 상점 창은 흐름 밖"),
			IsPromptInFlow(EMissionConditionType::MenuTour, EGuidePromptKind::ShopPanel));
		Test.TestFalse(TEXT("M31 중 본사 창은 흐름 밖"),
			IsPromptInFlow(EMissionConditionType::MenuTour, EGuidePromptKind::HQPanel));
		Test.TestTrue(TEXT("M14·M24 채용 창(기타 종류)은 흐름 안"),
			IsPromptInFlow(EMissionConditionType::RecruitGoalDiscipline, EGuidePromptKind::Other));
		Test.TestFalse(TEXT("M14·M24 중 도시 인수 창은 흐름 밖"),
			IsPromptInFlow(EMissionConditionType::RecruitGoalDiscipline, EGuidePromptKind::CompanyInfo));
		Test.TestFalse(TEXT("M13·M23 책상 배치 중 확인 창은 흐름 밖"),
			IsPromptInFlow(EMissionConditionType::PlaceSecondDesk, EGuidePromptKind::ConfirmCancel));
	}

	void TestCompanyGrowthSteps(FAutomationTestBase& Test)
	{
		using namespace CGRGoalGuideStep;
		Test.TestEqual(TEXT("공장 능력 조건: 사무실이면 나가기"), ResolveFactoryStatStep(true, true, false, false), FactoryStatGuide::ExitOffice);
		Test.TestEqual(TEXT("공장 능력 조건: 패널이 닫혀 있으면 도크 [공장]"), ResolveFactoryStatStep(false, false, false, false), FactoryStatGuide::OpenFactory);
		Test.TestEqual(TEXT("공장 능력 조건: 작업속도가 모자라면 작업속도"), ResolveFactoryStatStep(false, true, false, false), FactoryStatGuide::UpgradeSpeed);
		Test.TestEqual(TEXT("공장 능력 조건: 작업속도를 채웠으면 생산능력"), ResolveFactoryStatStep(false, true, true, false), FactoryStatGuide::UpgradeCapacity);
		Test.TestEqual(TEXT("공장 능력 조건: 둘 다 올렸으면 패널 닫기"), ResolveFactoryStatStep(false, true, true, true), FactoryStatGuide::ClosePanel);

		Test.TestEqual(TEXT("M9 다른 회사 패널은 닫기부터"),
			ResolveForcedRaiseFloorStep(false, true, false, false, false), RaiseFloorGuide::CloseOtherPanel);
		Test.TestEqual(TEXT("M9 패널이 없으면 회사 탭"),
			ResolveForcedRaiseFloorStep(false, false, false, false, false), RaiseFloorGuide::TapCompany);
		Test.TestEqual(TEXT("M9 패널만 열렸으면 [강화] 탭"),
			ResolveForcedRaiseFloorStep(false, false, true, false, false), RaiseFloorGuide::OpenEnhanceTab);
		Test.TestEqual(TEXT("M9 강화 탭이면 [빌드업]"),
			ResolveForcedRaiseFloorStep(false, false, true, true, false), RaiseFloorGuide::PressBuildUp);
		Test.TestEqual(TEXT("M9 층이 오른 뒤에는 관찰 걸음"),
			ResolveForcedRaiseFloorStep(false, false, true, true, true), RaiseFloorGuide::WatchFloorRise);
		Test.TestEqual(TEXT("M9 사무실이면 나가기가 먼저"),
			ResolveForcedRaiseFloorStep(true, true, true, true, true), RaiseFloorGuide::ExitOffice);
		Test.TestTrue(TEXT("M9 관찰 걸음은 CSV 줄 안"), RaiseFloorGuide::WatchFloorRise < GetDerivedStepCount(EMissionConditionType::RaiseBuildingFloor));

		Test.TestEqual(TEXT("M10 회사 탭"), ResolveEnhanceStatStep(false, false, false), EnhanceStatGuide::TapCompany);
		Test.TestEqual(TEXT("M10 [강화] 탭"), ResolveEnhanceStatStep(false, true, false), EnhanceStatGuide::OpenEnhanceTab);
		Test.TestEqual(TEXT("M10 자금 강화 버튼"), ResolveEnhanceStatStep(false, true, true), EnhanceStatGuide::PressEnhance);
	}

	void TestCompanyGachaSteps(FAutomationTestBase& Test)
	{
		using namespace CGRGoalGuideStep;
		FCompanyGachaGuideFlags Flags;
		Test.TestEqual(TEXT("뽑은 것이 없으면 도크 [뽑기]"), ResolveCompanyGachaStep(Flags), TraitGuide::OpenGacha);

		Flags.bGachaOpen = true;
		Flags.bWrongCategory = true;
		Test.TestEqual(TEXT("다른 분류면 분류 탭"), ResolveCompanyGachaStep(Flags), TraitGuide::PickCategory);
		Flags.bWrongCategory = false;
		Test.TestEqual(TEXT("맞는 분류면 [뽑기]"), ResolveCompanyGachaStep(Flags), TraitGuide::PressPull);

		Flags.bRevealOpen = true;
		Flags.bOwnsResult = true;
		Test.TestEqual(TEXT("연출이 떠 있으면 [확인]"), ResolveCompanyGachaStep(Flags), TraitGuide::ConfirmReveal);
		Flags.bRevealOpen = false;
		Test.TestEqual(TEXT("연출을 닫고 뽑기 창이 남았으면 [닫기]"), ResolveCompanyGachaStep(Flags), TraitGuide::CloseGacha);

		Flags.bGachaOpen = false;
		Test.TestEqual(TEXT("뽑기 창을 닫았으면 회사 탭"), ResolveCompanyGachaStep(Flags), TraitGuide::OpenTraitTab);
		Flags.bCompanyPanelOpen = true;
		Test.TestEqual(TEXT("관리 패널만 열렸으면 [특성] 탭"), ResolveCompanyGachaStep(Flags), TraitGuide::OpenTraitTab);
		Flags.bTargetTabActive = true;
		Test.TestEqual(TEXT("특성 탭이면 카드·[장착]"), ResolveCompanyGachaStep(Flags), TraitGuide::EquipCard);

		Flags.bInOffice = true;
		Test.TestEqual(TEXT("사무실이면 나가기가 먼저"), ResolveCompanyGachaStep(Flags), TraitGuide::ExitOffice);

		Test.TestEqual(TEXT("스킨도 같은 번호 ― [닫기] 걸음"), SkinGuide::CloseGacha, TraitGuide::CloseGacha);
		Test.TestEqual(TEXT("[닫기]는 연출 [확인] 바로 뒤"), TraitGuide::CloseGacha, TraitGuide::ConfirmReveal + 1);
		Test.TestEqual(TEXT("특성 걸음 수 = 10"), GetDerivedStepCount(EMissionConditionType::EquipFirstTrait), 10);
		Test.TestEqual(TEXT("스킨 걸음 수 = 9"), GetDerivedStepCount(EMissionConditionType::EquipFirstSkin), 9);
	}

	void TestEquipmentSteps(FAutomationTestBase& Test)
	{
		using namespace CGRGoalGuideStep;
		FEquipmentGuideFlags Flags;
		Test.TestEqual(TEXT("다른 곳이면 사무실 입장"), ResolveEquipmentStep(Flags), EquipmentGuide::EnterOffice);

		Flags.bInTargetOffice = true;
		Flags.bPanelGachaReachable = true;
		Test.TestEqual(TEXT("패널 안 뽑기가 가능하면 도크 [직원]"), ResolveEquipmentStep(Flags), EquipmentGuide::OpenEmployee);
		Flags.bEmployeePanelOpen = true;
		Test.TestEqual(TEXT("장비 탭이 아니면 탭부터(슬롯 걸음)"), ResolveEquipmentStep(Flags), EquipmentGuide::PickSlot);
		Flags.bEquipmentTabActive = true;
		Test.TestEqual(TEXT("빈 칸을 눌러야 뽑기 진입이 뜬다"), ResolveEquipmentStep(Flags), EquipmentGuide::PickSlot);
		Flags.bPanelGachaVisible = true;
		Test.TestEqual(TEXT("패널 [장비 뽑기]"), ResolveEquipmentStep(Flags), EquipmentGuide::OpenGacha);

		Flags.bGachaOpen = true;
		Test.TestEqual(TEXT("뽑기 창이면 [뽑기]"), ResolveEquipmentStep(Flags), EquipmentGuide::PressPull);
		Flags.bRevealOpen = true;
		Flags.bOwnsUnequipped = true;
		Test.TestEqual(TEXT("연출이면 [확인]"), ResolveEquipmentStep(Flags), EquipmentGuide::ConfirmReveal);
		Flags.bRevealOpen = false;
		Test.TestEqual(TEXT("뽑은 뒤 뽑기 창이 남았으면 [닫기]"), ResolveEquipmentStep(Flags), EquipmentGuide::CloseGacha);
		Flags.bGachaOpen = false;
		Test.TestEqual(TEXT("직원 패널로 돌아오면 장착"), ResolveEquipmentStep(Flags), EquipmentGuide::Equip);

		FEquipmentGuideFlags NoPanelRoute;
		NoPanelRoute.bInTargetOffice = true;
		Test.TestEqual(TEXT("패널 안 진입이 없으면 도크 [장비]로 바로"), ResolveEquipmentStep(NoPanelRoute), EquipmentGuide::OpenGacha);
		NoPanelRoute.bEmployeePanelOpen = true;
		NoPanelRoute.bEquipmentTabActive = true;
		Test.TestEqual(TEXT("패널이 덮고 진입도 없으면 뽑기 걸음(대상 없음)"), ResolveEquipmentStep(NoPanelRoute), EquipmentGuide::OpenGacha);

		Test.TestEqual(TEXT("[닫기]는 연출 [확인] 바로 뒤"), EquipmentGuide::CloseGacha, EquipmentGuide::ConfirmReveal + 1);
		Test.TestEqual(TEXT("장비 걸음 수 = 11"), GetDerivedStepCount(EMissionConditionType::EquipFirstEquipment), 11);
	}

	void TestPlacementGating(FAutomationTestBase& Test)
	{
		using namespace CGRGoalGuideStep;
		using FRules = FTutorialDerivedMissionRules;
		Test.TestEqual(TEXT("M13 다른 곳이면 사무실 입장"), ResolveOfficePlacementStep(false, false, true), SecondDeskGuide::EnterOffice);
		Test.TestEqual(TEXT("M13 도크 [책상]"), ResolveOfficePlacementStep(true, false, false), SecondDeskGuide::OpenPlacement);
		Test.TestEqual(TEXT("M13 카탈로그"), ResolveOfficePlacementStep(true, true, false), SecondDeskGuide::PickDesk);
		Test.TestEqual(TEXT("M13 배치가 켜졌을 때만 [배치]"), ResolveOfficePlacementStep(true, false, true), SecondDeskGuide::Confirm);
		Test.TestEqual(TEXT("M20 그림도 같은 번호"), ResolveOfficePlacementStep(true, true, false), PaintingGuide::PickPainting);

		Test.TestEqual(TEXT("M23 두 번째 회사 사무실이 아니면 입장"), ResolveOfficePlacementStep(false, false, false), SecondDeskGuide::EnterOffice);

		Test.TestEqual(TEXT("M22 사무실이면 나가기"), ResolveSecondBuildingStep(true, false, false, false), SecondBuildingGuide::ExitOffice);
		Test.TestEqual(TEXT("M22 도크 [건설]"), ResolveSecondBuildingStep(false, false, false, false), SecondBuildingGuide::OpenBuild);
		Test.TestEqual(TEXT("M22 산업 타일"), ResolveSecondBuildingStep(false, true, true, false), SecondBuildingGuide::PickIndustry);
		Test.TestEqual(TEXT("M22 첫 카드"), ResolveSecondBuildingStep(false, true, false, false), SecondBuildingGuide::PickBuilding);
		Test.TestEqual(TEXT("M22 배치가 켜졌을 때만 [배치]"), ResolveSecondBuildingStep(false, false, false, true), SecondBuildingGuide::PlaceBuilding);
		// M30 ― 모달은 게임 타일을 자동 선택한다: IT 를 직접 누르기 전에는 카드로 넘어가지 않는다
		Test.TestEqual(TEXT("M30 모달이 열렸고 IT 를 아직 안 골랐으면 IT 타일"), ResolveSecondBuildingStep(false, true, true, false), SecondBuildingGuide::PickIndustry);
		Test.TestEqual(TEXT("M30 IT 를 골랐으면 첫 카드"), ResolveSecondBuildingStep(false, true, false, false), SecondBuildingGuide::PickBuilding);
		Test.TestEqual(TEXT("M30 걸음 수 = 두 번째 회사와 같은 5"), GetDerivedStepCount(EMissionConditionType::BuildIndustry),
			GetDerivedStepCount(EMissionConditionType::BuildSecondBuilding));

		// 게이트·딤 해제는 배치 확정 번호에 묶여 있다 ― 배치가 꺼진 상태에서는 어떤 조합도 그 번호를 내면 안 된다
		bool bLeaked = false;
		for (int32 Bits = 0; Bits < 8; ++Bits)
		{
			const bool bA = (Bits & 1) != 0;
			const bool bB = (Bits & 2) != 0;
			const bool bC = (Bits & 4) != 0;
			bLeaked |= FRules::IsPlacementConfirmStep(EMissionConditionType::PlaceSecondDesk, ResolveOfficePlacementStep(bA, bB, false));
			bLeaked |= FRules::IsPlacementConfirmStep(EMissionConditionType::PlaceFirstPainting, ResolveOfficePlacementStep(bA, bB, false));
			bLeaked |= FRules::IsPlacementConfirmStep(EMissionConditionType::BuildSecondBuilding, ResolveSecondBuildingStep(bA, bB, bC, false));
			bLeaked |= FRules::IsPlacementConfirmStep(EMissionConditionType::BuildIndustry, ResolveSecondBuildingStep(bA, bB, bC, false));
		}
		Test.TestFalse(TEXT("배치가 꺼져 있으면 배치 확정 걸음이 나오지 않는다"), bLeaked);
	}

	void TestCityAcquisitionSteps(FAutomationTestBase& Test)
	{
		using namespace CGRGoalGuideStep;
		FAcquireGuideFlags Income;
		Income.bIncomeShown = false;
		Test.TestEqual(TEXT("도시에 나오면 운영 수익부터 짚는다"), ResolveAcquireStep(Income), AcquireGuide::ShowIncome);
		Income.bMapOpen = true;
		Test.TestEqual(TEXT("지도를 먼저 열었으면 수익 안내를 건너뛴다"), ResolveAcquireStep(Income), AcquireGuide::OpenCompanyTab);
		Income.bMapOpen = false;
		Income.bInOffice = true;
		Test.TestEqual(TEXT("사무실에서는 수익 안내보다 나가기"), ResolveAcquireStep(Income), AcquireGuide::ExitOffice);
		Test.TestEqual(TEXT("M27 자금이 모자라면 첫 인수는 무료"), UCityAcquisitionManager::ResolveTutorialAcquisitionCost(true, 99000, 50000), 0LL);
		Test.TestEqual(TEXT("M27 자금이 충분하면 원래 비용"), UCityAcquisitionManager::ResolveTutorialAcquisitionCost(true, 99000, 120000), 99000LL);
		Test.TestEqual(TEXT("튜토리얼 밖 인수는 원래 비용"), UCityAcquisitionManager::ResolveTutorialAcquisitionCost(false, 99000, 0), 99000LL);

		FAcquireGuideFlags Flags;
		Test.TestEqual(TEXT("첫 인수는 지도 열기부터"), ResolveAcquireStep(Flags), AcquireGuide::OpenCityMap);
		Flags.bTargetInfoOpen = true;
		Test.TestEqual(TEXT("회사 창을 먼저 열어도 지도 찾기는 생략하지 않는다"), ResolveAcquireStep(Flags), AcquireGuide::OpenCityMap);
		Flags.bTargetInfoOpen = false;
		Flags.bMapOpen = true;
		Test.TestEqual(TEXT("지도에서 회사 탭을 안내"), ResolveAcquireStep(Flags), AcquireGuide::OpenCompanyTab);
		Flags.bCompanyTabActive = true;
		Test.TestEqual(TEXT("다른 필터는 전체로 되돌린다"), ResolveAcquireStep(Flags), AcquireGuide::ShowAllCompanies);
		Flags.bAllFilterActive = true;
		Test.TestEqual(TEXT("다른 회사 선택은 대상 선택으로 안내"), ResolveAcquireStep(Flags), AcquireGuide::PickMapCompany);
		Flags.bTargetSelected = true;
		Test.TestEqual(TEXT("목표를 골랐으면 위치로 이동"), ResolveAcquireStep(Flags), AcquireGuide::GoToCompany);
		Flags.bMapOpen = false;
		Test.TestEqual(TEXT("선택만 하고 닫으면 지도를 다시 연다"), ResolveAcquireStep(Flags), AcquireGuide::OpenCityMap);
		Flags.bCompanyLocated = true;
		Test.TestEqual(TEXT("실제 이동 성공 또는 저장 복원 뒤 회사 탭"), ResolveAcquireStep(Flags), AcquireGuide::TapCompany);
		Flags.bTargetInfoOpen = true;
		Test.TestEqual(TEXT("찾은 회사 창에서 인수"), ResolveAcquireStep(Flags), AcquireGuide::PressAcquire);
		Flags.bMapOpen = true;
		Flags.bTargetInfoOpen = false;
		Test.TestEqual(TEXT("이동 후 지도를 다시 열어도 지도 버튼을 안내"), ResolveAcquireStep(Flags), AcquireGuide::GoToCompany);
		Flags.bInOffice = true;
		Test.TestEqual(TEXT("사무실이면 먼저 나간다"), ResolveAcquireStep(Flags), AcquireGuide::ExitOffice);

		Test.TestEqual(TEXT("M28 인수 결과 창이 남았으면 결과 [확인] 걸음"),
			ResolveSkipRecoveryStep(false, true, false, false), SkipRecoveryGuide::ConfirmResult);
		Test.TestEqual(TEXT("M26 인수한 회사 탭"), ResolveSkipRecoveryStep(false, false, false, false), SkipRecoveryGuide::TapCompany);
		Test.TestEqual(TEXT("M26 관리 창이면 [즉시 완료]"), ResolveSkipRecoveryStep(false, false, true, false), SkipRecoveryGuide::PressSkip);
		Test.TestEqual(TEXT("M26 확인 창이면 [확인]"), ResolveSkipRecoveryStep(false, false, true, true), SkipRecoveryGuide::Confirm);

		Test.TestEqual(TEXT("M27 고갈 회사 탭"), ResolveDemolishStep(false, false, false, false), DemolishGuide::TapCompany);
		Test.TestEqual(TEXT("M27 관리 창이면 [철거]"), ResolveDemolishStep(false, false, true, false), DemolishGuide::PressDemolish);
		Test.TestEqual(TEXT("M27 확인 창이 있을 때만 [확인]"), ResolveDemolishStep(false, false, true, true), DemolishGuide::Confirm);
		Test.TestEqual(TEXT("M27 철거 뒤에는 관찰"), ResolveDemolishStep(false, true, false, false), DemolishGuide::WatchDemolish);
		Test.TestEqual(TEXT("M27 사무실이면 나가기"), ResolveDemolishStep(true, false, false, false), DemolishGuide::ExitOffice);
	}

	// M31 ― 설명 카드 없이 [성장] 탭에서 바로 [레벨업]을 누르고 축하 창을 닫는다
	void TestHQLevelUpSteps(FAutomationTestBase& Test)
	{
		using namespace CGRGoalGuideStep;
		using FRules = FTutorialDerivedMissionRules;
		Test.TestEqual(TEXT("M31 사무실이면 나가기"), ResolveHQLevelUpStep(true, false, false, false), HQLevelUpGuide::ExitOffice);
		Test.TestEqual(TEXT("M31 도크 [본사]"), ResolveHQLevelUpStep(false, false, false, false), HQLevelUpGuide::OpenHQ);
		Test.TestEqual(TEXT("M31 [성장] 탭"), ResolveHQLevelUpStep(false, true, false, false), HQLevelUpGuide::OpenGrowthTab);
		Test.TestEqual(TEXT("M31 성장 탭이면 바로 [레벨업]"), ResolveHQLevelUpStep(false, true, true, false), HQLevelUpGuide::PressLevelUp);
		Test.TestEqual(TEXT("M31 레벨이 오르면 축하 관찰(축하 창이 패널을 덮어도)"), ResolveHQLevelUpStep(false, false, false, true), HQLevelUpGuide::WatchLevelUp);
		Test.TestEqual(TEXT("M31 레벨이 이미 올랐으면 사무실에서도 관찰"), ResolveHQLevelUpStep(true, false, false, true), HQLevelUpGuide::WatchLevelUp);

		// [레벨업]이 꺼져 있으면(조건 미달) 이 걸음이 구매 걸음이라 ShortfallLine 으로 바뀐다
		Test.TestTrue(TEXT("M29 [레벨업] 꺼짐 = 부족 문구 대상"), FRules::IsPurchaseStep(EMissionConditionType::ReachHQLevel, HQLevelUpGuide::PressLevelUp));
		Test.TestFalse(TEXT("M29 성장 탭 열기는 부족 문구 대상이 아니다"), FRules::IsPurchaseStep(EMissionConditionType::ReachHQLevel, HQLevelUpGuide::OpenGrowthTab));
		Test.TestFalse(TEXT("M29 [레벨업]은 배치 확정 걸음이 아니다(게이트 유지)"), FRules::IsPlacementConfirmStep(EMissionConditionType::ReachHQLevel, HQLevelUpGuide::PressLevelUp));
		Test.TestEqual(TEXT("M31 걸음 수 = 5"), GetDerivedStepCount(EMissionConditionType::ReachHQLevel), 5);
		Test.TestEqual(TEXT("M29 관찰은 마지막 줄"), HQLevelUpGuide::WatchLevelUp, GetDerivedStepCount(EMissionConditionType::ReachHQLevel) - 1);
	}

	void TestExplainTours(FAutomationTestBase& Test)
	{
		Test.TestEqual(TEXT("M7 보드를 열기 전에는 기획안 보기"), InHouseGuide::ResolveBoardPhase(false, false), InHouseGuide::OpenBoard);
		Test.TestEqual(TEXT("M7 첫 보드에서는 착수 전에 예상치 설명"), InHouseGuide::ResolveBoardPhase(true, false), InHouseGuide::ExplainExpectations);
		Test.TestEqual(TEXT("M7 대상 미준비 탭은 설명을 유지"), InHouseGuide::PhaseAfterExplainTap(InHouseGuide::ExplainExpectations, false), InHouseGuide::ExplainExpectations);
		Test.TestEqual(TEXT("M7 설명 탭은 개발 시작 안내로만 전진"), InHouseGuide::PhaseAfterExplainTap(InHouseGuide::ExplainExpectations, true), InHouseGuide::PickInHouse);
		Test.TestEqual(TEXT("M7 설명 뒤 다시 열어도 반복하지 않음"), InHouseGuide::ResolveBoardPhase(true, true), InHouseGuide::PickInHouse);
		Test.TestEqual(TEXT("M7 닫힌 보드는 기획안 보기로 복귀"), InHouseGuide::ResolveBoardPhase(false, true), InHouseGuide::OpenBoard);
		Test.TestFalse(TEXT("M7 설명 준비 중에는 12초까지 대기"), InHouseGuide::ShouldSkipExplain(false, 11.9));
		Test.TestTrue(TEXT("M7 표시·탭 준비가 실패하면 12초 뒤 설명만 통과"), InHouseGuide::ShouldSkipExplain(false, 12.0));
		Test.TestFalse(TEXT("M7 보이는 설명은 읽는 동안 시간으로 넘기지 않음"), InHouseGuide::ShouldSkipExplain(true, 60.0));
		for (int32 Phase = InHouseGuide::OpenBoard; Phase < InHouseGuide::StepCount; ++Phase)
		{
			if (Phase != InHouseGuide::ExplainExpectations)
				Test.TestEqual(TEXT("M7 다른 걸음은 설명 탭으로 바뀌지 않음"), InHouseGuide::PhaseAfterExplainTap(Phase, true), Phase);
		}
		using namespace CGRGoalGuideStep;
		Test.TestEqual(TEXT("M33 도크 [메뉴]"), ResolveMenuTourStep(false, false, false), MenuTourGuide::OpenMenu);
		Test.TestEqual(TEXT("M33 메뉴가 열리면 바로 [닫기]"), ResolveMenuTourStep(false, true, false), MenuTourGuide::CloseMenu);
		Test.TestEqual(TEXT("M33 열어 본 뒤에도 열려 있으면 [닫기]"), ResolveMenuTourStep(false, true, true), MenuTourGuide::CloseMenu);
		Test.TestEqual(TEXT("M33 메뉴를 닫으면 추가 안내 없이 완료"), ResolveMenuTourStep(false, false, true), INDEX_NONE);
		Test.TestEqual(TEXT("M33 사무실이면 나가기"), ResolveMenuTourStep(true, true, false), MenuTourGuide::ExitOffice);

		Test.TestEqual(TEXT("M22 x1 개발은 목표와 무관하게 배속 버튼"), ResolveDevelopingProjectStep(true, false), LaunchGoalGuide::WatchDevelop);
		Test.TestEqual(TEXT("M22 x2 개발은 관찰"), ResolveDevelopingProjectStep(true, true), LaunchGoalGuide::WatchDevelopFast);
		Test.TestEqual(TEXT("성장 x1 개발은 배속 버튼"), ResolveDevelopingProjectStep(false, false), LaunchGoalGuide::Goal::SpeedUpDevelop);
		Test.TestEqual(TEXT("성장 x2 개발은 관찰"), ResolveDevelopingProjectStep(false, true), LaunchGoalGuide::Goal::WatchDevelop);
		Test.TestEqual(TEXT("M22 가속권이 있으면 운영 가속 버튼"), ResolveBusyOperationStep(true, false, true), LaunchGoalGuide::OpenAcceleration);
		Test.TestEqual(TEXT("M22 가속 창에서 사용 버튼"), ResolveBusyOperationStep(true, true, true), LaunchGoalGuide::UseAcceleration);
		Test.TestEqual(TEXT("M22 가속권이 없으면 남은 시간 관찰"), ResolveBusyOperationStep(true, false, false), LaunchGoalGuide::WaitRunning);
		Test.TestEqual(TEXT("M22 가속권이 소진되면 창 닫기"), ResolveBusyOperationStep(true, true, false), LaunchGoalGuide::CloseAcceleration);
		Test.TestEqual(TEXT("성장 운영 가속 버튼"), ResolveBusyOperationStep(false, false, true), LaunchGoalGuide::Goal::OpenAcceleration);
		Test.TestEqual(TEXT("성장 운영 가속 사용"), ResolveBusyOperationStep(false, true, true), LaunchGoalGuide::Goal::UseAcceleration);
		Test.TestEqual(TEXT("성장 운영 무권 관찰"), ResolveBusyOperationStep(false, false, false), LaunchGoalGuide::WaitRunning);
		Test.TestEqual(TEXT("성장 가속권 소진 창 닫기"), ResolveBusyOperationStep(false, true, false), LaunchGoalGuide::Goal::CloseAcceleration);
		Test.TestEqual(TEXT("출시 미션 확장 걸음 수"), GetDerivedStepCount(EMissionConditionType::LaunchGoalProject), 13);
		Test.TestEqual(TEXT("구매 부족이면 해당 비용까지 수익 안내"), ResolveMoneyRecoveryTarget(0, 100, 40), int64(100));
		Test.TestEqual(TEXT("창을 닫아도 비용을 채울 때까지 유지"), ResolveMoneyRecoveryTarget(100, 0, 99), int64(100));
		Test.TestEqual(TEXT("비용과 같은 잔액이면 구매로 복귀"), ResolveMoneyRecoveryTarget(100, 0, 100), int64(0));
		Test.TestEqual(TEXT("다음 구매 비용은 새 견적을 사용"), ResolveMoneyRecoveryTarget(100, 150, 110), int64(150));
		Test.TestEqual(TEXT("더 싼 수량으로 바꾸면 이전 부족 상태 해제"), ResolveMoneyRecoveryTarget(100, 50, 60), int64(0));
	}

	// M34~M35 ― 운영을 가속권으로 끝내고 결산을 본 뒤, 번 돈으로 공장 인부·생산능력을 다시 키운다
	void TestProjectLoopSteps(FAutomationTestBase& Test)
	{
		using namespace CGRGoalGuideStep;
		using FRules = FTutorialDerivedMissionRules;
		Test.TestEqual(TEXT("M34 다른 곳이면 첫 회사 사무실로"), ResolveAccelerateOperationStep(false, false, false), AccelerateOperationGuide::EnterOffice);
		Test.TestEqual(TEXT("M34 사무실이면 가속 버튼"), ResolveAccelerateOperationStep(true, false, false), AccelerateOperationGuide::OpenAcceleration);
		Test.TestEqual(TEXT("M34 가속 창이 열리면 사용 버튼"), ResolveAccelerateOperationStep(true, false, true), AccelerateOperationGuide::UseTickets);
		Test.TestEqual(TEXT("M34 결산 창이 뜨면 [확인]"), ResolveAccelerateOperationStep(true, true, false), AccelerateOperationGuide::ConfirmReport);
		Test.TestEqual(TEXT("M34 다른 사무실의 결산은 이 미션 걸음이 아니다"), ResolveAccelerateOperationStep(false, true, false), AccelerateOperationGuide::EnterOffice);
		Test.TestFalse(TEXT("M34 운영 중이면 미완료"), FRules::IsOperationWrapUpDone(true, false));
		Test.TestFalse(TEXT("M34 결산을 보는 중이면 미완료"), FRules::IsOperationWrapUpDone(false, true));
		Test.TestTrue(TEXT("M34 운영이 끝나고 결산까지 닫으면 완료(자연 종료 포함)"), FRules::IsOperationWrapUpDone(false, false));
		Test.TestTrue(TEXT("M34 사용 버튼이 꺼지면 부족 문구"), FRules::IsPurchaseStep(EMissionConditionType::AccelerateOperation, AccelerateOperationGuide::UseTickets));
		Test.TestFalse(TEXT("M34 가속 버튼 열기는 부족 문구 대상이 아니다"), FRules::IsPurchaseStep(EMissionConditionType::AccelerateOperation, AccelerateOperationGuide::OpenAcceleration));
		Test.TestEqual(TEXT("M34 걸음 수 = 4"), GetDerivedStepCount(EMissionConditionType::AccelerateOperation), 4);

		// T46 M9 — 다음 한 층을 살 수 있으면 기존 구매 흐름으로 돌아간다.
		Test.TestEqual(TEXT("M9 부족해도 사무실 나가기 먼저"), ResolveForcedRaiseFloorStep(true, false, false, false, false, true), RaiseFloorGuide::ExitOffice);
		Test.TestEqual(TEXT("M9 다른 회사 창 먼저 닫기"), ResolveForcedRaiseFloorStep(false, true, false, false, false, true), RaiseFloorGuide::CloseOtherPanel);
		Test.TestEqual(TEXT("M9 부족하면 관리 창 닫기"), ResolveForcedRaiseFloorStep(false, false, true, true, false, true), RaiseFloorGuide::CloseForBricks);
		Test.TestEqual(TEXT("M9 부족하면 공장 홀드"), ResolveForcedRaiseFloorStep(false, false, false, false, false, true), RaiseFloorGuide::HoldFactory);
		Test.TestEqual(TEXT("M9 모이면 회사 선택"), ResolveForcedRaiseFloorStep(false, false, false, false, false, false), RaiseFloorGuide::TapCompany);
		Test.TestEqual(TEXT("M9 살 수 있으면 기존 빌드업"), ResolveForcedRaiseFloorStep(false, false, true, true, false, false), RaiseFloorGuide::PressBuildUp);
		Test.TestEqual(TEXT("M9 세 층 완료가 부족보다 우선"), ResolveForcedRaiseFloorStep(false, false, true, true, true, true), RaiseFloorGuide::WatchFloorRise);
		Test.TestEqual(TEXT("M9 걸음 수 = 8"), GetDerivedStepCount(EMissionConditionType::RaiseBuildingFloor), 8);

		Test.TestEqual(TEXT("M35 사무실이면 나가기"), ResolveReinvestFactoryStep(true, false, false, false), ReinvestFactoryGuide::ExitOffice);
		Test.TestEqual(TEXT("M35 처음엔 도크 [공장]"), ResolveReinvestFactoryStep(false, false, false, false), ReinvestFactoryGuide::OpenFactory);
		Test.TestEqual(TEXT("M35 패널 안에서는 원하는 강화"), ResolveReinvestFactoryStep(false, true, false, true), ReinvestFactoryGuide::ChooseUpgrade);
		Test.TestEqual(TEXT("M35 목표를 채우면 패널 닫기"), ResolveReinvestFactoryStep(false, true, true, true), ReinvestFactoryGuide::ClosePanel);
		Test.TestEqual(TEXT("M35 한 번 연 뒤 닫았으면 공장 홀드"), ResolveReinvestFactoryStep(false, false, false, true), ReinvestFactoryGuide::HoldFactory);
		Test.TestTrue(TEXT("M35 홀드 걸음은 손 모양 꾹 누르기"), GuideGestureRules::IsFactoryHoldPhase(EMissionConditionType::ReinvestFactory, ReinvestFactoryGuide::HoldFactory));
		Test.TestFalse(TEXT("M35 벽돌 미달"), FRules::IsFactoryReinvested(2999, 3000, false));
		Test.TestFalse(TEXT("M35 벽돌을 채워도 패널 열림"), FRules::IsFactoryReinvested(3000, 3000, true));
		Test.TestTrue(TEXT("M35 목표 경계 포함"), FRules::IsFactoryReinvested(3000, 3000, false));
		Test.TestTrue(TEXT("M35 이미 넉넉하면 추가 수집 불필요"), FRules::IsFactoryReinvested(5000, 3000, false));
		Test.TestFalse(TEXT("M35 DT 목표 변경 반영"), FRules::IsFactoryReinvested(3000, 3001, false));
		// 평소에는 패널 전체를 짚어(꺼질 일 없음) 부족 문구가 아니고, 살 강화가 없을 때만 꺼진 강화 버튼을 짚어 부족 문구가 된다
		Test.TestTrue(TEXT("M35 패널 선택은 구매 걸음 ― 살 강화가 없으면 부족 문구"), FRules::IsPurchaseStep(EMissionConditionType::ReinvestFactory, ReinvestFactoryGuide::ChooseUpgrade));
		Test.TestFalse(TEXT("M35 공장 홀드는 부족 문구 대상이 아니다"), FRules::IsPurchaseStep(EMissionConditionType::ReinvestFactory, ReinvestFactoryGuide::HoldFactory));
		Test.TestFalse(TEXT("M35 [공장] 열기는 부족 문구 대상이 아니다"), FRules::IsPurchaseStep(EMissionConditionType::ReinvestFactory, ReinvestFactoryGuide::OpenFactory));
		Test.TestEqual(TEXT("M35 걸음 수 = 5"), GetDerivedStepCount(EMissionConditionType::ReinvestFactory), 5);

		Test.TestEqual(TEXT("M14 는 다음 개발 채용 자리까지 2개를 놓는다"), FRules::ResolveTutorialSeatsToPrepare(1, 1, 3), 2);
		Test.TestEqual(TEXT("정원 여유가 1이면 1개만"), FRules::ResolveTutorialSeatsToPrepare(1, 1, 1), 1);
		Test.TestEqual(TEXT("다음이 채용이 아니면 이번 인원만"), FRules::ResolveTutorialSeatsToPrepare(1, 0, 3), 1);
		Test.TestEqual(TEXT("이미 다 뽑았어도 최소 1"), FRules::ResolveTutorialSeatsToPrepare(0, 0, 3), 1);
		Test.TestTrue(TEXT("M18 첫 별 강화는 무료·확정 성공"), UEmployeeManager::IsTutorialFreeEnhance(EMissionConditionType::EnhanceFirstEmployee, 0));
		Test.TestFalse(TEXT("M18 이라도 ★1 부터는 원래 비용"), UEmployeeManager::IsTutorialFreeEnhance(EMissionConditionType::EnhanceFirstEmployee, 1));
		Test.TestFalse(TEXT("튜토리얼 밖 첫 강화는 원래 비용"), UEmployeeManager::IsTutorialFreeEnhance(EMissionConditionType::None, 0));

		// 결과를 보여 주는 창의 확인 걸음은 딤 없이 ― 뽑은 것·출시 점수·결산이 가려지지 않게
		Test.TestTrue(TEXT("특성 뽑기 결과 [확인]"), FRules::IsResultConfirmStep(EMissionConditionType::EquipFirstTrait, TraitGuide::ConfirmReveal));
		Test.TestTrue(TEXT("스킨 뽑기 결과 [확인]"), FRules::IsResultConfirmStep(EMissionConditionType::EquipFirstSkin, SkinGuide::ConfirmReveal));
		Test.TestTrue(TEXT("장비 뽑기 결과 [확인]"), FRules::IsResultConfirmStep(EMissionConditionType::EquipFirstEquipment, EquipmentGuide::ConfirmReveal));
		Test.TestTrue(TEXT("출시 확인 [출시하기]"), FRules::IsResultConfirmStep(EMissionConditionType::LaunchGoalProject, LaunchGoalGuide::PressLaunch));
		Test.TestTrue(TEXT("출시 미달 [폐기]"), FRules::IsResultConfirmStep(EMissionConditionType::LaunchGoalProject, LaunchGoalGuide::DiscardFailed));
		Test.TestTrue(TEXT("인수 결과 [확인]"), FRules::IsResultConfirmStep(EMissionConditionType::SkipCompanyRecovery, SkipRecoveryGuide::ConfirmResult));
		Test.TestTrue(TEXT("운영 결산 [확인]"), FRules::IsResultConfirmStep(EMissionConditionType::AccelerateOperation, AccelerateOperationGuide::ConfirmReport));
		Test.TestFalse(TEXT("뽑기 버튼은 결과 창이 아니다"), FRules::IsResultConfirmStep(EMissionConditionType::EquipFirstTrait, TraitGuide::PressPull));
		Test.TestFalse(TEXT("기획안 열기는 결과 창이 아니다"), FRules::IsResultConfirmStep(EMissionConditionType::LaunchGoalProject, LaunchGoalGuide::OpenBoard));
	}
}

bool FCGRTutorialDerivedStepsTest::RunTest(const FString& Parameters)
{
	TestPromptFlow(*this);
	TestCompanyGrowthSteps(*this);
	TestCompanyGachaSteps(*this);
	TestEquipmentSteps(*this);
	TestPlacementGating(*this);
	TestCityAcquisitionSteps(*this);
	TestHQLevelUpSteps(*this);
	TestExplainTours(*this);
	TestProjectLoopSteps(*this);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FCGRTutorialEntryPopupRulesTest,
	"CGR.Tutorial.EntryPopupRules",
	EAutomationTestFlags::ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FCGRTutorialEntryPopupRulesTest::RunTest(const FString& Parameters)
{
	const FString Today(TEXT("2026-10-16"));
	FEntryPopupSaveData Save;
	TestEqual(TEXT("튜토리얼 후속은 공지를 출석보다 먼저 연다"),
		FEntryPopupRules::ResolveNext(true, true, Today, Save, true), EEntryPopup::Notice);
	TestEqual(TEXT("서버 날짜를 모르면 아무것도 열지 않는다"),
		FEntryPopupRules::ResolveNext(true, true, FString(), Save, false), EEntryPopup::None);
	TestEqual(TEXT("받을 출석이 먼저"), FEntryPopupRules::ResolveNext(true, true, Today, Save, false), EEntryPopup::Attendance);
	FEntryPopupRules::MarkShown(EEntryPopup::Attendance, Today, Save);
	TestEqual(TEXT("출석을 띄운 날은 다음이 새 공지"), FEntryPopupRules::ResolveNext(true, true, Today, Save, false), EEntryPopup::Notice);
	TestEqual(TEXT("튜토리얼 후속도 새 공지를 생략하지 않는다"), FEntryPopupRules::ResolveNext(true, true, Today, Save, true), EEntryPopup::Notice);
	FEntryPopupRules::MarkShown(EEntryPopup::Notice, Today, Save);
	TestEqual(TEXT("둘 다 띄운 날은 더 열지 않는다(닫고 안 받아도)"), FEntryPopupRules::ResolveNext(true, true, Today, Save, false), EEntryPopup::None);
	TestEqual(TEXT("다음 날은 다시 출석부터"), FEntryPopupRules::ResolveNext(true, true, TEXT("2026-10-17"), Save, false), EEntryPopup::Attendance);
	TestEqual(TEXT("이미 받은 출석은 열지 않는다"), FEntryPopupRules::ResolveNext(false, false, TEXT("2026-10-17"), Save, false), EEntryPopup::None);
	FEntryPopupSaveData TutorialSave;
	TestFalse(TEXT("우편 도착 전에는 후속 순서를 시작하지 않는다"), FEntryPopupRules::ShouldRunTutorialEndSequence(false, TutorialSave));
	TestTrue(TEXT("도착 뒤 실행 전에 종료해도 다음 접속에서 시작한다"), FEntryPopupRules::ShouldRunTutorialEndSequence(true, TutorialSave));
	TestEqual(TEXT("시각 무효면 우편도 열지 않는다"), FEntryPopupRules::ResolveNext(true, true, FString(), TutorialSave, true, true), EEntryPopup::None);
	TestEqual(TEXT("튜토리얼 후속은 선물 우편함부터"), FEntryPopupRules::ResolveNext(true, true, Today, TutorialSave, true, true), EEntryPopup::Mailbox);
	TestEqual(TEXT("표시 기록 전 재판정은 우편함을 유지"), FEntryPopupRules::ResolveNext(true, true, Today, TutorialSave, true, true), EEntryPopup::Mailbox);
	FEntryPopupRules::MarkShown(EEntryPopup::Mailbox, Today, TutorialSave);
	TestFalse(TEXT("우편함을 연 것만으로 전체 순서를 끝내지 않는다"), TutorialSave.bTutorialEndSequenceDone);
	FEntryPopupSaveData Resumed = TutorialSave;
	TestEqual(TEXT("미수령으로 닫거나 재접속해도 다음은 공지"), FEntryPopupRules::ResolveNext(true, true, Today, Resumed, true, true), EEntryPopup::Notice);
	FEntryPopupRules::MarkShown(EEntryPopup::Notice, Today, Resumed);
	TestEqual(TEXT("공지 다음에 출석"), FEntryPopupRules::ResolveNext(true, true, Today, Resumed, true, true), EEntryPopup::Attendance);
	FEntryPopupRules::MarkShown(EEntryPopup::Attendance, Today, Resumed);
	TestEqual(TEXT("우편을 안 받아도 대기열은 끝난다"), FEntryPopupRules::ResolveNext(true, true, Today, Resumed, true, true), EEntryPopup::None);
	Resumed.bTutorialEndSequenceDone = true;
	TestFalse(TEXT("이후 접속은 미수령 우편이 있어도 예외를 반복하지 않는다"), FEntryPopupRules::ShouldRunTutorialEndSequence(true, Resumed));
	TestTrue(TEXT("일반 접속은 성장 보상 수령을 기다린다"), FEntryPopupRules::ShouldDeferForGoalReward(true, false));
	TestFalse(TEXT("튜토리얼 후속만 성장 보상보다 먼저 열린다"), FEntryPopupRules::ShouldDeferForGoalReward(true, true));
	TestFalse(TEXT("성장 보상이 없으면 일반 창도 막지 않는다"), FEntryPopupRules::ShouldDeferForGoalReward(false, false));
	FEntryPopupSaveData Claimed;
	TestEqual(TEXT("선물을 이미 수령했으면 우편함을 건너뛴다"), FEntryPopupRules::ResolveNext(true, true, Today, Claimed, true, false), EEntryPopup::Notice);
	TestEqual(TEXT("새 공지가 없으면 출석만 연다"), FEntryPopupRules::ResolveNext(true, false, Today, Claimed, true, false), EEntryPopup::Attendance);
	TestEqual(TEXT("남은 창이 없으면 끝난다"), FEntryPopupRules::ResolveNext(false, false, Today, Claimed, true, false), EEntryPopup::None);
	TestEqual(TEXT("오늘 두 창을 이미 보았으면 미수령 선물이 있어도 다시 열지 않는다"), FEntryPopupRules::ResolveNext(true, true, Today, Resumed, false, true), EEntryPopup::None);
	TestEqual(TEXT("다음 날 일반 접속은 기존 출석 우선"), FEntryPopupRules::ResolveNext(true, true, TEXT("2026-10-17"), Resumed, false, true), EEntryPopup::Attendance);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FCGRSkipCostRulesTest,
	"CGR.CityAcq.SkipCostRules",
	EAutomationTestFlags::ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FCGRSkipCostRulesTest::RunTest(const FString& Parameters)
{
	TestEqual(TEXT("처음부터 사면 티어 × 10"), FSkipCostRules::Diamonds(3, 1.0), 30);
	TestEqual(TEXT("티어 1 도 최소 10"), FSkipCostRules::Diamonds(1, 1.0), 10);
	TestEqual(TEXT("절반 남으면 절반"), FSkipCostRules::Diamonds(10, 0.5), 50);
	TestEqual(TEXT("조금이라도 남았으면 최소 1"), FSkipCostRules::Diamonds(10, 0.0001), 1);
	TestEqual(TEXT("다 끝났으면 0"), FSkipCostRules::Diamonds(10, 0.0), 0);
	TestEqual(TEXT("서버 상한을 넘지 않는다"), FSkipCostRules::Diamonds(12, 1.0), FSkipCostRules::MaxDiamonds);
	TestEqual(TEXT("남은 비율은 올림"), FSkipCostRules::Diamonds(2, 0.51), 11);
	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
