#include "Entity/OverseasDiorama/OverseasDioramaStage.h"

#include "Components/SceneCaptureComponent2D.h"
#include "Components/PointLightComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Components/InstancedStaticMeshComponent.h"
#include "Animation/AnimSequence.h"
#include "Engine/SkeletalMesh.h"
#include "Engine/SkinnedAssetCommon.h"
#include "Engine/StaticMesh.h"
#include "Engine/TextureRenderTarget2D.h"
#include "Entity/OverseasDiorama/DioramaModules.h"
#include "Entity/OverseasDiorama/DioramaMineEquipment.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Misc/App.h"
#include "NiagaraComponent.h"
#include "NiagaraSystem.h"
#include "ProceduralMeshComponent.h"
#include "UObject/ConstructorHelpers.h"
#include "Utils/OverseasHoldBoostRules.h"
#include "Utils/FWidgetAnimationUtils.h"

namespace
{
	constexpr double kDioVerticalFovDeg = 28.0;
	constexpr double kDioLiveFrameOccupancy = 0.9;
	constexpr double kDioFactoryDistM = 110.0;
	constexpr double kDioMinDistM = 66.0;
	constexpr double kDioMaxDistM = 104.0;
	constexpr double kDioDistPerWidth = 2.3;
	constexpr double kDioMineYawDeg = 0.0;
	constexpr double kDioMinePitchDeg = 60.0;
	constexpr double kDioMineStillPitchDeg = 55.0;
	constexpr double kDioStillYawDeg = 14.0;
	constexpr double kDioStillPitchDeg = 37.0;
	constexpr double kDioStillDistM = 300.0;
	constexpr double kDioStillMinY = -8.6;
	constexpr double kDioStillMaxY = 15.0;
	constexpr int32 kDioStillMaxPx = 1024;
	constexpr double kDioIntroRiseM = 7.0;
	constexpr float kDioIntroRiseDelay = 0.1f;
	constexpr float kDioIntroRiseDuration = 0.9f;
	constexpr float kDioIntroCameraDuration = 1.25f;
	// SM_Truck_Large 의 앞이 +X 라고 가정 — 렌더 탐침에서 반대면 180 으로.
	constexpr double kDioTruckYawOffsetDeg = 0.0;

	FVector MockupDirToUE(const FVector& D) { return FVector(-D.Z, D.X, D.Y); }

	void ApplyFacilitySurfaceTone(UMaterialInstanceDynamic* Material, const UMaterialInterface* Parent, bool bSoft)
	{
		if (!Material || !Parent) { return; }
		Material->SetScalarParameterValue(TEXT("Brightness"), bSoft ? 0.85f : 1.f);
		const auto SetScalar = [Material, Parent, bSoft](const FName Name, float SoftValue)
		{
			float ParentValue = 0.f;
			if (Parent->GetScalarParameterValue(FMaterialParameterInfo(Name), ParentValue))
			{
				Material->SetScalarParameterValue(Name, bSoft ? SoftValue : ParentValue);
			}
		};
		SetScalar(TEXT("Saturation"), 1.f);
		SetScalar(TEXT("ShadowThreshold"), 0.25f);
		SetScalar(TEXT("ShadowSoftness"), 0.45f);
		FLinearColor ParentShadow;
		if (Parent->GetVectorParameterValue(FMaterialParameterInfo(TEXT("ShadowTint")), ParentShadow))
		{
			Material->SetVectorParameterValue(TEXT("ShadowTint"), bSoft
				? FMath::Lerp(ParentShadow, FLinearColor::White, 0.32f) : ParentShadow);
		}
	}

	double EaseOut(double T) { T = FMath::Clamp(T, 0.0, 1.0); return 1.0 - FMath::Pow(1.0 - T, 3.0); }
	double EaseBack(double T)
	{
		T = FMath::Clamp(T, 0.0, 1.0);
		const double C1 = 1.70158;
		const double C3 = C1 + 1.0;
		return 1.0 + C3 * FMath::Pow(T - 1.0, 3.0) + C1 * FMath::Pow(T - 1.0, 2.0);
	}

	FVector CameraLocationM(const FDioramaLiveCamera& Cam)
	{
		const double Y = FMath::DegreesToRadians(Cam.YawDeg);
		const double P = FMath::DegreesToRadians(Cam.PitchDeg);
		return FVector(Cam.TargetM.X + Cam.DistM * FMath::Cos(P) * FMath::Sin(Y),
			Cam.DistM * FMath::Sin(P),
			Cam.TargetM.Z + Cam.DistM * FMath::Cos(P) * FMath::Cos(Y));
	}

	FDioramaLiveCamera LerpCamera(const FDioramaLiveCamera& A, const FDioramaLiveCamera& B, double T)
	{
		FDioramaLiveCamera Out;
		Out.TargetM = FMath::Lerp(A.TargetM, B.TargetM, T);
		Out.YawDeg = FMath::Lerp(A.YawDeg, B.YawDeg, T);
		Out.PitchDeg = FMath::Lerp(A.PitchDeg, B.PitchDeg, T);
		Out.DistM = FMath::Lerp(A.DistM, B.DistM, T);
		return Out;
	}
}

AOverseasDioramaStage::AOverseasDioramaStage()
{
	PrimaryActorTick.bCanEverTick = true;
	PrimaryActorTick.bStartWithTickEnabled = false;
	SetCanBeDamaged(false);

	StageRoot = CreateDefaultSubobject<USceneComponent>(TEXT("StageRoot"));
	StageRoot->Mobility = EComponentMobility::Movable;
	SetRootComponent(StageRoot);
	ContentRoot = CreateDefaultSubobject<USceneComponent>(TEXT("ContentRoot"));
	ContentRoot->SetupAttachment(StageRoot);
	TileMesh = CreateDefaultSubobject<UProceduralMeshComponent>(TEXT("TileMesh"));
	TileMesh->SetupAttachment(ContentRoot);
	TileMesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	TileMesh->SetCastShadow(false);
	TileMesh->SetVisibleInSceneCaptureOnly(true);

	LiveCapture = CreateDefaultSubobject<USceneCaptureComponent2D>(TEXT("LiveCapture"));
	LiveCapture->SetupAttachment(StageRoot);
	StillCapture = CreateDefaultSubobject<USceneCaptureComponent2D>(TEXT("StillCapture"));
	StillCapture->SetupAttachment(StageRoot);
	ConfigureCapture(LiveCapture);
	ConfigureCapture(StillCapture);
	StillCapture->ProjectionType = ECameraProjectionMode::Orthographic;

	OilKeyLight = CreateDefaultSubobject<UPointLightComponent>(TEXT("OilKeyLight"));
	OilKeyLight->SetupAttachment(StageRoot);
	OilKeyLight->SetRelativeLocation(FVector(-1200.0, -1500.0, 1400.0));
	OilKeyLight->SetIntensityUnits(ELightUnits::Unitless);
	OilKeyLight->SetIntensity(1500000.f);
	OilKeyLight->SetAttenuationRadius(5500.f);
	OilKeyLight->SetCastShadows(false);
	OilKeyLight->SetLightingChannels(false, true, false);
	OilFillLight = CreateDefaultSubobject<UPointLightComponent>(TEXT("OilFillLight"));
	OilFillLight->SetupAttachment(StageRoot);
	OilFillLight->SetRelativeLocation(FVector(1400.0, 1500.0, 900.0));
	OilFillLight->SetIntensityUnits(ELightUnits::Unitless);
	OilFillLight->SetIntensity(600000.f);
	OilFillLight->SetAttenuationRadius(5500.f);
	OilFillLight->SetCastShadows(false);
	OilFillLight->SetLightingChannels(false, true, false);

	static ConstructorHelpers::FObjectFinder<UMaterialInterface> ToonFinder(
		TEXT("/Game/CompanyGrowth/Characters/FunnyWorker/Shared/M_FunnyToon.M_FunnyToon"));
	static ConstructorHelpers::FObjectFinder<UMaterialInterface> MineStorageToonFinder(
		TEXT("/Game/CompanyGrowth/Resources/Materials/OverseasDiorama/M_MineStorageToon.M_MineStorageToon"));
	static ConstructorHelpers::FObjectFinder<UMaterialInterface> FactoryTruckToonFinder(
		TEXT("/Game/CompanyGrowth/Resources/Materials/OverseasDiorama/M_FactoryTruckToon.M_FactoryTruckToon"));
	static ConstructorHelpers::FObjectFinder<UStaticMesh> TruckFinder(
		TEXT("/Game/City_Pack/Meshes/Vehicles/SM_Truck_Large.SM_Truck_Large"));
	static ConstructorHelpers::FObjectFinder<UStaticMesh> ExcavatorTracksFinder(
		TEXT("/Game/CompanyGrowth/Factory/Excavator/SM_CrawlerExcavator_Tracks.SM_CrawlerExcavator_Tracks"));
	static ConstructorHelpers::FObjectFinder<USkeletalMesh> ExcavatorUpperFinder(
		TEXT("/Game/CompanyGrowth/Factory/Excavator/SK_CrawlerExcavator_Upper.SK_CrawlerExcavator_Upper"));
	static ConstructorHelpers::FObjectFinder<UAnimSequence> ExcavatorDigFinder(
		TEXT("/Game/CompanyGrowth/Factory/Excavator/AS_CrawlerExcavator_Dig.AS_CrawlerExcavator_Dig"));
	static ConstructorHelpers::FObjectFinder<UStaticMesh> CubeFinder(TEXT("/Engine/BasicShapes/Cube.Cube"));
	static ConstructorHelpers::FObjectFinder<UNiagaraSystem> MineDustFinder(
		TEXT("/Game/CompanyGrowth/Resources/VFX/OverseasDiorama/NS_DrillSoilDust.NS_DrillSoilDust"));
	static ConstructorHelpers::FObjectFinder<UStaticMesh> OilTankFinder(TEXT("/Game/Factory_1/Meshes/SM_tank_004.SM_tank_004"));
	static ConstructorHelpers::FObjectFinder<UStaticMesh> ProcessTowerFinder(TEXT("/Game/Factory_1/Meshes/SM_tank_003.SM_tank_003"));
	static ConstructorHelpers::FObjectFinder<UStaticMesh> OreSiloFinder(TEXT("/Game/Factory_1/Meshes/SM_tank_014.SM_tank_014"));
	static ConstructorHelpers::FObjectFinder<UStaticMesh> CargoContainerFinder(
		TEXT("/Game/City_Pack/Meshes/SM_Cargo_Container.SM_Cargo_Container"));
	static ConstructorHelpers::FObjectFinder<UStaticMesh> CargoShipFinder(
		TEXT("/Game/City_Pack/Meshes/Vehicles/SM_Cargo_Ship.SM_Cargo_Ship"));
	static ConstructorHelpers::FObjectFinder<UMaterialInterface> CargoRedFinder(
		TEXT("/Game/City_Pack/Materials/Tilables/MI_Metal_Red.MI_Metal_Red"));
	static ConstructorHelpers::FObjectFinder<UMaterialInterface> CargoBlueFinder(
		TEXT("/Game/City_Pack/Materials/Tilables/MI_Metal_Blue_02.MI_Metal_Blue_02"));
	static ConstructorHelpers::FObjectFinder<UMaterialInterface> CargoGreenFinder(
		TEXT("/Game/City_Pack/Materials/Tilables/MI_Metal_Green.MI_Metal_Green"));
	static ConstructorHelpers::FObjectFinder<USkeletalMesh> OilPumpFinder(
		TEXT("/Game/CompanyGrowth/Factory/OilDrilling/SM_OilDrilling.SM_OilDrilling"));
	static ConstructorHelpers::FObjectFinder<UAnimSequence> OilAnimationFinder(
		TEXT("/Game/CompanyGrowth/Factory/OilDrilling/uploads_files_4730463_Oil_Drilling_Animated_for_Blender_Anim.uploads_files_4730463_Oil_Drilling_Animated_for_Blender_Anim"));
	ToonMaterial = ToonFinder.Object;
	MineStorageToonMaterial = MineStorageToonFinder.Object;
	FactoryTruckToonMaterial = FactoryTruckToonFinder.Object;
	TruckMesh = TruckFinder.Object;
	ExcavatorTracksMesh = ExcavatorTracksFinder.Object;
	ExcavatorUpperMesh = ExcavatorUpperFinder.Object;
	ExcavatorDigAnimation = ExcavatorDigFinder.Object;
	MineDustSystem = MineDustFinder.Object;
	CubeMesh = CubeFinder.Object;
	IndustrialPropMeshes.SetNum(static_cast<int32>(EDioramaPropKind::Count));
	IndustrialPropMeshes[static_cast<int32>(EDioramaPropKind::OilTank)] = OilTankFinder.Object;
	IndustrialPropMeshes[static_cast<int32>(EDioramaPropKind::ProcessTower)] = ProcessTowerFinder.Object;
	IndustrialPropMeshes[static_cast<int32>(EDioramaPropKind::OreSilo)] = OreSiloFinder.Object;
	CargoContainerMesh = CargoContainerFinder.Object;
	CargoShipMesh = CargoShipFinder.Object;
	CargoPaintMaterials = { CargoRedFinder.Object, CargoBlueFinder.Object, CargoGreenFinder.Object };
	OilPumpMesh = OilPumpFinder.Object;
	OilPumpAnimation = OilAnimationFinder.Object;
}

