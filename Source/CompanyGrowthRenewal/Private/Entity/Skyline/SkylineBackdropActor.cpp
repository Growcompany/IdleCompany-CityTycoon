#include "Entity/Skyline/SkylineBackdropActor.h"

#include "Components/InstancedStaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "Engine/GameInstance.h"
#include "Engine/World.h"
#include "Manager/TableManagerSubsystem.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Materials/MaterialInterface.h"
#include "Table/BuildingData.h"
#include "Table/SkylineTowerTable.h"
#include "UObject/ConstructorHelpers.h"
#include "Utils/MobileFacadeMaterialTuning.h"

namespace SkylineBackdropLocal
{
	constexpr int32 MaxPlacementTries = 40;
	constexpr float PlacementGapCm = 250.0f;

	float MeshHeight(const UStaticMesh* Mesh)
	{
		if (!Mesh)
		{
			return 0.0f;
		}
		const FBox Box = Mesh->GetBoundingBox();
		return static_cast<float>(Box.Max.Z - Box.Min.Z);
	}

	float MeshFootprintRadius(const UStaticMesh* Mesh)
	{
		if (!Mesh)
		{
			return 0.0f;
		}
		const FVector Extent = Mesh->GetBoundingBox().GetExtent();
		return static_cast<float>(FVector2D(Extent.X, Extent.Y).Size());
	}
}

using namespace SkylineBackdropLocal;

ASkylineBackdropActor::ASkylineBackdropActor()
{
	PrimaryActorTick.bCanEverTick = false;

	Root = CreateDefaultSubobject<USceneComponent>(TEXT("Root"));
	SetRootComponent(Root);
	Root->SetMobility(EComponentMobility::Movable);

	for (int32 RowIndex = 1; RowIndex <= 40; ++RowIndex)
	{
		BuildingRows.Add(FName(*FString::Printf(TEXT("B%d"), RowIndex)));
	}

	static ConstructorHelpers::FObjectFinder<UMaterialInterface> PaletteA(
		TEXT("/Game/ModernBuildings/Materials/MI_Complex_WarmBrick_A.MI_Complex_WarmBrick_A"));
	static ConstructorHelpers::FObjectFinder<UMaterialInterface> PaletteB(
		TEXT("/Game/ModernBuildings/Materials/MI_Complex_SepiaTea.MI_Complex_SepiaTea"));
	static ConstructorHelpers::FObjectFinder<UMaterialInterface> PaletteC(
		TEXT("/Game/ModernBuildings/Materials/MI_Complex_DarkCorporate.MI_Complex_DarkCorporate"));
	static ConstructorHelpers::FObjectFinder<UMaterialInterface> PaletteD(
		TEXT("/Game/ModernBuildings/Materials/MI_Complex_Chocolat.MI_Complex_Chocolat"));
	static ConstructorHelpers::FObjectFinder<UMaterialInterface> PaletteE(
		TEXT("/Game/ModernBuildings/Materials/MI_Simple_DeepNight_A.MI_Simple_DeepNight_A"));
	for (UMaterialInterface* Palette : { PaletteA.Object, PaletteB.Object, PaletteC.Object, PaletteD.Object, PaletteE.Object })
	{
		if (Palette)
		{
			FacadePalette.Add(Palette);
		}
	}

	// DT_BuildingLight 의 따뜻한 노랑·앰버·웜화이트(색 × 세기)
	WindowColors = {
		FLinearColor(0.85f, 0.646f, 0.204f, 1.0f),
		FLinearColor(0.85f, 0.561f, 0.238f, 1.0f),
		FLinearColor(0.80f, 0.656f, 0.416f, 1.0f),
	};
}

void ASkylineBackdropActor::BeginPlay()
{
	Super::BeginPlay();
	Rebuild();
}

void ASkylineBackdropActor::ClearBatches()
{
	for (UInstancedStaticMeshComponent* ISM : BatchISMs)
	{
		if (ISM)
		{
			ISM->DestroyComponent();
		}
	}
	BatchISMs.Reset();
	BatchByKey.Reset();
	BuildingCount = 0;
	PaletteHeightSum.Reset();
	PaletteHeightCount.Reset();
}

