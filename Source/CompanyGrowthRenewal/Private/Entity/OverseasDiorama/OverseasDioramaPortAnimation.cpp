#include "Entity/OverseasDiorama/OverseasDioramaStage.h"

#include "Components/InstancedStaticMeshComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "Entity/OverseasDiorama/DioramaModules.h"
#include "ProceduralMeshComponent.h"

namespace
{
	constexpr double PortCableRest = 90.0;
	constexpr double PortSpreaderDepth = 22.0;
	constexpr float PortLiftDuration = 2.3f;
	constexpr float PortVoyageDuration = 3.0f;

	double PortEase(double Time, double Begin, double End)
	{
		const double A = FMath::Clamp((Time - Begin) / (End - Begin), 0.0, 1.0);
		return A * A * (3.0 - 2.0 * A);
	}

	int64 PortStockBeforeSale(int64 Remaining, int64 Sold)
	{
		return Remaining > MAX_int64 - Sold ? MAX_int64 : Remaining + Sold;
	}
}

void AOverseasDioramaStage::BuildPortHoist(int32 RigIndex)
{
	FRigRuntime& Rig = Rigs[RigIndex];
	USceneComponent* Trolley = Rig.Component.Get();
	if (!Trolley) { return; }
	FPortCraneRuntime Crane;
	Crane.RigIndex = RigIndex;
	FDioramaGeometry CableGeometry;
	CableGeometry.Box(0.06, 1.0, 0.06, DioramaModules::Hex(0x2B2F36), 0, -0.5, 0);
	Crane.Cable = NewMeshComponent(Trolley, FVector::ZeroVector);
	CommitGeometry(Crane.Cable.Get(), CableGeometry);
	FDioramaGeometry SpreaderGeometry;
	SpreaderGeometry.Box(3.4, 0.22, 1.25, DioramaModules::Hex(DioramaPalette::MachY), 0, 0, 0);
	Crane.Spreader = NewMeshComponent(Trolley, FVector::ZeroVector);
	CommitGeometry(Crane.Spreader.Get(), SpreaderGeometry);
	SetPortHoist(Crane, Rig.PathStart, PortCableRest);
	PortCranes.Add(Crane);
}

void AOverseasDioramaStage::SetPortHoist(FPortCraneRuntime& Crane, const FVector& Trolley, double CableLength)
{
	if (!Rigs.IsValidIndex(Crane.RigIndex)) { return; }
	if (USceneComponent* Component = Rigs[Crane.RigIndex].Component.Get())
	{
		Component->SetRelativeLocation(Trolley);
	}
	if (UProceduralMeshComponent* Cable = Crane.Cable.Get())
	{
		Cable->SetRelativeScale3D(FVector(1.0, 1.0, FMath::Max(1.0, CableLength) / 100.0));
	}
	if (UProceduralMeshComponent* Spreader = Crane.Spreader.Get())
	{
		Spreader->SetRelativeLocation(FVector(0.0, 0.0, -CableLength - PortSpreaderDepth * 0.5));
	}
}

void AOverseasDioramaStage::RebuildPortYard(int64 Quantity)
{
	if (!PortModule.IsValid()) { return; }
	for (const TWeakObjectPtr<UInstancedStaticMeshComponent>& Group : PortYardGroups)
	{
		if (UInstancedStaticMeshComponent* Mesh = Group.Get())
		{
			GeneratedComponents.Remove(Mesh);
			Mesh->DestroyComponent();
		}
	}
	PortYardGroups.Reset();
	PortCargo.Reset();
	FDioramaPortSpec Spec = BuiltSpec.Port;
	Spec.WarehouseQuantity = Quantity;
	TArray<FDioramaCargoStack> Stacks;
	DioramaModules::BuildPortYard(Spec, Stacks);
	AddPortCargo(PortModule.Get(), Stacks, FTransform::Identity, true);
}

void AOverseasDioramaStage::UpdatePortStock(int64 WarehouseQuantity)
{
	const int32 Before = OverseasDiorama::PortCargoCount(BuiltSpec.Port.WarehouseQuantity);
	BuiltSpec.Port.WarehouseQuantity = FMath::Max<int64>(0, WarehouseQuantity);
	if (!bPortSaleActive && Before != OverseasDiorama::PortCargoCount(BuiltSpec.Port.WarehouseQuantity))
	{
		RebuildPortYard(BuiltSpec.Port.WarehouseQuantity);
	}
}

