#include "Manager/CityMapSubsystem.h"
#include "Utils/CGTimerUtils.h"

#include "Core/CGGameInstance.h"
#include "Data/CityMapConfig.h"
#include "Entity/Building/BuildingBaseActor.h"
#include "Entity/Factory/BrickFactory.h"
#include "EngineUtils.h"
#include "Entity/Plot/CityPlotActor.h"
#include "Global/CityMapRules.h"
#include "Global/CityPlotRules.h"
#include "Manager/CityCompanyDirector.h"
#include "Manager/EntityManager.h"
#include "Manager/ResourceItemManager.h"
#include "Manager/SaveLoadManager.h"
#include "Manager/SpawnManager.h"
#include "Manager/TableManagerSubsystem.h"
#include "Player/PlayerCamera.h"
#include "Table/CityCompanyData.h"
#include "Table/CityMapPlotRow.h"
#include "Table/CityPlotData.h"
#include "TimerManager.h"
#include "Engine/World.h"
#include "GameFramework/PlayerController.h"

static_assert(CityPlotRules::bAuthoredPlotsBypassAdjacency,
	"If authored-plot adjacency is enabled, CityMapRules::ClassifyPlot must also check adjacency");

namespace
{
	bool SamePlot(const FCityMapPlotView& A, const FCityMapPlotView& B)
	{
		if (A.PlotId != B.PlotId || !A.Label.EqualTo(B.Label) || A.WorldCenter != B.WorldCenter ||
			A.State != B.State || A.Price != B.Price || A.Capacity != B.Capacity ||
			A.OccupantKeys != B.OccupantKeys || A.UnclearedCount != B.UnclearedCount ||
			A.SortOrder != B.SortOrder || A.WorldRects.Num() != B.WorldRects.Num())
		{
			return false;
		}
		for (int32 Index = 0; Index < A.WorldRects.Num(); ++Index)
		{
			if (A.WorldRects[Index].Min != B.WorldRects[Index].Min ||
				A.WorldRects[Index].Max != B.WorldRects[Index].Max)
			{
				return false;
			}
		}
		return true;
	}

	bool SameCompany(const FCityMapCompanyView& A, const FCityMapCompanyView& B)
	{
		return A.Key == B.Key && A.Name.EqualTo(B.Name) && A.Industry == B.Industry &&
			A.Tier == B.Tier && A.Cost == B.Cost && A.State == B.State &&
			A.bHasAnchor == B.bHasAnchor && A.WorldXY == B.WorldXY && A.PlotId == B.PlotId &&
			A.bCanAcquire == B.bCanAcquire;
	}

	bool SamePlayerBuilding(const FCityMapPlayerBuildingView& A, const FCityMapPlayerBuildingView& B)
	{
		return A.BuildingIndex == B.BuildingIndex && A.WorldXY == B.WorldXY;
	}

	bool SameFactory(const FCityMapFactoryView& A, const FCityMapFactoryView& B)
	{
		return A.Name.EqualTo(B.Name) && A.PlotId == B.PlotId && A.WorldCenter == B.WorldCenter &&
			A.WorldCorners == B.WorldCorners;
	}

	FVector2D RectUnionCenter(const TArray<FBox2D>& Rects)
	{
		if (Rects.IsEmpty()) { return FVector2D::ZeroVector; }
		FVector2D MinXY = Rects[0].Min;
		FVector2D MaxXY = Rects[0].Max;
		for (const FBox2D& Rect : Rects)
		{
			MinXY.X = FMath::Min(MinXY.X, Rect.Min.X);
			MinXY.Y = FMath::Min(MinXY.Y, Rect.Min.Y);
			MaxXY.X = FMath::Max(MaxXY.X, Rect.Max.X);
			MaxXY.Y = FMath::Max(MaxXY.Y, Rect.Max.Y);
		}
		return (MinXY + MaxXY) * 0.5;
	}
}

