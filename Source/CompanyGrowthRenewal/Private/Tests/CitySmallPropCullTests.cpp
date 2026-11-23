#include "Entity/Ambient/CitySmallPropCullSubsystem.h"

#include "Engine/StaticMesh.h"
#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS
namespace CitySmallPropCullTests
{
struct FClassifyCase
{
	const TCHAR* Path;
	bool bExpected;
};
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCGRCitySmallPropClassifyTest, "CGR.City.SmallPropCull.Classify",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FCGRCitySmallPropClassifyTest::RunTest(const FString& Parameters)
{
	const UCitySmallPropCullSubsystem* Rules = GetDefault<UCitySmallPropCullSubsystem>();
	auto Load = [](const TCHAR* Path) { return LoadObject<UStaticMesh>(nullptr, Path); };

	using CitySmallPropCullTests::FClassifyCase;
	const FClassifyCase Cases[] = {
		{ TEXT("/Game/City_Pack/Meshes/SM_Park_Bench.SM_Park_Bench"), true },
		{ TEXT("/Game/City_Pack/Meshes/SM_Rubbish_Bin.SM_Rubbish_Bin"), true },
		{ TEXT("/Game/City_Pack/Meshes/Vehicles/SM_Taxi.SM_Taxi"), true },
		{ TEXT("/Game/City_Pack/Meshes/SM_Street_Lamp.SM_Street_Lamp"), false },
		{ TEXT("/Game/City_Pack/Meshes/SM_Park_Wall.SM_Park_Wall"), false },
		{ TEXT("/Game/City_Pack/Meshes/Road-Sidewalk_Pieces/SM_Sidewalk_Flat.SM_Sidewalk_Flat"), false },
		{ TEXT("/Game/City_Pack/Meshes/Buildings/Hospital_Pieces/SM_Hospital_Standard_Wall.SM_Hospital_Standard_Wall"), false },
	};
	for (const FClassifyCase& Case : Cases)
	{
		const UStaticMesh* Mesh = Load(Case.Path);
		if (!TestNotNull(*FString::Printf(TEXT("mesh loads: %s"), Case.Path), Mesh))
		{
			continue;
		}
		TestEqual(*FString::Printf(TEXT("small prop classification: %s"), Case.Path), Rules->IsSmallProp(Mesh), Case.bExpected);
	}

	const UStaticMesh* Crane = Load(TEXT("/Game/City_Pack/Meshes/SM_Crane.SM_Crane"));
	if (TestNotNull(TEXT("crane loads"), Crane))
	{
		TestFalse(TEXT("large props in the prop folder stay visible"), Rules->IsSmallProp(Crane));
	}
	TestFalse(TEXT("null mesh is not a prop"), Rules->IsSmallProp(nullptr));
	return true;
}
#endif
