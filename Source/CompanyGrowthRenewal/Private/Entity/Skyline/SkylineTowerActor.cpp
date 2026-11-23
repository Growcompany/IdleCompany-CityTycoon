#include "Entity/Skyline/SkylineTowerActor.h"

#include "Components/InstancedStaticMeshComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "Engine/GameInstance.h"
#include "Engine/World.h"
#include "Entity/Skyline/SkylineTowerLayout.h"
#include "Manager/SettingsManagerSubsystem.h"
#include "Manager/TableManagerSubsystem.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Materials/MaterialInterface.h"
#include "ProceduralMeshComponent.h"
#include "Table/BuildingData.h"
#include "Table/CompanyInfoTable.h"
#include "Table/SkylineTowerTable.h"
#include "UObject/ConstructorHelpers.h"
#include "Util/InstancedMeshRefresh.h"
#include "Utils/MobileFacadeMaterialTuning.h"

namespace SkylineTowerParams
{
	const FName WallColor(TEXT("Walls_Color"));
	const FName Wall1Color(TEXT("Walls_1_Color"));
	const FName WindowsColor(TEXT("Windows_Color"));
	const FName FramesColor(TEXT("Frames_Color"));
	const FName WallGlow(TEXT("Night_Wall_Glow"));
	const FName WindowEmissive(TEXT("Window_Emissive_Color"));
	const FName WindowDensity(TEXT("Window_Light_Density"));
	const FName MetalColor(TEXT("Color"));
	const FName MetalEmissiveColor(TEXT("EmissiveColor"));
	const FName MetalEmissiveStrength(TEXT("EmissiveStrength"));
	const FName UnlitIntensity(TEXT("Intensity"));
	constexpr float MaxCrownHeightCm = 3000.0f;
	constexpr float CrownRimThicknessRatio = 0.14f;
	constexpr float FlashScaleXY = 1.012f;
	// 색 순서 = SparkISMs 순서: 따뜻한 흰색 · 흰색 · 띠 색 · 금색 A · 금색 B
	constexpr int32 SparkColorCount = 5;
	constexpr int32 SparkSlotsPerColor = 64;
	constexpr int32 BurstRingPoolSize = 6;
	constexpr int32 BurstRingSegments = 64;
	constexpr float BurstRingThickness = 0.18f;
	constexpr float BurstRingOpacity = 0.85f;
	// 시안은 마지막 0.15초에 투명도로 사라진다 — 더하기 ISM 은 인스턴스별 투명도가 없어 크기로 사라지게 한다
	constexpr float SparkFadeSeconds = 0.15f;
}

namespace SkylineTowerLocal
{
	UInstancedStaticMeshComponent* MakeQuietISM(AActor* Owner, USceneComponent* Parent, const TCHAR* Name)
	{
		UInstancedStaticMeshComponent* ISM = Owner->CreateDefaultSubobject<UInstancedStaticMeshComponent>(Name);
		ISM->SetupAttachment(Parent);
		ISM->SetMobility(EComponentMobility::Movable);
		ISM->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		ISM->SetCanEverAffectNavigation(false);
		ISM->SetCastShadow(false);
		ISM->bNeverDistanceCull = true;
		return ISM;
	}

	UStaticMeshComponent* MakeQuietMesh(AActor* Owner, USceneComponent* Parent, const TCHAR* Name)
	{
		UStaticMeshComponent* Mesh = Owner->CreateDefaultSubobject<UStaticMeshComponent>(Name);
		Mesh->SetupAttachment(Parent);
		Mesh->SetMobility(EComponentMobility::Movable);
		Mesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		Mesh->SetCanEverAffectNavigation(false);
		Mesh->SetCastShadow(false);
		Mesh->bNeverDistanceCull = true;
		return Mesh;
	}

	void SetAllSlots(UMeshComponent* Mesh, UMaterialInterface* Material, int32 SlotLimit = MAX_int32)
	{
		if (!Mesh || !Material)
		{
			return;
		}
		const int32 Count = FMath::Min(Mesh->GetNumMaterials(), SlotLimit);
		for (int32 SlotIndex = 0; SlotIndex < Count; ++SlotIndex)
		{
			Mesh->SetMaterial(SlotIndex, Material);
		}
	}
}

using namespace SkylineTowerLocal;

ASkylineTowerActor::ASkylineTowerActor()
{
	PrimaryActorTick.bCanEverTick = true;

	Root = CreateDefaultSubobject<USceneComponent>(TEXT("Root"));
	SetRootComponent(Root);
	Root->SetMobility(EComponentMobility::Movable);

	BaseMeshComp = MakeQuietMesh(this, Root, TEXT("BaseMesh"));
	LitISM = MakeQuietISM(this, Root, TEXT("LitISM"));
	DarkISM = MakeQuietISM(this, Root, TEXT("DarkISM"));
	MullionISM = MakeQuietISM(this, Root, TEXT("MullionISM"));
	BandISM = MakeQuietISM(this, Root, TEXT("BandISM"));
	TopMeshComp = MakeQuietMesh(this, Root, TEXT("TopMesh"));
	CrownRimComp = MakeQuietMesh(this, Root, TEXT("CrownRim"));
	SpireComp = MakeQuietMesh(this, Root, TEXT("Spire"));
	BeaconISM = MakeQuietISM(this, Root, TEXT("BeaconISM"));
	BeaconISM->NumCustomDataFloats = 1; // [0]=BlinkGate(1=대형 깜빡) — M_AviationBeacon PerInstanceCustomData
	FlashMeshComp = MakeQuietMesh(this, Root, TEXT("FlashMesh"));
	FlashMeshComp->SetVisibility(false);

	RingComp = CreateDefaultSubobject<UProceduralMeshComponent>(TEXT("Ring"));
	RingComp->SetupAttachment(Root);
	RingComp->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	RingComp->SetCastShadow(false);
	RingComp->bUseComplexAsSimpleCollision = false;

	for (int32 ColorIndex = 0; ColorIndex < SkylineTowerParams::SparkColorCount; ++ColorIndex)
	{
		UInstancedStaticMeshComponent* SparkISM = MakeQuietISM(this, Root, *FString::Printf(TEXT("SparkISM%d"), ColorIndex));
		SparkISM->SetVisibility(false);
		SparkISMs.Add(SparkISM);
	}
	for (int32 RingIndex = 0; RingIndex < SkylineTowerParams::BurstRingPoolSize; ++RingIndex)
	{
		UProceduralMeshComponent* BurstRing = CreateDefaultSubobject<UProceduralMeshComponent>(*FString::Printf(TEXT("BurstRing%d"), RingIndex));
		BurstRing->SetupAttachment(Root);
		BurstRing->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		BurstRing->SetCastShadow(false);
		BurstRing->bUseComplexAsSimpleCollision = false;
		BurstRing->SetVisibility(false);
		BurstRingComps.Add(BurstRing);
	}

	static ConstructorHelpers::FObjectFinder<UStaticMesh> CubeFinder(TEXT("/Engine/BasicShapes/Cube.Cube"));
	static ConstructorHelpers::FObjectFinder<UStaticMesh> SphereFinder(TEXT("/Engine/BasicShapes/Sphere.Sphere"));
	static ConstructorHelpers::FObjectFinder<UStaticMesh> CylinderFinder(TEXT("/Engine/BasicShapes/Cylinder.Cylinder"));
	static ConstructorHelpers::FObjectFinder<UMaterialInterface> FacadeFinder(
		TEXT("/Game/ModernBuildings/Materials/MI_Simple_DeepNight_B.MI_Simple_DeepNight_B"));
	static ConstructorHelpers::FObjectFinder<UMaterialInterface> MullionFinder(
		TEXT("/Game/CompanyGrowth/Skyline/Materials/MI_Skyline_Mullion.MI_Skyline_Mullion"));
	static ConstructorHelpers::FObjectFinder<UMaterialInterface> SilverFinder(
		TEXT("/Game/CompanyGrowth/Skyline/Materials/MI_Skyline_Silver.MI_Skyline_Silver"));
	static ConstructorHelpers::FObjectFinder<UMaterialInterface> BandFinder(
		TEXT("/Game/CompanyGrowth/Skyline/Materials/MI_Skyline_Band.MI_Skyline_Band"));
	static ConstructorHelpers::FObjectFinder<UMaterialInterface> RingFinder(
		TEXT("/Game/CompanyGrowth/Skyline/Materials/MI_Skyline_Ring.MI_Skyline_Ring"));
	static ConstructorHelpers::FObjectFinder<UMaterialInterface> BeaconFinder(
		TEXT("/Game/CompanyGrowth/Environment/Beacon/MI_AviationBeacon.MI_AviationBeacon"));
	static ConstructorHelpers::FObjectFinder<UMaterialInterface> BurstFinder(
		TEXT("/Game/CompanyGrowth/Skyline/Materials/MI_Skyline_FxAdditive.MI_Skyline_FxAdditive"));
	CubeMesh = CubeFinder.Object;
	SphereMesh = SphereFinder.Object;
	CylinderMesh = CylinderFinder.Object;
	FacadeMaterial = FacadeFinder.Object;
	MullionMaterial = MullionFinder.Object;
	SilverMaterial = SilverFinder.Object;
	BandMaterial = BandFinder.Object;
	RingMaterial = RingFinder.Object;
	BeaconMaterial = BeaconFinder.Object;
	BurstMaterial = BurstFinder.Object;
}

