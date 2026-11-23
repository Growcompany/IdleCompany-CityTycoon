#include "Entity/OverseasDiorama/DioramaModules.h"
#include "Entity/OverseasDiorama/DioramaMineEquipment.h"

namespace
{
	constexpr double kDioMineUnitPitch = 7.6;
	constexpr double kDioMineRowPitch = 13.2;
	constexpr int32 kDioMineColumns = 3;
	constexpr double kDioMineRectBack = -8.2;
	constexpr double kDioMineRectFront = 6.8;
	constexpr double kDioMineUnitZ = -3.2;
	constexpr double kDioMineStoreZ = 5.0;

	// 시안 색표(C)에 없는 시안 리터럴 색
	constexpr uint32 kDioMineTankBand = 0x3A3F48;
	constexpr uint32 kDioMineFlame = 0xFF9A3C;
	constexpr uint32 kDioMineLamp = 0xFFE7A3;
	constexpr uint32 kDioMineOilDot = 0xFFD08A;

	FColor DioMineCol(uint32 RGB)
	{
		return DioramaModules::Hex(RGB);
	}

	int32 DioMineCount(const FDioramaMineSpec& Spec)
	{
		return FMath::Min(Spec.Units.Num(), OverseasDioramaLimits::MineMaxUnits);
	}

	double DioMineUnitX(int32 Index, int32 Count)
	{
		const int32 Column = Index % kDioMineColumns;
		const double CenterColumn = Count < kDioMineColumns ? (Count - 1) * 0.5 : 1.0;
		return (Column - CenterColumn) * kDioMineUnitPitch;
	}

	double DioMineUnitZ(int32 Index)
	{
		return Index / kDioMineColumns * kDioMineRowPitch;
	}

	double DioMineHalfX(const FDioramaMineSpec& Spec)
	{
		return (FMath::Min(FMath::Max(DioMineCount(Spec), 1), kDioMineColumns) - 1) * 3.8 + 7.2;
	}

	FDioramaRigDesc& DioMineAddRig(FDioramaModuleBuild& Out, EDioramaRigKind Kind, int32 UnitIndex, const FVector& PivotUE)
	{
		FDioramaRigDesc& RigDesc = Out.Rigs.AddDefaulted_GetRef();
		RigDesc.Kind = Kind;
		RigDesc.Slot = UnitIndex;
		RigDesc.PivotUE = PivotUE;
		return RigDesc;
	}

	void DioMineProp(FDioramaModuleBuild& Out, EDioramaPropKind Kind, double X, double Z,
		double Width, double Height, double Depth)
	{
		Out.Props.Add({ Kind, FDioramaGeometry::ToUE(X, 0.0, Z), FVector(Depth, Width, Height) * 100.0, 90.0 });
	}

	template <int32 RingCount, int32 MaxSegments>
	FVector DioMineSurfaceNormal(const FVector (&Points)[RingCount][MaxSegments], int32 Ring, int32 Segment,
		int32 Segments, const FVector* Crown = nullptr)
	{
		const FVector Around = Points[Ring][(Segment + 1) % Segments]
			- Points[Ring][(Segment + Segments - 1) % Segments];
		const FVector Across = Ring == 0 ? Points[1][Segment] - Points[0][Segment]
			: Ring == RingCount - 1 ? (Crown ? *Crown : Points[Ring][Segment]) - Points[Ring - 1][Segment]
			: Points[Ring + 1][Segment] - Points[Ring - 1][Segment];
		return FVector::CrossProduct(Around, Across).GetSafeNormal();
	}

