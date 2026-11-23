#if WITH_DEV_AUTOMATION_TESTS

#include "Misc/AutomationTest.h"
#include "Data/CityMapConfig.h"
#include "Engine/Engine.h"
#include "Engine/GameInstance.h"
#include "Engine/World.h"
#include "Entity/Plot/CityPlotActor.h"
#include "Enum/ResourceType.h"
#include "GameFramework/PlayerController.h"
#include "HAL/PlatformTime.h"
#include "Misc/App.h"
#include "Manager/CityAcquisitionManager.h"
#include "Manager/CityMapSubsystem.h"
#include "Manager/ResourceItemManager.h"
#include "Manager/SpawnManager.h"
#include "Manager/TableManagerSubsystem.h"
#include "Player/PlayerCamera.h"

namespace CityMapFlyTargetsTests
{
	constexpr int32 ExpectedPlots = 23;
	constexpr int32 ExpectedCompanies = 39;
	constexpr double SettleTimeoutSeconds = 5.0;
	constexpr double PlotActorTimeoutSeconds = 3.0;

	struct FTarget
	{
		FName PlotId = NAME_None;
		int32 CompanyKey = INDEX_NONE;
		FVector WorldPoint = FVector::ZeroVector;
		FString Label;
		bool bCompany = false;
	};

	class FFlyAllTargetsCommand final : public IAutomationLatentCommand
	{
	public:
		FFlyAllTargetsCommand(FAutomationTestBase* InTest, UWorld* InWorld,
			APlayerController* InController, APlayerCamera* InCamera,
			UCityMapSubsystem* InMap, USpawnManager* InSpawnManager,
			UCityAcquisitionManager* InAcquisition, UResourceItemManager* InResources,
			TArray<FTarget>&& InTargets)
			: Test(InTest), PlayWorld(InWorld), Controller(InController), Camera(InCamera),
			  Map(InMap), SpawnManager(InSpawnManager), Acquisition(InAcquisition),
			  Resources(InResources), Targets(MoveTemp(InTargets))
		{
		}