void ASkylineTowerActor::BeginPlay()
{
	Super::BeginPlay();
	BuildRingMesh();
}

FLinearColor ASkylineTowerActor::ResolveBandColor(const FLinearColor& IndustryColor, const FLinearColor& Silver, float SilverLerp)
{
	if (IndustryColor.A <= 0.0f)
	{
		return Silver;
	}
	FLinearColor Result = FMath::Lerp(IndustryColor, Silver, FMath::Clamp(SilverLerp, 0.0f, 1.0f));
	Result.A = 1.0f;
	return Result;
}

void ASkylineTowerActor::ApplyTower(FName TowerKey, int32 InLitFloors)
{
	// 앞 탑의 판 튀기를 옛 치수로 먼저 되돌리고 남은 불꽃·고리를 걷는다
	ClearBurstFx();
	if (!RebuildShape(TowerKey))
	{
		// 앞 탑을 남기면 고른 탑과 다른 빌딩이 보인다 — 빈 자리로 둔다
		ClearShape();
		return;
	}
	LitFloors = FMath::Clamp(InLitFloors, 0, TotalFloors);
	RebuildFloorInstances();
	RingComp->SetVisibility(true);
	// 탑을 바꾼 뒤 첫 틱은 값이 같아도 다시 쓴다
	LastRingIntensity = -1.0f;
	SetRingFloor(LitFloors);
}

void ASkylineTowerActor::ClearShape()
{
	for (UInstancedStaticMeshComponent* ISM : { LitISM.Get(), DarkISM.Get(), MullionISM.Get(), BandISM.Get(), BeaconISM.Get() })
	{
		if (ISM) ISM->ClearInstances();
	}
	for (UPrimitiveComponent* Mesh : { static_cast<UPrimitiveComponent*>(BaseMeshComp.Get()), static_cast<UPrimitiveComponent*>(TopMeshComp.Get()),
		static_cast<UPrimitiveComponent*>(CrownRimComp.Get()), static_cast<UPrimitiveComponent*>(SpireComp.Get()),
		static_cast<UPrimitiveComponent*>(FlashMeshComp.Get()), static_cast<UPrimitiveComponent*>(RingComp.Get()) })
	{
		if (Mesh) Mesh->SetVisibility(false);
	}
	FlashElapsed = -1.0f;
	ClearBurstFx();
	CurrentTowerKey = NAME_None;
	LitFloors = 0;
	bShapeBuilt = false;
}

bool ASkylineTowerActor::RebuildShape(FName TowerKey)
{
	UGameInstance* GI = GetGameInstance();
	UTableManagerSubsystem* TableMgr = GI ? GI->GetSubsystem<UTableManagerSubsystem>() : nullptr;
	const FSkylineTowerRow* Tower = TableMgr ? TableMgr->GetSkylineTower(TowerKey) : nullptr;
	if (!Tower)
	{
		UE_LOG(LogTemp, Warning, TEXT("[SkylineTower] DT_SkylineTower 행 없음: %s"), *TowerKey.ToString());
		return false;
	}

	bool bBuildingFound = false;
	const FBuildingData Building = TableMgr->GetBuildingData(Tower->BuildingRow, bBuildingFound);
	UStaticMesh* BodyMesh = bBuildingFound ? Building.BodyMesh.LoadSynchronous() : nullptr;
	if (!BodyMesh)
	{
		UE_LOG(LogTemp, Warning, TEXT("[SkylineTower] %s: BuildingDataTable 행 %s 의 몸통 메시 없음"),
			*TowerKey.ToString(), *Tower->BuildingRow.ToString());
		return false;
	}

	CurrentTowerKey = TowerKey;
	const int32 MaxFloor = TableMgr->GetSkylineMaxFloor();
	TotalFloors = MaxFloor > 0 ? MaxFloor : 100;

	const FBox BodyBox = BodyMesh->GetBoundingBox();
	BodyCenterLocal = BodyBox.GetCenter();
	BodyHalfExtent = FVector2D(BodyBox.GetExtent().X, BodyBox.GetExtent().Y);
	BodyMinZ = static_cast<float>(BodyBox.Min.Z);
	BodyHeight = FMath::Max(1.0f, static_cast<float>(BodyBox.Max.Z - BodyBox.Min.Z));
	XYScale = TowerWidthCm / FMath::Max(1.0f, 2.0f * static_cast<float>(FMath::Max(BodyHalfExtent.X, BodyHalfExtent.Y)));
	ZScale = FloorHeightCm / BodyHeight;

	LitISM->SetStaticMesh(BodyMesh);
	DarkISM->SetStaticMesh(BodyMesh);
	FlashMeshComp->SetStaticMesh(BodyMesh);

	// 받침: 몸통 중심에 맞춰 균일 스케일
	BodyBaseLocalZ = 0.0f;
	if (UStaticMesh* BaseMesh = Building.BaseMesh.LoadSynchronous())
	{
		const FBox BaseBox = BaseMesh->GetBoundingBox();
		BaseMeshComp->SetStaticMesh(BaseMesh);
		BaseMeshComp->SetRelativeScale3D(FVector(XYScale));
		BaseMeshComp->SetRelativeLocation(FVector(-BodyCenterLocal.X * XYScale, -BodyCenterLocal.Y * XYScale,
			-BaseBox.Min.Z * XYScale));
		BaseMeshComp->SetVisibility(true);
		BodyBaseLocalZ = static_cast<float>(BaseBox.Max.Z - BaseBox.Min.Z) * XYScale;
	}
	else
	{
		BaseMeshComp->SetVisibility(false);
	}

	UMaterialInterface* Facade = FacadeMaterial ? FacadeMaterial.Get() : Building.MainMaterial.LoadSynchronous();
	ApplyFacadeMaterials(Facade);

	BuildMullionsAndBands();
	BuildCrown(Building.TopMesh.LoadSynchronous(), Building.RoofElementsMaterial.LoadSynchronous());

	// 업종 색 = DT_CompanyInfo.ButtonFaceColor, 콜라보 타워 = 탑 DT FaceColor
	FLinearColor IndustryColor = Tower->FaceColor;
	if (!Tower->bAllStar)
	{
		bool bInfoFound = false;
		const FCompanyInfoTable Info = TableMgr->GetCompanyInfo(Tower->Industry, bInfoFound);
		IndustryColor = bInfoFound ? Info.ButtonFaceColor : FLinearColor::Transparent;
	}
	if (IndustryColor.A <= 0.0f)
	{
		UE_LOG(LogTemp, Warning, TEXT("[SkylineTower] %s: 업종 색 미지정 — 띠를 은색으로 둡니다"), *TowerKey.ToString());
	}
	ApplyBandColor(IndustryColor);

	bShapeBuilt = true;
	return true;
}