	void DioMineRock(FDioramaGeometry& Geo, double X, double Y, double Z, double Radius, double Height, FColor Color, double Phase)
	{
		constexpr int32 Segments = 10;
		const double Rings[][2] = { { 1.0, 0.0 }, { 0.95, 0.20 }, { 0.70, 0.73 }, { 0.31, 0.94 } };
		FVector Points[UE_ARRAY_COUNT(Rings)][Segments];
		for (int32 Ring = 0; Ring < UE_ARRAY_COUNT(Rings); ++Ring)
		{
			for (int32 i = 0; i < Segments; ++i)
			{
				const double Angle = UE_DOUBLE_TWO_PI * i / Segments;
				const double Shape = 1.0 + 0.13 * FMath::Sin(3.0 * Angle + Phase) + 0.06 * FMath::Cos(5.0 * Angle - Phase);
				const double R = Radius * Rings[Ring][0] * Shape;
				const double Rise = Rings[Ring][1] * (1.0 + 0.05 * FMath::Sin(2.0 * Angle + Phase));
				Points[Ring][i] = FVector(X + FMath::Sin(Angle) * R + Radius * Ring * 0.045,
					Y + Height * Rise, Z + FMath::Cos(Angle) * R * 0.81 - Radius * Ring * 0.025);
			}
		}
		const FColor FootColor(static_cast<uint8>(Color.R * 0.88), static_cast<uint8>(Color.G * 0.88), static_cast<uint8>(Color.B * 0.88));
		const FVector Crown(X + Radius * 0.13, Y + Height, Z - Radius * 0.08);
		FVector Normals[UE_ARRAY_COUNT(Rings)][Segments];
		for (int32 Ring = 0; Ring < UE_ARRAY_COUNT(Rings); ++Ring)
		{
			for (int32 i = 0; i < Segments; ++i)
			{
				Normals[Ring][i] = DioMineSurfaceNormal(Points, Ring, i, Segments, &Crown);
			}
		}
		for (int32 Ring = 0; Ring < UE_ARRAY_COUNT(Rings) - 1; ++Ring)
		{
			for (int32 i = 0; i < Segments; ++i)
			{
				const int32 Next = (i + 1) % Segments;
				const FColor FaceColor = Ring == 0 ? FootColor : Color;
				Geo.SmoothTriangle(Points[Ring][i], Points[Ring][Next], Points[Ring + 1][Next],
					Normals[Ring][i], Normals[Ring][Next], Normals[Ring + 1][Next], FaceColor);
				Geo.SmoothTriangle(Points[Ring][i], Points[Ring + 1][Next], Points[Ring + 1][i],
					Normals[Ring][i], Normals[Ring + 1][Next], Normals[Ring + 1][i], FaceColor);
			}
		}
		for (int32 i = 0; i < Segments; ++i)
		{
			const int32 Next = (i + 1) % Segments;
			Geo.SmoothTriangle(Crown, Points[3][i], Points[3][Next],
				FVector::YAxisVector, Normals[3][i], Normals[3][Next], Color);
		}
	}

