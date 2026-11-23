// Fill out your copyright notice in the Description page of Project Settings.

#pragma once

#include "CoreMinimal.h"
#include "Engine/DataTable.h"
#include "Enum/ResourceType.h"
#include "Enum/CostCurveType.h"
#include "Manager/MineManager.h"
#include "MineUpgradeData.generated.h"

class UTexture2D;

/**
 * 세계지도 채광 강화 슬롯 정의 (DataTable Row)
 * 한 행 = 하나의 EMineUpgradeType = 하나의 슬롯.
 * RowName 은 enum 식별자와 일치 권장 (예: "MiningRate").
 *
 * 매니저(UMineManager)는 이 DT 만 조회해 효과/비용/상한을 산출.
 * 밸런스/표시명/아이콘 변경은 CSV reimport 만으로 완결되어야 함 (DT 단일 진실 원천).
 */
USTRUCT(BlueprintType)
struct FMineUpgradeDefinition : public FTableRowBase
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Upgrade")
	EMineUpgradeType UpgradeType = EMineUpgradeType::MiningRate;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Upgrade|Display")
	TSoftObjectPtr<UTexture2D> Icon;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Upgrade|Display")
	FText DisplayName;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Upgrade|Display")
	FText SubDescription;

	// 값 표시 단위 (예: "%", "개"). 빈 문자열이면 숫자만 표시.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Upgrade|Display")
	FString ValueUnit;

	// 정수 표시 여부 (true 면 소수점 생략).
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Upgrade|Display")
	bool bIsInteger = false;

	// 패널 내 슬롯 정렬 순서 (오름차순).
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Upgrade|Display")
	int32 SortOrder = 0;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Upgrade|Cost")
	EResourceType CostResourceType = EResourceType::Money;

	// 최대 레벨. 0 이면 무제한, 양수면 상한.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Upgrade|Balance")
	int32 MaxLevel = 0;

	// 레벨 0 기준값. (MiningStorage: 기본 창고 한도, MiningRate: 미사용)
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Upgrade|Balance")
	float BaseValue = 0.0f;

	// 레벨 1 마다 추가되는 양. (MiningRate: 속도 배율 증가분, MiningStorage: 창고 한도 증가 개수)
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Upgrade|Balance")
	float PerLevel = 0.0f;

	// 1 → 2 레벨 업그레이드 비용.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Upgrade|Cost")
	int64 BaseCost = 100;

	// 비용 곡선 형태. 창고 한도 = Power(완만 밴드), 나머지는 기존 Geometric.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Upgrade|Cost")
	ECostCurveType CostCurveType = ECostCurveType::Geometric;

	// Geometric 전용 — NextCost = BaseCost * pow(CostGrowthRate, CurrentLevel).
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Upgrade|Cost")
	float CostGrowthRate = 1.10f;

	// Power 전용 — NextCost = BaseCost * (1 + Level / CostLevelScale)^CostExponent. 완만 밴드 = 12 / 3
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Upgrade|Cost")
	float CostLevelScale = 12.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Upgrade|Cost")
	float CostExponent = 3.0f;

	// 해외 디오라마 외형 1·2·3단계가 시작되는 레벨. 비어 있으면 외형이 바뀌지 않는다(라인 증설은 실제 설비 수를 쓴다).
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Upgrade|Display")
	TArray<int32> AppearanceLevels;
};
