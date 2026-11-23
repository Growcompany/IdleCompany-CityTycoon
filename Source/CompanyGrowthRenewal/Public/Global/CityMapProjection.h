#pragma once

#include "CoreMinimal.h"

// 월드 XY(cm) <-> 지도 UV(0~1). u = 월드 +Y 방향(오른쪽), v = 월드 -X 방향(아래).
struct COMPANYGROWTHRENEWAL_API FCityMapProjection
{
	FBox2D WorldBounds;

	FVector2D WorldToUV(const FVector2D& WorldXY) const;
	FVector2D UVToWorld(const FVector2D& UV) const;

	// 축이 뒤집히므로 네 모서리를 변환한 뒤 min/max 로 다시 세운다.
	FBox2D WorldRectToUV(const FBox2D& R) const;
};