void ASkylineTowerActor::ConfigureFacadeMID(UMaterialInstanceDynamic* MID, const FLinearColor& Wall, const FLinearColor& Glass,
	const FLinearColor& Glow, float Density, const FLinearColor& WindowEmissive) const
{
	if (!MID)
	{
		return;
	}
	// 모바일은 ApplyToDynamicMaterial 이 팔레트에 거는 것과 같은 배율을 내 색에도 걸어 PC 와 같은 톤 관계를 유지한다
	FLinearColor WallValue = Wall;
	FLinearColor GlassValue = Glass;
	FLinearColor FrameValue = FrameColor;
	if (IsMobileES31())
	{
		const MobileFacadeMaterialTuning::FQuietPlusTuning& Tuning = MobileFacadeMaterialTuning::GetQuietPlusTuning();
		WallValue = MobileFacadeMaterialTuning::ScaleRgbPreserveAlpha(Wall, Tuning.PrimaryWallColorScale);
		GlassValue = MobileFacadeMaterialTuning::DeepenGlassColor(Glass, Tuning.WindowsColorScale, Tuning.WindowsColorSaturation);
		FrameValue = MobileFacadeMaterialTuning::ScaleRgbPreserveAlpha(FrameColor, Tuning.FramesColorScale);
	}
	MID->SetVectorParameterValue(SkylineTowerParams::WallColor, WallValue);
	MID->SetVectorParameterValue(SkylineTowerParams::Wall1Color, WallValue);
	MID->SetVectorParameterValue(SkylineTowerParams::WindowsColor, GlassValue);
	MID->SetVectorParameterValue(SkylineTowerParams::FramesColor, FrameValue);
	MID->SetVectorParameterValue(SkylineTowerParams::WallGlow, Glow);
	MID->SetScalarParameterValue(SkylineTowerParams::WindowDensity, FMath::Clamp(Density, 0.0f, 1.0f));
	MID->SetVectorParameterValue(SkylineTowerParams::WindowEmissive, WindowEmissive);
}

bool ASkylineTowerActor::IsMobileES31() const
{
	const UWorld* World = GetWorld();
	return World && World->GetFeatureLevel() == ERHIFeatureLevel::ES3_1;
}

FLinearColor ASkylineTowerActor::GetLitWindowEmissive() const
{
	return ResolveWindowEmissive(IsMobileES31() ? MobileLitWindowEmissive : LitWindowEmissive);
}

FLinearColor ASkylineTowerActor::ResolveWindowEmissive(const FLinearColor& Source) const
{
	return MobileFacadeMaterialTuning::ResolveWindowEmissiveColor(Source, IsMobileES31());
}

void ASkylineTowerActor::ApplyFacadeMaterials(UMaterialInterface* Facade)
{
	if (!Facade)
	{
		UE_LOG(LogTemp, Warning, TEXT("[SkylineTower] 외벽 머티리얼 없음"));
		return;
	}

	// 탭을 바꿀 때마다 MID 를 새로 만들지 않는다 — 부모가 같으면 파라미터만 다시 쓴다
	for (TObjectPtr<UMaterialInstanceDynamic>* MID : { &LitMID, &DarkMID, &FlashMID })
	{
		if (!*MID || (*MID)->Parent != Facade)
		{
			*MID = UMaterialInstanceDynamic::Create(Facade, this);
		}
	}

	if (IsMobileES31())
	{
		// 메인맵 건물과 같은 모바일 보정(반사 큐브맵·베이크 AO) — 색은 아래에서 다시 덮는다
		const float TowerHeight = BodyBaseLocalZ + FloorHeightCm * TotalFloors;
		const FVector Origin = GetActorLocation();
		const FBox Bounds(Origin - FVector(TowerWidthCm, TowerWidthCm, 0.0f),
			Origin + FVector(TowerWidthCm, TowerWidthCm, TowerHeight));
		for (UMaterialInstanceDynamic* MID : { LitMID.Get(), DarkMID.Get(), FlashMID.Get() })
		{
			MobileFacadeMaterialTuning::ApplyToDynamicMaterial(MID, Facade, &Bounds);
		}
	}

	ConfigureFacadeMID(LitMID, LitWallColor, LitGlassColor, LitWallGlow, LitWindowDensity, GetLitWindowEmissive());
	ConfigureFacadeMID(DarkMID, DarkWallColor, GlassColor, DarkWallGlow, DarkWindowDensity, ResolveWindowEmissive(DarkWindowEmissive));
	ConfigureFacadeMID(FlashMID, LitWallColor, LitGlassColor, LitWallGlow, 1.0f, GetLitWindowEmissive());

	SetAllSlots(LitISM, LitMID, 1);
	SetAllSlots(DarkISM, DarkMID, 1);
	SetAllSlots(FlashMeshComp, FlashMID, 1);
	// 받침은 층이 아니라 진행 표시로 읽히면 안 된다 — 꺼진 톤
	SetAllSlots(BaseMeshComp, DarkMID, 1);
}

void ASkylineTowerActor::ApplyBandColor(const FLinearColor& IndustryColor)
{
	if (!BandMaterial)
	{
		return;
	}
	if (!BandMID)
	{
		BandMID = UMaterialInstanceDynamic::Create(BandMaterial, this);
		BandISM->SetMaterial(0, BandMID);
	}
	BandMID->SetVectorParameterValue(SkylineTowerParams::MetalColor, ResolveBandColor(IndustryColor, BandSilver, BandSilverLerp));
	// 불꽃 조각 세 번째 색 = 띠 발광색(시안 bandMat.emissive), 업종 색이 없으면 은색
	BandFxColor = IndustryColor.A > 0.0f ? FLinearColor(IndustryColor.R, IndustryColor.G, IndustryColor.B, 1.0f) : BandSilver;
	if (SparkMIDs.IsValidIndex(2) && SparkMIDs[2])
	{
		SparkMIDs[2]->SetVectorParameterValue(SkylineTowerParams::MetalColor, BandFxColor);
	}
	const FLinearColor Glow = IndustryColor.A > 0.0f ? FLinearColor(IndustryColor.R, IndustryColor.G, IndustryColor.B, 1.0f) : FLinearColor::Black;
	BandMID->SetVectorParameterValue(SkylineTowerParams::MetalEmissiveColor, Glow);
	BandMID->SetScalarParameterValue(SkylineTowerParams::MetalEmissiveStrength, IndustryColor.A > 0.0f ? BandEmissiveStrength : 0.0f);
}

