#include "Misc/AutomationTest.h"
#include "Entity/OverseasDiorama/DioramaModules.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Components/InstancedStaticMeshComponent.h"
#include "Engine/Engine.h"
#include "Engine/StaticMesh.h"
#include "Engine/TextureRenderTarget2D.h"
#include "Engine/World.h"
#include "Entity/OverseasDiorama/OverseasDioramaStage.h"
#include "Materials/Material.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "ProceduralMeshComponent.h"
#include "Tests/OverseasDioramaTestSpecs.h"

namespace
{
	constexpr double kDioPortTestTolerance = 1e-6;

	FOverseasDioramaSpec DioPortTestSpec(bool bFactory, bool bMine, bool bPort)
	{
		FOverseasDioramaSpec Spec;
		Spec.Country = ECountryType::Korea;
		if (bFactory)
		{
			Spec.Factory.bPresent = true;
			Spec.Factory.Industry = ECompanyType::Electronics;
			Spec.Factory.Slots = { EDioramaSlotState::Empty, EDioramaSlotState::Empty, EDioramaSlotState::Empty };
		}
		if (bMine)
		{
			FDioramaMineUnit Unit;
			Unit.Resource = EResourceType::IronOre;
			Unit.State = EDioramaSlotState::Running;
			Unit.Fill01 = 0.4f;
			Spec.Mine.bPresent = true;
			Spec.Mine.Units.Add(Unit);
		}
		if (bPort)
		{
			Spec.Port.bPresent = true;
			Spec.Port.CraneCount = (bFactory || bMine) ? 2 : 3;
		}
		return Spec;
	}

	const FDioramaLayoutItem* DioPortTestFind(const TArray<FDioramaLayoutItem>& Items, EDioramaModule Module)
	{
		return Items.FindByPredicate([Module](const FDioramaLayoutItem& Item) { return Item.Module == Module; });
	}

	int32 DioPortTestCountRigs(const FDioramaModuleBuild& Build, EDioramaRigKind Kind)
	{
		int32 Count = 0;
		for (const FDioramaRigDesc& Rig : Build.Rigs)
		{
			if (Rig.Kind == Kind)
			{
				++Count;
			}
		}
		return Count;
	}

	int32 DioPortTestBucketTriangles(const FDioramaGeometry& G, uint32 RGB)
	{
		const FDioramaMeshBucket* Bucket = G.GetBuckets().Find(DioramaModules::Hex(RGB).ToPackedARGB());
		return Bucket ? Bucket->Triangles.Num() / 3 : 0;
	}

