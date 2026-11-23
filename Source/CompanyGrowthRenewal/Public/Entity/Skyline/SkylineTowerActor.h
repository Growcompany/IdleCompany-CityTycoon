#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "Math/RandomStream.h"
#include "SkylineTowerActor.generated.h"

class UInstancedStaticMeshComponent;
class UMaterialInstanceDynamic;
class UMaterialInterface;
class UProceduralMeshComponent;
class UStaticMesh;
class UStaticMeshComponent;

/** 층 돌파 연출 누적 수치(100층 등반 누수·끊김 검수 로그용). */
struct FSkylineTowerFxStats
{
	int32 Bursts = 0;
	int32 SparksSpawned = 0;
	int32 SparksDropped = 0;
	int32 RingsSpawned = 0;
	int32 PeakSparks = 0;
	int32 PeakRings = 0;
	int32 AliveSparks = 0;
	int32 AliveRings = 0;
};

/**
 * 스카이라인 주인공 빌딩. DT_SkylineTower.BuildingRow 가 가리키는 BuildingDataTable 행의 몸통 메시를 층 수만큼 쌓는다.
 * 층별 불 = 같은 몸통 메시의 ISM 두 개(LitISM/DarkISM, 창문 MID 만 다름). 층을 깨면 인스턴스를 Dark → Lit 로 옮긴다.
 * 외형 톤 = 고급 빌딩: 무채색 강철·유리 외벽 + 은색 모서리 기둥, 업종 색은 10의 배수 층의 얇은 띠에만.
 * 화면은 판정 결과를 재생만 한다 — 이 액터는 불·링·카메라 높이를 보여 줄 뿐 판정하지 않는다.
 * 층 돌파 연출(B안) = 깬 층 판 XY 툭 튀기 + 네 면 불꽃 조각(색별 ISM 풀) + 수평으로 퍼지는 고리(절차 메시 풀). 생성·회수는 이 액터가 한다.
 */
UCLASS()
class COMPANYGROWTHRENEWAL_API ASkylineTowerActor : public AActor
{
	GENERATED_BODY()

public:
	ASkylineTowerActor();

	/** 탑 외형(메시·띠 색)을 바꾸고 불 켜진 층을 LitFloors 로 맞춘다. */
	UFUNCTION(BlueprintCallable, Category = "Skyline|Tower")
	void ApplyTower(FName TowerKey, int32 InLitFloors);

	/** Floor 까지 켠다. bFlash 면 그 층이 0.4초 밝아졌다 돌아온다. */
	UFUNCTION(BlueprintCallable, Category = "Skyline|Tower")
	void LightFloor(int32 Floor, bool bFlash);

	/** 번쩍임 없이 Floor 층까지 켜진 상태로 맞춘다(건너뛰기·탑 전환). 내려가는 것도 허용. */
	UFUNCTION(BlueprintCallable, Category = "Skyline|Tower")
	void LightUpTo(int32 Floor);

	/** 현재 층 링을 Floor 층 윗면에 둔다. 0 = 몸통 시작면, 최고 층 = 숨김. */
	UFUNCTION(BlueprintCallable, Category = "Skyline|Tower")
	void SetRingFloor(int32 Floor);

	/** Floor 층 한가운데의 월드 Z. */
	UFUNCTION(BlueprintPure, Category = "Skyline|Tower")
	float GetFloorWorldZ(int32 Floor) const;

	UFUNCTION(BlueprintPure, Category = "Skyline|Tower")
	int32 GetLitFloors() const { return LitFloors; }

	UFUNCTION(BlueprintPure, Category = "Skyline|Tower")
	int32 GetTotalFloors() const { return TotalFloors; }

	UFUNCTION(BlueprintPure, Category = "Skyline|Tower")
	FName GetTowerKey() const { return CurrentTowerKey; }

