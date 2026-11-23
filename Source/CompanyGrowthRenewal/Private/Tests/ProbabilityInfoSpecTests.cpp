#if WITH_DEV_AUTOMATION_TESTS

#include "Misc/AutomationTest.h"
#include "Core/CGGameInstance.h"
#include "Data/EmployeeEquipmentData.h"
#include "Data/EmployeePotentialData.h"
#include "Data/EmployeeTypes.h"
#include "Data/GachaRecruitmentData.h"
#include "Engine/Engine.h"
#include "Engine/GameInstance.h"
#include "Engine/World.h"
#include "Enum/EmployeeEquipmentTypes.h"
#include "Enum/LootBoxRarity.h"
#include "Manager/BuildingSkinManagerSubsystem.h"
#include "Manager/BuildingTraitManagerSubsystem.h"
#include "Manager/EmployeeEquipmentManagerSubsystem.h"
#include "Manager/LaunchLootManagerSubsystem.h"
#include "Manager/RecruitmentManagerSubsystem.h"
#include "Manager/SaveLoadManager.h"
#include "Manager/TableManagerSubsystem.h"
#include "Misc/Paths.h"
#include "Misc/ScopeExit.h"
#include "Data/GameSaveData.h"
#include "Kismet/GameplayStatics.h"
#include "Table/BuildingSkinData.h"
#include "UObject/Package.h"
#include "Table/EmployeeEquipmentTable.h"
#include "Table/GachaOddsTable.h"
#include "Table/LaunchLootTable.h"
#include "UI/Panel/ProbabilityInfo/ProbabilityInfoSpecBuilders.h"

namespace ProbabilitySpecTests
{
	const ELootBoxRarity SpecRarities[] = {
		ELootBoxRarity::Common, ELootBoxRarity::Unusual, ELootBoxRarity::Rare, ELootBoxRarity::Epic, ELootBoxRarity::Legendary };

	// 실제 GameInstance 하위 시스템을 모두 띄운다 ― 닫힐 때 남는 저장이 플레이어 세이브를 덮지 않게 격리 폴더에서만 돈다
	bool ShouldRunProbabilitySpec(FAutomationTestBase& Test)
	{
		if (!FPaths::ProjectSavedDir().Contains(TEXT("Saved_ProbabilitySpec")))
		{
			Test.AddWarning(TEXT("Skipped: use -saveddirsuffix=ProbabilitySpec to isolate fixture saves"));
			return false;
		}
		return Test.TestNull(TEXT("No playable game instance is active"), UCGGameInstance::GetInstance());
	}

	struct FProbabilitySpecFixture
	{
		UGameInstance* Instance = nullptr;
		UWorld* TestWorld = nullptr;

		FProbabilitySpecFixture()
		{
			if (!GEngine) return;
			Instance = NewObject<UGameInstance>(GEngine);
			Instance->InitializeStandalone();
			TestWorld = Instance->GetWorld();
			if (USaveLoadManager* SaveMgr = Instance->GetSubsystem<USaveLoadManager>())
			{
				SaveMgr->SuppressSaving();
			}
		}

		~FProbabilitySpecFixture()
		{
			if (Instance) Instance->Shutdown();
			if (TestWorld)
			{
				TestWorld->SetGameInstance(nullptr);
				if (GEngine) GEngine->DestroyWorldContext(TestWorld);
				TestWorld->DestroyWorld(false);
			}
		}
	};

	float SpecPercentOf(const TArray<FGachaRarityChance>& Rows, ELootBoxRarity Rarity)
	{
		const FGachaRarityChance* Found = Rows.FindByPredicate([Rarity](const FGachaRarityChance& Row) { return Row.Rarity == Rarity; });
		return Found ? Found->Percent : 0.f;
	}

	float SpecSumItems(const TArray<FProbabilityItem>& Items)
	{
		float Total = 0.f;
		for (const FProbabilityItem& Item : Items) Total += Item.Percent;
		return Total;
	}

	FString SpecGradeName(ELootBoxRarity Rarity)
	{
		return FLootBoxRarityUtility::GetKoreanName(Rarity);
	}
}