	int32 DioPortTestHedgeTriangles(const FOverseasDioramaSpec& Spec)
	{
		FDioramaGeometry Tile;
		DioramaModules::BuildTile(DioramaModules::Layout(Spec, true), Tile);
		return DioPortTestBucketTriangles(Tile, DioramaPalette::Hedge);
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FOverseasModulePortCranesTest, "CGR.Overseas.Module.PortCranes",
	EAutomationTestFlags::ApplicationContextMask | EAutomationTestFlags::ProductFilter)
bool FOverseasModulePortCranesTest::RunTest(const FString& Parameters)
{
	FDioramaPortSpec Spec;
	Spec.bPresent = true;

	Spec.CraneCount = 3;
	FDioramaModuleBuild ThreeCranes;
	DioramaModules::BuildPort(Spec, false, ThreeCranes);
	TestEqual(TEXT("3 cranes -> 3 trolleys"), DioPortTestCountRigs(ThreeCranes, EDioramaRigKind::CraneTrolley), 3);

	Spec.CraneCount = 2;
	FDioramaModuleBuild TwoCranes;
	DioramaModules::BuildPort(Spec, false, TwoCranes);
	TestEqual(TEXT("2 cranes -> 2 trolleys"), DioPortTestCountRigs(TwoCranes, EDioramaRigKind::CraneTrolley), 2);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FOverseasPortEmptyWarehouseTest, "CGR.Overseas.Port.EmptyWarehouse",
	EAutomationTestFlags::ApplicationContextMask | EAutomationTestFlags::ProductFilter)
bool FOverseasPortEmptyWarehouseTest::RunTest(const FString& Parameters)
{
	FDioramaPortSpec Spec;
	Spec.bPresent = true;
	Spec.CraneCount = 3;
	FDioramaModuleBuild Build;
	DioramaModules::BuildPort(Spec, false, Build);
	int32 Count = 0;
	for (const FDioramaCargoStack& Stack : Build.CargoStacks) { Count += Stack.Tiers; }
	TestEqual(TEXT("empty warehouse leaves the quay empty"), Count, 0);
	Spec.WarehouseQuantity = MAX_int64;
	for (const int32 Cranes : { 1, 2, 3, 6 })
	{
		Spec.CraneCount = Cranes;
		DioramaModules::BuildPort(Spec, false, Build);
		for (const FDioramaCargoStack& Stack : Build.CargoStacks)
		{
			TestTrue(TEXT("stock stays below crane clearance"), Stack.Tiers <= 3);
			TestTrue(TEXT("every stack has a reachable crane"), Stack.CraneIndex >= 0 && Stack.CraneIndex < Cranes);
			for (const FDioramaCargoStack& Other : Build.CargoStacks)
			{
				if (Stack.CraneIndex != Other.CraneIndex)
				{
					TestTrue(TEXT("neighboring cargo lanes do not overlap"), FMath::Abs(Stack.BaseUE.Y - Other.BaseUE.Y) >= 300.0);
				}
			}
		}
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FOverseasStagePortCityAssetsTest, "CGR.Overseas.Stage.PortCityAssets",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)
bool FOverseasStagePortCityAssetsTest::RunTest(const FString& Parameters)
{
	UWorld* TestWorld = UWorld::CreateWorld(EWorldType::EditorPreview, false);
	if (!TestNotNull(TEXT("preview world"), TestWorld)) { return false; }
	if (GEngine) { GEngine->CreateNewWorldContext(EWorldType::EditorPreview).SetCurrentWorld(TestWorld); }
	AOverseasDioramaStage* Stage = TestWorld->SpawnActor<AOverseasDioramaStage>(
		FVector(0.0, 0.0, 250000.0), FRotator::ZeroRotator);
	if (TestNotNull(TEXT("stage"), Stage))
	{
		int32 LiveComponentCount = 0;
		TWeakObjectPtr<UStaticMeshComponent> PreviousShip;
		TWeakObjectPtr<UMaterialInterface> PreviousShipMaterial;
		for (const bool bMiniature : { false, true, false })
		{
			FOverseasDioramaSpec StockedPort = OverseasDioramaTestSpecs::UsaPortOnly();
			StockedPort.Port.WarehouseQuantity = 1000;
			Stage->BuildFor(StockedPort, bMiniature);
			TestFalse(TEXT("rebuild removes previous ship"), PreviousShip.IsValid());
			const UMaterialInterface* TileMaterial = Stage->GetTileMesh()->GetMaterial(0);
			const auto CheckPortMaterials = [this, TileMaterial](const UStaticMeshComponent* MeshComponent)
			{
				for (int32 MaterialIndex = 0; MaterialIndex < MeshComponent->GetNumMaterials(); ++MaterialIndex)
				{
					const UMaterialInstanceDynamic* Material = Cast<UMaterialInstanceDynamic>(MeshComponent->GetMaterial(MaterialIndex));
					TestTrue(TEXT("every port slot uses the surrounding toon material"),
						Material && TileMaterial && Material->GetMaterial() == TileMaterial->GetMaterial());
					TestTrue(TEXT("port surfaces do not pick up isolated metallic highlights"),
						Material && Material->GetShadingModels().HasShadingModel(MSM_Unlit));
					float PortSoftness = 0.f;
					float TileSoftness = 0.f;
					TestTrue(TEXT("cargo detail shading does not alter surrounding tile shading"),
						Material && TileMaterial &&
						Material->GetScalarParameterValue(FMaterialParameterInfo(TEXT("ShadowSoftness")), PortSoftness) &&
						TileMaterial->GetScalarParameterValue(FMaterialParameterInfo(TEXT("ShadowSoftness")), TileSoftness) &&
						PortSoftness > TileSoftness);
				}
			};
			TArray<UStaticMeshComponent*> MeshComponents;
			Stage->GetComponents(MeshComponents);
			UStaticMeshComponent* Ship = nullptr;
			int32 ShipCount = 0;
			TArray<UInstancedStaticMeshComponent*> CargoGroups;
			for (UStaticMeshComponent* MeshComponent : MeshComponents)
			{
				const UStaticMesh* Asset = MeshComponent->GetStaticMesh();
				if (!Asset) { continue; }
				if (Asset->GetPathName() == TEXT("/Game/City_Pack/Meshes/Vehicles/SM_Cargo_Ship.SM_Cargo_Ship"))
				{
					Ship = MeshComponent;
					++ShipCount;
					CheckPortMaterials(MeshComponent);
					for (int32 MaterialIndex = 0; MaterialIndex < Asset->GetStaticMaterials().Num(); ++MaterialIndex)
					{
						FLinearColor SourceTint;
						FLinearColor AppliedTint;
						const UMaterialInterface* SourceMaterial = Asset->GetMaterial(MaterialIndex);
						const UMaterialInterface* AppliedMaterial = MeshComponent->GetMaterial(MaterialIndex);
						TestTrue(TEXT("ship slots preserve their original palette"),
							SourceMaterial && AppliedMaterial &&
							SourceMaterial->GetVectorParameterValue(FMaterialParameterInfo(TEXT("Tint")), SourceTint) &&
							AppliedMaterial->GetVectorParameterValue(FMaterialParameterInfo(TEXT("TintColor")), AppliedTint) &&
							AppliedTint.Equals(SourceTint, 0.01f));
					}
				}
				if (Asset->GetPathName() == TEXT("/Game/City_Pack/Meshes/SM_Cargo_Container.SM_Cargo_Container"))
				{
					UInstancedStaticMeshComponent* Instances = Cast<UInstancedStaticMeshComponent>(MeshComponent);
					if (TestNotNull(TEXT("cargo uses instancing"), Instances)) { CargoGroups.Add(Instances); }
					CheckPortMaterials(MeshComponent);
					const UMaterialInterface* CargoMaterial = MeshComponent->GetMaterial(0);
					TestTrue(TEXT("cargo shader supports instanced static meshes"),
						CargoMaterial && CargoMaterial->GetMaterial() && CargoMaterial->GetMaterial()->bUsedWithInstancedStaticMeshes);
				}
			}
			TestEqual(TEXT("one original city ship"), ShipCount, 1);
			int32 YardCargo = 0;
			int32 DeckCargo = 0;
			for (UInstancedStaticMeshComponent* Group : CargoGroups)
			{
				const bool bOnShip = Ship && Group->IsAttachedTo(Ship);
				(bOnShip ? DeckCargo : YardCargo) += Group->GetInstanceCount();
				TestFalse(TEXT("cargo does not tick separately"), Group->IsComponentTickEnabled());
				TestEqual(TEXT("cargo has no collision"), Group->GetCollisionEnabled(), ECollisionEnabled::NoCollision);
				for (int32 Index = 0; Index < Group->GetInstanceCount(); ++Index)
				{
					FTransform InstanceTransform;
					Group->GetInstanceTransform(Index, InstanceTransform, false);
					const FVector Scale = InstanceTransform.GetScale3D();
					TestTrue(TEXT("container proportions preserved"), Scale.X > 0.0 &&
						FMath::IsNearlyEqual(Scale.X, Scale.Y) && FMath::IsNearlyEqual(Scale.X, Scale.Z));
				}
			}
			TestTrue(TEXT("yard contains detailed cargo"), YardCargo > 0);
			TestEqual(TEXT("ship waits empty before a sale"), DeckCargo, 0);
			TestTrue(TEXT("repeated cargo is batched"), YardCargo + DeckCargo > CargoGroups.Num());
			if (LiveComponentCount == 0) { LiveComponentCount = MeshComponents.Num(); }
			TestEqual(TEXT("rebuild does not accumulate components"), MeshComponents.Num(), LiveComponentCount);
			if (Ship)
			{
				if (PreviousShipMaterial.IsValid())
				{
					TestTrue(TEXT("port material cache survives rebuilds"), Ship->GetMaterial(0) == PreviousShipMaterial.Get());
				}
				PreviousShipMaterial = Ship->GetMaterial(0);
				const FVector Before = Ship->GetRelativeLocation();
				if (!bMiniature)
				{
					UTextureRenderTarget2D* Target = NewObject<UTextureRenderTarget2D>(Stage);
					Stage->StartLive(Target);
					Stage->Tick(0.5f);
					TestFalse(TEXT("live ship retains bobbing"), Ship->GetRelativeLocation().Equals(Before));
					Stage->StopLive();
				}
				const FVector Stopped = Ship->GetRelativeLocation();
				Stage->Tick(0.5f);
				TestTrue(TEXT("closed or miniature ship stays still"), Ship->GetRelativeLocation().Equals(Stopped));
				PreviousShip = Ship;
			}
		}
	}
	if (GEngine) { GEngine->DestroyWorldContext(TestWorld); }
	TestWorld->DestroyWorld(false);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FOverseasModuleLayoutPrimaryAtOriginTest, "CGR.Overseas.Module.LayoutPrimaryAtOrigin",
	EAutomationTestFlags::ApplicationContextMask | EAutomationTestFlags::ProductFilter)
bool FOverseasModuleLayoutPrimaryAtOriginTest::RunTest(const FString& Parameters)
{
	const FOverseasDioramaSpec Spec = DioPortTestSpec(true, true, true);
	const TArray<FDioramaLayoutItem> Items = DioramaModules::Layout(Spec, true);
	if (!TestEqual(TEXT("three modules"), Items.Num(), 3))
	{
		return false;
	}
	TestTrue(TEXT("first item = factory"), Items[0].Module == EDioramaModule::Factory);
	TestEqual(TEXT("factory offset x"), Items[0].OffsetXZ.X, 0.0, kDioPortTestTolerance);
	TestEqual(TEXT("factory offset z"), Items[0].OffsetXZ.Y, 0.0, kDioPortTestTolerance);

	const FDioramaLayoutItem* MineItem = DioPortTestFind(Items, EDioramaModule::Mine);
	const FDioramaLayoutItem* PortItem = DioPortTestFind(Items, EDioramaModule::Port);
	if (!TestNotNull(TEXT("mine item"), MineItem) || !TestNotNull(TEXT("port item"), PortItem))
	{
		return false;
	}

	const FBox2D FactoryBox = DioramaModules::FactoryRect(Spec.Factory, true);
	const FBox2D MineBox = DioramaModules::MineRect(Spec.Mine);
	const FBox2D PortBox = DioramaModules::PortRect();
	TestEqual(TEXT("mine behind factory"), MineItem->OffsetXZ.Y, FactoryBox.Min.Y - 0.6 - MineBox.Max.Y, kDioPortTestTolerance);
	TestEqual(TEXT("port in front of factory"), PortItem->OffsetXZ.Y, FactoryBox.Max.Y + 0.6 - PortBox.Min.Y, kDioPortTestTolerance);
	TestEqual(TEXT("mine offset x"), MineItem->OffsetXZ.X, 0.0, kDioPortTestTolerance);
	TestEqual(TEXT("port offset x"), PortItem->OffsetXZ.X, 0.0, kDioPortTestTolerance);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FOverseasModuleLayoutHubOnlyTest, "CGR.Overseas.Module.LayoutHubOnly",
	EAutomationTestFlags::ApplicationContextMask | EAutomationTestFlags::ProductFilter)
bool FOverseasModuleLayoutHubOnlyTest::RunTest(const FString& Parameters)
{
	const TArray<FDioramaLayoutItem> Items = DioramaModules::Layout(DioPortTestSpec(false, false, true), true);
	if (!TestEqual(TEXT("one module"), Items.Num(), 1))
	{
		return false;
	}
	TestTrue(TEXT("item = port"), Items[0].Module == EDioramaModule::Port);
	TestEqual(TEXT("port offset x"), Items[0].OffsetXZ.X, 0.0, kDioPortTestTolerance);
	TestEqual(TEXT("port offset z"), Items[0].OffsetXZ.Y, 0.0, kDioPortTestTolerance);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FOverseasModuleTileCoversAllTest, "CGR.Overseas.Module.TileCoversAll",
	EAutomationTestFlags::ApplicationContextMask | EAutomationTestFlags::ProductFilter)
bool FOverseasModuleTileCoversAllTest::RunTest(const FString& Parameters)
{
	const FOverseasDioramaSpec Spec = DioPortTestSpec(true, true, true);
	for (const bool bMiniature : { true, false })
	{
		const TArray<FDioramaLayoutItem> Items = DioramaModules::Layout(Spec, bMiniature);
		FDioramaGeometry Tile;
		const FBox2D TileBox = DioramaModules::BuildTile(Items, Tile);
		TestFalse(TEXT("tile geometry"), Tile.IsEmpty());
		for (const FDioramaLayoutItem& Item : Items)
		{
			const FBox2D Placed = Item.RectXZ.ShiftBy(Item.OffsetXZ);
			const bool bCovered = TileBox.Min.X <= Placed.Min.X + kDioPortTestTolerance
				&& TileBox.Min.Y <= Placed.Min.Y + kDioPortTestTolerance
				&& TileBox.Max.X >= Placed.Max.X - kDioPortTestTolerance
				&& TileBox.Max.Y >= Placed.Max.Y - kDioPortTestTolerance;
			TestTrue(FString::Printf(TEXT("tile covers module %d (mini=%d)"), static_cast<int32>(Item.Module), bMiniature ? 1 : 0), bCovered);
		}
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FOverseasModuleTileNoHedgeOnPortSideTest, "CGR.Overseas.Module.TileNoHedgeOnPortSide",
	EAutomationTestFlags::ApplicationContextMask | EAutomationTestFlags::ProductFilter)
bool FOverseasModuleTileNoHedgeOnPortSideTest::RunTest(const FString& Parameters)
{
	const int32 WithPort = DioPortTestHedgeTriangles(DioPortTestSpec(true, false, true));
	const int32 WithoutPort = DioPortTestHedgeTriangles(DioPortTestSpec(true, false, false));
	TestTrue(TEXT("hedges exist"), WithPort > 0);
	TestEqual(TEXT("front hedge box (12 triangles) dropped with port"), WithPort, WithoutPort - 12);
	return true;
}

#endif