void UCityMapSubsystem::OnWorldBeginPlay(UWorld& InWorld)
{
	Super::OnWorldBeginPlay(InWorld);
	if (!InWorld.GetMapName().EndsWith(TEXT("MainMap_City"))) { return; }
	UCGGameInstance* GameInstance = Cast<UCGGameInstance>(InWorld.GetGameInstance());
	if (!GameInstance) { return; }

	ResourceManager = GameInstance->GetSubsystem<UResourceItemManager>();
	SaveManager = GameInstance->GetSubsystem<USaveLoadManager>();
	SpawnManager = InWorld.GetSubsystem<USpawnManager>();
	AcquisitionManager = InWorld.GetSubsystem<UCityAcquisitionManager>();
	EntityManager = InWorld.GetSubsystem<UEntityManager>();
	if (UResourceItemManager* Manager = ResourceManager.Get())
	{
		ResourceChangedHandle = Manager->OnResourceChanged.AddUObject(this, &UCityMapSubsystem::HandleResourceChanged);
	}
	if (USpawnManager* Manager = SpawnManager.Get())
	{
		PlotOwnedHandle = Manager->OnPlotOwned.AddUObject(this, &UCityMapSubsystem::HandlePlotOwned);
	}
	if (UCityAcquisitionManager* Manager = AcquisitionManager.Get())
	{
		CompanyProgressHandle = Manager->OnCompanyProgressChanged.AddUObject(this, &UCityMapSubsystem::HandleCompanyChanged);
		CompanyClearedHandle = Manager->OnCompanyCleared.AddUObject(this, &UCityMapSubsystem::HandleCompanyChanged);
	}
	if (USaveLoadManager* Manager = SaveManager.Get())
	{
		GameDataLoadedHandle = Manager->OnGameDataLoaded.AddUObject(this, &UCityMapSubsystem::HandleGameDataLoaded);
		OfflineGainsAppliedHandle = Manager->OnOfflineGainsApplied.AddUObject(this, &UCityMapSubsystem::HandleOfflineGainsApplied);
	}
	if (UEntityManager* Manager = EntityManager.Get())
	{
		BuildingCountChangedHandle = Manager->OnBuildingCountChanged.AddUObject(this, &UCityMapSubsystem::ScheduleRefresh);
		BuildingPlacementCompletedHandle = Manager->OnBuildingPlacementCompleted.AddUObject(this, &UCityMapSubsystem::ScheduleRefresh);
	}
	ActorSpawnedHandle = InWorld.AddOnActorSpawnedHandler(
		FOnActorSpawned::FDelegate::CreateUObject(this, &UCityMapSubsystem::HandleActorSpawned));
	// Director 매핑과 인수 상태 복원이 완료된 뒤 최초 원장 전체를 읽는다.
	InWorld.GetTimerManager().SetTimer(InitialRefreshHandle, this, &UCityMapSubsystem::RebuildSnapshot, 0.5f, false);
}

void UCityMapSubsystem::Deinitialize()
{
	if (UWorld* CurrentWorld = GetWorld())
	{
		CurrentWorld->RemoveOnActorSpawnedHandler(ActorSpawnedHandle);
		if (FTimerManager* Timers = CGTimer::GetLive(CurrentWorld))
		{
			Timers->ClearTimer(InitialRefreshHandle);
			Timers->ClearTimer(RefreshHandle);
		}
	}
	if (UResourceItemManager* Manager = ResourceManager.Get()) { Manager->OnResourceChanged.Remove(ResourceChangedHandle); }
	if (USpawnManager* Manager = SpawnManager.Get()) { Manager->OnPlotOwned.Remove(PlotOwnedHandle); }
	if (UCityAcquisitionManager* Manager = AcquisitionManager.Get())
	{
		Manager->OnCompanyProgressChanged.Remove(CompanyProgressHandle);
		Manager->OnCompanyCleared.Remove(CompanyClearedHandle);
	}
	if (USaveLoadManager* Manager = SaveManager.Get())
	{
		Manager->OnGameDataLoaded.Remove(GameDataLoadedHandle);
		Manager->OnOfflineGainsApplied.Remove(OfflineGainsAppliedHandle);
	}
	if (UEntityManager* Manager = EntityManager.Get())
	{
		Manager->OnBuildingCountChanged.Remove(BuildingCountChangedHandle);
		Manager->OnBuildingPlacementCompleted.Remove(BuildingPlacementCompletedHandle);
	}
	if (ABrickFactory* CurrentFactory = FactoryActor.Get())
	{
		CurrentFactory->OnPlacementChanged.Remove(FactoryPlacementChangedHandle);
		CurrentFactory->OnEndPlay.RemoveDynamic(this, &UCityMapSubsystem::HandleFactoryEndPlay);
	}
	FactoryActor.Reset();
	ResourceManager.Reset();
	SpawnManager.Reset();
	AcquisitionManager.Reset();
	SaveManager.Reset();
	EntityManager.Reset();
	Super::Deinitialize();
}