void AOverseasDioramaStage::PlayPortSale(int64 QuantitySold, int64 RemainingQuantity)
{
	if (QuantitySold <= 0 || !BuiltSpec.Port.bPresent) { return; }
	const int64 Remaining = FMath::Max<int64>(0, RemainingQuantity);
	if (!bLive || bBuiltMiniature || PortCranes.IsEmpty() || !PortShip.IsValid())
	{
		UpdatePortStock(Remaining);
		return;
	}
	BuiltSpec.Port.WarehouseQuantity = Remaining;
	if (PortDepartureTime >= 0.f)
	{
		DeferredPortSaleQuantity = PortStockBeforeSale(DeferredPortSaleQuantity, QuantitySold);
		return;
	}
	if (!bPortSaleActive)
	{
		// 같은 프레임에 입고·판매가 이어져도 실제 판매 전 물량에서 집어 올린다.
		RebuildPortYard(PortStockBeforeSale(Remaining, QuantitySold));
		for (FPortCraneRuntime& Crane : PortCranes) { Crane.Delivered = 0; }
	}
	bPortSaleActive = true;
	bPortNeedsPickup = true;
}

void AOverseasDioramaStage::FinishPortSale()
{
	bPortSaleActive = false;
	bPortNeedsPickup = false;
	PortDepartureTime = -1.f;
	DeferredPortSaleQuantity = 0;
	if (UStaticMeshComponent* Ship = PortShip.Get())
	{
		Ship->SetRelativeLocation(PortShipDock);
	}
	for (const TWeakObjectPtr<UInstancedStaticMeshComponent>& Group : PortDeckGroups)
	{
		if (UInstancedStaticMeshComponent* Mesh = Group.Get()) { Mesh->ClearInstances(); }
	}
	for (FPortCraneRuntime& Crane : PortCranes)
	{
		Crane.CargoIndex = INDEX_NONE;
		Crane.Delivered = 0;
		Crane.Time = 0.f;
		if (Rigs.IsValidIndex(Crane.RigIndex))
		{
			SetPortHoist(Crane, Rigs[Crane.RigIndex].PathStart, PortCableRest);
		}
	}
	RebuildPortYard(BuiltSpec.Port.WarehouseQuantity);
}