void ASkylineBackdropActor::BuildPaletteMIDs(FRandomStream& Stream)
{
	PaletteMIDs.Reset();
	const UWorld* World = GetWorld();
	const bool bMobileES31 = World && World->GetFeatureLevel() == ERHIFeatureLevel::ES3_1;
	for (int32 PaletteIndex = 0; PaletteIndex < FacadePalette.Num(); ++PaletteIndex)
	{
		UMaterialInterface* Source = FacadePalette[PaletteIndex];
		UMaterialInstanceDynamic* MID = Source ? UMaterialInstanceDynamic::Create(Source, this) : nullptr;
		if (MID)
		{
			const FLinearColor Window = WindowColors.Num() > 0
				? WindowColors[PaletteIndex % WindowColors.Num()] : FLinearColor(0.85f, 0.65f, 0.2f, 1.0f);
			MID->SetVectorParameterValue(TEXT("Window_Emissive_Color"),
				MobileFacadeMaterialTuning::ResolveWindowEmissiveColor(Window, bMobileES31));
			MID->SetScalarParameterValue(TEXT("Window_Light_Density"),
				Stream.FRandRange(WindowDensityMin, WindowDensityMax));
		}
		PaletteMIDs.Add(MID);
	}
}

UInstancedStaticMeshComponent* ASkylineBackdropActor::GetBatch(UStaticMesh* Mesh, int32 PaletteIndex, UMaterialInterface* RoofMaterial)
{
	// 지붕 머티리얼도 키에 넣는다 — 같은 왕관 메시를 쓰는 행끼리 지붕이 달라도 첫 행 지붕으로 덮이지 않게
	const FBatchKey Key(Mesh, PaletteIndex, RoofMaterial);
	if (TObjectPtr<UInstancedStaticMeshComponent>* Found = BatchByKey.Find(Key))
	{
		return *Found;
	}

	UInstancedStaticMeshComponent* ISM = NewObject<UInstancedStaticMeshComponent>(this);
	ISM->SetupAttachment(Root);
	ISM->SetMobility(EComponentMobility::Movable);
	ISM->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	ISM->SetCanEverAffectNavigation(false);
	ISM->SetCastShadow(false);
	ISM->bNeverDistanceCull = true;
	ISM->SetStaticMesh(Mesh);
	ISM->RegisterComponent();
	// 외벽 슬롯(0)만 팔레트로 — 지붕 장비 슬롯은 메시 기본 그대로
	if (PaletteMIDs.IsValidIndex(PaletteIndex) && PaletteMIDs[PaletteIndex])
	{
		ISM->SetMaterial(0, PaletteMIDs[PaletteIndex]);
	}
	// 지붕 장비 슬롯 = DT RoofElementsMaterial (메인맵 ABuildingBaseActor 의 Top 슬롯 1 과 같은 규칙)
	if (RoofMaterial && ISM->GetNumMaterials() > 1)
	{
		ISM->SetMaterial(1, RoofMaterial);
	}
	BatchISMs.Add(ISM);
	BatchByKey.Add(Key, ISM);
	return ISM;
}

