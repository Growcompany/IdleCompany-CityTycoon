#include "Entity/OverseasDiorama/DioramaMineEquipment.h"
#include "Entity/OverseasDiorama/DioramaGeometry.h"
#include "DioramaModules.h"

namespace
{
	FColor MineEquipmentColor(uint32 RGB)
	{
		return DioramaModules::Hex(RGB);
	}

	void MineEquipmentTube(FDioramaGeometry& Geo, const FVector& Start, const FVector& End,
		double Radius, FColor Color, int32 Segments = 8)
	{
		const FVector Delta = End - Start;
		const double Length = Delta.Size();
		if (Length < UE_DOUBLE_SMALL_NUMBER)
		{
			return;
		}
		const FVector Mid = (Start + End) * 0.5;
		const double RX = FMath::Atan2(Delta.Z, Delta.Y);
		const double RZ = FMath::Atan2(-Delta.X, FMath::Sqrt(Delta.Y * Delta.Y + Delta.Z * Delta.Z));
		Geo.Cyl(Radius, Radius, Length, Color, Mid.X, Mid.Y, Mid.Z, Segments, RX, 0.0, RZ);
	}
}

void DioramaMineEquipment::Drill(FDioramaGeometry& Geo, bool bMiniature)
{
	const FColor Steel = MineEquipmentColor(DioramaPalette::Steel);
	const FColor Slate = MineEquipmentColor(DioramaPalette::Slate);
	const FColor Dark = MineEquipmentColor(DioramaPalette::Dark);
	const FColor Motor = MineEquipmentColor(DioramaPalette::Mach);
	const FColor Highlight = MineEquipmentColor(DioramaPalette::Machine);
	const FVector Peak(0.0, 2.34, 0.0);
	const FVector Feet[] = { FVector(0.89, 0.09, 0.0), FVector(-0.45, 0.09, 0.77), FVector(-0.45, 0.09, -0.77) };
	for (const FVector& Foot : Feet)
	{
		MineEquipmentTube(Geo, Foot, Peak, 0.072, Slate, 8);
		MineEquipmentTube(Geo, FMath::Lerp(Foot, Peak, 0.28), FVector(0.0, 0.77, 0.0), 0.035, Steel, 6);
		Geo.Cyl(0.15, 0.15, 0.06, Dark, Foot.X, Foot.Y, Foot.Z, 8);
	}
	Geo.Cyl(0.21, 0.27, 0.45, Motor, 0.0, 1.49, 0.0, 12);
	Geo.Cyl(0.14, 0.14, 0.13, Dark, 0.0, 1.19, 0.0, 12);
	Geo.Cyl(0.12, 0.21, 0.10, Highlight, 0.0, 2.37, 0.0, 12);
	if (!bMiniature)
	{
		Geo.Cyl(0.24, 0.24, 0.045, Dark, 0.0, 1.61, 0.0, 12);
	}
}

void DioramaMineEquipment::DrillSpindle(FDioramaGeometry& Geo, bool bMiniature)
{
	const FColor Steel = MineEquipmentColor(DioramaPalette::Steel);
	const FColor Dark = MineEquipmentColor(DioramaPalette::Dark);
	const FColor Highlight = MineEquipmentColor(DioramaPalette::Machine);
	Geo.Cyl(0.075, 0.075, 1.08, Steel, 0.0, 0.62, 0.0, 10);
	Geo.Cyl(0.14, 0.10, 0.16, Dark, 0.0, 0.12, 0.0, 10);
	if (!bMiniature)
	{
		for (int32 Turn = 0; Turn < 12; ++Turn)
		{
			const double A = Turn * UE_DOUBLE_TWO_PI / 4.0;
			const double B = (Turn + 1) * UE_DOUBLE_TWO_PI / 4.0;
			const double Y = 0.18 + Turn * 0.075;
			MineEquipmentTube(Geo, FVector(FMath::Cos(A) * 0.095, Y, FMath::Sin(A) * 0.095),
				FVector(FMath::Cos(B) * 0.095, Y + 0.075, FMath::Sin(B) * 0.095),
				0.022, Highlight, 5);
		}
	}
}