FVector2D ASkylineTowerActor::GetSectionHalfExtent(int32 Floor) const
{
	const float Scale = XYScale * FSkylineTowerLayout::SectionScale(Floor, SetbackPerSection);
	return BodyHalfExtent * Scale;
}

FTransform ASkylineTowerActor::MakeFloorTransform(int32 Floor) const
{
	const float Scale = XYScale * FSkylineTowerLayout::SectionScale(Floor, SetbackPerSection);
	const FVector Location(-BodyCenterLocal.X * Scale, -BodyCenterLocal.Y * Scale,
		BodyBaseLocalZ + FSkylineTowerLayout::FloorBaseZ(Floor, FloorHeightCm) - BodyMinZ * ZScale);
	return FTransform(FQuat::Identity, Location, FVector(Scale, Scale, ZScale));
}

void ASkylineTowerActor::RebuildFloorInstances()
{
	TArray<int32> LitIndices;
	TArray<int32> DarkIndices;
	FSkylineTowerLayout::SplitLit(LitFloors, TotalFloors, LitIndices, DarkIndices);

	LitISM->ClearInstances();
	DarkISM->ClearInstances();
	for (const int32 Index : LitIndices)
	{
		LitISM->AddInstance(MakeFloorTransform(Index + 1));
	}
	for (const int32 Index : DarkIndices)
	{
		DarkISM->AddInstance(MakeFloorTransform(Index + 1));
	}
}

void ASkylineTowerActor::BuildMullionsAndBands()
{
	MullionISM->ClearInstances();
	BandISM->ClearInstances();
	if (!CubeMesh)
	{
		return;
	}
	MullionISM->SetStaticMesh(CubeMesh);
	BandISM->SetStaticMesh(CubeMesh);
	if (MullionMaterial)
	{
		MullionISM->SetMaterial(0, MullionMaterial);
	}
	if (BandMID)
	{
		BandISM->SetMaterial(0, BandMID);
	}

	const float MullionCm = FMath::Max(4.0f, MullionWidthRatio * TowerWidthCm);
	const int32 SectionCount = FMath::DivideAndRoundUp(TotalFloors, FSkylineTowerLayout::FloorsPerSection);
	for (int32 Section = 0; Section < SectionCount; ++Section)
	{
		const int32 FirstFloor = Section * FSkylineTowerLayout::FloorsPerSection + 1;
		const int32 LastFloor = FMath::Min(TotalFloors, FirstFloor + FSkylineTowerLayout::FloorsPerSection - 1);
		const float SectionHeight = static_cast<float>(LastFloor - FirstFloor + 1) * FloorHeightCm;
		const float CenterZ = BodyBaseLocalZ + FSkylineTowerLayout::FloorBaseZ(FirstFloor, FloorHeightCm) + SectionHeight * 0.5f;
		const FVector2D Half = GetSectionHalfExtent(FirstFloor);
		for (const float SignX : { -1.0f, 1.0f })
		{
			for (const float SignY : { -1.0f, 1.0f })
			{
				const FVector Location(SignX * (Half.X + MullionOutsetCm), SignY * (Half.Y + MullionOutsetCm), CenterZ);
				MullionISM->AddInstance(FTransform(FQuat::Identity, Location,
					FVector(MullionCm / 100.0f, MullionCm / 100.0f, SectionHeight / 100.0f)));
			}
		}
	}

	const float BandCm = FMath::Max(2.0f, BandThicknessRatio * FloorHeightCm);
	for (int32 Floor = FSkylineTowerLayout::FloorsPerSection; Floor <= TotalFloors; Floor += FSkylineTowerLayout::FloorsPerSection)
	{
		const FVector2D Half = GetSectionHalfExtent(Floor);
		const float TopZ = BodyBaseLocalZ + FSkylineTowerLayout::FloorBaseZ(Floor + 1, FloorHeightCm);
		BandISM->AddInstance(FTransform(FQuat::Identity, FVector(0.0f, 0.0f, TopZ),
			FVector((Half.X + BandOverhangCm) * 2.0f / 100.0f, (Half.Y + BandOverhangCm) * 2.0f / 100.0f, BandCm / 100.0f)));
	}
}

void ASkylineTowerActor::BuildCrown(UStaticMesh* TopMesh, UMaterialInterface* RoofMaterial)
{
	const float RoofZ = BodyBaseLocalZ + FSkylineTowerLayout::FloorBaseZ(TotalFloors + 1, FloorHeightCm);
	const float TopScaleXY = XYScale * FSkylineTowerLayout::SectionScale(TotalFloors, SetbackPerSection);
	const FVector2D TopHalf = GetSectionHalfExtent(TotalFloors);
	TopLocalZ = RoofZ;

	if (TopMesh)
	{
		const FBox TopBox = TopMesh->GetBoundingBox();
		const float TopHeight = FMath::Max(1.0f, static_cast<float>(TopBox.Max.Z - TopBox.Min.Z));
		// 첨탑형은 높이를 눌러 상한에, 납작한 지붕은 늘려 하한에 — 시안의 사각 왕관 비율
		const float TopScaleZ = FMath::Clamp(TopScaleXY, MinCrownHeightCm / TopHeight, SkylineTowerParams::MaxCrownHeightCm / TopHeight);
		TopMeshComp->SetStaticMesh(TopMesh);
		TopMeshComp->SetRelativeScale3D(FVector(TopScaleXY, TopScaleXY, TopScaleZ));
		TopMeshComp->SetRelativeLocation(FVector(-BodyCenterLocal.X * TopScaleXY, -BodyCenterLocal.Y * TopScaleXY,
			RoofZ - TopBox.Min.Z * TopScaleZ));
		TopMeshComp->SetVisibility(true);
		// 왕관 = 무채색: 외벽 슬롯은 꺼진 톤, 지붕 장비 슬롯은 DT 지붕 머티리얼
		if (DarkMID)
		{
			TopMeshComp->SetMaterial(0, DarkMID);
		}
		for (int32 SlotIndex = 1; SlotIndex < TopMeshComp->GetNumMaterials(); ++SlotIndex)
		{
			if (RoofMaterial)
			{
				TopMeshComp->SetMaterial(SlotIndex, RoofMaterial);
			}
		}
		TopLocalZ = RoofZ + TopHeight * TopScaleZ;
	}
	else
	{
		TopMeshComp->SetVisibility(false);
	}

	const float BandCm = FMath::Max(2.0f, BandThicknessRatio * FloorHeightCm);
	const float RimCm = FMath::Max(2.0f, SkylineTowerParams::CrownRimThicknessRatio * FloorHeightCm);
	if (CubeMesh)
	{
		CrownRimComp->SetStaticMesh(CubeMesh);
		CrownRimComp->SetVisibility(true);
		if (SilverMaterial)
		{
			CrownRimComp->SetMaterial(0, SilverMaterial);
		}
		const float RimOverhang = BandOverhangCm * 2.5f;
		CrownRimComp->SetRelativeScale3D(FVector((TopHalf.X + RimOverhang) * 2.0f / 100.0f,
			(TopHalf.Y + RimOverhang) * 2.0f / 100.0f, RimCm / 100.0f));
		// 맨 위 띠(100층) 바로 위에 얹어 같은 높이에서 겹쳐 깜빡이지 않게 한다
		CrownRimComp->SetRelativeLocation(FVector(0.0f, 0.0f, RoofZ + BandCm * 0.5f + RimCm * 0.5f));
	}

	// 은색 첨탑 + 끝의 항공 장애등(깜빡임 문법은 M_AviationBeacon 그대로)
	float BeaconBaseZ = TopLocalZ;
	if (CylinderMesh && SpireHeightCm > 0.0f)
	{
		SpireComp->SetStaticMesh(CylinderMesh);
		if (SilverMaterial)
		{
			SpireComp->SetMaterial(0, SilverMaterial);
		}
		SpireComp->SetRelativeScale3D(FVector(SpireWidthCm / 100.0f, SpireWidthCm / 100.0f, SpireHeightCm / 100.0f));
		SpireComp->SetRelativeLocation(FVector(0.0f, 0.0f, TopLocalZ + SpireHeightCm * 0.5f));
		SpireComp->SetVisibility(true);
		BeaconBaseZ = TopLocalZ + SpireHeightCm;
	}
	else
	{
		SpireComp->SetVisibility(false);
	}

	BeaconISM->ClearInstances();
	if (SphereMesh)
	{
		BeaconISM->SetStaticMesh(SphereMesh);
		if (BeaconMaterial)
		{
			BeaconISM->SetMaterial(0, BeaconMaterial);
		}
		const float Radius = BeaconScale * 50.0f;
		const int32 InstanceIndex = BeaconISM->AddInstance(
			FTransform(FQuat::Identity, FVector(0.0f, 0.0f, BeaconBaseZ + Radius), FVector(BeaconScale)));
		BeaconISM->SetCustomDataValue(InstanceIndex, 0, 1.0f, true);
	}
	TopLocalZ = BeaconBaseZ;
}

