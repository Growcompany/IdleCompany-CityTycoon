#include "Misc/AutomationTest.h"
#include "Data/SideContentRules.h"
#include "Engine/GameInstance.h"
#include "Manager/TableManagerSubsystem.h"
#include "Misc/PackageName.h"
#include "Table/HQLevelData.h"
#include "Table/PanelIntroTable.h"
#include "Table/SkylineFloorTable.h"
#include "Table/SkylineTenantTable.h"
#include "Table/SkylineTowerTable.h"
#include "UObject/StrongObjectPtr.h"

#if WITH_DEV_AUTOMATION_TESTS

struct FSkylineTableTestAccessor
{
	static void Initialize(UTableManagerSubsystem& Tables) { Tables.InitializeSideContentTables(); }
	static void InitializeHQLevels(UTableManagerSubsystem& Tables) { Tables.InitializeHQLevelTable(); }
	static void InitializePanelIntro(UTableManagerSubsystem& Tables) { Tables.InitializePanelIntroTable(); }
	static int32 FloorBandCount(const UTableManagerSubsystem& Tables) { return Tables.SkylineFloorBands.Num(); }
	static int32 TenantCount(const UTableManagerSubsystem& Tables) { return Tables.SkylineTenants.Num(); }
	static TArray<FName> TenantKeys(const UTableManagerSubsystem& Tables) { return Tables.SkylineTenantOrder; }
	static const UDataTable* BuildingTable(const UTableManagerSubsystem& Tables) { return Tables.BuildingDataTable; }
};

