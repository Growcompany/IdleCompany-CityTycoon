#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Animation/AnimSequence.h"
#include "Animation/AnimSingleNodeInstance.h"
#include "Components/SkeletalMeshComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/Engine.h"
#include "Engine/SkeletalMesh.h"
#include "Engine/SkinnedAssetCommon.h"
#include "Engine/StaticMesh.h"
#include "Engine/TextureRenderTarget2D.h"
#include "Engine/World.h"
#include "Entity/OverseasDiorama/OverseasDioramaStage.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Rendering/SkeletalMeshRenderData.h"
#include "Tests/OverseasDioramaTestSpecs.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FOverseasStageCrawlerExcavatorTest, "CGR.Overseas.Stage.CrawlerExcavator",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)
bool FOverseasStageCrawlerExcavatorTest::RunTest(const FString& Parameters)
{
	UWorld* TestWorld = UWorld::CreateWorld(EWorldType::EditorPreview, false);
	if (!TestNotNull(TEXT("test world"), TestWorld)) { return false; }
	if (GEngine) { GEngine->CreateNewWorldContext(EWorldType::EditorPreview).SetCurrentWorld(TestWorld); }
	AOverseasDioramaStage* Stage = TestWorld->SpawnActor<AOverseasDioramaStage>(FVector::ZeroVector, FRotator::ZeroRotator);
	if (!TestNotNull(TEXT("stage"), Stage))
	{
		if (GEngine) { GEngine->DestroyWorldContext(TestWorld); }
		TestWorld->DestroyWorld(false);
		return false;
	}
	const auto FindParts = [Stage](UStaticMeshComponent*& OutTracks, USkeletalMeshComponent*& OutUpper)
	{
		OutTracks = nullptr;
		OutUpper = nullptr;
		TArray<UStaticMeshComponent*> StaticMeshes;
		Stage->GetComponents(StaticMeshes);
		for (UStaticMeshComponent* MeshComponent : StaticMeshes)
		{
			if (MeshComponent->GetStaticMesh() && MeshComponent->GetStaticMesh()->GetName() == TEXT("SM_CrawlerExcavator_Tracks"))
			{ OutTracks = MeshComponent; }
		}
		TArray<USkeletalMeshComponent*> SkeletalMeshes;
		Stage->GetComponents(SkeletalMeshes);
		for (USkeletalMeshComponent* MeshComponent : SkeletalMeshes)
		{
			if (MeshComponent->GetSkeletalMeshAsset() && MeshComponent->GetSkeletalMeshAsset()->GetName() == TEXT("SK_CrawlerExcavator_Upper"))
			{ OutUpper = MeshComponent; }
		}
	};
	const auto MakeSpec = [](EDioramaSlotState State)
	{
		FOverseasDioramaSpec Spec;
		Spec.Country = ECountryType::Australia;
		OverseasDioramaTestSpecs::AddMine(Spec,
			{ OverseasDioramaTestSpecs::Unit(EResourceType::IronOre, State, 0.5f) }, 3, 0, 0);
		return Spec;
	};
	UStaticMeshComponent* Tracks = nullptr;
	USkeletalMeshComponent* Upper = nullptr;
	Stage->BuildFor(MakeSpec(EDioramaSlotState::Running), false);
	FindParts(Tracks, Upper);
	if (TestNotNull(TEXT("tracks asset used"), Tracks) && TestNotNull(TEXT("skeletal upper used"), Upper))
	{
		TestTrue(TEXT("tracks grounded"), FMath::Abs(Tracks->GetRelativeLocation().Z +
			Tracks->GetStaticMesh()->GetBoundingBox().Min.Z * Tracks->GetRelativeScale3D().Z) < 5.0);
		TestFalse(TEXT("upper auto tick disabled"), Upper->IsComponentTickEnabled());
		TestEqual(TEXT("upper collision disabled"), Upper->GetCollisionEnabled(), ECollisionEnabled::NoCollision);
		TestTrue(TEXT("capture channel isolated"), Upper->LightingChannels.bChannel1 && !Upper->LightingChannels.bChannel0);
		UAnimSingleNodeInstance* SingleNode = Upper->GetSingleNodeInstance();
		const UAnimSequence* Animation = SingleNode ? Cast<UAnimSequence>(SingleNode->GetAnimationAsset()) : nullptr;
		if (TestNotNull(TEXT("dig animation"), Animation))
		{
			TestEqual(TEXT("animation path"), Animation->GetPathName(), FString(TEXT("/Game/CompanyGrowth/Factory/Excavator/AS_CrawlerExcavator_Dig.AS_CrawlerExcavator_Dig")));
			TestTrue(TEXT("ten second clip"), FMath::IsNearlyEqual(Animation->GetPlayLength(), 10.f, 0.1f));
			TestTrue(TEXT("rate tier affects play rate"), FMath::IsNearlyEqual(Upper->GetPlayRate(), 1.45f, 0.02f));
		}
		for (const FName Bone : { FName(TEXT("body")), FName(TEXT("boom")), FName(TEXT("arm")), FName(TEXT("bucket")) })
		{ TestTrue(FString::Printf(TEXT("%s bone present"), *Bone.ToString()), Upper->GetBoneIndex(Bone) != INDEX_NONE); }
		const USkeletalMesh* Asset = Upper->GetSkeletalMeshAsset();
		const FSkeletalMeshRenderData* RenderData = Asset->GetResourceForRendering();
		if (TestNotNull(TEXT("skeletal render data"), RenderData) &&
			TestTrue(TEXT("LOD0 render data present"), RenderData->LODRenderData.Num() > 0))
		{
			TMap<FName, int32> ExpectedTriangles;
			ExpectedTriangles.Add(TEXT("Metal_Black"), 1540);
			ExpectedTriangles.Add(TEXT("Metal_Polished"), 384);
			ExpectedTriangles.Add(TEXT("Metal_Dark_Shiney"), 1626);
			ExpectedTriangles.Add(TEXT("Metal_Yellow"), 1662);
			ExpectedTriangles.Add(TEXT("Glass"), 22);
			ExpectedTriangles.Add(TEXT("Light_Emission_White"), 36);
			const TArray<FSkelMeshRenderSection>& Sections = RenderData->LODRenderData[0].RenderSections;
			TestEqual(TEXT("LOD0 material section count"), Sections.Num(), ExpectedTriangles.Num());
			TSet<FName> SeenMaterials;
			int32 TotalTriangles = 0;
			for (const FSkelMeshRenderSection& Section : Sections)
			{
				if (!TestTrue(TEXT("LOD0 section material index valid"), Asset->GetMaterials().IsValidIndex(Section.MaterialIndex)))
				{ continue; }
				const FName MaterialName = Asset->GetMaterials()[Section.MaterialIndex].MaterialSlotName;
				const int32* ExpectedCount = ExpectedTriangles.Find(MaterialName);
				if (TestNotNull(FString::Printf(TEXT("LOD0 %s material slot"), *MaterialName.ToString()), ExpectedCount))
				{
					TestEqual(FString::Printf(TEXT("LOD0 %s triangle count"), *MaterialName.ToString()),
						static_cast<int32>(Section.NumTriangles), *ExpectedCount);
				}
				SeenMaterials.Add(MaterialName);
				TotalTriangles += static_cast<int32>(Section.NumTriangles);
			}
			TestEqual(TEXT("LOD0 all source materials used"), SeenMaterials.Num(), ExpectedTriangles.Num());
			TestEqual(TEXT("LOD0 total triangles"), TotalTriangles, 5270);
		}
		for (int32 Index = 0; Index < Asset->GetMaterials().Num(); ++Index)
		{
			if (Asset->GetMaterials()[Index].MaterialSlotName == TEXT("Metal_Yellow"))
			{ TestNotNull(TEXT("upper toon paint"), Cast<UMaterialInstanceDynamic>(Upper->GetMaterial(Index))); }
		}
		const FTransform TrackRest = Tracks->GetRelativeTransform();
		const FRotator UpperYaw = Upper->GetRelativeRotation();
		const int32 BucketBone = Upper->GetBoneIndex(TEXT("bucket"));
		const int32 BodyBone = Upper->GetBoneIndex(TEXT("body"));
		const FTransform BucketRest = BucketBone != INDEX_NONE ? Upper->GetBoneTransform(BucketBone) : FTransform::Identity;
		const FTransform BodyRest = BodyBone != INDEX_NONE ? Upper->GetBoneTransform(BodyBone) : FTransform::Identity;
		UTextureRenderTarget2D* Target = NewObject<UTextureRenderTarget2D>(Stage);
		Target->InitAutoFormat(128, 128);
		Stage->StartLive(Target);
		Stage->Tick(0.75f);
		TestTrue(TEXT("tracks fixed"), Tracks->GetRelativeTransform().Equals(TrackRest));
		TestTrue(TEXT("base yaw fixed"), Upper->GetRelativeRotation().Equals(UpperYaw, 0.01f));
		if (BucketBone != INDEX_NONE)
		{ TestFalse(TEXT("bucket pose changes"), Upper->GetBoneTransform(BucketBone).Equals(BucketRest, 0.01f)); }
		Stage->Tick(2.75f);
		if (BodyBone != INDEX_NONE)
		{ TestFalse(TEXT("body turns during digging cycle"), Upper->GetBoneTransform(BodyBone).Equals(BodyRest, 0.01f)); }
		Stage->StopLive();
		const float StoppedPosition = Upper->GetPosition();
		Stage->Tick(0.75f);
		TestTrue(TEXT("StopLive freezes pose"), FMath::IsNearlyEqual(Upper->GetPosition(), StoppedPosition));
		if (Animation)
		{
			SingleNode->SetLooping(false);
			Upper->SetPosition(0.f, false);
			Upper->TickAnimation(0.f, false);
			Upper->RefreshBoneTransforms();
			TMap<FName, FTransform> FirstPose;
			for (const FName Bone : { FName(TEXT("body")), FName(TEXT("boom")), FName(TEXT("arm")), FName(TEXT("bucket")) })
			{
				const int32 BoneIndex = Upper->GetBoneIndex(Bone);
				if (BoneIndex != INDEX_NONE) { FirstPose.Add(Bone, Upper->GetBoneTransform(BoneIndex)); }
			}
			Upper->SetPosition(Animation->GetPlayLength(), false);
			Upper->TickAnimation(0.f, false);
			Upper->RefreshBoneTransforms();
			for (const TPair<FName, FTransform>& Pair : FirstPose)
			{
				TestTrue(FString::Printf(TEXT("%s clip boundary pose is continuous"), *Pair.Key.ToString()),
					Upper->GetBoneTransform(Upper->GetBoneIndex(Pair.Key)).Equals(Pair.Value, 0.1f));
			}
		}
	}
	const TWeakObjectPtr<UStaticMeshComponent> OldTracks = Tracks;
	const TWeakObjectPtr<USkeletalMeshComponent> OldUpper = Upper;
	Stage->BuildFor(MakeSpec(EDioramaSlotState::Running), true);
	TestFalse(TEXT("old tracks destroyed"), OldTracks.IsValid());
	TestFalse(TEXT("old upper destroyed"), OldUpper.IsValid());
	FindParts(Tracks, Upper);
	if (TestNotNull(TEXT("miniature tracks"), Tracks) && TestNotNull(TEXT("miniature upper"), Upper))
	{
		TestEqual(TEXT("miniature tracks LOD"), Tracks->ForcedLodModel, Tracks->GetStaticMesh()->GetNumLODs() > 1 ? 2 : 1);
		TestEqual(TEXT("miniature upper LOD"), Upper->GetForcedLOD(), Upper->GetSkeletalMeshAsset()->GetLODNum() > 1 ? 2 : 1);
		UTextureRenderTarget2D* Target = NewObject<UTextureRenderTarget2D>(Stage);
		Target->InitAutoFormat(128, 128);
		Stage->StartLive(Target);
		Stage->Tick(1.f);
		TestTrue(TEXT("miniature ready pose fixed"), FMath::IsNearlyZero(Upper->GetPosition()));
		Stage->StopLive();
	}
	for (const EDioramaSlotState State : { EDioramaSlotState::Empty, EDioramaSlotState::Completed })
	{
		Stage->BuildFor(MakeSpec(State), false);
		FindParts(Tracks, Upper);
		if (TestNotNull(TEXT("inactive upper"), Upper))
		{
			UTextureRenderTarget2D* Target = NewObject<UTextureRenderTarget2D>(Stage);
			Target->InitAutoFormat(128, 128);
			Stage->StartLive(Target);
			Stage->Tick(1.f);
			TestTrue(TEXT("inactive ready pose fixed"), FMath::IsNearlyZero(Upper->GetPosition()));
			Stage->StopLive();
		}
	}
	if (GEngine) { GEngine->DestroyWorldContext(TestWorld); }
	TestWorld->DestroyWorld(false);
	return true;
}

#endif