	void DioMineQuarry(FDioramaGeometry& Geo, int32 UnitIndex, FColor ResColor, bool bMiniature)
	{
		constexpr int32 MaxSegments = 56;
		const int32 Segments = bMiniature ? 32 : MaxSegments;
		// 외곽 어깨에서 절개면과 작업 바닥으로 이어지는 하나의 단면이다.
		// 앞쪽은 바닥까지 열고, 뒤와 양옆의 절개 높이·폭을 서로 다르게 만든다.
		const double Rings[][2] = {
			{ 0.0, 0.0 }, { 0.10, 0.48 }, { 0.23, 0.93 }, { 0.34, 1.0 },
			{ 0.43, 0.92 }, { 0.57, 0.56 }, { 0.73, 0.17 }, { 0.88, 0.025 }, { 1.0, 0.0 } };
		constexpr int32 RingCount = UE_ARRAY_COUNT(Rings);
		FVector Points[RingCount][MaxSegments];
		const double Phase = UnitIndex * 1.73;
		const FVector FloorCenter(-0.28, 0.065, 0.18);
		const FColor SoilColor = DioMineCol(DioramaPalette::Earth2);
		for (int32 Ring = 0; Ring < RingCount; ++Ring)
		{
			for (int32 i = 0; i < Segments; ++i)
			{
				const double Angle = UE_DOUBLE_TWO_PI * i / Segments;
				const double Shape = 1.0 + 0.07 * FMath::Sin(3.0 * Angle + Phase) + 0.035 * FMath::Cos(5.0 * Angle - Phase);
				const double FloorShape = 1.0 + 0.11 * FMath::Sin(2.0 * Angle + 0.8 + Phase)
					+ 0.04 * FMath::Cos(5.0 * Angle + Phase);
				const FVector OuterEdge(3.38 * Shape * FMath::Sin(Angle), 0.025, 3.20 * Shape * FMath::Cos(Angle));
				const FVector FloorEdge = FloorCenter + FVector(1.94 * FloorShape * FMath::Sin(Angle), 0.0,
					1.62 * FloorShape * FMath::Cos(Angle));
				const double Across = Rings[Ring][0];
				const double CutWarp = 0.08 * FMath::Sin(UE_DOUBLE_PI * Across)
					* (FMath::Sin(3.0 * Angle + Phase) + 0.35 * FMath::Sin(8.0 * Angle - Phase));
				const double EntryAngle = FMath::Abs(FMath::UnwindRadians(Angle + 0.18));
				const double EntryBlend = FMath::Clamp((EntryAngle - 0.62) / 0.64, 0.0, 1.0);
				const double WallMask = EntryBlend * EntryBlend * (3.0 - 2.0 * EntryBlend);
				const double WallHeight = 1.03 + 0.62 * FMath::Max(0.0, -FMath::Cos(Angle))
					+ 0.20 * FMath::Sin(Angle + 0.4) + 0.12 * FMath::Sin(5.0 * Angle + Phase);
				// 얕은 세로 침식은 사면 중간에만 두어 바닥과 능선을 매끄럽게 연결한다.
				const double Erosion = 0.055 * FMath::Square(FMath::Sin(UE_DOUBLE_PI * Across))
					* FMath::Sin(11.0 * Angle + 1.8 * Across + Phase);
				Points[Ring][i] = FMath::Lerp(OuterEdge, FloorEdge, Across + CutWarp);
				Points[Ring][i].Y += WallMask * FMath::Max(0.0, WallHeight * Rings[Ring][1] + Erosion);
			}
		}
		FVector Normals[RingCount][MaxSegments];
		for (int32 Ring = 0; Ring < RingCount; ++Ring)
		{
			for (int32 i = 0; i < Segments; ++i)
			{
				Normals[Ring][i] = DioMineSurfaceNormal(Points, Ring, i, Segments, &FloorCenter);
			}
		}
		for (int32 Ring = 0; Ring < RingCount - 1; ++Ring)
		{
			for (int32 i = 0; i < Segments; ++i)
			{
				const int32 Next = (i + 1) % Segments;
				Geo.SmoothTriangle(Points[Ring][i], Points[Ring][Next], Points[Ring + 1][Next],
					Normals[Ring][i], Normals[Ring][Next], Normals[Ring + 1][Next], SoilColor);
				Geo.SmoothTriangle(Points[Ring][i], Points[Ring + 1][Next], Points[Ring + 1][i],
					Normals[Ring][i], Normals[Ring + 1][Next], Normals[Ring + 1][i], SoilColor);
			}
		}
		for (int32 i = 0; i < Segments; ++i)
		{
			const int32 Next = (i + 1) % Segments;
			Geo.SmoothTriangle(FloorCenter, Points[RingCount - 1][i], Points[RingCount - 1][Next],
				FVector::YAxisVector, Normals[RingCount - 1][i], Normals[RingCount - 1][Next], SoilColor);
		}
		for (int32 i = 0; i < 7; ++i)
		{
			const double Angle = i * 2.4 + Phase;
			DioMineRock(Geo, -0.22 + FMath::Sin(Angle) * 0.54, 0.09, -0.15 + FMath::Cos(Angle) * 0.44,
				0.22 + 0.06 * (i % 3), 0.20 + 0.06 * (i % 2), ResColor, Angle);
		}
		// 무너진 흙덩이는 절개면 아래에 모아 두고 진입부는 열어 둔다.
		for (int32 i = 0; i < (bMiniature ? 5 : 9); ++i)
		{
			const double Angle = 1.48 + i * 0.39 + 0.10 * FMath::Sin(i * 2.4 + Phase);
			const double ToeScale = 0.87 + 0.05 * (i % 3);
			DioMineRock(Geo, FloorCenter.X + FMath::Sin(Angle) * 1.94 * ToeScale, 0.07,
				FloorCenter.Z + FMath::Cos(Angle) * 1.62 * ToeScale,
				0.14 + 0.055 * (i % 3), 0.13 + 0.06 * (i % 2),
				DioMineCol(i % 3 == 0 ? DioramaPalette::Earth3 : DioramaPalette::Earth1), Angle);
		}
	}