namespace CGRSkylineTableTests
{
	FString JoinNames(const TArray<FName>& Names)
	{
		TArray<FString> Parts;
		for (const FName& Name : Names) Parts.Add(Name.ToString());
		return FString::Join(Parts, TEXT(", "));
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FCGRSkylineTablesTest,
	"CGR.SideContent.Skyline.Tables",
	EAutomationTestFlags::ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FCGRSkylineTablesTest::RunTest(const FString& Parameters)
{
	const TStrongObjectPtr<UTableManagerSubsystem> Tables(NewObject<UTableManagerSubsystem>(NewObject<UGameInstance>()));
	FSkylineTableTestAccessor::Initialize(*Tables);

	// ── 탑 ──
	const TArray<FName> Expected = { TEXT("Game"), TEXT("IT"), TEXT("Electronics"), TEXT("Automobile"), TEXT("AllStar") };
	const TArray<FName> TowerKeys = Tables->GetSkylineTowerKeys();
	TestEqual(TEXT("탑 키 = Game, IT, Electronics, Automobile, AllStar (SortOrder 순)"),
		CGRSkylineTableTests::JoinNames(TowerKeys), CGRSkylineTableTests::JoinNames(Expected));

	const UDataTable* BuildingTable = FSkylineTableTestAccessor::BuildingTable(*Tables);
	TestNotNull(TEXT("건물 DT 로드"), BuildingTable);
	TSet<FName> Buildings;
	for (const FName& Key : Expected)
	{
		const FString Label = Key.ToString();
		const FSkylineTowerRow* Tower = Tables->GetSkylineTower(Key);
		if (!TestNotNull(*(Label + TEXT(" 행")), Tower)) continue;

		TestFalse(*(Label + TEXT(" DisplayName 비어 있지 않음")), Tower->DisplayName.IsEmpty());
		TestFalse(*(Label + TEXT(" BuildingRow 비어 있지 않음")), Tower->BuildingRow.IsNone());
		TestTrue(*(Label + TEXT(" BuildingRow 가 건물 DT 에 있음")),
			BuildingTable && BuildingTable->GetRowMap().Contains(Tower->BuildingRow));
		TestFalse(*(Label + TEXT(" BuildingRow 가 다른 탑과 겹치지 않음")), Buildings.Contains(Tower->BuildingRow));
		Buildings.Add(Tower->BuildingRow);
		TestEqual(*(Label + TEXT(" LootKey")), Tower->LootKey, FName(TEXT("Skyline")));
		TestEqual(*(Label + TEXT(" BossLootKey")), Tower->BossLootKey, FName(TEXT("SkylineBoss")));
		TestEqual(*(Label + TEXT(" MilestoneLootKey")), Tower->MilestoneLootKey, FName(TEXT("SkylineMilestone")));

		const FSkylineCurve Curve = Tower->ToCurve(77);
		TestEqual(*(Label + TEXT(" ToCurve MaxFloor 는 인자 그대로")), Curve.MaxFloor, 77);
		TestEqual(*(Label + TEXT(" Mul")), Curve.Mul, 1.05f);
		TestEqual(*(Label + TEXT(" BossEvery")), Curve.BossEvery, 10);
		TestEqual(*(Label + TEXT(" BossMul")), Curve.BossMul, 1.6f);
		TestEqual(*(Label + TEXT(" ConditionMul")), Curve.ConditionMul, 1.5f);

		if (Key == TEXT("AllStar"))
		{
			TestTrue(TEXT("AllStar bAllStar"), Tower->bAllStar);
			TestTrue(TEXT("AllStar Industry == None"), Tower->Industry == ECompanyType::None);
			const FSkylineTowerRow* GameRow = Tables->GetSkylineTower(TEXT("Game"));
			// 빌딩 합산(§13.16)이라 에이스 시절 2배보다 커야 한다 — 실제 하한은 Balance 시험의 「Base 하한」 줄
			TestTrue(TEXT("AllStar Base > 게임 탑의 2배(빌딩 연합 보정)"), GameRow && Curve.Base > GameRow->RequiredBase * 2.0f);
			TestTrue(TEXT("AllStar FaceColor 지정됨"), Tower->FaceColor.A > 0.0f);
			// 사용자 결정 2026-10-28(§13.17): 콜라보 타워는 본사 Lv.30 부터
			TestEqual(TEXT("AllStar RequiredHQLevel = 30"), Tower->RequiredHQLevel, 30);
			// 첫 입장 말풍선은 타워 고르기·층 보상 두 줄이다(GDD_TUTORIAL 「스카이라인 둘러보기」 2026-10-29) — 해금 레벨은 탭 둘째 줄·판정 띠가 DT 값으로 보여 주므로 글자로 따로 적지 않는다
			FSkylineTableTestAccessor::InitializePanelIntro(*Tables);
			const TArray<FPanelIntroTable>* IntroSteps = Tables->GetPanelIntroSteps(TEXT("SkylineLobby"));
			const FPanelIntroTable* TowerStep = IntroSteps ? IntroSteps->FindByPredicate([](const FPanelIntroTable& Step) { return Step.StepIndex == 0; }) : nullptr;
			if (TestNotNull(TEXT("DT_PanelIntro SkylineLobby_0"), TowerStep))
			{
				const FString Body = TowerStep->Body.ToString();
				TestTrue(TEXT("SkylineLobby_0 첫 줄 = 왼쪽 타워 고르기"), Body.Contains(TEXT("왼쪽 <key>타워</>를 골라요.")));
				TestTrue(TEXT("SkylineLobby_0 둘째 줄 = 층마다 뽑기권"), Body.Contains(TEXT("층마다 <key>뽑기권</>을 받아요.")));
				TestFalse(TEXT("SkylineLobby_0 은 해금 레벨을 글자로 적지 않는다"), Body.Contains(TEXT("Lv.")));
			}
			TestTrue(TEXT("AllStar GlyphIcon = T_MenuIcon_Crown"),
				Tower->GlyphIcon.ToSoftObjectPath().GetAssetName() == TEXT("T_MenuIcon_Crown")
				&& FPackageName::DoesPackageExist(Tower->GlyphIcon.ToSoftObjectPath().GetLongPackageName()));
		}
		else
		{
			TestFalse(*(Label + TEXT(" bAllStar 아님")), Tower->bAllStar);
			TestEqual(*(Label + TEXT(" Industry = 키와 같은 산업")),
				StaticEnum<ECompanyType>()->GetNameStringByValue(static_cast<int64>(Tower->Industry)), Label);
			// 실제 값은 CGR.SideContent.Skyline.Balance 가 목표 체감으로 고정한다
			TestTrue(*(Label + TEXT(" Base > 0")), Curve.Base > 0.0f);
			// 같은 분야 수 탑끼리는 같은 Base (6분야 게임 = IT, 3분야 전자 = 자동차)
			const FName PeerKey = Key == TEXT("IT") ? FName(TEXT("Game")) : Key == TEXT("Automobile") ? FName(TEXT("Electronics")) : NAME_None;
			if (const FSkylineTowerRow* Peer = PeerKey.IsNone() ? nullptr : Tables->GetSkylineTower(PeerKey))
			{
				TestEqual(*(Label + TEXT(" Base = ") + PeerKey.ToString() + TEXT(" Base")), Tower->RequiredBase, Peer->RequiredBase);
			}
			TestTrue(*(Label + TEXT(" GlyphIcon 비움(DT_CompanyInfo 사용)")), Tower->GlyphIcon.IsNull());
			TestEqual(*(Label + TEXT(" RequiredHQLevel = 0(스카이라인 전체 잠금만)")), Tower->RequiredHQLevel, 0);
			TestTrue(*(Label + TEXT(" FaceColor 비움(DT_CompanyInfo 사용)")), Tower->FaceColor.A <= 0.0f);
		}
	}

	// ── 입주사 ──
	TestTrue(TEXT("입주사 12행 이상"), FSkylineTableTestAccessor::TenantCount(*Tables) >= 12);
	for (const FName& Key : FSkylineTableTestAccessor::TenantKeys(*Tables))
	{
		const FString Label = Key.ToString();
		const FSkylineTenantRow* Tenant = Tables->GetSkylineTenant(Key);
		if (!TestNotNull(*(Label + TEXT(" 행")), Tenant)) continue;
		TestFalse(*(Label + TEXT(" DisplayName")), Tenant->DisplayName.IsEmpty());
		TestFalse(*(Label + TEXT(" Subtitle")), Tenant->Subtitle.IsEmpty());
		TestTrue(*(Label + TEXT(" LogoLetter = 라틴 대문자 1글자")),
			Tenant->LogoLetter.Len() == 1 && Tenant->LogoLetter[0] >= TEXT('A') && Tenant->LogoLetter[0] <= TEXT('Z'));
		TestTrue(*(Label + TEXT(" LogoColor 불투명")), Tenant->LogoColor.A > 0.0f);
	}

	const TArray<FName> GameTenants = Tables->GetSkylineTenantKeys(ECompanyType::Game);
	bool bHasCommon = false;
	bool bHasGame = false;
	bool bHasForeign = false;
	for (const FName& Key : GameTenants)
	{
		const FSkylineTenantRow* Tenant = Tables->GetSkylineTenant(Key);
		if (!Tenant) continue;
		bHasCommon |= Tenant->Industry == ECompanyType::None;
		bHasGame |= Tenant->Industry == ECompanyType::Game;
		bHasForeign |= Tenant->Industry != ECompanyType::None && Tenant->Industry != ECompanyType::Game;
	}
	TestTrue(TEXT("게임 탑 입주사에 공용 행 포함"), bHasCommon);
	TestTrue(TEXT("게임 탑 입주사에 게임 행 포함"), bHasGame);
	TestFalse(TEXT("게임 탑 입주사에 다른 산업 행 없음"), bHasForeign);

	const TArray<FName> AllStarTenants = Tables->GetSkylineTenantKeys(ECompanyType::None);
	TestEqual(TEXT("콜라보 타워(None) 입주사 = 전체 행, DT 순서"),
		CGRSkylineTableTests::JoinNames(AllStarTenants),
		CGRSkylineTableTests::JoinNames(FSkylineTableTestAccessor::TenantKeys(*Tables)));

	// 출시 4산업마다 6행 이상, 공용 행은 출시 범위 밖 산업(금융·반도체)을 쓰지 않는다
	TMap<ECompanyType, int32> PerIndustry;
	for (const FName& Key : AllStarTenants)
	{
		const FSkylineTenantRow* Tenant = Tables->GetSkylineTenant(Key);
		if (!Tenant) continue;
		PerIndustry.FindOrAdd(Tenant->Industry)++;
		if (Tenant->Industry == ECompanyType::None)
		{
			const FString Subtitle = Tenant->Subtitle.ToString();
			TestFalse(*(Key.ToString() + TEXT(" 공용 입주사가 금융·반도체 아님")), Subtitle.Contains(TEXT("금융")) || Subtitle.Contains(TEXT("반도체")));
		}
	}
	for (const ECompanyType Industry : { ECompanyType::Game, ECompanyType::IT, ECompanyType::Electronics, ECompanyType::Automobile })
	{
		TestTrue(*FString::Printf(TEXT("%s 입주사 6행 이상"), *StaticEnum<ECompanyType>()->GetNameStringByValue(static_cast<int64>(Industry))),
			PerIndustry.FindRef(Industry) >= 6);
	}
	TestFalse(TEXT("금융 입주사 행 없음(출시 범위 밖)"), PerIndustry.Contains(ECompanyType::Finance));
	TestFalse(TEXT("반도체 입주사 행 없음(출시 범위 밖)"), PerIndustry.Contains(ECompanyType::Semiconductor));
	TestEqual(TEXT("출시 4산업 + 공용 외 산업 행 없음"),
		PerIndustry.Num(), PerIndustry.Contains(ECompanyType::None) ? 5 : 4);

	// ── 층 밴드 ──
	TestEqual(TEXT("최고 층 100"), Tables->GetSkylineMaxFloor(), 100);
	TestEqual(TEXT("밴드 10행"), FSkylineTableTestAccessor::FloorBandCount(*Tables), 10);

	return true;
}

// ── 밸런스: DT 곡선이 스펙 §2.3 목표 체감을 지키는지 (측정표·근거 = plans/2026-10-25-skyline-ace-towers-BALANCE.md) ──
namespace CGRSkylineBalance
{
	constexpr int32 Accounts = 300;
	// 후반 계정은 직원이 330~490명이라 표본을 줄인다 — 팀 파워 분포가 좁아(최강 빌딩 합) 100계정이면 충분하다
	constexpr int32 LateAccounts = 100;
	constexpr int32 ClimbsPerAccount = 10;
	// 사용자 결정 2026-10-28(§13.17): 해금 레벨(탑 DT RequiredHQLevel, 지금 30)에 열자마자 대략 10~25층
	constexpr int32 CollabOpenMin = 10;
	constexpr int32 CollabOpenMax = 25;

	int32 PrimaryPoints(ELootBoxRarity Rarity)
	{
		return FMath::RoundToInt(GetDisciplineTotalForRarity(Rarity) * 0.65f);
	}

	// 가중표는 픽스처 상수 — 고급 채용권 = DT_GachaRarityOdds Recruit_Advanced, 중반 = DevPresetSeeder 의 등급 분포
	ELootBoxRarity Roll(FRandomStream& Rng, const float (&Weights)[5])
	{
		static const ELootBoxRarity Order[5] = { ELootBoxRarity::Common, ELootBoxRarity::Unusual, ELootBoxRarity::Rare, ELootBoxRarity::Epic, ELootBoxRarity::Legendary };
		float Total = 0.f;
		for (float W : Weights) Total += W;
		float Pick = Rng.FRandRange(0.f, Total);
		for (int32 i = 0; i < 5; ++i)
		{
			Pick -= Weights[i];
			if (Pick <= 0.f) return Order[i];
		}
		return Order[4];
	}
	const float AdvancedOdds[5] = { 20.f, 45.f, 28.f, 6.5f, 0.5f };
	const float MidOdds[5] = { 45.f, 25.f, 18.f, 9.f, 3.f };

	FEmployeeInstance MakeEmployee(int32& NextID, int32 SlotCount, int32 PrimarySlot, int32 Points, int32 Level, int32 Stars)
	{
		FEmployeeInstance E;
		E.EmployeeID = NextID++;
		E.Level = Level;
		E.EnhancementLevel = Stars;
		E.DisciplinePoints.Init(0, SlotCount);
		E.DisciplinePoints[PrimarySlot] = Points;
		return E;
	}

	/**
	 * 본사 Lv.2 직후 한 산업의 로스터 — 튜토리얼 체인(GDD_TUTORIAL §M5·M14·M15·M16·M18) 모양.
	 * 6분야: 개발 + 기획|그래픽(일반권 강제 시드) → 기획 → 개발 → 추가 0~3명, 3분야: 3~5명.
	 * 일반권 HR0 = 전원 일반 등급, 그중 최대 2명은 M7 고급 채용권. 레벨 1~2, 한 명은 +1~3 레벨, 한 명 ★1.
	 */
	TArray<FEmployeeInstance> EarlyRoster(FRandomStream& Rng, int32 SlotCount, int32& NextID)
	{
		TArray<int32> Slots;
		if (SlotCount == 6)
		{
			Slots = { 1, Rng.RandRange(0, 1) * 2, 0, 1 };
			const int32 Extra = Rng.RandRange(0, 3);
			for (int32 i = 0; i < Extra; ++i) Slots.Add(Rng.FRand() < 0.5f ? Rng.RandRange(0, 2) : Rng.RandRange(0, 5));
		}
		else
		{
			const int32 Count = Rng.RandRange(3, 5);
			for (int32 i = 0; i < Count; ++i) Slots.Add(Rng.RandRange(0, SlotCount - 1));
		}

		const int32 Num = Slots.Num();
		TArray<ELootBoxRarity> Rarity;
		Rarity.Init(ELootBoxRarity::Common, Num);
		const int32 FirstAdvanced = SlotCount == 6 ? 2 : 1;
		for (int32 Picked = 0; Picked < 2 && FirstAdvanced + Picked < Num; ++Picked)
		{
			const int32 Target = Rng.RandRange(FirstAdvanced, Num - 1);
			const ELootBoxRarity Rolled = Roll(Rng, AdvancedOdds);
			Rarity[Target] = Rolled;
		}

		const int32 StarIndex = Rng.RandRange(0, Num - 1);
		TArray<FEmployeeInstance> Out;
		for (int32 i = 0; i < Num; ++i)
		{
			int32 Level = 1 + (Rng.FRand() < 0.5f ? 1 : 0);
			if (i == 0) Level += Rng.RandRange(1, 3);
			Out.Add(MakeEmployee(NextID, SlotCount, Slots[i], PrimaryPoints(Rarity[i]) + 3 * (Level - 1), Level, i == StarIndex ? 1 : 0));
		}
		return Out;
	}

	/** 로스터 전원을 한 빌딩 소속으로 — 콜라보 타워가 빌딩 단위로 묶는다. */
	TArray<FEmployeeInstance> InBuilding(TArray<FEmployeeInstance> Roster, int32 BuildingIndex)
	{
		for (FEmployeeInstance& E : Roster) E.AssignedBuildingIndex = BuildingIndex;
		return Roster;
	}

	/** 로스터 단계 — DevPresetSeeder 와 같은 규칙(레벨·★ 균등, 주 분야 균등, 등급 MidOdds). */
	struct FRosterStage
	{
		FString Name;
		int32 LvMin;
		int32 LvMax;
		int32 StarMin;
		int32 StarMax;
		int32 PerBuilding;
	};

	/** 중반 이후 로스터 — 소속 = FirstBuilding 부터 PerBuilding 명씩. */
	TArray<FEmployeeInstance> MidRoster(FRandomStream& Rng, int32 SlotCount, int32 Buildings, int32 FirstBuilding, const FRosterStage& Stage, int32& NextID)
	{
		TArray<FEmployeeInstance> Out;
		for (int32 i = 0; i < Buildings * Stage.PerBuilding; ++i)
		{
			// 인자 평가 순서는 정해져 있지 않다 — 추첨 순서를 고정하려고 지역 변수로 먼저 뽑는다
			const int32 Level = Rng.RandRange(Stage.LvMin, Stage.LvMax);
			const int32 PrimarySlot = Rng.RandRange(0, SlotCount - 1);
			const ELootBoxRarity Rarity = Roll(Rng, MidOdds);
			const int32 Stars = Rng.RandRange(Stage.StarMin, Stage.StarMax);
			Out.Add(MakeEmployee(NextID, SlotCount, PrimarySlot, PrimaryPoints(Rarity) + 3 * (Level - 1), Level, Stars));
			Out.Last().AssignedBuildingIndex = FirstBuilding + i / Stage.PerBuilding;
		}
		return Out;
	}

	/** 후반 단계 = 로스터 + 업종별 빌딩 수(게임·IT·전자·자동차). */
	struct FLateStage
	{
		int32 HQLevel = 0;
		FRosterStage Roster;
		int32 Buildings[4] = { 0, 0, 0, 0 };
	};

	/**
	 * 본사 레벨 → 후반 로스터. DT_DevProgressPreset Mid(본사 12 · 레벨 8~20 · ★2~6)와 Late(본사 25 · 레벨 20~35 · ★6~12)를
	 * 본사 레벨로 선형 연장(레벨 반올림 · ★ 내림 · ★ 상한 15). 빌딩 수·건물당 인원 = DT_HQLevel 그 레벨의 요구치, 업종 고르게(나머지는 앞 업종부터).
	 */
	bool MakeLateStage(const UTableManagerSubsystem& Tables, int32 HQLevel, FLateStage& Out)
	{
		bool bFound = false;
		const FHQLevelData Row = Tables.GetHQLevelData(HQLevel, bFound);
		if (!bFound || Row.RequiredBuildingCount <= 0) return false;

		const double T = (HQLevel - 12) / 13.0;
		Out.HQLevel = HQLevel;
		Out.Roster.Name = FString::Printf(TEXT("본사 Lv.%d"), HQLevel);
		Out.Roster.LvMin = FMath::RoundToInt(FMath::Lerp(8.0, 20.0, T));
		Out.Roster.LvMax = FMath::RoundToInt(FMath::Lerp(20.0, 35.0, T));
		Out.Roster.StarMin = FMath::FloorToInt(FMath::Lerp(2.0, 6.0, T));
		Out.Roster.StarMax = FMath::Min(15, FMath::FloorToInt(FMath::Lerp(6.0, 12.0, T)));
		Out.Roster.PerBuilding = FMath::Max(1, FMath::RoundToInt(static_cast<double>(Row.RequiredEmployeeCount) / Row.RequiredBuildingCount));
		for (int32 Index = 0; Index < 4; ++Index)
		{
			Out.Buildings[Index] = Row.RequiredBuildingCount / 4 + (Index < Row.RequiredBuildingCount % 4 ? 1 : 0);
		}
		return true;
	}

	int32 ClimbFloors(const TArray<FSkylineAce>& Aces, const FSkylineCurve& Curve, FRandomStream& Rng, const TArray<FName>& Tenants)
	{
		const TArray<FSkylineFloorBeat> Beats = FSideContentRules::SimulateSkylineClimb(Aces, Curve, 0, Rng, Tenants);
		if (Beats.Num() == 0) return 0;
		return Beats.Last().bPassed ? Beats.Last().Floor : Beats.Last().Floor - 1;
	}

	float TeamPower(const TArray<FSkylineAce>& Aces)
	{
		float Sum = 0.f;
		for (const FSkylineAce& Ace : Aces) Sum += Ace.Power;
		return Sum;
	}

	struct FDist
	{
		TArray<int32> Floors;
		TArray<float> Powers;

		template <typename T>
		static T Pct(TArray<T> Values, float P)
		{
			if (Values.Num() == 0) return T(0);
			Values.Sort();
			return Values[FMath::Clamp(FMath::FloorToInt(P * (Values.Num() - 1)), 0, Values.Num() - 1)];
		}
		int32 Floor(float P) const { return Pct(Floors, P); }
		int32 MaxFloor() const { int32 Top = 0; for (int32 F : Floors) Top = FMath::Max(Top, F); return Top; }
		float Share(int32 Lo, int32 Hi) const
		{
			int32 Hits = 0;
			for (int32 F : Floors) Hits += (F >= Lo && F <= Hi) ? 1 : 0;
			return Floors.Num() > 0 ? static_cast<float>(Hits) / Floors.Num() : 0.f;
		}
		FString Row(const FString& Stage, const FString& Tower, float Base) const
		{
			return FString::Printf(TEXT("| %s | %s | %.2f | %.1f / %.1f / %.1f | %d / %d / %d | %.0f%% | %.0f%% | %.0f%% |"),
				*Stage, *Tower, Base, Pct(Powers, 0.1f), Pct(Powers, 0.5f), Pct(Powers, 0.9f),
				Floor(0.1f), Floor(0.5f), Floor(0.9f), Share(5, 9) * 100.f, Share(19, MAX_int32) * 100.f, Share(0, 0) * 100.f);
		}
	};
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FCGRSkylineBalanceTest,
	"CGR.SideContent.Skyline.Balance",
	EAutomationTestFlags::ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FCGRSkylineBalanceTest::RunTest(const FString& Parameters)
{
	using namespace CGRSkylineBalance;

	const TStrongObjectPtr<UTableManagerSubsystem> Tables(NewObject<UTableManagerSubsystem>(NewObject<UGameInstance>()));
	FSkylineTableTestAccessor::Initialize(*Tables);

	const TArray<FName> TowerKeys = { TEXT("Game"), TEXT("IT"), TEXT("Electronics"), TEXT("Automobile"), TEXT("AllStar") };
	TMap<FName, FSkylineCurve> Curves;
	TMap<FName, TArray<FName>> Tenants;
	for (const FName& Key : TowerKeys)
	{
		const FSkylineTowerRow* Row = Tables->GetSkylineTower(Key);
		if (!TestNotNull(*(Key.ToString() + TEXT(" 탑 행")), Row)) return false;
		Curves.Add(Key, Row->ToCurve(Tables->GetSkylineMaxFloor()));
		Tenants.Add(Key, Tables->GetSkylineTenantKeys(Row->Industry));
	}

	// 구간마다 스트림을 따로 둔다 — 등반 추첨(입주사 수 등)이 바뀌어도 로스터 표본은 그대로다
	FRandomStream EarlyRosterRng(20261026);
	FRandomStream MidRosterRng(20261027);
	FRandomStream ClimbRng(20261028);
	int32 NextID = 1;
	const TArray<ECompanyType> Launch = { ECompanyType::Game, ECompanyType::IT, ECompanyType::Electronics, ECompanyType::Automobile };
	// 콜라보 타워 팀 표본 — Base 범위 탐색이 같은 팀으로 다시 오른다(해금 레벨 · 10레벨 뒤, §13.17)
	TMap<FString, TArray<TArray<FSkylineAce>>> LateCollab;
	auto Climb = [&](FDist& Dist, const FName& Tower, const TArray<FSkylineAce>& Aces)
	{
		Dist.Powers.Add(TeamPower(Aces));
		for (int32 c = 0; c < ClimbsPerAccount; ++c) Dist.Floors.Add(ClimbFloors(Aces, Curves[Tower], ClimbRng, Tenants[Tower]));
	};

	TArray<FString> Table;
	Table.Add(TEXT("| 단계 | 탑 | Base | 팀 파워 p10/p50/p90 | 도달 층 p10/p50/p90 | 5~9층 | 19층 이상 | 0층 |"));

	// ── 본사 Lv.2 직후 ──
	TMap<FName, FDist> Early;
	int32 BestAcePasses = 0;
	for (int32 a = 0; a < Accounts; ++a)
	{
		const TArray<FEmployeeInstance> GameRoster = InBuilding(EarlyRoster(EarlyRosterRng, 6, NextID), 1);
		const TArray<FSkylineAce> GameAces = FSideContentRules::SelectIndustryAces(GameRoster, ECompanyType::Game, 6);
		Climb(Early.FindOrAdd(TEXT("Game")), TEXT("Game"), GameAces);

		// IT 는 게임과 같은 6분야 구조 — 같은 단계(같은 모양의 로스터)에서 같은 목표인지 본다
		Climb(Early.FindOrAdd(TEXT("IT")), TEXT("IT"), FSideContentRules::SelectIndustryAces(EarlyRoster(EarlyRosterRng, 6, NextID), ECompanyType::IT, 6));
		Climb(Early.FindOrAdd(TEXT("Electronics")), TEXT("Electronics"), FSideContentRules::SelectIndustryAces(EarlyRoster(EarlyRosterRng, 3, NextID), ECompanyType::Electronics, 3));
		Climb(Early.FindOrAdd(TEXT("Automobile")), TEXT("Automobile"), FSideContentRules::SelectIndustryAces(EarlyRoster(EarlyRosterRng, 3, NextID), ECompanyType::Automobile, 3));

		// 같은 계정의 콜라보 타워 = 게임 빌딩 1곳(위 로스터 전원) + 막 연 IT 빌딩의 첫 직원(일반 Lv1) 한 명
		TArray<FEmployeeInstance> Account = GameRoster;
		Account.Append(InBuilding({ MakeEmployee(NextID, 6, 1, PrimaryPoints(ELootBoxRarity::Common), 1, 0) }, 2));
		TMap<int32, ECompanyType> BuildingIndustry;
		BuildingIndustry.Add(1, ECompanyType::Game);
		BuildingIndustry.Add(2, ECompanyType::IT);
		// 콜라보 타워는 본사 Lv.30 전에는 잠겨 있다 — 등반 추첨 순서를 그대로 두려고 같은 표본을 오르되 단언하지 않는다(참고 행)
		Climb(Early.FindOrAdd(TEXT("AllStar")), TEXT("AllStar"), FSideContentRules::SelectCollabBuildings(Account, BuildingIndustry, Launch));

		// 에이스 1명으로 1층: 이 계정의 가장 센 에이스 혼자. 혼자면 조건이 늘 그 사람이라 추첨 없이 결정된다
		const FSkylineAce* Best = nullptr;
		for (const FSkylineAce& Ace : GameAces) if (!Ace.IsEmpty() && (!Best || Ace.Power > Best->Power)) Best = &Ace;
		const FSkylineCurve& GameCurve = Curves[TEXT("Game")];
		if (Best && Best->Power + FSideContentRules::SkylineConditionBonus(Best->Power, GameCurve.ConditionMul) >= FSideContentRules::SkylineRequirement(GameCurve, 1)) ++BestAcePasses;
	}
	auto StageTowerLabel = [](const FName& Key, bool bCollabLocked) { return bCollabLocked && Key == TEXT("AllStar") ? FString(TEXT("AllStar(잠김·참고)")) : Key.ToString(); };
	for (const FName& Key : TowerKeys) Table.Add(Early[Key].Row(TEXT("본사 Lv.2"), StageTowerLabel(Key, true), Curves[Key].Base));

	// ── 중반: 본사 Lv.5 무렵(레벨 4~10 · ★0~3) · Lv.10 프리셋(DT_DevProgressPreset 기본 = 레벨 8~20 · ★0~6) ──
	const FRosterStage MidStages[] = { { TEXT("본사 Lv.5"), 4, 10, 0, 3, 6 }, { TEXT("본사 Lv.10"), 8, 20, 0, 6, 6 } };
	TMap<FString, TMap<FName, FDist>> Mid;
	for (const FRosterStage& Stage : MidStages)
	{
		TMap<FName, FDist>& Dists = Mid.Add(Stage.Name);
		for (int32 a = 0; a < Accounts; ++a)
		{
			// 빌딩 구성(DevPresetSeeder 와 같은 6명/빌딩): 게임 2곳(1·2) · IT 1곳(3) · 전자 1곳(4) · 자동차 1곳(5)
			const TArray<FEmployeeInstance> Game = MidRoster(MidRosterRng, 6, 2, 1, Stage, NextID);
			const TArray<FEmployeeInstance> IT = MidRoster(MidRosterRng, 6, 1, 3, Stage, NextID);
			const TArray<FEmployeeInstance> Electronics = MidRoster(MidRosterRng, 3, 1, 4, Stage, NextID);
			const TArray<FEmployeeInstance> Automobile = MidRoster(MidRosterRng, 3, 1, 5, Stage, NextID);
			Climb(Dists.FindOrAdd(TEXT("Game")), TEXT("Game"), FSideContentRules::SelectIndustryAces(Game, ECompanyType::Game, 6));
			Climb(Dists.FindOrAdd(TEXT("IT")), TEXT("IT"), FSideContentRules::SelectIndustryAces(IT, ECompanyType::IT, 6));
			Climb(Dists.FindOrAdd(TEXT("Electronics")), TEXT("Electronics"), FSideContentRules::SelectIndustryAces(Electronics, ECompanyType::Electronics, 3));
			Climb(Dists.FindOrAdd(TEXT("Automobile")), TEXT("Automobile"), FSideContentRules::SelectIndustryAces(Automobile, ECompanyType::Automobile, 3));

			TArray<FEmployeeInstance> Account = Game;
			Account.Append(IT);
			Account.Append(Electronics);
			Account.Append(Automobile);
			TMap<int32, ECompanyType> BuildingIndustry;
			BuildingIndustry.Add(1, ECompanyType::Game);
			BuildingIndustry.Add(2, ECompanyType::Game);
			BuildingIndustry.Add(3, ECompanyType::IT);
			BuildingIndustry.Add(4, ECompanyType::Electronics);
			BuildingIndustry.Add(5, ECompanyType::Automobile);
			Climb(Dists.FindOrAdd(TEXT("AllStar")), TEXT("AllStar"), FSideContentRules::SelectCollabBuildings(Account, BuildingIndustry, Launch));
		}
		for (const FName& Key : TowerKeys) Table.Add(Dists[Key].Row(Stage.Name, StageTowerLabel(Key, true), Curves[Key].Base));
	}

	// ── 후반: 콜라보 타워가 열리는 본사 레벨(탑 DT RequiredHQLevel) · 그 10레벨 뒤 ──
	// 로스터·빌딩 구성은 MakeLateStage(본사 레벨 → 프리셋 선형 연장 + DT_HQLevel 요구치). Lv.30 = 37채 335명 → 9명, Lv.40 = 49채 480명 → 10명.
	FSkylineTableTestAccessor::InitializeHQLevels(*Tables);
	const int32 CollabUnlockLevel = Tables->GetSkylineTower(TEXT("AllStar"))->RequiredHQLevel;
	FLateStage LateStages[2];
	if (!TestTrue(*FString::Printf(TEXT("DT_HQLevel 에 콜라보 타워 해금 Lv.%d · Lv.%d 행"), CollabUnlockLevel, CollabUnlockLevel + 10),
		CollabUnlockLevel > 0 && MakeLateStage(*Tables, CollabUnlockLevel, LateStages[0]) && MakeLateStage(*Tables, CollabUnlockLevel + 10, LateStages[1])))
	{
		return false;
	}
	FRandomStream LateRosterRng(20261030);
	TMap<FString, TMap<FName, FDist>> Late;
	for (const FLateStage& Stage : LateStages)
	{
		TMap<FName, FDist>& Dists = Late.Add(Stage.Roster.Name);
		for (int32 a = 0; a < LateAccounts; ++a)
		{
			TArray<FEmployeeInstance> Account;
			TMap<int32, ECompanyType> BuildingIndustry;
			int32 NextBuilding = 1;
			for (int32 IndustryIndex = 0; IndustryIndex < Launch.Num(); ++IndustryIndex)
			{
				const ECompanyType Industry = Launch[IndustryIndex];
				const int32 Slots = GetDisciplineCountForCompany(Industry);
				const TArray<FEmployeeInstance> Roster = MidRoster(LateRosterRng, Slots, Stage.Buildings[IndustryIndex], NextBuilding, Stage.Roster, NextID);
				for (int32 b = 0; b < Stage.Buildings[IndustryIndex]; ++b) BuildingIndustry.Add(NextBuilding + b, Industry);
				NextBuilding += Stage.Buildings[IndustryIndex];
				const FName Key = TowerKeys[IndustryIndex];
				Climb(Dists.FindOrAdd(Key), Key, FSideContentRules::SelectIndustryAces(Roster, Industry, Slots));
				Account.Append(Roster);
			}
			const TArray<FSkylineAce> Collab = FSideContentRules::SelectCollabBuildings(Account, BuildingIndustry, Launch);
			LateCollab.FindOrAdd(Stage.Roster.Name).Add(Collab);
			Climb(Dists.FindOrAdd(TEXT("AllStar")), TEXT("AllStar"), Collab);
		}
		for (const FName& Key : TowerKeys) Table.Add(Dists[Key].Row(Stage.Roster.Name, Key.ToString(), Curves[Key].Base));
	}

	// 단일 일반 Lv1 에이스·최소 편성(일반 Lv1 두 명)의 도달 층 — 결정적이라 시드와 무관
	const TArray<FSkylineAce> OneCommon = FSideContentRules::SelectIndustryAces(
		{ MakeEmployee(NextID, 6, 1, PrimaryPoints(ELootBoxRarity::Common), 1, 0) }, ECompanyType::Game, 6);
	const TArray<FSkylineAce> TwoCommon = FSideContentRules::SelectIndustryAces(
		{ MakeEmployee(NextID, 6, 1, PrimaryPoints(ELootBoxRarity::Common), 1, 0), MakeEmployee(NextID, 6, 0, PrimaryPoints(ELootBoxRarity::Common), 1, 0) },
		ECompanyType::Game, 6);
	for (const FName& Key : TowerKeys)
	{
		if (Key == TEXT("AllStar")) continue;
		Table.Add(FString::Printf(TEXT("| 최소 편성 | %s | %.2f | 일반 Lv1 1명 %.2f → %d층 · 2명 %.2f → %d층 |"),
			*Key.ToString(), Curves[Key].Base, TeamPower(OneCommon), ClimbFloors(OneCommon, Curves[Key], ClimbRng, Tenants[Key]),
			TeamPower(TwoCommon), ClimbFloors(TwoCommon, Curves[Key], ClimbRng, Tenants[Key])));
	}
	const float BestAceShare = static_cast<float>(BestAcePasses) / Accounts;
	Table.Add(FString::Printf(TEXT("| 본사 Lv.2 | Game | 계정 최강 에이스 1명으로 1층 통과 %.0f%% |"), BestAceShare * 100.f));

	// 콜라보 타워 Base 범위 — 아래 본사 Lv.30·40 목표를 모두 지키는 Base 의 아래·위 끝(10 단위). DT 값을 고를 때 이 줄을 본다.
	// 같은 팀 표본을 정해진 추첨 스트림으로 다시 오른다. 도달 층은 Base 에 대해 단조 감소라 이분 탐색이 된다.
	const FString OpenStage = LateStages[0].Roster.Name;
	const FString LaterStage = LateStages[1].Roster.Name;
	// 같은 계정 게임 탑은 100층에 막혀 「콜라보 < 게임」이 약하다 — 상한 없는 원시 추정(팀 파워 중앙값이 일반 층 요구치를 넘는 마지막 층, 조건·랜드마크 무시)과 비교한다
	const int32 GameRawOpen = [&]()
	{
		const FSkylineCurve& Game = Curves[TEXT("Game")];
		const double Power = FDist::Pct(Late[OpenStage][TEXT("Game")].Powers, 0.5f);
		return Power >= Game.Base ? 1 + FMath::FloorToInt(FMath::Loge(Power / Game.Base) / FMath::Loge(static_cast<double>(Game.Mul))) : 0;
	}();
	{
		FSkylineCurve Probe = Curves[TEXT("AllStar")];
		auto FloorsAt = [&](float Candidate, const FString& Stage, float P)
		{
			Probe.Base = Candidate;
			FRandomStream Rng(20261029);
			FDist D;
			for (const TArray<FSkylineAce>& Team : LateCollab[Stage])
			{
				for (int32 c = 0; c < ClimbsPerAccount; ++c) D.Floors.Add(ClimbFloors(Team, Probe, Rng, Tenants[TEXT("AllStar")]));
			}
			return P >= 1.f ? D.MaxFloor() : D.Floor(P);
		};
		auto LowEnough = [&](float Candidate)   // Base 가 클수록 참
		{
			return FloorsAt(Candidate, OpenStage, 0.9f) <= CollabOpenMax && FloorsAt(Candidate, OpenStage, 0.5f) * 2 <= GameRawOpen
				&& FloorsAt(Candidate, LaterStage, 1.f) < 100;
		};
		auto HighEnough = [&](float Candidate)   // Base 가 작을수록 참
		{
			return FloorsAt(Candidate, OpenStage, 0.5f) >= CollabOpenMin && FloorsAt(Candidate, OpenStage, 0.1f) >= 1;
		};
		int32 Lo = 1, Hi = 2000000;
		while (Lo < Hi) { const int32 M = (Lo + Hi) / 2; if (LowEnough(M * 10.f)) Hi = M; else Lo = M + 1; }
		const float BaseLow = Lo * 10.f;
		Lo = 1; Hi = 2000000;
		while (Lo < Hi) { const int32 M = (Lo + Hi + 1) / 2; if (HighEnough(M * 10.f)) Lo = M; else Hi = M - 1; }
		const float BaseHigh = Lo * 10.f;
		Table.Add(FString::Printf(TEXT("| 콜라보 타워 Base 범위(%s 중앙값 >= %d · p90 <= %d층 · 게임 탑 상한 없는 추정 %d층의 절반 이하 · %s 최대 < 100) | %.0f ~ %.0f | DT %.2f |"),
			*OpenStage, CollabOpenMin, CollabOpenMax, GameRawOpen, *LaterStage, BaseLow, BaseHigh, Curves[TEXT("AllStar")].Base));
	}

	for (const FString& Line : Table)
	{
		AddInfo(Line);
		UE_LOG(LogTemp, Display, TEXT("[SkylineBalance] %s"), *Line);
	}

	// ── 목표(스펙 §2.3) ──
	for (const FName& Key : { FName(TEXT("Game")), FName(TEXT("IT")), FName(TEXT("Electronics")), FName(TEXT("Automobile")) })
	{
		const FDist& D = Early[Key];
		const FString Label = Key.ToString();
		TestTrue(*(Label + TEXT(" 본사 Lv.2 단계 첫 등반 5~9층 85% 이상")), D.Share(5, 9) >= 0.85f);
		TestTrue(*(Label + TEXT(" 본사 Lv.2 단계 p10 >= 5층")), D.Floor(0.1f) >= 5);
		TestTrue(*(Label + TEXT(" 본사 Lv.2 단계 p90 <= 9층")), D.Floor(0.9f) <= 9);
		TestTrue(*(Label + TEXT(" 최소 편성(일반 Lv1 2명)으로 1층 통과")), ClimbFloors(TwoCommon, Curves[Key], ClimbRng, Tenants[Key]) >= 1);
	}
	TestTrue(TEXT("본사 Lv.2 계정의 가장 센 에이스 1명으로 게임 탑 1층 통과 80% 이상"), BestAceShare >= 0.8f);

	// 콜라보 타워 = 탑 DT 해금 레벨부터(§13.17) — 열리는 순간 확실히 오를 수 있고(10~25층), 같은 계정 게임 탑의 절반 이하, 10레벨 뒤에도 정상에 닿지 않는다
	const FDist& CollabOpen = Late[OpenStage][TEXT("AllStar")];
	const FDist& CollabLater = Late[LaterStage][TEXT("AllStar")];
	TestTrue(*FString::Printf(TEXT("%s 콜라보 타워 중앙값 %d~%d층 (실제 %d)"), *OpenStage, CollabOpenMin, CollabOpenMax, CollabOpen.Floor(0.5f)),
		CollabOpen.Floor(0.5f) >= CollabOpenMin && CollabOpen.Floor(0.5f) <= CollabOpenMax);
	TestTrue(*FString::Printf(TEXT("%s 콜라보 타워 p10 >= 1층(열자마자 오른다) (실제 %d)"), *OpenStage, CollabOpen.Floor(0.1f)), CollabOpen.Floor(0.1f) >= 1);
	TestTrue(*FString::Printf(TEXT("%s 콜라보 타워 p90 <= %d층 (실제 %d)"), *OpenStage, CollabOpenMax, CollabOpen.Floor(0.9f)), CollabOpen.Floor(0.9f) <= CollabOpenMax);
	TestTrue(*FString::Printf(TEXT("%s 콜라보 타워 중앙값 <= 게임 탑 상한 없는 추정의 절반 (콜라보 %d, 게임 추정 %d)"), *OpenStage, CollabOpen.Floor(0.5f), GameRawOpen),
		CollabOpen.Floor(0.5f) * 2 <= GameRawOpen);
	TestTrue(*FString::Printf(TEXT("%s 콜라보 타워 최고 도달 < 100층 (실제 %d)"), *LaterStage, CollabLater.MaxFloor()), CollabLater.MaxFloor() < 100);

	return true;
}

#endif