void AOverseasDioramaStage::ConfigureCapture(USceneCaptureComponent2D* Capture) const
{
	Capture->bCaptureEveryFrame = false;
	Capture->bCaptureOnMovement = false;
	Capture->CaptureSource = ESceneCaptureSource::SCS_FinalColorHDR;
	// 정지 그림과 라이브 모두 이전 프레임 히스토리에 의존하지 않는 AA를 사용한다.
	Capture->ShowFlags.SetTemporalAA(false);
	Capture->PrimitiveRenderMode = ESceneCapturePrimitiveRenderMode::PRM_UseShowOnlyList;
	Capture->ShowFlags.SetAtmosphere(false);
	Capture->ShowFlags.SetFog(false);
	Capture->ShowFlags.SetVolumetricFog(false);
	Capture->ShowFlags.SetMotionBlur(false);
	Capture->ShowFlags.SetLocalExposure(false);
	// 장치 프로필이 Manual을 덮어써도 UI 모형에는 자동 노출을 적용하지 않는다.
	Capture->ShowFlags.SetEyeAdaptation(false);
	Capture->ShowFlags.SetSkyLighting(false);
	Capture->PostProcessSettings.bOverride_AutoExposureMethod = true;
	Capture->PostProcessSettings.AutoExposureMethod = AEM_Manual;
	Capture->PostProcessSettings.bOverride_AutoExposureApplyPhysicalCameraExposure = true;
	Capture->PostProcessSettings.AutoExposureApplyPhysicalCameraExposure = false;
	Capture->PostProcessSettings.bOverride_AutoExposureBias = true;
	Capture->PostProcessSettings.AutoExposureBias = 0.f;
	Capture->PostProcessSettings.bOverride_VignetteIntensity = true;
	Capture->PostProcessSettings.VignetteIntensity = 0.f;
	// 도시의 낮밤 PPV와 LUT는 UI 모형의 고유 툰 색에 섞이지 않는다.
	Capture->PostProcessSettings.bOverride_ColorGradingIntensity = true;
	Capture->PostProcessSettings.ColorGradingIntensity = 0.f;
	Capture->PostProcessSettings.bOverride_ColorContrast = true;
	Capture->PostProcessSettings.ColorContrast = FVector4(1.f, 1.f, 1.f, 1.f);
	Capture->PostProcessSettings.bOverride_ColorSaturationMidtones = true;
	Capture->PostProcessSettings.ColorSaturationMidtones = FVector4(1.f, 1.f, 1.f, 1.f);
	Capture->PostProcessSettings.bOverride_ColorContrastMidtones = true;
	Capture->PostProcessSettings.ColorContrastMidtones = FVector4(1.f, 1.f, 1.f, 1.f);
	Capture->PostProcessSettings.bOverride_ColorGainMidtones = true;
	Capture->PostProcessSettings.ColorGainMidtones = FVector4(1.f, 1.f, 1.f, 1.f);
	Capture->PostProcessSettings.bOverride_SceneColorTint = true;
	Capture->PostProcessSettings.SceneColorTint = FLinearColor::White;
	Capture->PostProcessSettings.bOverride_Sharpen = true;
	Capture->PostProcessSettings.Sharpen = 0.f;
	Capture->PostProcessSettings.bOverride_BloomIntensity = true;
	Capture->PostProcessSettings.BloomIntensity = 0.f;
}

void AOverseasDioramaStage::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	StopLive();
	Super::EndPlay(EndPlayReason);
}

UMaterialInstanceDynamic* AOverseasDioramaStage::MaterialForColor(uint32 PackedColor, bool bPortSurface)
{
	auto& Materials = bPortSurface ? PortColorMaterials : ColorMaterials;
	if (TObjectPtr<UMaterialInstanceDynamic>* Found = Materials.Find(PackedColor))
	{
		return *Found;
	}
	if (!ToonMaterial)
	{
		return nullptr;
	}
	UMaterialInstanceDynamic* MID = UMaterialInstanceDynamic::Create(ToonMaterial, this);
	MID->SetVectorParameterValue(TEXT("TintColor"), FLinearColor::FromSRGBColor(FColor(PackedColor)));
	MID->SetScalarParameterValue(TEXT("TexBlend"), 0.f);
	MID->SetScalarParameterValue(TEXT("Brightness"), 1.f);
	MID->SetScalarParameterValue(TEXT("Metallic"), 0.f);
	MID->SetScalarParameterValue(TEXT("Emissive"), 0.f);
	if (bPortSurface)
	{
		// 골판과 선체의 잔굴곡이 같은 명암 단계에 묻히지 않도록 전환 폭을 넓힌다.
		MID->SetScalarParameterValue(TEXT("ShadowThreshold"), 0.38f);
		MID->SetScalarParameterValue(TEXT("ShadowSoftness"), 0.65f);
	}
	else
	{
		ApplyFacilitySurfaceTone(MID, ToonMaterial, BuiltSpec.PrimaryModule() != EDioramaModule::Port);
	}
	Materials.Add(PackedColor, MID);
	return MID;
}

UMaterialInstanceDynamic* AOverseasDioramaStage::MaterialForPort(UMaterialInterface* SourceMaterial)
{
	FLinearColor Tint;
	if (!SourceMaterial || !SourceMaterial->GetVectorParameterValue(FMaterialParameterInfo(TEXT("Tint")), Tint))
	{
		UE_LOG(LogTemp, Warning, TEXT("Overseas port material has no source Tint: %s"), *GetNameSafe(SourceMaterial));
		return nullptr;
	}
	// 도시 원본의 팔레트와 부두의 광원 방향·그림자색을 유지한다.
	return MaterialForColor(Tint.ToFColor(true).ToPackedARGB(), true);
}

UProceduralMeshComponent* AOverseasDioramaStage::NewMeshComponent(USceneComponent* Parent, const FVector& RelativeLocation)
{
	UProceduralMeshComponent* Mesh = NewObject<UProceduralMeshComponent>(this);
	AddInstanceComponent(Mesh);
	Mesh->SetupAttachment(Parent);
	Mesh->SetRelativeLocation(RelativeLocation);
	Mesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	Mesh->SetCanEverAffectNavigation(false);
	Mesh->SetCastShadow(false);
	Mesh->SetVisibleInSceneCaptureOnly(true);
	Mesh->bUseAsyncCooking = false;
	Mesh->RegisterComponent();
	GeneratedComponents.Add(Mesh);
	return Mesh;
}

