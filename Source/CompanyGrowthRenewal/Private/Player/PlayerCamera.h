#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Pawn.h"
#include "InputActionValue.h"
#include "Enum/CompanyType.h"
#include "PlayerCamera.generated.h"

// Components
class USphereComponent;
class USpringArmComponent;
class UCameraComponent;
class UFloatingPawnMovement;

// Handlers
class UMovementInputHandler;
class UBuilderHandler;
class UInteractableInputHandler;
class UPlacementHandler;
class UFocusOcclusionHandler;

// Others
class AMainMapPlayerController;
class UInputMappingContext;
class UInputAction;
class AInteractableBaseActor;

struct FBuildableCardTable;

DECLARE_LOG_CATEGORY_EXTERN(LogInputKey, Log, All);

/**
 * 포커스 글라이드가 "눈으로" 도착했는가.
 *
 * ⚠ 시간 기준이 주(主)다 ― 지수 보간(speed 3.0)에서 완료율은 초기 거리와 무관하게 시간만의 함수라
 * (0.6s = 83%), 절대 거리 임계는 같은 연출이 거리에 따라 1.4~1.8초로 들쭉날쭉해진다.
 * 거리 임계는 짧은 이동이 0.6초를 기다리지 않게 하는 보조 탈출로다.
 */
inline bool ShouldTreatFocusAsSettled(
    bool bTransitioning, float GlideElapsedSeconds, float SettleSeconds,
    float LocationDist, float LocationTolerance,
    float ZoomDiff, float ZoomTolerance)
{
    if (!bTransitioning)
    {
        return true;
    }
    if (GlideElapsedSeconds >= SettleSeconds)
    {
        return true;
    }
    return LocationDist <= LocationTolerance && ZoomDiff <= ZoomTolerance;
}

// 패널이 카메라를 빌려 쓴 뒤 원래 구도로 돌려놓기 위한 스냅샷
struct FOfficeCameraViewState
{
    FVector Location = FVector::ZeroVector;
    float Zoom = 0.f;
    float Yaw = 0.f;
    bool bValid = false;
};

UCLASS()
class COMPANYGROWTHRENEWAL_API APlayerCamera : public APawn
{
    GENERATED_BODY()

    friend class UMovementInputHandler;

public:
    APlayerCamera();

    UFUNCTION()
    void OnChangedInputType();

protected:
    virtual void BeginPlay() override;

    UFUNCTION()
    void OnBeginOverlap(UPrimitiveComponent* OverlappedComponent, AActor* OtherActor, UPrimitiveComponent* OtherComp,
        int32 OtherBodyIndex, bool bFromSweep, const FHitResult& SweepResult);
    UFUNCTION()
    void OnEndOverlap(UPrimitiveComponent* OverlappedComponent, AActor* OtherActor, UPrimitiveComponent* OtherComp,
        int32 OtherBodyIndex);

public:
    virtual void SetupPlayerInputComponent(UInputComponent* PlayerInputComponent) override;

public:
    // Components
    UPROPERTY(VisibleAnywhere, BlueprintReadWrite, Category = "Camera", meta = (AllowPrivateAccess = "true"))
    TObjectPtr<USpringArmComponent> SpringArm;

    UPROPERTY(VisibleAnywhere, BlueprintReadWrite, Category = "Camera", meta = (AllowPrivateAccess = "true"))
    TObjectPtr<UCameraComponent> CameraComponent;

    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Movement", meta = (AllowPrivateAccess = "true"))
    TObjectPtr<UFloatingPawnMovement> MovementComponent;

	// Handler
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Input", meta = (AllowPrivateAccess = "true"))
    TObjectPtr<UMovementInputHandler> MovementInputHandler;

    UPROPERTY(EditAnywhere)
    TObjectPtr<UInteractableInputHandler> InteractableInputHandler = nullptr;

    UPROPERTY(EditAnywhere)
    TObjectPtr<UPlacementHandler> PlacementHandler = nullptr;

    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Camera", meta = (AllowPrivateAccess = "true"))
    TObjectPtr<UFocusOcclusionHandler> FocusOcclusionHandler;

