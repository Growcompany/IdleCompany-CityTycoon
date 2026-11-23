#pragma once

#include "CoreMinimal.h"

struct FPlotPlacementRules
{
	// Plot geometry leaves one percent of the original full width beyond each outer edge.
	static double GetPlotCellSize(double PlotBaseCellSize)
	{
		return PlotBaseCellSize * 1.02;
	}

	static FVector ResolveInitialPlacementPosition(
		const FVector& CameraFocusPosition,
		const FVector& ProjectedGroundPosition,
		const FVector& FootprintCenterOffset)
	{
		// A raised camera focus sends the center ray behind the current area.
		// Search footprint centers at the focus XY while preserving the ground-plane Z.
		return FVector(
			CameraFocusPosition.X - FootprintCenterOffset.X,
			CameraFocusPosition.Y - FootprintCenterOffset.Y,
			ProjectedGroundPosition.Z);
	}

	static int32 FindNearestValidCandidateIndex(
		const FVector2D& DesiredPosition,
		TArrayView<const FVector2D> CandidatePositions,
		TArrayView<const uint8> CandidateValidity)
	{
		if (CandidatePositions.Num() != CandidateValidity.Num())
		{
			return INDEX_NONE;
		}

		int32 BestIndex = INDEX_NONE;
		double BestDistanceSq = TNumericLimits<double>::Max();
		for (int32 CandidateIndex = 0; CandidateIndex < CandidatePositions.Num(); ++CandidateIndex)
		{
			if (CandidateValidity[CandidateIndex] == 0)
			{
				continue;
			}

			const double DistanceSq = FVector2D::DistSquared(
				DesiredPosition,
				CandidatePositions[CandidateIndex]);
			if (DistanceSq < BestDistanceSq)
			{
				BestDistanceSq = DistanceSq;
				BestIndex = CandidateIndex;
			}
		}

		return BestIndex;
	}

	static bool HasCapacity(int32 CurrentBuildingCount, int32 BuildingCapacity, bool bExcludeMovingBuilding)
	{
		if (CurrentBuildingCount < 0 || BuildingCapacity <= 0)
		{
			return false;
		}

		const int32 EffectiveBuildingCount = FMath::Max(
			0,
			CurrentBuildingCount - (bExcludeMovingBuilding ? 1 : 0));
		return EffectiveBuildingCount < BuildingCapacity;
	}

	static bool CanFootprintFitPlot(
		int32 PlotCols,
		int32 PlotRows,
		int32 FootprintWidthCells,
		int32 FootprintDepthCells)
	{
		if (PlotCols <= 0 || PlotRows <= 0 || FootprintWidthCells <= 0 || FootprintDepthCells <= 0)
		{
			return false;
		}

		const bool bFitsCurrentOrientation =
			FootprintWidthCells <= PlotCols && FootprintDepthCells <= PlotRows;
		const bool bFitsRotatedOrientation =
			FootprintDepthCells <= PlotCols && FootprintWidthCells <= PlotRows;
		return bFitsCurrentOrientation || bFitsRotatedOrientation;
	}

	// 레벨에 손으로 배치한 부지: 박스 반경 → 격자 칸 수. 셀에 못 미치는 잔여는 버린다(건물이 부지를 삐져나오면 안 됨).
	// Tolerance = 박스 extent 가 float 왕복(스냅 → 직렬화 → 로드)에서 한 틱 모자라게 돌아와 칸이 통째로
	// 날아가는 걸 막는다. 셀의 0.1%라 "거의 한 칸"을 한 칸으로 올려주지는 않는다.
	// FVector/FVector2D 성분이 double 이라 double 로 받는다(float 로 받으면 호출마다 축소변환 경고).
	static FIntPoint DeriveGridFromHalfExtent(double HalfX, double HalfY, double CellSize)
	{
		if (HalfX <= 0.0 || HalfY <= 0.0 || CellSize <= 0.0)
		{
			return FIntPoint(0, 0);
		}

		const double Tolerance = CellSize * 0.001;
		return FIntPoint(
			FMath::FloorToInt((2.0 * HalfX + Tolerance) / CellSize),
			FMath::FloorToInt((2.0 * HalfY + Tolerance) / CellSize));
	}