// 채용 창 요약 칸 = 매니저 확률표(일반은 HR 반영), 「기본」 = 건물 특성 몫을 뺀 HR, 천장 직전이면 「다음 1회」가 실린다
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FProbabilitySpecRecruitTest,
	"CGR.UI.ProbabilitySpec.RecruitDisplayEqualsRoll", EAutomationTestFlags::ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FProbabilitySpecRecruitTest::RunTest(const FString& Parameters)
{
	using namespace ProbabilitySpecTests;
	if (!ShouldRunProbabilitySpec(*this)) return true;
	FProbabilitySpecFixture Fixture;
	URecruitmentManagerSubsystem* Recruitment = Fixture.Instance ? Fixture.Instance->GetSubsystem<URecruitmentManagerSubsystem>() : nullptr;
	if (!TestNotNull(TEXT("Real recruitment manager exists"), Recruitment)) return false;

	FRecruitmentHRPowerBreakdown HRPower;
	HRPower.EmployeePower = 30;
	HRPower.TraitPower = 1;
	const FProbabilityInfoSpec Spec = ProbabilityInfoSpec::BuildRecruitmentForHR(Fixture.Instance, HRPower, EGachaTier::Advanced);
	if (!TestEqual(TEXT("Three ticket tabs"), Spec.Tabs.Num(), 3)) return false;
	TestEqual(TEXT("Opens on the selected ticket"), Spec.DefaultTab, 1);
	TestEqual(TEXT("Title"), Spec.Title.ToString(), FString(TEXT("채용 확률 정보")));

	const EGachaTier Tiers[] = { EGachaTier::Normal, EGachaTier::Advanced, EGachaTier::Premium };
	for (int32 TabIndex = 0; TabIndex < 3; ++TabIndex)
	{
		const FProbabilityInfoTab& Tab = Spec.Tabs[TabIndex];
		const TArray<FGachaRarityChance> Next = Recruitment->GetNextPullProbabilityTableForUI(Tiers[TabIndex], 31);
		if (!TestEqual(*FString::Printf(TEXT("Tab %d has five grade cells"), TabIndex), Tab.Summary.Num(), 5)) continue;
		for (int32 Index = 0; Index < 5; ++Index)
		{
			const FString Label = FString::Printf(TEXT("Tab %d %s"), TabIndex, *SpecGradeName(SpecRarities[Index]));
			TestEqual(*(Label + TEXT(" name")), Tab.Summary[Index].GradeName.ToString(), SpecGradeName(SpecRarities[Index]));
			TestEqual(*(Label + TEXT(" = next-pull table at counter 0")), Tab.Summary[Index].Percent, SpecPercentOf(Next, SpecRarities[Index]), 0.0001f);
		}
	}

	const FProbabilityInfoTab& NormalTab = Spec.Tabs[0];
	const TArray<FGachaRarityChance> WithoutTrait = Recruitment->GetProbabilityTableForUI(EGachaTier::Normal, 30);
	bool bAnyBaseDiffers = false;
	for (int32 Index = 0; Index < NormalTab.Summary.Num(); ++Index)
	{
		TestEqual(*FString::Printf(TEXT("Normal base %d = HR without trait"), Index),
			NormalTab.Summary[Index].BasePercent, SpecPercentOf(WithoutTrait, SpecRarities[Index]), 0.0001f);
		bAnyBaseDiffers |= !FMath::IsNearlyEqual(NormalTab.Summary[Index].BasePercent, NormalTab.Summary[Index].Percent, 0.0001f);
	}
	TestTrue(TEXT("Trait HR moves at least one normal cell off its base"), bAnyBaseDiffers);
	TestEqual(TEXT("Normal legendary is 0"), NormalTab.Summary[4].Percent, 0.f, 0.0001f);
	TestTrue(TEXT("Band shows total HR"), NormalTab.BandText.ToString().StartsWith(TEXT("HR 31 적용 중")));
	if (TestEqual(TEXT("Two HR chips"), NormalTab.BandChips.Num(), 2))
	{
		TestEqual(TEXT("Employee chip"), NormalTab.BandChips[0].ToString(), FString(TEXT("직원 30")));
		TestEqual(TEXT("Trait chip"), NormalTab.BandChips[1].ToString(), FString(TEXT("건물 특성 +1")));
	}
	TestTrue(TEXT("Normal tab has no pity bar"), NormalTab.Pity.IsEmpty());
	TestFalse(TEXT("Normal tab explains no pity"), NormalTab.NoteText.IsEmpty());

	for (int32 TabIndex = 1; TabIndex < 3; ++TabIndex)
	{
		const FProbabilityInfoTab& Tab = Spec.Tabs[TabIndex];
		TestEqual(TEXT("Paid band"), Tab.BandText.ToString(), FString(TEXT("HR은 일반 채용권에만 적용됩니다")));
		const FGachaPityRuleRow* Rule = Recruitment->GetPityRule(Tiers[TabIndex]);
		if (!TestNotNull(TEXT("Paid pity rule exists"), Rule) || !TestEqual(TEXT("One pity bar"), Tab.Pity.Num(), 1)) continue;
		TestEqual(TEXT("Pity max = hard pity"), Tab.Pity[0].Max, Rule->HardPity);
		TestEqual(TEXT("Pity starts at 0"), Tab.Pity[0].Current, 0);
		for (const FProbabilityGradeCell& Cell : Tab.Summary)
		{
			TestTrue(TEXT("No next-pull line at counter 0"), Cell.NextPullPercent < 0.f);
		}
	}

	// spec §3.1 고급 = 70회부터 +2%p ― 카운터 69 면 다음 뽑기가 첫 보정 회차
	const FGachaPityRuleRow* AdvancedRule = Recruitment->GetPityRule(EGachaTier::Advanced);
	if (!TestNotNull(TEXT("Advanced rule"), AdvancedRule)) return false;
	TestEqual(TEXT("Advanced soft pity starts at 70"), AdvancedRule->SoftPityStart, 70);
	FGachaRecruitmentData Data = Recruitment->GetGachaData();
	Data.AdvancedPity.PullsSinceLastGuaranteed = 69;
	Recruitment->SetGachaData(Data);

	const FProbabilityInfoSpec NearPity = ProbabilityInfoSpec::BuildRecruitmentForHR(Fixture.Instance, HRPower, EGachaTier::Advanced);
	if (!TestEqual(TEXT("Three tabs near pity"), NearPity.Tabs.Num(), 3) || !TestEqual(TEXT("Five cells"), NearPity.Tabs[1].Summary.Num(), 5)) return false;
	const FProbabilityGradeCell& Legendary = NearPity.Tabs[1].Summary[4];
	TestTrue(TEXT("Legendary shows next-pull chance"), Legendary.NextPullPercent >= 0.f);
	TestEqual(TEXT("Next-pull = manager next table"), Legendary.NextPullPercent,
		SpecPercentOf(Recruitment->GetNextPullProbabilityTableForUI(EGachaTier::Advanced, 31), ELootBoxRarity::Legendary), 0.0001f);
	TestEqual(TEXT("Big number stays the base table"), Legendary.Percent,
		SpecPercentOf(Recruitment->GetProbabilityTableForUI(EGachaTier::Advanced, 31), ELootBoxRarity::Legendary), 0.0001f);
	if (TestEqual(TEXT("Pity bar near pity"), NearPity.Tabs[1].Pity.Num(), 1))
	{
		TestEqual(TEXT("Pity bar shows the real counter"), NearPity.Tabs[1].Pity[0].Current, 69);
	}

	const FProbabilityInfoSpec ByBuilding = ProbabilityInfoSpec::BuildRecruitment(Fixture.Instance, 0, EGachaTier::Premium);
	TestEqual(TEXT("Building entry point builds three tabs"), ByBuilding.Tabs.Num(), 3);
	TestEqual(TEXT("Building entry point opens premium"), ByBuilding.DefaultTab, 2);
	return true;
}

