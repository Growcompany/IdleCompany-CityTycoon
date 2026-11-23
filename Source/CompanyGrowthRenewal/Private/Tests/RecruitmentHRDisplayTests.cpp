#if WITH_DEV_AUTOMATION_TESTS

#include "Misc/AutomationTest.h"
#include "Core/CGGameInstance.h"
#include "Data/GameSaveData.h"
#include "Data/EmployeeTypes.h"
#include "Engine/Engine.h"
#include "Engine/World.h"
#include "Enum/GachaTier.h"
#include "Enum/LootBoxRarity.h"
#include "Global/CGDevSettings.h"
#include "Kismet/GameplayStatics.h"
#include "Manager/BuildingTraitManagerSubsystem.h"
#include "Manager/EmployeeManager.h"
#include "Manager/RecruitmentManagerSubsystem.h"
#include "Manager/SaveLoadManager.h"
#include "Manager/TableManagerSubsystem.h"
#include "Misc/Paths.h"
#include "Global/GlobalUtilFunctions.h"
#include "UI/Element/ProbabilityInfo/ProbabilityGradeCellWidget.h"
#include "UI/Panel/OfficeRecruitmentModalWidget.h"
#include "UI/Panel/ProbabilityInfo/ProbabilityInfoPanelWidget.h"
#include "UI/Panel/ProbabilityInfo/ProbabilityInfoSpecBuilders.h"
#include "Enum/WidgetType.h"
#include "Components/TextBlock.h"
#include "Components/UniformGridPanel.h"
#include "Blueprint/UserWidget.h"
#include "UObject/StrongObjectPtr.h"
#include "Widgets/SWidget.h"

namespace RecruitmentHRDisplayTest
{
	const FProbabilityGradeCell* FindCell(const FProbabilityInfoTab& Tab, ELootBoxRarity Rarity)
	{
		const FString Name = FLootBoxRarityUtility::GetKoreanName(Rarity);
		return Tab.Summary.FindByPredicate([&Name](const FProbabilityGradeCell& Cell) { return Cell.GradeName.ToString() == Name; });
	}

	// 칸 아래 한 줄 ― 창이 그리는 것과 같은 규칙 함수로 만든다
	FString SubLine(const FProbabilityGradeCell* Cell)
	{
		if (!Cell) return FString();
		FText Sub;
		FText Up;
		UProbabilityGradeCellWidget::BuildSubLine(*Cell, Sub, Up);
		return Sub.ToString();
	}

	bool AnyBaseLine(const FProbabilityInfoTab& Tab)
	{
		for (const FProbabilityGradeCell& Cell : Tab.Summary)
		{
			if (SubLine(&Cell).StartsWith(TEXT("기본"))) return true;
		}
		return false;
	}

	FString SummaryText(const FProbabilityInfoTab& Tab)
	{
		FString Result;
		for (const FProbabilityGradeCell& Cell : Tab.Summary)
		{
			Result += FString::Printf(TEXT("%s %.4f|"), *Cell.GradeName.ToString(), Cell.Percent);
		}
		return Result;
	}

	bool HasChip(const FProbabilityInfoTab& Tab, const TCHAR* Expected)
	{
		return Tab.BandChips.ContainsByPredicate([Expected](const FText& Chip) { return Chip.ToString() == Expected; });
	}

	// 격리 세이브(건물 1·2 = 게임 회사, 특성 칸 1개)로 띄운 스탠드얼론 게임 인스턴스 ― 소멸 때 세이브·설정을 되돌린다
	class FFixture
	{
	public:
		explicit FFixture(FAutomationTestBase& InTest) : Test(InTest) {}
		FFixture(const FFixture&) = delete;
		FFixture& operator=(const FFixture&) = delete;
		~FFixture()
		{
			if (!Settings) return;
			if (Instance)
			{
				UWorld* TestWorld = static_cast<UGameInstance*>(Instance)->GetWorld();
				static_cast<UGameInstance*>(Instance)->Shutdown();
				if (TestWorld) GEngine->DestroyWorldContext(TestWorld);
			}
			UGameplayStatics::DeleteGameInSlot(SlotName, 0);
			Settings->BackendMode = PreviousMode;
			Settings->bWipeSaveOnLaunch = bPreviousWipeOnLaunch;
		}