	/** 몸통 시작면(받침 윗면)의 월드 Z. */
	UFUNCTION(BlueprintPure, Category = "Skyline|Tower")
	float GetBodyBaseWorldZ() const;

	/** 꼭대기(왕관 끝)의 월드 Z. */
	UFUNCTION(BlueprintPure, Category = "Skyline|Tower")
	float GetTopWorldZ() const;

	/** 층 돌파 순간: 그 층 판 툭 튀기 + 불꽃 조각 + 고리(랜드마크는 금색·고리 2개). 모션 최소화면 아무것도 안 한다. */
	void PlayClearBurst(int32 Floor, bool bLandmark);

	/** 건너뛰기 — 남은 불꽃·고리·판 튀기를 즉시 지운다. */
	void ClearBurstFx();

	const FSkylineTowerFxStats& GetFxStats() const { return FxStats; }
	void ResetFxStats();

	/** 띠 색 계산(테스트·UI 공용): 업종 색을 은색 쪽으로 Lerp. 알파 0 = 미지정 → 은색. */
	static FLinearColor ResolveBandColor(const FLinearColor& IndustryColor, const FLinearColor& Silver, float SilverLerp);

protected:
	virtual void BeginPlay() override;
	virtual void Tick(float DeltaSeconds) override;

	// ===== 형태 노브 =====
	/** 1층 섹션 몸통 폭(cm). 몸통 메시 XY 를 이 폭에 맞춘다. */
	UPROPERTY(EditAnywhere, Category = "Skyline|Shape", meta = (ClampMin = "100"))
	float TowerWidthCm = 3000.0f;

	/** 한 층 높이(cm). 몸통 메시 Z 를 이 높이로 맞춘다. */
	UPROPERTY(EditAnywhere, Category = "Skyline|Shape", meta = (ClampMin = "10"))
	float FloorHeightCm = 220.0f;

	/** 10층 섹션마다 줄어드는 폭 비율(시안 4.7%). 0 = 셋백 없음. */
	UPROPERTY(EditAnywhere, Category = "Skyline|Shape", meta = (ClampMin = "0", ClampMax = "0.1"))
	float SetbackPerSection = 0.047f;

	/** 모서리 기둥 굵기 = 탑 폭 × 비율. */
	UPROPERTY(EditAnywhere, Category = "Skyline|Shape")
	float MullionWidthRatio = 0.024f;

	/** 모서리 기둥 중심이 몸통 모서리에서 바깥으로 나간 거리(cm). */
	UPROPERTY(EditAnywhere, Category = "Skyline|Shape")
	float MullionOutsetCm = 6.0f;

	/** 띠가 벽보다 한쪽으로 나오는 폭(cm) — 튀어나온 난간 금지, 수 cm. */
	UPROPERTY(EditAnywhere, Category = "Skyline|Shape", meta = (ClampMin = "0", ClampMax = "40"))
	float BandOverhangCm = 6.0f;

	/** 띠 두께 = 층 높이 × 비율. */
	UPROPERTY(EditAnywhere, Category = "Skyline|Shape")
	float BandThicknessRatio = 0.2f;

	UPROPERTY(EditAnywhere, Category = "Skyline|Shape")
	float BeaconScale = 1.8f;

	/** 왕관(Top 메시) 최소 높이(cm) — 원본이 납작하면 높이만 늘려 시안의 사각 왕관처럼 읽히게. */
	UPROPERTY(EditAnywhere, Category = "Skyline|Shape")
	float MinCrownHeightCm = 1100.0f;

	/** 왕관 위 은색 첨탑. 0 = 없음. */
	UPROPERTY(EditAnywhere, Category = "Skyline|Shape")
	float SpireHeightCm = 2600.0f;

	UPROPERTY(EditAnywhere, Category = "Skyline|Shape")
	float SpireWidthCm = 80.0f;

