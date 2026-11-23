#pragma once

#include "CoreMinimal.h"
#include "GameFramework/PlayerController.h"
#include "Player/InputTypeManager.h"
#include "MainMapPlayerController.generated.h"

UENUM()
enum class EInputMode
{
    Normal,        
    BuildPlace,
    BuildingClick,
    Factory,    
    UI            
};

class APlayerCamera;
struct FInteractableInfo;

UCLASS()
class COMPANYGROWTHRENEWAL_API AMainMapPlayerController : public APlayerController
{
    GENERATED_BODY()

private:
    UPROPERTY()
    EInputMode CurrentInputMode = EInputMode::Normal;

public:
    AMainMapPlayerController();

    // Input Mode 관리
    UFUNCTION(BlueprintCallable)
    void SetGameInputMode(EInputMode NewMode);
    
    // 모드별 시작/종료
    UFUNCTION(BlueprintCallable)
    void GoToNormalMode();
    void GoToUIMode();
    void GoToBuildPlaceMode();
    void GoToFactoryMode();

    EInputMode GetCurrentInputMode() const { return CurrentInputMode; }
    EInputType GetCurrentInputType() const { return UInputTypeManager::GetPlatformInputType(); }

public:
    // 터치 이벤트 핸들러
    UFUNCTION()
    void OnTouchPressed(ETouchIndex::Type FingerIndex, FVector Location);

    UFUNCTION()
    void OnTouchReleased(ETouchIndex::Type FingerIndex, FVector Location);

    UFUNCTION()
    void OnTouchMoved(ETouchIndex::Type FingerIndex, FVector Location);

private:
    // 터치 상태 추적. 탭/홀드 판정은 시간 배속(오피스 2배속 등)과 무관해야 하므로 실제 시간으로 잰다.
    double TouchStartTime = 0.0;
    FVector2D TouchStartLocation = FVector2D::ZeroVector;
    bool bIsTouchActive = false;

    // 첫 손가락 제스처 도중 다른 손가락이 닿았는지. 핀치 같은 멀티터치 제스처는 떼어도 탭으로 처리하지 않는다.
    bool bTouchGestureHadMultiTouch = false;
    bool IsSecondaryTouchDown() const;

protected:
    virtual void BeginPlay() override;
    virtual void SetupInputComponent() override;
    virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;
    virtual void OnPossess(APawn* InPawn) override;

private:
    UPROPERTY()
    TObjectPtr<APlayerCamera> CameraPawn = nullptr;
};