// 특성·스킨: 그룹 = 다음 1회 등급 확률, 품목 = 뽑기 후보 전체(신화 제외) 균등, 그룹 순서 레전드→일반
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FProbabilitySpecBuildingGachaTest,
	"CGR.UI.ProbabilitySpec.BuildingGachaItemsSum", EAutomationTestFlags::ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FProbabilitySpecBuildingGachaTest::RunTest(const FString& Parameters)
{
	using namespace ProbabilitySpecTests;
	if (!ShouldRunProbabilitySpec(*this)) return true;
	FProbabilitySpecFixture Fixture;
	UTableManagerSubsystem* Tables = Fixture.Instance ? Fixture.Instance->GetSubsystem<UTableManagerSubsystem>() : nullptr;
	UBuildingTraitManagerSubsystem* Traits = Fixture.Instance ? Fixture.Instance->GetSubsystem<UBuildingTraitManagerSubsystem>() : nullptr;
	UBuildingSkinManagerSubsystem* Skins = Fixture.Instance ? Fixture.Instance->GetSubsystem<UBuildingSkinManagerSubsystem>() : nullptr;
	if (!TestTrue(TEXT("Real trait/skin managers exist"), Tables && Traits && Skins)) return false;

	for (const bool bSkin : { false, true })
	{
		const FString Kind = bSkin ? TEXT("Skin") : TEXT("Trait");
		const FProbabilityInfoSpec Spec = ProbabilityInfoSpec::BuildBuildingGacha(Fixture.Instance, bSkin, true);
		if (!TestEqual(*(Kind + TEXT(" two ticket tabs")), Spec.Tabs.Num(), 2)) continue;
		TestEqual(*(Kind + TEXT(" opens advanced")), Spec.DefaultTab, 1);
		TestEqual(*(Kind + TEXT(" title")), Spec.Title.ToString(), FString(bSkin ? TEXT("스킨 뽑기 확률 정보") : TEXT("특성 뽑기 확률 정보")));

		const int32 MythicCount = bSkin ? Tables->GetBuildingSkinsByRarity(ELootBoxRarity::Mythic).Num()
			: Tables->GetBuildingTraitsByRarity(ELootBoxRarity::Mythic).Num();
		TestTrue(*(Kind + TEXT(" foot counts mythic from DT")), Spec.FootText.ToString().Contains(FString::Printf(TEXT("신화 %d종"), MythicCount)) == (MythicCount > 0));

		for (int32 TabIndex = 0; TabIndex < 2; ++TabIndex)
		{
			const bool bAdvanced = TabIndex == 1;
			const FProbabilityInfoTab& Tab = Spec.Tabs[TabIndex];
			const FString Prefix = FString::Printf(TEXT("%s tab %d"), *Kind, TabIndex);
			const TArray<FGachaRarityChance> Shown = bSkin ? Skins->GetSkinProbabilityTableForUI(bAdvanced) : Traits->GetTraitProbabilityTableForUI(bAdvanced);
			const TArray<FGachaRarityChance> Next = bSkin ? Skins->GetSkinNextPullTableForUI(bAdvanced) : Traits->GetTraitNextPullTableForUI(bAdvanced);
			if (!TestFalse(*(Prefix + TEXT(" manager table loaded")), Shown.IsEmpty())) continue;
			if (TestEqual(*(Prefix + TEXT(" five cells")), Tab.Summary.Num(), 5))
			{
				for (int32 Index = 0; Index < 5; ++Index)
				{
					TestEqual(*(Prefix + TEXT(" cell = base table")), Tab.Summary[Index].Percent, SpecPercentOf(Shown, SpecRarities[Index]), 0.0001f);
				}
			}

			TArray<ELootBoxRarity> ExpectedOrder;
			for (int32 Index = 4; Index >= 0; --Index)
			{
				if (SpecPercentOf(Next, SpecRarities[Index]) > 0.f) ExpectedOrder.Add(SpecRarities[Index]);
			}
			if (!TestEqual(*(Prefix + TEXT(" one group per non-zero grade")), Tab.Groups.Num(), ExpectedOrder.Num())) continue;
			for (int32 GroupIndex = 0; GroupIndex < Tab.Groups.Num(); ++GroupIndex)
			{
				const FProbabilityGroup& Group = Tab.Groups[GroupIndex];
				const ELootBoxRarity Rarity = ExpectedOrder[GroupIndex];
				const FString GroupLabel = FString::Printf(TEXT("%s group %s"), *Prefix, *SpecGradeName(Rarity));
				TestEqual(*(GroupLabel + TEXT(" order legendary->common")), Group.GradeName.ToString(), SpecGradeName(Rarity));
				TestNotEqual(*(GroupLabel + TEXT(" is not mythic")), Group.GradeName.ToString(), SpecGradeName(ELootBoxRarity::Mythic));
				TestEqual(*(GroupLabel + TEXT(" % = next-pull grade %")), Group.Percent, SpecPercentOf(Next, Rarity), 0.0001f);
				const int32 PoolCount = bSkin ? Skins->GetGachaPoolSkins(Rarity).Num() : Traits->GetGachaPoolTraits(Rarity).Num();
				TestTrue(*(GroupLabel + TEXT(" pool not empty")), PoolCount > 0);
				TestEqual(*(GroupLabel + TEXT(" lists the whole pool")), Group.Items.Num(), PoolCount);
				TestEqual(*(GroupLabel + TEXT(" item count")), Group.ItemCount, PoolCount);
				TestEqual(*(GroupLabel + TEXT(" items sum to group")), SpecSumItems(Group.Items), Group.Percent, 0.01f);
			}
			TestEqual(*(Prefix + TEXT(" epic + legendary pity bars")), Tab.Pity.Num(), 2);
		}
	}

	// 스킨 1개 보유: 실제 뽑기는 안 가진 스킨만 고르므로 보유 스킨 0%, 나머지가 그룹 % 를 나눈다
	USaveLoadManager* Saves = Fixture.Instance->GetSubsystem<USaveLoadManager>();
	if (!TestNotNull(TEXT("Save manager"), Saves)) return false;
	bool bWroteSeed = false;
	ON_SCOPE_EXIT
	{
		if (bWroteSeed) UGameplayStatics::DeleteGameInSlot(Saves->GetActiveSaveSlotName(), 0);
	};
	USaveGame_GameData* SaveData = Saves->GetCurrentSaveData();
	if (!SaveData)
	{
		const FString SlotName = Saves->GetActiveSaveSlotName();
		if (!TestFalse(TEXT("Isolated slot starts empty"), UGameplayStatics::DoesSaveGameExist(SlotName, 0))) return false;
		USaveGame_GameData* Seed = NewObject<USaveGame_GameData>(GetTransientPackage());
		bWroteSeed = UGameplayStatics::SaveGameToSlot(Seed, SlotName, 0);
		Saves->InvalidateCache();
		SaveData = Saves->GetCurrentSaveData();
	}
	if (!TestNotNull(TEXT("Save data holds owned skins"), SaveData)) return false;

	TArray<FBuildingSkinData> CommonPool = Skins->GetGachaPoolSkins(ELootBoxRarity::Common);
	CommonPool.StableSort([](const FBuildingSkinData& A, const FBuildingSkinData& B) { return A.SkinID < B.SkinID; });
	if (!TestTrue(TEXT("Common skin pool has at least two skins"), CommonPool.Num() >= 2)) return false;
	SaveData->GameData.OwnedBuildingSkins.RemoveAll([&CommonPool](const FBuildingSkinInstance& Owned)
	{
		return CommonPool.ContainsByPredicate([&Owned](const FBuildingSkinData& PoolSkin) { return PoolSkin.SkinID == Owned.SkinID; });
	});
	SaveData->GameData.OwnedBuildingSkins.Add(FBuildingSkinInstance(CommonPool[0].SkinID));

	bool bAllOwned = true;
	TestEqual(TEXT("Pick candidates drop the owned skin"), Skins->GetGachaPickCandidates(ELootBoxRarity::Common, bAllOwned).Num(), CommonPool.Num() - 1);
	TestFalse(TEXT("Not every common skin is owned"), bAllOwned);

	const FProbabilityInfoSpec OwnedSpec = ProbabilityInfoSpec::BuildBuildingGacha(Fixture.Instance, true, false);
	if (!TestEqual(TEXT("Skin tabs with one owned"), OwnedSpec.Tabs.Num(), 2)) return false;
	const FProbabilityGroup* CommonGroup = OwnedSpec.Tabs[0].Groups.FindByPredicate([](const FProbabilityGroup& Group)
	{
		return Group.GradeName.ToString() == SpecGradeName(ELootBoxRarity::Common);
	});
	if (!TestNotNull(TEXT("Normal skin ticket has a common group"), CommonGroup)
		|| !TestEqual(TEXT("Owned skin stays listed"), CommonGroup->Items.Num(), CommonPool.Num())) return false;
	TestEqual(TEXT("Group count keeps every skin"), CommonGroup->ItemCount, CommonPool.Num());
	TestEqual(TEXT("Owned skin shows 0%"), CommonGroup->Items[0].Percent, 0.f, 0.0001f);
	const float Share = CommonGroup->Percent / (CommonPool.Num() - 1);
	for (int32 ItemIndex = 1; ItemIndex < CommonGroup->Items.Num(); ++ItemIndex)
	{
		TestEqual(TEXT("Unowned skin splits the group"), CommonGroup->Items[ItemIndex].Percent, Share, 0.0001f);
	}
	TestEqual(TEXT("Unowned skins sum to group"), SpecSumItems(CommonGroup->Items), CommonGroup->Percent, 0.01f);
	return true;
}

