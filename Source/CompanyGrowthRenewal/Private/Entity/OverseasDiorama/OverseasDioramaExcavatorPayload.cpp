#include "Entity/OverseasDiorama/OverseasDioramaStage.h"

#include "Components/SkeletalMeshComponent.h"
#include "Engine/SkeletalMesh.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "ProceduralMeshComponent.h"
#include "ReferenceSkeleton.h"

namespace
{
	// The prepared bucket vertices are in Blender metres. The importer maps mesh
	// reference coordinates to UE (X, -Y, Z) centimetres; the bone's own basis
	// is read from the imported reference skeleton instead of assumed here.
	const FVector BucketLoadCenterReference(29.3, -209.0, 149.0);
	const FVector BucketLipReference(29.3, -166.0, 153.0);
	constexpr int32 ClodCount = 5;

	double LandingHeight(UProceduralMeshComponent* Surface, const FVector& Origin)
	{
		const FTransform SurfaceTransform = Surface->GetComponentTransform();
		const FVector LocalOrigin = SurfaceTransform.InverseTransformPosition(Origin);
		const FVector Floor(LocalOrigin.X, LocalOrigin.Y, 0.0);
		double HighestZ = 0.0;
		for (int32 SectionIndex = 0; SectionIndex < Surface->GetNumSections(); ++SectionIndex)
		{
			const FProcMeshSection* Section = Surface->GetProcMeshSection(SectionIndex);
			for (int32 Tri = 0; Tri + 2 < Section->ProcIndexBuffer.Num(); Tri += 3)
			{
				FVector Hit, Normal;
				if (FMath::SegmentTriangleIntersection(LocalOrigin, Floor,
					Section->ProcVertexBuffer[Section->ProcIndexBuffer[Tri]].Position,
					Section->ProcVertexBuffer[Section->ProcIndexBuffer[Tri + 1]].Position,
					Section->ProcVertexBuffer[Section->ProcIndexBuffer[Tri + 2]].Position, Hit, Normal))
				{
					HighestZ = FMath::Max(HighestZ, Hit.Z);
				}
			}
		}
		return SurfaceTransform.TransformPosition(FVector(LocalOrigin.X, LocalOrigin.Y, HighestZ)).Z;
	}

	float PhaseRamp(float Value, float Begin, float End)
	{
		const float T = FMath::Clamp((Value - Begin) / (End - Begin), 0.f, 1.f);
		return T * T * (3.f - 2.f * T);
	}

	void AddFacet(TArray<FVector>& Vertices, TArray<FVector>& Normals, TArray<int32>& Indices,
		const FVector& A, const FVector& B, const FVector& C)
	{
		const FVector Normal = FVector::CrossProduct(B - A, C - A).GetSafeNormal();
		const int32 First = Vertices.Num();
		Vertices.Add(A);
		Vertices.Add(B);
		Vertices.Add(C);
		Normals.Add(Normal);
		Normals.Add(Normal);
		Normals.Add(Normal);
		Indices.Add(First);
		Indices.Add(First + 1);
		Indices.Add(First + 2);
	}