	// ===== 외벽·창문 =====
	/** 외벽 강철·유리 MI(마스터 수정 없이 MID 로만 색을 바꾼다). 비면 DT MainMaterial. */
	UPROPERTY(EditAnywhere, Category = "Skyline|Facade")
	TObjectPtr<UMaterialInterface> FacadeMaterial;

	UPROPERTY(EditAnywhere, Category = "Skyline|Facade")
	FLinearColor LitWallColor = FLinearColor(0.09f, 0.12f, 0.16f, 1.0f);

	UPROPERTY(EditAnywhere, Category = "Skyline|Facade")
	FLinearColor DarkWallColor = FLinearColor(0.0185f, 0.0262f, 0.0409f, 1.0f);

	UPROPERTY(EditAnywhere, Category = "Skyline|Facade")
	FLinearColor GlassColor = FLinearColor(0.035f, 0.045f, 0.06f, 1.0f);

	/** 켜진 층에서 불 꺼진 창 유리 — 시안의 #34404F 강철·유리 면이 창 사이로 읽히게. */
	UPROPERTY(EditAnywhere, Category = "Skyline|Facade")
	FLinearColor LitGlassColor = FLinearColor(0.07f, 0.095f, 0.13f, 1.0f);

	UPROPERTY(EditAnywhere, Category = "Skyline|Facade")
	FLinearColor FrameColor = FLinearColor(0.16f, 0.18f, 0.21f, 1.0f);

	/** 동적 광원 없이 실루엣을 읽히게 하는 외벽 자체 발광(머티리얼 Night_Wall_Glow). */
	UPROPERTY(EditAnywhere, Category = "Skyline|Facade")
	FLinearColor LitWallGlow = FLinearColor(0.10f, 0.12f, 0.16f, 0.0f);

	UPROPERTY(EditAnywhere, Category = "Skyline|Facade")
	FLinearColor DarkWallGlow = FLinearColor(0.035f, 0.042f, 0.058f, 0.0f);

	UPROPERTY(EditAnywhere, Category = "Skyline|Facade", meta = (ClampMin = "0", ClampMax = "1"))
	float LitWindowDensity = 0.6f;

	UPROPERTY(EditAnywhere, Category = "Skyline|Facade", meta = (ClampMin = "0", ClampMax = "1"))
	float DarkWindowDensity = 0.08f;

	/** 진행 표시 불빛 = 따뜻한 흰색. 업종 색을 섞지 않는다. */
	UPROPERTY(EditAnywhere, Category = "Skyline|Facade")
	FLinearColor LitWindowEmissive = FLinearColor(0.72f, 0.52f, 0.30f, 1.0f);

	/** ES3.1 용 켜진 창 색(ResolveWindowEmissiveColor 가 ×4 하므로 미리 낮추고 채도를 올려 흰색으로 뜨지 않게). */
	UPROPERTY(EditAnywhere, Category = "Skyline|Facade")
	FLinearColor MobileLitWindowEmissive = FLinearColor(0.36f, 0.21f, 0.08f, 1.0f);

	UPROPERTY(EditAnywhere, Category = "Skyline|Facade")
	FLinearColor DarkWindowEmissive = FLinearColor(0.09f, 0.11f, 0.17f, 1.0f);

	// ===== 금속(기둥·띠·왕관 테) =====
	UPROPERTY(EditAnywhere, Category = "Skyline|Metal")
	TObjectPtr<UMaterialInterface> MullionMaterial;

	UPROPERTY(EditAnywhere, Category = "Skyline|Metal")
	TObjectPtr<UMaterialInterface> SilverMaterial;

	/** 띠 베이스 MI — 탑마다 MID 로 Color/EmissiveColor 를 바꾼다. */
	UPROPERTY(EditAnywhere, Category = "Skyline|Metal")
	TObjectPtr<UMaterialInterface> BandMaterial;

	/** #B9C2CE (선형). 띠 색이 끌려가는 은색. */
	UPROPERTY(EditAnywhere, Category = "Skyline|Metal")
	FLinearColor BandSilver = FLinearColor(0.485f, 0.539f, 0.617f, 1.0f);

