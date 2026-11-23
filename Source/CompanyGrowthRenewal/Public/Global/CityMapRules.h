#pragma once

#include "CoreMinimal.h"

class ABrickFactory;
struct FCityMapFactoryView;
struct FCityMapPlotView;
struct FCitySkylineEntry;
enum class ECityMapPlotState : uint8;

namespace CityMapRules
{
	FCityMapFactoryView MakeFactoryView(const ABrickFactory& Factory, const FText& Name);
	ECityMapPlotState ClassifyPlot(bool bOwned, int32 UnclearedOccupants);
	bool IsAffordable(int64 Price, int64 Money);
	int32 CountAffordableBuyable(const TArray<FCityMapPlotView>& Views, int64 Money);
	bool ResolveAnchor(const TArray<FCitySkylineEntry>& Entries, int32 Key, FVector2D& OutWorldXY);
}