bool UCityMapSubsystem::IsActive() const
{
	const UWorld* CurrentWorld = GetWorld();
	const UCGGameInstance* GameInstance = CurrentWorld ? Cast<UCGGameInstance>(CurrentWorld->GetGameInstance()) : nullptr;
	return bSnapshotActive && CurrentWorld && CurrentWorld->GetMapName().EndsWith(TEXT("MainMap_City")) &&
		GameInstance && !GameInstance->IsVisitMode();
}

const TArray<FCityMapPlotView>& UCityMapSubsystem::GetPlots() const
{
	static const TArray<FCityMapPlotView> Empty;
	return IsActive() ? Plots : Empty;
}

const TArray<FCityMapCompanyView>& UCityMapSubsystem::GetCompanies() const
{
	static const TArray<FCityMapCompanyView> Empty;
	return IsActive() ? Companies : Empty;
}

const TArray<FCityMapPlayerBuildingView>& UCityMapSubsystem::GetPlayerBuildings() const
{
	static const TArray<FCityMapPlayerBuildingView> Empty;
	return IsActive() ? PlayerBuildings : Empty;
}

const FCityMapFactoryView* UCityMapSubsystem::GetFactory() const
{
	return IsActive() && Factory.IsSet() ? &Factory.GetValue() : nullptr;
}

void UCityMapSubsystem::BindFactory()
{
	if (FactoryActor.IsValid()) return;
	for (TActorIterator<ABrickFactory> It(GetWorld()); It; ++It)
	{
		if (!IsValid(*It) || !It->HasActorBegunPlay()) continue;
		FactoryActor = *It;
		FactoryPlacementChangedHandle = It->OnPlacementChanged.AddUObject(this, &UCityMapSubsystem::ScheduleRefresh);
		It->OnEndPlay.AddUniqueDynamic(this, &UCityMapSubsystem::HandleFactoryEndPlay);
		break;
	}
}

void UCityMapSubsystem::HandleActorSpawned(AActor* Actor)
{
	if (Actor && Actor->IsA<ABrickFactory>()) ScheduleRefresh();
}

void UCityMapSubsystem::HandleFactoryEndPlay(AActor* Actor, EEndPlayReason::Type Reason)
{
	if (ABrickFactory* EndingFactory = Cast<ABrickFactory>(Actor))
	{
		EndingFactory->OnPlacementChanged.Remove(FactoryPlacementChangedHandle);
		EndingFactory->OnEndPlay.RemoveDynamic(this, &UCityMapSubsystem::HandleFactoryEndPlay);
	}
	FactoryActor.Reset();
	ScheduleRefresh();
}

int32 UCityMapSubsystem::GetBuyablePlotCount() const { return IsActive() ? BuyablePlotCount : 0; }
int32 UCityMapSubsystem::GetDemolishCount() const { return IsActive() ? DemolishCount : 0; }

void UCityMapSubsystem::HandleResourceChanged(EResourceType Type, int64)
{
	// 운영 수익으로 자금은 초마다 바뀐다 ― 원장 전체가 아니라 자금에 걸린 값만 다시 잰다
	if (Type == EResourceType::Money) { ScheduleMoneyRefresh(); }
}
void UCityMapSubsystem::HandlePlotOwned(FName) { ScheduleRefresh(); }
void UCityMapSubsystem::HandleCompanyChanged(int32) { ScheduleRefresh(); }
void UCityMapSubsystem::HandleGameDataLoaded() { ScheduleRefresh(); }
void UCityMapSubsystem::HandleOfflineGainsApplied(float, float) { ScheduleRefresh(); }

void UCityMapSubsystem::ScheduleRefresh()
{
	bFullRefreshPending = true;
	QueueRefreshTick();
}

void UCityMapSubsystem::ScheduleMoneyRefresh()
{
	bMoneyRefreshPending = true;
	QueueRefreshTick();
}

void UCityMapSubsystem::QueueRefreshTick()
{
	UWorld* CurrentWorld = GetWorld();
	if (CurrentWorld && !bRefreshQueued)
	{
		bRefreshQueued = true;
		RefreshHandle = CurrentWorld->GetTimerManager().SetTimerForNextTick(
			FTimerDelegate::CreateUObject(this, &UCityMapSubsystem::ProcessQueuedRefresh));
	}
}

