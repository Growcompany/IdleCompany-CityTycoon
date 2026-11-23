#pragma once

#include "CoreMinimal.h"
#include "Manager/CityMapSubsystem.h"

enum class ECityMapPlotFilter : uint8
{
	All,
	Buyable,
	Mine
};

enum class ECityMapCompanyFilter : uint8
{
	All,
	Acquirable,
	Demolish
};

namespace CityMapListRules
{
	COMPANYGROWTHRENEWAL_API void FilterSortPlots(const TArray<FCityMapPlotView>& In, ECityMapPlotFilter Filter, TArray<int32>& OutIndices);
	COMPANYGROWTHRENEWAL_API void FilterSortCompanies(const TArray<FCityMapCompanyView>& In, ECityMapCompanyFilter Filter, TArray<int32>& OutIndices);
	COMPANYGROWTHRENEWAL_API int32 ResolveSelection(const TArray<int32>& Indices, int32 PrevIndex);
	COMPANYGROWTHRENEWAL_API int32 ResolvePlotSelection(const TArray<FCityMapPlotView>& Plots, const TArray<int32>& Indices, FName PlotId);
	COMPANYGROWTHRENEWAL_API int32 ResolveCompanySelection(const TArray<FCityMapCompanyView>& Companies, const TArray<int32>& Indices, int32 CompanyKey);
	COMPANYGROWTHRENEWAL_API FText GetPlotStateText(ECityMapPlotState State);
	COMPANYGROWTHRENEWAL_API FText GetCompanyStateText(const FCityMapCompanyView& Company);
	COMPANYGROWTHRENEWAL_API FText GetPlotNote(const FCityMapPlotView& Plot, int64 Money);
	COMPANYGROWTHRENEWAL_API FText GetCompanyNote(const FCityMapCompanyView& Company, int64 Money);
}

// The panel uses the same gate for a touch double-tap and its deferred camera callback.
struct FCityMapFlyGate
{
	bool TryBegin()
	{
		if (bFlyPending) return false;
		bFlyPending = true;
		return true;
	}

	bool Dispatch(TFunctionRef<bool()> Fly, TFunctionRef<void()> OnSuccess)
	{
		if (!bFlyPending) return false;
		bFlyPending = false;
		if (!Fly()) return false;
		OnSuccess();
		return true;
	}

	void Reset() { bFlyPending = false; }
	bool IsPending() const { return bFlyPending; }

private:
	bool bFlyPending = false;
};
