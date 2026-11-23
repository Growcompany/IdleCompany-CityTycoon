#include "Entity/OverseasDiorama/DioramaModules.h"

namespace
{
	constexpr uint32 kDioPortWhite = 0xEDEFF2;

	constexpr int32 kDioPortMaxCranes = 6;
	constexpr double kDioPortTrolleyY = 6.9;
	constexpr double kDioPortYardZ = -4.4;
	constexpr double kDioPortShipZ = 7.2;
	constexpr double kDioPortTrolleyPeriod = 1.0 / 0.11;
	constexpr double kDioPortShipBobPeriod = UE_DOUBLE_TWO_PI / 1.3;
	constexpr float kDioPortShipBobM = 0.15f;


	FColor DioPortColor(uint32 RGB)
	{
		return DioramaModules::Hex(RGB);
	}

	TArray<double> DioPortCraneXs(int32 Count)
	{
		if (Count == 3)
		{
			return TArray<double>{ -7.0, -1.0, 5.0 };
		}
		if (Count == 2)
		{
			return TArray<double>{ -6.0, 4.0 };
		}
		// 컨테이너 길이3m보다 넓은 레일 간격을 유지하고 선체 중앙에 정렬한다.
		const double Spacing = Count > 1 ? FMath::Min(6.0, 18.0 / (Count - 1)) : 0.0;
		TArray<double> Xs;
		for (int32 Index = 0; Index < Count; ++Index)
		{
			Xs.Add((Index - (Count - 1) * 0.5) * Spacing);
		}
		return Xs;
	}

	void DioPortQuayAndWater(FDioramaGeometry& G)
	{
		G.BoxB(44, 0.4, 1.6, DioPortColor(DioramaPalette::Quay), 0, 0, 0.9);
		for (int32 BollardX = -20; BollardX <= 20; BollardX += 5)
		{
			G.CylB(0.18, 0.22, 0.5, DioPortColor(DioramaPalette::Dark), BollardX, 0.4, 1.5);
		}
		G.Box(44, 0.06, 10.3, DioPortColor(DioramaPalette::Water), 0, 0.03, 6.85);
	}

	void DioPortCraneFrame(FDioramaGeometry& G, double CraneX)
	{
		const FColor CraneColor = DioPortColor(DioramaPalette::MachY);
		G.PushFrame(CraneX, 0, 0);
		for (const double LegZ : { 0.25, 1.55 })
		{
			for (const double LegX : { -1.8, 1.8 })
			{
				G.BoxB(0.36, 7.0, 0.36, CraneColor, LegX, 0, LegZ);
			}
		}
		for (const double BeamZ : { 0.25, 1.55 })
		{
			G.BoxB(3.96, 0.36, 0.36, CraneColor, 0, 6.7, BeamZ);
			for (double Sign : { -1.0, 1.0 })
			{
				G.Box(0.16, FMath::Sqrt(3.6 * 3.6 + 3.0 * 3.0), 0.16, CraneColor, 0, 5.1, BeamZ,
					0.0, 0.0, Sign * FMath::Atan2(3.6, 3.0));
			}
		}
		for (const double BeamX : { -1.8, 1.8 })
		{
			G.BoxB(0.36, 0.36, 1.66, CraneColor, BeamX, 6.7, 0.9);
		}
		G.BoxB(1.0, 0.5, 16.6, CraneColor, 0, 7.06, 2.8);
		for (const double SideX : { -0.57, 0.57 })
		{
			G.BoxB(0.12, 0.12, 16.6, CraneColor, SideX, 8.05, 2.8);
			for (int32 Section = 0; Section < 8; ++Section)
			{
				const double SectionZ = -4.45 + Section * 2.05;
				G.Box(0.1, FMath::Sqrt(2.05 * 2.05 + 0.7 * 0.7), 0.1, CraneColor, SideX, 7.75, SectionZ,
					(Section % 2 == 0 ? 1.0 : -1.0) * FMath::Atan2(2.05, 0.7), 0.0, 0.0);
			}
		}
		G.BoxB(1.8, 1.1, 2.2, DioPortColor(kDioPortWhite), 0, 7.56, -3.6);
		G.BoxB(1.82, 0.55, 1.5, DioPortColor(DioramaPalette::Glass), 0, 7.86, -3.6);
		G.BoxB(2.0, 0.14, 2.4, CraneColor, 0, 8.66, -3.6);
		for (const double RailX : { -1.15, 1.15 })
		{
			G.BoxB(0.07, 0.07, 3.2, DioPortColor(DioramaPalette::Steel), RailX, 8.0, -3.6);
			for (double RailZ : { -5.1, -4.1, -3.1, -2.1 })
			{
				G.BoxB(0.07, 0.6, 0.07, DioPortColor(DioramaPalette::Steel), RailX, 7.4, RailZ);
			}
		}
		G.PopFrame();
	}