void AOverseasDioramaStage::CommitGeometry(UProceduralMeshComponent* Target, const FDioramaGeometry& Geometry)
{
	if (!Target)
	{
		return;
	}
	Target->ClearAllMeshSections();
	int32 Section = 0;
	for (const TPair<uint32, FDioramaMeshBucket>& Pair : Geometry.GetBuckets())
	{
		const FDioramaMeshBucket& Bucket = Pair.Value;
		if (Bucket.Triangles.Num() == 0)
		{
			continue;
		}
		Target->CreateMeshSection_LinearColor(Section, Bucket.Vertices, Bucket.Triangles, Bucket.Normals,
			TArray<FVector2D>(), TArray<FLinearColor>(), TArray<FProcMeshTangent>(), false);
		Target->SetMaterial(Section, MaterialForColor(Pair.Key));
		++Section;
	}
}

void AOverseasDioramaStage::ClearGenerated()
{
	ResetAdditionFeedback();
	for (UPrimitiveComponent* Component : GeneratedComponents)
	{
		if (Component)
		{
			Component->DestroyComponent();
		}
	}
	GeneratedComponents.Reset();
	ModuleMeshes.Reset();
	Rigs.Reset();
	PortCargo.Reset();
	PortCranes.Reset();
	PortYardGroups.Reset();
	PortDeckGroups.Reset();
	PortModule.Reset();
	PortShip.Reset();
	bPortSaleActive = false;
	bPortNeedsPickup = false;
	PortDepartureTime = -1.f;
	DeferredPortSaleQuantity = 0;
	ModuleOffsetsM.Reset();
	ModuleRectsM.Reset();
	ModuleTypes.Reset();
	if (TileMesh)
	{
		TileMesh->ClearAllMeshSections();
	}
}

void AOverseasDioramaStage::AddPortCargo(USceneComponent* Parent, const TArray<FDioramaCargoStack>& Stacks,
	const FTransform& AttachmentTransform, bool bYard)
{
	if (!CargoContainerMesh || CargoPaintMaterials.IsEmpty())
	{
		UE_LOG(LogTemp, Warning, TEXT("Overseas diorama city cargo container mesh or paint is missing"));
		return;
	}
	const FBox MeshBounds = CargoContainerMesh->GetBoundingBox();
	const double MeshLength = MeshBounds.GetSize().X;
	if (MeshLength <= UE_KINDA_SMALL_NUMBER) { return; }
	const double Scale = 300.0 / MeshLength;
	const double TierHeight = MeshBounds.GetSize().Z * Scale + 3.0;
	const FVector MeshBase(MeshBounds.GetCenter().X, MeshBounds.GetCenter().Y, MeshBounds.Min.Z);
	const FQuat Rotation = FRotator(0.0, 90.0, 0.0).Quaternion();
	for (int32 PaintIndex = 0; PaintIndex < CargoPaintMaterials.Num(); ++PaintIndex)
	{
		UInstancedStaticMeshComponent* Cargo = NewObject<UInstancedStaticMeshComponent>(this);
		AddInstanceComponent(Cargo);
		Cargo->SetupAttachment(Parent);
		Cargo->SetRelativeTransform(AttachmentTransform);
		Cargo->SetMobility(EComponentMobility::Movable);
		Cargo->SetStaticMesh(CargoContainerMesh);
		for (int32 MaterialIndex = 0; MaterialIndex < CargoContainerMesh->GetStaticMaterials().Num(); ++MaterialIndex)
		{
			UMaterialInterface* SourceMaterial = MaterialIndex == 0
				? CargoPaintMaterials[PaintIndex].Get() : CargoContainerMesh->GetMaterial(MaterialIndex);
			Cargo->SetMaterial(MaterialIndex, MaterialForPort(SourceMaterial));
		}
		Cargo->SetForcedLodModel(1);
		Cargo->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		Cargo->SetCanEverAffectNavigation(false);
		Cargo->SetCastShadow(false);
		Cargo->SetVisibleInSceneCaptureOnly(true);
		Cargo->SetLightingChannels(false, true, false);
		Cargo->SetComponentTickEnabled(false);
		for (int32 StackIndex = 0; StackIndex < Stacks.Num(); ++StackIndex)
		{
			const FDioramaCargoStack& Stack = Stacks[StackIndex];
			for (int32 Tier = 0; Tier < Stack.Tiers; ++Tier)
			{
				if ((StackIndex + Tier) % CargoPaintMaterials.Num() != PaintIndex) { continue; }
				const FVector Base = Stack.BaseUE + FVector(0.0, 0.0, Tier * TierHeight);
				const FTransform Rest(Rotation, Base - Rotation.RotateVector(MeshBase * Scale), FVector(Scale));
				const int32 Instance = Cargo->AddInstance(Rest);
				if (bYard)
				{
					FPortCargoRuntime Entry;
					Entry.Mesh = Cargo;
					Entry.Rest = Rest;
					Entry.Base = Base;
					Entry.Instance = Instance;
					Entry.Crane = Stack.CraneIndex;
					Entry.Paint = PaintIndex;
					Entry.Order = Tier * 12 + StackIndex;
					PortCargo.Add(Entry);
				}
			}
		}
		Cargo->RegisterComponent();
		GeneratedComponents.Add(Cargo);
		(bYard ? PortYardGroups : PortDeckGroups).Add(Cargo);
	}
}

void AOverseasDioramaStage::AddIndustrialProps(USceneComponent* Parent, const TArray<FDioramaPropDesc>& Props)
{
	for (const FDioramaPropDesc& Desc : Props)
	{
		const int32 KindIndex = static_cast<int32>(Desc.Kind);
		UStaticMesh* PropMesh = IndustrialPropMeshes.IsValidIndex(KindIndex) ? IndustrialPropMeshes[KindIndex].Get() : nullptr;
		if (!PropMesh)
		{
			UE_LOG(LogTemp, Warning, TEXT("Overseas diorama industrial mesh %d is missing"), KindIndex);
			continue;
		}
		const FBox MeshBounds = PropMesh->GetBoundingBox();
		const FQuat Rotation = FRotator(0.0, Desc.YawDeg, 0.0).Quaternion();
		const FVector RotatedSize = MeshBounds.TransformBy(FTransform(Rotation)).GetSize();
		const double Scale = FMath::Min3(Desc.MaxSizeUE.X / FMath::Max(RotatedSize.X, 1.0),
			Desc.MaxSizeUE.Y / FMath::Max(RotatedSize.Y, 1.0), Desc.MaxSizeUE.Z / FMath::Max(RotatedSize.Z, 1.0));
		const FVector MeshBase(MeshBounds.GetCenter().X, MeshBounds.GetCenter().Y, MeshBounds.Min.Z);
		// Factory_1 원본 재질은 일반 정적 메시용 셰이더를 사용한다.
		UStaticMeshComponent* Prop = NewObject<UStaticMeshComponent>(this);
		AddInstanceComponent(Prop);
		Prop->SetupAttachment(Parent);
		Prop->SetMobility(EComponentMobility::Movable);
		Prop->SetStaticMesh(PropMesh);
		if (Desc.Kind == EDioramaPropKind::OreSilo || Desc.Kind == EDioramaPropKind::OilTank)
		{
			if (MineStorageToonMaterial)
			{
				for (int32 MaterialIndex = 0; MaterialIndex < Prop->GetNumMaterials(); ++MaterialIndex)
				{
					Prop->SetMaterial(MaterialIndex, MineStorageToonMaterial);
				}
			}
			else
			{
				UE_LOG(LogTemp, Warning, TEXT("Overseas mine storage toon material is missing"));
			}
		}
		Prop->SetRelativeTransform(FTransform(Rotation, Desc.BaseUE - Rotation.RotateVector(MeshBase * Scale), FVector(Scale)));
		Prop->SetForcedLodModel(1);
		Prop->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		Prop->SetCanEverAffectNavigation(false);
		Prop->SetCastShadow(false);
		Prop->SetVisibleInSceneCaptureOnly(true);
		Prop->SetLightingChannels(false, true, false);
		Prop->SetComponentTickEnabled(false);
		Prop->RegisterComponent();
		GeneratedComponents.Add(Prop);
	}
}