	UPROPERTY(EditAnywhere, Category = "Skyline|Metal", meta = (ClampMin = "0", ClampMax = "1"))
	float BandSilverLerp = 0.35f;

	UPROPERTY(EditAnywhere, Category = "Skyline|Metal", meta = (ClampMin = "0"))
	float BandEmissiveStrength = 0.3f;

	// ===== 링 =====
	/** 불투명 Unlit 발광(반투명 대형 면은 ES3.1 에서 안 그려진다). */
	UPROPERTY(EditAnywhere, Category = "Skyline|Ring")
	TObjectPtr<UMaterialInterface> RingMaterial;

	/** 선택 블루 #4A83DA (선형). */
	UPROPERTY(EditAnywhere, Category = "Skyline|Ring")
	FLinearColor RingColor = FLinearColor(0.0685f, 0.2232f, 0.7011f, 1.0f);

	UPROPERTY(EditAnywhere, Category = "Skyline|Ring", meta = (ClampMin = "0"))
	float RingIntensity = 6.0f;

	/** 0~1, 밝기가 오르내리는 폭. 맥동만(회전·스파크 없음). */
	UPROPERTY(EditAnywhere, Category = "Skyline|Ring", meta = (ClampMin = "0", ClampMax = "1"))
	float RingPulseAmount = 0.3f;

	UPROPERTY(EditAnywhere, Category = "Skyline|Ring", meta = (ClampMin = "0.1"))
	float RingPulsePeriodSec = 1.6f;

	/** 링 반지름 = 섹션 반대각 × 비율. */
	UPROPERTY(EditAnywhere, Category = "Skyline|Ring")
	float RingRadiusRatio = 1.06f;

	/** 링 높이 = 층 높이 × 비율. */
	UPROPERTY(EditAnywhere, Category = "Skyline|Ring")
	float RingHeightRatio = 0.4f;

	// ===== 번쩍임 =====
	UPROPERTY(EditAnywhere, Category = "Skyline|Flash", meta = (ClampMin = "0.05"))
	float FlashDurationSec = 0.4f;

	/** 정점에서 창문 발광 배율(1 = 켜진 층과 같음). 모바일 밝기 상한을 거치지 않고 곱한다. */
	UPROPERTY(EditAnywhere, Category = "Skyline|Flash", meta = (ClampMin = "1"))
	float FlashPeakBoost = 4.0f;

	/** 정점에서 외벽 자체 발광 배율 — 창 사이 벽까지 밝아져 층 전체가 한 번 빛난다. */
	UPROPERTY(EditAnywhere, Category = "Skyline|Flash", meta = (ClampMin = "0"))
	float FlashWallGlowBoost = 12.0f;

	// ===== 층 돌파 연출(시안 B: 단위 1 = 층 높이 0.62 → 220cm 기준 약 355cm) =====
	/** Unlit 더하기 MI(M_Skyline_Unlit + 블렌드 덮어쓰기) — 불꽃 조각·고리 공용, 색·세기만 MID 로. */
	UPROPERTY(EditAnywhere, Category = "Skyline|Burst")
	TObjectPtr<UMaterialInterface> BurstMaterial;

	/** 깬 층 몸통 XY 가 커졌다 돌아오는 최대 비율(시안 0.1). */
	UPROPERTY(EditAnywhere, Category = "Skyline|Burst", meta = (ClampMin = "0", ClampMax = "0.3"))
	float PopScaleAmount = 0.1f;

	/** 시안 pop 감소 4.2/s → 0.238초. */
	UPROPERTY(EditAnywhere, Category = "Skyline|Burst", meta = (ClampMin = "0.05"))
	float PopSeconds = 0.238f;

	UPROPERTY(EditAnywhere, Category = "Skyline|Burst", meta = (ClampMin = "0"))
	int32 SparkCount = 26;

