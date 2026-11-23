#include "Entity/Factory/BrickFactory.h"
#include "Global/CityMapRules.h"
#include "Manager/CityMapSubsystem.h"
#include "Engine/Engine.h"
#include "Engine/World.h"
#include "Misc/AutomationTest.h"
#include "UObject/UnrealType.h"

#if WITH_DEV_AUTOMATION_TESTS
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCityMapFactoryPlacementTest,
	"CGR.CityMap.FactoryCommittedFootprint",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)
bool FCityMapFactoryPlacementTest::RunTest(const FString& Parameters)
{
	UWorld* TestWorld = UWorld::CreateWorld(EWorldType::EditorPreview, false);
	if (!TestNotNull(TEXT("Test world"), TestWorld)) return false;
	if (GEngine) GEngine->CreateNewWorldContext(EWorldType::EditorPreview).SetCurrentWorld(TestWorld);
	ABrickFactory* Factory = TestWorld->SpawnActor<ABrickFactory>();
	if (TestNotNull(TEXT("Factory"), Factory))
	{
		FStructProperty* OffsetProperty = FindFProperty<FStructProperty>(ABrickFactory::StaticClass(), TEXT("PlacementFootprintOffset"));
		if (TestNotNull(TEXT("Footprint offset"), OffsetProperty))
		{
			*OffsetProperty->ContainerPtrToValuePtr<FVector2D>(Factory) = FVector2D(-680.f, 180.f);
			const FTransform Original(FRotator(0.f, 90.f, 0.f), FVector(4500.f, -2600.f, 10900.f));
			const FTransform Destination(FRotator(0.f, 180.f, 0.f), FVector(15000.f, 4200.f, 9700.f));
			Factory->SetActorTransform(Original);
			const FText Name = FText::FromString(TEXT("Test facility"));
			const FCityMapFactoryView Before = CityMapRules::MakeFactoryView(*Factory, Name);
			TestTrue(TEXT("Uses the offset reservation center, not the actor pivot"),
				Before.WorldCenter.Equals(FVector2D(4320.f, -3280.f), 0.01));
			TestTrue(TEXT("Preserves the supplied display name"), Before.Name.EqualTo(Name));
			TestEqual(TEXT("Reserved rectangle has four corners"), Before.WorldCorners.Num(), 4);
			if (Before.WorldCorners.Num() == 4)
			{
				const FVector2D Half = Factory->GetPlacementFootprintHalfExtent(false, true);
				TestTrue(TEXT("Quarter turn rotates the first local corner"),
					Before.WorldCorners[0].Equals(Before.WorldCenter + FVector2D(Half.Y, -Half.X), 0.01));
				TestTrue(TEXT("Reserved width matches placement rules"),
					FMath::IsNearlyEqual(FVector2D::Distance(Before.WorldCorners[0], Before.WorldCorners[1]), Half.X * 2.0, 0.01));
			}
			int32 Notifications = 0;
			const FDelegateHandle Changed = Factory->OnPlacementChanged.AddLambda([&Notifications]() { ++Notifications; });
			TestTrue(TEXT("Begin preview"), Factory->BeginRelocation());
			Factory->SetActorTransform(Destination);
			const FCityMapFactoryView Preview = CityMapRules::MakeFactoryView(*Factory, Name);
			TestTrue(TEXT("Preview retains all committed map corners"), Preview.WorldCorners == Before.WorldCorners);
			TestEqual(TEXT("Preview does not publish an unconfirmed placement"), Notifications, 0);
			Factory->FinishRelocation(false);
			TestTrue(TEXT("Cancel retains the original map footprint"),
				CityMapRules::MakeFactoryView(*Factory, Name).WorldCorners == Before.WorldCorners);
			TestTrue(TEXT("Begin confirmed move"), Factory->BeginRelocation());
			Factory->SetActorTransform(Destination);
			Factory->FinishRelocation(true, FName(TEXT("TestPlot")));
			const FCityMapFactoryView After = CityMapRules::MakeFactoryView(*Factory, Name);
			TestTrue(TEXT("Confirmation changes the map footprint"), After.WorldCorners != Before.WorldCorners);
			TestEqual(TEXT("Confirmation publishes the owning plot"), After.PlotId, FName(TEXT("TestPlot")));
			TestEqual(TEXT("Cancel and confirm notify map subscribers"), Notifications, 2);
			const FFactorySaveData Saved = Factory->GetFactoryData();
			Factory->SetActorTransform(Original);
			Factory->SetFactoryData(Saved);
			TestTrue(TEXT("Reload restores the confirmed map footprint"),
				CityMapRules::MakeFactoryView(*Factory, Name).WorldCorners == After.WorldCorners);
			TestEqual(TEXT("Reload notifies map subscribers"), Notifications, 3);
			Factory->OnPlacementChanged.Remove(Changed);
		}
	}
	if (GEngine) GEngine->DestroyWorldContext(TestWorld);
	TestWorld->DestroyWorld(false);
	return true;
}
#endif
