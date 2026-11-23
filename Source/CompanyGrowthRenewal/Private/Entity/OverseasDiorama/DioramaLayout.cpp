#include "Entity/OverseasDiorama/DioramaModules.h"

namespace
{
	constexpr double kDioLayoutGap = 0.6;
	// 항구가 있으면 옆 생울타리는 안벽 앞 끝(항구 원점 + 1.7m)에서 멈춘다.
	constexpr double kDioLayoutQuayFront = 1.7;

	FBox2D DioLayoutRect(const FOverseasDioramaSpec& Spec, EDioramaModule Module, bool bMiniature)
	{
		switch (Module)
		{
		case EDioramaModule::Factory: return DioramaModules::FactoryRect(Spec.Factory, bMiniature);
		case EDioramaModule::Mine: return DioramaModules::MineRect(Spec.Mine);
		case EDioramaModule::Port: return DioramaModules::PortRect();
		}
		return FBox2D(ForceInit);
	}

	FDioramaLayoutItem DioLayoutItem(EDioramaModule Module, const FBox2D& Rect, double OffsetZ, bool bOilSand = false)
	{
		FDioramaLayoutItem Item;
		Item.Module = Module;
		Item.RectXZ = Rect;
		Item.OffsetXZ = FVector2D(0.0, OffsetZ);
		Item.bOilSand = bOilSand;
		return Item;
	}

	FColor DioLayoutColor(uint32 RGB)
	{
		return DioramaModules::Hex(RGB);
	}

	void DioSandFace(FDioramaGeometry& Out, const FVector& A, FVector B, FVector C, FColor Color)
	{
		if (FVector::CrossProduct(B - A, C - A).Y < 0.0)
		{
			Swap(B, C);
		}
		Out.Triangle(A, B, C, Color);
	}

	// 타일 테두리에만 얕은 모래 능선을 놓아 장비와 탱크의 평평한 설치면을 보존한다.
	void DioSandEdge(FDioramaGeometry& Out, const FVector2D& Start, const FVector2D& End,
		const FVector2D& Inward, double Width)
	{
		constexpr int32 Segments = 8;
		const FColor Light = DioLayoutColor(DioramaPalette::OilSandLight);
		const FColor Shade = DioLayoutColor(DioramaPalette::OilSandShade);
		const FVector2D Along = End - Start;
		const FVector2D Tangent = Along.GetSafeNormal();
		auto Point = [](const FVector2D& XZ, double Height)
		{
			return FVector(XZ.X, Height, XZ.Y);
		};
		for (int32 Segment = 0; Segment < Segments; ++Segment)
		{
			const double T0 = static_cast<double>(Segment) / Segments;
			const double T1 = static_cast<double>(Segment + 1) / Segments;
			const FVector2D P0 = Start + Along * T0;
			const FVector2D P1 = Start + Along * T1;
			const double H0 = Segment == 0 ? 0.035 : 0.12 + 0.11 * FMath::Sin(Segment * 1.73);
			const double H1 = Segment == Segments - 1 ? 0.035 : 0.12 + 0.11 * FMath::Sin((Segment + 1) * 1.73);
			const FVector O0 = Point(P0 + Inward * 0.04, 0.025);
			const FVector O1 = Point(P1 + Inward * 0.04, 0.025);
			const FVector R0 = Point(P0 + Inward * (Width * 0.44) + Tangent * (0.08 * FMath::Sin(Segment * 2.11)), H0);
			const FVector R1 = Point(P1 + Inward * (Width * 0.44) + Tangent * (0.08 * FMath::Sin((Segment + 1) * 2.11)), H1);
			const FVector I0 = Point(P0 + Inward * Width, 0.025);
			const FVector I1 = Point(P1 + Inward * Width, 0.025);
			DioSandFace(Out, O0, R0, R1, Light);
			DioSandFace(Out, O0, R1, O1, Light);
			DioSandFace(Out, R0, I0, I1, Shade);
			DioSandFace(Out, R0, I1, R1, Shade);
		}
	}
}

TArray<FDioramaLayoutItem> DioramaModules::Layout(const FOverseasDioramaSpec& Spec, bool bMiniature)
{
	TArray<FDioramaLayoutItem> Items;
	if (!Spec.HasAny())
	{
		return Items;
	}

	const EDioramaModule Primary = Spec.PrimaryModule();
	const FBox2D PrimaryRect = DioLayoutRect(Spec, Primary, bMiniature);
	Items.Add(DioLayoutItem(Primary, PrimaryRect, 0.0,
		Primary == EDioramaModule::Mine && Spec.Mine.IsAllOil()));

	if (Spec.HasModule(EDioramaModule::Factory) && Spec.HasModule(EDioramaModule::Mine))
	{
		const FBox2D MineBox = MineRect(Spec.Mine);
		Items.Add(DioLayoutItem(EDioramaModule::Mine, MineBox,
			PrimaryRect.Min.Y - kDioLayoutGap - MineBox.Max.Y, Spec.Mine.IsAllOil()));
	}
	if (Spec.HasModule(EDioramaModule::Port) && Primary != EDioramaModule::Port)
	{
		const FBox2D PortBox = PortRect();
		Items.Add(DioLayoutItem(EDioramaModule::Port, PortBox, PrimaryRect.Max.Y + kDioLayoutGap - PortBox.Min.Y));
	}
	return Items;
}