void AOverseasDioramaStage::BuildFor(const FOverseasDioramaSpec& Spec, bool bMiniature)
{
	TSet<int32> AddedSlots;
	if (bLive && bHasBuild && !bMiniature && !bBuiltMiniature
		&& BuiltSpec.Country == Spec.Country && !FMotionGate::IsReduced())
	{
		if (FocusedModule == EDioramaModule::Factory)
		{
			for (int32 Index = 0; Index < Spec.Factory.Slots.Num(); ++Index)
			{
				if (!BuiltSpec.Factory.Slots.IsValidIndex(Index)
					|| (BuiltSpec.Factory.Slots[Index] == EDioramaSlotState::Empty
						&& Spec.Factory.Slots[Index] != EDioramaSlotState::Empty))
				{
					AddedSlots.Add(Index);
				}
			}
		}
		else if (FocusedModule == EDioramaModule::Mine)
		{
			for (int32 Index = 0; Index < Spec.Mine.Units.Num(); ++Index)
			{
				if (!BuiltSpec.Mine.Units.IsValidIndex(Index)
					|| (BuiltSpec.Mine.Units[Index].State == EDioramaSlotState::Empty
						&& Spec.Mine.Units[Index].State != EDioramaSlotState::Empty))
				{
					AddedSlots.Add(Index);
				}
			}
		}
	}
	const bool bWasSoftFacility = bHasBuild && BuiltSpec.PrimaryModule() != EDioramaModule::Port;
	StopProductionAudio();
	ClearGenerated();
	// 미니어처 배율은 자식 메시를 등록하기 전에 결정하고 해당 모드 동안 유지한다.
	ContentRoot->SetRelativeScale3D(FVector(1.0, 1.0, bMiniature ? StillHeightScale : 1.0));
	if (bMiniature)
	{
		ContentRoot->SetRelativeLocation(FVector::ZeroVector);
	}
	LiveFramingHalfTangents = FVector2D::ZeroVector;
	BuiltSpec = Spec;
	bBuiltMiniature = bMiniature;
	if (bMiniature) { ProductionSpeedMultiplier = 1.f; }
	bHasBuild = Spec.HasAny();
	const bool bPortView = Spec.Port.bPresent && Spec.PrimaryModule() == EDioramaModule::Port;
	const bool bSoftFacility = bHasBuild && !bPortView;
	if (bWasSoftFacility != bSoftFacility)
	{
		for (const auto& Pair : ColorMaterials)
		{
			ApplyFacilitySurfaceTone(Pair.Value, ToonMaterial, bSoftFacility);
		}
	}
	for (USceneCaptureComponent2D* Capture : { LiveCapture.Get(), StillCapture.Get() })
	{
		FPostProcessSettings& Settings = Capture->PostProcessSettings;
		Settings.bOverride_ColorSaturation = true;
		Settings.ColorSaturation = FVector4(1.f, 1.f, 1.f, bPortView ? 0.9f : 1.f);
		Settings.bOverride_ColorGain = true;
		Settings.ColorGain = FVector4(1.f, 1.f, 1.f, bPortView ? 0.82f : 1.f);
	}
	if (!bHasBuild)
	{
		RefreshProductionAudio();
		return;
	}

	const TArray<FDioramaLayoutItem> Items = DioramaModules::Layout(Spec, bMiniature);
	FDioramaGeometry Tile;
	TileRectM = DioramaModules::BuildTile(Items, Tile);
	CommitGeometry(TileMesh, Tile);

	for (const FDioramaLayoutItem& Item : Items)
	{
		FDioramaModuleBuild Build;
		Build.Module = Item.Module;
		switch (Item.Module)
		{
		case EDioramaModule::Factory: DioramaModules::BuildFactory(Spec.Factory, bMiniature, Build); break;
		case EDioramaModule::Mine: DioramaModules::BuildMine(Spec.Mine, bMiniature, Build); break;
		case EDioramaModule::Port: DioramaModules::BuildPort(Spec.Port, bMiniature, Build); break;
		}

		UProceduralMeshComponent* ModuleMesh = NewMeshComponent(ContentRoot, FDioramaGeometry::ToUE(Item.OffsetXZ.X, 0.0, Item.OffsetXZ.Y));
		CommitGeometry(ModuleMesh, Build.Static);
		ModuleMeshes.Add(ModuleMesh);
		ModuleOffsetsM.Add(Item.OffsetXZ);
		ModuleRectsM.Add(Item.RectXZ);
		ModuleTypes.Add(Item.Module);
		if (Item.Module == EDioramaModule::Port)
		{
			PortModule = ModuleMesh;
			AddPortCargo(ModuleMesh, Build.CargoStacks, FTransform::Identity, true);
		}
		AddIndustrialProps(ModuleMesh, Build.Props);

		TSet<int32> BurstSlots;
		for (const FDioramaRigDesc& Desc : Build.Rigs)
		{
			const bool bAdded = Item.Module == FocusedModule && AddedSlots.Contains(Desc.Slot);
			FRigRuntime Rig;
			Rig.Kind = static_cast<uint8>(Desc.Kind);
			Rig.BaseLocation = Desc.PivotUE;
			Rig.PathStart = Desc.PathStartUE;
			Rig.PathEnd = Desc.PathEndUE;
			Rig.YawDeg = Desc.YawDeg;
			Rig.Speed = Desc.Speed;
			Rig.Amplitude = Desc.Amplitude;
			Rig.Period = FMath::Max(0.05f, Desc.Period);
			Rig.Phase = static_cast<float>(Rigs.Num()) * 0.37f;
			Rig.bActive = Desc.bActive;

			if (Desc.Kind == EDioramaRigKind::Truck)
			{
				if (bMiniature || !TruckMesh)
				{
					continue;
				}
				UStaticMeshComponent* Truck = NewObject<UStaticMeshComponent>(this);
				AddInstanceComponent(Truck);
				Truck->SetupAttachment(ModuleMesh);
				Truck->SetStaticMesh(TruckMesh);
				UMaterialInterface* SourceBody = TruckMesh->GetMaterial(0);
				UTexture* BodyAtlas = nullptr;
				if (FactoryTruckToonMaterial && SourceBody
					&& SourceBody->GetTextureParameterValue(FMaterialParameterInfo(TEXT("Diffuse")), BodyAtlas) && BodyAtlas)
				{
					UMaterialInstanceDynamic* Body = UMaterialInstanceDynamic::Create(FactoryTruckToonMaterial, Truck);
					Body->SetTextureParameterValue(TEXT("BaseColorTexture"), BodyAtlas);
					Body->SetVectorParameterValue(TEXT("TintColor"), FLinearColor::White);
					Body->SetScalarParameterValue(TEXT("TexBlend"), 1.f);
					ApplyFacilitySurfaceTone(Body, FactoryTruckToonMaterial, true);
					Truck->SetMaterial(0, Body);
				}
				else
				{
					UE_LOG(LogTemp, Warning, TEXT("Overseas factory truck toon or original diffuse atlas is missing"));
				}
				UMaterialInterface* SourceGlass = TruckMesh->GetMaterial(1);
				FLinearColor GlassTint;
				if (SourceGlass && SourceGlass->GetVectorParameterValue(FMaterialParameterInfo(TEXT("Tint")), GlassTint))
				{
					Truck->SetMaterial(1, MaterialForColor(GlassTint.ToFColor(true).ToPackedARGB()));
				}
				const FBox MeshBounds = TruckMesh->GetBoundingBox();
				const double Length = 500.0;
				const double Scale = Length / FMath::Max(MeshBounds.GetSize().X, 1.0);
				Rig.MeshBaseOffset = FVector(MeshBounds.GetCenter().X, MeshBounds.GetCenter().Y, MeshBounds.Min.Z) * Scale;
				const FQuat Rotation = FRotator(0.0, Desc.YawDeg + kDioTruckYawOffsetDeg, 0.0).Quaternion();
				const FVector Base = Desc.PathStartUE.IsNearlyZero() ? Desc.PivotUE : Desc.PathStartUE;
				Truck->SetRelativeTransform(FTransform(Rotation, Base - Rotation.RotateVector(Rig.MeshBaseOffset), FVector(Scale)));
				Truck->SetMobility(EComponentMobility::Movable);
				Truck->SetForcedLodModel(1);
				Truck->SetLightingChannels(false, true, false);
				Truck->SetCanEverAffectNavigation(false);
				Truck->SetCollisionEnabled(ECollisionEnabled::NoCollision);
				Truck->SetCastShadow(false);
				Truck->SetVisibleInSceneCaptureOnly(true);
				Truck->RegisterComponent();
				GeneratedComponents.Add(Truck);
				Rig.Component = Truck;
			}
			else if (Desc.Kind == EDioramaRigKind::Ship)
			{
				if (!CargoShipMesh)
				{
					UE_LOG(LogTemp, Warning, TEXT("Overseas diorama city cargo ship mesh is missing"));
					continue;
				}
				const FBox MeshBounds = CargoShipMesh->GetBoundingBox();
				const double Scale = 2400.0 / FMath::Max(MeshBounds.GetSize().X, 1.0);
				const FQuat Rotation = FRotator(0.0, 90.0, 0.0).Quaternion();
				const FVector MeshBase(MeshBounds.GetCenter().X, MeshBounds.GetCenter().Y, MeshBounds.Min.Z);
				// 선체 바닥을 수면 아래에 두고 원본 피벗의 수평 편향을 제거한다.
				const FVector MeshOffset = FVector(0.0, 0.0, -70.0) - Rotation.RotateVector(MeshBase * Scale);
				UStaticMeshComponent* Ship = NewObject<UStaticMeshComponent>(this);
				AddInstanceComponent(Ship);
				Ship->SetupAttachment(ModuleMesh);
				Ship->SetMobility(EComponentMobility::Movable);
				Ship->SetStaticMesh(CargoShipMesh);
				for (int32 MaterialIndex = 0; MaterialIndex < CargoShipMesh->GetStaticMaterials().Num(); ++MaterialIndex)
				{
					Ship->SetMaterial(MaterialIndex, MaterialForPort(CargoShipMesh->GetMaterial(MaterialIndex)));
				}
				Ship->SetRelativeTransform(FTransform(Rotation, Desc.PivotUE + MeshOffset, FVector(Scale)));
				Ship->SetForcedLodModel(1);
				Ship->SetCollisionEnabled(ECollisionEnabled::NoCollision);
				Ship->SetCanEverAffectNavigation(false);
				Ship->SetCastShadow(false);
				Ship->SetVisibleInSceneCaptureOnly(true);
				Ship->SetLightingChannels(false, true, false);
				Ship->RegisterComponent();
				GeneratedComponents.Add(Ship);
				Rig.Component = Ship;
				Rig.BaseLocation = Ship->GetRelativeLocation();
				// 화물 배치는 모듈 단위를 유지하면서 선체의 보빙 변환을 함께 받는다.
				PortShip = Ship;
				PortShipDock = Ship->GetRelativeLocation();
				AddPortCargo(Ship, {}, Ship->GetRelativeTransform().Inverse());
			}
			else if (Desc.Kind == EDioramaRigKind::BeltPackets)
			{
				if (!CubeMesh)
				{
					continue;
				}
				for (int32 i = 0; i < FMath::Clamp(Desc.MaxPackets, 1, 12); ++i)
				{
					UStaticMeshComponent* Packet = NewObject<UStaticMeshComponent>(this);
					AddInstanceComponent(Packet);
					Packet->SetupAttachment(ModuleMesh);
					Packet->SetStaticMesh(CubeMesh);
					Packet->SetMaterial(0, MaterialForColor(Desc.PacketColor.ToPackedARGB()));
					Packet->SetRelativeScale3D(Desc.PacketSizeUE / 100.0);
					Packet->SetRelativeLocation(Desc.PathStartUE);
					Packet->SetCollisionEnabled(ECollisionEnabled::NoCollision);
					Packet->SetCastShadow(false);
					Packet->SetVisibleInSceneCaptureOnly(true);
					Packet->SetHiddenInGame(!Desc.bActive);
					Packet->RegisterComponent();
					GeneratedComponents.Add(Packet);
					Rig.Packets.Add(Packet);
				}
			}
			else if (Desc.Kind == EDioramaRigKind::Excavator)
			{
				if (!ExcavatorTracksMesh || !ExcavatorUpperMesh || !ExcavatorDigAnimation)
				{
					UE_LOG(LogTemp, Warning, TEXT("Overseas diorama crawler excavator mesh or animation is missing"));
					continue;
				}
				const uint32 PaintColor = Desc.PacketColor.ToPackedARGB();
				const int32 ForcedLod = bMiniature && ExcavatorTracksMesh->GetNumLODs() > 1 ? 2 : 1;
				UStaticMeshComponent* Tracks = NewObject<UStaticMeshComponent>(this);
				AddInstanceComponent(Tracks);
				Tracks->SetupAttachment(ModuleMesh);
				Tracks->SetMobility(EComponentMobility::Movable);
				Tracks->SetStaticMesh(ExcavatorTracksMesh);
				for (int32 MaterialIndex = 0; MaterialIndex < ExcavatorTracksMesh->GetStaticMaterials().Num(); ++MaterialIndex)
				{
					if (ExcavatorTracksMesh->GetStaticMaterials()[MaterialIndex].MaterialSlotName == TEXT("Metal_Yellow"))
					{
						Tracks->SetMaterial(MaterialIndex, MaterialForColor(PaintColor));
					}
				}
				Tracks->SetRelativeLocation(Desc.PivotUE - FVector(0.0, 0.0, 35.0 * Desc.MeshScale));
				Tracks->SetRelativeScale3D(FVector(Desc.MeshScale));
				Tracks->SetForcedLodModel(ForcedLod);
				Tracks->SetCollisionEnabled(ECollisionEnabled::NoCollision);
				Tracks->SetCanEverAffectNavigation(false);
				Tracks->SetCastShadow(false);
				Tracks->SetVisibleInSceneCaptureOnly(true);
				Tracks->SetLightingChannels(false, true, false);
				Tracks->RegisterComponent();
				GeneratedComponents.Add(Tracks);
				if (bAdded) { AddAdditionTarget(Tracks); }

				USkeletalMeshComponent* Upper = NewObject<USkeletalMeshComponent>(this);
				AddInstanceComponent(Upper);
				Upper->SetupAttachment(ModuleMesh);
				Upper->SetMobility(EComponentMobility::Movable);
				Upper->SetSkeletalMesh(ExcavatorUpperMesh);
				Upper->SetRelativeLocation(Desc.PivotUE);
				Upper->SetRelativeRotation(FRotator(0.0, Desc.YawDeg, 0.0));
				Upper->SetRelativeScale3D(FVector(Desc.MeshScale));
				Upper->SetForcedLOD(bMiniature && ExcavatorUpperMesh->GetLODNum() > 1 ? 2 : 1);
				for (int32 MaterialIndex = 0; MaterialIndex < ExcavatorUpperMesh->GetMaterials().Num(); ++MaterialIndex)
				{
					if (ExcavatorUpperMesh->GetMaterials()[MaterialIndex].MaterialSlotName == TEXT("Metal_Yellow"))
					{
						Upper->SetMaterial(MaterialIndex, MaterialForColor(PaintColor));
					}
				}
				Upper->SetCollisionEnabled(ECollisionEnabled::NoCollision);
				Upper->SetCanEverAffectNavigation(false);
				Upper->SetCastShadow(false);
				Upper->SetVisibleInSceneCaptureOnly(true);
				Upper->SetLightingChannels(false, true, false);
				Upper->RegisterComponent();
				Upper->SetComponentTickEnabled(false);
				Upper->PlayAnimation(ExcavatorDigAnimation, true);
				Upper->SetPlayRate(ExcavatorDigAnimation->GetPlayLength() / Rig.Period);
				const float InitialPosition = !bMiniature && Rig.bActive
					? static_cast<float>(FMath::Frac(Rig.Phase / UE_TWO_PI) * ExcavatorDigAnimation->GetPlayLength()) : 0.f;
				Upper->SetPosition(InitialPosition, false);
				Upper->TickAnimation(0.f, false);
				Upper->RefreshBoneTransforms();
				GeneratedComponents.Add(Upper);
				BuildExcavatorPayload(Rig, Upper);
				Rig.Component = Upper;
			}
			else if (Desc.Kind == EDioramaRigKind::OilPump)
			{
				if (!OilPumpMesh || !OilPumpAnimation)
				{
					UE_LOG(LogTemp, Warning, TEXT("Overseas diorama oil pump mesh or animation is missing"));
					continue;
				}
				USkeletalMeshComponent* Pump = NewObject<USkeletalMeshComponent>(this);
				AddInstanceComponent(Pump);
				Pump->SetupAttachment(ModuleMesh);
				Pump->SetSkeletalMesh(OilPumpMesh);
				const FBoxSphereBounds Bounds = OilPumpMesh->GetBounds();
				const double Length = Bounds.BoxExtent.Y * 2.0;
				const double Scale = Length > UE_KINDA_SMALL_NUMBER ? 460.0 * Desc.MeshScale / Length : 1.0;
				Pump->SetRelativeScale3D(FVector(Scale));
				Pump->SetRelativeLocation(Desc.PivotUE + FVector(0.0, 0.0,
					-(Bounds.Origin.Z - Bounds.BoxExtent.Z) * Scale));
				Pump->SetCollisionEnabled(ECollisionEnabled::NoCollision);
				Pump->SetCanEverAffectNavigation(false);
				Pump->SetCastShadow(false);
				Pump->SetVisibleInSceneCaptureOnly(true);
				Pump->SetLightingChannels(false, true, false);
				Pump->RegisterComponent();
				Pump->SetComponentTickEnabled(false);
				Pump->PlayAnimation(OilPumpAnimation, true);
				Pump->SetPosition(0.f, false);
				Pump->TickAnimation(0.f, false);
				Pump->RefreshBoneTransforms();
				GeneratedComponents.Add(Pump);
				Rig.Component = Pump;
			}
			else
			{
				UProceduralMeshComponent* RigMesh = NewMeshComponent(ModuleMesh, Desc.PivotUE);
				RigMesh->SetRelativeRotation(FRotator(0.0, Desc.YawDeg, 0.0));
				CommitGeometry(RigMesh, Desc.Geometry);
				Rig.Component = RigMesh;
				if (Desc.Kind == EDioramaRigKind::Drill)
				{
					FDioramaGeometry SpindleGeometry;
					DioramaMineEquipment::DrillSpindle(SpindleGeometry, bMiniature);
					UProceduralMeshComponent* Spindle = NewMeshComponent(RigMesh, FVector::ZeroVector);
					Spindle->ComponentTags.Add(TEXT("DrillSpindle"));
					CommitGeometry(Spindle, SpindleGeometry);
					Rig.Component = Spindle;
					if (bAdded) { AddAdditionTarget(RigMesh); }
					if (!bMiniature)
					{
						FDioramaGeometry ChipGeometry;
						ChipGeometry.Cyl(0.075, 0.16, 0.22, DioramaModules::Hex(DioramaPalette::Earth2), 0.0, 0.0, 0.0, 5);
						for (int32 ChipIndex = 0; ChipIndex < 6; ++ChipIndex)
						{
							UProceduralMeshComponent* Chip = NewMeshComponent(RigMesh, FVector(0.0, 0.0, 12.0));
							Chip->ComponentTags.Add(TEXT("DrillSoilChip"));
							CommitGeometry(Chip, ChipGeometry);
							Chip->SetHiddenInGame(!Desc.bActive);
							Rig.Packets.Add(Chip);
						}
						if (Desc.bActive && MineDustSystem && FApp::CanEverRender())
						{
							UNiagaraComponent* Dust = NewObject<UNiagaraComponent>(this);
							Dust->SetupAttachment(RigMesh);
							Dust->SetRelativeLocation(FVector(0.0, 0.0, 8.0));
							Dust->SetAutoActivate(false);
							Dust->SetAutoDestroy(false);
							Dust->SetForceSolo(true);
							Dust->SetAllowScalability(false);
							Dust->SetAsset(MineDustSystem);
							Dust->SetVariableFloat(TEXT("User.Scale"), 0.13f);
							Dust->SetVariableFloat(TEXT("User.Smoke_Particle_Life"), 0.5f);
							Dust->SetVisibleInSceneCaptureOnly(true);
							Dust->SetCastShadow(false);
							Dust->SetHiddenInGame(true);
							Dust->ComponentTags.Add(TEXT("DrillContactDust"));
							Dust->RegisterComponent();
							Dust->SetComponentTickEnabled(false);
							GeneratedComponents.Add(Dust);
							Rig.DrillDust = Dust;
						}
					}
				}
			}
			if (bAdded)
			{
				if (Rig.Component.IsValid()) { AddAdditionTarget(Rig.Component.Get()); }
				if (!BurstSlots.Contains(Desc.Slot))
				{
					BuildAdditionBurst(ModuleMesh, Desc.PivotUE + FVector(0.0, 0.0, 100.0));
					BurstSlots.Add(Desc.Slot);
				}
			}
			Rigs.Add(MoveTemp(Rig));
			if (Desc.Kind == EDioramaRigKind::CraneTrolley)
			{
				BuildPortHoist(Rigs.Num() - 1);
			}
		}
	}

	for (USceneCaptureComponent2D* Capture : { LiveCapture.Get(), StillCapture.Get() })
	{
		Capture->ShowOnlyActors.Reset();
		Capture->ShowOnlyActors.Add(this);
	}

	if (!bLive || !ModuleTypes.Contains(FocusedModule))
	{
		FocusedModule = Spec.PrimaryModule();
	}
	Goal = ComputeGoal(FocusedModule);
	UpdateLiveFraming();
	if (!bLive || IntroTime < 0.f)
	{
		Current = Goal;
		ApplyLiveCamera(Current);
	}
	RefreshProductionAudio();
	RefreshMiningDust();
}