	void MakeSoilShape(UProceduralMeshComponent* Mesh, const FVector& Center,
		double HalfWidth, double HalfLength, double Height, UMaterialInterface* Material,
		const FTransform& SourceToLocal = FTransform::Identity)
	{
		TArray<FVector> Vertices;
		TArray<FVector> Normals;
		TArray<int32> Indices;
		constexpr double Corners[8][2] = {
			{ 1.0, 0.0 }, { 0.72, 0.72 }, { 0.0, 1.0 }, { -0.74, 0.68 },
			{ -1.0, 0.0 }, { -0.69, -0.73 }, { 0.0, -1.0 }, { 0.76, -0.66 }
		};
		FVector Lower[8];
		FVector Upper[8];
		for (int32 Index = 0; Index < 8; ++Index)
		{
			const double Jitter = (Index % 3 == 0) ? 1.04 : ((Index % 3 == 1) ? 0.95 : 1.0);
			Lower[Index] = Center + FVector(Corners[Index][0] * HalfWidth * Jitter,
				Corners[Index][1] * HalfLength * Jitter, (Index % 2 == 0) ? 0.7 : -0.5);
			Upper[Index] = Center + FVector(Corners[Index][0] * HalfWidth * 0.57,
				Corners[Index][1] * HalfLength * 0.55, Height * ((Index % 3 == 0) ? 0.79 : 0.88));
		}
		const FVector Crown = Center + FVector(-0.8, -1.5, Height);
		for (int32 Index = 0; Index < 8; ++Index)
		{
			const int32 Next = (Index + 1) % 8;
			AddFacet(Vertices, Normals, Indices, SourceToLocal.TransformPosition(Lower[Index]),
				SourceToLocal.TransformPosition(Lower[Next]), SourceToLocal.TransformPosition(Upper[Next]));
			AddFacet(Vertices, Normals, Indices, SourceToLocal.TransformPosition(Lower[Index]),
				SourceToLocal.TransformPosition(Upper[Next]), SourceToLocal.TransformPosition(Upper[Index]));
			AddFacet(Vertices, Normals, Indices, SourceToLocal.TransformPosition(Upper[Index]),
				SourceToLocal.TransformPosition(Upper[Next]), SourceToLocal.TransformPosition(Crown));
			AddFacet(Vertices, Normals, Indices, SourceToLocal.TransformPosition(Center),
				SourceToLocal.TransformPosition(Lower[Next]), SourceToLocal.TransformPosition(Lower[Index]));
		}
		Mesh->CreateMeshSection_LinearColor(0, Vertices, Indices, Normals,
			TArray<FVector2D>(), TArray<FLinearColor>(), TArray<FProcMeshTangent>(), false);
		Mesh->SetMaterial(0, Material);
	}
}

void AOverseasDioramaStage::BuildExcavatorPayload(FRigRuntime& Rig, USkeletalMeshComponent* Upper)
{
	if (!Upper || !Upper->GetSkeletalMeshAsset() || bBuiltMiniature || !Rig.bActive ||
		Upper->GetBoneIndex(TEXT("bucket")) == INDEX_NONE)
	{
		return;
	}
	const FReferenceSkeleton& Skeleton = Upper->GetSkeletalMeshAsset()->GetRefSkeleton();
	int32 BoneIndex = Skeleton.FindBoneIndex(TEXT("bucket"));
	FTransform ReferenceBone = FTransform::Identity;
	while (BoneIndex != INDEX_NONE)
	{
		ReferenceBone = ReferenceBone * Skeleton.GetRefBonePose()[BoneIndex];
		BoneIndex = Skeleton.GetParentIndex(BoneIndex);
	}
	const FTransform ReferenceToBone = ReferenceBone.Inverse();
	Rig.SoilLoadCenterBone = ReferenceToBone.TransformPosition(BucketLoadCenterReference);
	Rig.SoilLipBone = ReferenceToBone.TransformPosition(BucketLipReference);
	Rig.SoilWidthBone = ReferenceToBone.TransformVectorNoScale(FVector::XAxisVector);
	Rig.SoilUpBone = ReferenceToBone.TransformVectorNoScale(FVector::ZAxisVector);
	UMaterialInterface* SoilMaterial = MaterialForColor(FColor(112, 79, 47).ToPackedARGB());
	UProceduralMeshComponent* Load = NewMeshComponent(Upper, FVector::ZeroVector);
	Load->AttachToComponent(Upper, FAttachmentTransformRules::SnapToTargetIncludingScale, TEXT("bucket"));
	Load->SetRelativeTransform(FTransform::Identity);
	Load->ComponentTags.Add(TEXT("ExcavatorSoilLoad"));
	MakeSoilShape(Load, BucketLoadCenterReference, 22.0, 30.0, 18.0, SoilMaterial, ReferenceToBone);
	Rig.SoilLoad = Load;

	for (int32 Index = 0; Index < ClodCount; ++Index)
	{
		UProceduralMeshComponent* Clod = NewMeshComponent(Upper->GetAttachParent(), FVector::ZeroVector);
		Clod->SetRelativeScale3D(Upper->GetRelativeScale3D());
		Clod->ComponentTags.Add(TEXT("ExcavatorSoilClod"));
		MakeSoilShape(Clod, FVector::ZeroVector, 5.5 + (Index % 3) * 1.0,
			6.2 + (Index % 2) * 0.9, 7.0 + (Index % 2) * 1.2, SoilMaterial);
		Clod->SetHiddenInGame(true);
		Rig.SoilClods.Add(Clod);
		Rig.SoilClodOrigins.Add(FVector::ZeroVector);
		Rig.SoilClodFloorZ.Add(0.0);
		Rig.SoilClodEmitted.Add(0);
	}
	TickExcavatorPayload(Rig, Upper);
}

