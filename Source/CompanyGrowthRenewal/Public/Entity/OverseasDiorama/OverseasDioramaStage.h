#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "Entity/OverseasDiorama/OverseasDioramaTypes.h"
#include "Enum/SoundCategory.h"
#include "OverseasDioramaStage.generated.h"

class FDioramaGeometry;
struct FDioramaCargoStack;
struct FDioramaPropDesc;
class UMaterialInstanceDynamic;
class UInstancedStaticMeshComponent;
class UStaticMeshComponent;
class UMaterialInterface;
class UNiagaraComponent;
class UNiagaraSystem;
class UAnimSequence;
class UAudioComponent;
class UPointLightComponent;
class UPrimitiveComponent;
class UProceduralMeshComponent;
class USceneCaptureComponent2D;
class USceneComponent;
class UStaticMesh;
class USkeletalMesh;
class USkeletalMeshComponent;
class UTextureRenderTarget2D;

// 라이브 카메라 자세 — 시안 공간(미터, Y 위) 기준.
struct COMPANYGROWTHRENEWAL_API FDioramaLiveCamera
{
	FVector TargetM = FVector::ZeroVector;
	double YawDeg = 14.0;
	double PitchDeg = 45.0;
	double DistM = 110.0;
};

/**
 * 해외 시설 디오라마의 격리 촬영 무대. 도시에서 멀리 스폰하고 ShowOnly 촬영으로 이 무대만 RT 에 담는다.
 * 정지 부품은 모듈별 절차 메시(색별 섹션)로 합치고, 움직이는 부품만 따로 컴포넌트를 둔다.
 * RT 알파는 반전(형상=0)이라 UI 는 M_GachaRevealRT 로 보정한다.
 */
UCLASS(NotPlaceable, Transient)
class COMPANYGROWTHRENEWAL_API AOverseasDioramaStage : public AActor
{
	GENERATED_BODY()

public:
	AOverseasDioramaStage();

	static constexpr double StillPixelsPerMeter = 5.8;
	static constexpr double StillHeightScale = 1.6;

	void BuildFor(const FOverseasDioramaSpec& Spec, bool bMiniature);
	const FOverseasDioramaSpec& GetBuiltSpec() const { return BuiltSpec; }
	bool IsBuiltMiniature() const { return bBuiltMiniature; }
	bool HasBuild() const { return bHasBuild; }

	void StartLive(UTextureRenderTarget2D* Target);
	// 매 프레임 촬영이 아직 한 번도 안 돈 첫 프레임(빈 RT)을 메우거나, 월드가 틱하지 않는 탐침에서 쓴다.
	void CaptureLiveFrameNow();
	void StopLive();
	bool IsLive() const { return bLive; }
	void SetProductionSpeedMultiplier(float Multiplier);
	float GetProductionSpeedMultiplier() const { return ProductionSpeedMultiplier; }
	void FocusModule(EDioramaModule Module, bool bInstant);
	void PlayIntro();
	void UpdatePortStock(int64 WarehouseQuantity);
	void PlayPortSale(int64 QuantitySold, int64 RemainingQuantity);
	bool IsPortSalePlaying() const { return bPortSaleActive; }

	// 지도 그림 1회 촬영. 렌더가 없는 실행(-nullrhi)이면 RT 없이 크기·피벗만 채운다.
	bool CaptureStill(UTextureRenderTarget2D*& InOutTarget, FDioramaStillInfo& OutInfo);

	FDioramaLiveCamera GetLiveCameraGoal() const { return Goal; }
	FDioramaLiveCamera GetLiveCameraCurrent() const { return Current; }
	int32 GetRigComponentCount() const { return Rigs.Num(); }
	const TArray<TObjectPtr<UProceduralMeshComponent>>& GetModuleMeshes() const { return ModuleMeshes; }
	UProceduralMeshComponent* GetTileMesh() const { return TileMesh; }
	FBox2D GetTileRectM() const { return TileRectM; }

	virtual void Tick(float DeltaSeconds) override;

protected:
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;

	UPROPERTY(VisibleAnywhere, Category = "Diorama") TObjectPtr<USceneComponent> StageRoot;
	// 진입 연출에서 솟아오르고, 지도 그림 촬영 동안 높이를 과장하는 대상.
	UPROPERTY(VisibleAnywhere, Category = "Diorama") TObjectPtr<USceneComponent> ContentRoot;
	UPROPERTY(VisibleAnywhere, Category = "Diorama") TObjectPtr<UProceduralMeshComponent> TileMesh;
	UPROPERTY(VisibleAnywhere, Category = "Diorama") TObjectPtr<USceneCaptureComponent2D> LiveCapture;
	UPROPERTY(VisibleAnywhere, Category = "Diorama") TObjectPtr<USceneCaptureComponent2D> StillCapture;

