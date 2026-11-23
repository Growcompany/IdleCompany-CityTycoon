#pragma once

#include "CoreMinimal.h"
#include "Enum/CompanyType.h"
#include "Enum/ResourceType.h"
#include "Engine/TimerHandle.h"
#include "Engine/EngineTypes.h"
#include "Manager/CityAcquisitionManager.h"
#include "Subsystems/WorldSubsystem.h"
#include "CityMapSubsystem.generated.h"

class UCityAcquisitionManager;
class UResourceItemManager;
class USaveLoadManager;
class USpawnManager;
class UEntityManager;
class ABrickFactory;

enum class ECityMapPlotState : uint8
{
	Mine,
	Buyable,
	NeedsClearing
};

struct FCityMapPlotView
{
	FName PlotId = NAME_None;
	FText Label;
	TArray<FBox2D> WorldRects;
	FVector2D WorldCenter = FVector2D::ZeroVector;
	ECityMapPlotState State = ECityMapPlotState::NeedsClearing;
	int64 Price = 0;
	int32 Capacity = 0;
	TArray<int32> OccupantKeys;
	int32 UnclearedCount = 0;
	int32 SortOrder = 0;
};

struct FCityMapCompanyView
{
	int32 Key = 0;
	FText Name;
	ECompanyType Industry = ECompanyType::None;
	int32 Tier = 0;
	int64 Cost = 0;
	EAcqState State = EAcqState::NotAcquired;
	bool bHasAnchor = false;
	FVector2D WorldXY = FVector2D::ZeroVector;
	FName PlotId = NAME_None;
	bool bCanAcquire = false;
};

struct FCityMapPlayerBuildingView
{
	int32 BuildingIndex = INDEX_NONE;
	FVector2D WorldXY = FVector2D::ZeroVector;
};

struct FCityMapFactoryView
{
	FText Name;
	FName PlotId = NAME_None;
	FVector2D WorldCenter = FVector2D::ZeroVector;
	TArray<FVector2D> WorldCorners;
};

DECLARE_MULTICAST_DELEGATE(FOnCityMapChanged);

UCLASS()
class COMPANYGROWTHRENEWAL_API UCityMapSubsystem : public UWorldSubsystem
{
	GENERATED_BODY()

public:
	virtual void OnWorldBeginPlay(UWorld& InWorld) override;
	virtual void Deinitialize() override;

	const TArray<FCityMapPlotView>& GetPlots() const;
	const TArray<FCityMapCompanyView>& GetCompanies() const;
	const TArray<FCityMapPlayerBuildingView>& GetPlayerBuildings() const;
	const FCityMapFactoryView* GetFactory() const;
	int32 GetBuyablePlotCount() const;
	int32 GetDemolishCount() const;
	bool IsActive() const;
	FOnCityMapChanged OnChanged;

	bool FlyToPlot(FName PlotId);
	bool FlyToCompany(int32 Key);
	void DebugVerifyParity(TArray<FString>& OutMismatches) const;

private:
	// 부지·회사·건물·공장 구성이 바뀌었다 ― 다음 틱에 원장 전체를 다시 읽는다
	void ScheduleRefresh();
	// 자금만 바뀌었다 ― 다음 틱에 자금에 걸린 값(살 수 있는 부지 수·인수 가능)만 다시 잰다
	void ScheduleMoneyRefresh();
	void QueueRefreshTick();
	void ProcessQueuedRefresh();
	void BindFactory();
	void HandleActorSpawned(AActor* Actor);
	UFUNCTION()
	void HandleFactoryEndPlay(AActor* Actor, EEndPlayReason::Type Reason);
	void RebuildSnapshot();
	void RefreshMoneyDependent();
	void HandleResourceChanged(EResourceType Type, int64 NewValue);
	void HandlePlotOwned(FName PlotId);
	void HandleCompanyChanged(int32 Key);
	void HandleGameDataLoaded();
	void HandleOfflineGainsApplied(float TotalGained, float OfflineSeconds);

	TArray<FCityMapPlotView> Plots;
	TArray<FCityMapCompanyView> Companies;
	TArray<FCityMapPlayerBuildingView> PlayerBuildings;
	TOptional<FCityMapFactoryView> Factory;
	int32 BuyablePlotCount = 0;
	int32 DemolishCount = 0;
	int64 MoneySnapshot = 0;
	bool bSnapshotActive = false;
	bool bRefreshQueued = false;
	bool bFullRefreshPending = false;
	bool bMoneyRefreshPending = false;
	FTimerHandle InitialRefreshHandle;
	FTimerHandle RefreshHandle;
	TWeakObjectPtr<UResourceItemManager> ResourceManager;
	TWeakObjectPtr<USpawnManager> SpawnManager;
	TWeakObjectPtr<UCityAcquisitionManager> AcquisitionManager;
	TWeakObjectPtr<USaveLoadManager> SaveManager;
	TWeakObjectPtr<UEntityManager> EntityManager;
	TWeakObjectPtr<ABrickFactory> FactoryActor;
	FDelegateHandle FactoryPlacementChangedHandle;
	FDelegateHandle ActorSpawnedHandle;
	FDelegateHandle ResourceChangedHandle;
	FDelegateHandle PlotOwnedHandle;
	FDelegateHandle CompanyProgressHandle;
	FDelegateHandle CompanyClearedHandle;
	FDelegateHandle GameDataLoadedHandle;
	FDelegateHandle OfflineGainsAppliedHandle;
	FDelegateHandle BuildingCountChangedHandle;
	FDelegateHandle BuildingPlacementCompletedHandle;
};