	UPROPERTY(EditAnywhere, Category = "Skyline|Burst", meta = (ClampMin = "0"))
	int32 LandmarkSparkCount = 70;

	/** 조각 한 변(시안 0.22단위). */
	UPROPERTY(EditAnywhere, Category = "Skyline|Burst", meta = (ClampMin = "1"))
	float SparkSizeCm = 78.0f;

	/** 바깥 속도 × (0.6~1.6). 시안 6 / 9 단위/s. */
	UPROPERTY(EditAnywhere, Category = "Skyline|Burst")
	float SparkOutSpeedCm = 2130.0f;

	UPROPERTY(EditAnywhere, Category = "Skyline|Burst")
	float LandmarkSparkOutSpeedCm = 3195.0f;

	/** 위 속도 × (0.4~1.4). 시안 3.5 / 6 단위/s. */
	UPROPERTY(EditAnywhere, Category = "Skyline|Burst")
	float SparkUpSpeedCm = 1243.0f;

	UPROPERTY(EditAnywhere, Category = "Skyline|Burst")
	float LandmarkSparkUpSpeedCm = 2130.0f;

	/** 시안 16단위/s². */
	UPROPERTY(EditAnywhere, Category = "Skyline|Burst")
	float SparkGravityCm = 5680.0f;

	UPROPERTY(EditAnywhere, Category = "Skyline|Burst", meta = (ClampMin = "0.05"))
	float SparkLifeMin = 0.38f;

	UPROPERTY(EditAnywhere, Category = "Skyline|Burst", meta = (ClampMin = "0.05"))
	float SparkLifeMax = 0.58f;

	/** 더하기 발광 세기(블룸 문턱 3 위로 살짝). */
	UPROPERTY(EditAnywhere, Category = "Skyline|Burst", meta = (ClampMin = "0"))
	float SparkIntensity = 4.0f;

	/** 따뜻한 흰색 #FFF1D0 · 흰색 · 금색 #FFE39A · #FFD27A (선형). 세 번째 색 = 그 탑 업종 띠 색. */
	UPROPERTY(EditAnywhere, Category = "Skyline|Burst")
	FLinearColor SparkWarmWhite = FLinearColor(1.0f, 0.8796f, 0.6308f, 1.0f);

	UPROPERTY(EditAnywhere, Category = "Skyline|Burst")
	FLinearColor SparkGoldA = FLinearColor(1.0f, 0.7681f, 0.3290f, 1.0f);

	UPROPERTY(EditAnywhere, Category = "Skyline|Burst")
	FLinearColor SparkGoldB = FLinearColor(1.0f, 0.6445f, 0.1946f, 1.0f);

	/** 고리 안쪽 반지름 = 섹션 반폭 × 비율(시안 5.2 / 4.5, 랜드마크 6 / 4.5). 두께 = 안쪽 × 0.18. */
	UPROPERTY(EditAnywhere, Category = "Skyline|Burst")
	float BurstRingRadiusRatio = 1.156f;

	UPROPERTY(EditAnywhere, Category = "Skyline|Burst")
	float LandmarkBurstRingRadiusRatio = 1.333f;

	/** 수명 동안 커지는 배수 − 1(시안 0.6 → 1.6배, 랜드마크 0.9 → 1.9배). */
	UPROPERTY(EditAnywhere, Category = "Skyline|Burst")
	float BurstRingGrow = 0.6f;

	UPROPERTY(EditAnywhere, Category = "Skyline|Burst")
	float LandmarkBurstRingGrow = 0.9f;

	UPROPERTY(EditAnywhere, Category = "Skyline|Burst", meta = (ClampMin = "0.05"))
	float BurstRingSeconds = 0.32f;

	UPROPERTY(EditAnywhere, Category = "Skyline|Burst", meta = (ClampMin = "0.05"))
	float LandmarkBurstRingSeconds = 0.42f;

