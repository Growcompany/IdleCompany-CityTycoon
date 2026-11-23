#include "GameMode/SkylineGameMode.h"

#include "Engine/GameInstance.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "Entity/Skyline/SkylineTowerActor.h"
#include "GameFramework/PlayerController.h"
#include "Kismet/KismetMaterialLibrary.h"
#include "Manager/SideContentSubsystem.h"
#include "Manager/TableManagerSubsystem.h"
#include "Manager/UIManagerSubsystem.h"
#include "Materials/MaterialParameterCollection.h"
#include "Player/SkylineCameraPawn.h"
#include "Player/SkylinePlayerController.h"
#include "UObject/ConstructorHelpers.h"

namespace SkylineGameModeLocal
{
	template <typename TActor>
	TActor* FindOrSpawn(UWorld* World)
	{
		for (TActorIterator<TActor> It(World); It; ++It)
		{
			return *It;
		}
		UE_LOG(LogTemp, Warning, TEXT("[SkylineGameMode] 맵에 %s 가 없어 원점에 만듭니다"), *TActor::StaticClass()->GetName());
		return World->SpawnActor<TActor>(TActor::StaticClass(), FTransform::Identity);
	}
}

using namespace SkylineGameModeLocal;

ASkylineGameMode::ASkylineGameMode()
{
	DefaultPawnClass = nullptr;
	PlayerControllerClass = ASkylinePlayerController::StaticClass();

	static ConstructorHelpers::FObjectFinder<UMaterialParameterCollection> MPCFinder(
		TEXT("/Game/CompanyGrowth/Resources/Materials/MainMap/MPC_WindowLight.MPC_WindowLight"));
	WindowLightMPC = MPCFinder.Object;
}

void ASkylineGameMode::BeginPlay()
{
	Super::BeginPlay();

	UWorld* World = GetWorld();
	APlayerController* PC = World ? World->GetFirstPlayerController() : nullptr;
	// 기본 게임 전용 입력은 첫 클릭에 마우스를 가둔다 — 위젯이 클릭을 받도록 GameAndUI + 커서
	if (PC)
	{
		FInputModeGameAndUI InputMode;
		InputMode.SetHideCursorDuringCapture(false);
		PC->SetInputMode(InputMode);
		PC->SetShowMouseCursor(true);
	}
	if (!World)
	{
		return;
	}

	ApplyAlwaysNight();
	Tower = FindOrSpawn<ASkylineTowerActor>(World);
	CameraPawn = FindOrSpawn<ASkylineCameraPawn>(World);
	if (PC && CameraPawn)
	{
		PC->Possess(CameraPawn);
	}
	const USideContentSubsystem* Side = GetGameInstance() ? GetGameInstance()->GetSubsystem<USideContentSubsystem>() : nullptr;
	ShowTowerLobby(Side ? Side->ResolveSkylineInitialTower() : NAME_None);
}

void ASkylineGameMode::StartPlay()
{
	Super::StartPlay();

	if (UUIManagerSubsystem* UIManager = GetGameInstance()->GetSubsystem<UUIManagerSubsystem>())
	{
		UIManager->ShowSkylineUI();
	}
}

void ASkylineGameMode::ApplyAlwaysNight()
{
	// SkylineMap 에는 시계가 없어 WindowLightManager 가 MPC 를 건드리지 않는다 — 한 번 밤으로 고정
	if (WindowLightMPC)
	{
		UKismetMaterialLibrary::SetScalarParameterValue(this, WindowLightMPC, TEXT("Night_Intensity"), NightIntensity);
	}
	else
	{
		UE_LOG(LogTemp, Warning, TEXT("[SkylineGameMode] MPC_WindowLight 없음 — 창문 불이 꺼진 채로 보입니다"));
	}
}