		// false 면 테스트를 끝낸다. bOutSkipped = 격리 폴더 없이 실행돼 건너뜀(성공 처리)
		bool Start(bool& bOutSkipped)
		{
			bOutSkipped = false;
			if (!FPaths::ProjectSavedDir().Contains(TEXT("Saved_HRProbability")))
			{
				Test.AddWarning(TEXT("Skipped: run with -saveddirsuffix=HRProbability to isolate fixture saves"));
				bOutSkipped = true;
				return false;
			}
			if (!Test.TestTrue(TEXT("Engine is available"), GEngine != nullptr)
				|| !Test.TestNull(TEXT("No playable game instance is active"), UCGGameInstance::GetInstance())) return false;
			if (!Test.TestFalse(TEXT("Isolated fixture slot starts empty"), UGameplayStatics::DoesSaveGameExist(SlotName, 0))) return false;
			Settings = GetMutableDefault<UCGDevSettings>();
			PreviousMode = Settings->BackendMode;
			bPreviousWipeOnLaunch = Settings->bWipeSaveOnLaunch;
			Settings->BackendMode = ECGBackendMode::Local;
			Settings->bWipeSaveOnLaunch = false;

			USaveGame_GameData* Seed = NewObject<USaveGame_GameData>(GetTransientPackage());
			Seed->GameData.bTutorialCompleted = true;
			for (int32 BuildingIndex : { 1, 2 })
			{
				FBuildingEntitySaveData Building;
				Building.BuildingIndex = BuildingIndex;
				Building.BuildingData.CompanyType = ECompanyType::Game;
				Seed->GameData.Buildings.Add(Building);
				FOfficeSaveData Office;
				Office.TraitSlots.DiamondUnlockedSlotMask = 0x1;
				Seed->GameData.OfficeDataMap.Add(BuildingIndex, Office);
			}
			if (!Test.TestTrue(TEXT("Fixture save is written in isolated slot"), UGameplayStatics::SaveGameToSlot(Seed, SlotName, 0))) return false;

			Instance = NewObject<UCGGameInstance>(GEngine);
			Instance->InitializeStandalone();
			USaveLoadManager* Saves = Instance->GetSubsystem<USaveLoadManager>();
			Employees = Instance->GetSubsystem<UEmployeeManager>();
			Traits = Instance->GetSubsystem<UBuildingTraitManagerSubsystem>();
			Recruitment = Instance->GetSubsystem<URecruitmentManagerSubsystem>();
			Tables = Instance->GetSubsystem<UTableManagerSubsystem>();
			if (!Test.TestTrue(TEXT("Real recruitment subsystems exist"), Saves && Employees && Traits && Recruitment && Tables)) return false;
			return Test.TestTrue(TEXT("Fixture save loads"), Saves->LoadGameData());
		}

		UCGGameInstance* Instance = nullptr;
		UEmployeeManager* Employees = nullptr;
		UBuildingTraitManagerSubsystem* Traits = nullptr;
		URecruitmentManagerSubsystem* Recruitment = nullptr;
		UTableManagerSubsystem* Tables = nullptr;