	void DioMinePitUnit(FDioramaModuleBuild& Out, int32 UnitIndex, double X, FColor ResColor, int32 Rate, bool bRunning, bool bMiniature)
	{
		FDioramaGeometry& Geo = Out.Static;
		Geo.PushFrame(X, 0.0, kDioMineUnitZ);
		DioMineQuarry(Geo, UnitIndex, ResColor, bMiniature);
		Geo.PopFrame();

		FDioramaRigDesc& DrillRig = DioMineAddRig(Out, EDioramaRigKind::Drill, UnitIndex,
			FDioramaGeometry::ToUE(X, 0.0, kDioMineUnitZ));
		DrillRig.bActive = bRunning;
		DioramaMineEquipment::Drill(DrillRig.Geometry, bMiniature);
		if (Rate == 0)
		{
			return;
		}

		const bool bYellow = Rate >= 3;
		const FColor BodyColor = DioMineCol(bYellow ? DioramaPalette::MachY : DioramaPalette::Mach);
		const double Sc = bYellow ? 1.3 : 1.0;
		const double ExX = X + 3.0;
		const double ExZ = 1.2;

		FDioramaRigDesc& RigDesc = DioMineAddRig(Out, EDioramaRigKind::Excavator, UnitIndex, FDioramaGeometry::ToUE(ExX, 0.35 * Sc, ExZ));
		RigDesc.YawDeg = FMath::RadiansToDegrees(0.72);
		RigDesc.Period = static_cast<float>(10.0 / (1.0 + 0.15 * Rate));
		RigDesc.bActive = bRunning;
		RigDesc.MeshScale = static_cast<float>(Sc);
		RigDesc.PacketColor = BodyColor;
	}

	void DioMinePumpUnit(FDioramaModuleBuild& Out, int32 UnitIndex, double X, int32 Rate, bool bRunning)
	{
		FDioramaGeometry& Geo = Out.Static;
		const FColor PipeColor = DioMineCol(DioramaPalette::Pipe);
		const double Sc = Rate >= 3 ? 1.2 : 1.0;
		FDioramaRigDesc& RigDesc = DioMineAddRig(Out, EDioramaRigKind::OilPump, UnitIndex,
			FDioramaGeometry::ToUE(X, 0.0, kDioMineUnitZ));
		RigDesc.MeshScale = static_cast<float>(Sc);
		RigDesc.bActive = bRunning;

		if (Rate >= 2)
		{
			Geo.PushFrame(X + 2.8, 0.0, -0.2);
			Geo.BoxB(1.4, 0.9, 1.0, PipeColor, 0.0, 0.0, 0.0);
			Geo.CylB(0.15, 0.15, 1.2, DioMineCol(DioramaPalette::Steel), 0.3, 0.9, 0.0);
			Geo.PopFrame();
		}
		Geo.Cyl(0.12, 0.12, 6.4, PipeColor, X - 2.35 * Sc, 0.28, 0.9, 16, UE_DOUBLE_HALF_PI);
		for (double JointZ : { -1.8, 0.9, 3.6 })
		{
			Geo.Cyl(0.18, 0.18, 0.16, DioMineCol(DioramaPalette::Steel), X - 2.35 * Sc, 0.28, JointZ, 16, UE_DOUBLE_HALF_PI);
		}
	}