// 장비: 그룹 = 다음 1회 등급 %, 품목 = GetNextDefinitionProbabilities, 품목 수 합 = 상자 DefinitionIds 수
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FProbabilitySpecEquipmentTest,
	"CGR.UI.ProbabilitySpec.EquipmentItemsSum", EAutomationTestFlags::ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FProbabilitySpecEquipmentTest::RunTest(const FString& Parameters)
{
	using namespace ProbabilitySpecTests;
	if (!ShouldRunProbabilitySpec(*this)) return true;
	FProbabilitySpecFixture Fixture;
	UTableManagerSubsystem* Tables = Fixture.Instance ? Fixture.Instance->GetSubsystem<UTableManagerSubsystem>() : nullptr;
	UEmployeeEquipmentManagerSubsystem* Equipment = Fixture.Instance ? Fixture.Instance->GetSubsystem<UEmployeeEquipmentManagerSubsystem>() : nullptr;
	if (!TestTrue(TEXT("Real equipment manager exists"), Tables && Equipment)) return false;

	const FName BannerIds[] = { FName(TEXT("EquipmentNormal")), FName(TEXT("EquipmentAdvanced")), FName(TEXT("EquipmentPremium")) };
	const FProbabilityInfoSpec Spec = ProbabilityInfoSpec::BuildEquipment(Fixture.Instance, BannerIds[1]);
	if (!TestEqual(TEXT("Three box tabs"), Spec.Tabs.Num(), 3)) return false;
	TestEqual(TEXT("Opens the selected box"), Spec.DefaultTab, 1);

	constexpr int32 GradeCount = static_cast<int32>(EEmployeeEquipmentGrade::Count);
	for (int32 TabIndex = 0; TabIndex < 3; ++TabIndex)
	{
		const FEmployeeEquipmentBannerRow* Banner = Tables->FindEmployeeEquipmentBanner(BannerIds[TabIndex]);
		if (!TestNotNull(TEXT("Banner row"), Banner)) continue;
		const FProbabilityInfoTab& Tab = Spec.Tabs[TabIndex];
		const FString Prefix = BannerIds[TabIndex].ToString();
		TestEqual(*(Prefix + TEXT(" tab label = ticket name")), Tab.Label.ToString(), GetItemTypeDisplayName(Banner->TicketType).ToString());

		const TArray<int32> Next = Equipment->GetNextGradeWeights(BannerIds[TabIndex]);
		if (!TestEqual(*(Prefix + TEXT(" six grade weights")), Next.Num(), GradeCount) || !TestEqual(*(Prefix + TEXT(" six cells")), Tab.Summary.Num(), GradeCount)) continue;

		int32 ListedItems = 0;
		int32 GroupCursor = 0;
		for (int32 GradeIndex = GradeCount - 1; GradeIndex >= 0; --GradeIndex)
		{
			const float GradePercent = Next[GradeIndex] / 100.f;
			if (GradePercent <= 0.f) continue;
			if (!TestTrue(*(Prefix + TEXT(" group exists")), Tab.Groups.IsValidIndex(GroupCursor))) break;
			const FProbabilityGroup& Group = Tab.Groups[GroupCursor++];
			const FEmployeeEquipmentGradeRow* GradeRow = Tables->FindEmployeeEquipmentGrade(static_cast<EEmployeeEquipmentGrade>(GradeIndex));
			const FString GroupLabel = Prefix + TEXT(" ") + (GradeRow ? GradeRow->DisplayName.ToString() : FString());
			TestEqual(*(GroupLabel + TEXT(" order high->low")), Group.GradeName.ToString(), GradeRow ? GradeRow->DisplayName.ToString() : FString());
			TestEqual(*(GroupLabel + TEXT(" % = next-pull grade %")), Group.Percent, GradePercent, 0.0001f);
			TestEqual(*(GroupLabel + TEXT(" items sum to group")), SpecSumItems(Group.Items), Group.Percent, 0.01f);
			TestEqual(*(GroupLabel + TEXT(" item count")), Group.ItemCount, Group.Items.Num());
			ListedItems += Group.ItemCount;
		}
		TestEqual(*(Prefix + TEXT(" no extra groups")), Tab.Groups.Num(), GroupCursor);
		TestEqual(*(Prefix + TEXT(" every banner definition listed once")), ListedItems, Banner->DefinitionIds.Num());

		for (int32 GradeIndex = 0; GradeIndex < GradeCount; ++GradeIndex)
		{
			TestEqual(*(Prefix + TEXT(" cell = banner weight")), Tab.Summary[GradeIndex].Percent, Banner->GradeWeights[GradeIndex] / 100.f, 0.0001f);
		}
	}

	TestEqual(TEXT("Normal box: S+/SS+/SSS bars"), Spec.Tabs[0].Pity.Num(), 3);
	TestEqual(TEXT("Premium box: S+ is always met, SS+/SSS bars"), Spec.Tabs[2].Pity.Num(), 2);
	return true;
}