		virtual bool Update() override
		{
			if (!Test || !PlayWorld.IsValid() || !Controller.IsValid() || !Camera.IsValid() || !Map.IsValid() ||
				!SpawnManager.IsValid() || !Acquisition.IsValid() || !Resources.IsValid() ||
				Controller->GetWorld() != PlayWorld.Get() || Controller->GetPawn() != Camera.Get() || !Map->IsActive())
			{
				if (Test) { Test->AddError(TEXT("[FlyTargets] Game world, controller, camera, map, or parity manager disappeared")); }
				return true;
			}
			int32 ViewWidth = 0;
			int32 ViewHeight = 0;
			Controller->GetViewportSize(ViewWidth, ViewHeight);
			if (ViewWidth <= 0 || ViewHeight <= 0 || !PlayWorld->GetGameViewport())
			{
				Test->AddError(TEXT("[FlyTargets] Rendered game viewport disappeared or has zero size"));
				return true;
			}
			if (TargetIndex >= Targets.Num())
			{
				Test->TestEqual(TEXT("[FlyTargets] All 62 targets were attempted"), CheckedCount,
					ExpectedPlots + ExpectedCompanies);
				Test->TestEqual(TEXT("[FlyTargets] projected targets"), ProjectedCount,
					ExpectedPlots + ExpectedCompanies);
				Test->TestEqual(TEXT("[FlyTargets] checked plot parity"), CheckedPlots, ExpectedPlots);
				Test->TestEqual(TEXT("[FlyTargets] checked company parity"), CheckedCompanies, ExpectedCompanies);
				Test->TestEqual(TEXT("[FlyTargets] failed targets"), FailedCount, 0);
				Test->AddInfo(FString::Printf(TEXT("[FlyTargets] projected=%d checkedPlots=%d checkedCompanies=%d failures=%d"),
					ProjectedCount, CheckedPlots, CheckedCompanies, FailedCount));
				return true;
			}

			const FTarget& Target = Targets[TargetIndex];
			if (!bInFlight)
			{
				const bool bIssued = Target.bCompany ? Map->FlyToCompany(Target.CompanyKey) : Map->FlyToPlot(Target.PlotId);
				if (!bIssued || !Camera->IsTransitioningCamera())
				{
					FailTarget(Target, TEXT("movement did not start (FlyTo failed or camera rejected destination)"));
					Advance();
					return false;
				}
				StartedAt = FPlatformTime::Seconds();
				bInFlight = true;
				Test->AddInfo(FString::Printf(TEXT("[FlyTargets] START %s world=(%.1f, %.1f, %.1f)"),
					*Target.Label, Target.WorldPoint.X, Target.WorldPoint.Y, Target.WorldPoint.Z));
				return false;
			}

			// 시각적 정착의 시간 기준만으로는 먼 목적지로의 보간이 아직 진행 중일 수 있다.
			if (Camera->IsTransitioningCamera() || !Camera->IsFocusVisuallySettled())
			{
				if (FPlatformTime::Seconds() - StartedAt < SettleTimeoutSeconds) { return false; }
				FailTarget(Target, TEXT("camera settle timeout"));
				Advance();
				return false;
			}

			if (!bProjected)
			{
				FVector2D ScreenPoint = FVector2D::ZeroVector;
				if (!Controller->ProjectWorldLocationToScreen(Target.WorldPoint, ScreenPoint, true) ||
					!FMath::IsFinite(ScreenPoint.X) || !FMath::IsFinite(ScreenPoint.Y))
				{
					FailTarget(Target, TEXT("world point could not be projected"));
					Advance();
					return false;
				}
				if (ScreenPoint.X < 0.0 || ScreenPoint.Y < 0.0 ||
					ScreenPoint.X >= ViewWidth || ScreenPoint.Y >= ViewHeight)
				{
					FailTarget(Target, FString::Printf(TEXT("projected outside %dx%d viewport at (%.1f, %.1f)"),
						ViewWidth, ViewHeight, ScreenPoint.X, ScreenPoint.Y));
					Advance();
					return false;
				}
				++ProjectedCount;
				bProjected = true;
				ActorWaitStartedAt = FPlatformTime::Seconds();
				Test->AddInfo(FString::Printf(TEXT("[FlyTargets] PROJECTED %s screen=(%.1f, %.1f)/%dx%d settle=%.2fs"),
					*Target.Label, ScreenPoint.X, ScreenPoint.Y, ViewWidth, ViewHeight,
					ActorWaitStartedAt - StartedAt));
			}

			if (Target.bCompany)
			{
				const FCityMapCompanyView* View = Map->GetCompanies().FindByPredicate(
					[&Target](const FCityMapCompanyView& Entry) { return Entry.Key == Target.CompanyKey; });
				if (!View)
				{
					FailTarget(Target, TEXT("company missing from latest snapshot"));
					Advance();
					return false;
				}
				const bool bActual = Acquisition->CanAcquire(Target.CompanyKey);
				++CheckedCompanies;
				if (View->bCanAcquire != bActual)
				{
					FailTarget(Target, FString::Printf(TEXT("company parity mismatch: snapshot=%d acquisition=%d"),
						View->bCanAcquire, bActual));
				}
				else
				{
					Test->AddInfo(FString::Printf(TEXT("[FlyTargets] PASS %s acquire=%d"), *Target.Label, bActual));
				}
			}
			else
			{
				ACityPlotActor* PlotActor = SpawnManager->GetSpawnedPlotById(Target.PlotId);
				if (!IsValid(PlotActor))
				{
					if (FPlatformTime::Seconds() - ActorWaitStartedAt < PlotActorTimeoutSeconds) { return false; }
					FailTarget(Target, FString::Printf(TEXT("plot actor did not stream in within %.1fs"), PlotActorTimeoutSeconds));
					Advance();
					return false;
				}
				const FCityMapPlotView* View = Map->GetPlots().FindByPredicate(
					[&Target](const FCityMapPlotView& Entry) { return Entry.PlotId == Target.PlotId; });
				if (!View)
				{
					FailTarget(Target, TEXT("plot missing from latest snapshot"));
					Advance();
					return false;
				}
				const int64 CurrentMoney = Resources->GetResourceAmount(EResourceType::Money);
				const bool bSnapshotCanBuy = View->State == ECityMapPlotState::Buyable &&
					View->Price <= CurrentMoney;
				const bool bActual = PlotActor->CanBePurchasedNow();
				++CheckedPlots;
				if (bSnapshotCanBuy != bActual)
				{
					FailTarget(Target, FString::Printf(TEXT("plot parity mismatch: snapshot=%d actor=%d state=%d price=%lld money=%lld"),
						bSnapshotCanBuy, bActual, static_cast<int32>(View->State), View->Price, CurrentMoney));
				}
				else
				{
					Test->AddInfo(FString::Printf(TEXT("[FlyTargets] PASS %s buy=%d price=%lld money=%lld"),
						*Target.Label, bActual, View->Price, CurrentMoney));
				}
			}
			Advance();
			return false;
		}