void ASkylineTowerActor::BuildRingMesh()
{
	if (!RingComp)
	{
		return;
	}
	// 층마다 SetRingFloor 가 부른다 — 메시 섹션과 MID 는 처음 한 번만 만들고 이후엔 트랜스폼만 바뀐다
	if (RingComp->GetNumSections() == 0)
	{
		BuildRingSection();
	}
	if (!RingMID && RingMaterial)
	{
		RingMID = UMaterialInstanceDynamic::Create(RingMaterial, this);
		RingMID->SetVectorParameterValue(SkylineTowerParams::MetalColor, RingColor);
		RingMID->SetScalarParameterValue(SkylineTowerParams::UnlitIntensity, RingIntensity);
		LastRingIntensity = RingIntensity;
		RingComp->SetMaterial(0, RingMID);
	}
}

void ASkylineTowerActor::BuildRingSection()
{
	// 반지름 1·높이 1 의 열린 원통 띠 — 크기는 컴포넌트 스케일로 섹션마다 맞춘다(머티리얼 양면)
	constexpr int32 Segments = 64;
	TArray<FVector> Vertices;
	TArray<int32> Triangles;
	TArray<FVector> Normals;
	TArray<FVector2D> UV0;
	Vertices.Reserve((Segments + 1) * 2);
	for (int32 Index = 0; Index <= Segments; ++Index)
	{
		const float Angle = 2.0f * PI * static_cast<float>(Index) / static_cast<float>(Segments);
		const FVector Radial(FMath::Cos(Angle), FMath::Sin(Angle), 0.0f);
		Vertices.Add(Radial + FVector(0.0f, 0.0f, -0.5f));
		Vertices.Add(Radial + FVector(0.0f, 0.0f, 0.5f));
		Normals.Add(Radial);
		Normals.Add(Radial);
		const float U = static_cast<float>(Index) / static_cast<float>(Segments);
		UV0.Add(FVector2D(U, 1.0f));
		UV0.Add(FVector2D(U, 0.0f));
	}
	for (int32 Index = 0; Index < Segments; ++Index)
	{
		const int32 B0 = Index * 2;
		const int32 T0 = B0 + 1;
		const int32 B1 = B0 + 2;
		const int32 T1 = B0 + 3;
		Triangles.Append({ B0, T0, B1, B1, T0, T1 });
	}
	RingComp->CreateMeshSection_LinearColor(0, Vertices, Triangles, Normals, UV0, TArray<FLinearColor>(),
		TArray<FProcMeshTangent>(), false);
}

void ASkylineTowerActor::SetRingFloor(int32 Floor)
{
	RingFloor = FMath::Clamp(Floor, 0, TotalFloors);
	BuildRingMesh();
	UpdateRingTransform();
}

void ASkylineTowerActor::UpdateRingTransform()
{
	if (!RingComp)
	{
		return;
	}
	// 링은 방금 켜진 층과 다음 층의 경계에 두르고, 그 위 섹션 폭을 따라간다
	const int32 SectionFloor = FMath::Clamp(RingFloor + 1, 1, TotalFloors);
	const FVector2D Half = GetSectionHalfExtent(SectionFloor);
	const float Radius = FMath::Sqrt(Half.X * Half.X + Half.Y * Half.Y) * RingRadiusRatio;
	const float Height = FMath::Max(4.0f, RingHeightRatio * FloorHeightCm);
	const float Z = BodyBaseLocalZ + FSkylineTowerLayout::FloorBaseZ(RingFloor + 1, FloorHeightCm);
	RingComp->SetRelativeLocation(FVector(0.0f, 0.0f, Z));
	RingComp->SetRelativeScale3D(FVector(Radius, Radius, Height));
	// 링 = 다음에 오를 층의 경계 — 최고 층이면 오를 층이 없어 지붕 띠·왕관 테와 겹치지 않게 숨긴다
	RingComp->SetVisibility(bShapeBuilt && RingFloor < TotalFloors);
}

void ASkylineTowerActor::LightFloor(int32 Floor, bool bFlash)
{
	if (!bShapeBuilt)
	{
		return;
	}
	const int32 Target = FMath::Clamp(Floor, 0, TotalFloors);
	if (Target != LitFloors)
	{
		LitFloors = Target;
		// 한 칸씩 옮기면 GPUScene 을 끈 모바일에서 렌더 쪽 인스턴스 대응이 틀어져 몸통 층이 사라진다 — 통째로 다시 깐다
		RebuildFloorInstances();
	}
	if (bFlash && Target >= 1)
	{
		StartFlash(Target);
	}
}

void ASkylineTowerActor::LightUpTo(int32 Floor)
{
	if (!bShapeBuilt)
	{
		return;
	}
	LitFloors = FMath::Clamp(Floor, 0, TotalFloors);
	RebuildFloorInstances();
}

void ASkylineTowerActor::StartFlash(int32 Floor)
{
	if (!FlashMeshComp || !FlashMID)
	{
		return;
	}
	FTransform FlashTransform = MakeFloorTransform(Floor);
	const FVector Scale = FlashTransform.GetScale3D();
	FlashTransform.SetScale3D(FVector(Scale.X * SkylineTowerParams::FlashScaleXY, Scale.Y * SkylineTowerParams::FlashScaleXY, Scale.Z));
	// 살짝 키운 만큼 중심이 밀리지 않게 위치도 같은 배율로
	FVector Location = FlashTransform.GetLocation();
	Location.X *= SkylineTowerParams::FlashScaleXY;
	Location.Y *= SkylineTowerParams::FlashScaleXY;
	FlashTransform.SetLocation(Location);
	FlashMeshComp->SetRelativeTransform(FlashTransform);
	FlashMeshComp->SetVisibility(true);
	FlashElapsed = 0.0f;
	FlashFloor = Floor;
	SetFlashBrightness(0.0f);
}

