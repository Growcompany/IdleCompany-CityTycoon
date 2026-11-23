// Fill out your copyright notice in the Description page of Project Settings.

#include "MainMapPlayerController.h"
#include "Player/InputTypeManager.h"
#include "Player/CGCheatManager.h"
#include "PlayerCamera.h"
#include "Core/CGGameInstance.h"
#include "Manager/TableManagerSubsystem.h"
#include <Util/CoordinateUtils.h>
#include "Table/InteractableInfo.h"
#include "Player/Components/InteractableInputHandler.h"
#include "Player/Components/PlacementHandler.h"

AMainMapPlayerController::AMainMapPlayerController()
{
    UE_LOG(LogTemp, Log, TEXT("AMainMapPlayerController AMainMapPlayerController."));

    // 클래스 기본 객체는 월드에 속하지 않으므로 화면 좌표 변환 대상으로 등록하지 않는다.
    if (!HasAnyFlags(RF_ClassDefaultObject | RF_ArchetypeObject))
    {
        CoordinateUtils::SetPlayerController(this);
    }

    // 전역 치트 매니저 설정 (모든 맵에서 콘솔 명령어 사용 가능)
    CheatClass = UCGCheatManager::StaticClass();
}

void AMainMapPlayerController::BeginPlay()
{
    Super::BeginPlay();
    UE_LOG(LogTemp, Log, TEXT("AMainMapPlayerController BeginPlay."));
    CameraPawn = Cast<APlayerCamera>(GetPawn());

    UGameInstance* GIBase = GetGameInstance();
    auto* CGGI = Cast<UCGGameInstance>(GIBase);
    CGGI->SetCurrentPlayerController(this);

    bShowMouseCursor = true;
    bEnableTouchEvents = true;
    bEnableTouchOverEvents = true;
    bEnableClickEvents = true;
    bEnableMouseOverEvents = true;  // 레이캐스트를 위해 true 필요
    DefaultMouseCursor = EMouseCursor::Default;

    FInputModeGameAndUI InputMode;
    InputMode.SetHideCursorDuringCapture(false); // 마우스 숨김 방지
    SetInputMode(InputMode);
	Super::SetInputMode(InputMode);

    // 게임 데이터 로드는 GameMode::StartPlay()에서 수행 (정석적인 위치)
    // PlayerController는 입력 처리만 담당
}

void AMainMapPlayerController::SetupInputComponent()
{
	Super::SetupInputComponent();

    // 모바일에서만 레거시 터치 이벤트 바인딩
    if (GetCurrentInputType() == EInputType::Touch)
    {
        if (GEngine)
        {
            GEngine->AddOnScreenDebugMessage(-1, 10.0f, FColor::Green, TEXT("Touch type detected - binding touch events"));
        }

        InputComponent->BindTouch(IE_Pressed, this, &AMainMapPlayerController::OnTouchPressed);
        InputComponent->BindTouch(IE_Released, this, &AMainMapPlayerController::OnTouchReleased);
        InputComponent->BindTouch(IE_Repeat, this, &AMainMapPlayerController::OnTouchMoved);
    }
}

void AMainMapPlayerController::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	// 레벨 전환은 Destroyed 없이 월드째 정리되므로 EndPlay 에서 풀어야 이전 월드의 컨트롤러가 남지 않는다.
	CoordinateUtils::ClearPlayerController(this);

	Super::EndPlay(EndPlayReason);
}

void AMainMapPlayerController::SetGameInputMode(EInputMode NewMode)
{
	if (CurrentInputMode == NewMode)
	{
		return;
	}

	UE_LOG(LogTemp, Warning, TEXT("Input Mode changed: %s -> %s"),
		*StaticEnum<EInputMode>()->GetNameStringByValue((int32)CurrentInputMode),
		*StaticEnum<EInputMode>()->GetNameStringByValue((int32)NewMode));

	CurrentInputMode = NewMode;
}

void AMainMapPlayerController::GoToNormalMode()
{
    SetGameInputMode(EInputMode::Normal);
}

void AMainMapPlayerController::GoToUIMode()
{
    SetGameInputMode(EInputMode::UI);
}

void AMainMapPlayerController::GoToBuildPlaceMode()
{
    SetGameInputMode(EInputMode::BuildPlace);
}

void AMainMapPlayerController::GoToFactoryMode()
{
    SetGameInputMode(EInputMode::Factory);
}