void AOverseasDioramaStage::TickExcavatorPayload(FRigRuntime& Rig, USkeletalMeshComponent* Upper)
{
	UProceduralMeshComponent* Load = Rig.SoilLoad.Get();
	if (!Load || !Upper || !Rig.bActive || bBuiltMiniature)
	{
		return;
	}
	// Read the evaluated clip itself: line offsets, production speed and StopLive all
	// share this position, so the material cannot drift away from the bucket pose.
	const float Position = Upper->GetPosition();
	if (Position + KINDA_SMALL_NUMBER < Rig.SoilLastPosition)
	{
		for (uint8& bEmitted : Rig.SoilClodEmitted) { bEmitted = 0; }
	}
	Rig.SoilLastPosition = Position;
	const float Fill = PhaseRamp(Position, 1.6f, 2.7f);
	const float Pour = 1.f - PhaseRamp(Position, 5.2f, 6.6f);
	const float Amount = Fill * Pour;
	Load->SetHiddenInGame(Amount < 0.015f);
	Load->SetRelativeScale3D(FVector(Amount));
	Load->SetRelativeLocation(Rig.SoilLoadCenterBone * (1.f - Amount));

	const int32 BoneIndex = Upper->GetBoneIndex(TEXT("bucket"));
	if (BoneIndex == INDEX_NONE)
	{
		return;
	}
	const FTransform BucketWorld = Upper->GetBoneTransform(BoneIndex);
	USceneComponent* Parent = Upper->GetAttachParent();
	if (!Parent)
	{
		return;
	}
	for (int32 Index = 0; Index < Rig.SoilClods.Num(); ++Index)
	{
		UProceduralMeshComponent* Clod = Rig.SoilClods[Index].Get();
		if (!Clod)
		{
			continue;
		}
		const float Start = 5.25f + Index * 0.14f;
		const float Travel = (Position - Start) / 0.63f;
		if (Travel < 0.f || Travel >= 1.f)
		{
			Clod->SetHiddenInGame(true);
			continue;
		}
		const double Scale = Upper->GetRelativeScale3D().X;
		if (!Rig.SoilClodEmitted[Index])
		{
			const double Side = (Index - 2) * 4.2;
			Rig.SoilClodOrigins[Index] = BucketWorld.TransformPosition(
				Rig.SoilLipBone + Rig.SoilWidthBone * Side + Rig.SoilUpBone * ((Index % 2) * 3.0));
			// 조각마다 배출할 때 한 번만 실제 더미 삼각형의 착지 높이를 구한다.
			if (UProceduralMeshComponent* Surface = Cast<UProceduralMeshComponent>(Parent))
			{
				Rig.SoilClodFloorZ[Index] = LandingHeight(Surface, Rig.SoilClodOrigins[Index]) + 3.0 * Scale;
			}
			else
			{
				Rig.SoilClodFloorZ[Index] = Parent->GetComponentLocation().Z + 3.0 * Scale;
			}
			Rig.SoilClodEmitted[Index] = 1;
		}
		const FVector Origin = Rig.SoilClodOrigins[Index];
		const double FloorZ = Rig.SoilClodFloorZ[Index];
		const double Height = FMath::Max(FloorZ, Origin.Z - 300.0 * Scale * Travel * Travel);
		const double Shrink = FMath::Clamp((Height - FloorZ) / (12.0 * Scale), 0.0, 1.0);
		Clod->SetHiddenInGame(Shrink < 0.05);
		Clod->SetRelativeScale3D(FVector(Scale * Shrink));
		const FVector FallingPosition(Origin.X, Origin.Y, Height);
		Clod->SetRelativeLocation(Parent->GetComponentTransform().InverseTransformPosition(FallingPosition));
	}
}