void AOverseasDioramaStage::TickPortSale(float DeltaSeconds)
{
	if (!bPortSaleActive) { return; }
	UStaticMeshComponent* Ship = PortShip.Get();
	if (!Ship || !CargoContainerMesh) { FinishPortSale(); return; }
	if (PortDepartureTime >= 0.f)
	{
		PortDepartureTime += FMath::Max(0.f, DeltaSeconds);
		const bool bReturning = PortDepartureTime >= PortVoyageDuration * 0.5f;
		const double Travel = bReturning
			? 1.0 - PortEase(PortDepartureTime, PortVoyageDuration * 0.5, PortVoyageDuration)
			: PortEase(PortDepartureTime, 0.0, PortVoyageDuration * 0.5);
		Ship->SetRelativeLocation(PortShipDock + FDioramaGeometry::ToUE(-52.0 * Travel, 0.0, 0.0));
		if (bReturning)
		{
			for (const TWeakObjectPtr<UInstancedStaticMeshComponent>& Group : PortDeckGroups)
			{
				if (UInstancedStaticMeshComponent* Mesh = Group.Get(); Mesh && Mesh->GetInstanceCount() > 0)
				{
					Mesh->ClearInstances();
				}
			}
		}
		if (PortDepartureTime >= PortVoyageDuration)
		{
			const int64 Queued = DeferredPortSaleQuantity;
			FinishPortSale();
			if (Queued > 0) { PlayPortSale(Queued, BuiltSpec.Port.WarehouseQuantity); }
		}
		return;
	}

	const FBox Bounds = CargoContainerMesh->GetBoundingBox();
	const double CargoHeight = Bounds.GetSize().Z * 300.0 / FMath::Max(Bounds.GetSize().X, 1.0);
	const int32 TargetCount = OverseasDiorama::PortCargoCount(BuiltSpec.Port.WarehouseQuantity);
	int32 Available = 0;
	for (const FPortCargoRuntime& Entry : PortCargo) { Available += Entry.bTaken ? 0 : 1; }
	bool bWorking = false;
	for (int32 CraneIndex = 0; CraneIndex < PortCranes.Num(); ++CraneIndex)
	{
		FPortCraneRuntime& Crane = PortCranes[CraneIndex];
		if (!Rigs.IsValidIndex(Crane.RigIndex)) { continue; }
		FRigRuntime& Rig = Rigs[Crane.RigIndex];
		if (Crane.CargoIndex == INDEX_NONE && (Available > TargetCount || bPortNeedsPickup))
		{
			int32 Candidate = INDEX_NONE;
			for (int32 Index = 0; Index < PortCargo.Num(); ++Index)
			{
				const FPortCargoRuntime& Entry = PortCargo[Index];
				if (!Entry.bTaken && Entry.Crane == CraneIndex && Entry.Mesh.IsValid() &&
					(Candidate == INDEX_NONE || Entry.Order > PortCargo[Candidate].Order))
				{
					Candidate = Index;
				}
			}
			if (Candidate != INDEX_NONE)
			{
				int32 LowerCount = 0;
				for (const FPortCargoRuntime& Entry : PortCargo)
				{
					LowerCount += !Entry.bTaken && Entry.Order < PortCargo[Candidate].Order ? 1 : 0;
				}
				// 남는 더미의 위치를 유지하도록 전체 적재 순서의 끝에서만 반출한다.
				if (Available > TargetCount && LowerCount < TargetCount) { continue; }
				Crane.CargoIndex = Candidate;
				PortCargo[Candidate].bTaken = true;
				--Available;
				bPortNeedsPickup = false;
				Crane.Time = 0.f;
				Crane.bDropped = false;
				Crane.From = Rig.Component.IsValid() ? Rig.Component->GetRelativeLocation() : Rig.PathStart;
				// 같은 크레인의 화물은 갑판 두 줄에 차례로 쌓는다.
				Crane.Drop = Rig.PathEnd;
				Crane.Drop.X += (Crane.Delivered % 2 == 0 ? 105.0 : -105.0);
				Crane.Drop.Z = 140.0 + (Crane.Delivered / 2) * (CargoHeight + 3.0);
			}
		}
		if (!PortCargo.IsValidIndex(Crane.CargoIndex)) { continue; }
		bWorking = true;
		Crane.Time += FMath::Max(0.f, DeltaSeconds);
		FPortCargoRuntime& Cargo = PortCargo[Crane.CargoIndex];
		UInstancedStaticMeshComponent* CargoMesh = Cargo.Mesh.Get();
		if (!CargoMesh) { FinishPortSale(); return; }
		const double T = Crane.Time;
		const FVector AbovePick(Cargo.Base.X, Cargo.Base.Y, Rig.PathStart.Z);
		const FVector AboveDrop(Crane.Drop.X, Crane.Drop.Y, Rig.PathEnd.Z);
		const double PickCable = AbovePick.Z - Cargo.Base.Z - CargoHeight - PortSpreaderDepth;
		const double ShipBob = Ship->GetRelativeLocation().Z - PortShipDock.Z;
		const double DropCable = AboveDrop.Z - Crane.Drop.Z - ShipBob - CargoHeight - PortSpreaderDepth;
		FVector Trolley = AbovePick;
		double Cable = PortCableRest;
		if (T < 0.25) { Trolley = FMath::Lerp(Crane.From, AbovePick, PortEase(T, 0.0, 0.25)); }
		else if (T < 0.6) { Cable = FMath::Lerp(PortCableRest, PickCable, PortEase(T, 0.25, 0.6)); }
		else if (T < 0.95) { Cable = FMath::Lerp(PickCable, PortCableRest, PortEase(T, 0.6, 0.95)); }
		else if (T < 1.65) { Trolley = FMath::Lerp(AbovePick, AboveDrop, PortEase(T, 0.95, 1.65)); }
		else
		{
			Trolley = AboveDrop;
			Cable = T < 2.0 ? FMath::Lerp(PortCableRest, DropCable, PortEase(T, 1.65, 2.0))
				: FMath::Lerp(DropCable, PortCableRest, PortEase(T, 2.0, PortLiftDuration));
		}
		SetPortHoist(Crane, Trolley, Cable);
		if (T >= 0.6 && !Crane.bDropped)
		{
			FTransform Moving = Cargo.Rest;
			const FVector Base = Trolley - FVector(0.0, 0.0, Cable + PortSpreaderDepth + CargoHeight);
			Moving.AddToTranslation(Base - Cargo.Base);
			if (T >= 2.0)
			{
				FTransform Landed = Cargo.Rest;
				Landed.AddToTranslation(Crane.Drop - Cargo.Base);
				if (PortDeckGroups.IsValidIndex(Cargo.Paint))
				{
					if (UInstancedStaticMeshComponent* Deck = PortDeckGroups[Cargo.Paint].Get())
					{
						Deck->AddInstance(Landed);
					}
				}
				Moving.SetScale3D(FVector::ZeroVector);
				Crane.bDropped = true;
				++Crane.Delivered;
			}
			CargoMesh->UpdateInstanceTransform(Cargo.Instance, Moving, false, true, true);
		}
		if (T >= PortLiftDuration) { Crane.CargoIndex = INDEX_NONE; }
	}
	if (!bWorking)
	{
		PortDepartureTime = 0.f;
		bPortNeedsPickup = false;
	}
}