void UCityMapSubsystem::ProcessQueuedRefresh()
{
	bRefreshQueued = false;
	// 같은 틱에 둘 다 쌓였으면 전체 갱신이 자금 값까지 함께 다시 잰다
	if (bFullRefreshPending)
	{
		RebuildSnapshot();
	}
	else if (bMoneyRefreshPending)
	{
		RefreshMoneyDependent();
	}
}

void UCityMapSubsystem::RefreshMoneyDependent()
{
	bMoneyRefreshPending = false;
	UCityAcquisitionManager* Acquisitions = AcquisitionManager.Get();
	const UResourceItemManager* Resources = ResourceManager.Get();
	// 원장이 아직 서지 않았으면 자금 변화가 첫 구성을 대신 시도한다(전체 갱신과 같은 판정)
	if (!bSnapshotActive || !Acquisitions || !Resources)
	{
		RebuildSnapshot();
		return;
	}
	// 인수는 자체 알림 없이 자금 차감만 알린다 ― 회사 상태가 바뀌었으면 원장 전체를 다시 읽는다
	for (const FCityMapCompanyView& View : Companies)
	{
		if (Acquisitions->GetState(View.Key) != View.State)
		{
			RebuildSnapshot();
			return;
		}
	}
	const int64 NewMoney = Resources->GetResourceAmount(EResourceType::Money);
	bool bChanged = NewMoney != MoneySnapshot;
	MoneySnapshot = NewMoney;
	const int32 NewBuyableCount = CityMapRules::CountAffordableBuyable(Plots, NewMoney);
	bChanged |= NewBuyableCount != BuyablePlotCount;
	BuyablePlotCount = NewBuyableCount;
	for (FCityMapCompanyView& View : Companies)
	{
		const bool bCanAcquire = Acquisitions->CanAcquire(View.Key);
		bChanged |= bCanAcquire != View.bCanAcquire;
		View.bCanAcquire = bCanAcquire;
	}
	if (bChanged) { OnChanged.Broadcast(); }
}