// 잠재: 줄 5(일반~레전드) × 명함 3, 상한 칸 −1, 결정 띠 = GetRarityUpgradeChancePercent
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FProbabilitySpecPotentialTest,
	"CGR.UI.ProbabilitySpec.PotentialMatrix", EAutomationTestFlags::ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FProbabilitySpecPotentialTest::RunTest(const FString& Parameters)
{
	using namespace ProbabilitySpecTests;
	if (!ShouldRunProbabilitySpec(*this)) return true;
	FProbabilitySpecFixture Fixture;
	if (!TestNotNull(TEXT("Game instance"), Fixture.Instance)) return false;

	FEmployeeInstance Employee;
	Employee.EmployeeName = TEXT("확률테스트");
	Employee.PotentialAbility.CurrentRarity = ELootBoxRarity::Common;
	Employee.PotentialAbility.MaxAchievedRarity = ELootBoxRarity::Common;
	const FProbabilityInfoSpec Spec = ProbabilityInfoSpec::BuildPotential(Fixture.Instance, Employee, EItemType::BusinessCardPaper);

	const FProbabilityMatrix& Matrix = Spec.Matrix;
	TestEqual(TEXT("No tabs"), Spec.Tabs.Num(), 0);
	TestEqual(TEXT("Panel width 1120"), Spec.PanelWidth, 1120.f);
	if (!TestEqual(TEXT("Five grade rows"), Matrix.Rows.Num(), 5) || !TestEqual(TEXT("Three card columns"), Matrix.ColumnTitles.Num(), 3)) return false;
	TestEqual(TEXT("Paper caption"), Matrix.ColumnCaptions[0].ToString(), FString(TEXT("레어까지")));
	TestEqual(TEXT("Black caption"), Matrix.ColumnCaptions[2].ToString(), FString(TEXT("레전드까지")));
	TestEqual(TEXT("Current row = common"), Matrix.CurrentRow, 0);
	TestEqual(TEXT("Selected column = paper"), Matrix.SelectedColumn, 0);

	for (int32 RowIndex = 0; RowIndex < 4; ++RowIndex)
	{
		TestEqual(*FString::Printf(TEXT("Row %d has three cells"), RowIndex), Matrix.Rows[RowIndex].Cells.Num(), 3);
	}
	if (Matrix.Rows[0].Cells.Num() == 3)
	{
		for (int32 Column = 0; Column < 3; ++Column)
		{
			TestEqual(TEXT("Common row 15.7 on every card"), Matrix.Rows[0].Cells[Column], 15.7f, 0.01f);
		}
	}
	if (Matrix.Rows[2].Cells.Num() == 3)
	{
		TestEqual(TEXT("Rare row on paper = ceiling"), Matrix.Rows[2].Cells[0], -1.f);
		TestEqual(TEXT("Rare row on gold 0.7"), Matrix.Rows[2].Cells[1], 0.7f, 0.01f);
	}
	if (Matrix.Rows[1].Cells.Num() == 3)
	{
		TestEqual(TEXT("Unusual row on paper 3.7"), Matrix.Rows[1].Cells[0], 3.7f, 0.01f);
	}
	if (Matrix.Rows[3].Cells.Num() == 3)
	{
		TestEqual(TEXT("Epic row on gold = ceiling"), Matrix.Rows[3].Cells[1], -1.f);
		TestEqual(TEXT("Epic row on black 0.1"), Matrix.Rows[3].Cells[2], 0.1f, 0.01f);
	}
	TestFalse(TEXT("Legendary row spans with a sentence"), Matrix.Rows[4].SpanText.IsEmpty());

	TestEqual(TEXT("Decision percent = helper"), Spec.Decision.Percent,
		UEmployeePotentialHelper::GetRarityUpgradeChancePercent(ELootBoxRarity::Common, ELootBoxRarity::Common, UEmployeePotentialHelper::GetCubeCeiling(EItemType::BusinessCardPaper)), 0.0001f);
	TestEqual(TEXT("Decision who"), Spec.Decision.Who.ToString(), FString(TEXT("확률테스트")));
	TestEqual(TEXT("Decision sub"), Spec.Decision.Sub.ToString(), FString(TEXT("잠재능력 · 종이 명함 사용")));
	TestEqual(TEXT("Decision to grade"), Spec.Decision.ToGrade.ToString(), SpecGradeName(ELootBoxRarity::Unusual));
	TestFalse(TEXT("Common on paper can still rise"), Spec.Decision.bAtCeiling);

	// 레어 직원 + 종이 명함(레어까지) = 표의 상한 칸 ― 띠도 「레어 → 상한」, 오를 확률 숫자 없음
	Employee.PotentialAbility.CurrentRarity = ELootBoxRarity::Rare;
	Employee.PotentialAbility.MaxAchievedRarity = ELootBoxRarity::Rare;
	const FProbabilityInfoSpec Capped = ProbabilityInfoSpec::BuildPotential(Fixture.Instance, Employee, EItemType::BusinessCardPaper);
	TestEqual(TEXT("Capped: current row = rare"), Capped.Matrix.CurrentRow, 2);
	if (Capped.Matrix.Rows.IsValidIndex(2) && Capped.Matrix.Rows[2].Cells.Num() == 3)
	{
		TestEqual(TEXT("Capped: matrix cell on paper = ceiling"), Capped.Matrix.Rows[2].Cells[0], -1.f);
	}
	TestTrue(TEXT("Capped: band stays visible"), Capped.Decision.Percent >= 0.f);
	TestTrue(TEXT("Capped: band marks ceiling"), Capped.Decision.bAtCeiling);
	TestEqual(TEXT("Capped: band from grade"), Capped.Decision.FromGrade.ToString(), SpecGradeName(ELootBoxRarity::Rare));
	TestEqual(TEXT("Capped: band says 상한 like the matrix"), Capped.Decision.ToGrade.ToString(), FString(TEXT("상한")));
	TestNotEqual(TEXT("Capped: band does not name the next grade"), Capped.Decision.ToGrade.ToString(), SpecGradeName(ELootBoxRarity::Epic));

	// 같은 레어 직원이라도 금 명함(에픽까지)이면 다시 오를 수 있다
	const FProbabilityInfoSpec Gold = ProbabilityInfoSpec::BuildPotential(Fixture.Instance, Employee, EItemType::BusinessCardGold);
	TestFalse(TEXT("Rare on gold is not capped"), Gold.Decision.bAtCeiling);
	TestEqual(TEXT("Rare on gold to grade = epic"), Gold.Decision.ToGrade.ToString(), SpecGradeName(ELootBoxRarity::Epic));
	TestEqual(TEXT("Rare on gold percent = helper"), Gold.Decision.Percent,
		UEmployeePotentialHelper::GetRarityUpgradeChancePercent(ELootBoxRarity::Rare, ELootBoxRarity::Rare, UEmployeePotentialHelper::GetCubeCeiling(EItemType::BusinessCardGold)), 0.0001f);
	return true;
}

