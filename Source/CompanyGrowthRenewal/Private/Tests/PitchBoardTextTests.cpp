#include "Misc/AutomationTest.h"
#include "UI/PitchBoardText.h"

#if WITH_DEV_AUTOMATION_TESTS

using namespace PitchBoardText;

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FCGRPitchBoardWordingTest,
	"CGR.Pitch.BoardWording",
	EAutomationTestFlags::ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FCGRPitchBoardWordingTest::RunTest(const FString& Parameters)
{
	TestTrue(TEXT("기획 받침"), HasBatchim(TEXT("기획")));
	TestTrue(TEXT("그래픽 받침"), HasBatchim(TEXT("그래픽")));
	TestFalse(TEXT("사운드 받침 없음"), HasBatchim(TEXT("사운드")));
	TestFalse(TEXT("QA 라틴"), HasBatchim(TEXT("QA")));
	TestEqual(TEXT("이"), MakeShortageSentence(FText::FromString(TEXT("그래픽"))).ToString(), FString(TEXT("그래픽이 부족합니다")));
	TestEqual(TEXT("가"), MakeShortageSentence(FText::FromString(TEXT("사운드"))).ToString(), FString(TEXT("사운드가 부족합니다")));
	TestEqual(TEXT("QA 가"), MakeShortageSentence(FText::FromString(TEXT("QA"))).ToString(), FString(TEXT("QA가 부족합니다")));
	TestEqual(TEXT("다음 등급 C→B"), NextGradeLetter(TEXT("C")), FString(TEXT("B")));
	TestEqual(TEXT("S 는 없음"), NextGradeLetter(TEXT("S")), FString());
	TestEqual(TEXT("힌트"), MakeNextGradeHint(FText::FromString(TEXT("개발")), TEXT("B")).ToString(), FString(TEXT("개발 투자 시 예상 B")));
	TestEqual(TEXT("최고 등급 문구"), MakeNextGradeHint(FText::FromString(TEXT("개발")), TEXT("")).ToString(), FString(TEXT("현재 팀으로 최고 등급입니다")));
	// 수량 금지 — 문구 어디에도 "명" 이 없어야 한다
	TestFalse(TEXT("수량 없음"), MakeShortageSentence(FText::FromString(TEXT("개발"))).ToString().Contains(TEXT("명")));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FCGRPitchBoardRecommendTest,
	"CGR.Pitch.BoardRecommend",
	EAutomationTestFlags::ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FCGRPitchBoardRecommendTest::RunTest(const FString& Parameters)
{
	auto E = [](int32 Idx, bool bRisk, bool bDev, int64 Rev, float Worst)
	{
		FPitchBoardEntry R; R.ProjectIndex = Idx; R.bHasOutlook = true; R.bGateRisk = bRisk; R.bDeveloped = bDev;
		R.EstimatedRevenue = Rev; R.WorstRatio = Worst; return R;
	};
	// 1) 통과·미개발 중 수익 최대
	{
		TArray<FPitchBoardEntry> L = { E(1, false, true, 900, 3.f), E(2, false, false, 300, 1.2f), E(3, false, false, 500, 0.9f), E(4, true, false, 999, 0.4f) };
		TestEqual(TEXT("통과·미개발 수익 최대 = #3"), ComputeRecommendedIndex(L), 3);
	}
	// 2) 통과·미개발 없음 → 통과·개발함 수익 최대
	{
		TArray<FPitchBoardEntry> L = { E(1, false, true, 900, 3.f), E(2, true, false, 300, 0.45f) };
		TestEqual(TEXT("재개발 폴백 = #1"), ComputeRecommendedIndex(L), 1);
	}
	// 3) 통과 없음 → INDEX_NONE, 가장 가까운 미달 = WorstRatio 최대
	{
		TArray<FPitchBoardEntry> L = { E(2, true, false, 300, 0.45f), E(3, true, false, 500, 0.49f) };
		TestEqual(TEXT("추천 없음"), ComputeRecommendedIndex(L), (int32)INDEX_NONE);
		TestEqual(TEXT("가까운 미달 = #3"), ComputeClosestShortIndex(L), 3);
	}
	// 4) 수익 동률은 번호 작은 쪽
	{
		TArray<FPitchBoardEntry> L = { E(5, false, false, 500, 1.f), E(2, false, false, 500, 1.f) };
		TestEqual(TEXT("동률 = #2"), ComputeRecommendedIndex(L), 2);
	}
	// 5) 전망 없음(로스터 0)은 후보 제외
	{
		FPitchBoardEntry NoOutlook; NoOutlook.ProjectIndex = 7; NoOutlook.bHasOutlook = false; NoOutlook.bGateRisk = false;
		TArray<FPitchBoardEntry> L = { NoOutlook };
		TestEqual(TEXT("전망 없음 제외"), ComputeRecommendedIndex(L), (int32)INDEX_NONE);
	}
	// 6) 음수 수익도 후보다 — 초기값 센티널(-1)이 삼키면 안 된다
	{
		TArray<FPitchBoardEntry> L = { E(3, false, false, -500, 0.f), E(9, false, false, -200, 0.f) };
		TestEqual(TEXT("음수끼리는 덜 나쁜 쪽 = #9"), ComputeRecommendedIndex(L), 9);
	}
	// 7) 수익이 정확히 -1 인 단독 후보도 뽑힌다
	{
		TArray<FPitchBoardEntry> L = { E(3, false, false, -1, 0.f) };
		TestEqual(TEXT("수익 -1 단독 = #3"), ComputeRecommendedIndex(L), 3);
	}
	// 8) 달성률 0 동률도 번호 작은 쪽 — BestRatio 센티널에 먹히지 않는다
	{
		TArray<FPitchBoardEntry> L = { E(8, true, false, 0, 0.f), E(4, true, false, 0, 0.f) };
		TestEqual(TEXT("달성률 0 동률 = #4"), ComputeClosestShortIndex(L), 4);
	}
	// 9) 후보가 하나도 없으면 추천도 가장 가까운 미달도 없다
	{
		const TArray<FPitchBoardEntry> Empty;
		TestEqual(TEXT("빈 배열 추천"), ComputeRecommendedIndex(Empty), (int32)INDEX_NONE);
		TestEqual(TEXT("빈 배열 미달"), ComputeClosestShortIndex(Empty), (int32)INDEX_NONE);
	}
	// 타일 분류
	{
		TestEqual(TEXT("잠금 우선"), (int32)ClassifyTile(E(11, false, false, 1, 2.f), true, false), (int32)ETileVerdict::Locked);
		TestEqual(TEXT("선착수"), (int32)ClassifyTile(E(11, false, false, 1, 2.f), false, true), (int32)ETileVerdict::Preview);
		TestEqual(TEXT("재개발"), (int32)ClassifyTile(E(1, false, true, 1, 2.f), false, false), (int32)ETileVerdict::Redevelop);
		TestEqual(TEXT("통과"), (int32)ClassifyTile(E(2, false, false, 1, 2.f), false, false), (int32)ETileVerdict::Pass);
		TestEqual(TEXT("미달"), (int32)ClassifyTile(E(3, true, false, 1, .4f), false, false), (int32)ETileVerdict::Short);
		// 로스터 0 = 판정 불가(Wait). 미달(Short)로 떨어지면 타일이 레드로 칠해져 없는 결론을 내민다
		FPitchBoardEntry NoOutlookTile; NoOutlookTile.ProjectIndex = 5; NoOutlookTile.bHasOutlook = false; NoOutlookTile.bGateRisk = true;
		TestEqual(TEXT("전망 없음 = 대기"), (int32)ClassifyTile(NoOutlookTile, false, false), (int32)ETileVerdict::Wait);
		NoOutlookTile.bGateRisk = false;
		TestEqual(TEXT("전망 없음은 게이트와 무관하게 대기"), (int32)ClassifyTile(NoOutlookTile, false, false), (int32)ETileVerdict::Wait);
		TestEqual(TEXT("잠금은 대기보다도 우선"), (int32)ClassifyTile(NoOutlookTile, true, false), (int32)ETileVerdict::Locked);
		TestEqual(TEXT("잠금+선착수 동시 = 잠금"), (int32)ClassifyTile(E(11, false, false, 1, 2.f), true, true), (int32)ETileVerdict::Locked);
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FCGRWorstDisciplineTest,
	"CGR.Pitch.WorstDiscipline",
	EAutomationTestFlags::ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FCGRWorstDisciplineTest::RunTest(const FString& Parameters)
{
	int32 WorstSlot = 0;
	float Ratio = 0.f;

	// 최저 달성률 칸을 고른다
	{
		const TArray<float> Scores  = { 90.f, 60.f, 50.f, 20.f, 80.f, 70.f };
		const TArray<float> Targets = { 100.f, 100.f, 100.f, 100.f, 100.f, 100.f };
		TestTrue(TEXT("고른다"), FindWorstDiscipline(Scores, Targets, WorstSlot, Ratio));
		TestEqual(TEXT("최저 = 슬롯 3"), WorstSlot, 3);
		TestEqual(TEXT("비율 0.2"), Ratio, 0.2f);
	}
	// 목표 0(비활성) 칸은 건너뛴다 — 0/0 을 최저로 잡으면 요구하지도 않는 직능을 처방한다
	{
		const TArray<float> Scores  = { 90.f, 0.f, 50.f, 60.f, 0.f, 70.f };
		const TArray<float> Targets = { 100.f, 0.f, 100.f, 100.f, 0.f, 100.f };
		TestTrue(TEXT("비활성 제외 후에도 고른다"), FindWorstDiscipline(Scores, Targets, WorstSlot, Ratio));
		TestEqual(TEXT("최저 = 슬롯 2"), WorstSlot, 2);
	}
	// 전부 비활성 = 고를 칸이 없다
	{
		const TArray<float> Zero6 = { 0.f, 0.f, 0.f, 0.f, 0.f, 0.f };
		TestFalse(TEXT("전부 비활성 = false"), FindWorstDiscipline(Zero6, Zero6, WorstSlot, Ratio));
		TestEqual(TEXT("실패는 INDEX_NONE"), WorstSlot, (int32)INDEX_NONE);
		TestEqual(TEXT("실패는 비율 0"), Ratio, 0.f);
	}
	// 크기가 6이 아니면 계산 자체를 하지 않는다
	{
		const TArray<float> Three = { 1.f, 1.f, 1.f };
		const TArray<float> Six   = { 1.f, 1.f, 1.f, 1.f, 1.f, 1.f };
		TestFalse(TEXT("점수 크기 불일치"), FindWorstDiscipline(Three, Six, WorstSlot, Ratio));
		TestFalse(TEXT("목표 크기 불일치"), FindWorstDiscipline(Six, Three, WorstSlot, Ratio));
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FCGRRoundsToLevelUpTest,
	"CGR.Pitch.RoundsToLevelUp",
	EAutomationTestFlags::ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FCGRRoundsToLevelUpTest::RunTest(const FString& Parameters)
{
	TestEqual(TEXT("150 중 0, 판당 75 = 2"), ComputeRoundsToLevelUp(0.f, 150.f, 75.f), 2);
	TestEqual(TEXT("150 중 100, 판당 75 = 1"), ComputeRoundsToLevelUp(100.f, 150.f, 75.f), 1);
	TestEqual(TEXT("이미 도달 = 1 (다음 판에 레벨업)"), ComputeRoundsToLevelUp(150.f, 150.f, 75.f), 1);
	TestEqual(TEXT("지급 0 = 0"), ComputeRoundsToLevelUp(0.f, 150.f, 0.f), 0);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FCGRPitchTeamOutlookTipTest,
	"CGR.Pitch.TeamOutlookTip",
	EAutomationTestFlags::ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FCGRPitchTeamOutlookTipTest::RunTest(const FString& Parameters)
{
	auto R = [](const TCHAR* DiscName, float Score, float Target, int32 Percent)
	{
		FOutlookTipRow Out; Out.Name = FText::FromString(DiscName); Out.Score = Score; Out.Target = Target; Out.Percent = Percent; return Out;
	};
	const TArray<FOutlookTipRow> Rows = { R(TEXT("기획"), 49.4f, 61.f, 81), R(TEXT("개발"), 112.4f, 73.f, 154) };
	const FString Base = TEXT("기획  49.4 / 목표 61  81%\n개발  112.4 / 목표 73  154%\n\n필요한 분야가 모두 목표의 50% 이상이면 출시할 수 있습니다.");

	TestEqual(TEXT("장비 없음"), BuildTeamOutlookTip(Rows, .5f, false), Base);
	TestEqual(TEXT("조건부 장비 줄 추가"), BuildTeamOutlookTip(Rows, .5f, true),
		Base + TEXT("\n조건부 장비 효과는 예상 점수·등급·수익에 포함되지 않습니다."));
	// 빈 문자열이어야 툴팁이 안 열린다 — 장비 줄도 혼자 남지 않는다
	TestEqual(TEXT("행 0개 = 빈 문자열"), BuildTeamOutlookTip(TArray<FOutlookTipRow>(), .5f, true), FString());
	{
		const TArray<FOutlookTipRow> Qa = { R(TEXT("QA"), 10.f, 12.5f, 80) };
		FString FirstLine;
		FString RestLines;
		BuildTeamOutlookTip(Qa, .5f, false).Split(TEXT("\n"), &FirstLine, &RestLines);
		TestEqual(TEXT("목표 비정수 = 소수 1자리"), FirstLine, FString(TEXT("QA  10.0 / 목표 12.5  80%")));
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FCGRPitchBoardTutorialSelectionTest,
	"CGR.Pitch.TutorialProjectSelection",
	EAutomationTestFlags::ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FCGRPitchBoardTutorialSelectionTest::RunTest(const FString& Parameters)
{
	FPitchBoardEntry Entry;
	Entry.bHasOutlook = true;
	Entry.bGateRisk = false;
	for (int32 RequiredProject : { 1, 2, 3 })
	{
		int32 SelectableCount = 0;
		for (int32 ProjectIndex = 1; ProjectIndex <= 10; ++ProjectIndex)
		{
			Entry.ProjectIndex = ProjectIndex;
			const ETileVerdict Verdict = ClassifyTile(Entry, false, false, RequiredProject);
			TestEqual(TEXT("목표 외 기획안은 표시하되 잠금"), (int32)Verdict,
				(int32)(ProjectIndex == RequiredProject ? ETileVerdict::Pass : ETileVerdict::Locked));
			if (Verdict != ETileVerdict::Locked) ++SelectableCount;
		}
		TestEqual(TEXT("현재 단계에서 튜토리얼 대상 하나만 선택 가능"), SelectableCount, 1);
	}

	Entry.ProjectIndex = 2;
	Entry.bGateRisk = true;
	TestEqual(TEXT("대상은 예상 미달이어도 선택 가능"), (int32)ClassifyTile(Entry, false, false, 2), (int32)ETileVerdict::Short);
	Entry.bHasOutlook = false;
	TestEqual(TEXT("대상은 전망 없음이어도 선택 가능"), (int32)ClassifyTile(Entry, false, false, 2), (int32)ETileVerdict::Wait);
	Entry.bHasOutlook = true;
	Entry.bGateRisk = false;
	Entry.bDeveloped = true;
	TestEqual(TEXT("대상 재개발 허용"), (int32)ClassifyTile(Entry, false, false, 2), (int32)ETileVerdict::Redevelop);
	TestEqual(TEXT("대상도 미해금 단계는 잠금"), (int32)ClassifyTile(Entry, true, false, 2), (int32)ETileVerdict::Locked);
	TestEqual(TEXT("미리보기보다 튜토리얼 대상 제한 우선"), (int32)ClassifyTile(Entry, false, true, 3), (int32)ETileVerdict::Locked);
	TestEqual(TEXT("일반 보드는 기존 재개발 판정 유지"), (int32)ClassifyTile(Entry, false, false), (int32)ETileVerdict::Redevelop);
	TestEqual(TEXT("제약 0이면 다른 기획안도 선택 가능"), (int32)ClassifyTile(Entry, false, false, 0), (int32)ETileVerdict::Redevelop);
	TestEqual(TEXT("음수 제약도 일반 선택 유지"), (int32)ClassifyTile(Entry, false, false, -1), (int32)ETileVerdict::Redevelop);
	TestEqual(TEXT("일반 보드 미리보기 유지"), (int32)ClassifyTile(Entry, false, true, 0), (int32)ETileVerdict::Preview);
	return true;
}


#endif