void AMainMapPlayerController::OnTouchPressed(ETouchIndex::Type FingerIndex, FVector Location)
{
    if (GEngine)
    {
        FString msg = FString::Printf(TEXT("TOUCH PRESSED! Finger: %d, Loc: %.1f,%.1f"),
            (int32)FingerIndex, Location.X, Location.Y);
        GEngine->AddOnScreenDebugMessage(-1, 5.0f, FColor::Red, msg);
    }

    // 제스처는 첫 번째 손가락만 시작한다. 그 도중 닿은 다른 손가락은 핀치·회전 같은 카메라 조작이다.
    if (FingerIndex != ETouchIndex::Touch1)
    {
        if (bIsTouchActive)
        {
            bTouchGestureHadMultiTouch = true;
        }
        return;
    }

    // UI 모드에서는 게임 월드 인터랙션 처리하지 않음
    if (GetCurrentInputMode() == EInputMode::UI)
    {
        bIsTouchActive = false;
        bTouchGestureHadMultiTouch = false;
        return;
    }

    TouchStartTime = GetWorld()->GetRealTimeSeconds();
    TouchStartLocation = FVector2D(Location.X, Location.Y);
    CoordinateUtils::RecordTouchEventPosition(TouchStartLocation);
    bIsTouchActive = true;
    // 다른 손가락이 이미 닿은 채 시작한 누름도 멀티터치 제스처다.
    bTouchGestureHadMultiTouch = IsSecondaryTouchDown();

    UE_LOG(LogTemp, Verbose, TEXT("Touch Pressed at: %s"), *TouchStartLocation.ToString());

    // InteractableInputHandler에 터치 시작 알림
    APlayerCamera* PlayerCamera = Cast<APlayerCamera>(GetPawn());
    if (PlayerCamera && PlayerCamera->InteractableInputHandler)
    {
        FInputActionValue DummyValue;  // 빈 값으로 생성
        PlayerCamera->InteractableInputHandler->OnInteractionStarted(DummyValue);
    }
}

void AMainMapPlayerController::OnTouchReleased(ETouchIndex::Type FingerIndex, FVector Location)
{
    if (GEngine)
    {
        FString msg = FString::Printf(TEXT("TOUCH RELEASED! Finger: %d"), (int32)FingerIndex);
        GEngine->AddOnScreenDebugMessage(-1, 5.0f, FColor::Blue, msg);
    }

    // 제스처는 첫 번째 손가락을 뗄 때 끝난다. 두 번째 손가락을 떼는 핀치 종료로 끝내지 않는다.
    if (FingerIndex != ETouchIndex::Touch1) return;

    // UI 모드에서 시작된 터치는 무시 (bIsTouchActive가 false)
    if (!bIsTouchActive) return;

    const double TouchDuration = GetWorld()->GetRealTimeSeconds() - TouchStartTime;

    APlayerCamera* PlayerCamera = Cast<APlayerCamera>(GetPawn());
    if (PlayerCamera && PlayerCamera->InteractableInputHandler)
    {
        FInputActionValue DummyValue;

        if (bTouchGestureHadMultiTouch)
        {
            // 멀티터치 제스처는 카메라 조작이다 — 누른 대상의 탭·패널 열기 없이 드래그 해제로 정리한다.
            PlayerCamera->InteractableInputHandler->OnMultiTouchGestureReleased();
        }
        // 짧은 터치면 Tap, 긴 터치면 Hold 완료
        else if (TouchDuration < 0.1)
        {
            PlayerCamera->InteractableInputHandler->OnInteractionCanceled(DummyValue);
            PlayerCamera->InteractableInputHandler->OnTapCompleted(DummyValue);
        }
        else
        {
            PlayerCamera->InteractableInputHandler->OnInteractionFinish(DummyValue);
        }
    }

    bIsTouchActive = false;
    bTouchGestureHadMultiTouch = false;
}

bool AMainMapPlayerController::IsSecondaryTouchDown() const
{
    for (int32 TouchIndex = ETouchIndex::Touch2; TouchIndex <= ETouchIndex::Touch10; ++TouchIndex)
    {
        float TouchX = 0.f;
        float TouchY = 0.f;
        bool bPressed = false;
        GetInputTouchState(static_cast<ETouchIndex::Type>(TouchIndex), TouchX, TouchY, bPressed);
        if (bPressed)
        {
            return true;
        }
    }
    return false;
}

void AMainMapPlayerController::OnTouchMoved(ETouchIndex::Type FingerIndex, FVector Location)
{
    if (FingerIndex != ETouchIndex::Touch1 || !bIsTouchActive) return;
    CoordinateUtils::RecordTouchEventPosition(FVector2D(Location.X, Location.Y));

    APlayerCamera* PlayerCamera = Cast<APlayerCamera>(GetPawn());
    if (PlayerCamera && PlayerCamera->InteractableInputHandler)
    {
        FInputActionValue DummyValue;
        PlayerCamera->InteractableInputHandler->OnInteractionTriggered(DummyValue);
    }
}

void AMainMapPlayerController::OnPossess(APawn* InPawn)
{
	Super::OnPossess(InPawn);

	UE_LOG(LogTemp, Warning, TEXT("[MainMapPlayerController] OnPossess - Reinitializing input settings"));

	// 마우스 이벤트 재설정 (레벨 전환 시 초기화될 수 있음)
	bShowMouseCursor = true;
	bEnableTouchEvents = true;
	bEnableTouchOverEvents = true;
	bEnableClickEvents = true;
	bEnableMouseOverEvents = true;  // 레이캐스트 활성화
	DefaultMouseCursor = EMouseCursor::Default;

	// Input Mode 재설정
	FInputModeGameAndUI InputMode;
	InputMode.SetHideCursorDuringCapture(false);
	SetInputMode(InputMode);

	// PlayerCamera 재초기화
	if (APlayerCamera* PlayerCamera = Cast<APlayerCamera>(InPawn))
	{
		// Collision 및 Input 재설정
		PlayerCamera->OnChangedInputType();
		// SetupPlayerInputComponent는 Pawn Possess 시 자동 호출됨
	}
}