void UCityMapSubsystem::RebuildSnapshot()
{
	bFullRefreshPending = false;
	bMoneyRefreshPending = false;
	UWorld* CurrentWorld = GetWorld();
	UCGGameInstance* GameInstance = CurrentWorld ? Cast<UCGGameInstance>(CurrentWorld->GetGameInstance()) : nullptr;
	UTableManagerSubsystem* Tables = GameInstance ? GameInstance->GetSubsystem<UTableManagerSubsystem>() : nullptr;
	USpawnManager* Spawns = SpawnManager.Get();
	UCityAcquisitionManager* Acquisitions = AcquisitionManager.Get();
	UResourceItemManager* Resources = ResourceManager.Get();
	const UCityCompanyDirector* Director = CurrentWorld ? CurrentWorld->GetSubsystem<UCityCompanyDirector>() : nullptr;
	TArray<FCityMapPlotView> NewPlots;
	TArray<FCityMapCompanyView> NewCompanies;
	TArray<FCityMapPlayerBuildingView> NewPlayerBuildings;
	TOptional<FCityMapFactoryView> NewFactory;
	int32 NewBuyableCount = 0;
	int32 NewDemolishCount = 0;
	bool bNewActive = false;

	if (CurrentWorld && CurrentWorld->GetMapName().EndsWith(TEXT("MainMap_City")) &&
		GameInstance && !GameInstance->IsVisitMode() && Tables &&
		Spawns && Acquisitions && Resources)
	{
		TArray<FName> PlotIds;
		Tables->GetAllCityMapPlotIds(PlotIds);
		TArray<FName> OwnedIds;
		Spawns->GatherOwnedPlotIds(OwnedIds);
		TSet<FName> OwnedSet;
		for (const FName OwnedId : OwnedIds) { OwnedSet.Add(OwnedId); }
		TSet<int32> CompanyKeySet;
		TMap<int32, FName> CompanyPlotIds;
		bNewActive = !PlotIds.IsEmpty();
		for (const FName PlotId : PlotIds)
		{
			const FCityMapPlotRow* MapRow = Tables->GetCityMapPlot(PlotId);
			bool bHasPlotData = false;
			const FCityPlotData PlotData = Tables->GetCityPlotData(PlotId, bHasPlotData);
			bool bValidRects = MapRow && !MapRow->WorldRects.IsEmpty();
			if (MapRow)
			{
				for (const FBox2D& Rect : MapRow->WorldRects)
				{
					bValidRects &= Rect.Min.X < Rect.Max.X && Rect.Min.Y < Rect.Max.Y;
				}
			}
			if (!bHasPlotData || !bValidRects)
			{
				UE_LOG(LogTemp, Warning, TEXT("[CityMap] missing or invalid plot mapping: %s"), *PlotId.ToString());
				bNewActive = false;
				break;
			}
			FCityMapPlotView& View = NewPlots.AddDefaulted_GetRef();
			View.PlotId = PlotId;
			View.Label = MapRow->MapLabel;
			View.WorldRects = MapRow->WorldRects;
			View.WorldCenter = RectUnionCenter(View.WorldRects);
			View.Price = PlotData.MoneyPrice;
			View.Capacity = PlotData.BuildingCapacity;
			View.SortOrder = MapRow->SortOrder;
			Acquisitions->GetOccupantKeysForPlot(PlotId, View.OccupantKeys);
			View.UnclearedCount = Acquisitions->CountUnclearedPlotOccupants(PlotId);
			View.State = CityMapRules::ClassifyPlot(OwnedSet.Contains(PlotId), View.UnclearedCount);
			for (int32 Key : View.OccupantKeys)
			{
				CompanyKeySet.Add(Key);
				CompanyPlotIds.FindOrAdd(Key, PlotId);
			}
		}
		if (bNewActive)
		{
			BindFactory();
			if (const ABrickFactory* CurrentFactory = FactoryActor.Get())
			{
				bool bFoundResource = false;
				const FResourceInfo Resource = Tables->GetResourceInfo(EResourceType::Brick, bFoundResource);
				FText FactoryName;
				if (bFoundResource && !Resource.DisplayName.IsEmpty())
				{
					FactoryName = FText::Format(NSLOCTEXT("CityMap", "ProductionFacilityName", "{0} 공장"), Resource.DisplayName);
				}
				else if (!bFoundResource)
				{
					UE_LOG(LogTemp, Warning, TEXT("[CityMap] Missing Brick resource name for factory map label"));
				}
				NewFactory = CityMapRules::MakeFactoryView(*CurrentFactory, FactoryName);
			}
			if (const UEntityManager* Manager = EntityManager.Get())
			{
				for (const ABuildingBaseActor* Building : Manager->GetBuildings())
				{
					if (!IsValid(Building) || Building->GetBuildingIndex() == INDEX_NONE)
					{
						continue;
					}
					if (Building->ActorHasTag(TEXT("PlacementMode")))
					{
						const int32 BuildingIndex = Building->GetBuildingIndex();
						const FCityMapPlayerBuildingView* LastConfirmed = PlayerBuildings.FindByPredicate(
							[BuildingIndex](const FCityMapPlayerBuildingView& View)
							{
								return View.BuildingIndex == BuildingIndex;
							});
						if (LastConfirmed) { NewPlayerBuildings.Add(*LastConfirmed); }
						continue;
					}
					if (Building->IsRequireBuild()) { continue; }
					FCityMapPlayerBuildingView& View = NewPlayerBuildings.AddDefaulted_GetRef();
					View.BuildingIndex = Building->GetBuildingIndex();
					const FVector BuildingLocation = Building->GetActorLocation();
					View.WorldXY = FVector2D(BuildingLocation.X, BuildingLocation.Y);
				}
				NewPlayerBuildings.Sort([](const FCityMapPlayerBuildingView& A, const FCityMapPlayerBuildingView& B)
				{
					return A.BuildingIndex < B.BuildingIndex;
				});
			}
			const TArray<FCitySkylineEntry>* Skyline = Director ? &Director->GetSkylineEntries() : nullptr;
			if (Skyline)
			{
				for (const FCitySkylineEntry& Entry : *Skyline) { CompanyKeySet.Add(Entry.BuildingKey); }
			}
			TArray<int32> CompanyKeys = CompanyKeySet.Array();
			CompanyKeys.Sort();
			for (int32 Key : CompanyKeys)
			{
				FCityCompanyData CompanyData;
				if (!Tables->GetCityCompanyData(Key, CompanyData))
				{
					UE_LOG(LogTemp, Warning, TEXT("[CityMap] missing company DT row: %d"), Key);
					continue;
				}
				FCityMapCompanyView& View = NewCompanies.AddDefaulted_GetRef();
				View.Key = Key;
				View.Name = FText::FromString(CompanyData.GetDisplayName());
				View.Industry = CompanyData.Industry;
				View.Tier = CompanyData.Tier;
				View.Cost = CompanyData.AcquisitionCost;
				View.State = Acquisitions->GetState(Key);
				View.bCanAcquire = Acquisitions->CanAcquire(Key);
				View.PlotId = CompanyPlotIds.FindRef(Key);
				if (Skyline) { View.bHasAnchor = CityMapRules::ResolveAnchor(*Skyline, Key, View.WorldXY); }
				NewDemolishCount += View.State == EAcqState::Depleted ? 1 : 0;
			}
			NewBuyableCount = CityMapRules::CountAffordableBuyable(
				NewPlots, Resources->GetResourceAmount(EResourceType::Money));
		}
	}
	if (!bNewActive)
	{
		NewPlots.Reset();
		NewCompanies.Reset();
		NewPlayerBuildings.Reset();
		NewFactory.Reset();
	}
	const int64 NewMoney = bNewActive ? Resources->GetResourceAmount(EResourceType::Money) : 0;
	bool bChanged = bNewActive != bSnapshotActive || NewBuyableCount != BuyablePlotCount ||
		NewDemolishCount != DemolishCount || NewPlots.Num() != Plots.Num() || NewCompanies.Num() != Companies.Num() ||
		NewPlayerBuildings.Num() != PlayerBuildings.Num() || NewFactory.IsSet() != Factory.IsSet();
	bChanged |= NewMoney != MoneySnapshot;
	if (NewFactory.IsSet() && Factory.IsSet())
	{
		bChanged |= !SameFactory(NewFactory.GetValue(), Factory.GetValue());
	}
	if (!bChanged)
	{
		for (int32 Index = 0; Index < NewPlots.Num() && !bChanged; ++Index)
		{
			bChanged = !SamePlot(NewPlots[Index], Plots[Index]);
		}
		for (int32 Index = 0; Index < NewCompanies.Num() && !bChanged; ++Index)
		{
			bChanged = !SameCompany(NewCompanies[Index], Companies[Index]);
		}
		for (int32 Index = 0; Index < NewPlayerBuildings.Num() && !bChanged; ++Index)
		{
			bChanged = !SamePlayerBuilding(NewPlayerBuildings[Index], PlayerBuildings[Index]);
		}
	}
	bSnapshotActive = bNewActive;
	Plots = MoveTemp(NewPlots);
	Companies = MoveTemp(NewCompanies);
	PlayerBuildings = MoveTemp(NewPlayerBuildings);
	Factory = MoveTemp(NewFactory);
	BuyablePlotCount = NewBuyableCount;
	DemolishCount = NewDemolishCount;
	MoneySnapshot = NewMoney;
	if (bChanged) { OnChanged.Broadcast(); }
}

