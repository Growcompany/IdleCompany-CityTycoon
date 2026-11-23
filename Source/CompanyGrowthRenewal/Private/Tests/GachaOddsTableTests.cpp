#include "Misc/AutomationTest.h"
#include "Engine/DataTable.h"
#include "Engine/GameInstance.h"
#include "Manager/TableManagerSubsystem.h"
#include "Table/GachaOddsTable.h"
#include "Tests/GachaOddsTestTables.h"
#include "UObject/StrongObjectPtr.h"

#if WITH_DEV_AUTOMATION_TESTS

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FCGRGachaOddsTablesLoadedTest,
	"CGR.GachaOdds.TablesLoaded",
	EAutomationTestFlags::ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FCGRGachaOddsTablesLoadedTest::RunTest(const FString& Parameters)
{
	const TStrongObjectPtr<UTableManagerSubsystem> Tables = GachaOddsTestTables::MakeOddsTables();

	const FName OddsRows[] = {
		TEXT("Recruit_Normal_HR0"), TEXT("Recruit_Normal_HR10"), TEXT("Recruit_Normal_HR20"),
		TEXT("Recruit_Normal_HR30"), TEXT("Recruit_Normal_HR50"),
		GachaOddsRows::RecruitAdvanced, GachaOddsRows::RecruitPremium,
		GachaOddsRows::TraitNormal, GachaOddsRows::TraitAdvanced,
		GachaOddsRows::SkinNormal, GachaOddsRows::SkinAdvanced,
		GachaOddsRows::PotentialMain, GachaOddsRows::PotentialAdditional };
	for (const FName& RowId : OddsRows)
	{
		const FGachaRarityOddsRow* Row = Tables->FindGachaRarityOdds(RowId);
		if (!TestNotNull(*FString::Printf(TEXT("%s 행 존재"), *RowId.ToString()), Row))
		{
			continue;
		}
		TestEqual(*FString::Printf(TEXT("%s 합계 100%%"), *RowId.ToString()), Row->GetSum(), 100.f, 0.01f);
		TestEqual(*FString::Printf(TEXT("%s 신화 0"), *RowId.ToString()), Row->GetPercent(ELootBoxRarity::Mythic), 0.f, 0.0001f);
	}

	const TArray<const FGachaRarityOddsRow*> Anchors = Tables->GetRecruitNormalAnchors();
	const int32 ExpectedAnchors[] = { 0, 10, 20, 30, 50 };
	if (TestEqual(TEXT("채용 일반 앵커 5개"), Anchors.Num(), static_cast<int32>(UE_ARRAY_COUNT(ExpectedAnchors))))
	{
		for (int32 Index = 0; Index < Anchors.Num(); ++Index)
		{
			TestEqual(*FString::Printf(TEXT("앵커 %d 번째 HR"), Index), Anchors[Index]->HRAnchor, ExpectedAnchors[Index]);
		}
	}
	for (const FGachaRarityOddsRow* Anchor : Anchors)
	{
		TestEqual(*FString::Printf(TEXT("채용 일반 HR%d 레전드 없음"), Anchor->HRAnchor), Anchor->Legendary, 0.f, 0.0001f);
	}

	const FName PityRows[] = {
		GachaOddsRows::PityRecruitAdvanced, GachaOddsRows::PityRecruitPremium,
		GachaOddsRows::PityTrait, GachaOddsRows::PitySkin };
	for (const FName& RowId : PityRows)
	{
		const FGachaPityRuleRow* Rule = Tables->FindGachaPityRule(RowId);
		if (!TestNotNull(*FString::Printf(TEXT("천장 %s 행 존재"), *RowId.ToString()), Rule))
		{
			continue;
		}
		TestTrue(*FString::Printf(TEXT("천장 %s SoftPityStart < HardPity"), *RowId.ToString()), Rule->SoftPityStart < Rule->HardPity);
	}

	if (const FGachaPityRuleRow* Trait = Tables->FindGachaPityRule(GachaOddsRows::PityTrait))
	{
		TestEqual(TEXT("특성 레전드 확정 200회"), Trait->GrandPity, 200);
	}
	if (const FGachaPityRuleRow* Skin = Tables->FindGachaPityRule(GachaOddsRows::PitySkin))
	{
		TestEqual(TEXT("스킨 레전드 확정 200회"), Skin->GrandPity, 200);
	}
	if (const FGachaPityRuleRow* Premium = Tables->FindGachaPityRule(GachaOddsRows::PityRecruitPremium))
	{
		// 채용 마일리지는 상점 통화로만 쓴다 ― 직원 교환가가 다시 생기면 교환 경로와 서버 지출 규칙을 함께 설계할 것
		TestEqual(TEXT("프리미엄 채용 마일리지 교환가 없음"), Premium->MileageLegendaryCost, 0);
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FCGRGachaOddsMissingRowIsLoudTest,
	"CGR.GachaOdds.MissingRowIsLoud",
	EAutomationTestFlags::ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FCGRGachaOddsMissingRowIsLoudTest::RunTest(const FString& Parameters)
{
	const TStrongObjectPtr<UTableManagerSubsystem> Tables = GachaOddsTestTables::MakeOddsTables();

	// 행 누락은 오류(뽑기 실패)가 아니라 Warning 한 줄 + nullptr 로 드러나야 한다
	AddExpectedMessagePlain(TEXT("[GachaOdds] 확률 행 없음: NoSuchRow"), ELogVerbosity::Warning, EAutomationExpectedMessageFlags::Contains, 1);
	AddExpectedMessagePlain(TEXT("[GachaOdds] 천장 행 없음: NoSuchRow"), ELogVerbosity::Warning, EAutomationExpectedMessageFlags::Contains, 1);
	TestNull(TEXT("없는 확률 행 = nullptr"), Tables->FindGachaRarityOdds(TEXT("NoSuchRow")));
	TestNull(TEXT("없는 천장 행 = nullptr"), Tables->FindGachaPityRule(TEXT("NoSuchRow")));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FCGRGachaOddsInvalidRowDroppedTest,
	"CGR.GachaOdds.InvalidRowDropped",
	EAutomationTestFlags::ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FCGRGachaOddsInvalidRowDroppedTest::RunTest(const FString& Parameters)
{
	UDataTable* OddsFixture = NewObject<UDataTable>();
	OddsFixture->RowStruct = FGachaRarityOddsRow::StaticStruct();
	FGachaRarityOddsRow BadSum;
	BadSum.Common = 60.f; BadSum.Unusual = 25.f; BadSum.Rare = 10.f; BadSum.Epic = 2.f;
	OddsFixture->AddRow(TEXT("Bad_Sum"), BadSum);
	FGachaRarityOddsRow BadAnchor;
	BadAnchor.Common = 100.f;
	OddsFixture->AddRow(TEXT("Recruit_Normal_HR0"), BadAnchor);
	FGachaRarityOddsRow Valid;
	Valid.Common = 55.f; Valid.Unusual = 28.f; Valid.Rare = 13.f; Valid.Epic = 3.5f; Valid.Legendary = 0.5f;
	OddsFixture->AddRow(GachaOddsRows::TraitNormal, Valid);

	UDataTable* PityFixture = NewObject<UDataTable>();
	PityFixture->RowStruct = FGachaPityRuleRow::StaticStruct();
	FGachaPityRuleRow BadPity;
	BadPity.SoftPityStart = 80;
	BadPity.HardPity = 80;
	PityFixture->AddRow(TEXT("Bad_Pity"), BadPity);

	// 검증 실패 행마다 Warning 1줄, 그 결과 비게 된 필수 행 점검 Warning 이 이어진다
	AddExpectedMessagePlain(TEXT("Bad_Sum 확률 합계"), ELogVerbosity::Warning, EAutomationExpectedMessageFlags::Contains, 1);
	AddExpectedMessagePlain(TEXT("Recruit_Normal_HR0 HRAnchor=-1"), ELogVerbosity::Warning, EAutomationExpectedMessageFlags::Contains, 1);
	AddExpectedMessagePlain(TEXT("Bad_Pity 천장 SoftPityStart"), ELogVerbosity::Warning, EAutomationExpectedMessageFlags::Contains, 1);
	AddExpectedMessagePlain(TEXT("[GachaOdds] 필수 확률 행"), ELogVerbosity::Warning, EAutomationExpectedMessageFlags::Contains, 7);
	AddExpectedMessagePlain(TEXT("채용 일반 확률표가 비어"), ELogVerbosity::Warning, EAutomationExpectedMessageFlags::Contains, 1);
	AddExpectedMessagePlain(TEXT("[GachaOdds] 필수 천장 행"), ELogVerbosity::Warning, EAutomationExpectedMessageFlags::Contains, 4);
	AddExpectedMessagePlain(TEXT("[GachaOdds] 확률 행 없음: Bad_Sum"), ELogVerbosity::Warning, EAutomationExpectedMessageFlags::Contains, 1);
	AddExpectedMessagePlain(TEXT("[GachaOdds] 확률 행 없음: Recruit_Normal_HR0"), ELogVerbosity::Warning, EAutomationExpectedMessageFlags::Contains, 1);
	AddExpectedMessagePlain(TEXT("[GachaOdds] 천장 행 없음: Bad_Pity"), ELogVerbosity::Warning, EAutomationExpectedMessageFlags::Contains, 1);

	const TStrongObjectPtr<UTableManagerSubsystem> Tables(NewObject<UTableManagerSubsystem>(NewObject<UGameInstance>()));
	FGachaOddsTableTestAccessor::InitializeWithFixtures(*Tables, OddsFixture, PityFixture);

	TestNull(TEXT("합계 97 행은 버림"), Tables->FindGachaRarityOdds(TEXT("Bad_Sum")));
	TestNull(TEXT("HRAnchor 규칙 위반 행은 버림"), Tables->FindGachaRarityOdds(TEXT("Recruit_Normal_HR0")));
	TestEqual(TEXT("버린 앵커는 앵커 목록에도 없음"), Tables->GetRecruitNormalAnchors().Num(), 0);
	TestNull(TEXT("Soft >= Hard 천장 행은 버림"), Tables->FindGachaPityRule(TEXT("Bad_Pity")));
	TestNotNull(TEXT("정상 행은 남음"), Tables->FindGachaRarityOdds(GachaOddsRows::TraitNormal));
	return true;
}

#endif