	UPROPERTY() TObjectPtr<UMaterialInterface> ToonMaterial;
	UPROPERTY() TObjectPtr<UMaterialInterface> MineStorageToonMaterial;
	UPROPERTY() TObjectPtr<UMaterialInterface> FactoryTruckToonMaterial;
	UPROPERTY() TObjectPtr<UStaticMesh> TruckMesh;
	UPROPERTY() TObjectPtr<UStaticMesh> ExcavatorTracksMesh;
	UPROPERTY() TObjectPtr<USkeletalMesh> ExcavatorUpperMesh;
	UPROPERTY() TObjectPtr<UAnimSequence> ExcavatorDigAnimation;
	UPROPERTY() TObjectPtr<UNiagaraSystem> MineDustSystem;
	UPROPERTY() TObjectPtr<UStaticMesh> CubeMesh;
	UPROPERTY() TObjectPtr<UStaticMesh> CargoContainerMesh;
	UPROPERTY() TObjectPtr<UStaticMesh> CargoShipMesh;
	UPROPERTY() TArray<TObjectPtr<UMaterialInterface>> CargoPaintMaterials;
	UPROPERTY() TArray<TObjectPtr<UStaticMesh>> IndustrialPropMeshes;
	UPROPERTY() TObjectPtr<USkeletalMesh> OilPumpMesh;
	UPROPERTY() TObjectPtr<UAnimSequence> OilPumpAnimation;
	UPROPERTY(VisibleAnywhere, Category = "Diorama") TObjectPtr<UPointLightComponent> OilKeyLight;
	UPROPERTY(VisibleAnywhere, Category = "Diorama") TObjectPtr<UPointLightComponent> OilFillLight;

private:
	struct FRigRuntime
	{
		uint8 Kind = 0;
		TWeakObjectPtr<USceneComponent> Component;
		TArray<TWeakObjectPtr<UPrimitiveComponent>> Packets;
		TWeakObjectPtr<UNiagaraComponent> DrillDust;
		float DrillDustTime = 0.f;
		bool bDrillDustStarted = false;
		TWeakObjectPtr<UProceduralMeshComponent> SoilLoad;
		FVector SoilLoadCenterBone = FVector::ZeroVector;
		FVector SoilLipBone = FVector::ZeroVector;
		FVector SoilWidthBone = FVector::XAxisVector;
		FVector SoilUpBone = FVector::ZAxisVector;
		TArray<TWeakObjectPtr<UProceduralMeshComponent>> SoilClods;
		TArray<FVector> SoilClodOrigins;
		TArray<double> SoilClodFloorZ;
		TArray<uint8> SoilClodEmitted;
		float SoilLastPosition = 0.f;
		FVector BaseLocation = FVector::ZeroVector;
		FVector PathStart = FVector::ZeroVector;
		FVector PathEnd = FVector::ZeroVector;
		FVector MeshBaseOffset = FVector::ZeroVector;
		double YawDeg = 0.0;
		float Speed = 0.f;
		float Amplitude = 0.f;
		float Period = 1.f;
		float Phase = 0.f;
		bool bActive = true;
	};
	struct FPortCargoRuntime
	{
		TWeakObjectPtr<UInstancedStaticMeshComponent> Mesh;
		FTransform Rest;
		FVector Base = FVector::ZeroVector;
		int32 Instance = INDEX_NONE;
		int32 Crane = INDEX_NONE;
		int32 Paint = 0;
		int32 Order = 0;
		bool bTaken = false;
	};
	struct FAdditionRuntime
	{
		TWeakObjectPtr<USceneComponent> Component;
		FVector RestScale = FVector::OneVector;
		FVector RestLocation = FVector::ZeroVector;
		float Elapsed = 0.f;
		bool bBurst = false;
	};
	struct FPortCraneRuntime
	{
		int32 RigIndex = INDEX_NONE;
		TWeakObjectPtr<UProceduralMeshComponent> Cable;
		TWeakObjectPtr<UProceduralMeshComponent> Spreader;
		int32 CargoIndex = INDEX_NONE;
		int32 Delivered = 0;
		float Time = 0.f;
		FVector From = FVector::ZeroVector;
		FVector Drop = FVector::ZeroVector;
		bool bDropped = false;
	};