FDioramaLiveCamera AOverseasDioramaStage::ComputeGoal(EDioramaModule Module) const
{
	FDioramaLiveCamera Cam;
	int32 Index = ModuleTypes.IndexOfByKey(Module);
	if (Index == INDEX_NONE)
	{
		Index = ModuleTypes.IndexOfByKey(BuiltSpec.PrimaryModule());
	}
	if (Index == INDEX_NONE)
	{
		return Cam;
	}
	const FBox2D& Rect = ModuleRectsM[Index];
	const FVector2D Offset = ModuleOffsetsM[Index];
	const FVector2D Center = Rect.GetCenter() + Offset;
	Cam.TargetM = FVector(Center.X, 0.0, Center.Y);
	const double Width = Rect.Max.X - Rect.Min.X;
	const bool bMine = ModuleTypes[Index] == EDioramaModule::Mine;
	const double FramingSpan = bMine ? FMath::Max(Width, Rect.GetSize().Y) : Width;
	Cam.DistM = ModuleTypes[Index] == EDioramaModule::Factory
		? kDioFactoryDistM
		: FMath::Clamp(FramingSpan * kDioDistPerWidth, kDioMinDistM, kDioMaxDistM);
	if (bMine)
	{
		Cam.YawDeg = kDioMineYawDeg;
		Cam.PitchDeg = kDioMinePitchDeg;
	}
	return Cam;
}

