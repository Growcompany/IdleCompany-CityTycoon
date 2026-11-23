#pragma once

#include "Table/BuildingTraitTable.h"

namespace FirstTraitGachaRules
{
	inline void FilterPool(TArray<FBuildingTraitTableRow>& Candidates, int32 TotalPullsAllTime)
	{
		if (TotalPullsAllTime != 0) return;

		Candidates.RemoveAll([](const FBuildingTraitTableRow& Row)
		{
			return Row.TraitID.IsNone() || !(Row.BaseEffect > 0.0f)
				|| Row.RequiredType == EBuildingTraitRequirement::Manufacturing
				|| (Row.Category != EBuildingTraitCategory::Revenue
					&& Row.Category != EBuildingTraitCategory::Efficiency);
		});
	}
}
