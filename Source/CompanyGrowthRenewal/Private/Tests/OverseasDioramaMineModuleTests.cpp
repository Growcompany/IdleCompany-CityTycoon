#include "Misc/AutomationTest.h"
#include "Entity/OverseasDiorama/DioramaModules.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace
{
	// 시안 조명탑 머리 발광면 색(MB(0xFFE7A3)) — 광산 모듈에서 이 색을 쓰는 건 그 판 하나뿐이고 판 1장 = 상자 12삼각형.
	constexpr uint32 kDioMineTestLampRGB = 0xFFE7A3;
	constexpr int32 kDioMineTestBoxTriangles = 12;

	FDioramaMineSpec DioMineTestSpec(const TArray<EResourceType>& Resources)
	{
		FDioramaMineSpec Spec;
		Spec.bPresent = true;
		for (const EResourceType Resource : Resources)
		{
			FDioramaMineUnit Unit;
			Unit.Resource = Resource;
			Unit.State = EDioramaSlotState::Running;
			Unit.Fill01 = 0.5f;
			Spec.Units.Add(Unit);
		}
		return Spec;
	}

	FDioramaModuleBuild DioMineTestBuild(const FDioramaMineSpec& Spec, bool bMiniature = false)
	{
		FDioramaModuleBuild Build;
		DioramaModules::BuildMine(Spec, bMiniature, Build);
		return Build;
	}

	int32 DioMineTestCountRigs(const FDioramaModuleBuild& Build, EDioramaRigKind Kind)
	{
		int32 Count = 0;
		for (const FDioramaRigDesc& RigDesc : Build.Rigs)
		{
			Count += RigDesc.Kind == Kind ? 1 : 0;
		}
		return Count;
	}

	int32 DioMineTestBucketTriangles(const FDioramaGeometry& Geo, uint32 RGB)
	{
		const FDioramaMeshBucket* Bucket = Geo.GetBuckets().Find(DioramaModules::Hex(RGB).ToPackedARGB());
		return Bucket ? Bucket->Triangles.Num() / 3 : 0;
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FCGROverseasModuleMineRectTest,
	"CGR.Overseas.Module.MineRect",
	EAutomationTestFlags::ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FCGROverseasModuleMineRectTest::RunTest(const FString& Parameters)
{
	const FDioramaMineSpec One = DioMineTestSpec({ EResourceType::IronOre });
	const FBox2D RectOne = DioramaModules::MineRect(One);
	TestTrue(TEXT("unit1 min"), RectOne.Min.Equals(FVector2D(-7.2, -8.2), 1e-4));
	TestTrue(TEXT("unit1 max"), RectOne.Max.Equals(FVector2D(7.2, 6.8), 1e-4));

	FDioramaMineSpec Five = DioMineTestSpec({ EResourceType::IronOre, EResourceType::IronOre, EResourceType::IronOre, EResourceType::IronOre, EResourceType::IronOre });
	const FBox2D RectFive = DioramaModules::MineRect(Five);
	TestTrue(TEXT("unit5 min"), RectFive.Min.Equals(FVector2D(-14.8, -8.2), 1e-4));
	TestTrue(TEXT("unit5 max"), RectFive.Max.Equals(FVector2D(14.8, 20.0), 1e-4));

	const FDioramaModuleBuild Build = DioMineTestBuild(Five);
	TestTrue(TEXT("BuildMine RectXZ == MineRect"), Build.RectXZ.Min.Equals(RectFive.Min, 1e-6) && Build.RectXZ.Max.Equals(RectFive.Max, 1e-6));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FCGROverseasModuleMineGridTest,
	"CGR.Overseas.Module.MineGridNineLines",
	EAutomationTestFlags::ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FCGROverseasModuleMineGridTest::RunTest(const FString& Parameters)
{
	TArray<FVector2D> PreviousPivots;
	for (const int32 Count : { 1, 3, 4, 6, 7, 9 })
	{
		FDioramaMineSpec Spec;
		Spec.bPresent = true;
		Spec.RateTier = 3;
		Spec.StorageTier = 3;
		Spec.OfflineTier = 3;
		for (int32 Index = 0; Index < Count; ++Index)
		{
			FDioramaMineUnit& Unit = Spec.Units.AddDefaulted_GetRef();
			Unit.Resource = EResourceType::IronOre;
			Unit.State = EDioramaSlotState::Running;
			Unit.Fill01 = 0.7f;
		}
		const FDioramaModuleBuild Build = DioMineTestBuild(Spec);
		const int32 ExpectedRows = FMath::DivideAndRoundUp(Count, 3);
		TestEqual(*FString::Printf(TEXT("%d independent excavators"), Count), DioMineTestCountRigs(Build, EDioramaRigKind::Excavator), Count);
		TestEqual(*FString::Printf(TEXT("%d drills remain beside the upgraded excavators"), Count), DioMineTestCountRigs(Build, EDioramaRigKind::Drill), Count);
		TestEqual(*FString::Printf(TEXT("%d storage silos"), Count), Build.Props.Num(), Count);
		TestTrue(*FString::Printf(TEXT("%d bounded width"), Count),
			FMath::IsNearlyEqual(Build.RectXZ.GetSize().X, Count == 1 ? 14.4 : 29.6, 1e-4));
		TestTrue(*FString::Printf(TEXT("%d row span"), Count),
			FMath::IsNearlyEqual(Build.RectXZ.GetSize().Y, 15.0 + 13.2 * (ExpectedRows - 1), 1e-4));
		TArray<FVector2D> Pivots;
		for (const FDioramaRigDesc& RigDesc : Build.Rigs)
		{
			if (RigDesc.Kind != EDioramaRigKind::Excavator) { continue; }
			const FVector2D Pivot(RigDesc.PivotUE.Y / 100.0, -RigDesc.PivotUE.X / 100.0);
			for (const FVector2D& Prior : Pivots)
			{
				TestTrue(TEXT("each excavator has a distinct work position"), !Pivot.Equals(Prior, 0.01));
			}
			Pivots.Add(Pivot);
			if (PreviousPivots.IsValidIndex(RigDesc.Slot))
			{
				TestTrue(*FString::Printf(TEXT("%d existing slot %d keeps its pivot"), Count, RigDesc.Slot),
					Pivot.Equals(PreviousPivots[RigDesc.Slot], 0.01));
			}
			const int32 Row = RigDesc.Slot / 3;
			const double ExpectedRowZ = Row * 13.2 + 1.2;
			TestTrue(*FString::Printf(TEXT("%d slot %d work row"), Count, RigDesc.Slot), FMath::IsNearlyEqual(Pivot.Y, ExpectedRowZ, 0.01));
		}
		for (const TPair<uint32, FDioramaMeshBucket>& Pair : Build.Static.GetBuckets())
		{
			for (const FVector& Vertex : Pair.Value.Vertices)
			{
				const FVector2D XZ(Vertex.Y / 100.0, -Vertex.X / 100.0);
				TestTrue(TEXT("work, pile, pipe and lights remain inside mine bounds"), Build.RectXZ.IsInside(XZ));
				bool bInsideOneRow = false;
				for (int32 Row = 0; Row < ExpectedRows; ++Row)
				{
					bInsideOneRow |= XZ.Y >= Row * 13.2 - 8.21 && XZ.Y <= Row * 13.2 + 6.81;
				}
				TestTrue(TEXT("row geometry stays clear of the next row"), bInsideOneRow);
			}
		}
		const FDioramaMeshBucket* Terrain = Build.Static.GetBuckets().Find(
			DioramaModules::Hex(DioramaPalette::Earth2).ToPackedARGB());
		if (TestNotNull(TEXT("quarry terrain is present"), Terrain))
		{
			TArray<double> PitBacks;
			PitBacks.Init(TNumericLimits<double>::Max(), ExpectedRows);
			for (const FVector& Vertex : Terrain->Vertices)
			{
				const double GroundZ = -Vertex.X / 100.0;
				const int32 Row = FMath::Clamp(FMath::RoundToInt((GroundZ + 3.2) / 13.2), 0, ExpectedRows - 1);
				PitBacks[Row] = FMath::Min(PitBacks[Row], GroundZ);
			}
			for (const FDioramaPropDesc& Prop : Build.Props)
			{
				if (Prop.Kind != EDioramaPropKind::OreSilo) { continue; }
				const double SiloZ = -Prop.BaseUE.X / 100.0;
				const int32 Row = FMath::RoundToInt((SiloZ - 5.0) / 13.2);
				if (!PitBacks.IsValidIndex(Row + 1)) { continue; }
				const double SiloFront = SiloZ + Prop.MaxSizeUE.X / 200.0;
				TestTrue(TEXT("silo keeps clearance from the next row quarry"), PitBacks[Row + 1] - SiloFront > 0.15);
			}
		}
		if (Count >= 3) { PreviousPivots = MoveTemp(Pivots); }
	}
	FDioramaMineSpec Oil = DioMineTestSpec({ EResourceType::Oil, EResourceType::Oil, EResourceType::Oil,
		EResourceType::Oil, EResourceType::Oil, EResourceType::Oil,
		EResourceType::Oil, EResourceType::Oil, EResourceType::Oil });
	Oil.RateTier = 3;
	Oil.StorageTier = 3;
	Oil.OfflineTier = 3;
	const FDioramaModuleBuild OilBuild = DioMineTestBuild(Oil);
	TestEqual(TEXT("nine pumps"), DioMineTestCountRigs(OilBuild, EDioramaRigKind::OilPump), 9);
	TestEqual(TEXT("nine refinery flares"), DioMineTestCountRigs(OilBuild, EDioramaRigKind::Flare), 9);
	TestEqual(TEXT("nine tank pairs and process towers"), OilBuild.Props.Num(), 27);
	for (const FDioramaPropDesc& Prop : OilBuild.Props)
	{
		const FVector2D Center(Prop.BaseUE.Y / 100.0, -Prop.BaseUE.X / 100.0);
		const FVector2D Half(Prop.MaxSizeUE.Y / 200.0, Prop.MaxSizeUE.X / 200.0);
		TestTrue(TEXT("oil tank or tower stays inside full grid bounds"),
			OilBuild.RectXZ.IsInside(Center - Half) && OilBuild.RectXZ.IsInside(Center + Half));
	}
	for (const TPair<uint32, FDioramaMeshBucket>& Pair : OilBuild.Static.GetBuckets())
	{
		for (const FVector& Vertex : Pair.Value.Vertices)
		{
			TestTrue(TEXT("oil pipes and lamps stay inside full grid bounds"),
				OilBuild.RectXZ.IsInside(FVector2D(Vertex.Y / 100.0, -Vertex.X / 100.0)));
		}
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FCGROverseasModuleMinePumpOnlyTest,
	"CGR.Overseas.Module.MinePumpOnly",
	EAutomationTestFlags::ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FCGROverseasModuleMinePumpOnlyTest::RunTest(const FString& Parameters)
{
	FDioramaMineSpec Spec = DioMineTestSpec({ EResourceType::Oil, EResourceType::Oil });
	Spec.RateTier = 1;
	const FDioramaModuleBuild Build = DioMineTestBuild(Spec);
	TestEqual(TEXT("OilPump"), DioMineTestCountRigs(Build, EDioramaRigKind::OilPump), 2);
	TestEqual(TEXT("Excavator"), DioMineTestCountRigs(Build, EDioramaRigKind::Excavator), 0);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FCGROverseasModuleRefineryTest,
	"CGR.Overseas.Module.Refinery",
	EAutomationTestFlags::ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FCGROverseasModuleRefineryTest::RunTest(const FString& Parameters)
{
	FDioramaMineSpec OilS3 = DioMineTestSpec({ EResourceType::Oil });
	OilS3.StorageTier = 3;
	TestEqual(TEXT("all oil, storage 3"), DioMineTestCountRigs(DioMineTestBuild(OilS3), EDioramaRigKind::Flare), 1);

	FDioramaMineSpec OilS2 = DioMineTestSpec({ EResourceType::Oil });
	OilS2.StorageTier = 2;
	TestEqual(TEXT("all oil, storage 2"), DioMineTestCountRigs(DioMineTestBuild(OilS2), EDioramaRigKind::Flare), 0);

	FDioramaMineSpec MixedS3 = DioMineTestSpec({ EResourceType::Oil, EResourceType::IronOre });
	MixedS3.StorageTier = 3;
	TestEqual(TEXT("oil + iron ore, storage 3"), DioMineTestCountRigs(DioMineTestBuild(MixedS3), EDioramaRigKind::Flare), 0);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FCGROverseasModuleMineLightsByOfflineTest,
	"CGR.Overseas.Module.MineLightsByOffline",
	EAutomationTestFlags::ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FCGROverseasModuleMineLightsByOfflineTest::RunTest(const FString& Parameters)
{
	const int32 Expected[4] = { 0, 1, 2, 4 };
	for (int32 Tier = 0; Tier < 4; ++Tier)
	{
		FDioramaMineSpec Spec = DioMineTestSpec({ EResourceType::IronOre });
		Spec.OfflineTier = Tier;
		const int32 LampTriangles = DioMineTestBucketTriangles(DioMineTestBuild(Spec).Static, kDioMineTestLampRGB);
		TestEqual(*FString::Printf(TEXT("offline %d towers"), Tier), LampTriangles / kDioMineTestBoxTriangles, Expected[Tier]);
		TestEqual(*FString::Printf(TEXT("offline %d whole boxes"), Tier), LampTriangles % kDioMineTestBoxTriangles, 0);
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FOverseasModuleQuarrySurfaceTest, "CGR.Overseas.Module.QuarrySurface",
	EAutomationTestFlags::ApplicationContextMask | EAutomationTestFlags::ProductFilter)
bool FOverseasModuleQuarrySurfaceTest::RunTest(const FString& Parameters)
{
	const FDioramaModuleBuild Build = DioMineTestBuild(DioMineTestSpec({ EResourceType::IronOre, EResourceType::Copper }));
	int32 BadFaces = 0;
	int32 SlopedFaces = 0;
	int32 SmoothFaces = 0;
	for (uint32 Color : { DioramaPalette::Earth1, DioramaPalette::Earth2, DioramaPalette::Earth3 })
	{
		const FDioramaMeshBucket* Bucket = Build.Static.GetBuckets().Find(DioramaModules::Hex(Color).ToPackedARGB());
		if (!TestNotNull(TEXT("quarry soil color"), Bucket)) { continue; }
		for (int32 i = 0; i < Bucket->Triangles.Num(); i += 3)
		{
			const int32 A = Bucket->Triangles[i], B = Bucket->Triangles[i + 1], C = Bucket->Triangles[i + 2];
			const FVector Cross = FVector::CrossProduct(Bucket->Vertices[B] - Bucket->Vertices[A], Bucket->Vertices[C] - Bucket->Vertices[A]);
			BadFaces += Cross.IsNearlyZero() || FVector::DotProduct(Cross, Bucket->Normals[A]) >= 0.0 ? 1 : 0;
			SlopedFaces += Bucket->Normals[A].Z > 0.1 && Bucket->Normals[A].Z < 0.9 ? 1 : 0;
			SmoothFaces += !Bucket->Normals[A].Equals(Bucket->Normals[B], 1e-4) ? 1 : 0;
		}
		for (const FVector& Normal : Bucket->Normals)
		{
			BadFaces += Normal.ContainsNaN() || !FMath::IsNearlyEqual(Normal.SizeSquared(), 1.0, 1e-4) ? 1 : 0;
		}
		for (const FVector& Vertex : Bucket->Vertices)
		{
			const FVector2D MockupXZ(Vertex.Y / 100.0, -Vertex.X / 100.0);
			BadFaces += Vertex.ContainsNaN() || Vertex.Z < -0.01 || !Build.RectXZ.IsInside(MockupXZ) ? 1 : 0;
		}
	}
	TestEqual(TEXT("terrain has finite, visible, nondegenerate faces inside module"), BadFaces, 0);
	TestTrue(TEXT("quarry has slopes instead of only square vertical walls"), SlopedFaces > 0);
	TestTrue(TEXT("quarry slopes use continuous vertex normals"), SmoothFaces > 0);
	return true;
}

#endif