	FDioramaRigDesc DioPortCraneTrolley(int32 CraneIndex, double CraneX)
	{
		FDioramaRigDesc Rig;
		Rig.Kind = EDioramaRigKind::CraneTrolley;
		// 크레인마다 위상을 엇갈리게(시안 ph = i·0.37) 무대가 이 번호로 계산한다.
		Rig.Slot = CraneIndex;
		Rig.PathStartUE = FDioramaGeometry::ToUE(CraneX, kDioPortTrolleyY, kDioPortYardZ);
		Rig.PathEndUE = FDioramaGeometry::ToUE(CraneX, kDioPortTrolleyY, kDioPortShipZ);
		Rig.PivotUE = Rig.PathStartUE;
		Rig.Period = static_cast<float>(kDioPortTrolleyPeriod);

		FDioramaGeometry& G = Rig.Geometry;
		G.BoxB(1.1, 0.45, 1.1, DioPortColor(DioramaPalette::Dark), 0, -0.2, 0);
		return Rig;
	}

	FDioramaRigDesc DioPortShip()
	{
		FDioramaRigDesc Rig;
		Rig.Kind = EDioramaRigKind::Ship;
		Rig.PivotUE = FDioramaGeometry::ToUE(0, 0, kDioPortShipZ);
		Rig.Amplitude = kDioPortShipBobM;
		Rig.Period = static_cast<float>(kDioPortShipBobPeriod);

		return Rig;
	}
}

void DioramaModules::BuildPortYard(const FDioramaPortSpec& Spec, TArray<FDioramaCargoStack>& Out)
{
	Out.Reset();
	const TArray<double> CraneXs = DioPortCraneXs(FMath::Clamp(Spec.CraneCount, 1, kDioPortMaxCranes));
	const int32 Count = FMath::Min(OverseasDiorama::PortCargoCount(Spec.WarehouseQuantity), CraneXs.Num() * 6);
	const int32 StackCount = CraneXs.Num() * 2;
	for (int32 StackIndex = 0; StackIndex < FMath::Min(Count, StackCount); ++StackIndex)
	{
		const int32 CraneIndex = StackIndex % CraneXs.Num();
		const double RowZ = kDioPortYardZ + (StackIndex / CraneXs.Num()) * 2.0;
		Out.Add({ FDioramaGeometry::ToUE(CraneXs[CraneIndex], 0.0, RowZ),
			1 + (Count - 1 - StackIndex) / StackCount, CraneIndex });
	}
}

FBox2D DioramaModules::PortRect()
{
	return FBox2D(FVector2D(-22.0, -9.0), FVector2D(22.0, 12.0));
}

// 지도 그림도 정박한 배·크레인을 그대로 보여 주므로(시안 grab 은 제품·효과만 숨김) 미니어처 차이가 없다.
void DioramaModules::BuildPort(const FDioramaPortSpec& Spec, bool /*bMiniature*/, FDioramaModuleBuild& Out)
{
	Out.Module = EDioramaModule::Port;
	Out.RectXZ = PortRect();
	Out.Static.Reset();
	Out.Props.Reset();
	Out.CargoStacks.Reset();
	Out.Rigs.Reset();

	FDioramaGeometry& G = Out.Static;
	DioPortQuayAndWater(G);
	BuildPortYard(Spec, Out.CargoStacks);

	const TArray<double> CraneXs = DioPortCraneXs(FMath::Clamp(Spec.CraneCount, 0, kDioPortMaxCranes));
	for (int32 CraneIndex = 0; CraneIndex < CraneXs.Num(); ++CraneIndex)
	{
		DioPortCraneFrame(G, CraneXs[CraneIndex]);
		Out.Rigs.Add(DioPortCraneTrolley(CraneIndex, CraneXs[CraneIndex]));
	}

	Out.Rigs.Add(DioPortShip());
}
