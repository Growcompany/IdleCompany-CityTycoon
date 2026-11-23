// Fill out your copyright notice in the Description page of Project Settings.

#pragma once

#include "CoreMinimal.h"
#include "Subsystems/GameInstanceSubsystem.h"
#include "Data/WorldMapTypes.h"
#include "Enum/QualityGrade.h"
#include "WorldMapManager.generated.h"

/**
 * UWorldMapManager
 * 세계지도 완제품 창고 매니저 (GameInstanceSubsystem).
 *
 * 역할:
 *  - 완성품 인벤토리 (TMap<FIntPoint(CompanyType,ProjectIndex), int64>) ― 공장 수령이 넣고 판매·제품 입력이 뺀다
 *  - 완성품 수량·등급의 SaveLoad 연동(Serialize/Load)
 *  - 생산 진행은 하지 않는다 ― 채광은 MineManager, 공장 라인은 WorldFactoryManager 가 맡는다
 */
UCLASS()
class COMPANYGROWTHRENEWAL_API UWorldMapManager : public UGameInstanceSubsystem
{
	GENERATED_BODY()

public:
	// ────────────────────────────────────────────
	// Blueprint 바인딩용 Dynamic Multicast 델리게이트
	// ────────────────────────────────────────────
	DECLARE_DYNAMIC_MULTICAST_DELEGATE_TwoParams(FOnProductAdded, FIntPoint, ProductKey, int64, NewAmount);
	DECLARE_DYNAMIC_MULTICAST_DELEGATE_TwoParams(FOnProductConsumed, FIntPoint, ProductKey, int64, NewAmount);

	UPROPERTY(BlueprintAssignable, Category = "WorldMap|Events")
	FOnProductAdded OnProductAdded;

	UPROPERTY(BlueprintAssignable, Category = "WorldMap|Events")
	FOnProductConsumed OnProductConsumed;

	// ────────────────────────────────────────────
	// 완성품 인벤토리
	// ────────────────────────────────────────────
	UFUNCTION(BlueprintCallable, Category = "WorldMap|Product")
	void AddProduct(FIntPoint ProductKey, int64 Qty, EQualityGrade Grade, bool bShouldSave = true);

	UFUNCTION(BlueprintCallable, Category = "WorldMap|Product")
	bool ConsumeProduct(FIntPoint ProductKey, int64 Qty, bool bShouldSave = true);

	UFUNCTION(BlueprintPure, Category = "WorldMap|Product")
	int64 GetProductAmount(FIntPoint ProductKey) const;

	UFUNCTION(BlueprintPure, Category = "WorldMap|Product")
	EQualityGrade GetProductGrade(FIntPoint ProductKey) const;

	UFUNCTION(BlueprintPure, Category = "WorldMap|Product")
	TArray<FIntPoint> GetAllProductKeys() const;

	// 보유 완성품 전체를 Money로 환산한 값 (좌중 창고 가치 위젯에 사용)
	UFUNCTION(BlueprintPure, Category = "WorldMap|Product")
	int64 GetTotalWarehouseValue() const;

	// ────────────────────────────────────────────
	// Debug: 판매 모달 테스트용 랜덤 시드. 산업 1~6 x 프로젝트 1~5 조합 NumSlots개 + 랜덤 등급/수량.
	// 저장 X (디버그 호출). 인벤이 비어있을 때 모달 진입 시 자동 호출됨.
	// ────────────────────────────────────────────
	UFUNCTION(BlueprintCallable, Category = "WorldMap|Debug")
	void DebugSeedRandomProducts(int32 NumSlots = 24, int64 MinQty = 100, int64 MaxQty = 8000);

	// ────────────────────────────────────────────
	// SaveLoad 연동 (SaveLoadManager가 호출)
	// ────────────────────────────────────────────
	void SerializeForSave(TMap<FIntPoint, int64>& OutProducts, TMap<FIntPoint, uint8>& OutGrades) const;

	void LoadFromSave(const TMap<FIntPoint, int64>& InProducts, const TMap<FIntPoint, uint8>& InGrades);

private:
	UPROPERTY()
	TMap<FIntPoint, int64> ProductInventory;

	UPROPERTY()
	TMap<FIntPoint, EQualityGrade> ProductGrades;

	// SaveLoadManager 호출 (ItemInventoryManager와 동일 패턴)
	void SaveGameData();
};