	private:
		void FailTarget(const FTarget& Target, const FString& Reason)
		{
			++FailedCount;
			Test->AddError(FString::Printf(TEXT("[FlyTargets] FAIL %s: %s; camera=(%.1f, %.1f, %.1f)"),
				*Target.Label, *Reason, Camera->GetActorLocation().X,
				Camera->GetActorLocation().Y, Camera->GetActorLocation().Z));
		}

		void Advance()
		{
			++CheckedCount;
			++TargetIndex;
			bInFlight = false;
			bProjected = false;
		}

		FAutomationTestBase* Test = nullptr;
		TWeakObjectPtr<UWorld> PlayWorld;
		TWeakObjectPtr<APlayerController> Controller;
		TWeakObjectPtr<APlayerCamera> Camera;
		TWeakObjectPtr<UCityMapSubsystem> Map;
		TWeakObjectPtr<USpawnManager> SpawnManager;
		TWeakObjectPtr<UCityAcquisitionManager> Acquisition;
		TWeakObjectPtr<UResourceItemManager> Resources;
		TArray<FTarget> Targets;
		int32 TargetIndex = 0;
		int32 CheckedCount = 0;
		int32 ProjectedCount = 0;
		int32 CheckedPlots = 0;
		int32 CheckedCompanies = 0;
		int32 FailedCount = 0;
		double StartedAt = 0.0;
		double ActorWaitStartedAt = 0.0;
		bool bInFlight = false;
		bool bProjected = false;
	};
}

// ClientContext만 등록해 에디터/명령줄의 ApplicationContext 수학 테스트 묶음에서 실행되지 않는다.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCGRCityMapFlyTargetsTest, "CGR.CityMap.Runtime.FlyTargets",
	EAutomationTestFlags::ClientContext | EAutomationTestFlags::ProductFilter)

