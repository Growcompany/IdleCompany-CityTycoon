// Fill out your copyright notice in the Description page of Project Settings.

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "Office/DecorationTypes.h"
#include "DecorationActor.generated.h"

class UBoxComponent;
struct FDecorationCardTable;
struct FDecorationData;

/**
 * 모든 장식물의 베이스 클래스
 * 벽 장식, 바닥 장식, 가구 모두 이 클래스를 상속
 *
 * DecorationCardTableRowName 이 TableManagerSubsystem 의 DT_DecorationCardTable / DT_DecorationData 조회 키다.
 * 스폰하는 쪽(OfficeManager 복원·PlacementHandler 배치)이 조회 결과로 메시와 캐시 필드를 채운다.
 */
UCLASS()
class COMPANYGROWTHRENEWAL_API ADecorationActor : public AActor
{
	GENERATED_BODY()

public:
	ADecorationActor();

protected:
	virtual void BeginPlay() override;

public:
	// ========== 컴포넌트 ==========

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Decoration")
	USceneComponent* RootScene;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Decoration")
	UStaticMeshComponent* MeshComponent;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Decoration")
	UBoxComponent* BoxComponent;
	// ========== DataTable 참조 ==========

	// DecorationCardTable의 Row Name
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Decoration|DataTable")
	FName DecorationCardTableRowName;

	// ========== 캐시된 데이터 (런타임에 DataTable에서 로드) ==========

	// 장식물 카테고리 (캐시됨)
	UPROPERTY(BlueprintReadOnly, Category = "Decoration|Cached")
	EDecorationCategory Category;

	// 배치 가능한 표면 타입 (캐시됨)
	UPROPERTY(BlueprintReadOnly, Category = "Decoration|Cached")
	EDecorationSurface AllowedSurface;

public:
	// ========== 공개 함수 ==========

	/**
	 * 장식물 메시 설정
	 */
	UFUNCTION(BlueprintCallable, Category = "Decoration")
	void SetDecorationMesh(UStaticMesh* NewMesh);

	/**
	 * BoxComponent 크기 재계산 (메시 바운드에 맞게)
	 */
	void RecalcBoxExtent();

	bool IsFloorCovering() const { return Category == EDecorationCategory::Carpet; }
	// 카펫은 같은 바닥 덮개끼리만 배치 영역을 제한한다.
	bool BlocksPlacementWith(const AActor* OtherActor) const;
	FBox2D GetFloorFootprint(const FTransform& FloorTransform) const;

	/**
	 * 배치 가능한 표면 타입 가져오기
	 */
	UFUNCTION(BlueprintCallable, Category = "Decoration")
	EDecorationSurface GetAllowedSurface() const { return AllowedSurface; }

	/**
	 * 장식물 카테고리 가져오기
	 */
	UFUNCTION(BlueprintCallable, Category = "Decoration")
	EDecorationCategory GetCategory() const { return Category; }
};
