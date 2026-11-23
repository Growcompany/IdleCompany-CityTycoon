#if WITH_DEV_AUTOMATION_TESTS

#include "Engine/Engine.h"
#include "Engine/GameInstance.h"
#include "Engine/World.h"
#include "Manager/TableManagerSubsystem.h"
#include "Misc/AutomationTest.h"
#include "Table/CityCompanyData.h"
#include "Table/CompanyInfoTable.h"

namespace CityCompanyIndustryLookTests
{
	struct FStandaloneGameInstance
	{
		UGameInstance* Instance = nullptr;
		UWorld* TestWorld = nullptr;

		FStandaloneGameInstance()
		{
			if (GEngine)
			{
				Instance = NewObject<UGameInstance>(GEngine);
				Instance->InitializeStandalone();
				TestWorld = Instance->GetWorld();
			}
		}

		~FStandaloneGameInstance()
		{
			if (Instance)
			{
				Instance->Shutdown();
			}
			if (TestWorld)
			{
				TestWorld->SetGameInstance(nullptr);
				if (GEngine)
				{
					GEngine->DestroyWorldContext(TestWorld);
				}
				TestWorld->DestroyWorld(false);
			}
		}
	};

	static const TCHAR* GlobalGlyph = TEXT("/Game/CompanyGrowth/UI/Textures/Industry/T_IndustryGlyph_Global.T_IndustryGlyph_Global");
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FCGRCityCompanyIndustryLookTest,
	"CGR.CityCompany.IndustryLook",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FCGRCityCompanyIndustryLookTest::RunTest(const FString& Parameters)
{
	using namespace CityCompanyIndustryLookTests;
	FStandaloneGameInstance Fixture;
	const UTableManagerSubsystem* Tables = Fixture.Instance ? Fixture.Instance->GetSubsystem<UTableManagerSubsystem>() : nullptr;
	if (!TestNotNull(TEXT("Initialized TableManager subsystem"), Tables)) return false;

	FCityCompanyData Single;
	Single.Industry = ECompanyType::IT;
	bool bInfoOk = false;
	const FCompanyInfoTable Info = Tables->GetCompanyInfo(ECompanyType::IT, bInfoOk);
	FCityCompanyIndustryLook Look;
	if (TestTrue(TEXT("single-industry company resolves"), Tables->GetCityCompanyIndustryLook(Single, Look)) && bInfoOk)
	{
		TestEqual(TEXT("single-industry name = DT_CompanyInfo"), Look.Name.ToString(), Info.DisplayName.ToString());
		TestTrue(TEXT("single-industry accent = DT_CompanyInfo"), Look.Accent.Equals(Info.AccentColor));
		TestTrue(TEXT("single-industry glyph = DT_CompanyInfo"), Look.Glyph.ToSoftObjectPath() == Info.GlyphIcon.ToSoftObjectPath());
	}

	FCityCompanyData Group;
	Group.Industry = ECompanyType::None;
	Group.IndustryLabelKR = TEXT("글로벌 종합");
	Group.IndustryGlyph = TSoftObjectPtr<UTexture2D>(FSoftObjectPath(GlobalGlyph));
	Group.BrandColor = FLinearColor(0.03f, 0.55f, 0.30f);
	if (TestTrue(TEXT("group resolves from its own row"), Tables->GetCityCompanyIndustryLook(Group, Look)))
	{
		TestEqual(TEXT("group name = IndustryLabelKR"), Look.Name.ToString(), FString(TEXT("글로벌 종합")));
		TestTrue(TEXT("group accent = BrandColor"), Look.Accent.Equals(Group.BrandColor));
		TestEqual(TEXT("group glyph = IndustryGlyph"), Look.Glyph.ToSoftObjectPath().ToString(), FString(GlobalGlyph));
	}

	FCityCompanyData Unknown;
	Unknown.Industry = ECompanyType::None;
	TestFalse(TEXT("no industry and no label resolves to nothing"), Tables->GetCityCompanyIndustryLook(Unknown, Look));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FCGRCityPlotOrderGroupCompanyTest,
	"CGR.CityPlot.Order.GroupCompany",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FCGRCityPlotOrderGroupCompanyTest::RunTest(const FString& Parameters)
{
	using namespace CityCompanyIndustryLookTests;
	FStandaloneGameInstance Fixture;
	const UTableManagerSubsystem* Tables = Fixture.Instance ? Fixture.Instance->GetSubsystem<UTableManagerSubsystem>() : nullptr;
	if (!TestNotNull(TEXT("Initialized TableManager subsystem"), Tables)) return false;

	FCityCompanyData Group;
	if (!TestTrue(TEXT("company 34 exists"), Tables->GetCityCompanyData(34, Group))) return false;
	TestEqual(TEXT("company 34 name"), Group.NameKR, FString(TEXT("에온 그룹")));
	TestTrue(TEXT("company 34 belongs to no single industry"), Group.Industry == ECompanyType::None);
	TestTrue(TEXT("company 34 shows the industry glyph instead of an old logo"), Group.CompanyIcon.IsNull());
	FCityCompanyIndustryLook Look;
	if (TestTrue(TEXT("company 34 industry look resolves"), Tables->GetCityCompanyIndustryLook(Group, Look)))
	{
		TestEqual(TEXT("company 34 industry label"), Look.Name.ToString(), FString(TEXT("글로벌 종합")));
		TestEqual(TEXT("company 34 glyph"), Look.Glyph.ToSoftObjectPath().ToString(), FString(GlobalGlyph));
		TestNotNull(TEXT("company 34 glyph loads"), Look.Glyph.LoadSynchronous());
	}
	return true;
}

#endif