	UPROPERTY(EditAnywhere, Category = "Skyline|Burst", meta = (ClampMin = "0"))
	float BurstRingIntensity = 3.4f;

	// ===== 기본 형상 =====
	UPROPERTY(EditAnywhere, Category = "Skyline|Assets")
	TObjectPtr<UStaticMesh> CubeMesh;

	UPROPERTY(EditAnywhere, Category = "Skyline|Assets")
	TObjectPtr<UStaticMesh> SphereMesh;

	UPROPERTY(EditAnywhere, Category = "Skyline|Assets")
	TObjectPtr<UStaticMesh> CylinderMesh;

	UPROPERTY(EditAnywhere, Category = "Skyline|Assets")
	TObjectPtr<UMaterialInterface> BeaconMaterial;

private:
	UPROPERTY(VisibleAnywhere, Category = "Skyline")
	TObjectPtr<USceneComponent> Root;

	UPROPERTY(VisibleAnywhere, Category = "Skyline")
	TObjectPtr<UStaticMeshComponent> BaseMeshComp;

	UPROPERTY(VisibleAnywhere, Category = "Skyline")
	TObjectPtr<UInstancedStaticMeshComponent> LitISM;

	UPROPERTY(VisibleAnywhere, Category = "Skyline")
	TObjectPtr<UInstancedStaticMeshComponent> DarkISM;

	UPROPERTY(VisibleAnywhere, Category = "Skyline")
	TObjectPtr<UInstancedStaticMeshComponent> MullionISM;

	UPROPERTY(VisibleAnywhere, Category = "Skyline")
	TObjectPtr<UInstancedStaticMeshComponent> BandISM;

	UPROPERTY(VisibleAnywhere, Category = "Skyline")
	TObjectPtr<UStaticMeshComponent> TopMeshComp;

	UPROPERTY(VisibleAnywhere, Category = "Skyline")
	TObjectPtr<UStaticMeshComponent> CrownRimComp;

	UPROPERTY(VisibleAnywhere, Category = "Skyline")
	TObjectPtr<UStaticMeshComponent> SpireComp;

	UPROPERTY(VisibleAnywhere, Category = "Skyline")
	TObjectPtr<UInstancedStaticMeshComponent> BeaconISM;

	UPROPERTY(VisibleAnywhere, Category = "Skyline")
	TObjectPtr<UStaticMeshComponent> FlashMeshComp;

	UPROPERTY(VisibleAnywhere, Category = "Skyline")
	TObjectPtr<UProceduralMeshComponent> RingComp;

	UPROPERTY(Transient)
	TObjectPtr<UMaterialInstanceDynamic> LitMID;

	UPROPERTY(Transient)
	TObjectPtr<UMaterialInstanceDynamic> DarkMID;

	UPROPERTY(Transient)
	TObjectPtr<UMaterialInstanceDynamic> FlashMID;

	UPROPERTY(Transient)
	TObjectPtr<UMaterialInstanceDynamic> BandMID;

	UPROPERTY(Transient)
	TObjectPtr<UMaterialInstanceDynamic> RingMID;

	/** 불꽃 조각 색별 ISM(따뜻한 흰색·흰색·띠 색·금색 A·B) — 처음 터질 때 칸을 한 번 깔고 이후엔 트랜스폼만 쓴다. */
	UPROPERTY(VisibleAnywhere, Category = "Skyline")
	TArray<TObjectPtr<UInstancedStaticMeshComponent>> SparkISMs;

	UPROPERTY(Transient)
	TArray<TObjectPtr<UMaterialInstanceDynamic>> SparkMIDs;

	/** 퍼지는 고리 풀(×2 배속 연속 돌파 + 랜드마크 2개가 겹쳐도 모자라지 않게). */
	UPROPERTY(VisibleAnywhere, Category = "Skyline")
	TArray<TObjectPtr<UProceduralMeshComponent>> BurstRingComps;

