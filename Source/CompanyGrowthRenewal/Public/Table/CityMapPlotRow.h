#pragma once

#include "CoreMinimal.h"
#include "Engine/DataTable.h"
#include "CityMapPlotRow.generated.h"

// 도시 지도 위 부지 1개 = DT 행 1개. RowName = PlotId(DT_CityPlot 과 같은 키).
USTRUCT(BlueprintType)
struct FCityMapPlotRow : public FTableRowBase
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadOnly)
	FText MapLabel;

	// 월드 XY 사각형(cm). 한 부지가 여러 조각이면 여러 개.
	UPROPERTY(EditAnywhere, BlueprintReadOnly)
	TArray<FBox2D> WorldRects;

	UPROPERTY(EditAnywhere, BlueprintReadOnly)
	int32 SortOrder = 0;
};