void AOverseasDioramaStage::FocusModule(EDioramaModule Module, bool bInstant)
{
	if (Module != FocusedModule) { ResetAdditionFeedback(); }
	FocusedModule = ModuleTypes.Contains(Module) ? Module : BuiltSpec.PrimaryModule();
	Goal = ComputeGoal(FocusedModule);
	UpdateLiveFraming();
	if (bInstant)
	{
		Current = Goal;
		IntroTime = -1.f;
		ApplyLiveCamera(Current);
	}
	RefreshProductionAudio();
	RefreshMiningDust();
}

void AOverseasDioramaStage::PlayIntro()
{
	IntroFrom = Goal;
	IntroFrom.DistM = 250.0;
	IntroFrom.PitchDeg = 80.0;
	IntroFrom.YawDeg = -8.0;
	Current = IntroFrom;
	IntroTime = 0.f;
	ContentRoot->SetRelativeLocation(FVector(0.0, 0.0, -kDioIntroRiseM * 100.0));
	ApplyLiveCamera(Current);
}

void AOverseasDioramaStage::StartLive(UTextureRenderTarget2D* Target)
{
	if (!Target)
	{
		return;
	}
	LiveCapture->TextureTarget = Target;
	LiveCapture->bCaptureEveryFrame = true;
	bLive = true;
	SetActorTickEnabled(true);
	ApplyLiveCamera(Current);
	RefreshProductionAudio();
	RefreshMiningDust();
}

void AOverseasDioramaStage::CaptureLiveFrameNow()
{
	if (bLive && LiveCapture && LiveCapture->TextureTarget && FApp::CanEverRender())
	{
		ApplyLiveCamera(Current);
		LiveCapture->CaptureScene();
	}
}

void AOverseasDioramaStage::StopLive()
{
	StopProductionAudio();
	ResetAdditionFeedback();
	ProductionSpeedMultiplier = 1.f;
	if (bPortSaleActive) { FinishPortSale(); }
	if (LiveCapture)
	{
		LiveCapture->bCaptureEveryFrame = false;
		LiveCapture->TextureTarget = nullptr;
	}
	bLive = false;
	RefreshMiningDust();
	IntroTime = -1.f;
	if (ContentRoot)
	{
		ContentRoot->SetRelativeLocation(FVector::ZeroVector);
	}
	SetActorTickEnabled(false);
}

void AOverseasDioramaStage::UpdateLiveFraming()
{
	LiveFramingHalfTangents = FVector2D::ZeroVector;
	const int32 FocusIndex = ModuleTypes.IndexOfByKey(FocusedModule);
	if (!ContentRoot || !ModuleMeshes.IsValidIndex(FocusIndex))
	{
		return;
	}
	const FVector EyeM = CameraLocationM(Goal);
	const FVector EyeUE = FDioramaGeometry::ToUE(EyeM.X, EyeM.Y, EyeM.Z);
	const FVector LookUE = FDioramaGeometry::ToUE(Goal.TargetM.X, -1.5, Goal.TargetM.Z + 0.5);
	const FQuat CameraRotation = (LookUE - EyeUE).Rotation().Quaternion();
	const auto IncludeBounds = [this, &EyeUE, &CameraRotation](UPrimitiveComponent* Component)
	{
		// 입자 컬링 경계는 시설의 실제 외곽보다 훨씬 클 수 있다.
		if (Component->IsA<UNiagaraComponent>()) { return; }
		// ContentRoot 기준으로 재면 무대의 월드 위치와 진입 시 솟아오르는 이동이 구도에 섞이지 않는다.
		const FTransform ToContent = Component->GetComponentTransform().GetRelativeTransform(ContentRoot->GetComponentTransform());
		const auto IncludePoint = [this, &EyeUE, &CameraRotation, &ToContent](const FVector& LocalPoint)
		{
			const FVector View = CameraRotation.UnrotateVector(ToContent.TransformPosition(LocalPoint) - EyeUE);
			if (View.X > UE_KINDA_SMALL_NUMBER)
			{
				LiveFramingHalfTangents.X = FMath::Max(LiveFramingHalfTangents.X, FMath::Abs(View.Y) / View.X);
				LiveFramingHalfTangents.Y = FMath::Max(LiveFramingHalfTangents.Y, FMath::Abs(View.Z) / View.X);
			}
		};
		if (UProceduralMeshComponent* Procedural = Cast<UProceduralMeshComponent>(Component))
		{
			for (int32 SectionIndex = 0; SectionIndex < Procedural->GetNumSections(); ++SectionIndex)
			{
				const FProcMeshSection* Section = Procedural->GetProcMeshSection(SectionIndex);
				if (!Section || !Section->bSectionVisible) { continue; }
				for (const FProcMeshVertex& Vertex : Section->ProcVertexBuffer) { IncludePoint(Vertex.Position); }
			}
			return;
		}
		const FBox LocalBounds = Component->CalcBounds(FTransform::Identity).GetBox();
		if (!LocalBounds.IsValid) { return; }
		for (int32 Corner = 0; Corner < 8; ++Corner)
		{
			IncludePoint(FVector((Corner & 1) ? LocalBounds.Max.X : LocalBounds.Min.X,
				(Corner & 2) ? LocalBounds.Max.Y : LocalBounds.Min.Y,
				(Corner & 4) ? LocalBounds.Max.Z : LocalBounds.Min.Z));
		}
	};
	if (ModuleMeshes.Num() == 1)
	{
		IncludeBounds(TileMesh);
	}
	for (UPrimitiveComponent* Component : GeneratedComponents)
	{
		if (Component && (Component == ModuleMeshes[FocusIndex] || Component->IsAttachedTo(ModuleMeshes[FocusIndex])))
		{
			IncludeBounds(Component);
		}
	}
}

void AOverseasDioramaStage::ApplyLiveCamera(const FDioramaLiveCamera& Camera)
{
	if (!LiveCapture)
	{
		return;
	}
	const FVector EyeM = CameraLocationM(Camera);
	const FVector LookM(Camera.TargetM.X, -1.5, Camera.TargetM.Z + 0.5);
	const FVector EyeUE = FDioramaGeometry::ToUE(EyeM.X, EyeM.Y, EyeM.Z);
	const FVector LookUE = FDioramaGeometry::ToUE(LookM.X, LookM.Y, LookM.Z);
	LiveCapture->SetRelativeLocation(EyeUE);
	LiveCapture->SetRelativeRotation((LookUE - EyeUE).Rotation());

	double Aspect = 1.0;
	if (const UTextureRenderTarget2D* Target = LiveCapture->TextureTarget)
	{
		Aspect = Target->SizeY > 0 ? static_cast<double>(Target->SizeX) / Target->SizeY : 1.0;
	}
	// 목표 자세에서 구한 여백을 유지해야 진입 중 카메라 이동이 줌 연출로 보인다.
	const double TanHalfV = LiveFramingHalfTangents.IsNearlyZero()
		? FMath::Tan(FMath::DegreesToRadians(kDioVerticalFovDeg * 0.5))
		: FMath::Max(LiveFramingHalfTangents.X / Aspect, LiveFramingHalfTangents.Y) / kDioLiveFrameOccupancy;
	LiveCapture->FOVAngle = static_cast<float>(FMath::RadiansToDegrees(2.0 * FMath::Atan(TanHalfV * Aspect)));
}

void AOverseasDioramaStage::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	if (!bLive)
	{
		return;
	}
	AnimTime += DeltaSeconds;
	ProductionAnimTime += DeltaSeconds * ProductionSpeedMultiplier;

	if (IntroTime >= 0.f)
	{
		IntroTime += DeltaSeconds;
		const double K = EaseOut(IntroTime / kDioIntroCameraDuration);
		Current = LerpCamera(IntroFrom, Goal, K);
		const double Rise = EaseBack((IntroTime - kDioIntroRiseDelay) / kDioIntroRiseDuration);
		ContentRoot->SetRelativeLocation(FVector(0.0, 0.0, -kDioIntroRiseM * 100.0 * (1.0 - Rise)));
		if (IntroTime >= FMath::Max(kDioIntroCameraDuration, kDioIntroRiseDelay + kDioIntroRiseDuration))
		{
			IntroTime = -1.f;
			ContentRoot->SetRelativeLocation(FVector::ZeroVector);
		}
	}
	else
	{
		const double Dt = DeltaSeconds;
		Current.YawDeg += (Goal.YawDeg - Current.YawDeg) * FMath::Min(1.0, Dt * 8.0);
		Current.PitchDeg += (Goal.PitchDeg - Current.PitchDeg) * FMath::Min(1.0, Dt * 8.0);
		Current.DistM += (Goal.DistM - Current.DistM) * FMath::Min(1.0, Dt * 5.0);
		Current.TargetM = FMath::Lerp(Current.TargetM, Goal.TargetM, FMath::Min(1.0, Dt * 4.0));
	}
	ApplyLiveCamera(Current);
	TickRigs(DeltaSeconds);
	TickPortSale(DeltaSeconds);
	TickAdditionFeedback(DeltaSeconds);
}

