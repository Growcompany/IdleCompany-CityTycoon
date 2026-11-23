#include "Entity/Skyline/SkylineTowerLayout.h"

float FSkylineTowerLayout::FloorZ(int32 Floor, float FloorHeightCm)
{
	return (static_cast<float>(Floor) - 0.5f) * FloorHeightCm;
}

float FSkylineTowerLayout::FloorBaseZ(int32 Floor, float FloorHeightCm)
{
	return static_cast<float>(Floor - 1) * FloorHeightCm;
}

int32 FSkylineTowerLayout::SectionIndex(int32 Floor)
{
	return FMath::Max(0, Floor - 1) / FloorsPerSection;
}

float FSkylineTowerLayout::SectionScale(int32 Floor, float SetbackPerSection)
{
	// 셋백이 커도 위 섹션이 뒤집히거나 0 폭이 되지 않게 하한을 둔다
	return FMath::Max(0.05f, 1.0f - SetbackPerSection * static_cast<float>(SectionIndex(Floor)));
}

bool FSkylineTowerLayout::IsBandFloor(int32 Floor)
{
	return Floor > 0 && Floor % FloorsPerSection == 0;
}

void FSkylineTowerLayout::SplitLit(int32 LitFloors, int32 TotalFloors, TArray<int32>& OutLit, TArray<int32>& OutDark)
{
	OutLit.Reset();
	OutDark.Reset();
	const int32 Total = FMath::Max(0, TotalFloors);
	const int32 Lit = FMath::Clamp(LitFloors, 0, Total);
	OutLit.Reserve(Lit);
	OutDark.Reserve(Total - Lit);
	for (int32 Index = 0; Index < Total; ++Index)
	{
		(Index < Lit ? OutLit : OutDark).Add(Index);
	}
}
