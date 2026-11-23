#include "Misc/AutomationTest.h"
#include "Engine/DataTable.h"
#include "Table/MissionTable.h"
#include "Table/CityPlotData.h"
#include "Global/CityPlotRules.h"
#include "Manager/MissionGuidePhases.h"
#include "Manager/ContentGuideStep.h"
#include "Data/TutorialDerivedMissionRules.h"
#include "Data/TutorialAcquisitionRules.h"

#if WITH_DEV_AUTOMATION_TESTS

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FCGRTutorialPlotPurchaseRulesTest,
	"CGR.Tutorial.PlotPurchase.Rules",
	EAutomationTestFlags::ApplicationContextMask | EAutomationTestFlags::ProductFilter)

namespace
{
	FTutorialAcquireCandidate MakeCompany(int32 Key, int64 Cost, bool bAcquirable, bool bSoleOccupant)
	{
		FTutorialAcquireCandidate Candidate;
		Candidate.Key = Key;
		Candidate.Cost = Cost;
		Candidate.bAcquirable = bAcquirable;
		Candidate.bSoleOccupant = bSoleOccupant;
		return Candidate;
	}

	FTutorialPlotOption MakePlot(const TCHAR* PlotId, int64 Price, bool bBuyable)
	{
		FTutorialPlotOption Option;
		Option.PlotId = FName(PlotId);
		Option.Price = Price;
		Option.bBuyable = bBuyable;
		return Option;
	}
}