	void DioMineSilo(FDioramaModuleBuild& Out, double UnitX, double SiloX, double Radius, double H, FColor ResColor)
	{
		DioMineProp(Out, EDioramaPropKind::OreSilo, UnitX + SiloX, kDioMineStoreZ, Radius * 2.0, H, Radius * 2.0);
		// 자원 구분은 공통 저장소 툰 팔레트와 독립적인 앞쪽 표식에 남긴다.
		Out.Static.BoxB(0.5, 0.3, 0.05, ResColor, SiloX, 0.35, Radius + 0.04);
	}

	// 저장 더미 크기 = 시안 stepMine 의 mPiles 규칙을 지을 때의 채움 비율로 굳힌다.
	void DioMineStoreUnit(FDioramaModuleBuild& Out, int32 UnitIndex, double X, EDioramaMineKind Kind, FColor ResColor, int32 Storage, double Fill, bool bRefinery)
	{
		FDioramaGeometry& Geo = Out.Static;
		const double PileScale = 0.12 + 0.88 * Fill;
		Geo.PushFrame(X, 0.0, kDioMineStoreZ);
		switch (Kind)
		{
		case EDioramaMineKind::Pump:
		{
			// [저장 단계][탱크] = (x, 반지름, 높이)
			const double TankTable[4][2][3] = {
				{ { 0.0, 0.9, 1.4 }, { 0.0, 0.0, 0.0 } },
				{ { 0.0, 1.2, 1.9 }, { 0.0, 0.0, 0.0 } },
				{ { -1.3, 1.0, 1.8 }, { 1.3, 1.0, 1.8 } },
				{ { -1.7, 1.1, 2.0 }, { 0.7, 1.1, 2.0 } } };
			const int32 TankCount = Storage >= 2 ? 2 : 1;
			for (int32 k = 0; k < TankCount; ++k)
			{
				const double TankX = TankTable[Storage][k][0];
				const double TankR = TankTable[Storage][k][1];
				const double TankH = TankTable[Storage][k][2];
				DioMineProp(Out, EDioramaPropKind::OilTank, X + TankX, kDioMineStoreZ, TankR * 2.0, TankH, TankR * 2.0);
				Geo.BoxB(0.16, 0.9, 0.1, DioMineCol(kDioMineTankBand), TankX, 0.12, TankR + 0.04);
				Geo.BoxB(0.1, FMath::Max(0.01, 0.82 * Fill), 0.12, DioMineCol(kDioMineOilDot), TankX, 0.16, TankR + 0.05);
			}
			if (bRefinery)
			{
				DioMineProp(Out, EDioramaPropKind::ProcessTower, X + 2.9, kDioMineStoreZ - 0.8, 2.1, 6.4, 2.1);
				Geo.CylB(0.12, 0.12, 7.2, DioMineCol(DioramaPalette::Steel), -3.3, 0.0, -1.4, 8);

				FDioramaRigDesc& RigDesc = DioMineAddRig(Out, EDioramaRigKind::Flare, UnitIndex, FDioramaGeometry::ToUE(X - 3.3, 7.7, kDioMineStoreZ - 1.4));
				RigDesc.Amplitude = 0.175f;
				RigDesc.Period = static_cast<float>(UE_DOUBLE_PI / 9.0);
				RigDesc.Geometry.Cyl(0.0, 0.34, 1.0, DioMineCol(kDioMineFlame), 0.0, 0.0, 0.0, 8);
			}
			break;
		}
		default:
		{
			const FDioramaRigDesc* Excavator = Out.Rigs.FindByPredicate([UnitIndex](const FDioramaRigDesc& Desc)
			{
				return Desc.Kind == EDioramaRigKind::Excavator && Desc.Slot == UnitIndex;
			});
			double PileX = Storage == 0 ? 0.0 : -1.6;
			double PileZ = 0.0;
			if (Excavator)
			{
				// 열린 버킷 입구의 수직 투영을 장비의 배치·강화 배율로 변환한다.
				const FVector DischargeUE = Excavator->PivotUE + FRotator(0.0, Excavator->YawDeg, 0.0)
					.RotateVector(FVector(-161.0, -43.5, 0.0) * Excavator->MeshScale);
				PileX = DischargeUE.Y / 100.0 - X;
				PileZ = -DischargeUE.X / 100.0 - kDioMineStoreZ;
			}
			const double Spread = Excavator ? 0.85 : 1.0;
			const double HeightScale = PileScale * (Excavator ? 0.55 : 1.0);
			const double Phase = UnitIndex * 1.73;
			Geo.PushFrame(PileX, 0.0, PileZ);
			DioMineRock(Geo, 0.0, 0.01, 0.0, 1.18 * Spread, 0.86 * HeightScale, ResColor, Phase);
			// 중심 덩어리 위에 크기와 방향이 다른 광석을 겹쳐 채움량을 읽을 수 있게 한다.
			const double Chunks[][5] = {
				{ -0.70, -0.08, 0.00, 0.54, 0.58 }, { 0.68, 0.18, 0.00, 0.55, 0.67 },
				{ -0.25, 0.58, 0.00, 0.61, 0.69 }, { 0.28, -0.54, 0.00, 0.60, 0.68 },
				{ -0.28, -0.16, 0.53, 0.55, 0.77 }, { 0.38, 0.14, 0.49, 0.44, 0.65 },
				{ 0.03, 0.02, 0.98, 0.32, 0.49 } };
			for (int32 i = 0; i < UE_ARRAY_COUNT(Chunks); ++i)
			{
				const double* Chunk = Chunks[i];
				DioMineRock(Geo, Chunk[0] * Spread, 0.015 + Chunk[2] * HeightScale, Chunk[1] * Spread,
					Chunk[3] * (0.55 + 0.45 * PileScale) * Spread, Chunk[4] * HeightScale, ResColor, Phase + i * 1.67);
			}
			for (int32 i = 0; i < 7; ++i)
			{
				const double Angle = i * 2.37 + Phase;
				const double Scatter = 1.10 + 0.12 * (i % 3);
				DioMineRock(Geo, FMath::Sin(Angle) * Scatter * Spread, 0.01, FMath::Cos(Angle) * Scatter * 0.83 * Spread,
					(0.10 + 0.035 * (i % 3)) * Spread, (0.13 + 0.04 * (i % 2)) * HeightScale, ResColor, Angle);
			}
			Geo.PopFrame();
			if (Storage == 1)
			{
				DioMineSilo(Out, X, 1.4, 0.85, 3.0, ResColor);
			}
			else if (Storage == 2)
			{
				DioMineSilo(Out, X, 1.0, 0.75, 3.0, ResColor);
				DioMineSilo(Out, X, 2.8, 0.75, 3.0, ResColor);
			}
			else if (Storage == 3)
			{
				DioMineSilo(Out, X, 1.9, 1.25, 4.4, ResColor);
				Geo.Box(0.4, 0.16, 3.6, DioMineCol(DioramaPalette::Frame), 0.2, 2.28, 0.0, 0.6, UE_DOUBLE_HALF_PI, 0.0);
			}
			break;
		}
		}
		Geo.PopFrame();
	}