	private:
		FAutomationTestBase& Test;
		const FString SlotName = FString(TEXT("GameSlot"));
		UCGDevSettings* Settings = nullptr;
		ECGBackendMode PreviousMode = ECGBackendMode::Local;
		bool bPreviousWipeOnLaunch = false;
	};
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRecruitmentHRDisplayTest,
	"CGR.Recruitment.HRBreakdownDisplay", EAutomationTestFlags::ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FRecruitmentHRDisplayTest::RunTest(const FString& Parameters)
{
	RecruitmentHRDisplayTest::FFixture Fixture(*this);
	bool bSkipped = false;
	if (!Fixture.Start(bSkipped)) return bSkipped;
	UCGGameInstance* Instance = Fixture.Instance;
	UEmployeeManager* Employees = Fixture.Employees;
	UBuildingTraitManagerSubsystem* Traits = Fixture.Traits;
	URecruitmentManagerSubsystem* Recruitment = Fixture.Recruitment;
	UTableManagerSubsystem* Tables = Fixture.Tables;

	// 채용 창 [확률 정보] 와 같은 경로 ― 건물 번호로 실제 HR 출처를 읽어 스펙을 만든다
	auto BuildFor = [this, Recruitment, Instance](int32 BuildingIndex, int32 ExpectedEmployee, int32 ExpectedTrait)
	{
		const FRecruitmentHRPowerBreakdown Breakdown = Recruitment->GetHRPowerBreakdown(BuildingIndex);
		TestEqual(TEXT("HR employee power comes from building roster"), Breakdown.EmployeePower, ExpectedEmployee);
		TestEqual(TEXT("HR trait power comes from equipped trait"), Breakdown.TraitPower, ExpectedTrait);
		TestEqual(TEXT("Existing total uses the same breakdown"), Recruitment->GetHRPower(BuildingIndex), Breakdown.GetTotalPower());
		return ProbabilityInfoSpec::BuildRecruitment(Instance, BuildingIndex, EGachaTier::Normal);
	};

	const FProbabilityInfoSpec Initial = BuildFor(1, 0, 0);
	if (!TestEqual(TEXT("Recruitment spec has normal/advanced/premium tabs"), Initial.Tabs.Num(), 3)) return false;
	TestEqual(TEXT("Normal ticket selected opens the normal tab"), Initial.DefaultTab, 0);
	const FString InitialAdvanced = RecruitmentHRDisplayTest::SummaryText(Initial.Tabs[1]);
	const FString InitialPremium = RecruitmentHRDisplayTest::SummaryText(Initial.Tabs[2]);
	if (!TestTrue(TEXT("Paid probability cells are populated"), Initial.Tabs[1].Summary.Num() > 0 && Initial.Tabs[2].Summary.Num() > 0)) return false;
	TestTrue(TEXT("HR 0 band names the applied HR"), Initial.Tabs[0].BandText.ToString().StartsWith(TEXT("HR 0 적용 중")));
	TestEqual(TEXT("Without an HR trait only the employee chip shows"), Initial.Tabs[0].BandChips.Num(), 1);
	TestFalse(TEXT("Without an HR trait no cell shows a base line"), RecruitmentHRDisplayTest::AnyBaseLine(Initial.Tabs[0]));

	FEmployeeInstance OtherDepartment;
	OtherDepartment.EmployeeID = 101;
	OtherDepartment.Department = EEmployeeDepartment::Sales;
	OtherDepartment.EnhancementLevel = 7;
	OtherDepartment.bIsAssigned = true;
	Employees->SetEmployeesForBuilding(1, { OtherDepartment });
	FEmployeeInstance OtherBuildingHR;
	OtherBuildingHR.EmployeeID = 102;
	OtherBuildingHR.Department = EEmployeeDepartment::HR;
	OtherBuildingHR.EnhancementLevel = 11;
	OtherBuildingHR.bIsAssigned = true;
	Employees->SetEmployeesForBuilding(2, { OtherBuildingHR });
	TestTrue(TEXT("Another department does not add HR"), BuildFor(1, 0, 0).Tabs[0].BandText.ToString().StartsWith(TEXT("HR 0 적용 중")));
	TestTrue(TEXT("HR of another building stays in that building"), BuildFor(2, 11, 0).Tabs[0].BandText.ToString().StartsWith(TEXT("HR 11 적용 중")));

	const FName HRTraitID(TEXT("HR_Resume"));
	if (!TestTrue(TEXT("Actual HR trait row can equip on fixture building"), Traits->CanEquipTraitToBuilding(1, HRTraitID))) return false;
	Traits->GrantTrait(HRTraitID, 1, false);
	if (!TestTrue(TEXT("Real HR trait equips in building 1"), Traits->EquipTrait(1, 0, HRTraitID))) return false;
	{
		const FProbabilityInfoSpec WithTrait = BuildFor(1, 0, 1);
		const FProbabilityGradeCell* Rare = RecruitmentHRDisplayTest::FindCell(WithTrait.Tabs[0], ELootBoxRarity::Rare);
		if (TestNotNull(TEXT("Normal tab has a Rare cell"), Rare))
		{
			TestEqual(TEXT("One HR trait moves Rare to 0.2 percent"), Rare->Percent, 0.2f, 0.05f);
			TestEqual(TEXT("Rare base without the trait is zero"), Rare->BasePercent, 0.f, 0.0001f);
			TestTrue(TEXT("Rare cell shows the base line"), RecruitmentHRDisplayTest::SubLine(Rare).StartsWith(TEXT("기본")));
		}
		TestTrue(TEXT("Band shows the trait chip"), RecruitmentHRDisplayTest::HasChip(WithTrait.Tabs[0], TEXT("건물 특성 +1")));
	}
	BuildFor(2, 11, 0);

	FEmployeeInstance BuildingHR = OtherBuildingHR;
	BuildingHR.EmployeeID = 103;
	BuildingHR.EnhancementLevel = 30;
	Employees->SetEmployeesForBuilding(1, { OtherDepartment, BuildingHR });
	{
		const FProbabilityInfoSpec HR31 = BuildFor(1, 30, 1);
		const FProbabilityInfoTab& NormalTab = HR31.Tabs[0];
		TestTrue(TEXT("Band shows HR 31 = employee 30 + trait 1"), NormalTab.BandText.ToString().StartsWith(TEXT("HR 31 적용 중")));
		TestTrue(TEXT("Employee chip shows 30"), RecruitmentHRDisplayTest::HasChip(NormalTab, TEXT("직원 30")));
		TestTrue(TEXT("Trait chip shows +1"), RecruitmentHRDisplayTest::HasChip(NormalTab, TEXT("건물 특성 +1")));
		const FProbabilityGradeCell* Unusual = RecruitmentHRDisplayTest::FindCell(NormalTab, ELootBoxRarity::Unusual);
		if (TestNotNull(TEXT("Normal tab has an Unusual cell"), Unusual))
		{
			TestEqual(TEXT("HR 31 Unusual is the interpolated 24.2 percent"), Unusual->Percent, 24.2f, 0.05f);
			TestEqual(TEXT("Unusual base at HR 30 is 24 percent"), Unusual->BasePercent, 24.f, 0.05f);
			TestTrue(TEXT("Unusual cell shows the base line"), RecruitmentHRDisplayTest::SubLine(Unusual).StartsWith(TEXT("기본")));
		}

		// 실제 등록 WBP 가 같은 스펙을 띠 글과 「기본」 줄로 그리는지
		const TSubclassOf<UUserWidget> PanelClass = Tables->GetWidgetClass(EWidgetType::ProbabilityInfoPanel);
		if (TestTrue(TEXT("Registered shared probability WBP loads"), PanelClass && PanelClass->IsChildOf(UProbabilityInfoPanelWidget::StaticClass())))
		{
			TStrongObjectPtr<UProbabilityInfoPanelWidget> Panel(CreateWidget<UProbabilityInfoPanelWidget>(Instance, PanelClass));
			if (TestTrue(TEXT("Shared probability WBP instantiates"), Panel.IsValid()))
			{
				Panel->SetSpec(HR31);
				const TSharedRef<SWidget> PanelSlate = Panel->TakeWidget();
				PanelSlate->SlatePrepass();
				const UTextBlock* Band = Cast<UTextBlock>(Panel->GetWidgetFromName(TEXT("BandText")));
				TestTrue(TEXT("Panel band reads HR 31 적용 중"), Band && Band->GetText().ToString().StartsWith(TEXT("HR 31 적용 중")));
				const UUniformGridPanel* Summary = Cast<UUniformGridPanel>(Panel->GetWidgetFromName(TEXT("SummaryRow")));
				bool bPanelBaseLine = false;
				for (int32 Index = 0; Summary && Index < Summary->GetChildrenCount(); ++Index)
				{
					const UUserWidget* Cell = Cast<UUserWidget>(Summary->GetChildAt(Index));
					const UTextBlock* Sub = Cell ? Cast<UTextBlock>(Cell->GetWidgetFromName(TEXT("SubText"))) : nullptr;
					bPanelBaseLine |= Sub && Sub->GetText().ToString().StartsWith(TEXT("기본"));
				}
				TestEqual(TEXT("Panel draws one cell per grade"), Summary ? Summary->GetChildrenCount() : 0, NormalTab.Summary.Num());
				TestTrue(TEXT("Panel grade cell shows the 기본 line"), bPanelBaseLine);
			}
		}
	}

	BuildingHR.EnhancementLevel = 50;
	Employees->SetEmployeesForBuilding(1, { OtherDepartment, BuildingHR });
	{
		const FProbabilityInfoSpec AtCap = BuildFor(1, 50, 1);
		const FProbabilityGradeCell* Epic = RecruitmentHRDisplayTest::FindCell(AtCap.Tabs[0], ELootBoxRarity::Epic);
		if (TestNotNull(TEXT("Normal tab has an Epic cell"), Epic))
		{
			TestEqual(TEXT("At HR cap Epic chance remains one percent"), Epic->Percent, 1.f, 0.0001f);
			TestEqual(TEXT("At HR cap Epic base is also one percent"), Epic->BasePercent, 1.f, 0.0001f);
		}
		TestFalse(TEXT("At HR cap the trait changes no cell, so no base line shows"), RecruitmentHRDisplayTest::AnyBaseLine(AtCap.Tabs[0]));
		TestEqual(TEXT("Advanced odds stay unchanged across HR and trait changes"),
			RecruitmentHRDisplayTest::SummaryText(AtCap.Tabs[1]), InitialAdvanced);
		TestEqual(TEXT("Premium odds stay unchanged across HR and trait changes"),
			RecruitmentHRDisplayTest::SummaryText(AtCap.Tabs[2]), InitialPremium);
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRecruitmentStripShowsPercentAndUpTest,
	"CGR.Recruitment.StripShowsPercentAndUp", EAutomationTestFlags::ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FRecruitmentStripShowsPercentAndUpTest::RunTest(const FString& Parameters)
{
	RecruitmentHRDisplayTest::FFixture Fixture(*this);
	bool bSkipped = false;
	if (!Fixture.Start(bSkipped)) return bSkipped;

	// HR 31 = 건물 1 의 HR 직원 30 + 장착한 HR 특성 1
	FEmployeeInstance BuildingHR;
	BuildingHR.EmployeeID = 201;
	BuildingHR.Department = EEmployeeDepartment::HR;
	BuildingHR.EnhancementLevel = 30;
	BuildingHR.bIsAssigned = true;
	Fixture.Employees->SetEmployeesForBuilding(1, { BuildingHR });
	const FName HRTraitID(TEXT("HR_Resume"));
	if (!TestTrue(TEXT("Actual HR trait row can equip on fixture building"), Fixture.Traits->CanEquipTraitToBuilding(1, HRTraitID))) return false;
	Fixture.Traits->GrantTrait(HRTraitID, 1, false);
	if (!TestTrue(TEXT("Real HR trait equips in building 1"), Fixture.Traits->EquipTrait(1, 0, HRTraitID))) return false;
	const FRecruitmentHRPowerBreakdown Breakdown = Fixture.Recruitment->GetHRPowerBreakdown(1);
	if (!TestEqual(TEXT("Employee HR is 30"), Breakdown.EmployeePower, 30) || !TestEqual(TEXT("Trait HR is 1"), Breakdown.TraitPower, 1)) return false;

	const TArray<FOfficeRecruitOddsCell> Cells = UOfficeRecruitmentModalWidget::BuildOddsStripCells(*Fixture.Recruitment, 1, EGachaTier::Normal);
	if (!TestEqual(TEXT("Strip has one cell per gacha grade (일반~레전드)"), Cells.Num(), 5)) return false;
	const FProbabilityInfoSpec Spec = ProbabilityInfoSpec::BuildRecruitment(Fixture.Instance, 1, EGachaTier::Normal);
	if (!TestTrue(TEXT("Popup spec has the normal tab"), Spec.Tabs.Num() > 0)) return false;

	// 확률 창과 같은 숫자·같은 ▲ ― 둘이 엇갈리면 어느 쪽이든 틀린 것
	for (int32 Index = 0; Index < Cells.Num(); ++Index)
	{
		const ELootBoxRarity Rarity = static_cast<ELootBoxRarity>(Index);
		const FString Grade = FLootBoxRarityUtility::GetKoreanName(Rarity);
		const FProbabilityGradeCell* PopupCell = RecruitmentHRDisplayTest::FindCell(Spec.Tabs[0], Rarity);
		const float Percent = PopupCell ? PopupCell->Percent : 0.f;
		TestEqual(*FString::Printf(TEXT("%s number uses the shared probability format"), *Grade),
			Cells[Index].Number, UGlobalUtilFunctions::FormatProbabilityNumber(Percent));
		TestEqual(*FString::Printf(TEXT("%s availability follows the percent"), *Grade), Cells[Index].bAvailable, Percent > 0.f);
		bool bPopupUp = false;
		if (PopupCell)
		{
			FText Sub;
			FText Up;
			UProbabilityGradeCellWidget::BuildSubLine(*PopupCell, Sub, Up);
			bPopupUp = !Up.IsEmpty();
		}
		TestEqual(*FString::Printf(TEXT("%s strip ▲ agrees with the popup ▲"), *Grade), Cells[Index].bRaised, bPopupUp);
		const bool bExpectRaised = Rarity == ELootBoxRarity::Unusual || Rarity == ELootBoxRarity::Rare || Rarity == ELootBoxRarity::Epic;
		TestEqual(*FString::Printf(TEXT("%s ▲ only on grades the HR trait raised"), *Grade), Cells[Index].bRaised, bExpectRaised);
	}
	TestEqual(TEXT("Unusual reads the interpolated 24.2"), Cells[static_cast<int32>(ELootBoxRarity::Unusual)].Number, FString(TEXT("24.2")));
	const FOfficeRecruitOddsCell& Legendary = Cells[static_cast<int32>(ELootBoxRarity::Legendary)];
	TestEqual(TEXT("Legendary is a dash on the normal ticket"), Legendary.Number, FString(TEXT("\u2015")));
	TestFalse(TEXT("Legendary is unavailable on the normal ticket"), Legendary.bAvailable);

	// 등록 WBP 가 같은 칸을 그리는지 ― 활성화·월드 없이 그리기 함수만 부른다
	const TSubclassOf<UUserWidget> ModalClass = Fixture.Tables->GetWidgetClass(EWidgetType::OfficeRecruitmentModal);
	if (!TestTrue(TEXT("Registered recruitment modal WBP loads"), ModalClass && ModalClass->IsChildOf(UOfficeRecruitmentModalWidget::StaticClass()))) return false;
	TStrongObjectPtr<UOfficeRecruitmentModalWidget> Modal(CreateWidget<UOfficeRecruitmentModalWidget>(Fixture.Instance, ModalClass));
	if (!TestTrue(TEXT("Recruitment modal WBP instantiates"), Modal.IsValid())) return false;
	Modal->ApplyOddsStrip(Cells);
	auto FindText = [&Modal](const FString& Name) { return Cast<UTextBlock>(Modal->GetWidgetFromName(FName(*Name))); };
	for (int32 Index = 0; Index < Cells.Num(); ++Index)
	{
		const FString Grade = FLootBoxRarityUtility::GetKoreanName(static_cast<ELootBoxRarity>(Index));
		const UTextBlock* Value = FindText(FString::Printf(TEXT("OddsValue%d"), Index));
		const UTextBlock* PercentSign = FindText(FString::Printf(TEXT("OddsPercent%d"), Index));
		const UTextBlock* UpMark = FindText(FString::Printf(TEXT("OddsUp%d"), Index));
		if (!TestTrue(*FString::Printf(TEXT("%s cell has number, %% and ▲ blocks"), *Grade), Value && PercentSign && UpMark)) continue;
		TestEqual(*FString::Printf(TEXT("%s number block"), *Grade), Value->GetText().ToString(), Cells[Index].Number);
		TestEqual(*FString::Printf(TEXT("%s %% block reads %%"), *Grade), PercentSign->GetText().ToString(), FString(TEXT("%")));
		TestEqual(*FString::Printf(TEXT("%s %% shows only with a number"), *Grade),
			PercentSign->GetVisibility() != ESlateVisibility::Collapsed, Cells[Index].bAvailable);
		TestEqual(*FString::Printf(TEXT("%s ▲ block reads ▲"), *Grade), UpMark->GetText().ToString(), FString(TEXT("\u25B2")));
		TestEqual(*FString::Printf(TEXT("%s ▲ shows only on raised grades"), *Grade),
			UpMark->GetVisibility() != ESlateVisibility::Collapsed, Cells[Index].bRaised);
	}
	const UTextBlock* Caption = FindText(TEXT("OddsCaption"));
	TestTrue(TEXT("Strip title reads 등급별 확률 without (%)"), Caption && Caption->GetText().ToString() == TEXT("등급별 확률"));
	return true;
}

#endif