void ASkylineBackdropActor::AddBuilding(const FModuleSet& Set, const FVector2D& Location, float Yaw, float SizeJitter,
	float TargetHeight, int32 PaletteIndex)
{
	const float Scale = Set.Scale * SizeJitter;
	const FQuat Rotation(FRotator(0.0f, Yaw, 0.0f));
	float Z = 0.0f;

	auto AddModule = [&](UStaticMesh* Mesh, UMaterialInterface* RoofMaterial = nullptr)
	{
		const FBox Box = Mesh->GetBoundingBox();
		const FVector Pivot = Rotation.RotateVector(FVector(Box.GetCenter().X, Box.GetCenter().Y, 0.0f) * Scale);
		const FVector ModuleLocation(Location.X - Pivot.X, Location.Y - Pivot.Y, Z - Box.Min.Z * Scale);
		GetBatch(Mesh, PaletteIndex, RoofMaterial)->AddInstance(FTransform(Rotation, ModuleLocation, FVector(Scale)));
		Z += static_cast<float>(Box.Max.Z - Box.Min.Z) * Scale;
	};

	if (Set.Base)
	{
		AddModule(Set.Base);
	}
	const float BodyHeight = MeshHeight(Set.Body) * Scale;
	const float TopHeight = MeshHeight(Set.Top) * Scale;
	const int32 BodyCount = BodyHeight > 1.0f
		? FMath::Max(0, FMath::RoundToInt((TargetHeight - Z - TopHeight) / BodyHeight)) : 0;
	for (int32 BodyIndex = 0; BodyIndex < BodyCount; ++BodyIndex)
	{
		AddModule(Set.Body);
	}
	if (Set.Top)
	{
		AddModule(Set.Top, Set.Roof);
	}
	++BuildingCount;
	if (PaletteHeightSum.IsValidIndex(PaletteIndex))
	{
		PaletteHeightSum[PaletteIndex] += Z;
		++PaletteHeightCount[PaletteIndex];
	}
}

void ASkylineBackdropActor::PlaceRing(FRandomStream& Stream, const TArray<FModuleSet>& Sets, int32 Count, float MinRadius,
	float MaxRadius, bool bInner, TArray<FVector>& InOutPlaced)
{
	for (int32 BuildingIndex = 0; BuildingIndex < Count; ++BuildingIndex)
	{
		const FModuleSet& Set = Sets[Stream.RandRange(0, Sets.Num() - 1)];
		const float SizeJitter = Stream.FRandRange(0.85f, 1.2f);
		const float Footprint = MeshFootprintRadius(Set.Base ? Set.Base : Set.Body) * Set.Scale * SizeJitter;
		for (int32 Try = 0; Try < MaxPlacementTries; ++Try)
		{
			const float Angle = Stream.FRandRange(0.0f, 2.0f * PI);
			// 바깥 링은 카메라 궤도 쪽으로 발이 들어오지 않게, 안쪽 링은 탑에 닿지 않게 발 크기만큼 안으로 당긴다
			const float Radius = Stream.FRandRange(MinRadius + Footprint, FMath::Max(MinRadius + Footprint, MaxRadius - Footprint));
			const FVector2D Location(FMath::Cos(Angle) * Radius, FMath::Sin(Angle) * Radius);
			bool bOverlaps = false;
			for (const FVector& Placed : InOutPlaced)
			{
				if (FVector2D::Distance(Location, FVector2D(Placed.X, Placed.Y)) < Footprint + Placed.Z + PlacementGapCm)
				{
					bOverlaps = true;
					break;
				}
			}
			if (bOverlaps)
			{
				continue;
			}

			float TargetHeight = 0.0f;
			if (bInner)
			{
				const float MaxHeight = Radius < InnerNearRadiusCm ? InnerNearMaxHeightCm : InnerFarMaxHeightCm;
				TargetHeight = Stream.FRandRange(InnerMinHeightCm, FMath::Max(InnerMinHeightCm, MaxHeight));
			}
			else
			{
				TargetHeight = Stream.FRandRange(OuterMinHeightCm, OuterMaxHeightCm);
			}
			const float Yaw = 90.0f * static_cast<float>(Stream.RandRange(0, 3));
			const int32 PaletteIndex = FacadePalette.Num() > 0 ? Stream.RandRange(0, FacadePalette.Num() - 1) : 0;
			AddBuilding(Set, Location, Yaw, SizeJitter, TargetHeight, PaletteIndex);
			InOutPlaced.Add(FVector(Location.X, Location.Y, Footprint));
			break;
		}
	}
}