bool FCGRCityMapFlyTargetsTest::RunTest(const FString& Parameters)
{
	using namespace CityMapFlyTargetsTests;
	if (!GEngine || !FApp::CanEverRender())
	{
		AddError(TEXT("[FlyTargets] A rendered -game client is required"));
		return false;
	}

	UWorld* PlayWorld = nullptr;
	int32 MatchingWorlds = 0;
	for (const FWorldContext& Context : GEngine->GetWorldContexts())
	{
		UWorld* Candidate = Context.World();
		if (Context.WorldType == EWorldType::Game && Candidate &&
			Candidate->GetMapName().EndsWith(TEXT("MainMap_City")))
		{
			PlayWorld = Candidate;
			++MatchingWorlds;
		}
	}
	if (MatchingWorlds != 1 || !PlayWorld)
	{
		AddError(FString::Printf(TEXT("[FlyTargets] Expected exactly one running MainMap_City -game world; found %d"), MatchingWorlds));
		return false;
	}
	APlayerController* Controller = PlayWorld->GetFirstPlayerController();
	APlayerCamera* Camera = Controller ? Cast<APlayerCamera>(Controller->GetPawn()) : nullptr;
	int32 ViewWidth = 0;
	int32 ViewHeight = 0;
	if (Controller) { Controller->GetViewportSize(ViewWidth, ViewHeight); }
	if (!PlayWorld->GetGameViewport() || !Controller || !Controller->IsLocalController() ||
		!Camera || ViewWidth <= 0 || ViewHeight <= 0)
	{
		AddError(TEXT("[FlyTargets] MainMap_City requires a local player, APlayerCamera pawn, and nonzero rendered viewport"));
		return false;
	}
	UCityMapSubsystem* Map = PlayWorld->GetSubsystem<UCityMapSubsystem>();
	UCityAcquisitionManager* Acquisition = PlayWorld->GetSubsystem<UCityAcquisitionManager>();
	USpawnManager* SpawnManager = PlayWorld->GetSubsystem<USpawnManager>();
	UResourceItemManager* Resources = PlayWorld->GetGameInstance()
		? PlayWorld->GetGameInstance()->GetSubsystem<UResourceItemManager>() : nullptr;
	UTableManagerSubsystem* Tables = PlayWorld->GetGameInstance()
		? PlayWorld->GetGameInstance()->GetSubsystem<UTableManagerSubsystem>() : nullptr;
	const UCityMapConfig* Config = Tables ? Tables->GetCityMapConfig() : nullptr;
	if (!Map || !Map->IsActive() || !Acquisition || !SpawnManager || !Resources || !Config)
	{
		AddError(TEXT("[FlyTargets] City map snapshot, spawn/acquisition/resource manager, or map config is not ready"));
		return false;
	}
	const TArray<FCityMapPlotView>& Plots = Map->GetPlots();
	const TArray<FCityMapCompanyView>& Companies = Map->GetCompanies();
	if (Plots.Num() != ExpectedPlots || Companies.Num() != ExpectedCompanies)
	{
		AddError(FString::Printf(TEXT("[FlyTargets] Snapshot incomplete: plots=%d/%d companies=%d/%d"),
			Plots.Num(), ExpectedPlots, Companies.Num(), ExpectedCompanies));
		return false;
	}

	TArray<FTarget> Targets;
	Targets.Reserve(ExpectedPlots + ExpectedCompanies);
	TSet<FName> SeenPlotIds;
	for (const FCityMapPlotView& Plot : Plots)
	{
		FTarget& Target = Targets.AddDefaulted_GetRef();
		Target.PlotId = Plot.PlotId;
		Target.WorldPoint = FVector(Plot.WorldCenter, Config->GroundZ);
		Target.Label = FString::Printf(TEXT("plot %s"), *Plot.PlotId.ToString());
		if (Plot.PlotId.IsNone() || Plot.WorldRects.IsEmpty() || SeenPlotIds.Contains(Plot.PlotId) ||
			!FMath::IsFinite(Target.WorldPoint.X) || !FMath::IsFinite(Target.WorldPoint.Y))
		{
			AddError(FString::Printf(TEXT("[FlyTargets] Invalid plot target: %s"), *Target.Label));
			return false;
		}
		SeenPlotIds.Add(Plot.PlotId);
	}
	TSet<int32> SeenCompanyKeys;
	for (const FCityMapCompanyView& Company : Companies)
	{
		FTarget& Target = Targets.AddDefaulted_GetRef();
		Target.bCompany = true;
		Target.CompanyKey = Company.Key;
		Target.Label = FString::Printf(TEXT("company %d"), Company.Key);
		if (Company.Key <= 0 || SeenCompanyKeys.Contains(Company.Key) || !Company.bHasAnchor)
		{
			AddError(FString::Printf(TEXT("[FlyTargets] Invalid/duplicate key or missing Director anchor: %s"), *Target.Label));
			return false;
		}
		SeenCompanyKeys.Add(Company.Key);
		AActor* CompanyActor = Acquisition->GetCompanyActor(Company.Key);
		if (!CompanyActor)
		{
			AddError(FString::Printf(TEXT("[FlyTargets] Missing company actor: %s"), *Target.Label));
			return false;
		}
		const FBox Bounds = CompanyActor->GetComponentsBoundingBox(/*bNonColliding=*/true);
		if (!Bounds.IsValid)
		{
			AddError(FString::Printf(TEXT("[FlyTargets] Invalid company bounds: %s"), *Target.Label));
			return false;
		}
		const FVector ActorLocation = CompanyActor->GetActorLocation();
		Target.WorldPoint = FVector(ActorLocation.X, ActorLocation.Y, Bounds.GetCenter().Z);
	}
	AddInfo(FString::Printf(TEXT("[FlyTargets] Starting %d real FlyTo calls in %dx%d MainMap_City viewport"),
		Targets.Num(), ViewWidth, ViewHeight));
	FAutomationTestFramework::Get().EnqueueLatentCommand(
		MakeShared<FFlyAllTargetsCommand>(this, PlayWorld, Controller, Camera, Map,
			SpawnManager, Acquisition, Resources, MoveTemp(Targets)));
	return true;
}

#endif
