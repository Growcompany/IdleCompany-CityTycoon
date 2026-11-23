#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Components/SkeletalMeshComponent.h"
#include "Engine/Engine.h"
#include "Engine/SkeletalMesh.h"
#include "Engine/TextureRenderTarget2D.h"
#include "Engine/World.h"
#include "Entity/OverseasDiorama/OverseasDioramaStage.h"
#include "ProceduralMeshComponent.h"
#include "ReferenceSkeleton.h"
#include "Tests/OverseasDioramaTestSpecs.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FOverseasExcavatorPayloadTest, "CGR.Overseas.Stage.ExcavatorPayload",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)
bool FOverseasExcavatorPayloadTest::RunTest(const FString& Parameters)
{
	UWorld* TestWorld = UWorld::CreateWorld(EWorldType::EditorPreview, false);
	if (!TestNotNull(TEXT("test world"), TestWorld)) { return false; }
	if (GEngine) { GEngine->CreateNewWorldContext(EWorldType::EditorPreview).SetCurrentWorld(TestWorld); }
	AOverseasDioramaStage* Stage = TestWorld->SpawnActor<AOverseasDioramaStage>();
	if (!TestNotNull(TEXT("stage"), Stage))
	{
		if (GEngine) { GEngine->DestroyWorldContext(TestWorld); }
		TestWorld->DestroyWorld(false);
		return false;
	}
	const auto MakeSpec = [](int32 Lines, EDioramaSlotState State)
	{
		FOverseasDioramaSpec Spec;
		Spec.Country = ECountryType::Australia;
		TArray<FDioramaMineUnit> Units;
		Units.Add(OverseasDioramaTestSpecs::Unit(EResourceType::IronOre, State, 0.5f));
		if (Lines > 1) { Units.Add(OverseasDioramaTestSpecs::Unit(EResourceType::Lithium, State, 0.5f)); }
		OverseasDioramaTestSpecs::AddMine(Spec, Units, 3, 0, 0);
		return Spec;
	};
	const auto FindPayload = [Stage](TArray<USkeletalMeshComponent*>& OutUppers,
		TArray<UProceduralMeshComponent*>& OutLoads, TArray<UProceduralMeshComponent*>& OutClods)
	{
		OutUppers.Reset(); OutLoads.Reset(); OutClods.Reset();
		TArray<USkeletalMeshComponent*> SkeletalMeshes;
		Stage->GetComponents(SkeletalMeshes);
		for (USkeletalMeshComponent* Mesh : SkeletalMeshes)
		{
			if (Mesh->GetSkeletalMeshAsset() && Mesh->GetSkeletalMeshAsset()->GetName() == TEXT("SK_CrawlerExcavator_Upper"))
			{ OutUppers.Add(Mesh); }
		}
		TArray<UProceduralMeshComponent*> ProceduralMeshes;
		Stage->GetComponents(ProceduralMeshes);
		for (UProceduralMeshComponent* Mesh : ProceduralMeshes)
		{
			if (Mesh->ComponentHasTag(TEXT("ExcavatorSoilLoad"))) { OutLoads.Add(Mesh); }
			if (Mesh->ComponentHasTag(TEXT("ExcavatorSoilClod"))) { OutClods.Add(Mesh); }
		}
	};
	TArray<USkeletalMeshComponent*> Uppers;
	TArray<UProceduralMeshComponent*> Loads;
	TArray<UProceduralMeshComponent*> Clods;
	Stage->BuildFor(MakeSpec(1, EDioramaSlotState::Running), false);
	FindPayload(Uppers, Loads, Clods);
	if (TestEqual(TEXT("one active upper"), Uppers.Num(), 1) &&
		TestEqual(TEXT("one attached load"), Loads.Num(), 1) &&
		TestEqual(TEXT("five falling clods"), Clods.Num(), 5))
	{
		USkeletalMeshComponent* Upper = Uppers[0];
		UProceduralMeshComponent* Load = Loads[0];
		TestEqual(TEXT("load attached to actual bucket bone"), Load->GetAttachSocketName(), FName(TEXT("bucket")));
		TestTrue(TEXT("load uses generated geometry"), Load->GetNumSections() > 0);
		TestEqual(TEXT("load collision disabled"), Load->GetCollisionEnabled(), ECollisionEnabled::NoCollision);
		const FReferenceSkeleton& Skeleton = Upper->GetSkeletalMeshAsset()->GetRefSkeleton();
		int32 ReferenceIndex = Skeleton.FindBoneIndex(TEXT("bucket"));
		FTransform ReferenceBone = FTransform::Identity;
		while (ReferenceIndex != INDEX_NONE)
		{
			ReferenceBone = ReferenceBone * Skeleton.GetRefBonePose()[ReferenceIndex];
			ReferenceIndex = Skeleton.GetParentIndex(ReferenceIndex);
		}
		AddInfo(FString::Printf(TEXT("Imported bucket reference +Y vertical dot: %.3f"),
			ReferenceBone.TransformVectorNoScale(FVector::YAxisVector).Z));
		if (const FProcMeshSection* SoilSection = Load->GetProcMeshSection(0))
		{
			bool bInsideBucketBounds = !SoilSection->ProcVertexBuffer.IsEmpty();
			for (const FProcMeshVertex& Vertex : SoilSection->ProcVertexBuffer)
			{
				const FVector Position = ReferenceBone.TransformPosition(Vertex.Position);
				bInsideBucketBounds &= Position.X >= -5.0 && Position.X <= 63.0 &&
					Position.Y >= -261.0 && Position.Y <= -159.0 &&
					Position.Z >= 119.0 && Position.Z <= 189.0;
			}
			TestTrue(TEXT("soil geometry occupies measured bucket reference bounds"), bInsideBucketBounds);
		}
		UTextureRenderTarget2D* Target = NewObject<UTextureRenderTarget2D>(Stage);
		Target->InitAutoFormat(128, 128);
		Stage->StartLive(Target);
		const auto Seek = [Stage, Upper](float Position)
		{
			Upper->SetPosition(Position, false);
			Upper->TickAnimation(0.f, false);
			Upper->RefreshBoneTransforms();
			Stage->Tick(0.f);
		};
		Seek(0.f);
		TestTrue(TEXT("ready bucket is empty"), Load->bHiddenInGame);
		Seek(2.9f);
		TestFalse(TEXT("dug soil carried"), Load->bHiddenInGame);
		TestTrue(TEXT("full soil visible size"), Load->GetRelativeScale3D().X > 0.95);
		const FVector FirstLoadPosition = Load->GetComponentLocation();
		Seek(4.7f);
		TestFalse(TEXT("soil remains while turning"), Load->bHiddenInGame);
		TestFalse(TEXT("soil follows moving bucket"), Load->GetComponentLocation().Equals(FirstLoadPosition, 1.0));
		Seek(5.9f);
		TestTrue(TEXT("bucket empties during pour"), Load->GetRelativeScale3D().X < 0.7);
		int32 VisibleClods = 0;
		for (UProceduralMeshComponent* Clod : Clods)
		{
			if (!Clod->bHiddenInGame) { ++VisibleClods; }
		}
		TestTrue(TEXT("several clods fall at pour"), VisibleClods >= 2);
		Seek(0.f);
		bool bSawFallingClod = false;
		bool bSawDownwardMotion = false;
		double PreviousClodZ = 0.0;
		for (int32 Frame = 0; Frame <= 50; ++Frame)
		{
			Seek(5.7f + Frame * 0.02f);
			if (!Clods[4]->bHiddenInGame)
			{
				const double ClodZ = Clods[4]->GetComponentLocation().Z;
				bSawDownwardMotion |= bSawFallingClod && ClodZ < PreviousClodZ - 0.1;
				PreviousClodZ = ClodZ;
				bSawFallingClod = true;
			}
		}
		TestTrue(TEXT("tracked clod becomes visible and falls before landing"), bSawFallingClod && bSawDownwardMotion);
		TestTrue(TEXT("landed clod disappears"), Clods[4]->bHiddenInGame);
		Seek(7.0f);
		TestTrue(TEXT("returning bucket empty"), Load->bHiddenInGame);
		for (UProceduralMeshComponent* Clod : Clods)
		{ TestTrue(TEXT("falling piece cleared after pour"), Clod->bHiddenInGame); }
		Seek(0.f);
		Stage->SetProductionSpeedMultiplier(2.f);
		Stage->Tick(1.f);
		TestTrue(TEXT("hold boost advances real animation"), Upper->GetPosition() > 2.7f);
		TestFalse(TEXT("load follows boosted pose"), Load->bHiddenInGame);
		Stage->StopLive();
		const float StoppedPosition = Upper->GetPosition();
		const FTransform StoppedLoad = Load->GetComponentTransform();
		Stage->Tick(0.5f);
		TestTrue(TEXT("stopped animation freezes"), FMath::IsNearlyEqual(Upper->GetPosition(), StoppedPosition));
		TestTrue(TEXT("stopped load freezes"), Load->GetComponentTransform().Equals(StoppedLoad));
	}
	TWeakObjectPtr<UProceduralMeshComponent> OldLoad;
	if (!Loads.IsEmpty()) { OldLoad = Loads[0]; }
	Stage->BuildFor(MakeSpec(2, EDioramaSlotState::Running), false);
	FindPayload(Uppers, Loads, Clods);
	TestFalse(TEXT("rebuild destroys former load"), OldLoad.IsValid());
	TestEqual(TEXT("two lines have separate bucket loads"), Loads.Num(), 2);
	TestEqual(TEXT("two lines have separate pours"), Clods.Num(), 10);
	Stage->BuildFor(MakeSpec(1, EDioramaSlotState::Running), true);
	FindPayload(Uppers, Loads, Clods);
	TestEqual(TEXT("miniature has no soil load"), Loads.Num(), 0);
	TestEqual(TEXT("miniature has no falling clods"), Clods.Num(), 0);
	Stage->BuildFor(MakeSpec(1, EDioramaSlotState::Empty), false);
	FindPayload(Uppers, Loads, Clods);
	TestEqual(TEXT("empty line has no soil load"), Loads.Num(), 0);
	if (GEngine) { GEngine->DestroyWorldContext(TestWorld); }
	TestWorld->DestroyWorld(false);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FOverseasExcavatorPileLandingTest, "CGR.Overseas.Stage.ExcavatorPileLanding",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)