	void DioMineLights(FDioramaGeometry& Geo, int32 Offline, double HalfX, double BackZ, double FrontZ)
	{
		const int32 TowerCounts[4] = { 0, 1, 2, 4 };
		const double Spots[4][2] = { { -HalfX + 1.2, BackZ + 1.3 }, { HalfX - 1.2, BackZ + 1.3 }, { -HalfX + 1.2, FrontZ - 1.4 }, { HalfX - 1.2, FrontZ - 1.4 } };
		for (int32 k = 0; k < TowerCounts[Offline]; ++k)
		{
			const double TowerX = Spots[k][0];
			const double TowerZ = Spots[k][1];
			Geo.PushFrame(TowerX, 0.0, TowerZ, 0.0, FMath::Atan2(-TowerX, -TowerZ), 0.0);
			Geo.CylB(0.12, 0.16, 5.4, DioMineCol(DioramaPalette::Pipe), 0.0, 0.0, 0.0);
			Geo.BoxB(1.3, 0.55, 0.4, DioMineCol(DioramaPalette::Dark), 0.0, 5.3, 0.0);
			Geo.BoxB(1.1, 0.38, 0.04, DioMineCol(kDioMineLamp), 0.0, 5.38, 0.22);
			Geo.PopFrame();
		}
	}

}