void ASkylineBackdropActor::ApplyMobileTuning()
{
	const UWorld* World = GetWorld();
	if (!World || World->GetFeatureLevel() != ERHIFeatureLevel::ES3_1)
	{
		return;
	}
	// 팔레트 MID 하나를 여러 동이 나눠 쓴다 — 베이크 AO 높이는 그 팔레트 건물의 평균 높이, 바닥은 액터 높이
	const FVector Origin = GetActorLocation();
	for (int32 PaletteIndex = 0; PaletteIndex < PaletteMIDs.Num(); ++PaletteIndex)
	{
		UMaterialInstanceDynamic* MID = PaletteMIDs[PaletteIndex];
		UMaterialInterface* Source = FacadePalette.IsValidIndex(PaletteIndex) ? FacadePalette[PaletteIndex].Get() : nullptr;
		if (!MID || !Source)
		{
			continue;
		}
		const int32 Count = PaletteHeightCount.IsValidIndex(PaletteIndex) ? PaletteHeightCount[PaletteIndex] : 0;
		const float Height = Count > 0 ? PaletteHeightSum[PaletteIndex] / static_cast<float>(Count) : InnerFarMaxHeightCm;
		const FBox Bounds(Origin - FVector(OuterMaxRadiusCm, OuterMaxRadiusCm, 0.0f),
			Origin + FVector(OuterMaxRadiusCm, OuterMaxRadiusCm, FMath::Max(100.0f, Height)));
		MobileFacadeMaterialTuning::ApplyToDynamicMaterial(MID, Source, &Bounds);
	}
}

void ASkylineBackdropActor::Rebuild()
{
	ClearBatches();

	UGameInstance* GI = GetGameInstance();
	UTableManagerSubsystem* TableMgr = GI ? GI->GetSubsystem<UTableManagerSubsystem>() : nullptr;
	if (!TableMgr)
	{
		return;
	}

	TSet<FName> TowerRows;
	for (const FName& TowerKey : TableMgr->GetSkylineTowerKeys())
	{
		if (const FSkylineTowerRow* Tower = TableMgr->GetSkylineTower(TowerKey))
		{
			TowerRows.Add(Tower->BuildingRow);
		}
	}

	TArray<FModuleSet> Sets;
	for (const FName& Row : BuildingRows)
	{
		if (TowerRows.Contains(Row))
		{
			continue;
		}
		bool bFound = false;
		const FBuildingData Data = TableMgr->GetBuildingData(Row, bFound);
		if (!bFound)
		{
			continue;
		}
		FModuleSet Set;
		Set.Base = Data.BaseMesh.LoadSynchronous();
		Set.Body = Data.BodyMesh.LoadSynchronous();
		Set.Top = Data.TopMesh.LoadSynchronous();
		Set.Roof = Data.RoofElementsMaterial.LoadSynchronous();
		Set.Scale = Data.MeshScale;
		if (!Set.Body)
		{
			continue;
		}
		if (MeshHeight(Set.Top) * Set.Scale > MaxTopHeightCm)
		{
			Set.Top = Data.TopEmptyMesh.LoadSynchronous();
		}
		Sets.Add(Set);
	}
	if (Sets.Num() == 0)
	{
		UE_LOG(LogTemp, Warning, TEXT("[SkylineBackdrop] 쓸 수 있는 BuildingDataTable 행이 없습니다"));
		return;
	}

	FRandomStream Stream(Seed);
	BuildPaletteMIDs(Stream);
	PaletteHeightSum.Init(0.0f, PaletteMIDs.Num());
	PaletteHeightCount.Init(0, PaletteMIDs.Num());
	TArray<FVector> Placed;
	PlaceRing(Stream, Sets, InnerCount, InnerMinRadiusCm, InnerMaxRadiusCm, true, Placed);
	PlaceRing(Stream, Sets, OuterCount, OuterMinRadiusCm, OuterMaxRadiusCm, false, Placed);
	ApplyMobileTuning();
	UE_LOG(LogTemp, Log, TEXT("[SkylineBackdrop] 건물 %d동, 배치 묶음 %d개"), BuildingCount, BatchISMs.Num());
}