bool FOverseasExcavatorPileLandingTest::RunTest(const FString& Parameters)
{
	UWorld* TestWorld = UWorld::CreateWorld(EWorldType::EditorPreview, false);
	if (!TestNotNull(TEXT("test world"), TestWorld)) { return false; }
	if (GEngine) { GEngine->CreateNewWorldContext(EWorldType::EditorPreview).SetCurrentWorld(TestWorld); }
	AOverseasDioramaStage* Stage = TestWorld->SpawnActor<AOverseasDioramaStage>();
	if (!TestNotNull(TEXT("stage"), Stage))
	{
		if (GEngine) { GEngine->DestroyWorldContext(TestWorld); }
		TestWorld->DestroyWorld(false);
		return false;
	}
	for (int32 Rate : { 1, 3 })
	{
		for (int32 Storage : { 0, 1, 3 })
		{
			for (float Fill : { 0.2f, 1.f })
			{
				for (int32 LineCount : { 3, 9 })
				{
					if (LineCount == 9 && (Rate != 3 || Storage != 3 || Fill != 1.f)) { continue; }
				FOverseasDioramaSpec Spec;
				Spec.Country = ECountryType::SouthAfrica;
				TArray<FDioramaMineUnit> Units;
				for (int32 LineIndex = 0; LineIndex < LineCount; ++LineIndex)
				{
					const EResourceType Resource = LineIndex % 3 == 0 ? EResourceType::Gold
						: LineIndex % 3 == 1 ? EResourceType::RareEarth : EResourceType::DiamondOre;
					Units.Add(OverseasDioramaTestSpecs::Unit(Resource, EDioramaSlotState::Running, Fill));
				}
				OverseasDioramaTestSpecs::AddMine(Spec, MoveTemp(Units), Rate, Storage, 0);
				Stage->BuildFor(Spec, false);
				UTextureRenderTarget2D* Target = NewObject<UTextureRenderTarget2D>(Stage);
				Target->InitAutoFormat(128, 128);
				Stage->StartLive(Target);
				TArray<USkeletalMeshComponent*> Uppers;
				Stage->GetComponents(Uppers);
				TArray<UProceduralMeshComponent*> Clods;
				TArray<UProceduralMeshComponent*> ProceduralMeshes;
				Stage->GetComponents(ProceduralMeshes);
				for (UProceduralMeshComponent* Mesh : ProceduralMeshes)
				{
					if (Mesh->ComponentHasTag(TEXT("ExcavatorSoilClod"))) { Clods.Add(Mesh); }
				}
				TestEqual(TEXT("every excavator participates in landing check"), Uppers.Num(), LineCount);
				TestEqual(TEXT("all clods participate in landing check"), Clods.Num(), LineCount * 5);
				TArray<double> SurfaceZ;
				TArray<double> LastVisibleZ;
				TArray<uint8> Seen;
				SurfaceZ.Init(-1.0, Clods.Num());
				LastVisibleZ.Init(0.0, Clods.Num());
				Seen.Init(0, Clods.Num());
				const auto Seek = [&](float Time)
				{
					for (USkeletalMeshComponent* Upper : Uppers)
					{
						Upper->SetPosition(Time, false);
						Upper->TickAnimation(0.f, false);
						Upper->RefreshBoneTransforms();
					}
					Stage->Tick(0.f);
				};
				Seek(0.f);
				for (int32 Frame = 0; Frame <= 85; ++Frame)
				{
					Seek(5.2f + Frame * 0.02f);
					for (int32 Index = 0; Index < Clods.Num(); ++Index)
					{
						UProceduralMeshComponent* Clod = Clods[Index];
						if (Clod->bHiddenInGame) { continue; }
						LastVisibleZ[Index] = Clod->GetComponentLocation().Z;
						if (Seen[Index]) { continue; }
						Seen[Index] = 1;
						UProceduralMeshComponent* Module = Cast<UProceduralMeshComponent>(Clod->GetAttachParent());
						if (!TestNotNull(TEXT("payload module"), Module)) { continue; }
						const FTransform ModuleTransform = Module->GetComponentTransform();
						const FVector Local = ModuleTransform.InverseTransformPosition(Clod->GetComponentLocation());
						for (int32 SectionIndex = 0; SectionIndex < Module->GetNumSections(); ++SectionIndex)
						{
							const FProcMeshSection* Section = Module->GetProcMeshSection(SectionIndex);
							for (int32 Tri = 0; Tri + 2 < Section->ProcIndexBuffer.Num(); Tri += 3)
							{
								FVector Hit, Normal;
								if (FMath::SegmentTriangleIntersection(FVector(Local.X, Local.Y, 2000.0), FVector(Local.X, Local.Y, -1.0),
									Section->ProcVertexBuffer[Section->ProcIndexBuffer[Tri]].Position,
									Section->ProcVertexBuffer[Section->ProcIndexBuffer[Tri + 1]].Position,
									Section->ProcVertexBuffer[Section->ProcIndexBuffer[Tri + 2]].Position, Hit, Normal))
								{
									SurfaceZ[Index] = FMath::Max(SurfaceZ[Index], ModuleTransform.TransformPosition(Hit).Z);
								}
							}
						}
						TestTrue(TEXT("visible pile lies directly below bucket discharge"), SurfaceZ[Index] > 3.0);
						TestTrue(TEXT("bucket discharge clears the pile"), LastVisibleZ[Index] > SurfaceZ[Index] + 10.0);
					}
				}
				for (int32 Index = 0; Index < Clods.Num(); ++Index)
				{
					TestTrue(TEXT("every discharged clod is visible"), Seen[Index] != 0);
					TestTrue(TEXT("clod disappears at pile surface instead of passing through"),
						LastVisibleZ[Index] >= SurfaceZ[Index] && LastVisibleZ[Index] < SurfaceZ[Index] + 30.0);
				}
				AddInfo(FString::Printf(TEXT("pile landing lines=%d rate=%d storage=%d fill=%.1f clods=%d"), LineCount, Rate, Storage, Fill, Clods.Num()));
				Stage->StopLive();
				}
			}
		}
	}
	if (GEngine) { GEngine->DestroyWorldContext(TestWorld); }
	TestWorld->DestroyWorld(false);
	return true;
}

#endif
