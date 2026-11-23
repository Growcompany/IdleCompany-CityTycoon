#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Data/TierLayout.h"
#include "Engine/DataTable.h"
#include "Enum/CompanyType.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Serialization/Csv/CsvParser.h"
#include "Table/CompanyInfoTable.h"
#include "Table/TierRankTitleTable.h"

// 익명 ns 금지 — 유니티 TU 병합 시 재정의 충돌
namespace TierRankTitleTableTests
{
	static const TCHAR* TitleTablePath = TEXT("/Game/CompanyGrowth/Table/UI/DT_TierRankTitle.DT_TierRankTitle");
	static const TCHAR* CompanyInfoPath = TEXT("/Game/CompanyGrowth/Table/Company/DT_CompanyInfo.DT_CompanyInfo");

	// 머리줄 이름 → 열 번호. 없으면 INDEX_NONE
	static int32 ColumnOf(const TArray<const TCHAR*>& Header, const TCHAR* Name)
	{
		for (int32 Column = 0; Column < Header.Num(); ++Column)
		{
			if (FCString::Stricmp(Header[Column], Name) == 0)
			{
				return Column;
			}
		}
		return INDEX_NONE;
	}

	static bool LoadCsv(FAutomationTestBase& Test, const TCHAR* RelativePath, FString& OutText)
	{
		return Test.TestTrue(FString::Printf(TEXT("%s 를 읽는다"), RelativePath),
			FFileHelper::LoadFileToString(OutText, *(FPaths::ProjectDir() / RelativePath)));
	}
}

// 출시 업종(DT_CompanyInfo.bAvailableAtLaunch) × 티어 1..MaxTier 마다 칭호가 정확히 하나 ― 행이 없으면 사무실 TV 승급 방송이 빠진다
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FTierRankTitleCsvCoversLaunchIndustriesTest, "CGR.Office.TierRankTitle.CsvCoversLaunchIndustries",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FTierRankTitleCsvCoversLaunchIndustriesTest::RunTest(const FString& Parameters)
{
	using namespace TierRankTitleTableTests;

	FString CompanyText, TitleText;
	if (!LoadCsv(*this, TEXT("DataImport/DT_CompanyInfo_Import.csv"), CompanyText)
		|| !LoadCsv(*this, TEXT("DataImport/DT_TierRankTitle_Import.csv"), TitleText))
	{
		return false;
	}

	const FCsvParser CompanyParser(CompanyText);
	const FCsvParser::FRows& CompanyRows = CompanyParser.GetRows();
	if (!TestTrue(TEXT("DT_CompanyInfo CSV 에 행이 있다"), CompanyRows.Num() > 1))
	{
		return false;
	}
	const int32 TypeColumn = ColumnOf(CompanyRows[0], TEXT("CompanyType"));
	const int32 LaunchColumn = ColumnOf(CompanyRows[0], TEXT("bAvailableAtLaunch"));
	if (!TestTrue(TEXT("CompanyType · bAvailableAtLaunch 열"), TypeColumn != INDEX_NONE && LaunchColumn != INDEX_NONE))
	{
		return false;
	}
	TArray<ECompanyType> LaunchIndustries;
	for (int32 RowIndex = 1; RowIndex < CompanyRows.Num(); ++RowIndex)
	{
		const TArray<const TCHAR*>& Row = CompanyRows[RowIndex];
		if (Row.Num() > FMath::Max(TypeColumn, LaunchColumn) && FCString::Stricmp(Row[LaunchColumn], TEXT("True")) == 0)
		{
			LaunchIndustries.Add(StringToCompanyType(FString(Row[TypeColumn]).TrimStartAndEnd()));
		}
	}
	TestTrue(TEXT("출시 업종이 있고 전부 알려진 업종이다"),
		LaunchIndustries.Num() > 0 && !LaunchIndustries.Contains(ECompanyType::None));

	const FCsvParser TitleParser(TitleText);
	const FCsvParser::FRows& TitleRows = TitleParser.GetRows();
	if (!TestTrue(TEXT("DT_TierRankTitle CSV 에 행이 있다"), TitleRows.Num() > 1))
	{
		return false;
	}
	const int32 IndustryColumn = ColumnOf(TitleRows[0], TEXT("Industry"));
	const int32 TierColumn = ColumnOf(TitleRows[0], TEXT("Tier"));
	const int32 TitleColumn = ColumnOf(TitleRows[0], TEXT("Title"));
	if (!TestTrue(TEXT("Industry · Tier · Title 열"), IndustryColumn != INDEX_NONE && TierColumn != INDEX_NONE && TitleColumn != INDEX_NONE))
	{
		return false;
	}
	TMap<TPair<ECompanyType, int32>, FString> Titles;
	for (int32 RowIndex = 1; RowIndex < TitleRows.Num(); ++RowIndex)
	{
		const TArray<const TCHAR*>& Row = TitleRows[RowIndex];
		if (Row.Num() <= FMath::Max3(IndustryColumn, TierColumn, TitleColumn))
		{
			continue;
		}
		const FString IndustryName = FString(Row[IndustryColumn]).TrimStartAndEnd();
		const ECompanyType Industry = StringToCompanyType(IndustryName);
		TestTrue(FString::Printf(TEXT("%s 행의 업종 %s 를 해석한다"), Row[0], *IndustryName), Industry != ECompanyType::None);
		const TPair<ECompanyType, int32> Key(Industry, FCString::Atoi(Row[TierColumn]));
		TestFalse(FString::Printf(TEXT("%s · T%d 칭호는 하나뿐이다"), *IndustryName, Key.Value), Titles.Contains(Key));
		Titles.Add(Key, FString(Row[TitleColumn]).TrimStartAndEnd());
	}

	for (const ECompanyType Industry : LaunchIndustries)
	{
		for (int32 Tier = 1; Tier <= FTierLayout::MaxTier(); ++Tier)
		{
			const FString* Title = Titles.Find(TPair<ECompanyType, int32>(Industry, Tier));
			TestTrue(FString::Printf(TEXT("%s · T%d 칭호가 있다"), *UEnum::GetValueAsString(Industry), Tier),
				Title != nullptr && !Title->IsEmpty());
		}
	}
	return true;
}