FBox2D DioramaModules::MineRect(const FDioramaMineSpec& Spec)
{
	const double HalfX = DioMineHalfX(Spec);
	const int32 Count = FMath::Max(DioMineCount(Spec), 1);
	const double LastRowZ = (FMath::DivideAndRoundUp(Count, kDioMineColumns) - 1) * kDioMineRowPitch;
	return FBox2D(FVector2D(-HalfX, kDioMineRectBack),
		FVector2D(HalfX, kDioMineRectFront + LastRowZ));
}

void DioramaModules::BuildMine(const FDioramaMineSpec& Spec, bool bMiniature, FDioramaModuleBuild& Out)
{
	Out.Module = EDioramaModule::Mine;
	Out.RectXZ = MineRect(Spec);
	Out.Static.Reset();
	Out.Props.Reset();
	Out.Rigs.Reset();

	const int32 Count = DioMineCount(Spec);
	if (Count == 0)
	{
		return;
	}

	const int32 Rate = FMath::Clamp(Spec.RateTier, 0, 3);
	const int32 Storage = FMath::Clamp(Spec.StorageTier, 0, 3);
	const int32 Offline = FMath::Clamp(Spec.OfflineTier, 0, 3);
	// 정유 = 유전만 있는 광산의 저장 3단계(국가 분기 아님). 섞인 광산의 유류 저장은 정제탑 없이 3단계 탱크만.
	const bool bRefinery = Spec.IsAllOil() && Storage == 3;

	for (int32 i = 0; i < Count; ++i)
	{
		const FDioramaMineUnit& Unit = Spec.Units[i];
		const double X = DioMineUnitX(i, Count);
		const double RowZ = DioMineUnitZ(i);
		const bool bRunning = Unit.State == EDioramaSlotState::Running;
		const double Fill = Unit.State == EDioramaSlotState::Completed ? 1.0 : FMath::Clamp(static_cast<double>(Unit.Fill01), 0.0, 1.0);
		const EDioramaMineKind Kind = OverseasDiorama::MineKindFor(Unit.Resource);
		const FColor ResColor = DioMineCol(DioramaPalette::ResourceColor(Unit.Resource));

		const int32 FirstRig = Out.Rigs.Num();
		const int32 FirstProp = Out.Props.Num();
		Out.Static.PushFrame(0.0, 0.0, RowZ);
		switch (Kind)
		{
		case EDioramaMineKind::Pump: DioMinePumpUnit(Out, i, X, Rate, bRunning); break;
		default: DioMinePitUnit(Out, i, X, ResColor, Rate, bRunning, bMiniature); break;
		}
		DioMineStoreUnit(Out, i, X, Kind, ResColor, Storage, Fill, bRefinery);
		Out.Static.PopFrame();
		const FVector OffsetUE = FDioramaGeometry::ToUE(0.0, 0.0, RowZ);
		for (int32 RigIndex = FirstRig; RigIndex < Out.Rigs.Num(); ++RigIndex)
		{
			Out.Rigs[RigIndex].PivotUE += OffsetUE;
		}
		for (int32 PropIndex = FirstProp; PropIndex < Out.Props.Num(); ++PropIndex)
		{
			Out.Props[PropIndex].BaseUE += OffsetUE;
		}
	}

	const double HalfX = DioMineHalfX(Spec);
	DioMineLights(Out.Static, Offline, HalfX, Out.RectXZ.Min.Y, Out.RectXZ.Max.Y);
}