    // SoftMove
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Movement", meta = (AllowPrivateAccess = "true"))
    TObjectPtr<USphereComponent> Collision;

    AMainMapPlayerController* GetPlayerController();

public:
    virtual void Tick(float DeltaTime) override;
    virtual void CalcCamera(float DeltaTime, FMinimalViewInfo& OutResult) override;

    //build
    // TargetPlotId: 시작 부지 시드. 현재 호출부는 전부 None 이고 제약은 bPlotBuildSession 동적 판정이 쥔다(이전 경로만 SetPendingPlotId 직접 사용).
    void BeginBuild(const FBuildableCardTable& buildableInfo, ECompanyType CompanyType = ECompanyType::None, FName TargetPlotId = NAME_None);
    void EndBuild();

    //building click
    void StartBuildingRelocation(AInteractableBaseActor* ExistingBuilding);
    void EndBuildingRelocation();

    // 건물 스킨 패널을 위한 카메라 프레이밍
    // ScreenHeightRatioScale: 건물 화면 점유 비율 배수 (1보다 작으면 카메라가 덜 줌인됨)
    UFUNCTION(BlueprintCallable, Category = "Camera")
    // 반환값 = 최종 카메라 팔길이(arm).
    float FocusOnBuilding(class ABuildingBaseActor* Building, float TopPadding = 50.f, float BottomPadding = 50.f, float ScreenCenterRatioX = 0.5f, float ScreenHeightRatioScale = 1.0f);

    // 건설 배치 시작 시 지정한 실제 카메라 거리로 포커싱하고 배치 입력을 복원한다.
    UFUNCTION(BlueprintCallable, Category = "Camera")
    void FocusOnBuildingForPlacement(class ABuildingBaseActor* Building, float DesiredDistanceCm);

    // FocusOnBuilding 의 프레이밍을 글라이드 없이 그 자리에 정착시킨다 — 레벨 로드 직후처럼
    // "로딩 화면이 걷히는 순간 이미 그 구도" 여야 하는 자리용. 성공 시 true.
    UFUNCTION(BlueprintCallable, Category = "Camera")
    bool SnapFocusOnBuilding(class ABuildingBaseActor* Building, float ScreenCenterRatioX = 0.5f);

    // SnapFocusOnBuilding 의 범용 Actor 판 (FocusOnActor 프레이밍을 즉시 정착). 고스트는 켜지 않는다.
    UFUNCTION(BlueprintCallable, Category = "Camera")
    bool SnapFocusOnActor(AActor* Actor, float ScreenCenterRatioX = 0.5f, float DesiredDistanceCm = 0.f, float DesiredScreenHeightRatio = 0.f);

    // 카메라 전환 중단
    void StopCameraTransition();

    // 포커스 종료 — 가림 고스트 해제와 수평 투영 중심 복원.
    // 패널 NativeOnDeactivated 에서 GoToNormalMode 와 쌍으로 호출할 것.
    UFUNCTION(BlueprintCallable, Category = "Camera")
    void ClearFocusTarget();

    // 물리 위치·줌을 다시 계산하지 않고 가림 판정과 같은 건물의 수평 투영을 복원한다.
    // 자식 모달에서 돌아온 패널의 NativeOnActivated 에서 호출하는 ClearFocusTarget 의 짝.
    UFUNCTION(BlueprintCallable, Category = "Camera")
    void RestoreFocusTarget(AActor* Target);

    // 특정 위치로 카메라 이동
    UFUNCTION(BlueprintCallable, Category = "Camera")
    virtual void FocusOnLocation(const FVector& TargetLocation, float DesiredDistance = 0.f);

    // FocusOnLocation 의 즉시 정착판 — 로딩 화면이 걷히는 순간 이미 그 구도여야 하는 자리용.
    UFUNCTION(BlueprintCallable, Category = "Camera")
    bool SnapFocusOnLocation(const FVector& TargetLocation, float DesiredDistance = 0.f);