	// 격자 칸 수 → 수용량. 한 축이라도 0칸이면 건물이 안 들어가므로 0.
	static int32 DeriveCapacityFromGrid(FIntPoint Grid)
	{
		if (Grid.X <= 0 || Grid.Y <= 0)
		{
			return 0;
		}
		return Grid.X * Grid.Y;
	}

	// 드래그한 박스 반경을 셀 배수로 내림 스냅. 잔여 여백이 남아 수용량이 한 칸씩 흔들리는 걸 없앤다.
	// 0칸으로 줄면 스냅하지 않는다(사용자가 막 놓은 기본 크기 박스를 0으로 만들어 버리면 안 됨).
	static FVector2D SnapHalfExtentToCells(double HalfX, double HalfY, double CellSize)
	{
		const FIntPoint Grid = DeriveGridFromHalfExtent(HalfX, HalfY, CellSize);
		if (Grid.X <= 0 || Grid.Y <= 0)
		{
			return FVector2D(HalfX, HalfY);
		}
		return FVector2D(Grid.X * CellSize * 0.5, Grid.Y * CellSize * 0.5);
	}

	static bool DoesCurrentOrientationFitWithinPlot(
		float PlotHalfX,
		float PlotHalfY,
		float FootprintHalfX,
		float FootprintHalfY)
	{
		if (PlotHalfX <= 0.f || PlotHalfY <= 0.f || FootprintHalfX <= 0.f || FootprintHalfY <= 0.f)
		{
			return false;
		}

		return FootprintHalfX <= PlotHalfX && FootprintHalfY <= PlotHalfY;
	}

	static bool IsRectangleCovered(const FBox2D& Rectangle, TConstArrayView<FBox2D> Regions)
	{
		if (!IsValidRegion(Rectangle) || Regions.IsEmpty())
		{
			return false;
		}

		TArray<double> XEdges = { Rectangle.Min.X, Rectangle.Max.X };
		for (const FBox2D& Region : Regions)
		{
			if (!IsValidRegion(Region))
			{
				return false;
			}
			if (Region.Min.X > Rectangle.Min.X && Region.Min.X < Rectangle.Max.X)
			{
				XEdges.Add(Region.Min.X);
			}
			if (Region.Max.X > Rectangle.Min.X && Region.Max.X < Rectangle.Max.X)
			{
				XEdges.Add(Region.Max.X);
			}
		}
		XEdges.Sort();

		// Between consecutive vertical edges, the active rectangles and their Y coverage are constant.
		for (int32 EdgeIndex = 1; EdgeIndex < XEdges.Num(); ++EdgeIndex)
		{
			if (XEdges[EdgeIndex] == XEdges[EdgeIndex - 1])
			{
				continue;
			}
			const double SampleX = XEdges[EdgeIndex - 1] + (XEdges[EdgeIndex] - XEdges[EdgeIndex - 1]) * 0.5;
			TArray<FVector2D> YIntervals;
			for (const FBox2D& Region : Regions)
			{
				if (Region.Min.X < SampleX && Region.Max.X > SampleX &&
					Region.Max.Y > Rectangle.Min.Y && Region.Min.Y < Rectangle.Max.Y)
				{
					YIntervals.Emplace(FMath::Max(Region.Min.Y, Rectangle.Min.Y),
						FMath::Min(Region.Max.Y, Rectangle.Max.Y));
				}
			}
			YIntervals.Sort([](const FVector2D& A, const FVector2D& B) { return A.X < B.X; });

			double CoveredThroughY = Rectangle.Min.Y;
			for (const FVector2D& Interval : YIntervals)
			{
				if (Interval.X > CoveredThroughY)
				{
					return false;
				}
				CoveredThroughY = FMath::Max(CoveredThroughY, Interval.Y);
				if (CoveredThroughY >= Rectangle.Max.Y)
				{
					break;
				}
			}
			if (CoveredThroughY < Rectangle.Max.Y)
			{
				return false;
			}
		}
		return true;
	}