// 런타임 조회(TableManagerSubsystem::GetTierRankTitle = StringToCompanyType(Industry) · Tier 일치)와 같은 규칙으로 에셋을 읽는다 ― 재임포트 누락을 잡는다
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FTierRankTitleAssetCoversLaunchIndustriesTest, "CGR.Office.TierRankTitle.AssetCoversLaunchIndustries",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FTierRankTitleAssetCoversLaunchIndustriesTest::RunTest(const FString& Parameters)
{
	using namespace TierRankTitleTableTests;

	const UDataTable* Titles = LoadObject<UDataTable>(nullptr, TitleTablePath);
	const UDataTable* Companies = LoadObject<UDataTable>(nullptr, CompanyInfoPath);
	if (!TestNotNull(TEXT("DT_TierRankTitle 에셋"), Titles) || !TestNotNull(TEXT("DT_CompanyInfo 에셋"), Companies)
		|| !TestTrue(TEXT("행 구조"), Titles->GetRowStruct() == FTierRankTitleRow::StaticStruct()
			&& Companies->GetRowStruct() == FCompanyInfoTable::StaticStruct()))
	{
		return false;
	}

	TArray<ECompanyType> LaunchIndustries;
	Companies->ForeachRow<FCompanyInfoTable>(TEXT("TierRankTitleTableTests"),
		[&LaunchIndustries](const FName& RowName, const FCompanyInfoTable& Row)
		{
			if (Row.bAvailableAtLaunch && Row.CompanyType != ECompanyType::None)
			{
				LaunchIndustries.Add(Row.CompanyType);
			}
		});
	TestTrue(TEXT("출시 업종이 있다"), LaunchIndustries.Num() > 0);

	TMap<TPair<ECompanyType, int32>, int32> Counts;
	TMap<TPair<ECompanyType, int32>, bool> HasText;
	Titles->ForeachRow<FTierRankTitleRow>(TEXT("TierRankTitleTableTests"),
		[&Counts, &HasText](const FName& RowName, const FTierRankTitleRow& Row)
		{
			const TPair<ECompanyType, int32> Key(StringToCompanyType(Row.Industry), Row.Tier);
			++Counts.FindOrAdd(Key);
			HasText.FindOrAdd(Key) |= !Row.Title.IsEmpty();
		});

	for (const ECompanyType Industry : LaunchIndustries)
	{
		for (int32 Tier = 1; Tier <= FTierLayout::MaxTier(); ++Tier)
		{
			const TPair<ECompanyType, int32> Key(Industry, Tier);
			const int32* Count = Counts.Find(Key);
			const bool* bText = HasText.Find(Key);
			TestTrue(FString::Printf(TEXT("%s · T%d 칭호 행이 하나이고 문구가 있다"), *UEnum::GetValueAsString(Industry), Tier),
				Count != nullptr && *Count == 1 && bText != nullptr && *bText);
		}
	}
	return true;
}

#endif