	UPROPERTY(Transient)
	TArray<TObjectPtr<UMaterialInstanceDynamic>> BurstRingMIDs;

	FName CurrentTowerKey;
	int32 TotalFloors = 100;
	int32 LitFloors = 0;
	int32 RingFloor = 0;

	// 몸통 메시 원본 치수(스케일 전)
	FVector BodyCenterLocal = FVector::ZeroVector;
	FVector2D BodyHalfExtent = FVector2D(50.0f, 50.0f);
	float BodyMinZ = 0.0f;
	float BodyHeight = 100.0f;
	float XYScale = 1.0f;
	float ZScale = 1.0f;
	float BodyBaseLocalZ = 0.0f;
	float TopLocalZ = 0.0f;

	float FlashElapsed = -1.0f;
	int32 FlashFloor = 0;

	struct FSpark
	{
		FVector Pos = FVector::ZeroVector;
		FVector Vel = FVector::ZeroVector;
		float Life = 0.0f;
		int32 ColorIndex = 0;
		int32 SlotIndex = 0;
	};
	TArray<FSpark> Sparks;
	TArray<TArray<int32>> FreeSparkSlots;
	TArray<TArray<FTransform>> SparkSlotTransforms;
	TArray<bool> SparkISMDirty;
	TArray<int32> SparkDirtyHigh;
	bool bSparkPoolReady = false;

	struct FBurstRing
	{
		float Elapsed = -1.0f;
		float Life = 0.32f;
		float BaseScale = 1.0f;
		float Grow = 0.6f;
	};
	TArray<FBurstRing> BurstRings;
	bool bBurstRingsReady = false;

	int32 PopFloor = 0;
	bool bPopOnFlash = false;
	float PopElapsed = -1.0f;
	FLinearColor BandFxColor = FLinearColor::White;
	FRandomStream BurstRng = FRandomStream(0x5B1A);
	FSkylineTowerFxStats FxStats;

	float RingClock = 0.0f;
	float LastRingIntensity = -1.0f;
	bool bShapeBuilt = false;

	bool RebuildShape(FName TowerKey);
	/** 탑 행·메시를 못 찾았을 때 — 인스턴스·왕관·링을 전부 비운다. */
	void ClearShape();
	void RebuildFloorInstances();
	void BuildMullionsAndBands();
	void BuildCrown(UStaticMesh* TopMesh, UMaterialInterface* RoofMaterial);
	void BuildRingMesh();
	void BuildRingSection();
	void ApplyFacadeMaterials(UMaterialInterface* Facade);
	void ConfigureFacadeMID(UMaterialInstanceDynamic* MID, const FLinearColor& Wall, const FLinearColor& Glass,
		const FLinearColor& Glow, float Density, const FLinearColor& WindowEmissive) const;
	bool IsMobileES31() const;
	/** 켜진 층 창 발광(플랫폼 보정 끝난 값). */
	FLinearColor GetLitWindowEmissive() const;
	void ApplyBandColor(const FLinearColor& IndustryColor);
	FLinearColor ResolveWindowEmissive(const FLinearColor& Source) const;
	FTransform MakeFloorTransform(int32 Floor) const;
	FVector2D GetSectionHalfExtent(int32 Floor) const;
	void UpdateRingTransform();
	void SetFlashBrightness(float Alpha) const;
	void StartFlash(int32 Floor);
	void EnsureSparkPool();
	void EnsureBurstRings();
	void SpawnSparks(int32 Floor, bool bLandmark);
	void SpawnBurstRing(float LocalZ, float BaseScale, bool bLandmark);
	void TickBurst(float DeltaSeconds);
	/** 그 층(+ 번쩍임 판)의 XY 를 Scale 배로 — 1 이면 원래 트랜스폼으로 돌린다. */
	void ApplyFloorPop(int32 Floor, float Scale);
	void ReleaseSpark(int32 SparkIndex);
};
