#include "Global/CityMapRules.h"
#include "Entity/Factory/BrickFactory.h"
#include "Manager/CityCompanyDirector.h"
#include "Manager/CityMapSubsystem.h"

FCityMapFactoryView CityMapRules::MakeFactoryView(const ABrickFactory& Factory, const FText& Name)
{
	FCityMapFactoryView View;
	View.Name = Name;
	View.PlotId = Factory.GetOwningPlotId();
	const FTransform Frame = Factory.GetPlacementFootprintTransform(true);
	const FVector2D Half = Factory.GetPlacementFootprintHalfExtent(false, true);
	View.WorldCenter = FVector2D(Frame.GetLocation());
	for (const FVector2D LocalCorner : { FVector2D(-Half.X, -Half.Y), FVector2D(Half.X, -Half.Y),
		FVector2D(Half.X, Half.Y), FVector2D(-Half.X, Half.Y) })
	{
		View.WorldCorners.Add(FVector2D(Frame.TransformPositionNoScale(FVector(LocalCorner, 0.0))));
	}
	return View;
}

ECityMapPlotState CityMapRules::ClassifyPlot(bool bOwned, int32 UnclearedOccupants)
{
	if (bOwned) { return ECityMapPlotState::Mine; }
	return UnclearedOccupants == 0 ? ECityMapPlotState::Buyable : ECityMapPlotState::NeedsClearing;
}

bool CityMapRules::IsAffordable(int64 Price, int64 Money)
{
	return Price <= 0 || Money >= Price;
}

int32 CityMapRules::CountAffordableBuyable(const TArray<FCityMapPlotView>& Views, int64 Money)
{
	int32 Count = 0;
	for (const FCityMapPlotView& View : Views)
	{
		Count += View.State == ECityMapPlotState::Buyable && IsAffordable(View.Price, Money) ? 1 : 0;
	}
	return Count;
}

bool CityMapRules::ResolveAnchor(const TArray<FCitySkylineEntry>& Entries, int32 Key, FVector2D& OutWorldXY)
{
	OutWorldXY = FVector2D::ZeroVector;
	for (const FCitySkylineEntry& Entry : Entries)
	{
		if (Entry.BuildingKey == Key)
		{
			OutWorldXY = FVector2D(Entry.AnchorWorld.X, Entry.AnchorWorld.Y);
			return true;
		}
	}
	return false;
}
