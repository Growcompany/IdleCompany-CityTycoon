#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Engine/Engine.h"
#include "Engine/TextureRenderTarget2D.h"
#include "Engine/World.h"
#include "Engine/PostProcessVolume.h"
#include "Components/SkeletalMeshComponent.h"
#include "Animation/AnimSequence.h"
#include "Animation/AnimSingleNodeInstance.h"
#include "Components/InstancedStaticMeshComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "Engine/SkeletalMesh.h"
#include "Components/SceneCaptureComponent2D.h"
#include "AssetCompilingManager.h"
#include "Entity/OverseasDiorama/OverseasDioramaStage.h"
#include "HAL/FileManager.h"
#include "HAL/IConsoleManager.h"
#include "ImageUtils.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Materials/Material.h"
#include "Misc/App.h"
#include "Misc/CommandLine.h"
#include "Misc/Crc.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Misc/Parse.h"
#include "ProceduralMeshComponent.h"
#include "RenderingThread.h"
#include "ShaderCompiler.h"
#include "TextureResource.h"
#include "NiagaraComponent.h"
#include "NiagaraSystem.h"
#include "Tests/OverseasDioramaTestSpecs.h"
#include "UObject/StrongObjectPtr.h"
#include "Utils/FWidgetAnimationUtils.h"

namespace
{
	struct FDioStageFixture
	{
		UWorld* World = nullptr;
		bool bRooted = false;

		explicit FDioStageFixture(bool bKeepWorldAlive = false)
		{
			World = UWorld::CreateWorld(EWorldType::EditorPreview, false);
			bRooted = World && bKeepWorldAlive;
			if (bRooted) { World->AddToRoot(); }
			if (World && GEngine)
			{
				GEngine->CreateNewWorldContext(EWorldType::EditorPreview).SetCurrentWorld(World);
			}
		}

		~FDioStageFixture()
		{
			if (World)
			{
				if (GEngine) { GEngine->DestroyWorldContext(World); }
				if (bRooted) { World->RemoveFromRoot(); }
				World->DestroyWorld(false);
			}
		}

		AOverseasDioramaStage* Spawn() const
		{
			return World ? World->SpawnActor<AOverseasDioramaStage>(FVector(0.0, 0.0, 250000.0), FRotator::ZeroRotator) : nullptr;
		}
	};

	// RT 알파는 반전(형상=0)이라 PNG 로 남길 때 되돌린다.
	bool DioSaveTarget(UTextureRenderTarget2D* Target, const FString& Path, float& OutOpaqueRatio,
		FBox2D* OutVisibleBounds = nullptr, uint32* OutPixelCrc = nullptr, TArray<FColor>* OutPixels = nullptr)
	{
		OutOpaqueRatio = 0.f;
		if (OutVisibleBounds) { *OutVisibleBounds = FBox2D(ForceInit); }
		if (OutPixelCrc) { *OutPixelCrc = 0; }
		FTextureRenderTargetResource* Resource = Target ? Target->GameThread_GetRenderTargetResource() : nullptr;
		if (!Resource)
		{
			return false;
		}
		TArray<FLinearColor> Linear;
		if (!Resource->ReadLinearColorPixels(Linear) || Linear.Num() != Target->SizeX * Target->SizeY)
		{
			return false;
		}
		TArray<FColor> Pixels;
		Pixels.SetNumUninitialized(Linear.Num());
		int32 Opaque = 0;
		for (int32 i = 0; i < Linear.Num(); ++i)
		{
			const float Coverage = FMath::Clamp(1.f - Linear[i].A, 0.f, 1.f);
			FColor C = FLinearColor(Linear[i].R, Linear[i].G, Linear[i].B, 1.f).ToFColor(true);
			C.A = static_cast<uint8>(FMath::RoundToInt(Coverage * 255.f));
			Pixels[i] = C;
			Opaque += Coverage > 0.5f ? 1 : 0;
			// 화면 경계에는 AA로 부분만 덮인 픽셀도 포함한다. 면적 비율만50% 기준으로 센다.
			if (OutVisibleBounds && C.A > 0)
			{
				*OutVisibleBounds += FVector2D(i % Target->SizeX, i / Target->SizeX);
			}
		}
		OutOpaqueRatio = static_cast<float>(Opaque) / static_cast<float>(Linear.Num());
		if (OutPixelCrc) { *OutPixelCrc = FCrc::MemCrc32(Pixels.GetData(), Pixels.Num() * static_cast<int32>(sizeof(FColor))); }
		if (OutPixels) { *OutPixels = Pixels; }
		TArray64<uint8> Png;
		FImageUtils::PNGCompressImageArray(Target->SizeX, Target->SizeY, TArrayView64<const FColor>(Pixels.GetData(), Pixels.Num()), Png);
		return FFileHelper::SaveArrayToFile(Png, *Path);
	}

	void DioWarmUpRendering()
	{
		FAssetCompilingManager::Get().FinishAllCompilation();
		FlushRenderingCommands();
		if (GShaderCompilingManager)
		{
			GShaderCompilingManager->FinishAllCompilation();
		}
		FlushRenderingCommands();
	}

	class FExcavatorCycleCommand final : public IAutomationLatentCommand
	{
	public:
		FExcavatorCycleCommand(FAutomationTestBase* InTest, TSharedRef<FDioStageFixture> InFixture,
			AOverseasDioramaStage* InStage, UTextureRenderTarget2D* InTarget, FString InDirectory,
			double InDuration, int32 InFrameCount, const TArray<USkeletalMeshComponent*>& InExcavators)
			: Test(InTest), Fixture(MoveTemp(InFixture)), Stage(InStage), Target(InTarget),
			  Directory(MoveTemp(InDirectory)), Duration(InDuration), FrameCount(InFrameCount),
			  FrameStep(InDuration / (InFrameCount - 1)), StartTime(FPlatformTime::Seconds())
		{
			for (USkeletalMeshComponent* Excavator : InExcavators) { Excavators.Add(Excavator); }
		}

		virtual ~FExcavatorCycleCommand() override
		{
			if (Stage.IsValid()) { Stage->StopLive(); }
		}

		virtual bool Update() override
		{
			if (FPlatformTime::Seconds() - StartTime > 600.0)
			{
				Test->AddError(FString::Printf(TEXT("excavator cycle timed out after %d/%d frames"), FrameIndex, FrameCount));
				return true;
			}
			if (LastEngineFrame == GFrameCounter) { return false; }
			LastEngineFrame = GFrameCounter;
			if (!Stage.IsValid() || !Target.IsValid())
			{
				Test->AddError(TEXT("excavator cycle stage or render target expired"));
				return true;
			}
			if (FrameIndex == 0)
			{
				for (int32 Index = 0; Index < Excavators.Num(); ++Index)
				{
					USkeletalMeshComponent* Excavator = Excavators[Index].Get();
					if (!Test->TestNotNull(FString::Printf(TEXT("excavator line %d component"), Index), Excavator)) { return true; }
					const int32 BucketBone = Excavator->GetBoneIndex(TEXT("bucket"));
					if (!Test->TestTrue(FString::Printf(TEXT("excavator line %d bucket bone"), Index), BucketBone != INDEX_NONE)) { return true; }
					BucketBones.Add(BucketBone);
					InitialPositions.Add(Excavator->GetPosition());
					Test->AddInfo(FString::Printf(TEXT("excavator line %d initial clip time %.6fs"), Index, InitialPositions.Last()));
					BucketMoved.Add(false);
				}
				for (int32 First = 0; First < InitialPositions.Num(); ++First)
				{
					for (int32 Second = First + 1; Second < InitialPositions.Num(); ++Second)
					{
						Test->TestTrue(FString::Printf(TEXT("excavator lines %d/%d start at different clip times"), First, Second),
							!FMath::IsNearlyEqual(InitialPositions[First], InitialPositions[Second], 0.01f));
					}
				}
			}

			Stage->Tick(FrameIndex == 0 ? 0.f : static_cast<float>(FrameStep));
			for (int32 Index = 0; Index < Excavators.Num(); ++Index)
			{
				USkeletalMeshComponent* Excavator = Excavators[Index].Get();
				if (!Test->TestNotNull(FString::Printf(TEXT("excavator line %d remains valid"), Index), Excavator)) { return true; }
				const FTransform BucketPose = Excavator->GetBoneTransform(BucketBones[Index]);
				if (FrameIndex == 0) { FirstBucketPoses.Add(BucketPose); }
				else if (!BucketPose.Equals(FirstBucketPoses[Index], 0.01f)) { BucketMoved[Index] = true; }
			}
			Stage->CaptureLiveFrameNow();
			FlushRenderingCommands();
			float FrameCoverage = 0.f;
			uint32 PixelCrc = 0;
			const FString FramePath = Directory / FString::Printf(TEXT("frame_%04d.png"), FrameIndex);
			if (!Test->TestTrue(FString::Printf(TEXT("excavator frame %d saved"), FrameIndex),
				DioSaveTarget(Target.Get(), FramePath, FrameCoverage, nullptr, &PixelCrc)))
			{
				return true;
			}
			if (FrameIndex == 0) { FirstCrc = PixelCrc; }
			if (FrameIndex == FrameCount / 2) { MiddleCrc = PixelCrc; }
			UniquePixelCrcs.Add(PixelCrc);
			++FrameIndex;
			if (FrameIndex < FrameCount) { return false; }

			Test->TestTrue(TEXT("excavator first and middle rendered poses differ"), FirstCrc != MiddleCrc);
			Test->TestTrue(FString::Printf(TEXT("excavator cycle has %d unique rendered frames"), UniquePixelCrcs.Num()),
				UniquePixelCrcs.Num() >= 20);
			for (int32 Index = 0; Index < BucketMoved.Num(); ++Index)
			{
				Test->TestTrue(FString::Printf(TEXT("excavator line %d bucket moves during cycle"), Index), BucketMoved[Index]);
				Test->AddInfo(FString::Printf(TEXT("excavator line %d bucket moved: %s"), Index, BucketMoved[Index] ? TEXT("true") : TEXT("false")));
			}
			Test->AddInfo(FString::Printf(TEXT("excavator cycle %.3fs, %.3f fps, %d frames, %d unique pixel CRCs"),
				Duration, 1.0 / FrameStep, FrameCount, UniquePixelCrcs.Num()));
			return true;
		}

	private:
		FAutomationTestBase* Test;
		TSharedRef<FDioStageFixture> Fixture;
		TStrongObjectPtr<AOverseasDioramaStage> Stage;
		TStrongObjectPtr<UTextureRenderTarget2D> Target;
		TArray<TWeakObjectPtr<USkeletalMeshComponent>> Excavators;
		TArray<int32> BucketBones;
		TArray<float> InitialPositions;
		TArray<FTransform> FirstBucketPoses;
		TArray<bool> BucketMoved;
		FString Directory;
		double Duration;
		int32 FrameCount;
		double FrameStep;
		double StartTime;
		uint64 LastEngineFrame = MAX_uint64;
		int32 FrameIndex = 0;
		uint32 FirstCrc = 0;
		uint32 MiddleCrc = 0;
		TSet<uint32> UniquePixelCrcs;
	};

	class FDrillCycleCommand final : public IAutomationLatentCommand
	{
	public:
		FDrillCycleCommand(FAutomationTestBase* InTest, TSharedRef<FDioStageFixture> InFixture,
			AOverseasDioramaStage* InStage, UTextureRenderTarget2D* InTarget, FString InDirectory)
			: Test(InTest), Fixture(MoveTemp(InFixture)), Stage(InStage), Target(InTarget), Directory(MoveTemp(InDirectory))
		{
		}
		virtual ~FDrillCycleCommand() override { if (Stage.IsValid()) { Stage->StopLive(); } }

		virtual bool Update() override
		{
			if (FPlatformTime::Seconds() - StartTime > 120.0)
			{
				Test->AddError(TEXT("drill particle capture timed out"));
				return true;
			}
			if (LastEngineFrame == GFrameCounter) { return false; }
			LastEngineFrame = GFrameCounter;
			if (!Stage.IsValid() || !Target.IsValid())
			{
				Test->AddError(TEXT("drill particle capture expired"));
				return true;
			}
			TArray<UNiagaraComponent*> DustClouds;
			Stage->GetComponents(DustClouds);
			if (!Test->TestEqual(TEXT("starter mine has one contact dust component"), DustClouds.Num(), 1)) { return true; }
			Stage->Tick(0.05f);
			Stage->CaptureLiveFrameNow();
			FlushRenderingCommands();
			float Coverage = 0.f;
			TArray<FColor> WithDust;
			Test->TestTrue(TEXT("drill cycle frame saved"), DioSaveTarget(Target.Get(),
				Directory / FString::Printf(TEXT("AU_drill_cycle_%02d.png"), FrameIndex), Coverage, nullptr, nullptr, &WithDust));
			DustClouds[0]->SetHiddenInGame(true);
			Stage->CaptureLiveFrameNow();
			FlushRenderingCommands();
			FTextureRenderTargetResource* Resource = Target->GameThread_GetRenderTargetResource();
			TArray<FLinearColor> ClearLinear;
			if (!Resource || !Resource->ReadLinearColorPixels(ClearLinear) || ClearLinear.Num() != WithDust.Num())
			{
				Test->AddError(TEXT("could not read the matching frame without dust"));
				return true;
			}
			double Red = 0.0;
			double Blue = 0.0;
			int32 Changed = 0;
			for (int32 PixelIndex = 0; PixelIndex < WithDust.Num(); ++PixelIndex)
			{
				const FColor DustPixel = WithDust[PixelIndex];
				const FColor ClearPixel = FLinearColor(ClearLinear[PixelIndex].R, ClearLinear[PixelIndex].G,
					ClearLinear[PixelIndex].B, 1.f).ToFColor(true);
				const int32 Difference = FMath::Abs(int32(DustPixel.R) - ClearPixel.R)
					+ FMath::Abs(int32(DustPixel.G) - ClearPixel.G) + FMath::Abs(int32(DustPixel.B) - ClearPixel.B);
				if (Difference > 24 && DustPixel.A > 128)
				{
					Red += DustPixel.R;
					Blue += DustPixel.B;
					++Changed;
				}
			}
			if (Changed > 0)
			{
				if (VisibleFrames++ == 0)
				{
					Test->TestTrue(TEXT("dust comparison frame saved"), DioSaveTarget(Target.Get(),
						Directory / TEXT("AU_drill_dust_hidden.png"), Coverage));
					DustClouds[0]->SetHiddenInGame(false);
					Stage->CaptureLiveFrameNow();
					FlushRenderingCommands();
					Test->TestTrue(TEXT("visible dust sample saved"), DioSaveTarget(Target.Get(),
						Directory / TEXT("AU_drill_dust_visible.png"), Coverage));
				}
				if (Red <= 32.0 * Changed || Red <= Blue) { ++BadColourFrames; }
			}
			DustClouds[0]->SetHiddenInGame(false);
			if (++FrameIndex < 48) { return false; }
			Test->TestTrue(TEXT("contact dust contributes visible pixels during actual rendered frames"), VisibleFrames > 0);
			Test->TestEqual(TEXT("visible contact dust keeps a warm soil colour instead of turning black"), BadColourFrames, 0);
			Test->AddInfo(FString::Printf(TEXT("drill cycle: %d/48 frames contain visible soil dust, %d bad-colour frames"), VisibleFrames, BadColourFrames));
			return true;
		}

