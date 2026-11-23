#include "Global/CityMapListRules.h"

namespace
{
	int32 PlotRank(ECityMapPlotState State)
	{
		switch (State)
		{
		case ECityMapPlotState::Buyable: return 0;
		case ECityMapPlotState::NeedsClearing: return 1;
		case ECityMapPlotState::Mine: return 2;
		}
		return 3;
	}

	int32 CompanyRank(const FCityMapCompanyView& Company)
	{
		switch (Company.State)
		{
		case EAcqState::Depleted: return 0;
		case EAcqState::Milking: return 1;
		case EAcqState::NotAcquired: return Company.bCanAcquire ? 2 : 3;
		case EAcqState::Cleared: return 4;
		}
		return 5;
	}
}

void CityMapListRules::FilterSortPlots(const TArray<FCityMapPlotView>& In, ECityMapPlotFilter Filter, TArray<int32>& OutIndices)
{
	OutIndices.Reset();
	for (int32 Index = 0; Index < In.Num(); ++Index)
	{
		if (Filter == ECityMapPlotFilter::Buyable && In[Index].State != ECityMapPlotState::Buyable) continue;
		if (Filter == ECityMapPlotFilter::Mine && In[Index].State != ECityMapPlotState::Mine) continue;
		OutIndices.Add(Index);
	}
	OutIndices.Sort([&In](int32 LeftIndex, int32 RightIndex)
	{
		const FCityMapPlotView& Left = In[LeftIndex];
		const FCityMapPlotView& Right = In[RightIndex];
		if (PlotRank(Left.State) != PlotRank(Right.State)) return PlotRank(Left.State) < PlotRank(Right.State);
		if (Left.Price != Right.Price) return Left.Price < Right.Price;
		if (Left.SortOrder != Right.SortOrder) return Left.SortOrder < Right.SortOrder;
		return Left.PlotId.LexicalLess(Right.PlotId);
	});
}

void CityMapListRules::FilterSortCompanies(const TArray<FCityMapCompanyView>& In, ECityMapCompanyFilter Filter, TArray<int32>& OutIndices)
{
	OutIndices.Reset();
	for (int32 Index = 0; Index < In.Num(); ++Index)
	{
		if (Filter == ECityMapCompanyFilter::Acquirable && !In[Index].bCanAcquire) continue;
		if (Filter == ECityMapCompanyFilter::Demolish && In[Index].State != EAcqState::Depleted) continue;
		OutIndices.Add(Index);
	}
	OutIndices.Sort([&In](int32 LeftIndex, int32 RightIndex)
	{
		const FCityMapCompanyView& Left = In[LeftIndex];
		const FCityMapCompanyView& Right = In[RightIndex];
		if (CompanyRank(Left) != CompanyRank(Right)) return CompanyRank(Left) < CompanyRank(Right);
		if (Left.Cost != Right.Cost) return Left.Cost < Right.Cost;
		return Left.Key < Right.Key;
	});
}

int32 CityMapListRules::ResolveSelection(const TArray<int32>& Indices, int32 PrevIndex)
{
	if (Indices.Contains(PrevIndex)) return PrevIndex;
	return Indices.IsEmpty() ? INDEX_NONE : Indices[0];
}

int32 CityMapListRules::ResolvePlotSelection(const TArray<FCityMapPlotView>& Plots, const TArray<int32>& Indices, FName PlotId)
{
	for (const int32 Index : Indices)
	{
		if (Plots.IsValidIndex(Index) && Plots[Index].PlotId == PlotId) return Index;
	}
	return Indices.IsEmpty() ? INDEX_NONE : Indices[0];
}

int32 CityMapListRules::ResolveCompanySelection(const TArray<FCityMapCompanyView>& Companies, const TArray<int32>& Indices, int32 CompanyKey)
{
	for (const int32 Index : Indices)
	{
		if (Companies.IsValidIndex(Index) && Companies[Index].Key == CompanyKey) return Index;
	}
	return Indices.IsEmpty() ? INDEX_NONE : Indices[0];
}

FText CityMapListRules::GetPlotStateText(ECityMapPlotState State)
{
	switch (State)
	{
	case ECityMapPlotState::Mine: return NSLOCTEXT("CityMap", "PlotMine", "내 부지");
	case ECityMapPlotState::Buyable: return NSLOCTEXT("CityMap", "PlotBuyable", "살 수 있음");
	case ECityMapPlotState::NeedsClearing: return NSLOCTEXT("CityMap", "PlotNeedsClearing", "회사 정리 필요");
	}
	return FText::GetEmpty();
}

FText CityMapListRules::GetCompanyStateText(const FCityMapCompanyView& Company)
{
	switch (Company.State)
	{
	case EAcqState::NotAcquired: return NSLOCTEXT("CityMap", "CompanyNotAcquired", "인수 전");
	case EAcqState::Milking: return NSLOCTEXT("CityMap", "CompanyMilking", "수익 받는 중");
	case EAcqState::Depleted: return NSLOCTEXT("CityMap", "CompanyDepleted", "철거 대기");
	case EAcqState::Cleared: return NSLOCTEXT("CityMap", "CompanyCleared", "정리 완료");
	}
	return FText::GetEmpty();
}

FText CityMapListRules::GetPlotNote(const FCityMapPlotView& Plot, int64 Money)
{
	switch (Plot.State)
	{
	case ECityMapPlotState::Mine:
		return NSLOCTEXT("CityMap", "PlotMineNote", "이미 가진 부지입니다. 건물을 지을 수 있습니다.");
	case ECityMapPlotState::Buyable:
		return Plot.Price > Money
			? NSLOCTEXT("CityMap", "PlotBuyableShortNote", "돈이 부족합니다. 입주 회사는 모두 정리되었습니다.")
			: NSLOCTEXT("CityMap", "PlotBuyableNote", "이 부지는 지금 바로 살 수 있습니다.");
	case ECityMapPlotState::NeedsClearing:
		return FText::Format(NSLOCTEXT("CityMap", "PlotNeedsClearingNote", "입주한 회사 {0}곳을 먼저 정리해야 살 수 있습니다."), FText::AsNumber(Plot.UnclearedCount));
	}
	return FText::GetEmpty();
}

FText CityMapListRules::GetCompanyNote(const FCityMapCompanyView& Company, int64 Money)
{
	switch (Company.State)
	{
	case EAcqState::NotAcquired:
		return Company.Cost > Money
			? NSLOCTEXT("CityMap", "CompanyShortNote", "돈이 부족합니다. 인수하면 이 회사가 번 돈을 나눠 받습니다.")
			: NSLOCTEXT("CityMap", "CompanyAvailableNote", "인수하면 이 회사가 번 돈을 나눠 받습니다.");
	case EAcqState::Milking:
		return NSLOCTEXT("CityMap", "CompanyMilkingNote", "수익을 받고 있습니다. 다 받으면 철거할 수 있습니다.");
	case EAcqState::Depleted:
		return NSLOCTEXT("CityMap", "CompanyDepletedNote", "수익을 다 받았습니다. 그 자리로 가서 철거하면 부지를 살 수 있습니다.");
	case EAcqState::Cleared:
		return NSLOCTEXT("CityMap", "CompanyClearedNote", "철거가 끝난 회사입니다.");
	}
	return FText::GetEmpty();
}