FBox2D DioramaModules::BuildTile(const TArray<FDioramaLayoutItem>& Items, FDioramaGeometry& Out)
{
	if (Items.IsEmpty())
	{
		return FBox2D(ForceInit);
	}

	double X0 = TNumericLimits<double>::Max();
	double X1 = TNumericLimits<double>::Lowest();
	double Z0 = TNumericLimits<double>::Max();
	double Z1 = TNumericLimits<double>::Lowest();
	const FDioramaLayoutItem* PortItem = nullptr;
	for (const FDioramaLayoutItem& Item : Items)
	{
		X0 = FMath::Min(X0, Item.OffsetXZ.X + Item.RectXZ.Min.X);
		X1 = FMath::Max(X1, Item.OffsetXZ.X + Item.RectXZ.Max.X);
		Z0 = FMath::Min(Z0, Item.OffsetXZ.Y + Item.RectXZ.Min.Y);
		Z1 = FMath::Max(Z1, Item.OffsetXZ.Y + Item.RectXZ.Max.Y);
		if (Item.Module == EDioramaModule::Port)
		{
			PortItem = &Item;
		}
	}

	const double W = X1 - X0;
	const double D = Z1 - Z0;
	const double CX = (X0 + X1) * 0.5;
	const double CZ = (Z0 + Z1) * 0.5;
	const bool bOilSand = Items.Num() == 1 && Items[0].Module == EDioramaModule::Mine && Items[0].bOilSand;
	Out.BoxB(W, 0.3, D, DioLayoutColor(bOilSand ? DioramaPalette::OilSand : DioramaPalette::Paving), CX, -0.3, CZ);
	Out.BoxB(W, 1.2, D, DioLayoutColor(DioramaPalette::GoldTop), CX, -1.5, CZ);
	Out.BoxB(W - 1.4, 1.4, D - 1.4, DioLayoutColor(DioramaPalette::GoldMid), CX, -2.9, CZ);
	Out.BoxB(W - 3.0, 1.2, D - 3.0, DioLayoutColor(DioramaPalette::GoldLow), CX, -4.1, CZ);
	if (bOilSand)
	{
		DioSandEdge(Out, FVector2D(X0 + 1.0, Z0), FVector2D(X1 - 1.0, Z0), FVector2D(0.0, 1.0), 0.7);
		DioSandEdge(Out, FVector2D(X1, Z0 + 1.0), FVector2D(X1, Z1 - 1.0), FVector2D(-1.0, 0.0), 0.6);
		DioSandEdge(Out, FVector2D(X1 - 1.0, Z1), FVector2D(X0 + 1.0, Z1), FVector2D(0.0, -1.0), 0.45);
		DioSandEdge(Out, FVector2D(X0, Z1 - 1.0), FVector2D(X0, Z0 + 1.0), FVector2D(1.0, 0.0), 0.6);
		return FBox2D(FVector2D(X0, Z0), FVector2D(X1, Z1));
	}

	const FColor HedgeColor = DioLayoutColor(DioramaPalette::Hedge);
	const double HedgeZ = PortItem ? PortItem->OffsetXZ.Y + kDioLayoutQuayFront : Z1;
	Out.BoxB(W, 0.45, 0.6, HedgeColor, CX, 0, Z0 + 0.3);
	Out.BoxB(0.6, 0.45, HedgeZ - Z0, HedgeColor, X0 + 0.3, 0, (Z0 + HedgeZ) * 0.5);
	Out.BoxB(0.6, 0.45, HedgeZ - Z0, HedgeColor, X1 - 0.3, 0, (Z0 + HedgeZ) * 0.5);
	if (!PortItem)
	{
		Out.BoxB(W, 0.45, 0.6, HedgeColor, CX, 0, Z1 - 0.3);
	}

	// 시안의 반투명 바닥 그림자 판은 뺀다 ― 큰 반투명 평면은 모바일(ES3.1)에서 그려지지 않는다.
	return FBox2D(FVector2D(X0, Z0), FVector2D(X1, Z1));
}