	private:
		FAutomationTestBase* Test;
		TSharedRef<FDioStageFixture> Fixture;
		TStrongObjectPtr<AOverseasDioramaStage> Stage;
		TStrongObjectPtr<UTextureRenderTarget2D> Target;
		FString Directory;
		double StartTime = FPlatformTime::Seconds();
		uint64 LastEngineFrame = MAX_uint64;
		int32 FrameIndex = 0;
		int32 VisibleFrames = 0;
		int32 BadColourFrames = 0;
	};
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FOverseasStageBuildSectionsTest, "CGR.Overseas.Stage.BuildSections",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)
bool FOverseasStageBuildSectionsTest::RunTest(const FString& Parameters)
{
	FDioStageFixture Fixture;
	AOverseasDioramaStage* Stage = Fixture.Spawn();
	if (!TestNotNull(TEXT("stage"), Stage)) { return false; }
	Stage->BuildFor(OverseasDioramaTestSpecs::Korea4(), false);
	TestTrue(TEXT("has build"), Stage->HasBuild());
	TestTrue(TEXT("tile sections"), Stage->GetTileMesh()->GetNumSections() > 0);
	TestEqual(TEXT("one module"), Stage->GetModuleMeshes().Num(), 1);
	for (UProceduralMeshComponent* Mesh : Stage->GetModuleMeshes())
	{
		TestTrue(TEXT("module sections"), Mesh && Mesh->GetNumSections() > 0);
		for (int32 i = 0; Mesh && i < Mesh->GetNumSections(); ++i)
		{
			const UMaterialInstanceDynamic* MID = Cast<UMaterialInstanceDynamic>(Mesh->GetMaterial(i));
			TestTrue(TEXT("toon parent"), MID && MID->Parent && MID->Parent->GetName() == TEXT("M_FunnyToon"));
		}
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FOverseasStageRebuildTest, "CGR.Overseas.Stage.RebuildClearsOld",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)
bool FOverseasStageRebuildTest::RunTest(const FString& Parameters)
{
	FDioStageFixture Fixture;
	AOverseasDioramaStage* Reused = Fixture.Spawn();
	AOverseasDioramaStage* Fresh = Fixture.Spawn();
	if (!TestNotNull(TEXT("stages"), Reused) || !TestNotNull(TEXT("fresh"), Fresh)) { return false; }
	Reused->BuildFor(OverseasDioramaTestSpecs::Japan6(), false);
	Reused->BuildFor(OverseasDioramaTestSpecs::UsaPortOnly(), false);
	Fresh->BuildFor(OverseasDioramaTestSpecs::UsaPortOnly(), false);
	TestEqual(TEXT("rig count matches fresh build"), Reused->GetRigComponentCount(), Fresh->GetRigComponentCount());
	TestEqual(TEXT("module count"), Reused->GetModuleMeshes().Num(), 1);
	return true;
}

IMPLEMENT_COMPLEX_AUTOMATION_TEST(FOverseasStageDrillAnimationTest, "CGR.Overseas.Stage.DrillAnimation",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)
void FOverseasStageDrillAnimationTest::GetTests(TArray<FString>& OutBeautifiedNames, TArray<FString>& OutTestCommands) const
{
	for (int32 RateTier = 0; RateTier <= 3; ++RateTier)
	{
		OutBeautifiedNames.Add(FString::Printf(TEXT("RateTier%d"), RateTier));
		OutTestCommands.Add(FString::FromInt(RateTier));
	}
}

bool FOverseasStageDrillAnimationTest::RunTest(const FString& Parameters)
{
	int32 RateTier = 0;
	if (!LexTryParseString(RateTier, *Parameters) || RateTier < 0 || RateTier > 3) { return false; }
	using S = EDioramaSlotState;
	FDioStageFixture Fixture;
	AOverseasDioramaStage* Stage = Fixture.Spawn();
	if (!TestNotNull(TEXT("stage"), Stage)) { return false; }
	FOverseasDioramaSpec Spec;
	Spec.Country = ECountryType::Brazil;
	OverseasDioramaTestSpecs::AddMine(Spec, {
		OverseasDioramaTestSpecs::Unit(EResourceType::IronOre, S::Running, 0.3f),
		OverseasDioramaTestSpecs::Unit(EResourceType::IronOre, S::Empty, 0.f),
		OverseasDioramaTestSpecs::Unit(EResourceType::IronOre, S::Completed, 1.f) }, RateTier, 0, 0);
	Stage->BuildFor(Spec, false);
	const auto FindSpindles = [](AOverseasDioramaStage* InStage)
	{
		TArray<UProceduralMeshComponent*> AllMeshes;
		InStage->GetComponents(AllMeshes);
		AllMeshes.RemoveAll([](const UProceduralMeshComponent* Mesh) { return !Mesh->ComponentHasTag(TEXT("DrillSpindle")); });
		AllMeshes.Sort([](const UProceduralMeshComponent& A, const UProceduralMeshComponent& B)
		{
			return A.GetAttachParent()->GetRelativeLocation().Y < B.GetAttachParent()->GetRelativeLocation().Y;
		});
		return AllMeshes;
	};
	TArray<UProceduralMeshComponent*> Spindles = FindSpindles(Stage);
	if (!TestEqual(TEXT("each mining line keeps its drill spindle after upgrades"), Spindles.Num(), 3)) { return false; }
	TArray<USkeletalMeshComponent*> Excavators;
	Stage->GetComponents(Excavators);
	TestEqual(TEXT("upgraded mining lines add excavators alongside their drills"), Excavators.Num(), RateTier > 0 ? 3 : 0);
	Excavators.Sort([](const USkeletalMeshComponent& A, const USkeletalMeshComponent& B)
	{
		return A.GetRelativeLocation().Y < B.GetRelativeLocation().Y;
	});
	const float ExcavatorStart = Excavators.IsEmpty() ? 0.f : Excavators[0]->GetPosition();
	TArray<UNiagaraComponent*> DustClouds;
	Stage->GetComponents(DustClouds);
	if (FApp::CanEverRender())
	{
		if (!TestEqual(TEXT("only the running drill owns a dust effect"), DustClouds.Num(), 1)) { return false; }
		TestTrue(TEXT("dust stays hidden before live view opens"), DustClouds[0]->bHiddenInGame);
		const FNiagaraUserRedirectionParameterStore& DustParameters = DustClouds[0]->GetAsset()->GetExposedParameters();
		TestTrue(TEXT("dust asset exposes scale as float"),
			DustParameters.IndexOf(FNiagaraVariableBase(FNiagaraTypeDefinition::GetFloatDef(), TEXT("User.Scale"))) != INDEX_NONE);
		TestTrue(TEXT("dust asset exposes particle lifetime as float"),
			DustParameters.IndexOf(FNiagaraVariableBase(FNiagaraTypeDefinition::GetFloatDef(), TEXT("User.Smoke_Particle_Life"))) != INDEX_NONE);
	}
	const FTransform IdlePose = Spindles[1]->GetRelativeTransform();
	const FTransform FullPose = Spindles[2]->GetRelativeTransform();
	Stage->StartLive(NewObject<UTextureRenderTarget2D>(Stage));
	if (!DustClouds.IsEmpty())
	{
		TestFalse(TEXT("live drilling reveals contact dust"), DustClouds[0]->bHiddenInGame);
		TestFalse(TEXT("dust simulation follows the production clock, without its own tick"), DustClouds[0]->IsComponentTickEnabled());
	}
	TArray<UProceduralMeshComponent*> SoilChips;
	Stage->GetComponents(SoilChips);
	SoilChips.RemoveAll([](const UProceduralMeshComponent* Mesh)
	{
		return !Mesh->ComponentHasTag(TEXT("DrillSoilChip")) || Mesh->bHiddenInGame;
	});
	if (!TestTrue(TEXT("running drill has visible soil fragments"), SoilChips.Num() > 0)) { return false; }
	Stage->Tick(0.13f);
	const FTransform FirstPose = Spindles[0]->GetRelativeTransform();
	const FTransform FirstSoilPose = SoilChips[0]->GetRelativeTransform();
	Stage->Tick(0.17f);
	TestFalse(TEXT("running drill spindle moves between live frames"), Spindles[0]->GetRelativeTransform().Equals(FirstPose));
	TestFalse(TEXT("contact soil fragments move between live frames"), SoilChips[0]->GetRelativeTransform().Equals(FirstSoilPose));
	TestTrue(TEXT("idle drill stays still"), Spindles[1]->GetRelativeTransform().Equals(IdlePose));
	TestTrue(TEXT("full drill stays still"), Spindles[2]->GetRelativeTransform().Equals(FullPose));
	if (Excavators.Num() == 3)
	{
		TestFalse(TEXT("excavator runs while the adjacent drill moves"), FMath::IsNearlyEqual(Excavators[0]->GetPosition(), ExcavatorStart));
		TestTrue(TEXT("idle excavator stays still beside its idle drill"), FMath::IsNearlyZero(Excavators[1]->GetPosition()));
		TestTrue(TEXT("full excavator stays still beside its full drill"), FMath::IsNearlyZero(Excavators[2]->GetPosition()));
	}
	AOverseasDioramaStage* Held = Fixture.Spawn();
	if (TestNotNull(TEXT("boosted drill stage"), Held))
	{
		Held->BuildFor(Spec, false);
		Held->StartLive(NewObject<UTextureRenderTarget2D>(Held));
		Held->SetProductionSpeedMultiplier(2.f);
		Held->Tick(0.15f);
		const TArray<UProceduralMeshComponent*> HeldSpindles = FindSpindles(Held);
		if (TestEqual(TEXT("boosted spindle count"), HeldSpindles.Num(), 3))
		{
			TestTrue(TEXT("hold boost advances drill motion at twice the rate"),
				HeldSpindles[0]->GetRelativeTransform().Equals(Spindles[0]->GetRelativeTransform(), 0.001));
		}
		Held->StopLive();
	}
	const FTransform StoppedPose = Spindles[0]->GetRelativeTransform();
	const float ExcavatorStop = Excavators.IsEmpty() ? 0.f : Excavators[0]->GetPosition();
	Stage->StopLive();
	if (!DustClouds.IsEmpty())
	{
		TestTrue(TEXT("closing the live view immediately hides dust"), DustClouds[0]->bHiddenInGame);
		TestFalse(TEXT("closing the live view deactivates dust"), DustClouds[0]->IsActive());
	}
	Stage->Tick(0.2f);
	TestTrue(TEXT("closing the live view stops drilling"), Spindles[0]->GetRelativeTransform().Equals(StoppedPose));
	if (!Excavators.IsEmpty())
	{
		TestTrue(TEXT("closing the live view also stops the excavator"), FMath::IsNearlyEqual(Excavators[0]->GetPosition(), ExcavatorStop));
	}
	Stage->StartLive(NewObject<UTextureRenderTarget2D>(Stage));
	if (!DustClouds.IsEmpty())
	{
		TestFalse(TEXT("reopening the same live view resumes dust"), DustClouds[0]->bHiddenInGame);
	}
	Stage->StopLive();
	Stage->BuildFor(Spec, true);
	if (!DustClouds.IsEmpty())
	{
		TestFalse(TEXT("rebuild destroys the old dust component"), IsValid(DustClouds[0]));
	}
	DustClouds.Reset();
	Stage->GetComponents(DustClouds);
	TestTrue(TEXT("map miniature never creates dust simulation"), DustClouds.IsEmpty());
	TestFalse(TEXT("rebuild releases old live spindle"), IsValid(Spindles[0]));
	Spindles = FindSpindles(Stage);
	if (TestEqual(TEXT("miniature keeps its spindle silhouette"), Spindles.Num(), 3))
	{
		const FTransform StillPose = Spindles[0]->GetRelativeTransform();
		Stage->Tick(0.2f);
		TestTrue(TEXT("map miniature stays still"), Spindles[0]->GetRelativeTransform().Equals(StillPose));
	}
	Spec.Factory = OverseasDioramaTestSpecs::Korea4().Factory;
	Stage->BuildFor(Spec, false);
	Stage->StartLive(NewObject<UTextureRenderTarget2D>(Stage));
	Stage->GetComponents(DustClouds);
	if (!DustClouds.IsEmpty())
	{
		Stage->FocusModule(EDioramaModule::Mine, true);
		TestFalse(TEXT("focusing the mine shows its dust"), DustClouds[0]->bHiddenInGame);
		Stage->FocusModule(EDioramaModule::Factory, true);
		TestTrue(TEXT("leaving the mine immediately hides dust"), DustClouds[0]->bHiddenInGame);
	}
	Stage->StopLive();
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FOverseasStageOilPumpAnimationTest, "CGR.Overseas.Stage.OilPumpAnimation",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)
bool FOverseasStageOilPumpAnimationTest::RunTest(const FString& Parameters)
{
	using S = EDioramaSlotState;
	FDioStageFixture Fixture;
	AOverseasDioramaStage* Stage = Fixture.Spawn();
	if (!TestNotNull(TEXT("stage"), Stage)) { return false; }
	FOverseasDioramaSpec Spec;
	Spec.Country = ECountryType::Saudi;
	OverseasDioramaTestSpecs::AddMine(Spec, {
		OverseasDioramaTestSpecs::Unit(EResourceType::Oil, S::Running, 0.3f),
		OverseasDioramaTestSpecs::Unit(EResourceType::Oil, S::Empty, 0.f),
		OverseasDioramaTestSpecs::Unit(EResourceType::Oil, S::Completed, 1.f) }, 3, 1, 0);
	Stage->BuildFor(Spec, false);
	TArray<USkeletalMeshComponent*> Pumps;
	Stage->GetComponents(Pumps);
	Pumps.Sort([](const USkeletalMeshComponent& A, const USkeletalMeshComponent& B)
	{
		return A.GetRelativeLocation().Y < B.GetRelativeLocation().Y;
	});
	if (!TestEqual(TEXT("one skeletal pump per oil unit"), Pumps.Num(), 3)) { return false; }
	for (USkeletalMeshComponent* Pump : Pumps)
	{
		TestTrue(TEXT("original oil drilling skeletal mesh"), Pump->GetSkeletalMeshAsset() &&
			Pump->GetSkeletalMeshAsset()->GetPathName() == TEXT("/Game/CompanyGrowth/Factory/OilDrilling/SM_OilDrilling.SM_OilDrilling"));
		const UAnimSingleNodeInstance* Animation = Pump->GetSingleNodeInstance();
		TestTrue(TEXT("original oil drilling animation"), Animation && Animation->GetAnimationAsset() &&
			Animation->GetAnimationAsset()->GetPathName() == TEXT("/Game/CompanyGrowth/Factory/OilDrilling/uploads_files_4730463_Oil_Drilling_Animated_for_Blender_Anim.uploads_files_4730463_Oil_Drilling_Animated_for_Blender_Anim"));
		TestFalse(TEXT("component does not tick on its own"), Pump->IsComponentTickEnabled());
	}

	UTextureRenderTarget2D* Live = NewObject<UTextureRenderTarget2D>(Stage);
	const float RunningStart = Pumps[0]->GetPosition();
	const float EmptyStart = Pumps[1]->GetPosition();
	const float CompletedStart = Pumps[2]->GetPosition();
	Stage->StartLive(Live);
	Stage->Tick(0.25f);
	TestTrue(TEXT("running pump advances in live mode"), Pumps[0]->GetPosition() > RunningStart + 0.1f);
	TestEqual(TEXT("empty pump stays still"), Pumps[1]->GetPosition(), EmptyStart);
	TestEqual(TEXT("completed pump stays still"), Pumps[2]->GetPosition(), CompletedStart);
	Stage->StopLive();
	const float StoppedTime = Pumps[0]->GetPosition();
	Stage->Tick(0.25f);
	TestEqual(TEXT("stopped live pump stays still"), Pumps[0]->GetPosition(), StoppedTime);

	Stage->BuildFor(Spec, true);
	TArray<USkeletalMeshComponent*> StillPumps;
	Stage->GetComponents(StillPumps);
	TestEqual(TEXT("still build has one pump per unit"), StillPumps.Num(), 3);
	TestFalse(TEXT("old live rig was destroyed"), IsValid(Pumps[0]));
	if (StillPumps.Num() > 0)
	{
		const float StillTime = StillPumps[0]->GetPosition();
		Stage->Tick(0.25f);
		TestEqual(TEXT("still pump stays still"), StillPumps[0]->GetPosition(), StillTime);
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FOverseasStageHoldBoostTest, "CGR.Overseas.Stage.HoldBoostProductionOnly",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)
bool FOverseasStageHoldBoostTest::RunTest(const FString& Parameters)
{
	FDioStageFixture Fixture;
	AOverseasDioramaStage* Normal = Fixture.Spawn();
	AOverseasDioramaStage* Held = Fixture.Spawn();
	if (!TestNotNull(TEXT("normal stage"), Normal) || !TestNotNull(TEXT("held stage"), Held)) { return false; }
	FOverseasDioramaSpec Spec = OverseasDioramaTestSpecs::Usa3();
	Spec.Mine.Units.Add(OverseasDioramaTestSpecs::Unit(EResourceType::IronOre, EDioramaSlotState::Running, 0.3f));
	Normal->BuildFor(Spec, false);
	Held->BuildFor(Spec, false);
	Normal->StartLive(NewObject<UTextureRenderTarget2D>(Normal));
	Held->StartLive(NewObject<UTextureRenderTarget2D>(Held));
	Normal->PlayIntro();
	Held->PlayIntro();
	TArray<USkeletalMeshComponent*> NormalRigs;
	TArray<USkeletalMeshComponent*> HeldRigs;
	Normal->GetComponents(NormalRigs);
	Held->GetComponents(HeldRigs);
	if (!TestEqual(TEXT("matching skeletal rigs"), NormalRigs.Num(), HeldRigs.Num())) { return false; }
	TArray<float> InitialTimes;
	TArray<float> NormalDeltas;
	for (USkeletalMeshComponent* Rig : NormalRigs) { InitialTimes.Add(Rig->GetPosition()); }
	const auto FindShip = [](AOverseasDioramaStage* InStage)
	{
		TArray<UStaticMeshComponent*> Meshes;
		InStage->GetComponents(Meshes);
		for (UStaticMeshComponent* Mesh : Meshes)
		{
			if (Mesh->GetStaticMesh() && Mesh->GetStaticMesh()->GetName() == TEXT("SM_Cargo_Ship")) { return Mesh; }
		}
		return static_cast<UStaticMeshComponent*>(nullptr);
	};
	UStaticMeshComponent* NormalShip = FindShip(Normal);
	UStaticMeshComponent* HeldShip = FindShip(Held);
	if (!TestNotNull(TEXT("normal port ship"), NormalShip) || !TestNotNull(TEXT("held port ship"), HeldShip)) { return false; }
	Held->SetProductionSpeedMultiplier(2.f);
	Normal->Tick(0.1f);
	Held->Tick(0.1f);
	int32 MovingRigs = 0;
	for (int32 Index = 0; Index < NormalRigs.Num(); ++Index)
	{
		const float NormalDelta = NormalRigs[Index]->GetPosition() - InitialTimes[Index];
		const float HeldDelta = HeldRigs[Index]->GetPosition() - InitialTimes[Index];
		NormalDeltas.Add(NormalDelta);
		TestEqual(TEXT("skeletal progress is doubled without rewinding"), HeldDelta, NormalDelta * 2.f, 0.0001f);
		MovingRigs += NormalDelta > 0.f ? 1 : 0;
	}
	TestEqual(TEXT("running pump and excavator both move"), MovingRigs, 2);
	const FDioramaLiveCamera NormalCamera = Normal->GetLiveCameraCurrent();
	const FDioramaLiveCamera HeldCamera = Held->GetLiveCameraCurrent();
	TestEqual(TEXT("intro camera duration unchanged"), HeldCamera.DistM, NormalCamera.DistM, 0.00001);
	TestTrue(TEXT("intro target unchanged"), HeldCamera.TargetM.Equals(NormalCamera.TargetM, 0.00001));
	TestTrue(TEXT("port ship bobbing stays at real time"), HeldShip->GetRelativeLocation().Equals(NormalShip->GetRelativeLocation(), 0.0001));
	Normal->Tick(0.1f);
	TArray<UStaticMeshComponent*> NormalMeshes;
	TArray<UStaticMeshComponent*> HeldMeshes;
	Normal->GetComponents(NormalMeshes);
	Held->GetComponents(HeldMeshes);
	int32 FactoryTrucks = 0;
	for (int32 Index = 0; Index < NormalMeshes.Num(); ++Index)
	{
		if (NormalMeshes[Index]->GetStaticMesh() && NormalMeshes[Index]->GetStaticMesh()->GetName() == TEXT("SM_Truck_Large"))
		{
			if (!TestTrue(TEXT("matching factory truck exists"), HeldMeshes.IsValidIndex(Index))) { return false; }
			TestTrue(TEXT("factory truck advances twice as far in same wall time"),
				HeldMeshes[Index]->GetRelativeLocation().Equals(NormalMeshes[Index]->GetRelativeLocation(), 0.001));
			++FactoryTrucks;
		}
	}
	TestTrue(TEXT("factory clock comparison includes truck"), FactoryTrucks > 0);
	Held->SetProductionSpeedMultiplier(1.f);
	for (int32 Index = 0; Index < HeldRigs.Num(); ++Index) { InitialTimes[Index] = HeldRigs[Index]->GetPosition(); }
	Held->Tick(0.1f);
	for (int32 Index = 0; Index < HeldRigs.Num(); ++Index)
	{
		TestEqual(TEXT("release returns each rig to normal delta"), HeldRigs[Index]->GetPosition() - InitialTimes[Index],
			NormalDeltas[Index], 0.0001f);
	}
	Held->SetProductionSpeedMultiplier(2.f);
	Held->StopLive();
	TestEqual(TEXT("stop clears multiplier"), Held->GetProductionSpeedMultiplier(), 1.f);
	const float StoppedPosition = HeldRigs.Last()->GetPosition();
	Held->Tick(0.1f);
	TestEqual(TEXT("stop freezes rigs"), HeldRigs.Last()->GetPosition(), StoppedPosition);
	Held->BuildFor(Spec, true);
	Held->SetProductionSpeedMultiplier(2.f);
	TestEqual(TEXT("miniature cannot be accelerated"), Held->GetProductionSpeedMultiplier(), 1.f);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FOverseasStageAdditionFeedbackTest, "CGR.Overseas.Stage.AdditionFeedbackLifecycle",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::ProductFilter)
bool FOverseasStageAdditionFeedbackTest::RunTest(const FString& Parameters)
{
	FDioStageFixture Fixture;
	AOverseasDioramaStage* Stage = Fixture.Spawn();
	if (!TestNotNull(TEXT("stage"), Stage)) { return false; }
	const bool bWasReduced = FMotionGate::IsReduced();
	FMotionGate::SetReduced(false);
	FOverseasDioramaSpec Spec = OverseasDioramaTestSpecs::Korea4();
	Spec.Factory.Slots.SetNum(3);
	Stage->BuildFor(Spec, false);
	Stage->StartLive(NewObject<UTextureRenderTarget2D>(Stage));
	Stage->FocusModule(EDioramaModule::Factory, true);
	const auto BurstCount = [Stage]()
	{
		TArray<UProceduralMeshComponent*> Meshes;
		Stage->GetComponents(Meshes);
		return Meshes.FilterByPredicate([](const UProceduralMeshComponent* Mesh)
		{
			return Mesh->ComponentHasTag(TEXT("DioramaAdditionBurst"));
		}).Num();
	};
	TestEqual(TEXT("initial open has no addition burst"), BurstCount(), 0);
	Spec.Factory.Slots.Add(EDioramaSlotState::Empty);
	Stage->BuildFor(Spec, false);
	TestEqual(TEXT("new factory bay has one local burst"), BurstCount(), 1);
	Stage->SetProductionSpeedMultiplier(2.f);
	Stage->Tick(0.25f);
	TestEqual(TEXT("production boost does not shorten addition feedback"), BurstCount(), 1);
	Stage->Tick(0.45f);
	TestEqual(TEXT("completed burst components are removed"), BurstCount(), 0);
	Stage->BuildFor(Spec, false);
	TestEqual(TEXT("same state refresh does not replay"), BurstCount(), 0);
	Spec.Factory.Slots.Add(EDioramaSlotState::Empty);
	Stage->BuildFor(Spec, false);
	Stage->StopLive();
	TestEqual(TEXT("closing removes unfinished burst"), BurstCount(), 0);
	Stage->StartLive(NewObject<UTextureRenderTarget2D>(Stage));
	FMotionGate::SetReduced(true);
	Spec.Factory.Slots.Add(EDioramaSlotState::Empty);
	Stage->BuildFor(Spec, false);
	TestEqual(TEXT("reduced motion does not create 3D burst"), BurstCount(), 0);
	FMotionGate::SetReduced(false);
	Stage->StopLive();
	Spec = FOverseasDioramaSpec();
	Spec.Country = ECountryType::Australia;
	Spec.Mine.bPresent = true;
	Spec.Mine.Units.Add(OverseasDioramaTestSpecs::Unit(EResourceType::IronOre, EDioramaSlotState::Empty, 0.f));
	Spec.Mine.RateTier = 0;
	Stage->BuildFor(Spec, false);
	Stage->StartLive(NewObject<UTextureRenderTarget2D>(Stage));
	Stage->FocusModule(EDioramaModule::Mine, true);
	Spec.Mine.Units[0].State = EDioramaSlotState::Running;
	Stage->BuildFor(Spec, false);
	TestEqual(TEXT("installing base drill highlights its slot"), BurstCount(), 1);
	Stage->StopLive();
	Spec.Mine.RateTier = 1;
	Spec.Mine.Units[0].State = EDioramaSlotState::Empty;
	Stage->BuildFor(Spec, false);
	Stage->StartLive(NewObject<UTextureRenderTarget2D>(Stage));
	Stage->FocusModule(EDioramaModule::Mine, true);
	TArray<USkeletalMeshComponent*> Equipment;
	Stage->GetComponents(Equipment);
	const FVector OriginalEquipmentScale = Equipment.Num() ? Equipment[0]->GetRelativeScale3D() : FVector::ZeroVector;
	Spec.Mine.Units[0].State = EDioramaSlotState::Running;
	Stage->BuildFor(Spec, false);
	TestEqual(TEXT("installing excavator highlights only installed unit"), BurstCount(), 1);
	Equipment.Reset();
	Stage->GetComponents(Equipment);
	TestTrue(TEXT("new excavator begins smaller"), Equipment.Num() == 1
		&& Equipment[0]->GetRelativeScale3D().GetMin() < OriginalEquipmentScale.GetMin());
	Stage->StopLive();
	const FVector RestScale = Equipment.Num() ? Equipment[0]->GetRelativeScale3D() : FVector::ZeroVector;
	Stage->BuildFor(Spec, false);
	Equipment.Reset();
	Stage->GetComponents(Equipment);
	TestTrue(TEXT("closing restores authored equipment scale"), Equipment.Num() == 1
		&& Equipment[0]->GetRelativeScale3D().Equals(RestScale));
	TestEqual(TEXT("closed rebuild never emits addition"), BurstCount(), 0);
	FMotionGate::SetReduced(bWasReduced);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FOverseasStageFocusMissingTest, "CGR.Overseas.Stage.FocusMissingModule",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)
bool FOverseasStageFocusMissingTest::RunTest(const FString& Parameters)
{
	FDioStageFixture Fixture;
	AOverseasDioramaStage* Stage = Fixture.Spawn();
	if (!TestNotNull(TEXT("stage"), Stage)) { return false; }
	Stage->BuildFor(OverseasDioramaTestSpecs::UsaPortOnly(), false);
	Stage->FocusModule(EDioramaModule::Factory, true);
	const FDioramaLiveCamera Goal = Stage->GetLiveCameraGoal();
	TestTrue(TEXT("port rect center"), Goal.TargetM.Equals(FVector(0.0, 0.0, 1.5), 0.01));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FOverseasStageCameraDistanceTest, "CGR.Overseas.Stage.CameraDistance",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)
bool FOverseasStageCameraDistanceTest::RunTest(const FString& Parameters)
{
	using S = EDioramaSlotState;
	FDioStageFixture Fixture;
	AOverseasDioramaStage* Stage = Fixture.Spawn();
	if (!TestNotNull(TEXT("stage"), Stage)) { return false; }

	Stage->BuildFor(OverseasDioramaTestSpecs::Korea4(), false);
	Stage->FocusModule(EDioramaModule::Factory, true);
	TestEqual(TEXT("factory 110"), Stage->GetLiveCameraGoal().DistM, 110.0, 0.001);

	FOverseasDioramaSpec One;
	One.Country = ECountryType::Australia;
	OverseasDioramaTestSpecs::AddMine(One, { OverseasDioramaTestSpecs::Unit(EResourceType::IronOre, S::Empty, 0.f) }, 0, 0, 0);
	Stage->BuildFor(One, false);
	Stage->FocusModule(EDioramaModule::Mine, true);
	TestEqual(TEXT("mine 1 unit"), Stage->GetLiveCameraGoal().DistM, 66.0, 0.001);

	Stage->BuildFor(OverseasDioramaTestSpecs::SaudiRefinery(), false);
	Stage->FocusModule(EDioramaModule::Mine, true);
	TestEqual(TEXT("mine 5 units frame the longer width"), Stage->GetLiveCameraGoal().DistM, 68.08, 0.001);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FOverseasStageLiveFramingTest, "CGR.Overseas.Stage.LiveFraming",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)
bool FOverseasStageLiveFramingTest::RunTest(const FString& Parameters)
{
	FDioStageFixture Fixture;
	AOverseasDioramaStage* Stage = Fixture.Spawn();
	if (!TestNotNull(TEXT("stage"), Stage)) { return false; }
	USceneCaptureComponent2D* Capture = Cast<USceneCaptureComponent2D>(Stage->GetDefaultSubobjectByName(TEXT("LiveCapture")));
	if (!TestNotNull(TEXT("live camera"), Capture)) { return false; }
	const USceneComponent* Content = Cast<USceneComponent>(Stage->GetDefaultSubobjectByName(TEXT("ContentRoot")));
	if (!TestNotNull(TEXT("model content root"), Content)) { return false; }
	UTextureRenderTarget2D* Target = NewObject<UTextureRenderTarget2D>(GetTransientPackage());
	Target->RenderTargetFormat = RTF_RGBA16f;
	Target->ClearColor = FLinearColor(0.f, 0.f, 0.f, 1.f);
	Target->InitAutoFormat(1144, 1290);
	const FString Dir = FPaths::ProjectSavedDir() / TEXT("OverseasDiorama/Framing");
	IFileManager::Get().MakeDirectory(*Dir, true);
	FOverseasDioramaSpec OneMine;
	OneMine.Country = ECountryType::Australia;
	OverseasDioramaTestSpecs::AddMine(OneMine,
		{ OverseasDioramaTestSpecs::Unit(EResourceType::IronOre, EDioramaSlotState::Empty, 0.f) }, 0, 0, 0);
	FOverseasDioramaSpec MaxOreMine = OneMine;
	MaxOreMine.Mine.RateTier = 3;
	MaxOreMine.Mine.StorageTier = 3;
	MaxOreMine.Mine.Units[0].State = EDioramaSlotState::Running;
	MaxOreMine.Mine.Units[0].Fill01 = 0.8f;
	FOverseasDioramaSpec NineOreMine = MaxOreMine;
	for (int32 LineIndex = 1; LineIndex < 9; ++LineIndex)
	{
		NineOreMine.Mine.Units.Add(OverseasDioramaTestSpecs::Unit(EResourceType::IronOre, EDioramaSlotState::Running, 0.8f));
	}
	const TPair<const TCHAR*, FOverseasDioramaSpec> Cases[] = {
		{ TEXT("AU1"), OneMine },
		{ TEXT("AU_max"), MaxOreMine },
		{ TEXT("AU9_max"), NineOreMine },
		{ TEXT("KR1"), OverseasDioramaTestSpecs::Factory(ECountryType::Korea, ECompanyType::Electronics,
			{ EDioramaSlotState::Empty }, 0, 0, 0, 0) },
		{ TEXT("KR4"), OverseasDioramaTestSpecs::Korea4() },
		{ TEXT("JP6"), OverseasDioramaTestSpecs::Japan6() },
		{ TEXT("US_port_only"), OverseasDioramaTestSpecs::UsaPortOnly() },
		{ TEXT("SA"), OverseasDioramaTestSpecs::SaudiRefinery() },
		{ TEXT("BR"), OverseasDioramaTestSpecs::BrazilMine() }
	};
	for (const auto& Case : Cases)
	{
		Stage->BuildFor(Case.Value, false);
		Stage->StartLive(Target);
		Stage->FocusModule(Case.Value.PrimaryModule(), false);
		for (const FIntPoint Size : { FIntPoint(1144, 1290), FIntPoint(1600, 1290), FIntPoint(700, 645) })
		{
			Target->ResizeTarget(Size.X, Size.Y);
			Stage->Tick(0.f);
			Stage->CaptureLiveFrameNow();
			const FTransform CameraTransform = Capture->GetComponentTransform();
			const double HalfH = FMath::Tan(FMath::DegreesToRadians(Capture->FOVAngle * 0.5));
			const double HalfV = HalfH * Size.Y / Size.X;
			FBox2D Projected(ForceInit);
			bool bAllInFront = true;
			const auto ProjectPoint = [&Projected, &bAllInFront, &CameraTransform, HalfH, HalfV](const FVector& Point)
			{
				const FVector P = CameraTransform.InverseTransformPosition(Point);
				bAllInFront &= P.X > 0.0;
				if (P.X > 0.0) { Projected += FVector2D(P.Y / (P.X * HalfH), P.Z / (P.X * HalfV)); }
			};
			TArray<UPrimitiveComponent*> Meshes;
			Stage->GetComponents(Meshes);
			for (const float Elapsed : { 0.f, 0.75f, 1.5f, 5.25f })
			{
				Stage->Tick(Elapsed);
				for (UPrimitiveComponent* Component : Meshes)
				{
					// 카메라 프러스텀 등 에디터 시각화는 실제 촬영 대상 모형이 아니다.
					if (!Component->IsAttachedTo(Content)) { continue; }
					if (UProceduralMeshComponent* Mesh = Cast<UProceduralMeshComponent>(Component))
					{
						for (int32 SectionIndex = 0; SectionIndex < Mesh->GetNumSections(); ++SectionIndex)
						{
							const FProcMeshSection* Section = Mesh->GetProcMeshSection(SectionIndex);
							if (!Section) { continue; }
							for (const FProcMeshVertex& Vertex : Section->ProcVertexBuffer)
							{
								ProjectPoint(Mesh->GetComponentTransform().TransformPosition(Vertex.Position));
							}
						}
					}
					else
					{
						const FBox Bounds = Component->CalcBounds(FTransform::Identity).GetBox();
						for (int32 Corner = 0; Corner < 8; ++Corner)
						{
							const FVector Point((Corner & 1) ? Bounds.Max.X : Bounds.Min.X,
								(Corner & 2) ? Bounds.Max.Y : Bounds.Min.Y, (Corner & 4) ? Bounds.Max.Z : Bounds.Min.Z);
							ProjectPoint(Component->GetComponentTransform().TransformPosition(Point));
						}
					}
				}
			}
			const FString Label = FString::Printf(TEXT("%s_%dx%d"), Case.Key, Size.X, Size.Y);
			const double Coverage = Projected.GetSize().GetMax() * 0.5;
			TestTrue(*FString::Printf(TEXT("%s keeps the model inside the view: %s .. %s"), *Label,
				*Projected.Min.ToString(), *Projected.Max.ToString()), bAllInFront && Projected.bIsValid &&
				Projected.Min.X >= -0.96 && Projected.Min.Y >= -0.96 && Projected.Max.X <= 0.96 && Projected.Max.Y <= 0.96);
			TestTrue(*FString::Printf(TEXT("%s fills at least 72 percent on one axis (%.3f)"), *Label, Coverage), Coverage >= 0.72);
			AddInfo(FString::Printf(TEXT("%s model span %.3f, horizontal FOV %.2f"), *Label, Coverage, Capture->FOVAngle));
			if (FApp::CanEverRender())
			{
				DioWarmUpRendering();
				Stage->CaptureLiveFrameNow();
				FlushRenderingCommands();
				float OpaqueRatio = 0.f;
				TestTrue(*Label, DioSaveTarget(Target, Dir / (Label + TEXT(".png")), OpaqueRatio));
			}
		}
		Stage->PlayIntro();
		Stage->Tick(0.25f);
		Target->ResizeTarget(1144, 1290);
		Stage->Tick(0.f);
		TestTrue(TEXT("intro retains a more distant camera"), Stage->GetLiveCameraCurrent().DistM > Stage->GetLiveCameraGoal().DistM);
		Stage->Tick(1.25f);
		TestTrue(TEXT("intro settles at the framing goal"),
			Stage->GetLiveCameraCurrent().TargetM.Equals(Stage->GetLiveCameraGoal().TargetM, 0.01)
			&& FMath::IsNearlyEqual(Stage->GetLiveCameraCurrent().DistM, Stage->GetLiveCameraGoal().DistM, 0.01));
	}
	Stage->StopLive();
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FOverseasRenderProbeTest, "CGR.Overseas.Render.Probe",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)
bool FOverseasRenderProbeTest::RunTest(const FString& Parameters)
{
	if (!FApp::CanEverRender())
	{
		AddInfo(TEXT("렌더 없는 실행이라 탐침 생략(-d3d12 -RenderOffscreen 으로 실행)"));
		return true;
	}
	TSharedRef<FDioStageFixture> Fixture = MakeShared<FDioStageFixture>(true);
	AOverseasDioramaStage* Stage = Fixture->Spawn();
	if (!TestNotNull(TEXT("stage"), Stage)) { return false; }

	const FString Dir = FPaths::ProjectSavedDir() / TEXT("OverseasDiorama/Probe");
	IFileManager::Get().MakeDirectory(*Dir, true);
	FOverseasDioramaSpec OreMine;
	OreMine.Country = ECountryType::Australia;
	OverseasDioramaTestSpecs::AddMine(OreMine,
		{ OverseasDioramaTestSpecs::Unit(EResourceType::IronOre, EDioramaSlotState::Running, 0.8f) }, 1, 1, 0);
	FOverseasDioramaSpec MaxOreMine = OreMine;
	MaxOreMine.Mine.RateTier = 3;
	MaxOreMine.Mine.StorageTier = 3;
	FOverseasDioramaSpec StarterMine = OreMine;
	StarterMine.Mine.RateTier = 0;
	StarterMine.Mine.StorageTier = 0;
	int32 CycleLines = 1;
	FParse::Value(FCommandLine::Get(), TEXT("-DioramaExcavatorCycleLines="), CycleLines);
	if (CycleLines < 1 || CycleLines > 9)
	{
		AddError(TEXT("-DioramaExcavatorCycleLines accepts 1 through 9"));
		return false;
	}
	FOverseasDioramaSpec CycleMine = MaxOreMine;
	const TCHAR* CycleKey = TEXT("AU_rate3");
	const TCHAR* CycleFolder = TEXT("ExcavatorCycle");
	if (CycleLines == 2)
	{
		CycleMine = FOverseasDioramaSpec();
		CycleMine.Country = ECountryType::Australia;
		OverseasDioramaTestSpecs::AddMine(CycleMine,
			{ OverseasDioramaTestSpecs::Unit(EResourceType::IronOre, EDioramaSlotState::Running, 0.35f),
			  OverseasDioramaTestSpecs::Unit(EResourceType::Lithium, EDioramaSlotState::Running, 0.6f) }, 3, 1, 0);
		CycleKey = TEXT("AU_two_mines");
		CycleFolder = TEXT("ExcavatorCycle_AU_two_mines");
	}
	else if (CycleLines == 3)
	{
		CycleMine = FOverseasDioramaSpec();
		CycleMine.Country = ECountryType::SouthAfrica;
		OverseasDioramaTestSpecs::AddMine(CycleMine,
			{ OverseasDioramaTestSpecs::Unit(EResourceType::Gold, EDioramaSlotState::Running, 0.35f),
			  OverseasDioramaTestSpecs::Unit(EResourceType::RareEarth, EDioramaSlotState::Running, 0.6f),
			  OverseasDioramaTestSpecs::Unit(EResourceType::DiamondOre, EDioramaSlotState::Running, 0.8f) }, 3, 1, 0);
		CycleKey = TEXT("ZA_three_mines");
		CycleFolder = TEXT("ExcavatorCycle_ZA_three_mines");
	}
	else if (CycleLines > 3)
	{
		CycleMine = FOverseasDioramaSpec();
		CycleMine.Country = ECountryType::Australia;
		TArray<FDioramaMineUnit> Units;
		for (int32 LineIndex = 0; LineIndex < CycleLines; ++LineIndex)
		{
			Units.Add(OverseasDioramaTestSpecs::Unit(EResourceType::IronOre,
				EDioramaSlotState::Running, 0.35f + 0.05f * LineIndex));
		}
		OverseasDioramaTestSpecs::AddMine(CycleMine, MoveTemp(Units), 3, 1, 0);
		CycleKey = TEXT("AU_grid_mines");
		CycleFolder = TEXT("ExcavatorCycle_AU_grid_mines");
	}

	const TPair<const TCHAR*, FOverseasDioramaSpec> Cases[] = {
		{ TEXT("KR4"), OverseasDioramaTestSpecs::Korea4() },
		{ TEXT("JP6"), OverseasDioramaTestSpecs::Japan6() },
		{ TEXT("US3"), OverseasDioramaTestSpecs::Usa3() },
		{ TEXT("SA_refinery"), OverseasDioramaTestSpecs::SaudiRefinery() },
		{ TEXT("US_port_only"), OverseasDioramaTestSpecs::UsaPortOnly() },
		{ TEXT("BR_mine"), OverseasDioramaTestSpecs::BrazilMine() },
		{ TEXT("AU_starter_drill"), StarterMine },
		{ TEXT("AU_rate1"), OreMine },
		{ CycleKey, CycleMine },
	};

	UTextureRenderTarget2D* Live = NewObject<UTextureRenderTarget2D>(GetTransientPackage());
	Live->RenderTargetFormat = RTF_RGBA16f;
	Live->ClearColor = FLinearColor(0.f, 0.f, 0.f, 1.f);
	Live->InitAutoFormat(CycleLines > 1 ? 1600 : 1200, CycleLines > 1 ? 1000 : 900);
	Live->UpdateResourceImmediate(true);

	for (const TPair<const TCHAR*, FOverseasDioramaSpec>& Case : Cases)
	{
		Stage->BuildFor(Case.Value, true);
		UTextureRenderTarget2D* Still = nullptr;
		FDioramaStillInfo Info;
		DioWarmUpRendering();
		if (!TestTrue(FString::Printf(TEXT("%s still capture"), Case.Key), Stage->CaptureStill(Still, Info)))
		{
			continue;
		}
		DioWarmUpRendering();
		Stage->CaptureStill(Still, Info);
		FlushRenderingCommands();
		float StillRatio = 0.f;
		FBox2D OpaqueBounds(ForceInit);
		TestTrue(FString::Printf(TEXT("%s still png"), Case.Key), DioSaveTarget(Still, Dir / FString::Printf(TEXT("%s_still.png"), Case.Key), StillRatio, &OpaqueBounds));
		const FBox2D& Projected = Info.ContentBoundsPx;
		TestTrue(FString::Printf(TEXT("%s projected bounds contain rendered opaque pixels"), Case.Key),
			Projected.bIsValid && OpaqueBounds.bIsValid && OpaqueBounds.Min.X >= Projected.Min.X - 2.0
			&& OpaqueBounds.Min.Y >= Projected.Min.Y - 2.0 && OpaqueBounds.Max.X <= Projected.Max.X + 2.0
			&& OpaqueBounds.Max.Y <= Projected.Max.Y + 2.0);
		TestTrue(FString::Printf(TEXT("%s label edge follows visible bottom (projected %.2f / pixels %.2f)"),
			Case.Key, Projected.Max.Y, OpaqueBounds.Max.Y), FMath::Abs(Projected.Max.Y - OpaqueBounds.Max.Y) <= 2.0);
		const FString BoundsJson = FString::Printf(TEXT("{\"projected\":[%.4f,%.4f,%.4f,%.4f],\"opaque\":[%.4f,%.4f,%.4f,%.4f]}"),
			Projected.Min.X, Projected.Min.Y, Projected.Max.X, Projected.Max.Y,
			OpaqueBounds.Min.X, OpaqueBounds.Min.Y, OpaqueBounds.Max.X, OpaqueBounds.Max.Y);
		TestTrue(TEXT("still geometry/pixel evidence saved"), FFileHelper::SaveStringToFile(BoundsJson,
			*(Dir / FString::Printf(TEXT("%s_bounds.json"), Case.Key)), FFileHelper::EEncodingOptions::ForceUTF8));
		TestTrue(FString::Printf(TEXT("%s still coverage %.2f"), Case.Key, StillRatio), StillRatio > 0.15f && StillRatio < 0.85f);
		AddInfo(FString::Printf(TEXT("%s still %dx%d pivot(%.1f,%.1f) coverage %.2f"), Case.Key, Info.SizePx.X, Info.SizePx.Y, Info.PivotPx.X, Info.PivotPx.Y, StillRatio));

		Stage->BuildFor(Case.Value, false);
		Stage->StartLive(Live);
		Stage->FocusModule(Case.Value.PrimaryModule(), true);
		DioWarmUpRendering();
		Stage->CaptureLiveFrameNow();
		FlushRenderingCommands();
		float LiveRatio = 0.f;
		TestTrue(FString::Printf(TEXT("%s live png"), Case.Key), DioSaveTarget(Live, Dir / FString::Printf(TEXT("%s_live.png"), Case.Key), LiveRatio));
		TestTrue(FString::Printf(TEXT("%s live coverage %.2f"), Case.Key, LiveRatio), LiveRatio > 0.10f);
		if (FCString::Strcmp(Case.Key, TEXT("AU_starter_drill")) == 0)
		{
			uint32 FirstDrillPixels = 0;
			uint32 NextDrillPixels = 0;
			Stage->Tick(0.13f);
			Stage->CaptureLiveFrameNow();
			FlushRenderingCommands();
			TestTrue(TEXT("first working drill frame saved"), DioSaveTarget(Live,
				Dir / TEXT("AU_starter_drill_working_0.png"), LiveRatio, nullptr, &FirstDrillPixels));
			Stage->Tick(0.17f);
			Stage->CaptureLiveFrameNow();
			FlushRenderingCommands();
			TestTrue(TEXT("next working drill frame saved"), DioSaveTarget(Live,
				Dir / TEXT("AU_starter_drill_working_1.png"), LiveRatio, nullptr, &NextDrillPixels));
			TestTrue(TEXT("starter drilling changes the rendered image"), FirstDrillPixels != NextDrillPixels);
			TSharedRef<FDioStageFixture> DrillFixture = MakeShared<FDioStageFixture>(true);
			AOverseasDioramaStage* DrillStage = DrillFixture->Spawn();
			if (TestNotNull(TEXT("drill cycle stage"), DrillStage))
			{
				UTextureRenderTarget2D* DrillTarget = NewObject<UTextureRenderTarget2D>(GetTransientPackage());
				DrillTarget->RenderTargetFormat = RTF_RGBA16f;
				DrillTarget->ClearColor = FLinearColor(0.f, 0.f, 0.f, 1.f);
				DrillTarget->InitAutoFormat(1200, 900);
				DrillTarget->UpdateResourceImmediate(true);
				DrillStage->BuildFor(Case.Value, false);
				DrillStage->StartLive(DrillTarget);
				DrillStage->FocusModule(EDioramaModule::Mine, true);
				FAutomationTestFramework::Get().EnqueueLatentCommand(MakeShared<FDrillCycleCommand>(
					this, DrillFixture, DrillStage, DrillTarget, Dir));
			}
		}
		if (FCString::Strcmp(Case.Key, CycleKey) == 0)
		{
			TArray<UProceduralMeshComponent*> SoilClods;
			TArray<UProceduralMeshComponent*> ProceduralMeshes;
			Stage->GetComponents(ProceduralMeshes);
			for (UProceduralMeshComponent* Mesh : ProceduralMeshes)
			{
				if (Mesh->ComponentHasTag(TEXT("ExcavatorSoilClod"))) { SoilClods.Add(Mesh); }
			}
			TestEqual(FString::Printf(TEXT("%s independent discharge clods"), CycleKey), SoilClods.Num(), CycleLines * 5);
			TArray<USkeletalMeshComponent*> Excavators;
			TArray<USkeletalMeshComponent*> SkeletalMeshes;
			Stage->GetComponents(SkeletalMeshes);
			for (USkeletalMeshComponent* MeshComponent : SkeletalMeshes)
			{
				if (MeshComponent->GetSkeletalMeshAsset() && MeshComponent->GetSkeletalMeshAsset()->GetName() == TEXT("SK_CrawlerExcavator_Upper"))
				{
					Excavators.Add(MeshComponent);
				}
			}
			if (TestEqual(FString::Printf(TEXT("%s animated excavator count"), CycleKey), Excavators.Num(), CycleLines))
			{
				USkeletalMeshComponent* Excavator = Excavators[0];
				const UAnimSingleNodeInstance* SingleNode = Excavator->GetSingleNodeInstance();
				const UAnimSequence* DigAnimation = SingleNode ? Cast<UAnimSequence>(SingleNode->GetAnimationAsset()) : nullptr;
				if (TestNotNull(TEXT("cycle dig sequence"), DigAnimation) &&
					TestTrue(TEXT("cycle valid play rate"), Excavator->GetPlayRate() > 0.f))
				{
					const double Duration = DigAnimation->GetPlayLength() / Excavator->GetPlayRate();
					constexpr double TargetFps = 30.0;
					const int32 FrameCount = FMath::CeilToInt(Duration * TargetFps) + 1;
					const double FrameStep = Duration / (FrameCount - 1);
					const FString CycleDir = Dir / CycleFolder;
					IFileManager::Get().MakeDirectory(*CycleDir, true);
					const FString Metadata = FString::Printf(TEXT("{\"duration_seconds\":%.6f,\"fps\":%.6f,\"frame_count\":%d,\"animation_length_seconds\":%.6f,\"play_rate\":%.6f}"),
						Duration, 1.0 / FrameStep, FrameCount, DigAnimation->GetPlayLength(), Excavator->GetPlayRate());
					TestTrue(TEXT("excavator cycle metadata saved"), FFileHelper::SaveStringToFile(Metadata,
						*(CycleDir / TEXT("metadata.json")), FFileHelper::EEncodingOptions::ForceUTF8));
					FAutomationTestFramework::Get().EnqueueLatentCommand(MakeShared<FExcavatorCycleCommand>(
						this, Fixture, Stage, Live, CycleDir, Duration, FrameCount, Excavators));
					continue;
				}
			}
		}
		Stage->StopLive();
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FOverseasStageIndustrialAssetsTest, "CGR.Overseas.Stage.IndustrialAssets",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)
bool FOverseasStageIndustrialAssetsTest::RunTest(const FString& Parameters)
{
	FDioStageFixture Fixture;
	AOverseasDioramaStage* Stage = Fixture.Spawn();
	if (!TestNotNull(TEXT("stage"), Stage)) { return false; }
	TArray<TWeakObjectPtr<UStaticMeshComponent>> PreviousProps;
	for (const FOverseasDioramaSpec& Spec : { OverseasDioramaTestSpecs::SaudiRefinery(),
		OverseasDioramaTestSpecs::BrazilMine(), OverseasDioramaTestSpecs::UsaPortOnly(), OverseasDioramaTestSpecs::Korea4() })
	{
		for (bool bMiniature : { false, true, false })
		{
			Stage->BuildFor(Spec, bMiniature);
			for (const auto& Previous : PreviousProps) { TestFalse(TEXT("rebuild destroys old industrial props"), Previous.IsValid()); }
			PreviousProps.Reset();
			TArray<UStaticMeshComponent*> Meshes;
			Stage->GetComponents(Meshes);
			TMap<FName, int32> IndustrialCounts;
			int32 TruckCount = 0;
			for (UStaticMeshComponent* Mesh : Meshes)
			{
				UStaticMesh* Asset = Mesh->GetStaticMesh();
				if (!Asset) { continue; }
				const bool bIndustrial = Asset->GetPathName().StartsWith(TEXT("/Game/Factory_1/"));
				const bool bTruck = Asset->GetName() == TEXT("SM_Truck_Large");
				const bool bMineStorage = Asset->GetFName() == TEXT("SM_tank_014") || Asset->GetFName() == TEXT("SM_tank_004");
				if (!bIndustrial && !bTruck) { continue; }
				TestEqual(TEXT("display meshes have no collision"), Mesh->GetCollisionEnabled(), ECollisionEnabled::NoCollision);
				TestTrue(TEXT("industrial display uses isolated light channels"), Mesh->LightingChannels.bChannel1 && !Mesh->LightingChannels.bChannel0);
				for (int32 MaterialIndex = 0; MaterialIndex < Mesh->GetNumMaterials(); ++MaterialIndex)
				{
					UMaterialInterface* DisplayMaterial = Mesh->GetMaterial(MaterialIndex);
					if (bMineStorage)
					{
						if (!TestNotNull(TEXT("storage toon material is loaded"), DisplayMaterial)) { continue; }
						TestTrue(TEXT("storage uses unlit toon shading instead of a specular hotspot"),
							DisplayMaterial->GetMaterial()->GetShadingModels().HasShadingModel(MSM_Unlit));
						float Brightness = 0.f;
						TestTrue(TEXT("storage brightness is bounded"), DisplayMaterial->GetScalarParameterValue(
							FMaterialParameterInfo(TEXT("Brightness")), Brightness) && Brightness > 0.f && Brightness < 1.f);
						TestTrue(TEXT("source storage material remains separate"), DisplayMaterial != Asset->GetMaterial(MaterialIndex));
					}
					else if (bTruck)
					{
						TestTrue(TEXT("factory truck uses the facility's unlit toon shading"), DisplayMaterial
							&& DisplayMaterial->GetMaterial()->GetShadingModels().HasShadingModel(MSM_Unlit));
					}
					else
					{
						TestTrue(TEXT("other original materials preserved"), DisplayMaterial == Asset->GetMaterial(MaterialIndex));
					}
				}
				if (bIndustrial)
				{
					TestNull(TEXT("Factory_1 materials use ordinary static mesh rendering"), Cast<UInstancedStaticMeshComponent>(Mesh));
					PreviousProps.Add(Mesh);
					++IndustrialCounts.FindOrAdd(Asset->GetFName());
					const FVector Scale = Mesh->GetRelativeScale3D();
					TestTrue(TEXT("prop proportions preserved"), Scale.X > 0 && FMath::IsNearlyEqual(Scale.X, Scale.Y) && FMath::IsNearlyEqual(Scale.X, Scale.Z));
					const FBox Placed = Asset->GetBoundingBox().TransformBy(Mesh->GetRelativeTransform());
					TestTrue(TEXT("prop rests on module floor"), FMath::IsNearlyZero(Placed.Min.Z, 0.01));
					TestTrue(TEXT("prop fits diorama scale"), Placed.GetSize().GetMax() < 650.0);
				}
				if (bTruck)
				{
					++TruckCount;
					const FVector Scale = Mesh->GetRelativeScale3D();
					TestTrue(TEXT("truck proportions preserved"), FMath::IsNearlyEqual(Scale.X, Scale.Y) && FMath::IsNearlyEqual(Scale.X, Scale.Z));
					const double TruckLength = Asset->GetBoundingBox().GetSize().X * Scale.X;
					TestTrue(TEXT("truck fits factory road"), TruckLength >= 450.0 && TruckLength <= 550.0);
					TestTrue(TEXT("truck rests on module floor"), FMath::IsNearlyZero(Asset->GetBoundingBox().TransformBy(Mesh->GetRelativeTransform()).Min.Z, 0.01));
				}
			}
			TMap<FName, int32> ExpectedAssets;
			if (Spec.Country == ECountryType::Saudi)
			{
				ExpectedAssets.Add(TEXT("SM_tank_004"), 10);
				ExpectedAssets.Add(TEXT("SM_tank_003"), 5);
			}
			else if (Spec.Country == ECountryType::Brazil) { ExpectedAssets.Add(TEXT("SM_tank_014"), 3); }
			TestEqual(TEXT("only intended industrial assets"), IndustrialCounts.Num(), ExpectedAssets.Num());
			for (const auto& Pair : ExpectedAssets)
			{
				TestEqual(FString::Printf(TEXT("%s instances"), *Pair.Key.ToString()), IndustrialCounts.FindRef(Pair.Key), Pair.Value);
			}
			const int32 ExpectedTrucks = !bMiniature && Spec.Factory.bPresent ? 1 : 0;
			TestEqual(TEXT("live and miniature truck population"), TruckCount, ExpectedTrucks);
			if (!bMiniature && TruckCount > 0)
			{
				UTextureRenderTarget2D* Target = NewObject<UTextureRenderTarget2D>(Stage);
				Stage->StartLive(Target);
				for (float Delta : { 0.2f, 1.4f, 6.0f })
				{
					Stage->Tick(Delta);
					for (UStaticMeshComponent* Mesh : Meshes)
					{
						if (Mesh->GetStaticMesh() && Mesh->GetStaticMesh()->GetName() == TEXT("SM_Truck_Large"))
						{
							TestTrue(TEXT("moving truck remains grounded after turning"), FMath::IsNearlyZero(
								Mesh->GetStaticMesh()->GetBoundingBox().TransformBy(Mesh->GetRelativeTransform()).Min.Z, 0.01));
						}
					}
				}
				Stage->StopLive();
			}
		}
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FOverseasStageContentBoundsTest, "CGR.Overseas.Stage.StillContentBounds",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)
bool FOverseasStageContentBoundsTest::RunTest(const FString& Parameters)
{
	FDioStageFixture Fixture;
	AOverseasDioramaStage* Stage = Fixture.Spawn();
	if (!TestNotNull(TEXT("stage"), Stage)) { return false; }
	for (const FOverseasDioramaSpec& Spec : { OverseasDioramaTestSpecs::Korea4(),
		OverseasDioramaTestSpecs::UsaPortOnly(), OverseasDioramaTestSpecs::BrazilMine() })
	{
		Stage->BuildFor(Spec, true);
		UTextureRenderTarget2D* Target = nullptr;
		FDioramaStillInfo First, Moved;
		TestTrue(TEXT("capture computes geometry metadata"), Stage->CaptureStill(Target, First));
		const FBox2D& Bounds = First.ContentBoundsPx;
		TestTrue(TEXT("visible geometry has a nonempty rectangle inside its texture"), Bounds.bIsValid
			&& Bounds.Min.X >= 0.0 && Bounds.Min.Y >= 0.0
			&& Bounds.Max.X <= First.SizePx.X && Bounds.Max.Y <= First.SizePx.Y
			&& Bounds.GetSize().X > 0.0 && Bounds.GetSize().Y > 0.0);
		TestTrue(TEXT("transparent frame padding is excluded"), Bounds.bIsValid
			&& Bounds.GetArea() < static_cast<double>(First.SizePx.X) * First.SizePx.Y * 0.95);
		const FVector InitialLocation = Stage->GetActorLocation();
		Stage->SetActorLocation(InitialLocation + FVector(11000.0, -7000.0, 9000.0));
		TestTrue(TEXT("capture after moving staging actor"), Stage->CaptureStill(Target, Moved));
		TestTrue(TEXT("world staging location cannot shift UI content bounds"),
			Moved.ContentBoundsPx.Min.Equals(Bounds.Min, 0.01) && Moved.ContentBoundsPx.Max.Equals(Bounds.Max, 0.01));
		Stage->SetActorLocation(InitialLocation);
		if (FApp::CanEverRender()) { FlushRenderingCommands(); }
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FOverseasStageStillTransformTest, "CGR.Overseas.Stage.StillTransformStability",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::ProductFilter)
bool FOverseasStageStillTransformTest::RunTest(const FString& Parameters)
{
	if (!FApp::CanEverRender())
	{
		AddError(TEXT("StillTransformStability requires a rendering RHI; run with -d3d12, not -nullrhi."));
		return false;
	}
	FDioStageFixture Fixture;
	AOverseasDioramaStage* Stage = Fixture.Spawn();
	if (!TestNotNull(TEXT("stage"), Stage)) { return false; }
	USceneComponent* Content = Cast<USceneComponent>(Stage->GetDefaultSubobjectByName(TEXT("ContentRoot")));
	if (!TestNotNull(TEXT("content root"), Content)) { return false; }
	for (const FOverseasDioramaSpec& Spec : { OverseasDioramaTestSpecs::UsaPortOnly(), OverseasDioramaTestSpecs::BrazilMine() })
	{
		Stage->BuildFor(Spec, true);
		TestTrue(TEXT("miniature height established before capture"), Content->GetRelativeScale3D().Equals(
			FVector(1.0, 1.0, AOverseasDioramaStage::StillHeightScale)));
		int32 TransformChanges = 0;
		const FDelegateHandle Handle = Content->TransformUpdated.AddLambda(
			[&TransformChanges](USceneComponent*, EUpdateTransformFlags, ETeleportType) { ++TransformChanges; });
		UTextureRenderTarget2D* Target = nullptr;
		FDioramaStillInfo Info;
		for (int32 CaptureIndex = 0; CaptureIndex < 3; ++CaptureIndex)
		{
			TestTrue(TEXT("repeated still capture"), Stage->CaptureStill(Target, Info));
			Fixture.World->SendAllEndOfFrameUpdates();
		}
		Content->TransformUpdated.Remove(Handle);
		TestNotNull(TEXT("capture allocated a render target"), Target);
		TestEqual(TEXT("capture never changes primitive parent transforms"), TransformChanges, 0);
		FlushRenderingCommands();
		Stage->BuildFor(Spec, false);
		TestTrue(TEXT("live rebuild restores normal proportions"), Content->GetRelativeScale3D().Equals(FVector::OneVector));
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FOverseasPortLoadingTest, "CGR.Overseas.Port.StockAndLoading",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)
bool FOverseasPortLoadingTest::RunTest(const FString& Parameters)
{
	FDioStageFixture Fixture;
	AOverseasDioramaStage* Stage = Fixture.Spawn();
	if (!TestNotNull(TEXT("stage"), Stage)) { return false; }
	FOverseasDioramaSpec Spec = OverseasDioramaTestSpecs::UsaPortOnly();
	Spec.Port.WarehouseQuantity = 1000;
	Stage->BuildFor(Spec, false);
	UTextureRenderTarget2D* Target = NewObject<UTextureRenderTarget2D>(GetTransientPackage());
	Target->RenderTargetFormat = RTF_RGBA16f;
	Target->ClearColor = FLinearColor(0.f, 0.f, 0.f, 1.f);
	Target->InitAutoFormat(1200, 900);
	Stage->StartLive(Target);
	const auto Advance = [Stage](float Seconds)
	{
		for (float T = 0.f; T < Seconds - 0.001f; T += 0.05f) { Stage->Tick(0.05f); }
	};
	const auto CargoCount = [Stage](bool bOnShip)
	{
		int32 Count = 0;
		TArray<UInstancedStaticMeshComponent*> Groups;
		Stage->GetComponents(Groups);
		for (UInstancedStaticMeshComponent* Group : Groups)
		{
			if (!Group->GetStaticMesh() || Group->GetStaticMesh()->GetName() != TEXT("SM_Cargo_Container")) { continue; }
			const UStaticMeshComponent* ParentMesh = Cast<UStaticMeshComponent>(Group->GetAttachParent());
			const bool bDeck = ParentMesh && ParentMesh->GetStaticMesh() && ParentMesh->GetStaticMesh()->GetName() == TEXT("SM_Cargo_Ship");
			if (bDeck != bOnShip) { continue; }
			for (int32 Index = 0; Index < Group->GetInstanceCount(); ++Index)
			{
				FTransform Transform;
				Group->GetInstanceTransform(Index, Transform);
				Count += Transform.GetScale3D().IsNearlyZero() ? 0 : 1;
			}
		}
		return Count;
	};
	const FString Dir = FPaths::ProjectSavedDir() / TEXT("OverseasDiorama/PortLoading");
	IFileManager::Get().MakeDirectory(*Dir, true);
	const auto Capture = [this, Stage, Target, &Dir](const TCHAR* Name)
	{
		if (!FApp::CanEverRender()) { return; }
		FAssetCompilingManager::Get().FinishAllCompilation();
		DioWarmUpRendering();
		Stage->CaptureLiveFrameNow();
		// 첫 렌더가 요청한 재질 셰이더까지 준비하고 같은 시점의 화면을 읽는다.
		DioWarmUpRendering();
		Stage->CaptureLiveFrameNow();
		FlushRenderingCommands();
		float Coverage = 0.f;
		TestTrue(FString::Printf(TEXT("capture %s"), Name), DioSaveTarget(Target, Dir / (FString(Name) + TEXT(".png")), Coverage));
		TestTrue(TEXT("capture contains the port"), Coverage > 0.1f);
	};
	TestEqual(TEXT("stock determines yard cargo"), CargoCount(false), OverseasDiorama::PortCargoCount(1000));
	TestEqual(TEXT("empty ship"), CargoCount(true), 0);
	Capture(TEXT("01_stock_1000"));
	Stage->PlayPortSale(0, 1000);
	TestFalse(TEXT("zero sale has no motion"), Stage->IsPortSalePlaying());
	Stage->PlayPortSale(900, 100);
	TestTrue(TEXT("successful sale starts loading"), Stage->IsPortSalePlaying());
	TestEqual(TEXT("sale does not erase cargo before pickup"), CargoCount(false), OverseasDiorama::PortCargoCount(1000));
	Advance(1.25f);
	Capture(TEXT("02_in_transit"));
	TestEqual(TEXT("not on deck before lowering"), CargoCount(true), 0);
	Advance(0.9f);
	TestTrue(TEXT("cranes deliver actual instances to ship"), CargoCount(true) > 0);
	TestEqual(TEXT("cargo conserved during loading"), CargoCount(true) + CargoCount(false), OverseasDiorama::PortCargoCount(1000));
	Capture(TEXT("03_loaded"));
	Advance(4.f);
	TestFalse(TEXT("partial sale finishes"), Stage->IsPortSalePlaying());
	TestEqual(TEXT("remaining warehouse reflected"), CargoCount(false), OverseasDiorama::PortCargoCount(100));
	TestEqual(TEXT("transported cargo leaves with ship"), CargoCount(true), 0);
	Capture(TEXT("04_remaining_100"));

	Stage->PlayPortSale(1, 99);
	Advance(2.5f);
	TestTrue(TEXT("sale remains active during voyage"), Stage->IsPortSalePlaying());
	Stage->PlayPortSale(9, 90);
	Stage->UpdatePortStock(120);
	Advance(12.f);
	TestFalse(TEXT("sale queued during voyage finishes"), Stage->IsPortSalePlaying());
	TestEqual(TEXT("voyage restock target preserved"), Stage->GetBuiltSpec().Port.WarehouseQuantity, int64(120));
	TestEqual(TEXT("queued sale settles to latest stock"), CargoCount(false), OverseasDiorama::PortCargoCount(120));
	TestEqual(TEXT("queued cargo shipped"), CargoCount(true), 0);
	Stage->UpdatePortStock(100);
	Stage->PlayPortSale(1, 99);
	Stage->PlayPortSale(1, 98);
	Advance(0.8f);
	Stage->UpdatePortStock(5000);
	Advance(8.f);
	TestFalse(TEXT("repeat sale and restock settle"), Stage->IsPortSalePlaying());
	TestEqual(TEXT("restock during animation is preserved"), CargoCount(false), OverseasDiorama::PortCargoCount(5000));
	Stage->PlayPortSale(4999, 1);
	Advance(0.8f);
	Stage->StopLive();
	TestFalse(TEXT("closing cancels cosmetic work"), Stage->IsPortSalePlaying());
	TestEqual(TEXT("closing settles latest stock"), CargoCount(false), 1);
	TestEqual(TEXT("closing clears transient deck cargo"), CargoCount(true), 0);
	Stage->StartLive(Target);
	Advance(1.f);
	TestFalse(TEXT("reopen does not replay sales"), Stage->IsPortSalePlaying());
	Stage->UpdatePortStock(1000000);
	Stage->PlayPortSale(1000000, 0);
	Advance(20.f);
	TestFalse(TEXT("max display all-sale finishes"), Stage->IsPortSalePlaying());
	TestEqual(TEXT("all-sale empties quay"), CargoCount(false), 0);
	Capture(TEXT("05_empty"));
	Stage->StopLive();
	return true;
}

#if WITH_EDITOR
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FOverseasPortRenderFinishTest, "CGR.Overseas.Port.RenderFinish",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)
bool FOverseasPortRenderFinishTest::RunTest(const FString& Parameters)
{
	if (!FApp::CanEverRender())
	{
		AddError(TEXT("Port.RenderFinish requires a rendering RHI."));
		return false;
	}
	FDioStageFixture Fixture(true);
	const bool bMobilePreview = FParse::Param(FCommandLine::Get(), TEXT("PortMobilePreview"));
	if (bMobilePreview) { Fixture.World->ChangeFeatureLevel(ERHIFeatureLevel::ES3_1, false); }
	AOverseasDioramaStage* Stage = Fixture.Spawn();
	if (!TestNotNull(TEXT("stage"), Stage)) { return false; }
	FOverseasDioramaSpec Spec = OverseasDioramaTestSpecs::UsaPortOnly();
	Spec.Port.WarehouseQuantity = 1000;
	Stage->BuildFor(Spec, false);
	USceneCaptureComponent2D* Capture = Cast<USceneCaptureComponent2D>(Stage->GetDefaultSubobjectByName(TEXT("LiveCapture")));
	if (!TestNotNull(TEXT("live capture"), Capture)) { return false; }
	UTextureRenderTarget2D* Target = NewObject<UTextureRenderTarget2D>(Stage);
	Target->RenderTargetFormat = RTF_RGBA16f;
	Target->ClearColor = FLinearColor(0.f, 0.f, 0.f, 1.f);
	Target->InitAutoFormat(1200, 900);
	Target->UpdateResourceImmediate(true);
	Stage->StartLive(Target);
	const ESceneCaptureSource FinishedSource = Capture->CaptureSource;
	const FString Dir = FPaths::ProjectSavedDir() / (bMobilePreview
		? TEXT("OverseasDiorama/PortFinish_ES31") : TEXT("OverseasDiorama/PortFinish"));
	AddInfo(FString::Printf(TEXT("port render feature level=%d"), static_cast<int32>(Fixture.World->GetFeatureLevel())));
	IFileManager::Get().MakeDirectory(*Dir, true);
	FAssetCompilingManager::Get().FinishAllCompilation();
	const auto ReadFrame = [this, Stage, Target, &Dir](const TCHAR* Name, TArray<FLinearColor>& Pixels)
	{
		DioWarmUpRendering();
		Stage->CaptureLiveFrameNow();
		DioWarmUpRendering();
		Stage->CaptureLiveFrameNow();
		FlushRenderingCommands();
		float Coverage = 0.f;
		TestTrue(FString::Printf(TEXT("%s saved"), Name), DioSaveTarget(Target, Dir / (FString(Name) + TEXT(".png")), Coverage));
		TestTrue(TEXT("port stays framed with transparent surround"), Coverage > 0.1f && Coverage < 0.8f);
		return Target->GameThread_GetRenderTargetResource()->ReadLinearColorPixels(Pixels);
	};
	const auto ClippedColorCount = [](const TArray<FLinearColor>& Pixels)
	{
		int32 Count = 0;
		for (const FLinearColor& Pixel : Pixels)
		{
			const float High = FMath::Max3(Pixel.R, Pixel.G, Pixel.B);
			const float Low = FMath::Min3(Pixel.R, Pixel.G, Pixel.B);
			Count += Pixel.A < 0.01f && High >= 0.99f && High - Low > 0.3f ? 1 : 0;
		}
		return Count;
	};
	TArray<FLinearColor> Before;
	TArray<FLinearColor> After;
	Capture->CaptureSource = SCS_SceneColorHDR;
	if (!ReadFrame(TEXT("01_before"), Before)) { return false; }
	Capture->CaptureSource = FinishedSource;
	if (!ReadFrame(TEXT("02_after"), After)) { return false; }
	int32 SoftEdges = 0;
	bool bClearCorners = true;
	for (int32 Index = 0; Index < After.Num(); ++Index)
	{
		const int32 X = Index % Target->SizeX;
		const int32 Y = Index / Target->SizeX;
		const FLinearColor& Pixel = After[Index];
		if ((X < 8 || X >= Target->SizeX - 8) && (Y < 8 || Y >= Target->SizeY - 8))
		{
			bClearCorners &= Pixel.A > 0.99f;
		}
		if (Pixel.A <= 0.02f || Pixel.A >= 0.98f || X == 0 || Y == 0 || X == Target->SizeX - 1 || Y == Target->SizeY - 1) { continue; }
		bool bNearOpaque = false;
		bool bNearClear = false;
		for (int32 DY = -1; DY <= 1; ++DY)
		{
			for (int32 DX = -1; DX <= 1; ++DX)
			{
				const float OriginalAlpha = Before[Index + DY * Target->SizeX + DX].A;
				bNearOpaque |= OriginalAlpha < 0.01f;
				bNearClear |= OriginalAlpha > 0.99f;
			}
		}
		SoftEdges += bNearOpaque && bNearClear ? 1 : 0;
	}
	TestTrue(TEXT("geometry edges have fractional coverage"), SoftEdges > 100);
	TestTrue(TEXT("all four transparent corners retain inverse alpha"), After.Num() > 0 && bClearCorners);
	TestTrue(TEXT("bright saturated surfaces retain color headroom"), ClippedColorCount(After) <= ClippedColorCount(Before) / 2);
	AddInfo(FString::Printf(TEXT("fractional-alpha pixels=%d; clipped-color pixels before=%d after=%d"),
		SoftEdges, ClippedColorCount(Before), ClippedColorCount(After)));
	Stage->PlayPortSale(900, 100);
	for (int32 Frame = 0; Frame < 43; ++Frame) { Stage->Tick(0.05f); }
	TArray<FLinearColor> Loaded;
	ReadFrame(TEXT("03_loaded"), Loaded);
	Stage->StopLive();
	Stage->BuildFor(OverseasDioramaTestSpecs::Korea4(), false);
	TestTrue(TEXT("factory keeps final linear color and spatial AA"), Capture->CaptureSource == SCS_FinalColorHDR && !Capture->ShowFlags.TemporalAA);
	TestTrue(TEXT("port color grading does not leak to factory"), Capture->PostProcessSettings.ColorGain.Equals(FVector4(1.f, 1.f, 1.f, 1.f)));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FOverseasFacilitySoftLightTest, "CGR.Overseas.Render.FacilitySoftLight",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)
bool FOverseasFacilitySoftLightTest::RunTest(const FString& Parameters)
{
	if (!FApp::CanEverRender()) { AddError(TEXT("FacilitySoftLight requires a rendering RHI.")); return false; }
	FDioStageFixture Fixture(true);
	AOverseasDioramaStage* Stage = Fixture.Spawn();
	if (!TestNotNull(TEXT("stage"), Stage)) { return false; }
	UMaterialInterface* ParentToon = LoadObject<UMaterialInterface>(nullptr,
		TEXT("/Game/CompanyGrowth/Characters/FunnyWorker/Shared/M_FunnyToon.M_FunnyToon"));
	if (!TestNotNull(TEXT("parent toon"), ParentToon)) { return false; }
	UTextureRenderTarget2D* Target = NewObject<UTextureRenderTarget2D>(Stage);
	Target->RenderTargetFormat = RTF_RGBA16f;
	Target->ClearColor = FLinearColor(0.f, 0.f, 0.f, 1.f);
	Target->InitAutoFormat(1144, 1290);
	Target->UpdateResourceImmediate(true);
	const FString Dir = FPaths::ProjectSavedDir() / TEXT("OverseasDiorama/FacilitySoftLight");
	IFileManager::Get().MakeDirectory(*Dir, true);
	const FName Scalars[] = { TEXT("Brightness"), TEXT("Saturation"), TEXT("ShadowThreshold"), TEXT("ShadowSoftness") };
	struct FMaterialSnapshot
	{
		UMaterialInstanceDynamic* Material = nullptr;
		float Values[UE_ARRAY_COUNT(Scalars)] = {};
		FLinearColor ShadowTint;
	};
	FOverseasDioramaSpec Mine = OverseasDioramaTestSpecs::BrazilMine();
	Mine.Mine.RateTier = 3;
	const TPair<const TCHAR*, FOverseasDioramaSpec> Cases[] = {
		{ TEXT("factory_KR"), OverseasDioramaTestSpecs::Korea4() },
		{ TEXT("factory_JP"), OverseasDioramaTestSpecs::Japan6() },
		{ TEXT("mine"), Mine }
	};
	for (const auto& Case : Cases)
	{
		Stage->BuildFor(Case.Value, false);
		Stage->StartLive(Target);
		TArray<FMaterialSnapshot> Snapshots;
		TSet<UMaterialInstanceDynamic*> Seen;
		TArray<UPrimitiveComponent*> Meshes;
		Stage->GetComponents(Meshes);
		for (UPrimitiveComponent* Mesh : Meshes)
		{
			for (int32 MaterialIndex = 0; MaterialIndex < Mesh->GetNumMaterials(); ++MaterialIndex)
			{
				UMaterialInstanceDynamic* Material = Cast<UMaterialInstanceDynamic>(Mesh->GetMaterial(MaterialIndex));
				if (!Material || Material->Parent != ParentToon || Seen.Contains(Material)) { continue; }
				Seen.Add(Material);
				FMaterialSnapshot& Snapshot = Snapshots.AddDefaulted_GetRef();
				Snapshot.Material = Material;
				for (int32 Index = 0; Index < UE_ARRAY_COUNT(Scalars); ++Index)
				{
					float DefaultValue = 0.f;
					TestTrue(TEXT("toon scalar exists"), Material->GetScalarParameterValue(FMaterialParameterInfo(Scalars[Index]), Snapshot.Values[Index])
						&& ParentToon->GetScalarParameterValue(FMaterialParameterInfo(Scalars[Index]), DefaultValue));
					Material->SetScalarParameterValue(Scalars[Index], Index == 0 ? 1.f : DefaultValue);
				}
				FLinearColor DefaultTint;
				TestTrue(TEXT("toon shadow tint exists"), Material->GetVectorParameterValue(FMaterialParameterInfo(TEXT("ShadowTint")), Snapshot.ShadowTint)
					&& ParentToon->GetVectorParameterValue(FMaterialParameterInfo(TEXT("ShadowTint")), DefaultTint));
				Material->SetVectorParameterValue(TEXT("ShadowTint"), DefaultTint);
			}
		}
		TestTrue(TEXT("fixture contains display toon materials"), Snapshots.Num() > 0);
		const auto ReadFrame = [&](const TCHAR* Suffix, TArray<FLinearColor>& Pixels)
		{
			FAssetCompilingManager::Get().FinishAllCompilation();
			DioWarmUpRendering();
			Stage->CaptureLiveFrameNow();
			DioWarmUpRendering();
			Stage->CaptureLiveFrameNow();
			FlushRenderingCommands();
			float Coverage = 0.f;
			TestTrue(TEXT("soft-light evidence saved"), DioSaveTarget(Target, Dir / (FString(Case.Key) + Suffix + TEXT(".png")), Coverage));
			return Target->GameThread_GetRenderTargetResource()->ReadLinearColorPixels(Pixels);
		};
		TArray<FLinearColor> Before;
		if (!ReadFrame(TEXT("_before"), Before)) { return false; }
		for (const FMaterialSnapshot& Snapshot : Snapshots)
		{
			for (int32 Index = 0; Index < UE_ARRAY_COUNT(Scalars); ++Index)
			{
				Snapshot.Material->SetScalarParameterValue(Scalars[Index], Snapshot.Values[Index]);
			}
			Snapshot.Material->SetVectorParameterValue(TEXT("ShadowTint"), Snapshot.ShadowTint);
		}
		TArray<FLinearColor> After;
		if (!ReadFrame(TEXT("_after"), After)) { return false; }
		TArray<float> BeforeLuma;
		TArray<float> AfterLuma;
		for (int32 Index = 0; Index < Before.Num(); ++Index)
		{
			if (Before[Index].A < 0.01f && After[Index].A < 0.01f)
			{
				BeforeLuma.Add(Before[Index].GetLuminance());
				AfterLuma.Add(After[Index].GetLuminance());
			}
		}
		if (!TestTrue(TEXT("opaque surface samples exist"), BeforeLuma.Num() > 1000)) { return false; }
		BeforeLuma.Sort();
		AfterLuma.Sort();
		const int32 PercentileIndex = FMath::FloorToInt((BeforeLuma.Num() - 1) * 0.95);
		const float BeforeP95 = BeforeLuma[PercentileIndex];
		const float AfterP95 = AfterLuma[PercentileIndex];
		TestTrue(TEXT("both captures contain rendered color rather than an unready black frame"), BeforeP95 > 0.05f && AfterP95 > 0.05f);
		TestTrue(FString::Printf(TEXT("%s bright surfaces retain softer headroom %.5f -> %.5f"), Case.Key, BeforeP95, AfterP95),
			AfterP95 < BeforeP95 - 0.005f);
		AddInfo(FString::Printf(TEXT("%s p95 %.6f -> %.6f"), Case.Key, BeforeP95, AfterP95));
		TestTrue(TEXT("transparent background survives lighting adjustment"), After[0].A > 0.99f && After.Last().A > 0.99f);
		Stage->StopLive();
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FOverseasFacilityRenderFinishTest, "CGR.Overseas.Render.FacilityFinish",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)
bool FOverseasFacilityRenderFinishTest::RunTest(const FString& Parameters)
{
	if (!FApp::CanEverRender())
	{
		AddError(TEXT("FacilityFinish requires a rendering RHI."));
		return false;
	}
	struct FScopedEyeAdaptationMethod
	{
		IConsoleVariable* Variable = IConsoleManager::Get().FindConsoleVariable(TEXT("r.EyeAdaptation.MethodOverride"));
		const FName Tag = TEXT("CGR.Tests.OverseasFacilityFinish");

		~FScopedEyeAdaptationMethod()
		{
			if (Variable) { Variable->Unset(ECVF_SetByPreview, Tag); }
		}

		void Set(int32 Method) const
		{
			if (Variable) { Variable->Set(Method, ECVF_SetByPreview, Tag); }
		}
	} EyeAdaptationMethod;
	if (!TestNotNull(TEXT("eye adaptation method CVar"), EyeAdaptationMethod.Variable)) { return false; }
	EyeAdaptationMethod.Set(0);
	if (!TestEqual(TEXT("baseline eye adaptation method"), EyeAdaptationMethod.Variable->GetInt(), 0)) { return false; }
	FDioStageFixture Fixture(true);
	const bool bMobile = FParse::Param(FCommandLine::Get(), TEXT("DioramaMobilePreview"));
	if (bMobile) { Fixture.World->ChangeFeatureLevel(ERHIFeatureLevel::ES3_1, false); }
	AOverseasDioramaStage* Stage = Fixture.Spawn();
	if (!TestNotNull(TEXT("stage"), Stage)) { return false; }
	USceneCaptureComponent2D* Capture = Cast<USceneCaptureComponent2D>(Stage->GetDefaultSubobjectByName(TEXT("LiveCapture")));
	if (!TestNotNull(TEXT("capture"), Capture)) { return false; }
	UTextureRenderTarget2D* Target = NewObject<UTextureRenderTarget2D>(Stage);
	Target->RenderTargetFormat = RTF_RGBA16f;
	Target->ClearColor = FLinearColor(0.f, 0.f, 0.f, 1.f);
	Target->InitAutoFormat(1200, 900);
	Target->UpdateResourceImmediate(true);
	const FString Dir = FPaths::ProjectSavedDir() / (bMobile
		? TEXT("OverseasDiorama/FacilityFinish_ES31") : TEXT("OverseasDiorama/FacilityFinish"));
	IFileManager::Get().MakeDirectory(*Dir, true);
	int32 CaseIndex = 0;
	for (const FOverseasDioramaSpec& Spec : { OverseasDioramaTestSpecs::BrazilMine(), OverseasDioramaTestSpecs::Korea4() })
	{
		const FString Label = CaseIndex++ == 0 ? TEXT("mine") : TEXT("factory");
		Stage->BuildFor(Spec, false);
		Stage->StartLive(Target);
		const ESceneCaptureSource FinishedSource = Capture->CaptureSource;
		FAssetCompilingManager::Get().FinishAllCompilation();
		TArray<FLinearColor> Before;
		TArray<FLinearColor> After;
		const auto ReadFrame = [&](const TCHAR* Suffix, TArray<FLinearColor>& Pixels)
		{
			DioWarmUpRendering();
			Stage->CaptureLiveFrameNow();
			DioWarmUpRendering();
			Stage->CaptureLiveFrameNow();
			FlushRenderingCommands();
			float Coverage = 0.f;
			TestTrue(Label + Suffix, DioSaveTarget(Target, Dir / (Label + Suffix + TEXT(".png")), Coverage));
			TestTrue(Label + TEXT(" framed with transparent surround"), Coverage > 0.05f && Coverage < 0.85f);
			return Target->GameThread_GetRenderTargetResource()->ReadLinearColorPixels(Pixels);
		};
		Capture->CaptureSource = SCS_SceneColorHDR;
		if (!ReadFrame(TEXT("_before"), Before)) { return false; }
		Capture->CaptureSource = FinishedSource;
		if (!ReadFrame(TEXT("_after"), After)) { return false; }
		int32 SoftEdges = 0;
		int32 BeforeSoftEdges = 0;
		bool bTransparent = true;
		for (int32 Index = 0; Index < After.Num(); ++Index)
		{
			const int32 X = Index % Target->SizeX;
			const int32 Y = Index / Target->SizeX;
			if ((X < 8 || X >= Target->SizeX - 8) && (Y < 8 || Y >= Target->SizeY - 8))
			{
				bTransparent &= After[Index].A > 0.99f;
			}
			SoftEdges += After[Index].A > 0.02f && After[Index].A < 0.98f ? 1 : 0;
			BeforeSoftEdges += Before[Index].A > 0.02f && Before[Index].A < 0.98f ? 1 : 0;
		}
		TestTrue(Label + TEXT(" inverse alpha preserved"), After.Num() > 0 && bTransparent);
		TestTrue(Label + TEXT(" antialiased coverage"), SoftEdges > 100);
		if (!bMobile) { TestTrue(Label + TEXT(" new AA softens previously hard edges"), SoftEdges > BeforeSoftEdges + 100); }
		AddInfo(FString::Printf(TEXT("%s feature=%d fractional edges %d -> %d"), *Label,
			static_cast<int32>(Fixture.World->GetFeatureLevel()), BeforeSoftEdges, SoftEdges));
		APostProcessVolume* CityGrade = Fixture.World->SpawnActor<APostProcessVolume>();
		if (!TestNotNull(TEXT("city grading volume"), CityGrade)) { return false; }
		CityGrade->bUnbound = true;
		CityGrade->Settings.bOverride_AutoExposureBias = true;
		CityGrade->Settings.AutoExposureBias = 2.f;
		CityGrade->Settings.bOverride_AutoExposureMinBrightness = true;
		CityGrade->Settings.AutoExposureMinBrightness = 0.25f;
		CityGrade->Settings.bOverride_AutoExposureMaxBrightness = true;
		CityGrade->Settings.AutoExposureMaxBrightness = 0.25f;
		CityGrade->Settings.bOverride_ColorSaturation = true;
		CityGrade->Settings.ColorSaturation = FVector4(1.f, 1.f, 1.f, 0.5f);
		CityGrade->Settings.bOverride_ColorContrast = true;
		CityGrade->Settings.ColorContrast = FVector4(1.f, 1.f, 1.f, 1.4f);
		CityGrade->Settings.bOverride_ColorGain = true;
		CityGrade->Settings.ColorGain = FVector4(0.5f, 0.7f, 1.3f, 1.f);
		CityGrade->Settings.bOverride_ColorSaturationMidtones = true;
		CityGrade->Settings.ColorSaturationMidtones = FVector4(1.f, 1.f, 1.f, 0.7f);
		CityGrade->Settings.bOverride_ColorContrastMidtones = true;
		CityGrade->Settings.ColorContrastMidtones = FVector4(1.f, 1.f, 1.f, 1.5f);
		CityGrade->Settings.bOverride_LocalExposureHighlightContrastScale = true;
		CityGrade->Settings.LocalExposureHighlightContrastScale = 0.48f;
		CityGrade->Settings.bOverride_LocalExposureShadowContrastScale = true;
		CityGrade->Settings.LocalExposureShadowContrastScale = 0.7f;
		CityGrade->Settings.bOverride_LocalExposureDetailStrength = true;
		CityGrade->Settings.LocalExposureDetailStrength = 1.28f;
		CityGrade->Settings.bOverride_ColorGainMidtones = true;
		CityGrade->Settings.ColorGainMidtones = FVector4(0.7f, 0.9f, 1.4f, 1.f);
		CityGrade->Settings.bOverride_SceneColorTint = true;
		CityGrade->Settings.SceneColorTint = FLinearColor(0.4f, 0.6f, 1.f);
		EyeAdaptationMethod.Set(2);
		if (!TestEqual(Label + TEXT(" forced Basic eye adaptation method"), EyeAdaptationMethod.Variable->GetInt(), 2)) { return false; }
		TArray<FLinearColor> Graded;
		if (!ReadFrame(TEXT("_city_grade"), Graded)) { return false; }
		float MaximumColorDelta = 0.f;
		for (int32 Index = 0; Index < After.Num(); ++Index)
		{
			if (After[Index].A > 0.01f) { continue; }
			const FLinearColor Difference = After[Index] - Graded[Index];
			MaximumColorDelta = FMath::Max(MaximumColorDelta,
				FMath::Max3(FMath::Abs(Difference.R), FMath::Abs(Difference.G), FMath::Abs(Difference.B)));
		}
		TestTrue(Label + TEXT(" city day/night grading cannot change model colors"), MaximumColorDelta < 0.005f);
		AddInfo(FString::Printf(TEXT("%s city grading maximum color delta %.6f"), *Label, MaximumColorDelta));
		const FPostProcessSettings IsolatedSettings = Capture->PostProcessSettings;
		Capture->PostProcessSettings.bOverride_ColorSaturation = false;
		Capture->PostProcessSettings.bOverride_ColorGain = false;
		Capture->PostProcessSettings.bOverride_ColorContrast = false;
		Capture->PostProcessSettings.bOverride_ColorSaturationMidtones = false;
		Capture->PostProcessSettings.bOverride_ColorContrastMidtones = false;
		Capture->PostProcessSettings.bOverride_ColorGainMidtones = false;
		Capture->PostProcessSettings.bOverride_SceneColorTint = false;
		TArray<FLinearColor> Unisolated;
		const bool bReadUnisolated = ReadFrame(TEXT("_city_grade_unisolated"), Unisolated);
		Capture->PostProcessSettings = IsolatedSettings;
		if (!bReadUnisolated) { return false; }
		float UnisolatedDelta = 0.f;
		for (int32 Index = 0; Index < After.Num(); ++Index)
		{
			if (After[Index].A > 0.01f) { continue; }
			const FLinearColor Difference = After[Index] - Unisolated[Index];
			UnisolatedDelta = FMath::Max(UnisolatedDelta,
				FMath::Max3(FMath::Abs(Difference.R), FMath::Abs(Difference.G), FMath::Abs(Difference.B)));
		}
		TestTrue(Label + TEXT(" grading fixture demonstrably changes unprotected capture"), UnisolatedDelta > 0.02f);
		AddInfo(FString::Printf(TEXT("%s unprotected city grading delta %.6f"), *Label, UnisolatedDelta));
		CityGrade->BlendWeight = 0.f;
		EyeAdaptationMethod.Set(0);
		Stage->StopLive();
		Stage->BuildFor(Spec, true);
		UTextureRenderTarget2D* StillTarget = nullptr;
		FDioramaStillInfo StillInfo;
		if (!TestTrue(Label + TEXT(" miniature capture"), Stage->CaptureStill(StillTarget, StillInfo))) { return false; }
		DioWarmUpRendering();
		if (!TestTrue(Label + TEXT(" miniature baseline capture ready"), Stage->CaptureStill(StillTarget, StillInfo))) { return false; }
		FlushRenderingCommands();
		TArray<FLinearColor> StillBaseline;
		if (!TestTrue(Label + TEXT(" miniature baseline pixels"),
			StillTarget->GameThread_GetRenderTargetResource()->ReadLinearColorPixels(StillBaseline))) { return false; }
		float StillCoverage = 0.f;
		TestTrue(Label + TEXT(" miniature saved"), DioSaveTarget(StillTarget, Dir / (Label + TEXT("_map.png")), StillCoverage));
		TestTrue(Label + TEXT(" miniature remains visible"), StillCoverage > 0.03f && StillCoverage < 0.9f);
		CityGrade->BlendWeight = 1.f;
		EyeAdaptationMethod.Set(2);
		if (!TestEqual(Label + TEXT(" miniature forced Basic eye adaptation method"), EyeAdaptationMethod.Variable->GetInt(), 2)) { return false; }
		DioWarmUpRendering();
		Stage->CaptureStill(StillTarget, StillInfo);
		DioWarmUpRendering();
		if (!TestTrue(Label + TEXT(" miniature city-graded capture"), Stage->CaptureStill(StillTarget, StillInfo))) { return false; }
		FlushRenderingCommands();
		TArray<FLinearColor> StillGraded;
		if (!TestTrue(Label + TEXT(" miniature city-graded pixels"),
			StillTarget->GameThread_GetRenderTargetResource()->ReadLinearColorPixels(StillGraded))) { return false; }
		if (!TestEqual(Label + TEXT(" miniature pixel count"), StillGraded.Num(), StillBaseline.Num())) { return false; }
		float StillMaximumColorDelta = 0.f;
		int32 ComparedStillPixels = 0;
		for (int32 Index = 0; Index < StillBaseline.Num(); ++Index)
		{
			if (StillBaseline[Index].A > 0.01f) { continue; }
			++ComparedStillPixels;
			const FLinearColor Difference = StillBaseline[Index] - StillGraded[Index];
			StillMaximumColorDelta = FMath::Max(StillMaximumColorDelta,
				FMath::Max3(FMath::Abs(Difference.R), FMath::Abs(Difference.G), FMath::Abs(Difference.B)));
		}
		TestTrue(Label + TEXT(" miniature opaque pixels compared"), ComparedStillPixels > 100);
		TestTrue(Label + TEXT(" miniature color resists city grading and forced Basic exposure"), StillMaximumColorDelta < 0.005f);
		AddInfo(FString::Printf(TEXT("%s miniature city grading maximum color delta %.6f"), *Label, StillMaximumColorDelta));
		float StillGradedCoverage = 0.f;
		TestTrue(Label + TEXT(" miniature city-graded frame saved"),
			DioSaveTarget(StillTarget, Dir / (Label + TEXT("_map_city_grade.png")), StillGradedCoverage));
		CityGrade->Destroy();
		EyeAdaptationMethod.Set(0);
	}
	return true;
}
#endif

#endif