void ASkylineTowerActor::SetFlashBrightness(float Alpha) const
{
	if (!FlashMID)
	{
		return;
	}
	// 모바일 창 밝기 상한(ResolveWindowEmissiveColor)을 지난 값에 곱한다 — 상한을 다시 거치면 정점이 평소 층과 같아진다
	const FLinearColor Base = GetLitWindowEmissive();
	const float Boost = 1.0f + (FlashPeakBoost - 1.0f) * Alpha;
	FlashMID->SetVectorParameterValue(SkylineTowerParams::WindowEmissive,
		FLinearColor(Base.R * Boost, Base.G * Boost, Base.B * Boost, Base.A));
	FlashMID->SetVectorParameterValue(SkylineTowerParams::WallGlow, LitWallGlow * (1.0f + FlashWallGlowBoost * Alpha));
}

void ASkylineTowerActor::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);

	if (FlashElapsed >= 0.0f)
	{
		FlashElapsed += DeltaSeconds;
		if (FlashElapsed >= FlashDurationSec)
		{
			FlashElapsed = -1.0f;
			FlashMeshComp->SetVisibility(false);
		}
		else
		{
			// 밝기가 올라갔다 내려오는 것만 — 회전·스파크 없음
			SetFlashBrightness(FMath::Sin(PI * FlashElapsed / FlashDurationSec));
		}
	}

	TickBurst(DeltaSeconds);

	if (RingMID)
	{
		float Pulse = 1.0f;
		if (!USettingsManagerSubsystem::IsReduceMotion(this))
		{
			RingClock += DeltaSeconds;
			const float Wave = 0.5f + 0.5f * FMath::Sin(2.0f * PI * RingClock / RingPulsePeriodSec);
			Pulse = 1.0f - RingPulseAmount + RingPulseAmount * Wave;
		}
		const float Intensity = RingIntensity * Pulse;
		// 모션 줄이기면 값이 안 변한다 — 같은 값을 매 틱 렌더 스레드로 보내지 않는다
		if (!FMath::IsNearlyEqual(Intensity, LastRingIntensity, 1.0e-3f))
		{
			RingMID->SetScalarParameterValue(SkylineTowerParams::UnlitIntensity, Intensity);
			LastRingIntensity = Intensity;
		}
	}
}

// ─────────────────────────────── 층 돌파 연출 ───────────────────────────────

void ASkylineTowerActor::EnsureSparkPool()
{
	if (bSparkPoolReady || !CubeMesh)
	{
		return;
	}
	using namespace SkylineTowerParams;
	const FLinearColor Colors[SparkColorCount] = { SparkWarmWhite, FLinearColor::White, BandFxColor, SparkGoldA, SparkGoldB };
	const FTransform Hidden(FQuat::Identity, FVector::ZeroVector, FVector::ZeroVector);
	FreeSparkSlots.SetNum(SparkColorCount);
	SparkSlotTransforms.SetNum(SparkColorCount);
	SparkISMDirty.Init(false, SparkColorCount);
	SparkDirtyHigh.Init(-1, SparkColorCount);
	SparkMIDs.SetNum(SparkColorCount);
	for (int32 ColorIndex = 0; ColorIndex < SparkColorCount && SparkISMs.IsValidIndex(ColorIndex); ++ColorIndex)
	{
		UInstancedStaticMeshComponent* SparkISM = SparkISMs[ColorIndex];
		SparkISM->SetStaticMesh(CubeMesh);
		if (BurstMaterial)
		{
			UMaterialInstanceDynamic* MID = UMaterialInstanceDynamic::Create(BurstMaterial, this);
			MID->SetVectorParameterValue(MetalColor, Colors[ColorIndex]);
			MID->SetScalarParameterValue(UnlitIntensity, SparkIntensity);
			SparkISM->SetMaterial(0, MID);
			SparkMIDs[ColorIndex] = MID;
		}
		SparkSlotTransforms[ColorIndex].Init(Hidden, SparkSlotsPerColor);
		SparkISM->AddInstances(SparkSlotTransforms[ColorIndex], false);
		FreeSparkSlots[ColorIndex].Reset(SparkSlotsPerColor);
		for (int32 SlotIndex = SparkSlotsPerColor - 1; SlotIndex >= 0; --SlotIndex)
		{
			FreeSparkSlots[ColorIndex].Add(SlotIndex);
		}
	}
	Sparks.Reserve(SparkColorCount * SparkSlotsPerColor);
	bSparkPoolReady = true;
}

void ASkylineTowerActor::EnsureBurstRings()
{
	if (bBurstRingsReady)
	{
		return;
	}
	using namespace SkylineTowerParams;
	// 반지름 1 → 1 + 두께 의 평평한 도넛(양면 머티리얼) — 크기는 컴포넌트 스케일로
	TArray<FVector> Vertices;
	TArray<int32> Triangles;
	TArray<FVector> Normals;
	TArray<FVector2D> UV0;
	for (int32 Index = 0; Index <= BurstRingSegments; ++Index)
	{
		const float Angle = 2.0f * PI * static_cast<float>(Index) / static_cast<float>(BurstRingSegments);
		const FVector Radial(FMath::Cos(Angle), FMath::Sin(Angle), 0.0f);
		Vertices.Add(Radial);
		Vertices.Add(Radial * (1.0f + BurstRingThickness));
		Normals.Add(FVector::UpVector);
		Normals.Add(FVector::UpVector);
		const float U = static_cast<float>(Index) / static_cast<float>(BurstRingSegments);
		UV0.Add(FVector2D(U, 0.0f));
		UV0.Add(FVector2D(U, 1.0f));
	}
	for (int32 Index = 0; Index < BurstRingSegments; ++Index)
	{
		const int32 I0 = Index * 2;
		Triangles.Append({ I0, I0 + 2, I0 + 1, I0 + 1, I0 + 2, I0 + 3 });
	}
	BurstRings.SetNum(BurstRingComps.Num());
	BurstRingMIDs.SetNum(BurstRingComps.Num());
	for (int32 RingIndex = 0; RingIndex < BurstRingComps.Num(); ++RingIndex)
	{
		UProceduralMeshComponent* BurstRing = BurstRingComps[RingIndex];
		BurstRing->CreateMeshSection_LinearColor(0, Vertices, Triangles, Normals, UV0, TArray<FLinearColor>(),
			TArray<FProcMeshTangent>(), false);
		if (BurstMaterial)
		{
			BurstRingMIDs[RingIndex] = UMaterialInstanceDynamic::Create(BurstMaterial, this);
			BurstRing->SetMaterial(0, BurstRingMIDs[RingIndex]);
		}
	}
	bBurstRingsReady = true;
}