void ASkylineGameMode::ShowTowerLobby(FName TowerKey)
{
	if (!Tower || TowerKey.IsNone())
	{
		return;
	}
	UGameInstance* GI = GetGameInstance();
	const USideContentSubsystem* Side = GI ? GI->GetSubsystem<USideContentSubsystem>() : nullptr;
	const int32 BestFloor = Side ? Side->GetSkylineBestFloor(TowerKey) : 0;
	Tower->ApplyTower(TowerKey, BestFloor);
	if (CameraPawn)
	{
		CameraPawn->SetOrbitCenter(Tower->GetActorLocation(), Tower->GetBodyBaseWorldZ(),
			Tower->GetFloorWorldZ(Tower->GetTotalFloors()), Tower->GetTopWorldZ());
		CameraPawn->SetMode(ESkylineCamMode::Lobby);
		CameraPawn->SetTargetFloorZ(Tower->GetFloorWorldZ(FMath::Max(1, BestFloor)));
		CameraPawn->SnapToGoal();
	}
}

void ASkylineGameMode::BeginClimbPresentation(FName TowerKey, int32 FromFloor)
{
	if (!Tower || TowerKey.IsNone())
	{
		return;
	}
	if (Tower->GetTowerKey() != TowerKey)
	{
		Tower->ApplyTower(TowerKey, FromFloor);
	}
	else
	{
		Tower->LightUpTo(FromFloor);
		Tower->SetRingFloor(FromFloor);
	}
	if (CameraPawn)
	{
		CameraPawn->SetOrbitCenter(Tower->GetActorLocation(), Tower->GetBodyBaseWorldZ(),
			Tower->GetFloorWorldZ(Tower->GetTotalFloors()), Tower->GetTopWorldZ());
		CameraPawn->SetMode(ESkylineCamMode::Climb);
	}
	Tower->ResetFxStats();
	FocusClimbFloor(FromFloor + 1);
}

void ASkylineGameMode::FocusClimbFloor(int32 Floor)
{
	if (Tower && CameraPawn)
	{
		CameraPawn->SetTargetFloorZ(Tower->GetFloorWorldZ(FMath::Clamp(Floor, 1, FMath::Max(Tower->GetTotalFloors(), 1))));
	}
}

void ASkylineGameMode::MarkClimbFloorCleared(int32 Floor)
{
	if (!Tower)
	{
		return;
	}
	Tower->LightFloor(Floor, /*bFlash*/ true);
	Tower->SetRingFloor(Floor);
}

void ASkylineGameMode::PlayClimbClearJuice(int32 Floor, bool bLandmark)
{
	if (Tower)
	{
		Tower->PlayClearBurst(Floor, bLandmark);
	}
	if (CameraPawn)
	{
		CameraPawn->PlayClimbSurge(bLandmark);
	}
}

void ASkylineGameMode::CutClimbJuice()
{
	if (Tower)
	{
		Tower->ClearBurstFx();
	}
	if (CameraPawn)
	{
		CameraPawn->CancelClimbSurge();
	}
}

void ASkylineGameMode::ShowClimbResult(int32 ReachedFloor)
{
	if (!Tower)
	{
		return;
	}
	const FSkylineTowerFxStats& Fx = Tower->GetFxStats();
	UE_LOG(LogTemp, Display, TEXT("[SkylineJuice] 3D 돌파 연출: 터짐 %d · 불꽃 %d(버림 %d, 최대 동시 %d, 남음 %d) · 고리 %d(최대 동시 %d, 남음 %d)"),
		Fx.Bursts, Fx.SparksSpawned, Fx.SparksDropped, Fx.PeakSparks, Fx.AliveSparks, Fx.RingsSpawned, Fx.PeakRings, Fx.AliveRings);
	Tower->LightUpTo(ReachedFloor);
	Tower->SetRingFloor(ReachedFloor);
	if (CameraPawn)
	{
		CameraPawn->CancelClimbSurge();
		CameraPawn->SetMode(ESkylineCamMode::Result);
		CameraPawn->SetTargetFloorZ(Tower->GetFloorWorldZ(FMath::Max(1, ReachedFloor)));
	}
}