void AOverseasDioramaStage::AddAdditionTarget(USceneComponent* Component, bool bBurst)
{
	if (!Component) { return; }
	FAdditionRuntime& Addition = Additions.AddDefaulted_GetRef();
	Addition.Component = Component;
	Addition.RestScale = Component->GetRelativeScale3D();
	Addition.RestLocation = Component->GetRelativeLocation();
	Addition.bBurst = bBurst;
	Component->SetRelativeScale3D(Addition.RestScale * (bBurst ? 0.05 : 0.78));
}

void AOverseasDioramaStage::BuildAdditionBurst(USceneComponent* Parent, const FVector& Location)
{
	FDioramaGeometry Geometry;
	for (int32 Index = 0; Index < 6; ++Index)
	{
		const double Angle = UE_DOUBLE_TWO_PI * Index / 6.0;
		const FVector Center(2.0 * FMath::Cos(Angle), 0.5 + (Index % 2) * 0.4, 2.0 * FMath::Sin(Angle));
		const FVector Top = Center + FVector(0.0, 0.55, 0.0);
		const FVector Bottom = Center - FVector(0.0, 0.55, 0.0);
		const FColor Color = DioramaModules::Hex(Index % 2 ? 0xFFF1BF : 0xF4C65D);
		for (int32 Side = 0; Side < 4; ++Side)
		{
			const double A = UE_DOUBLE_TWO_PI * Side / 4.0;
			const double B = UE_DOUBLE_TWO_PI * (Side + 1) / 4.0;
			const FVector P = Center + FVector(0.19 * FMath::Cos(A), 0.0, 0.19 * FMath::Sin(A));
			const FVector Q = Center + FVector(0.19 * FMath::Cos(B), 0.0, 0.19 * FMath::Sin(B));
			Geometry.Triangle(Top, Q, P, Color);
			Geometry.Triangle(Bottom, P, Q, Color);
		}
	}
	UProceduralMeshComponent* Burst = NewMeshComponent(Parent, Location);
	Burst->ComponentTags.Add(TEXT("DioramaAdditionBurst"));
	CommitGeometry(Burst, Geometry);
	AddAdditionTarget(Burst, true);
}

void AOverseasDioramaStage::TickAdditionFeedback(float DeltaSeconds)
{
	if (FMotionGate::IsReduced()) { ResetAdditionFeedback(); return; }
	for (FAdditionRuntime& Addition : Additions)
	{
		USceneComponent* Component = Addition.Component.Get();
		if (!Component) { continue; }
		Addition.Elapsed += DeltaSeconds;
		const float T = FMath::Clamp(Addition.Elapsed / 0.48f, 0.f, 1.f);
		if (Addition.bBurst)
		{
			const float Spread = FWidgetAnimationUtils::EaseOutQuad(T);
			const float Size = T < 0.22f ? FMath::Lerp(0.05f, 1.f, T / 0.22f)
				: FMath::Lerp(1.f, 0.f, (T - 0.22f) / 0.78f);
			Component->SetRelativeScale3D(Addition.RestScale * FVector(0.5 + Spread, 0.5 + Spread, Size));
			Component->SetRelativeLocation(Addition.RestLocation + FVector(0.0, 0.0, Spread * 140.0));
		}
		else
		{
			const float Scale = FMath::Lerp(0.78f, 1.f, FWidgetAnimationUtils::EaseOutBack(FMath::Min(T / 0.8f, 1.f)));
			Component->SetRelativeScale3D(Addition.RestScale * Scale);
		}
	}
	if (Additions.Num() && Additions[0].Elapsed >= 0.48f) { ResetAdditionFeedback(); }
}

void AOverseasDioramaStage::ResetAdditionFeedback()
{
	for (const FAdditionRuntime& Addition : Additions)
	{
		if (USceneComponent* Component = Addition.Component.Get())
		{
			if (Addition.bBurst)
			{
				GeneratedComponents.Remove(Cast<UPrimitiveComponent>(Component));
				Component->DestroyComponent();
			}
			else { Component->SetRelativeScale3D(Addition.RestScale); }
		}
	}
	Additions.Reset();
}

void AOverseasDioramaStage::SetProductionSpeedMultiplier(float Multiplier)
{
	ProductionSpeedMultiplier = !bBuiltMiniature && FMath::IsFinite(Multiplier)
		? FMath::Clamp(Multiplier, 1.f, OverseasHoldBoost::Multiplier) : 1.f;
	RefreshProductionAudio();
}

void AOverseasDioramaStage::TickRigs(float DeltaSeconds)
{
	const float ProductionDeltaSeconds = DeltaSeconds * ProductionSpeedMultiplier;
	for (FRigRuntime& Rig : Rigs)
	{
		const EDioramaRigKind Kind = static_cast<EDioramaRigKind>(Rig.Kind);
		const float T = Kind == EDioramaRigKind::Ship || Kind == EDioramaRigKind::CraneTrolley
			? AnimTime : ProductionAnimTime;
		const float Wave = FMath::Sin(UE_TWO_PI * (T / Rig.Period) + Rig.Phase);
		if (Kind == EDioramaRigKind::BeltPackets)
		{
			const double Length = FVector::Dist(Rig.PathStart, Rig.PathEnd);
			const int32 Count = Rig.Packets.Num();
			for (int32 i = 0; i < Count; ++i)
			{
				UPrimitiveComponent* Packet = Rig.Packets[i].Get();
				if (!Packet)
				{
					continue;
				}
				Packet->SetHiddenInGame(!Rig.bActive);
				if (!Rig.bActive || Length <= KINDA_SMALL_NUMBER)
				{
					continue;
				}
				const double Travel = (T * Rig.Speed * 100.0) / Length + static_cast<double>(i) / Count;
				const double Alpha = Travel - FMath::FloorToDouble(Travel);
				Packet->SetRelativeLocation(FMath::Lerp(Rig.PathStart, Rig.PathEnd, Alpha));
			}
			continue;
		}

		USceneComponent* Component = Rig.Component.Get();
		if (!Component)
		{
			continue;
		}
		switch (Kind)
		{
		case EDioramaRigKind::Drill:
		{
			if (!Rig.bActive || bBuiltMiniature) { break; }
			Component->SetRelativeRotation(FRotator(0.0, FMath::Fmod(T * 540.0 + Rig.Phase * 180.0, 360.0), 0.0));
			Component->SetRelativeLocation(FVector(0.0, 0.0, 3.5 * FMath::Sin(T * UE_TWO_PI * 4.0 + Rig.Phase)));
			for (int32 ChipIndex = 0; ChipIndex < Rig.Packets.Num(); ++ChipIndex)
			{
				if (UPrimitiveComponent* Chip = Rig.Packets[ChipIndex].Get())
				{
					const double Flight = FMath::Frac(T / 0.72 + Rig.Phase + static_cast<double>(ChipIndex) / Rig.Packets.Num());
					const double Angle = Rig.Phase + ChipIndex * 2.4;
					const double Radius = 14.0 + Flight * 95.0;
					Chip->SetRelativeLocation(FVector(FMath::Cos(Angle) * Radius, FMath::Sin(Angle) * Radius,
						12.0 + 65.0 * FMath::Sin(Flight * UE_DOUBLE_PI)));
					Chip->SetRelativeScale3D(FVector(1.0 - FMath::Square(Flight)));
					Chip->SetRelativeRotation(FRotator(Flight * 180.0, Angle * 180.0 / UE_DOUBLE_PI, Flight * 90.0));
				}
			}
			if (UNiagaraComponent* Dust = Rig.DrillDust.Get(); Dust && !Dust->bHiddenInGame)
			{
				// 비동기 에셋 준비로 미뤄진 최초 활성화도 생산 시계에서 다시 시도한다.
				if (!Rig.bDrillDustStarted)
				{
					Dust->Activate(true);
					Dust->SetComponentTickEnabled(false);
					Rig.bDrillDustStarted = Dust->IsActive();
					if (!Rig.bDrillDustStarted) { break; }
				}
				Rig.DrillDustTime += ProductionDeltaSeconds;
				if (Rig.DrillDustTime >= 0.95f)
				{
					Rig.DrillDustTime = FMath::Fmod(Rig.DrillDustTime, 0.95f);
					Dust->Activate(true);
					Dust->SetComponentTickEnabled(false);
					Rig.bDrillDustStarted = Dust->IsActive();
				}
				Dust->AdvanceSimulation(1, ProductionDeltaSeconds);
			}
		}
			break;
		case EDioramaRigKind::RobotArm:
			Component->SetRelativeRotation(FRotator(0.0, Rig.YawDeg + (Rig.bActive ? Rig.Amplitude * Wave : 0.0), 0.0));
			break;
		case EDioramaRigKind::Excavator:
		{
			USkeletalMeshComponent* Upper = CastChecked<USkeletalMeshComponent>(Component);
			if (Rig.bActive && !bBuiltMiniature)
			{
				Upper->TickAnimation(ProductionDeltaSeconds, false);
				Upper->RefreshBoneTransforms();
			}
			TickExcavatorPayload(Rig, Upper);
		}
			break;
		case EDioramaRigKind::OilPump:
			if (Rig.bActive)
			{
				USkeletalMeshComponent* Pump = Cast<USkeletalMeshComponent>(Component);
				Pump->TickAnimation(ProductionDeltaSeconds, false);
				Pump->RefreshBoneTransforms();
			}
			break;
		case EDioramaRigKind::CraneTrolley:
			break;
		case EDioramaRigKind::Truck:
		{
			if (Rig.PathStart.Equals(Rig.PathEnd))
			{
				break;
			}
			const double Phase01 = FMath::Fmod(T / Rig.Period + Rig.Phase, 1.0);
			const bool bForward = Phase01 < 0.5;
			const double Alpha = bForward ? Phase01 * 2.0 : 2.0 - Phase01 * 2.0;
			const FVector Dir = (Rig.PathEnd - Rig.PathStart) * (bForward ? 1.0 : -1.0);
			const FQuat Rotation = FRotator(0.0, Dir.Rotation().Yaw + kDioTruckYawOffsetDeg, 0.0).Quaternion();
			Component->SetRelativeLocation(FMath::Lerp(Rig.PathStart, Rig.PathEnd, Alpha) - Rotation.RotateVector(Rig.MeshBaseOffset));
			Component->SetRelativeRotation(Rotation);
			break;
		}
		case EDioramaRigKind::Ship:
			if (PortDepartureTime < 0.f)
			{
				Component->SetRelativeLocation(Rig.BaseLocation + FVector(0.0, 0.0, Rig.Amplitude * 100.0 * Wave));
			}
			break;
		case EDioramaRigKind::Flare:
			Component->SetRelativeScale3D(FVector(1.0 + 0.15 * FMath::Sin(T * 9.0 + Rig.Phase)));
			break;
		default:
			break;
		}
	}
}