	static bool FindNearestCoveredCenter(const FVector2D& DesiredCenter, const FVector2D& HalfExtent,
		TConstArrayView<FBox2D> Regions, FVector2D& OutCenter)
	{
		if (!FMath::IsFinite(DesiredCenter.X) || !FMath::IsFinite(DesiredCenter.Y) ||
			!FMath::IsFinite(HalfExtent.X) || !FMath::IsFinite(HalfExtent.Y) ||
			HalfExtent.X <= 0.0 || HalfExtent.Y <= 0.0 || Regions.IsEmpty())
		{
			return false;
		}
		FVector2D UnionMin = Regions[0].Min;
		FVector2D UnionMax = Regions[0].Max;
		for (const FBox2D& Region : Regions)
		{
			if (!IsValidRegion(Region))
			{
				return false;
			}
			UnionMin.X = FMath::Min(UnionMin.X, Region.Min.X);
			UnionMin.Y = FMath::Min(UnionMin.Y, Region.Min.Y);
			UnionMax.X = FMath::Max(UnionMax.X, Region.Max.X);
			UnionMax.Y = FMath::Max(UnionMax.Y, Region.Max.Y);
		}
		if (HalfExtent.X * 2.0 > UnionMax.X - UnionMin.X ||
			HalfExtent.Y * 2.0 > UnionMax.Y - UnionMin.Y)
		{
			return false;
		}

		auto MakeFootprint = [&HalfExtent](const FVector2D& Center)
		{
			return FBox2D(Center - HalfExtent, Center + HalfExtent);
		};
		if (IsRectangleCovered(MakeFootprint(DesiredCenter), Regions))
		{
			OutCenter = DesiredCenter;
			return true;
		}

		// A nearest feasible center lies on a translated region boundary on each constrained axis.
		TArray<double> CandidateX = { DesiredCenter.X };
		TArray<double> CandidateY = { DesiredCenter.Y };
		for (const FBox2D& Region : Regions)
		{
			CandidateX.AddUnique(Region.Min.X - HalfExtent.X);
			CandidateX.AddUnique(Region.Min.X + HalfExtent.X);
			CandidateX.AddUnique(Region.Max.X - HalfExtent.X);
			CandidateX.AddUnique(Region.Max.X + HalfExtent.X);
			CandidateY.AddUnique(Region.Min.Y - HalfExtent.Y);
			CandidateY.AddUnique(Region.Min.Y + HalfExtent.Y);
			CandidateY.AddUnique(Region.Max.Y - HalfExtent.Y);
			CandidateY.AddUnique(Region.Max.Y + HalfExtent.Y);
		}
		CandidateX.Sort([&DesiredCenter](double A, double B) { return FMath::Abs(A - DesiredCenter.X) < FMath::Abs(B - DesiredCenter.X); });
		CandidateY.Sort([&DesiredCenter](double A, double B) { return FMath::Abs(A - DesiredCenter.Y) < FMath::Abs(B - DesiredCenter.Y); });

		bool bFound = false;
		double BestDistanceSq = TNumericLimits<double>::Max();
		for (double X : CandidateX)
		{
			const double DeltaX = X - DesiredCenter.X;
			const double DistanceXSq = DeltaX * DeltaX;
			if (DistanceXSq >= BestDistanceSq)
			{
				break;
			}
			for (double Y : CandidateY)
			{
				const double DeltaY = Y - DesiredCenter.Y;
				const double DistanceSq = DistanceXSq + DeltaY * DeltaY;
				if (DistanceSq >= BestDistanceSq)
				{
					break;
				}
				const FVector2D Candidate(X, Y);
				if (IsRectangleCovered(MakeFootprint(Candidate), Regions))
				{
					OutCenter = Candidate;
					BestDistanceSq = DistanceSq;
					bFound = true;
				}
			}
		}
		return bFound;
	}

	static bool AreRegionsConnected(const FBox2D& A, const FBox2D& B)
	{
		if (!IsValidRegion(A) || !IsValidRegion(B))
		{
			return false;
		}
		constexpr double Tolerance = 0.01;
		const double OverlapX = FMath::Min(A.Max.X, B.Max.X) - FMath::Max(A.Min.X, B.Min.X);
		const double OverlapY = FMath::Min(A.Max.Y, B.Max.Y) - FMath::Max(A.Min.Y, B.Min.Y);
		return (OverlapX > Tolerance && OverlapY >= -Tolerance) ||
			(OverlapY > Tolerance && OverlapX >= -Tolerance);
	}

private:
	static bool IsValidRegion(const FBox2D& Region)
	{
		return FMath::IsFinite(Region.Min.X) && FMath::IsFinite(Region.Min.Y) &&
			FMath::IsFinite(Region.Max.X) && FMath::IsFinite(Region.Max.Y) &&
			Region.Min.X < Region.Max.X && Region.Min.Y < Region.Max.Y;
	}
};
