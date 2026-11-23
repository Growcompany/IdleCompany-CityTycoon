#include "Data/EmployeeTypes.h"
#include "Data/SideContentRules.h"
#include "Data/SideSkylineAce.h"
#include "Data/SideSkylineTypes.h"
#include "Data/SkylineLobbyView.h"
#include "Engine/GameInstance.h"
#include "Global/GlobalUtilFunctions.h"
#include "Manager/SideContentSubsystem.h"
#include "Manager/TableManagerSubsystem.h"
#include "Misc/AutomationTest.h"
#include "Table/SkylineTowerTable.h"
#include "Tests/SkylineSubsystemTestAccessor.h"
#include "UObject/StrongObjectPtr.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace
{
	FSkylineAce MakeClimbAce(int32 EmployeeID, int32 AceSlot, float Power)
	{
		FSkylineAce Ace;
		Ace.EmployeeID = EmployeeID;
		Ace.Slot = AceSlot;
		Ace.Industry = ECompanyType::Game;
		Ace.Power = Power;
		return Ace;
	}

	FSkylineAce MakeEmptySlot(int32 AceSlot)
	{
		FSkylineAce Ace;
		Ace.Slot = AceSlot;
		Ace.Industry = ECompanyType::Game;
		return Ace;
	}

	// 화면 줄임 글자(「6.25M」·「999」)를 다시 정수로 — 보이는 두 숫자끼리의 대소를 판정과 비교한다
	int64 ParseShownPower(const FString& Shown)
	{
		FString Number = Shown.Replace(TEXT(","), TEXT(""));
		double Scale = 1.0;
		struct FSuffix { TCHAR Letter; double Factor; };
		const FSuffix Suffixes[] = { { TEXT('K'), 1e3 }, { TEXT('M'), 1e6 }, { TEXT('B'), 1e9 }, { TEXT('T'), 1e12 } };
		for (const FSuffix& Suffix : Suffixes)
		{
			if (Number.EndsWith(FString::Chr(Suffix.Letter)))
			{
				Scale = Suffix.Factor;
				Number.LeftChopInline(1);
				break;
			}
		}
		return FMath::RoundToInt64(FCString::Atod(*Number) * Scale);
	}

	// 판정(실제 팀 ≥ 요구)과 보이는 글자의 대소가 같은 쪽인가
	bool ShownAgreesWithVerdict(float Team, float Requirement)
	{
		const int64 ShownTeam = ParseShownPower(FSkylineLobbyView::MakePowerText(Team).ToString());
		const int64 ShownReq = ParseShownPower(FSkylineLobbyView::MakeRequirementText(Requirement, Team).ToString());
		return (Team >= Requirement) == (ShownTeam >= ShownReq);
	}

	float SumAcePower(const TArray<FSkylineAce>& Aces)
	{
		float Sum = 0.f;
		for (const FSkylineAce& Ace : Aces) Sum += Ace.Power;
		return Sum;
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FCGRSkylineClimbRulesTest,
	"CGR.SideContent.Skyline.ClimbRules",
	EAutomationTestFlags::ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FCGRSkylineClimbRulesTest::RunTest(const FString& Parameters)
{
	const FSkylineCurve Curve;
	const TArray<FName> Tenants = { FName(TEXT("PixelForge")), FName(TEXT("Moonlight")), FName(TEXT("NeonDream")) };

	// 요구치 곡선 — 일반·보스·범위 밖
	{
		// 요구치 = 곡선 값의 버림 정수(보이는 숫자 그대로 판정, §13.17) — 68 x 1.05^37 = 413.66
		TestEqual(TEXT("38층 요구치 = 버림 정수"), FSideContentRules::SkylineRequirement(Curve, 38), 413.f);
		TestEqual(TEXT("40층 = 보스 배율(버림)"), FSideContentRules::SkylineRequirement(Curve, 40), FMath::FloorToFloat(68.f * FMath::Pow(1.05f, 39.f) * 1.6f));
		TestEqual(TEXT("MaxFloor 초과 = 0"), FSideContentRules::SkylineRequirement(Curve, 101), 0.f);
		TestEqual(TEXT("0층 = 0"), FSideContentRules::SkylineRequirement(Curve, 0), 0.f);
		TestTrue(TEXT("40층은 보스"), FSideContentRules::IsSkylineBoss(Curve, 40));
		TestFalse(TEXT("41층은 일반"), FSideContentRules::IsSkylineBoss(Curve, 41));
		TestFalse(TEXT("0층은 보스 아님"), FSideContentRules::IsSkylineBoss(Curve, 0));
	}

	// 팀 파워 760 · 37층부터 → 50층 보스에서 멈춘다
	TArray<FSkylineAce> SixAces;
	SixAces.Add(MakeClimbAce(1, 0, 200.f));
	SixAces.Add(MakeClimbAce(2, 1, 160.f));
	SixAces.Add(MakeClimbAce(3, 2, 140.f));
	SixAces.Add(MakeClimbAce(4, 3, 120.f));
	SixAces.Add(MakeClimbAce(5, 4, 80.f));
	SixAces.Add(MakeClimbAce(6, 5, 60.f));
	const float TeamPower = SumAcePower(SixAces);
	TestEqual(TEXT("픽스처 팀 파워 760"), TeamPower, 760.f);
	{
		FRandomStream Rng(12345);
		const TArray<FSkylineFloorBeat> Beats = FSideContentRules::SimulateSkylineClimb(SixAces, Curve, 37, Rng, Tenants);
		if (TestEqual(TEXT("38~50층 = 13개"), Beats.Num(), 13))
		{
			const FSkylineFloorBeat& Last = Beats.Last();
			TestEqual(TEXT("마지막 = 50층"), Last.Floor, 50);
			TestTrue(TEXT("50층은 보스"), Last.bBoss);
			TestFalse(TEXT("50층에서 멈춘다"), Last.bPassed);
			TestEqual(TEXT("멈춘 층 요구치"), Last.Requirement, FSideContentRules::SkylineRequirement(Curve, 50));
			for (int32 Index = 0; Index < Beats.Num() - 1; ++Index)
			{
				TestTrue(*FString::Printf(TEXT("%d층 통과"), Beats[Index].Floor), Beats[Index].bPassed);
				TestEqual(TEXT("층 번호 연속"), Beats[Index].Floor, 38 + Index);
			}
		}
	}

	// 보스 층 = 조건·입주사 없음, 일반 층 = 팀 파워 + 대상 에이스 × 0.5, 빈 슬롯은 뽑히지 않는다
	{
		TArray<FSkylineAce> WithHoles = SixAces;
		WithHoles[1] = MakeEmptySlot(1);
		WithHoles[4] = MakeEmptySlot(4);
		const float HolePower = SumAcePower(WithHoles);

		for (int32 Seed = 0; Seed < 50; ++Seed)
		{
			FRandomStream Rng(Seed);
			const TArray<FSkylineFloorBeat> Beats = FSideContentRules::SimulateSkylineClimb(WithHoles, Curve, 0, Rng, Tenants);
			TestTrue(TEXT("등반 결과가 있다"), Beats.Num() > 0);
			for (const FSkylineFloorBeat& Beat : Beats)
			{
				TestEqual(TEXT("요구치 = 곡선"), Beat.Requirement, FSideContentRules::SkylineRequirement(Curve, Beat.Floor));
				if (Beat.bBoss)
				{
					TestEqual(TEXT("보스 층 조건 없음"), Beat.ConditionAceIndex, static_cast<int32>(INDEX_NONE));
					TestEqual(TEXT("보스 층 유효 파워 = 팀 파워"), Beat.EffectivePower, HolePower);
					TestEqual(TEXT("보스 층 입주사 안 뽑음"), Beat.TenantRow, FName(NAME_None));
					continue;
				}
				if (!TestTrue(TEXT("일반 층 조건 인덱스 유효"), WithHoles.IsValidIndex(Beat.ConditionAceIndex))) continue;
				TestFalse(*FString::Printf(TEXT("빈 슬롯은 뽑히지 않는다 (시드 %d)"), Seed), WithHoles[Beat.ConditionAceIndex].IsEmpty());
				TestEqual(TEXT("일반 층 유효 파워"), Beat.EffectivePower,
					HolePower + FSideContentRules::SkylineConditionBonus(WithHoles[Beat.ConditionAceIndex].Power, Curve.ConditionMul));
				TestTrue(TEXT("입주사는 풀에서"), Tenants.Contains(Beat.TenantRow));
			}
		}
	}

	// 조건으로만 넘는 층 — 두 에이스가 같아서 어느 쪽이 뽑혀도 유효 파워 75, 1층 요구치 68 > 팀 파워 60
	{
		TArray<FSkylineAce> Pair;
		Pair.Add(MakeClimbAce(1, 0, 30.f));
		Pair.Add(MakeEmptySlot(1));
		Pair.Add(MakeClimbAce(2, 2, 30.f));

		FRandomStream Rng(7);
		const TArray<FSkylineFloorBeat> Beats = FSideContentRules::SimulateSkylineClimb(Pair, Curve, 0, Rng, Tenants);
		if (TestTrue(TEXT("조건 등반 결과 있음"), Beats.Num() >= 2))
		{
			const FSkylineFloorBeat& First = Beats[0];
			TestTrue(TEXT("팀 파워 < 요구치"), 60.f < First.Requirement);
			TestTrue(TEXT("요구치 <= 유효 파워"), First.Requirement <= First.EffectivePower);
			TestEqual(TEXT("유효 파워 75"), First.EffectivePower, 75.f, 0.001f);
			TestTrue(TEXT("조건 덕에 1층 통과"), First.bPassed);
			TestFalse(TEXT("결국 어딘가에서 멈춘다"), Beats.Last().bPassed);
		}
	}

	// 최고 층에서 시작 → 빈 배열, 최고 층에 닿으면 마지막 원소 bPassed=true
	{
		FRandomStream Rng(1);
		TestEqual(TEXT("From = MaxFloor → 빈 배열"), FSideContentRules::SimulateSkylineClimb(SixAces, Curve, Curve.MaxFloor, Rng, Tenants).Num(), 0);

		TArray<FSkylineAce> Titan;
		Titan.Add(MakeClimbAce(9, 0, 1.0e9f));
		const TArray<FSkylineFloorBeat> Beats = FSideContentRules::SimulateSkylineClimb(Titan, Curve, 95, Rng, Tenants);
		if (TestEqual(TEXT("96~100층 = 5개"), Beats.Num(), 5))
		{
			TestEqual(TEXT("마지막 = MaxFloor"), Beats.Last().Floor, Curve.MaxFloor);
			TestTrue(TEXT("최고 층 도달 = 통과"), Beats.Last().bPassed);
		}
	}

	// 입주사 풀이 비면 NAME_None
	{
		FRandomStream Rng(3);
		const TArray<FSkylineFloorBeat> Beats = FSideContentRules::SimulateSkylineClimb(SixAces, Curve, 37, Rng, TArray<FName>());
		for (const FSkylineFloorBeat& Beat : Beats)
		{
			TestEqual(TEXT("빈 풀 → NAME_None"), Beat.TenantRow, FName(NAME_None));
		}
		TestTrue(TEXT("빈 풀에서도 등반은 진행"), Beats.Num() > 0);
	}

	return true;
}

// 판정 숫자(정수)끼리 맞아야 한다 — 칸은 정수, 칸 합 = 팀 파워, 조건 칸 가산을 더하면 = 유효 파워,
// 로비 판정(실제 Build·ComputeSkylineBlockReason·DecideVerdict)과 등반 통과 = 그 정수끼리의 비교(§13.17).
// 화면은 이 정수를 공용 줄임 표기로 보인다 — 문턱 아래는 정확한 정수라 작은 값의 칸 합이 그대로 보인다.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FCGRSkylineShownNumbersTest,
	"CGR.SideContent.Skyline.ShownNumbers",
	EAutomationTestFlags::ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FCGRSkylineShownNumbersTest::RunTest(const FString& Parameters)
{
	TStrongObjectPtr<UGameInstance> GameInstance(NewObject<UGameInstance>());
	TStrongObjectPtr<USideContentSubsystem> Side(NewObject<USideContentSubsystem>(GameInstance.Get()));
	TStrongObjectPtr<UTableManagerSubsystem> Tables(NewObject<UTableManagerSubsystem>(GameInstance.Get()));
	FSkylineSubsystemTestAccessor::InitTables(*Tables);

	const FName GameTower(TEXT("Game"));
	const FName CollabTower(TEXT("AllStar"));
	const FSkylineTowerRow* CollabRow = Tables->GetSkylineTower(CollabTower);
	if (!TestNotNull(TEXT("AllStar 탑 행"), CollabRow)) return false;

	const TArray<ECompanyType> Industries = { ECompanyType::Game, ECompanyType::IT, ECompanyType::Electronics, ECompanyType::Automobile };
	FSkylineEnv Env;
	Env.Tables = Tables.Get();
	// 콜라보 타워 본사 레벨 잠금을 넘겨 판정 경로 전체를 탄다
	Env.HQLevel = FMath::Max(CollabRow->RequiredHQLevel, 1) + 10;
	for (ECompanyType Industry : Industries)
	{
		Env.AvailableIndustries.Add(Industry);
		Env.UnlockedIndustries.Add(Industry);
	}

	FRandomStream Rng(20261028);
	int32 NextID = 1;
	auto MakeSampleEmployee = [&Rng, &NextID](int32 SlotCount, int32 BuildingIndex)
	{
		FEmployeeInstance E;
		E.EmployeeID = NextID++;
		E.Level = Rng.RandRange(1, 30);
		E.EnhancementLevel = Rng.RandRange(0, 12);
		E.DisciplinePoints.Init(0, SlotCount);
		E.DisciplinePoints[Rng.RandRange(0, SlotCount - 1)] = Rng.RandRange(3, 60);
		E.AssignedBuildingIndex = BuildingIndex;
		return E;
	};
	auto IsWhole = [](float Value) { return FMath::Frac(Value) == 0.f; };

	int32 NonWhole = 0;
	int32 SumMismatches = 0;
	int32 VerdictMismatches = 0;
	int32 Passes = 0;
	int32 Luckies = 0;
	int32 Shorts = 0;
	int32 ConditionBeats = 0;
	int32 ShownContradictions = 0;
	for (int32 Sample = 0; Sample < 200; ++Sample)
	{
		TArray<FEmployeeInstance> Roster;
		Env.BuildingIndustry.Reset();
		for (int32 Building = 0; Building < 6; ++Building)
		{
			const ECompanyType Industry = Industries[Building % Industries.Num()];
			Env.BuildingIndustry.Add(Building, Industry);
			const int32 Slots = GetDisciplineCountForCompany(Industry);
			for (int32 Member = Rng.RandRange(1, 8); Member > 0; --Member) Roster.Add(MakeSampleEmployee(Slots, Building));
		}
		Env.Roster = &Roster;
		FSkylineSubsystemTestAccessor::SetEnv(*Side, Env);
		FSideContentSaveData Save;
		Save.SkylineEntries = 2;
		Save.LastRefillDayKey = TEXT("2026-10-28");
		Side->SetSideContentData(Save);

		for (const FName& Tower : { GameTower, CollabTower })
		{
			for (int32 Best = 0; Best < 100; Best += 7)
			{
				Side->DebugSetSkyline(Tower, Best, -1);
				const FSkylineLobbyView View = FSkylineLobbyView::Build(*Side, Tower);

				// 로비 = 행 정수 합 vs 팀 파워
				int64 RowSum = 0;
				float Strongest = 0.f;
				for (const FSkylineAce& Ace : View.Aces)
				{
					NonWhole += IsWhole(Ace.Power) ? 0 : 1;
					RowSum += static_cast<int64>(Ace.Power);
					if (!Ace.IsEmpty()) Strongest = FMath::Max(Strongest, Ace.Power);
				}
				NonWhole += (IsWhole(View.TeamPower) && IsWhole(View.NextRequirement)) ? 0 : 1;
				SumMismatches += RowSum != static_cast<int64>(View.TeamPower) ? 1 : 0;
				ShownContradictions += ShownAgreesWithVerdict(View.TeamPower, View.NextRequirement) ? 0 : 1;

				// 로비 판정 띠 = 실제 함수가 낸 결과가 판정 정수끼리의 비교와 같다
				switch (View.Verdict)
				{
				case ESkylineLobbyVerdict::Pass:  ++Passes;  VerdictMismatches += View.TeamPower >= View.NextRequirement ? 0 : 1; break;
				case ESkylineLobbyVerdict::Lucky: ++Luckies; VerdictMismatches += View.TeamPower < View.NextRequirement ? 0 : 1; break;
				default: break;
				}
				if (View.Block == ESkylineBlockReason::PowerShort)
				{
					++Shorts;
					const float Bonus = View.bNextFloorBoss ? 0.f : FSideContentRules::SkylineConditionBonus(Strongest, Tables->GetSkylineTower(Tower)->ConditionMul);
					VerdictMismatches += View.TeamPower + Bonus < View.NextRequirement ? 0 : 1;
				}
			}

			// 등반 = 카드 정수(조건 카드만 가산) 합 vs 유효 파워, 통과 ⇔ 유효 ≥ 요구
			const TArray<FSkylineAce> Team = Side->GetSkylineAces(Tower);
			FSkylineCurve Easy;
			Easy.Base = FMath::Max(Side->GetSkylineTeamPower(Tower) * 0.4f, 1.f);
			for (const FSkylineFloorBeat& Beat : FSideContentRules::SimulateSkylineClimb(Team, Easy, 0, Rng, TArray<FName>()))
			{
				int64 CardSum = 0;
				for (int32 Index = 0; Index < Team.Num(); ++Index)
				{
					const float Card = Team[Index].Power;
					CardSum += static_cast<int64>(Index == Beat.ConditionAceIndex ? Card + FSideContentRules::SkylineConditionBonus(Card, Easy.ConditionMul) : Card);
				}
				ConditionBeats += Beat.ConditionAceIndex != INDEX_NONE ? 1 : 0;
				NonWhole += (IsWhole(Beat.EffectivePower) && IsWhole(Beat.Requirement)) ? 0 : 1;
				SumMismatches += CardSum != static_cast<int64>(Beat.EffectivePower) ? 1 : 0;
				VerdictMismatches += Beat.bPassed != (Beat.EffectivePower >= Beat.Requirement) ? 1 : 0;
				ShownContradictions += ShownAgreesWithVerdict(Beat.EffectivePower, Beat.Requirement) ? 0 : 1;
			}
		}
	}
	TestTrue(TEXT("전제: 조건 층 표본이 있다"), ConditionBeats > 100);
	TestTrue(*FString::Printf(TEXT("전제: 로비 판정 3종이 모두 나온다 (돌파 %d · 조건부 %d · 파워 부족 %d)"), Passes, Luckies, Shorts),
		Passes > 0 && Luckies > 0 && Shorts > 0);
	TestEqual(TEXT("칸·팀·유효·요구 파워는 정수 (어긋난 표본 수)"), NonWhole, 0);
	TestEqual(TEXT("칸 정수 합 = 팀·유효 파워 (어긋난 표본 수)"), SumMismatches, 0);
	TestEqual(TEXT("판정 = 판정 정수끼리의 비교 (어긋난 표본 수)"), VerdictMismatches, 0);
	TestEqual(TEXT("보이는 팀·요구 글자의 대소 = 판정 (로비·등반, 어긋난 표본 수)"), ShownContradictions, 0);
	TestEqual(TEXT("홀수 칸 35 의 조건 가산 = round(17.5) = 18 → 카드 53 과 같다"), FSideContentRules::SkylineConditionBonus(35.f, 1.5f), 18.f);

	// 표기 = 게임 공용 줄임(돈과 같은 함수). 파워는 내림, 요구는 통과면 내림·아니면 올림, 부족은 올림. 문턱 아래는 정확한 정수.
	// 숫자 칸이 Bungee(한글 없음)라 서양식 K/M/B — 「만」이 박스로 그려지지 않게 결과 글자가 ASCII 인지도 본다
	TestEqual(TEXT("큰 파워 표기 = AbbreviateNumber(서양식, 내림)"),
		FSkylineLobbyView::MakePowerText(12345678.f).ToString(),
		UGlobalUtilFunctions::AbbreviateNumber(12345678, ENumberAbbrevStyle::WesternSuffix, ENumberRoundMode::Floor).ToString());
	TestEqual(TEXT("못 넘는 요구 표기 = AbbreviateNumber(서양식, 올림)"),
		FSkylineLobbyView::MakeRequirementText(12345678.f, 0.f).ToString(),
		UGlobalUtilFunctions::AbbreviateNumber(12345678, ENumberAbbrevStyle::WesternSuffix, ENumberRoundMode::Ceil).ToString());
	TestEqual(TEXT("넘는 요구 표기 = AbbreviateNumber(서양식, 내림)"),
		FSkylineLobbyView::MakeRequirementText(12345678.f, 12345678.f).ToString(),
		UGlobalUtilFunctions::AbbreviateNumber(12345678, ENumberAbbrevStyle::WesternSuffix, ENumberRoundMode::Floor).ToString());
	TestEqual(TEXT("부족 표기 = AbbreviateNumber(서양식, 올림)"),
		FSkylineLobbyView::MakeShortfallText(12345678.f).ToString(),
		UGlobalUtilFunctions::AbbreviateNumber(12345678, ENumberAbbrevStyle::WesternSuffix, ENumberRoundMode::Ceil).ToString());
	TestNotEqual(TEXT("큰 파워는 실제로 줄여 보인다"), FSkylineLobbyView::MakePowerText(12345678.f).ToString(), FText::AsNumber(12345678).ToString());
	TestEqual(TEXT("문턱 아래 파워는 정확한 정수"), FSkylineLobbyView::MakePowerText(999.f).ToString(), FText::AsNumber(999).ToString());
	for (const float Sample : { 999.f, 12345.f, 12345678.f, 1234567890.f })
	{
		for (const FString& Shown : { FSkylineLobbyView::MakePowerText(Sample).ToString(), FSkylineLobbyView::MakeRequirementText(Sample, 0.f).ToString(),
			FSkylineLobbyView::MakeRequirementText(Sample, Sample).ToString(), FSkylineLobbyView::MakeShortfallText(Sample).ToString() })
		{
			bool bAscii = true;
			for (const TCHAR Ch : Shown) bAscii &= Ch < 128;
			TestTrue(*FString::Printf(TEXT("Bungee 숫자 칸 표기는 ASCII 만 (%s)"), *Shown), bAscii);
		}
	}
	return true;
}

// 경계 표기 — 팀은 내림, 요구는 통과면 내림·아니면 올림. 그래야 통과인데 요구가 더 커 보이거나(6.25M / 6.26M), 실패인데 같아 보이지 않는다.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FCGRSkylineShownBoundaryTest,
	"CGR.SideContent.Skyline.ShownNumbers.Boundary",
	EAutomationTestFlags::ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FCGRSkylineShownBoundaryTest::RunTest(const FString& Parameters)
{
	TestEqual(TEXT("통과 경계(팀 6,251,000 ≥ 요구 6,250,001): 팀 표기"), FSkylineLobbyView::MakePowerText(6251000.f).ToString(), FString(TEXT("6.25M")));
	TestEqual(TEXT("통과 경계: 요구는 내림이라 팀보다 커 보이지 않는다"), FSkylineLobbyView::MakeRequirementText(6250001.f, 6251000.f).ToString(), FString(TEXT("6.25M")));
	TestEqual(TEXT("실패 경계(팀 6,250,001 < 요구 6,251,000): 요구는 올림"), FSkylineLobbyView::MakeRequirementText(6251000.f, 6250001.f).ToString(), FString(TEXT("6.26M")));
	TestEqual(TEXT("실패 경계(팀 6,250,000 < 요구 6,250,001): 같아 보이지 않는다"), FSkylineLobbyView::MakeRequirementText(6250001.f, 6250000.f).ToString(), FString(TEXT("6.26M")));
	TestEqual(TEXT("부족 1 은 올림해도 정확"), FSkylineLobbyView::MakeShortfallText(1.f).ToString(), FString(TEXT("1")));
	TestEqual(TEXT("부족 1,001 은 올림 1.01K"), FSkylineLobbyView::MakeShortfallText(1001.f).ToString(), FString(TEXT("1.01K")));

	struct FPair { float Team; float Requirement; };
	TArray<FPair> Pairs = {
		{ 6251000.f, 6250001.f }, { 6250001.f, 6251000.f }, { 6250000.f, 6250000.f }, { 6250000.f, 6250001.f }, { 6250001.f, 6250000.f },
		{ 999.f, 1000.f }, { 1000.f, 999.f }, { 1000.f, 1000.f }, { 1000.f, 1001.f }, { 1001.f, 1000.f }, { 1100.f, 1101.f }, { 1101.f, 1100.f },
		{ 999999.f, 1000000.f }, { 1000000.f, 999999.f }, { 123456.f, 123400.f }, { 123400.f, 123456.f }, { 9999999.f, 10000000.f } };
	// 경계 근처 무작위 — 요구 ±0.1%(줄임 끝자리보다 좁게), float 정수 정확 범위(1,677만) 안
	FRandomStream Rng(1028);
	for (int32 Index = 0; Index < 4000; ++Index)
	{
		const int32 Requirement = Rng.RandRange(1, 16000000);
		const int32 Spread = Requirement / 1000 + 2;
		Pairs.Add({ static_cast<float>(FMath::Max(Requirement + Rng.RandRange(-Spread, Spread), 0)), static_cast<float>(Requirement) });
	}

	int32 Passes = 0;
	int32 Fails = 0;
	int32 Contradictions = 0;
	FString FirstContradiction;
	for (const FPair& Pair : Pairs)
	{
		(Pair.Team >= Pair.Requirement ? Passes : Fails) += 1;
		if (!ShownAgreesWithVerdict(Pair.Team, Pair.Requirement) && Contradictions++ == 0)
		{
			FirstContradiction = FString::Printf(TEXT("팀 %.0f · 요구 %.0f → %s / %s"), Pair.Team, Pair.Requirement,
				*FSkylineLobbyView::MakePowerText(Pair.Team).ToString(), *FSkylineLobbyView::MakeRequirementText(Pair.Requirement, Pair.Team).ToString());
		}
	}
	TestTrue(*FString::Printf(TEXT("전제: 통과·실패 표본이 모두 있다 (통과 %d · 실패 %d)"), Passes, Fails), Passes > 100 && Fails > 100);
	TestEqual(*FString::Printf(TEXT("보이는 글자의 대소 = 판정 (어긋난 수, 첫 사례: %s)"), *FirstContradiction), Contradictions, 0);
	return true;
}

#endif