	UPROPERTY() TArray<TObjectPtr<UProceduralMeshComponent>> ModuleMeshes;
	UPROPERTY() TArray<TObjectPtr<UPrimitiveComponent>> GeneratedComponents;
	UPROPERTY() TMap<uint32, TObjectPtr<UMaterialInstanceDynamic>> ColorMaterials;
	UPROPERTY() TMap<uint32, TObjectPtr<UMaterialInstanceDynamic>> PortColorMaterials;

	TArray<FRigRuntime> Rigs;
	TArray<FAdditionRuntime> Additions;
	TArray<FPortCargoRuntime> PortCargo;
	TArray<FPortCraneRuntime> PortCranes;
	TArray<TWeakObjectPtr<UInstancedStaticMeshComponent>> PortYardGroups;
	TArray<TWeakObjectPtr<UInstancedStaticMeshComponent>> PortDeckGroups;
	TWeakObjectPtr<USceneComponent> PortModule;
	TWeakObjectPtr<UStaticMeshComponent> PortShip;
	FVector PortShipDock = FVector::ZeroVector;
	float PortDepartureTime = -1.f;
	int64 DeferredPortSaleQuantity = 0;
	bool bPortSaleActive = false;
	bool bPortNeedsPickup = false;
	TArray<FVector2D> ModuleOffsetsM;
	TArray<FBox2D> ModuleRectsM;
	TArray<EDioramaModule> ModuleTypes;
	FOverseasDioramaSpec BuiltSpec;
	FBox2D TileRectM = FBox2D(ForceInit);
	bool bBuiltMiniature = false;
	bool bHasBuild = false;
	bool bLive = false;

	FDioramaLiveCamera Goal;
	FDioramaLiveCamera Current;
	FDioramaLiveCamera IntroFrom;
	EDioramaModule FocusedModule = EDioramaModule::Factory;
	FVector2D LiveFramingHalfTangents = FVector2D::ZeroVector;
	float IntroTime = -1.f;
	float AnimTime = 0.f;
	float ProductionAnimTime = 0.f;
	float ProductionSpeedMultiplier = 1.f;
	UPROPERTY(Transient) TObjectPtr<UAudioComponent> FactoryWorkAudio;
	UPROPERTY(Transient) TObjectPtr<UAudioComponent> MineDrillAudio;
	UPROPERTY(Transient) TObjectPtr<UAudioComponent> OilPumpAudio;

	void ClearGenerated();
	void AddIndustrialProps(USceneComponent* Parent, const TArray<FDioramaPropDesc>& Props);
	void AddPortCargo(USceneComponent* Parent, const TArray<FDioramaCargoStack>& Stacks,
		const FTransform& AttachmentTransform = FTransform::Identity, bool bYard = false);
	void RebuildPortYard(int64 Quantity);
	void BuildPortHoist(int32 RigIndex);
	void SetPortHoist(FPortCraneRuntime& Crane, const FVector& Trolley, double CableLength);
	void TickPortSale(float DeltaSeconds);
	void FinishPortSale();
	UMaterialInstanceDynamic* MaterialForColor(uint32 PackedColor, bool bPortSurface = false);
	UMaterialInstanceDynamic* MaterialForPort(UMaterialInterface* SourceMaterial);
	void CommitGeometry(UProceduralMeshComponent* Target, const FDioramaGeometry& Geometry);
	UProceduralMeshComponent* NewMeshComponent(USceneComponent* Parent, const FVector& RelativeLocation);
	void ConfigureCapture(USceneCaptureComponent2D* Capture) const;
	void ApplyLiveCamera(const FDioramaLiveCamera& Camera);
	void UpdateLiveFraming();
	void TickRigs(float DeltaSeconds);
	void RefreshMiningDust();
	void AddAdditionTarget(USceneComponent* Component, bool bBurst = false);
	void BuildAdditionBurst(USceneComponent* Parent, const FVector& Location);
	void TickAdditionFeedback(float DeltaSeconds);
	void ResetAdditionFeedback();
	void BuildExcavatorPayload(FRigRuntime& Rig, USkeletalMeshComponent* Upper);
	void TickExcavatorPayload(FRigRuntime& Rig, USkeletalMeshComponent* Upper);
	void SetPacketsHidden(bool bHide);
	FDioramaLiveCamera ComputeGoal(EDioramaModule Module) const;
	void RefreshProductionAudio();
	void StopProductionAudio();
	void SyncProductionLoop(TObjectPtr<UAudioComponent>& Audio, FName SoundID, bool bShouldPlay);
	UFUNCTION()
	void HandleAudioVolumeChanged(ESoundCategory Category, float NewVolume);
};