void AOverseasDioramaStage::RefreshMiningDust()
{
	for (FRigRuntime& Rig : Rigs)
	{
		UNiagaraComponent* Dust = Rig.DrillDust.Get();
		if (!Dust) { continue; }
		const bool bShouldEmit = bLive && !bBuiltMiniature && Rig.bActive && FocusedModule == EDioramaModule::Mine;
		if (bShouldEmit && Dust->bHiddenInGame)
		{
			Rig.DrillDustTime = FMath::Frac(Rig.Phase) * 0.95f;
			Dust->SetHiddenInGame(false);
			Dust->Activate(true);
			Dust->SetComponentTickEnabled(false);
			Rig.bDrillDustStarted = Dust->IsActive();
		}
		else if (!bShouldEmit)
		{
			Dust->DeactivateImmediate();
			Dust->SetHiddenInGame(true);
			Dust->SetComponentTickEnabled(false);
			Rig.bDrillDustStarted = false;
		}
	}
}

void AOverseasDioramaStage::SetPacketsHidden(bool bHide)
{
	for (FRigRuntime& Rig : Rigs)
	{
		for (const TWeakObjectPtr<UPrimitiveComponent>& Packet : Rig.Packets)
		{
			if (UPrimitiveComponent* P = Packet.Get())
			{
				P->SetHiddenInGame(bHide || !Rig.bActive);
			}
		}
	}
}

bool AOverseasDioramaStage::CaptureStill(UTextureRenderTarget2D*& InOutTarget, FDioramaStillInfo& OutInfo)
{
	if (!bHasBuild || !bBuiltMiniature)
	{
		return false;
	}

	const double X0 = TileRectM.Min.X, X1 = TileRectM.Max.X, Z0 = TileRectM.Min.Y, Z1 = TileRectM.Max.Y;
	const double Cx = (X0 + X1) * 0.5, Cz = (Z0 + Z1) * 0.5;
	const bool bMine = BuiltSpec.PrimaryModule() == EDioramaModule::Mine;
	const double Yw = FMath::DegreesToRadians(bMine ? kDioMineYawDeg : kDioStillYawDeg);
	const double Pt = FMath::DegreesToRadians(bMine ? kDioMineStillPitchDeg : kDioStillPitchDeg);
	const FVector Eye(Cx + kDioStillDistM * FMath::Cos(Pt) * FMath::Sin(Yw), kDioStillDistM * FMath::Sin(Pt),
		Cz + kDioStillDistM * FMath::Cos(Pt) * FMath::Cos(Yw));
	const FVector Target(Cx, 0.0, Cz);
	// three.js lookAt 과 같은 카메라 기저(오른손, 위 = +Y)
	const FVector AxisZ = (Eye - Target).GetSafeNormal();
	const FVector AxisX = FVector::CrossProduct(FVector(0.0, 1.0, 0.0), AxisZ).GetSafeNormal();
	const FVector AxisY = FVector::CrossProduct(AxisZ, AxisX);

	double A = TNumericLimits<double>::Max(), B = -A, C = A, D = -A;
	for (double X : { X0, X1 })
	{
		for (double Z : { Z0, Z1 })
		{
			for (double Y : { kDioStillMinY, kDioStillMaxY })
			{
				const FVector Rel = FVector(X, Y, Z) - Eye;
				const double U = FVector::DotProduct(Rel, AxisX);
				const double V = FVector::DotProduct(Rel, AxisY);
				A = FMath::Min(A, U); B = FMath::Max(B, U);
				C = FMath::Min(C, V); D = FMath::Max(D, V);
			}
		}
	}
	A -= 1.0; B += 1.0; C -= 1.0; D += 1.0;

	const int32 W = FMath::Clamp(FMath::CeilToInt((B - A) * StillPixelsPerMeter), 1, kDioStillMaxPx);
	const int32 H = FMath::Clamp(FMath::CeilToInt((D - C) * StillPixelsPerMeter), 1, kDioStillMaxPx);
	const FVector PivotRel = Target - Eye;
	OutInfo.SizePx = FIntPoint(W, H);
	OutInfo.PivotPx = FVector2D((FVector::DotProduct(PivotRel, AxisX) - A) * StillPixelsPerMeter,
		(D - FVector::DotProduct(PivotRel, AxisY)) * StillPixelsPerMeter);
	OutInfo.ContentBoundsPx = FBox2D(ForceInit);
	const double PixelsPerMeter = W / (B - A);
	const auto ProjectPoint = [&](const FVector& PointUE)
	{
		const FVector PointM(PointUE.Y / 100.0, PointUE.Z / 100.0, -PointUE.X / 100.0);
		const FVector Rel = PointM - Eye;
		OutInfo.ContentBoundsPx += FVector2D(
			(FVector::DotProduct(Rel, AxisX) - A) * PixelsPerMeter,
			H * 0.5 - (FVector::DotProduct(Rel, AxisY) - (C + D) * 0.5) * PixelsPerMeter);
	};
	TSet<const UPrimitiveComponent*> HiddenPackets;
	for (const FRigRuntime& Rig : Rigs)
	{
		for (const TWeakObjectPtr<UPrimitiveComponent>& Packet : Rig.Packets) { HiddenPackets.Add(Packet.Get()); }
	}
	const auto IncludeComponent = [&](UPrimitiveComponent* Component)
	{
		if (!Component || !Component->IsVisible() || Component->bHiddenInGame || HiddenPackets.Contains(Component)) { return; }
		// 무대의 월드 위치는 빼고, ContentRoot의 높이 배율은 캡처와 동일하게 포함한다.
		const FTransform ToStage = Component->GetComponentTransform().GetRelativeTransform(StageRoot->GetComponentTransform());
		if (UProceduralMeshComponent* Procedural = Cast<UProceduralMeshComponent>(Component))
		{
			for (int32 SectionIndex = 0; SectionIndex < Procedural->GetNumSections(); ++SectionIndex)
			{
				const FProcMeshSection* Section = Procedural->GetProcMeshSection(SectionIndex);
				if (!Section || !Section->bSectionVisible) { continue; }
				for (const FProcMeshVertex& Vertex : Section->ProcVertexBuffer) { ProjectPoint(ToStage.TransformPosition(Vertex.Position)); }
			}
		}
		else
		{
			const FBox LocalBounds = Component->CalcBounds(FTransform::Identity).GetBox();
			if (!LocalBounds.IsValid) { return; }
			for (int32 Corner = 0; Corner < 8; ++Corner)
			{
				ProjectPoint(ToStage.TransformPosition(FVector(
					(Corner & 1) ? LocalBounds.Max.X : LocalBounds.Min.X,
					(Corner & 2) ? LocalBounds.Max.Y : LocalBounds.Min.Y,
					(Corner & 4) ? LocalBounds.Max.Z : LocalBounds.Min.Z)));
			}
		}
	};
	IncludeComponent(TileMesh);
	for (UPrimitiveComponent* Component : GeneratedComponents) { IncludeComponent(Component); }
	if (OutInfo.ContentBoundsPx.bIsValid)
	{
		OutInfo.ContentBoundsPx.Min = FVector2D(FMath::Clamp(OutInfo.ContentBoundsPx.Min.X, 0.0, static_cast<double>(W)),
			FMath::Clamp(OutInfo.ContentBoundsPx.Min.Y, 0.0, static_cast<double>(H)));
		OutInfo.ContentBoundsPx.Max = FVector2D(FMath::Clamp(OutInfo.ContentBoundsPx.Max.X, 0.0, static_cast<double>(W)),
			FMath::Clamp(OutInfo.ContentBoundsPx.Max.Y, 0.0, static_cast<double>(H)));
	}

	if (!FApp::CanEverRender())
	{
		return true;
	}

	if (!InOutTarget)
	{
		InOutTarget = NewObject<UTextureRenderTarget2D>(this);
		InOutTarget->RenderTargetFormat = RTF_RGBA16f;
		InOutTarget->ClearColor = FLinearColor(0.f, 0.f, 0.f, 1.f);
		InOutTarget->InitAutoFormat(W, H);
		InOutTarget->UpdateResourceImmediate(true);
	}
	else if (InOutTarget->SizeX != W || InOutTarget->SizeY != H)
	{
		InOutTarget->ResizeTarget(W, H);
	}

	const FVector CenterM = Eye + AxisX * ((A + B) * 0.5) + AxisY * ((C + D) * 0.5);
	const FVector ForwardUE = MockupDirToUE(-AxisZ);
	const FVector UpUE = MockupDirToUE(AxisY);
	StillCapture->SetRelativeLocation(FDioramaGeometry::ToUE(CenterM.X, CenterM.Y, CenterM.Z));
	StillCapture->SetRelativeRotation(FRotationMatrix::MakeFromXZ(ForwardUE, UpUE).Rotator());
	StillCapture->OrthoWidth = static_cast<float>((B - A) * 100.0);
	StillCapture->TextureTarget = InOutTarget;

	SetPacketsHidden(true);
	StillCapture->CaptureScene();
	SetPacketsHidden(false);
	return true;
}
