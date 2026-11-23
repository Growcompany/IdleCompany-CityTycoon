#include "Misc/AutomationTest.h"
#include "Utils/DisciplineIconPaths.h"
#include "Global/GlobalUtilFunctions.h"
#include "Engine/Texture2D.h"

#if WITH_DEV_AUTOMATION_TESTS
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCGRDisciplineIconPathsTest, "CGR.UI.DisciplineIcons.Paths",
	EAutomationTestFlags::ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FCGRDisciplineIconPathsTest::RunTest(const FString& Parameters)
{
	using DisciplineIconPaths::GetPath;
	for (int32 IconIndex = 0; IconIndex < 6; ++IconIndex)
	{
		const TCHAR* IconPath = GetPath(IconIndex, 6);
		if (!TestNotNull(TEXT("Each job has an icon"), IconPath)) { return false; }
		TestTrue(TEXT("All six jobs use employee-detail art"), FString(IconPath).Contains(TEXT("/EmployeeWindow/SkillIcons/T_EmployeeHomeSkill_")));
		for (int32 OtherIndex = 0; OtherIndex < IconIndex; ++OtherIndex)
		{
			TestNotEqual(TEXT("Different jobs keep different pictures"), FString(IconPath), FString(GetPath(OtherIndex, 6)));
		}
	}
	TestEqual(TEXT("Manufacturing design uses plan"), FString(GetPath(0, 3)), FString(GetPath(0, 6)));
	TestTrue(TEXT("Manufacturing process uses the product-picker gear"), FString(GetPath(1, 3)).EndsWith(TEXT("/T_MenuIcon_Gear.T_MenuIcon_Gear")));
	TestEqual(TEXT("Manufacturing quality uses QA"), FString(GetPath(2, 3)), FString(GetPath(5, 6)));
	TestNotEqual(TEXT("Manufacturing quality never uses the art palette"), FString(GetPath(2, 3)), FString(GetPath(2, 6)));
	for (int32 ProfileCount : {0, 3, 6, 7})
	{
		TestNull(TEXT("No job does not retain a previous picture"), GetPath(INDEX_NONE, ProfileCount));
		TestNull(TEXT("Out-of-range job is hidden"), GetPath(6, ProfileCount));
	}
	TestNull(TEXT("Manufacturing has only three fields"), GetPath(3, 3));
	TestNull(TEXT("Empty profile has no icon"), GetPath(0, 0));
	TestNull(TEXT("Invalid profile has no icon"), GetPath(0, 7));
	TestNotNull(TEXT("A short summary keeps its valid slots"), GetPath(4, 5));
	TestNull(TEXT("A short summary hides unused slots"), GetPath(5, 5));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCGRDisciplineIconAssetsTest, "CGR.UI.DisciplineIcons.Assets",
	EAutomationTestFlags::ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FCGRDisciplineIconAssetsTest::RunTest(const FString& Parameters)
{
	for (int32 IconIndex = 0; IconIndex < 6; ++IconIndex)
	{
		const UTexture2D* Icon = UGlobalUtilFunctions::GetDisciplineIcon(IconIndex, 6);
		if (!TestNotNull(TEXT("Shared job texture loads"), Icon)) { return false; }
		TestEqual(TEXT("Runtime getter uses the shared path"), Icon->GetPathName(), FString(DisciplineIconPaths::GetPath(IconIndex, 6)));
	}
	TestNotNull(TEXT("Product-picker gear loads"), UGlobalUtilFunctions::GetDisciplineIcon(1, 3));
	TestTrue(TEXT("Quality and QA load the identical asset"), UGlobalUtilFunctions::GetDisciplineIcon(2, 3) == UGlobalUtilFunctions::GetDisciplineIcon(5, 6));
	TestNull(TEXT("Invalid job cannot load a stale texture"), UGlobalUtilFunctions::GetDisciplineIcon(INDEX_NONE, 3));
	return true;
}
#endif