// 출시 보상: 탭 3개, 각 탭 합 100, 티어 1 대박 탭 잠금 4줄, 장수 다른 같은 보상은 따로
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FProbabilitySpecLaunchLootTest,
	"CGR.UI.ProbabilitySpec.LaunchLootBands", EAutomationTestFlags::ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FProbabilitySpecLaunchLootTest::RunTest(const FString& Parameters)
{
	using namespace ProbabilitySpecTests;
	if (!ShouldRunProbabilitySpec(*this)) return true;
	FProbabilitySpecFixture Fixture;
	UTableManagerSubsystem* Tables = Fixture.Instance ? Fixture.Instance->GetSubsystem<UTableManagerSubsystem>() : nullptr;
	if (!TestNotNull(TEXT("Real table manager exists"), Tables)) return false;

	const FProbabilityInfoSpec Spec = ProbabilityInfoSpec::BuildLaunchLoot(Fixture.Instance, 1, NAME_None);
	if (!TestEqual(TEXT("Three score bands"), Spec.Tabs.Num(), 3)) return false;
	TestEqual(TEXT("None opens the low band"), Spec.DefaultTab, 0);
	TestEqual(TEXT("Low band name from DT"), Spec.Tabs[0].Label.ToString(), FString(TEXT("무난")));
	TestEqual(TEXT("High band name from DT"), Spec.Tabs[2].Label.ToString(), FString(TEXT("대박")));
	TestEqual(TEXT("Low band score range"), Spec.Tabs[0].SubLabel.ToString(), FString(TEXT("23점 이하")));

	const FName Keys[] = { FName(TEXT("Low")), FName(TEXT("Mid")), FName(TEXT("High")) };
	for (int32 TabIndex = 0; TabIndex < 3; ++TabIndex)
	{
		const FProbabilityInfoTab& Tab = Spec.Tabs[TabIndex];
		TestEqual(*FString::Printf(TEXT("Band %d rows sum to 100"), TabIndex), SpecSumItems(Tab.Rows), 100.f, 0.05f);

		const TArray<FLaunchLootTable>* Entries = Tables->GetLaunchLootEntries(Keys[TabIndex]);
		if (!TestNotNull(TEXT("DT_LaunchLoot rows"), Entries)) continue;
		int32 ExpectedLocked = 0;
		for (const FLaunchLootTable& Entry : *Entries)
		{
			if (Entry.Weight > 0 && Entry.MinTier > 1
				&& ULaunchLootManagerSubsystem::IsEntryScaleUsable(Entry, ULaunchLootManagerSubsystem::LaunchLootScaleBasis)) ++ExpectedLocked;
		}
		TestEqual(*FString::Printf(TEXT("Band %d locked rows = MinTier > 1"), TabIndex), Tab.LockedRows.Num(), ExpectedLocked);
	}

	const FProbabilityInfoTab& High = Spec.Tabs[2];
	TestEqual(TEXT("High band at tier 1 locks four rewards"), High.LockedRows.Num(), 4);
	TestEqual(TEXT("Locked header"), High.LockedHeader.ToString(), FString(TEXT("높은 티어에서 열리는 보상")));
	if (High.LockedRows.Num() > 0)
	{
		TestEqual(TEXT("First lock is tier 3"), High.LockedRows[0].LockedText.ToString(), FString(TEXT("티어 3부터")));
	}
	int32 SingleTickets = 0;
	int32 DoubleTickets = 0;
	for (const FProbabilityItem& Row : High.Rows)
	{
		if (Row.Name.ToString() != TEXT("일반 채용권")) continue;
		SingleTickets += Row.AmountText.ToString() == TEXT("1장") ? 1 : 0;
		DoubleTickets += Row.AmountText.ToString() == TEXT("2장") ? 1 : 0;
	}
	TestEqual(TEXT("Normal ticket x1 is its own row"), SingleTickets, 1);
	TestEqual(TEXT("Normal ticket x2 is its own row"), DoubleTickets, 1);
	TestTrue(TEXT("High rows sorted by chance"), High.Rows.Num() < 2 || High.Rows[0].Percent >= High.Rows.Last().Percent);

	const FProbabilityInfoSpec HighFirst = ProbabilityInfoSpec::BuildLaunchLoot(Fixture.Instance, 1, FName(TEXT("High")));
	TestEqual(TEXT("High key opens the high band"), HighFirst.DefaultTab, 2);

	// 출시 확정 롤(ScaleBasis 0)은 비례 행을 뺀다 ― 확률 창도 같은 판정으로 뺀다
	FLaunchLootTable ScaledEntry;
	ScaledEntry.Weight = 100;
	ScaledEntry.bScaleWithProject = true;
	TestTrue(TEXT("Launch roll scale basis is 0"), ULaunchLootManagerSubsystem::LaunchLootScaleBasis == 0);
	TestFalse(TEXT("Scaled row is not a launch candidate"),
		ULaunchLootManagerSubsystem::IsEntryScaleUsable(ScaledEntry, ULaunchLootManagerSubsystem::LaunchLootScaleBasis));
	TestTrue(TEXT("Scaled row is a candidate when a basis exists"), ULaunchLootManagerSubsystem::IsEntryScaleUsable(ScaledEntry, 1000));
	ScaledEntry.bScaleWithProject = false;
	TestTrue(TEXT("Fixed row is a launch candidate"),
		ULaunchLootManagerSubsystem::IsEntryScaleUsable(ScaledEntry, ULaunchLootManagerSubsystem::LaunchLootScaleBasis));
	return true;
}

#endif
