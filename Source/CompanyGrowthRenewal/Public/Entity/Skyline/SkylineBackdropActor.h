#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "SkylineBackdropActor.generated.h"

class UInstancedStaticMeshComponent;
class UMaterialInstanceDynamic;
class UMaterialInterface;
class UStaticMesh;

/**
 * SkylineMap 배경 야경 도시. BuildingDataTable 의 Base/Body/Top 모듈을 시드 고정으로 둘러 쌓는다.
 * 안쪽 링은 낮게, 바깥 링은 카메라 궤도(최대 반지름) 밖에서 높게 — 카메라를 가리지 않는다.
 * 같은 메시·같은 외벽색은 ISM 하나로 묶어 그리기 호출을 메시 종류 수로 제한한다(동적 광원 0).
 */
UCLASS()
class COMPANYGROWTHRENEWAL_API ASkylineBackdropActor : public AActor
{
	GENERATED_BODY()

public:
	ASkylineBackdropActor();

	/** 다시 쌓는다(시드 고정이라 같은 결과). */
	UFUNCTION(BlueprintCallable, Category = "Skyline|Backdrop")
	void Rebuild();

	UFUNCTION(BlueprintPure, Category = "Skyline|Backdrop")
	int32 GetBuildingCount() const { return BuildingCount; }

protected:
	virtual void BeginPlay() override;

	UPROPERTY(EditAnywhere, Category = "Skyline|Backdrop")
	int32 Seed = 7;

	/** 후보 BuildingDataTable 행(기본 B1~B40). 비거나 쓸 행이 없으면 배경을 쌓지 않고 Warning. 탑에 쓰는 행은 Rebuild 에서 자동 제외. */
	UPROPERTY(EditAnywhere, Category = "Skyline|Backdrop")
	TArray<FName> BuildingRows;

	UPROPERTY(EditAnywhere, Category = "Skyline|Backdrop")
	int32 InnerCount = 30;

	UPROPERTY(EditAnywhere, Category = "Skyline|Backdrop")
	float InnerMinRadiusCm = 4600.0f;

	/** 카메라 최소 궤도(등반 15300cm)보다 안쪽. */
	UPROPERTY(EditAnywhere, Category = "Skyline|Backdrop")
	float InnerMaxRadiusCm = 12000.0f;

	UPROPERTY(EditAnywhere, Category = "Skyline|Backdrop")
	float InnerMinHeightCm = 900.0f;

	/** 탑 가까이(InnerNearRadiusCm 안)는 이만큼까지. */
	UPROPERTY(EditAnywhere, Category = "Skyline|Backdrop")
	float InnerNearMaxHeightCm = 3600.0f;

	UPROPERTY(EditAnywhere, Category = "Skyline|Backdrop")
	float InnerFarMaxHeightCm = 2600.0f;

	UPROPERTY(EditAnywhere, Category = "Skyline|Backdrop")
	float InnerNearRadiusCm = 7300.0f;

	UPROPERTY(EditAnywhere, Category = "Skyline|Backdrop")
	int32 OuterCount = 46;

	/** 카메라 최대 궤도(결과 26000cm) + 여유 밖. */
	UPROPERTY(EditAnywhere, Category = "Skyline|Backdrop")
	float OuterMinRadiusCm = 29000.0f;

	UPROPERTY(EditAnywhere, Category = "Skyline|Backdrop")
	float OuterMaxRadiusCm = 50000.0f;

	UPROPERTY(EditAnywhere, Category = "Skyline|Backdrop")
	float OuterMinHeightCm = 2700.0f;

	UPROPERTY(EditAnywhere, Category = "Skyline|Backdrop")
	float OuterMaxHeightCm = 14000.0f;

	/** 왕관 모듈이 이보다 길면(첨탑형) 평지붕 TopEmpty 를 쓴다. 메시 스케일 적용 후 cm. */
	UPROPERTY(EditAnywhere, Category = "Skyline|Backdrop")
	float MaxTopHeightCm = 1600.0f;

	/** 외벽 팔레트 — 메인맵 야경 톤(갈색·짙은 회색). 창문 불빛만 MID 로 바꾼다. */
	UPROPERTY(EditAnywhere, Category = "Skyline|Backdrop")
	TArray<TObjectPtr<UMaterialInterface>> FacadePalette;

	/** 창문 불빛 후보(선형) — 메인맵 자동 팔레트처럼 따뜻한 노랑·앰버 위주. */
	UPROPERTY(EditAnywhere, Category = "Skyline|Backdrop")
	TArray<FLinearColor> WindowColors;

	UPROPERTY(EditAnywhere, Category = "Skyline|Backdrop", meta = (ClampMin = "0", ClampMax = "1"))
	float WindowDensityMin = 0.2f;

	UPROPERTY(EditAnywhere, Category = "Skyline|Backdrop", meta = (ClampMin = "0", ClampMax = "1"))
	float WindowDensityMax = 0.45f;

private:
	UPROPERTY(VisibleAnywhere, Category = "Skyline")
	TObjectPtr<USceneComponent> Root;

	UPROPERTY(Transient)
	TArray<TObjectPtr<UInstancedStaticMeshComponent>> BatchISMs;

	UPROPERTY(Transient)
	TArray<TObjectPtr<UMaterialInstanceDynamic>> PaletteMIDs;

	/** 묶음 키 = 메시 · 팔레트 · 지붕 머티리얼(왕관 모듈만, 나머지는 nullptr). */
	using FBatchKey = TTuple<const UStaticMesh*, int32, const UMaterialInterface*>;
	TMap<FBatchKey, TObjectPtr<UInstancedStaticMeshComponent>> BatchByKey;
	int32 BuildingCount = 0;
	TArray<float> PaletteHeightSum;
	TArray<int32> PaletteHeightCount;

	struct FModuleSet
	{
		UStaticMesh* Base = nullptr;
		UStaticMesh* Body = nullptr;
		UStaticMesh* Top = nullptr;
		UMaterialInterface* Roof = nullptr;
		float Scale = 1.0f;
	};

	void ClearBatches();
	void BuildPaletteMIDs(FRandomStream& Stream);
	/** 같은 메시·팔레트·지붕 묶음. 처음 만들 때 RoofMaterial 을 슬롯 1 에 건다(왕관 모듈만 넘긴다). */
	UInstancedStaticMeshComponent* GetBatch(UStaticMesh* Mesh, int32 PaletteIndex, UMaterialInterface* RoofMaterial = nullptr);
	/** ES3.1 이면 팔레트 MID 에 메인맵 건물과 같은 모바일 보정(반사·베이크 AO)을 건다 — 배치 뒤 평균 높이로. */
	void ApplyMobileTuning();
	void PlaceRing(FRandomStream& Stream, const TArray<FModuleSet>& Sets, int32 Count, float MinRadius, float MaxRadius,
		bool bInner, TArray<FVector>& InOutPlaced);
	void AddBuilding(const FModuleSet& Set, const FVector2D& Location, float Yaw, float SizeJitter, float TargetHeight, int32 PaletteIndex);
};