void ASkylineTowerActor::PlayClearBurst(int32 Floor, bool bLandmark)
{
	if (!bShapeBuilt || Floor < 1 || Floor > TotalFloors || USettingsManagerSubsystem::IsReduceMotion(this))
	{
		return;
	}
	if (!BurstMaterial)
	{
		// 기본 머티리얼 상자·고리가 그려지느니 연출을 건너뛴다
		static bool bWarned = false;
		if (!bWarned)
		{
			bWarned = true;
			UE_LOG(LogTemp, Warning, TEXT("[SkylineTower] MI_Skyline_FxAdditive 없음 — 층 돌파 불꽃·고리를 건너뜁니다"));
		}
		return;
	}
	if (PopFloor > 0 && PopFloor != Floor)
	{
		ApplyFloorPop(PopFloor, 1.0f);
	}
	PopFloor = Floor;
	PopElapsed = 0.0f;
	// 번쩍임 판(1.012 덧판, 0.4초)이 판 튀기(0.238초)보다 오래 덮으므로 그것만 튀기면 몸통 ISM 전체를 매 틱 다시 올리지 않아도 된다
	bPopOnFlash = FlashElapsed >= 0.0f && FlashFloor == Floor && (FlashDurationSec - FlashElapsed) >= PopSeconds;

	EnsureSparkPool();
	EnsureBurstRings();
	SpawnSparks(Floor, bLandmark);
	const float CenterZ = BodyBaseLocalZ + FSkylineTowerLayout::FloorZ(Floor, FloorHeightCm);
	const FVector2D Half = GetSectionHalfExtent(Floor);
	const float HalfWidth = static_cast<float>(FMath::Max(Half.X, Half.Y));
	const float RingRatio = bLandmark ? LandmarkBurstRingRadiusRatio : BurstRingRadiusRatio;
	SpawnBurstRing(CenterZ, HalfWidth * RingRatio, bLandmark);
	if (bLandmark)
	{
		SpawnBurstRing(CenterZ + FloorHeightCm * 0.5f, HalfWidth * RingRatio, true);
	}
	++FxStats.Bursts;
}

void ASkylineTowerActor::SpawnSparks(int32 Floor, bool bLandmark)
{
	if (!bSparkPoolReady)
	{
		return;
	}
	// 시안 burst(): 네 면 가장자리에서 반지름 방향으로, 색은 k 순환
	static const int32 NormalColors[] = { 0, 1, 2 };
	static const int32 LandmarkColors[] = { 3, 4, 1, 2 };
	const int32* Palette = bLandmark ? LandmarkColors : NormalColors;
	const int32 PaletteNum = static_cast<int32>(bLandmark ? UE_ARRAY_COUNT(LandmarkColors) : UE_ARRAY_COUNT(NormalColors));
	const int32 Count = bLandmark ? LandmarkSparkCount : SparkCount;
	const FVector2D Half = GetSectionHalfExtent(Floor);
	const float Z = BodyBaseLocalZ + FSkylineTowerLayout::FloorZ(Floor, FloorHeightCm);
	const float OutSpeed = bLandmark ? LandmarkSparkOutSpeedCm : SparkOutSpeedCm;
	const float UpSpeed = bLandmark ? LandmarkSparkUpSpeedCm : SparkUpSpeedCm;
	for (int32 K = 0; K < Count; ++K)
	{
		const int32 ColorIndex = Palette[K % PaletteNum];
		TArray<int32>& Free = FreeSparkSlots[ColorIndex];
		if (Free.Num() == 0)
		{
			++FxStats.SparksDropped;
			continue;
		}
		const int32 Face = K % 4;
		const float U = BurstRng.FRandRange(-1.0f, 1.0f);
		const float PX = Face < 2 ? (Face == 1 ? Half.X : -Half.X) : U * Half.X;
		const float PY = Face < 2 ? U * Half.Y : (Face == 2 ? Half.Y : -Half.Y);
		const FVector2D Out = FVector2D(PX, PY).GetSafeNormal() * (OutSpeed * BurstRng.FRandRange(0.6f, 1.6f));
		FSpark& Spark = Sparks.AddDefaulted_GetRef();
		Spark.Pos = FVector(PX, PY, Z);
		Spark.Vel = FVector(Out.X, Out.Y, UpSpeed * BurstRng.FRandRange(0.4f, 1.4f));
		Spark.Life = BurstRng.FRandRange(SparkLifeMin, SparkLifeMax);
		Spark.ColorIndex = ColorIndex;
		Spark.SlotIndex = Free.Pop(EAllowShrinking::No);
		++FxStats.SparksSpawned;
	}
	FxStats.AliveSparks = Sparks.Num();
	FxStats.PeakSparks = FMath::Max(FxStats.PeakSparks, Sparks.Num());
}

void ASkylineTowerActor::SpawnBurstRing(float LocalZ, float BaseScale, bool bLandmark)
{
	// 빈 칸이 먼저, 없으면 가장 오래 돈 고리를 다시 쓴다
	int32 Pick = INDEX_NONE;
	float Oldest = -1.0f;
	for (int32 RingIndex = 0; RingIndex < BurstRings.Num(); ++RingIndex)
	{
		if (BurstRings[RingIndex].Elapsed < 0.0f)
		{
			Pick = RingIndex;
			break;
		}
		if (BurstRings[RingIndex].Elapsed > Oldest)
		{
			Oldest = BurstRings[RingIndex].Elapsed;
			Pick = RingIndex;
		}
	}
	if (Pick == INDEX_NONE || !BurstRingComps.IsValidIndex(Pick))
	{
		return;
	}
	FBurstRing& Ring = BurstRings[Pick];
	Ring.Elapsed = 0.0f;
	Ring.Life = bLandmark ? LandmarkBurstRingSeconds : BurstRingSeconds;
	Ring.BaseScale = BaseScale;
	Ring.Grow = bLandmark ? LandmarkBurstRingGrow : BurstRingGrow;
	if (UMaterialInstanceDynamic* MID = BurstRingMIDs.IsValidIndex(Pick) ? BurstRingMIDs[Pick].Get() : nullptr)
	{
		MID->SetVectorParameterValue(SkylineTowerParams::MetalColor, bLandmark ? SparkGoldB : SparkWarmWhite);
		MID->SetScalarParameterValue(SkylineTowerParams::UnlitIntensity, BurstRingIntensity * SkylineTowerParams::BurstRingOpacity);
	}
	UProceduralMeshComponent* BurstRing = BurstRingComps[Pick];
	BurstRing->SetRelativeLocation(FVector(0.0f, 0.0f, LocalZ));
	BurstRing->SetRelativeScale3D(FVector(BaseScale, BaseScale, 1.0f));
	BurstRing->SetVisibility(true);
	++FxStats.RingsSpawned;
}

void ASkylineTowerActor::ReleaseSpark(int32 SparkIndex)
{
	const FSpark& Spark = Sparks[SparkIndex];
	SparkSlotTransforms[Spark.ColorIndex][Spark.SlotIndex] = FTransform(FQuat::Identity, FVector::ZeroVector, FVector::ZeroVector);
	SparkISMDirty[Spark.ColorIndex] = true;
	SparkDirtyHigh[Spark.ColorIndex] = FMath::Max(SparkDirtyHigh[Spark.ColorIndex], Spark.SlotIndex);
	FreeSparkSlots[Spark.ColorIndex].Add(Spark.SlotIndex);
	Sparks.RemoveAtSwap(SparkIndex, 1, EAllowShrinking::No);
}

