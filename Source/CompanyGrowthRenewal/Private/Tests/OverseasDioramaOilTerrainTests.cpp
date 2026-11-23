#include "Misc/AutomationTest.h"
#include "Entity/OverseasDiorama/DioramaModules.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace
{
	int32 TerrainTriangles(const FDioramaGeometry& Geometry, uint32 RGB)
	{
		const FDioramaMeshBucket* Bucket = Geometry.GetBuckets().Find(DioramaModules::Hex(RGB).ToPackedARGB());
		return Bucket ? Bucket->Triangles.Num() / 3 : 0;
	}

	FOverseasDioramaSpec MineTerrainSpec(EResourceType Resource)
	{
		FOverseasDioramaSpec Spec;
		Spec.Country = ECountryType::Australia;
		Spec.Mine.bPresent = true;
		FDioramaMineUnit& Unit = Spec.Mine.Units.AddDefaulted_GetRef();
		Unit.Resource = Resource;
		Unit.State = EDioramaSlotState::Running;
		return Spec;
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FOverseasOilTerrainTest, "CGR.Overseas.Module.OilTerrain",
	EAutomationTestFlags::ApplicationContextMask | EAutomationTestFlags::ProductFilter)
bool FOverseasOilTerrainTest::RunTest(const FString& Parameters)
{
	for (const bool bMiniature : { true, false })
	{
		const FOverseasDioramaSpec OilSpec = MineTerrainSpec(EResourceType::Oil);
		const TArray<FDioramaLayoutItem> OilItems = DioramaModules::Layout(OilSpec, bMiniature);
		if (!TestEqual(TEXT("oil layout item"), OilItems.Num(), 1))
		{
			return false;
		}
		TestTrue(TEXT("oil flag follows resource spec"), OilItems[0].bOilSand);
		FDioramaGeometry OilTile;
		const FBox2D OilBounds = DioramaModules::BuildTile(OilItems, OilTile);
		TestTrue(TEXT("tile footprint stays the mine footprint"), OilBounds.Min.Equals(OilItems[0].RectXZ.Min)
			&& OilBounds.Max.Equals(OilItems[0].RectXZ.Max));
		TestEqual(TEXT("sand top box"), TerrainTriangles(OilTile, DioramaPalette::OilSand), 12);
		TestTrue(TEXT("light dune faces"), TerrainTriangles(OilTile, DioramaPalette::OilSandLight) > 0);
		TestTrue(TEXT("shaded dune faces"), TerrainTriangles(OilTile, DioramaPalette::OilSandShade) > 0);
		TestEqual(TEXT("no paving"), TerrainTriangles(OilTile, DioramaPalette::Paving), 0);
		TestEqual(TEXT("no hedge"), TerrainTriangles(OilTile, DioramaPalette::Hedge), 0);
		for (const uint32 DuneRGB : { DioramaPalette::OilSandLight, DioramaPalette::OilSandShade })
		{
			const FDioramaMeshBucket* Dunes = OilTile.GetBuckets().Find(DioramaModules::Hex(DuneRGB).ToPackedARGB());
			if (!TestNotNull(TEXT("dune bucket"), Dunes))
			{
				return false;
			}
			bool bAtEdge = true;
			bool bLow = true;
			for (const FVector& VertexUE : Dunes->Vertices)
			{
				const double X = VertexUE.Y / 100.0;
				const double Z = -VertexUE.X / 100.0;
				const double EdgeDistance = FMath::Min(FMath::Min(X - OilBounds.Min.X, OilBounds.Max.X - X),
					FMath::Min(Z - OilBounds.Min.Y, OilBounds.Max.Y - Z));
				bAtEdge &= EdgeDistance >= 0.0 && EdgeDistance <= 0.71;
				bLow &= VertexUE.Z >= 0.0 && VertexUE.Z <= 25.0;
			}
			TestTrue(TEXT("dunes stay at the edge, clear of pump and tanks"), bAtEdge);
			TestTrue(TEXT("dunes stay low"), bLow);
		}

		for (const EResourceType NonOil : { EResourceType::IronOre, EResourceType::Copper })
		{
			FDioramaGeometry OtherTile;
			DioramaModules::BuildTile(DioramaModules::Layout(MineTerrainSpec(NonOil), bMiniature), OtherTile);
			TestEqual(TEXT("other mines keep paving"), TerrainTriangles(OtherTile, DioramaPalette::Paving), 12);
			TestTrue(TEXT("other mines keep hedge"), TerrainTriangles(OtherTile, DioramaPalette::Hedge) > 0);
			TestEqual(TEXT("other mines have no dunes"), TerrainTriangles(OtherTile, DioramaPalette::OilSandLight), 0);
		}
		FOverseasDioramaSpec Composite = OilSpec;
		Composite.Port.bPresent = true;
		Composite.Port.CraneCount = 2;
		FDioramaGeometry CompositeTile;
		DioramaModules::BuildTile(DioramaModules::Layout(Composite, bMiniature), CompositeTile);
		TestEqual(TEXT("shared mine and port tile keeps paving"), TerrainTriangles(CompositeTile, DioramaPalette::Paving), 12);
		TestEqual(TEXT("shared mine and port tile has no sand"), TerrainTriangles(CompositeTile, DioramaPalette::OilSand), 0);
	}
	return true;
}

#endif
