#pragma once

#include "CoreMinimal.h"
#include "Engine/DataAsset.h"
#include "CityMapConfig.generated.h"

class UTexture2D;

// 도시 지도(미니맵·큰 지도) 전역 튜닝값. 색은 linear 로 저장한다.
UCLASS(BlueprintType)
class COMPANYGROWTHRENEWAL_API UCityMapConfig : public UPrimaryDataAsset
{
	GENERATED_BODY()

public:
	UCityMapConfig();

	UPROPERTY(EditAnywhere, Category = "Map")
	TObjectPtr<UTexture2D> MapTexture;

	// 지도 텍스처가 덮는 월드 XY 범위(cm). 월드 +Y = 지도 오른쪽, 월드 -X = 지도 아래.
	UPROPERTY(EditAnywhere, Category = "Map")
	FBox2D WorldBounds;

	// 원본 SVG 1단위에 대응하는 월드 길이(cm). 그림 범위와 별개로 핀·선 크기를 유지한다.
	UPROPERTY(EditAnywhere, Category = "Map", meta = (ClampMin = "0.001"))
	float WorldUnitsPerMapUnit = 1.f / 0.0335f;

	UPROPERTY(EditAnywhere, Category = "Map")
	float GroundZ = 10910.f;

	UPROPERTY(EditAnywhere, Category = "Minimap")
	float MinimapViewWorldWidth = 32836.f;

	UPROPERTY(EditAnywhere, Category = "BigMap")
	FVector2D BigMapDefaultCenter = FVector2D(-21904.f, -51226.f);

	UPROPERTY(EditAnywhere, Category = "BigMap")
	float BigMapDefaultWorldWidth = 52239.f;

	UPROPERTY(EditAnywhere, Category = "BigMap")
	float BigMapMinWorldWidth = 15522.f;

	UPROPERTY(EditAnywhere, Category = "BigMap")
	float BigMapMaxWorldWidth = 216000.f;

	UPROPERTY(EditAnywhere, Category = "PlotColor")
	FLinearColor MineFill;

	UPROPERTY(EditAnywhere, Category = "PlotColor")
	FLinearColor MineLine;

	UPROPERTY(EditAnywhere, Category = "PlotColor")
	FLinearColor BuyFill;

	UPROPERTY(EditAnywhere, Category = "PlotColor")
	FLinearColor BuyLine;

	UPROPERTY(EditAnywhere, Category = "PlotColor")
	FLinearColor OccFill;

	UPROPERTY(EditAnywhere, Category = "PlotColor")
	FLinearColor OccLine;

	UPROPERTY(EditAnywhere, Category = "FactoryColor")
	FLinearColor FactoryFill;

	UPROPERTY(EditAnywhere, Category = "FactoryColor")
	FLinearColor FactoryLine;

	UPROPERTY(EditAnywhere, Category = "PinColor")
	FLinearColor PinNotAcquired;

	UPROPERTY(EditAnywhere, Category = "PinColor")
	FLinearColor PinMilking;

	UPROPERTY(EditAnywhere, Category = "PinColor")
	FLinearColor PinDepleted;
};
