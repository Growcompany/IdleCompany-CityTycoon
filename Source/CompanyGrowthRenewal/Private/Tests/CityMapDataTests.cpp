#if WITH_DEV_AUTOMATION_TESTS

#include "Engine/DataTable.h"
#include "Engine/Engine.h"
#include "Engine/GameInstance.h"
#include "Engine/World.h"
#include "Manager/TableManagerSubsystem.h"
#include "Misc/AutomationTest.h"
#include "Table/CityMapPlotRow.h"

namespace CityMapDataTests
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
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FCGRCityMapAuthoredPlotLookupTest,
	"CGR.CityMap.Data.AuthoredPlotLookup",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FCGRCityMapAuthoredPlotLookupTest::RunTest(const FString& Parameters)
{
	const UDataTable* PlotTable = LoadObject<UDataTable>(nullptr,
		TEXT("/Game/CompanyGrowth/Table/City/DT_CityMapPlot.DT_CityMapPlot"));
	if (!TestNotNull(TEXT("Saved DT_CityMapPlot asset exists"), PlotTable))
	{
		return false;
	}
	if (!TestTrue(TEXT("DT_CityMapPlot uses FCityMapPlotRow"),
		PlotTable->GetRowStruct() == FCityMapPlotRow::StaticStruct()))
	{
		return false;
	}

	// 새 게임 인스턴스로 실제 서브시스템 초기화 경로의 캐시를 읽는다.
	CityMapDataTests::FStandaloneGameInstance Fixture;
	if (!TestNotNull(TEXT("Fresh standalone game instance"), Fixture.Instance))
	{
		return false;
	}
	const UTableManagerSubsystem* Tables = Fixture.Instance->GetSubsystem<UTableManagerSubsystem>();
	if (!TestNotNull(TEXT("Initialized TableManager subsystem"), Tables))
	{
		return false;
	}
	const FCityMapPlotRow* Plot = Tables->GetCityMapPlot(TEXT("WPO_02_B"));
	if (!TestNotNull(TEXT("WPO_02_B is present in TableManager cache"), Plot))
	{
		return false;
	}

	TestEqual(TEXT("Authored plot label"), Plot->MapLabel.ToString(), FString(TEXT("2-B")));
	if (TestEqual(TEXT("Authored plot has one rectangle"), Plot->WorldRects.Num(), 1))
	{
		const FBox2D& Rect = Plot->WorldRects[0];
		TestTrue(TEXT("Authored rectangle matches surveyed WPO_02_B bounds within 1 cm"),
			FMath::IsNearlyEqual(Rect.Min.X, -17342.0, 1.0)
			&& FMath::IsNearlyEqual(Rect.Min.Y, -44618.0, 1.0)
			&& FMath::IsNearlyEqual(Rect.Max.X, -13382.0, 1.0)
			&& FMath::IsNearlyEqual(Rect.Max.Y, -40036.0, 1.0));
	}
	return true;
}

#endif