void ASkylineTowerActor::TickBurst(float DeltaSeconds)
{
	using namespace SkylineTowerParams;
	const float Dt = FMath::Min(DeltaSeconds, 0.05f);

	if (PopElapsed >= 0.0f)
	{
		PopElapsed += Dt;
		const float T = PopElapsed / FMath::Max(PopSeconds, KINDA_SMALL_NUMBER);
		if (T >= 1.0f || PopFloor > LitFloors)
		{
			ApplyFloorPop(PopFloor, 1.0f);
			PopElapsed = -1.0f;
			PopFloor = 0;
		}
		else
		{
			ApplyFloorPop(PopFloor, 1.0f + FMath::Sin(PI * T) * PopScaleAmount);
		}
	}

	if (!bSparkPoolReady && !bBurstRingsReady)
	{
		return;
	}

	if (bSparkPoolReady)
	{
		for (int32 SparkIndex = Sparks.Num() - 1; SparkIndex >= 0; --SparkIndex)
		{
			FSpark& Spark = Sparks[SparkIndex];
			Spark.Life -= Dt;
			if (Spark.Life <= 0.0f)
			{
				ReleaseSpark(SparkIndex);
				continue;
			}
			Spark.Vel.Z -= SparkGravityCm * Dt;
			Spark.Pos += Spark.Vel * Dt;
			// 시안: 크기 0.6 + 남은 수명 × 1.4
			const float Size = SparkSizeCm / 100.0f * (0.6f + Spark.Life * 1.4f) * FMath::Min(1.0f, Spark.Life / SparkFadeSeconds);
			SparkSlotTransforms[Spark.ColorIndex][Spark.SlotIndex] = FTransform(FQuat::Identity, Spark.Pos, FVector(Size));
			SparkISMDirty[Spark.ColorIndex] = true;
			SparkDirtyHigh[Spark.ColorIndex] = FMath::Max(SparkDirtyHigh[Spark.ColorIndex], Spark.SlotIndex);
		}
		FxStats.AliveSparks = Sparks.Num();
		for (int32 ColorIndex = 0; ColorIndex < SparkColorCount; ++ColorIndex)
		{
			if (!SparkISMDirty[ColorIndex])
			{
				continue;
			}
			// 다 사라진 색은 마지막으로 한 번 0 크기를 올리고 숨긴다 — 이후 틱에는 손대지 않는다
			SparkISMDirty[ColorIndex] = false;
			UInstancedStaticMeshComponent* SparkISM = SparkISMs[ColorIndex];
			// 칸은 낮은 번호부터 쓰므로 이번 틱에 바뀐 가장 높은 칸까지만 올린다
			const int32 Count = FMath::Clamp(SparkDirtyHigh[ColorIndex] + 1, 1, SparkSlotsPerColor);
			SparkDirtyHigh[ColorIndex] = -1;
			SparkISM->BatchUpdateInstancesTransforms(0, TArrayView<const FTransform>(SparkSlotTransforms[ColorIndex].GetData(), Count), false, true, true);
			SparkISM->SetVisibility(FreeSparkSlots[ColorIndex].Num() < SparkSlotsPerColor);
		}
	}

	int32 AliveRings = 0;
	for (int32 RingIndex = 0; RingIndex < BurstRings.Num(); ++RingIndex)
	{
		FBurstRing& Ring = BurstRings[RingIndex];
		if (Ring.Elapsed < 0.0f)
		{
			continue;
		}
		Ring.Elapsed += Dt;
		const float Q = Ring.Elapsed / FMath::Max(Ring.Life, KINDA_SMALL_NUMBER);
		UProceduralMeshComponent* BurstRing = BurstRingComps[RingIndex];
		if (Q >= 1.0f)
		{
			Ring.Elapsed = -1.0f;
			BurstRing->SetVisibility(false);
			continue;
		}
		++AliveRings;
		const float Scale = Ring.BaseScale * (1.0f + Q * Ring.Grow);
		BurstRing->SetRelativeScale3D(FVector(Scale, Scale, 1.0f));
		if (UMaterialInstanceDynamic* MID = BurstRingMIDs.IsValidIndex(RingIndex) ? BurstRingMIDs[RingIndex].Get() : nullptr)
		{
			// 더하기 블렌드 — 세기를 0 으로 줄이면 그대로 사라진다
			MID->SetScalarParameterValue(UnlitIntensity, BurstRingIntensity * BurstRingOpacity * (1.0f - Q));
		}
	}
	FxStats.AliveRings = AliveRings;
	FxStats.PeakRings = FMath::Max(FxStats.PeakRings, AliveRings);
}

void ASkylineTowerActor::ApplyFloorPop(int32 Floor, float Scale)
{
	if (Floor < 1 || Floor > LitFloors || !LitISM || Floor - 1 >= LitISM->GetInstanceCount())
	{
		return;
	}
	// 몸통은 메시 중심을 원점에 맞춘 위치라, XY 를 키우면 위치도 같은 배율로 밀어야 제자리에서 커진다
	const FTransform Base = MakeFloorTransform(Floor);
	const FVector BaseScale = Base.GetScale3D();
	const FVector Location = Base.GetLocation();
	// 번쩍임은 원시 dt, 튀기는 상한 dt 로 흐른다 — 덧판이 먼저 꺼지면 남은 튀기는 몸통에서 이어 간다
	if (bPopOnFlash && !(FlashElapsed >= 0.0f && FlashFloor == Floor))
	{
		bPopOnFlash = false;
	}
	if (!bPopOnFlash)
	{
		const FTransform Popped(FQuat::Identity, FVector(Location.X * Scale, Location.Y * Scale, Location.Z),
			FVector(BaseScale.X * Scale, BaseScale.Y * Scale, BaseScale.Z));
		LitISM->UpdateInstanceTransform(Floor - 1, Popped, false, true, true);
		CGInstancedMesh::RewriteAllInstances(LitISM);
	}

	if (FlashElapsed >= 0.0f && FlashFloor == Floor && FlashMeshComp)
	{
		const float FlashScale = Scale * SkylineTowerParams::FlashScaleXY;
		FlashMeshComp->SetRelativeTransform(FTransform(FQuat::Identity, FVector(Location.X * FlashScale, Location.Y * FlashScale, Location.Z),
			FVector(BaseScale.X * FlashScale, BaseScale.Y * FlashScale, BaseScale.Z)));
	}
}

void ASkylineTowerActor::ClearBurstFx()
{
	if (PopFloor > 0)
	{
		ApplyFloorPop(PopFloor, 1.0f);
	}
	PopFloor = 0;
	PopElapsed = -1.0f;
	if (bSparkPoolReady)
	{
		for (int32 SparkIndex = Sparks.Num() - 1; SparkIndex >= 0; --SparkIndex)
		{
			ReleaseSpark(SparkIndex);
		}
		for (int32 ColorIndex = 0; ColorIndex < SkylineTowerParams::SparkColorCount; ++ColorIndex)
		{
			SparkISMDirty[ColorIndex] = false;
			SparkDirtyHigh[ColorIndex] = -1;
			SparkISMs[ColorIndex]->BatchUpdateInstancesTransforms(0, SparkSlotTransforms[ColorIndex], false, true, true);
			SparkISMs[ColorIndex]->SetVisibility(false);
		}
	}
	for (int32 RingIndex = 0; RingIndex < BurstRings.Num(); ++RingIndex)
	{
		BurstRings[RingIndex].Elapsed = -1.0f;
		if (BurstRingComps.IsValidIndex(RingIndex))
		{
			BurstRingComps[RingIndex]->SetVisibility(false);
		}
	}
	FxStats.AliveSparks = 0;
	FxStats.AliveRings = 0;
}

void ASkylineTowerActor::ResetFxStats()
{
	FxStats = FSkylineTowerFxStats();
	FxStats.AliveSparks = Sparks.Num();
}

float ASkylineTowerActor::GetBodyBaseWorldZ() const
{
	return static_cast<float>(GetActorLocation().Z) + BodyBaseLocalZ;
}

float ASkylineTowerActor::GetTopWorldZ() const
{
	return static_cast<float>(GetActorLocation().Z) + TopLocalZ;
}

float ASkylineTowerActor::GetFloorWorldZ(int32 Floor) const
{
	return GetBodyBaseWorldZ() + FSkylineTowerLayout::FloorZ(FMath::Clamp(Floor, 1, FMath::Max(1, TotalFloors)), FloorHeightCm);
}