bool UCityMapSubsystem::FlyToPlot(FName PlotId)
{
	if (!IsActive()) { return false; }
	const FCityMapPlotView* View = Plots.FindByPredicate([PlotId](const FCityMapPlotView& Candidate)
	{
		return Candidate.PlotId == PlotId;
	});
	const UCGGameInstance* GameInstance = Cast<UCGGameInstance>(GetWorld()->GetGameInstance());
	const UTableManagerSubsystem* Tables = GameInstance ? GameInstance->GetSubsystem<UTableManagerSubsystem>() : nullptr;
	const UCityMapConfig* Config = Tables ? Tables->GetCityMapConfig() : nullptr;
	APlayerController* Controller = GetWorld()->GetFirstPlayerController();
	APlayerCamera* Camera = Controller ? Cast<APlayerCamera>(Controller->GetPawn()) : nullptr;
	if (!View || !Config || !Camera) { return false; }
	Camera->FocusOnLocation(FVector(View->WorldCenter, Config->GroundZ));
	return true;
}

bool UCityMapSubsystem::FlyToCompany(int32 Key)
{
	if (!IsActive() || !Companies.ContainsByPredicate([Key](const FCityMapCompanyView& View) { return View.Key == Key; }))
	{
		return false;
	}
	UCityAcquisitionManager* Acquisitions = AcquisitionManager.Get();
	AActor* CompanyActor = Acquisitions ? Acquisitions->GetCompanyActor(Key) : nullptr;
	APlayerController* Controller = GetWorld()->GetFirstPlayerController();
	APlayerCamera* Camera = Controller ? Cast<APlayerCamera>(Controller->GetPawn()) : nullptr;
	if (!CompanyActor || !Camera) { return false; }
	Camera->FocusOnActor(CompanyActor);
	return true;
}