bool FCGRTutorialPlotPurchaseRulesTest::RunTest(const FString& Parameters)
{
	using FAcq = FTutorialAcquisitionRules;
	using FRules = FTutorialDerivedMissionRules;
	using namespace CGRGoalGuideStep;

	// 2-C 픽셀포지(9.9만, 벨로시티와 같은 부지) · 2-D 테크노바(22.3만, 단독) · 문라이트(113만, 단독)
	const TArray<FTutorialAcquireCandidate> City = {
		MakeCompany(1, 99000, true, false),
		MakeCompany(6, 223000, true, true),
		MakeCompany(17, 1130000, true, true),
		MakeCompany(23, 501000, true, false),
	};
	TestEqual(TEXT("지정 회사를 인수할 수 있으면 그 회사"), FAcq::ResolveAcquireTarget(6, City), 6);
	TestEqual(TEXT("지정이 비싸도 지정이 먼저"), FAcq::ResolveAcquireTarget(17, City), 17);
	TestEqual(TEXT("지정이 없으면 단독 입주 중 최저가 ― 비우면 바로 땅을 산다"), FAcq::ResolveAcquireTarget(0, City), 6);

	TArray<FTutorialAcquireCandidate> PreferredGone = City;
	PreferredGone[1].bAcquirable = false;
	TestEqual(TEXT("지정 회사를 이미 인수했으면 다음 단독 입주 최저가"), FAcq::ResolveAcquireTarget(6, PreferredGone), 17);
	TestEqual(TEXT("맵에 없는 지정 키도 같은 규칙으로 넘어간다"), FAcq::ResolveAcquireTarget(99, PreferredGone), 17);

	const TArray<FTutorialAcquireCandidate> Shared = {
		MakeCompany(23, 501000, true, false),
		MakeCompany(1, 99000, true, false),
		MakeCompany(4, 99000, true, false),
	};
	TestEqual(TEXT("단독 입주가 없으면 최저가, 같은 값이면 작은 키"), FAcq::ResolveAcquireTarget(6, Shared), 1);
	TestEqual(TEXT("인수할 회사가 없으면 없음"),
		FAcq::ResolveAcquireTarget(6, { MakeCompany(6, 223000, false, true) }), static_cast<int32>(INDEX_NONE));

	// 비운 2-D(4.5만) · 빈 부지 WPO_10/WPO_07(15만/27만) · 회사가 남은 2-C
	const TArray<FTutorialPlotOption> Plots = {
		MakePlot(TEXT("WPO_07"), 270000, true),
		MakePlot(TEXT("WPO_02_D"), 45000, true),
		MakePlot(TEXT("WPO_10"), 150000, true),
		MakePlot(TEXT("WPO_02_C"), 45000, false),
	};
	TestEqual(TEXT("철거한 부지를 살 수 있으면 그곳"), FAcq::ResolvePlotTarget(TEXT("WPO_02_D"), Plots), FName(TEXT("WPO_02_D")));
	TestEqual(TEXT("철거한 부지가 더 비싸도 그곳"), FAcq::ResolvePlotTarget(TEXT("WPO_07"), Plots), FName(TEXT("WPO_07")));
	TestEqual(TEXT("철거한 부지에 회사가 남았으면 살 수 있는 가장 싼 부지"),
		FAcq::ResolvePlotTarget(TEXT("WPO_02_C"), Plots), FName(TEXT("WPO_02_D")));
	TestEqual(TEXT("철거한 부지를 이미 샀으면(목록에 없음) 다른 부지"),
		FAcq::ResolvePlotTarget(TEXT("WPO_99"), { MakePlot(TEXT("WPO_10"), 150000, true) }), FName(TEXT("WPO_10")));
	TestEqual(TEXT("같은 값이면 PlotId 순"),
		FAcq::ResolvePlotTarget(NAME_None, { MakePlot(TEXT("WPO_B"), 1, true), MakePlot(TEXT("WPO_A"), 1, true) }), FName(TEXT("WPO_A")));
	TestTrue(TEXT("살 수 있는 부지가 없으면 없음"),
		FAcq::ResolvePlotTarget(TEXT("WPO_02_C"), { MakePlot(TEXT("WPO_02_C"), 45000, false) }).IsNone());

	TestEqual(TEXT("사무실이면 먼저 나간다"), ResolvePlotPurchaseStep(true, false, false), PlotPurchaseGuide::ExitOffice);
	TestEqual(TEXT("도시에서는 비운 땅을 누른다"), ResolvePlotPurchaseStep(false, false, false), PlotPurchaseGuide::TapPlot);
	TestEqual(TEXT("인수 카드가 열리면 [부지 인수]"), ResolvePlotPurchaseStep(false, true, false), PlotPurchaseGuide::PressPurchase);
	TestEqual(TEXT("샀으면 소유 전환 관찰"), ResolvePlotPurchaseStep(false, false, true), PlotPurchaseGuide::WatchOwned);
	TestEqual(TEXT("산 뒤 사무실이어도 관찰 걸음 ― 다른 걸음으로 튀지 않는다"), ResolvePlotPurchaseStep(true, false, true), PlotPurchaseGuide::WatchOwned);

	TestEqual(TEXT("M30 걸음 수 = CSV 4줄"), GetDerivedStepCount(EMissionConditionType::AcquireFirstPlot), 4);
	TestEqual(TEXT("관찰이 마지막 줄"), PlotPurchaseGuide::WatchOwned, GetDerivedStepCount(EMissionConditionType::AcquireFirstPlot) - 1);
	TestTrue(TEXT("[부지 인수]는 구매 걸음 ― 자금이 모자라면 부족 문구"),
		FRules::IsPurchaseStep(EMissionConditionType::AcquireFirstPlot, PlotPurchaseGuide::PressPurchase));
	TestFalse(TEXT("부지 탭은 구매 걸음이 아니다"),
		FRules::IsPurchaseStep(EMissionConditionType::AcquireFirstPlot, PlotPurchaseGuide::TapPlot));
	TestFalse(TEXT("부지 구매 중 확인 창은 흐름 밖"),
		IsPromptInFlow(EMissionConditionType::AcquireFirstPlot, EGuidePromptKind::ConfirmCancel));
	TestFalse(TEXT("부지 구매 중 도시 지도는 흐름 밖"),
		IsPromptInFlow(EMissionConditionType::AcquireFirstPlot, EGuidePromptKind::CityMap));

	TestFalse(TEXT("사지 않았으면 미완"), FRules::IsPlotPurchaseDone(false, false, false, -1.0, 0.0));
	TestFalse(TEXT("산 직후는 소유 전환을 보여 준다"), FRules::IsPlotPurchaseDone(true, true, false, 10.0, 11.0));
	TestTrue(TEXT("2초 뒤 완료"), FRules::IsPlotPurchaseDone(true, true, false, 10.0, 12.0));
	TestTrue(TEXT("이미 산 땅·재접속은 기다리지 않는다(상태형)"), FRules::IsPlotPurchaseDone(true, false, false, -1.0, 0.0));
	TestTrue(TEXT("대체 부지를 샀어도 완료"), FRules::IsPlotPurchaseDone(false, true, false, -1.0, 0.0));
	TestTrue(TEXT("살 수 있는 땅이 하나도 없으면 영구 대기하지 않는다"), FRules::IsPlotPurchaseDone(false, false, true, -1.0, 0.0));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FCGRTutorialPlotPurchaseDataTest,
	"CGR.Tutorial.PlotPurchase.Data",
	EAutomationTestFlags::ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FCGRTutorialPlotPurchaseDataTest::RunTest(const FString& Parameters)
{
	// DT_Mission 재임포트 뒤에만 통과한다 — CSV 가 아니라 실제 에셋이 체인을 정한다
	const UDataTable* Missions = LoadObject<UDataTable>(nullptr, TEXT("/Game/CompanyGrowth/Table/Mission/DT_Mission.DT_Mission"));
	const UDataTable* Plots = LoadObject<UDataTable>(nullptr, TEXT("/Game/CompanyGrowth/Table/City/DT_CityPlot.DT_CityPlot"));
	if (!TestNotNull(TEXT("DT_Mission"), Missions) || !TestNotNull(TEXT("DT_CityPlot"), Plots))
	{
		return false;
	}
	const TCHAR* Context = TEXT("TutorialPlotPurchaseTest");
	const FMissionTable* Acquire = Missions->FindRow<FMissionTable>(TEXT("M27_AcquireCompany"), Context, false);
	const FMissionTable* Skip = Missions->FindRow<FMissionTable>(TEXT("M28_SkipRecovery"), Context, false);
	const FMissionTable* Demolish = Missions->FindRow<FMissionTable>(TEXT("M29_Demolish"), Context, false);
	if (!TestNotNull(TEXT("M27"), Acquire) || !TestNotNull(TEXT("M28"), Skip) || !TestNotNull(TEXT("M29"), Demolish))
	{
		return false;
	}
	// 부지 인수는 시키지 않는다 ― 철거 끝에서 「나중에 돈이 모이면」 안내만 하고 본사 레벨업으로 넘어간다
	TestEqual(TEXT("철거 다음은 본사 레벨업"), Demolish->NextMissionID, FName(TEXT("M31_LevelUpHQ")));
	TestNull(TEXT("부지 구매 미션은 체인에 없다"), Missions->FindRow<FMissionTable>(TEXT("M30_BuyPlot"), Context, false));

	const int32 Key = Acquire->TutorialAcquireCompanyKey;
	TestTrue(TEXT("M27 은 인수할 회사를 지정한다"), Key > 0);
	TestTrue(TEXT("M28~M29 도 같은 회사를 짚는다"),
		Skip->TutorialAcquireCompanyKey == Key && Demolish->TutorialAcquireCompanyKey == Key);

	// 지정 회사가 레벨 배치 부지의 단독 입주자여야 철거 뒤 그 땅을 나중에 바로 살 수 있다
	bool bSoleOnPlacedPlot = false;
	Plots->ForeachRow<FCityPlotData>(Context, [Key, &bSoleOnPlacedPlot](const FName&, const FCityPlotData& Plot)
	{
		bSoleOnPlacedPlot |= Plot.bPlacedInLevel && !Plot.bOwnedAtStart
			&& Plot.OccupantCompanyKeys.Num() == 1 && Plot.OccupantCompanyKeys[0] == Key;
	});
	TestTrue(*FString::Printf(TEXT("회사 %d 은 레벨 배치 부지의 단독 입주자"), Key), bSoleOnPlacedPlot);
	TestTrue(TEXT("레벨 배치 부지는 인접 게이트 면제 ― 끄면 2-D 는 「인접 부지부터」로 잠긴다"),
		CityPlotRules::bAuthoredPlotsBypassAdjacency);
	return true;
}

#endif