    // 범용 Actor 포커스 (바운딩 박스 기반 화면 비율 계산)
    // bTrackOcclusion=false 면 가림 고스트를 켜지 않는다(로딩 뒤 초기 포커스용).
    UFUNCTION(BlueprintCallable, Category = "Camera")
    // DesiredDistanceCm > 0 = 그 **카메라 거리**가 되는 줌을 역산(SocketOffset 후퇴 포함).
    // DesiredScreenHeightRatio > 0 = 화면 세로 점유율로 역산 — FOV·줌범위를 바꿔도 구도가 유지되므로
    // 고정 거리보다 이쪽이 낫다(둘 다 주면 거리가 우선). 0,0 = 내부 바운딩박스 곡선.
    void FocusOnActor(AActor* Actor, float ScreenCenterRatioX = 0.5f, bool bTrackOcclusion = true, float DesiredDistanceCm = 0.f, float DesiredScreenHeightRatio = 0.f);

    // 포커스 글라이드 진행 여부. 도착 델리게이트가 없어 폴링으로 읽는다 ―
    // 플레이어 입력이 StopCameraTransition() 으로 글라이드를 취소할 수 있어 "완료" 통지가 안 오는 경로가 있다
    bool IsTransitioningCamera() const { return bIsTransitioningCamera; }

    // 눈으로 도착했는가. 완료 플래그의 임계(0.1uu / 0.001)는 지수 보간과 만나 시각적 도착보다
    // 2~3초 늦게 떨어져, 그 사이를 기다리면 튜토리얼 설명이 타임아웃으로 날아간다
    bool IsFocusVisuallySettled(float LocationTolerance = 50.f, float ZoomTolerance = 0.01f) const;

    // 글라이드 중이면 도착 목표를 담는다 — 진행 중인 포커스의 중간 지점으로 되돌아가지 않게
    FOfficeCameraViewState CaptureViewState() const;
    void RestoreViewState(const FOfficeCameraViewState& State);

    // 피사체가 화면 가로 Ratio 지점에 오도록 렌즈만 옮긴다. 해제는 ClearFocusTarget()
    void SetFramingCenterRatioX(float Ratio);

protected:
    // 글라이드 시작 단일 지점 — 새 진입점이 생겨도 경과 리셋을 빠뜨리지 않게 여기로 모은다.
    // 리셋을 한 곳이라도 빠뜨리면 이전 글라이드의 경과가 남아 다음 포커스가 즉시 "도착" 판정된다
    void BeginCameraTransition();
    bool ConstrainFocusDestination();

    // 스프링암을 지금 transform 으로 다시 평가해 랙 캐시까지 최종 pose 로 갱신한다.
    // 포즈를 순간이동시킨 뒤 이걸 빠뜨리면 랙이 직전 프레임 위치에서 보간을 시작해 다음 프레임에 한 번 튄다.
    void RefreshCameraRigTransforms();

    // FocusOn* 이 계산해 둔 목표 pose 를 글라이드 없이 적용한다. Snap* 들의 공용 꼬리.
    void SettleFocusImmediately();

    // 카메라 전환 상태
    bool bIsTransitioningCamera = false;
    FVector TargetCameraLocation;
    float TargetZoomValue; // SpringArmLength 대신 ZoomValue 보간
    float CameraTransitionSpeed = 3.0f;

    // 카메라를 옆으로 옮기지 않고 투영 중심을 이동해 건물 높이축의 X를 일정하게 유지한다.
    float HorizontalProjectionOffset = 0.f;
    float TargetHorizontalProjectionOffset = 0.f;
    float FocusHorizontalProjectionOffset = 0.f;
    TWeakObjectPtr<AActor> ProjectionFocusTarget;

    // 현재 글라이드 누적 경과(초). 벽시계 ― 보간 상한(1/30)이 아니라 실제 DeltaTime 을 더한다
    float FocusGlideElapsed = 0.f;

    UPROPERTY(EditAnywhere, Category = "Camera|Focus")
    float FocusVisualSettleSeconds = 0.6f;
};