void UCityMapSubsystem::DebugVerifyParity(TArray<FString>& OutMismatches) const
{
	OutMismatches.Reset();
	if (!IsActive()) { return; }
	const USpawnManager* Spawns = SpawnManager.Get();
	const UCityAcquisitionManager* Acquisitions = AcquisitionManager.Get();
	const UResourceItemManager* Resources = ResourceManager.Get();
	if (!Spawns || !Acquisitions || !Resources) { return; }
	const int64 Money = Resources->GetResourceAmount(EResourceType::Money);
	const ABrickFactory* ActualFactory = nullptr;
	for (TActorIterator<ABrickFactory> It(GetWorld()); It; ++It)
	{
		if (IsValid(*It) && It->HasActorBegunPlay()) { ActualFactory = *It; break; }
	}
	if ((ActualFactory != nullptr) != Factory.IsSet())
	{
		OutMismatches.Add(TEXT("Factory: missing or stale map entry"));
	}
	else if (ActualFactory && Factory.IsSet())
	{
		const FCityMapFactoryView Actual = CityMapRules::MakeFactoryView(*ActualFactory, Factory->Name);
		if (!SameFactory(Actual, Factory.GetValue()))
		{
			OutMismatches.Add(TEXT("Factory: map footprint differs from committed placement"));
		}
	}
	if (const UEntityManager* Manager = EntityManager.Get())
	{
		TSet<int32> RegisteredIndices;
		for (const ABuildingBaseActor* Building : Manager->GetBuildings())
		{
			if (!IsValid(Building)) { continue; }
			const int32 BuildingIndex = Building->GetBuildingIndex();
			RegisteredIndices.Add(BuildingIndex);
			if (Building->ActorHasTag(TEXT("PlacementMode")) || Building->IsRequireBuild()) { continue; }
			const FCityMapPlayerBuildingView* View = PlayerBuildings.FindByPredicate(
				[BuildingIndex](const FCityMapPlayerBuildingView& Candidate)
				{
					return Candidate.BuildingIndex == BuildingIndex;
				});
			const FVector BuildingLocation = Building->GetActorLocation();
			if (!View || !View->WorldXY.Equals(FVector2D(BuildingLocation.X, BuildingLocation.Y), 0.1))
			{
				OutMismatches.Add(FString::Printf(TEXT("Player building %d: missing or stale map position"), BuildingIndex));
			}
		}
		TSet<int32> SeenIndices;
		for (const FCityMapPlayerBuildingView& View : PlayerBuildings)
		{
			if (!RegisteredIndices.Contains(View.BuildingIndex) || SeenIndices.Contains(View.BuildingIndex))
			{
				OutMismatches.Add(FString::Printf(TEXT("Player building %d: unregistered or duplicate map point"), View.BuildingIndex));
			}
			SeenIndices.Add(View.BuildingIndex);
		}
	}
	for (const FCityMapPlotView& View : Plots)
	{
		const ACityPlotActor* LoadedPlot = Spawns->GetSpawnedPlotById(View.PlotId);
		if (!LoadedPlot) { continue; }
		const bool bMapCanBuy = View.State == ECityMapPlotState::Buyable && CityMapRules::IsAffordable(View.Price, Money);
		if (bMapCanBuy != LoadedPlot->CanBePurchasedNow())
		{
			OutMismatches.Add(FString::Printf(TEXT("Plot %s: map=%d actor=%d"),
				*View.PlotId.ToString(), bMapCanBuy, LoadedPlot->CanBePurchasedNow()));
		}
	}
	for (const FCityMapCompanyView& View : Companies)
	{
		const bool bActual = Acquisitions->CanAcquire(View.Key);
		if (View.bCanAcquire != bActual)
		{
			OutMismatches.Add(FString::Printf(TEXT("Company %d: map=%d acquisition=%d"),
				View.Key, View.bCanAcquire, bActual));
		}
	}
}
