#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Pawn.h"
#include "Math/RandomStream.h"
#include "SkylineCameraPawn.generated.h"

class UCameraComponent;

UENUM(BlueprintType)
enum class ESkylineCamMode : uint8
{
	Lobby,
	Climb,
	Result
};

/**
 * SkylineMap 카메라 — 탑 중심 궤도. 입력 바인딩 없음(화면은 UI 로만 조작).
 * 높이 = 목표 층 Z + 모드별 오프셋으로 보간. 결과 모드는 몸통 시작면부터 목표 층까지 한 화면에 담는다.
 * 모션 최소화 설정이면 회전을 멈추고 높이만 움직인다.
 * 등반 중 높이는 스프링(층 돌파 순간 위로 속도 충격 → 살짝 지나쳤다 내려앉음) + 시야 당김·랜드마크 흔들림(층 돌파 연출 B안).
 */
UCLASS()
class COMPANYGROWTHRENEWAL_API ASkylineCameraPawn : public APawn
{
	GENERATED_BODY()

public:
	ASkylineCameraPawn();

	UFUNCTION(BlueprintCallable, Category = "Skyline|Camera")
	void SetMode(ESkylineCamMode InMode);

	UFUNCTION(BlueprintPure, Category = "Skyline|Camera")
	ESkylineCamMode GetMode() const { return Mode; }

	/** 따라갈 층의 월드 Z(보통 ASkylineTowerActor::GetFloorWorldZ). */
	UFUNCTION(BlueprintCallable, Category = "Skyline|Camera")
	void SetTargetFloorZ(float Z);

	/**
	 * 궤도 중심(탑 축 XY)과 결과 화면 맞춤 범위. BodyBaseZ = 아래 끝,
	 * 목표 층이 TopFloorZ(맨 위 층)에 닿으면 위 끝을 TowerTopZ(왕관·첨탑 끝)까지 넓힌다.
	 */
	UFUNCTION(BlueprintCallable, Category = "Skyline|Camera")
	void SetOrbitCenter(FVector CenterXY, float BodyBaseZ, float InTopFloorZ, float InTowerTopZ);

	/** 보간 없이 지금 목표 자세로 맞춘다(첫 화면·탑 전환). */
	UFUNCTION(BlueprintCallable, Category = "Skyline|Camera")
	void SnapToGoal();

	/** 층 돌파 순간: 위로 쑤욱(스프링 속도 충격) + 시야 당김, 랜드마크면 흔들림까지. 등반 모드·모션 최소화 꺼짐일 때만. */
	void PlayClimbSurge(bool bLandmark);

	/** 건너뛰기·결과 전환 — 남은 충격·당김·흔들림을 즉시 지운다. */
	void CancelClimbSurge();

	// ===== 노브 =====
	/** 로비 궤도 회전 속도(rad/s). */
	UPROPERTY(EditAnywhere, Category = "Skyline|Camera")
	float LobbyYawSpeed = 0.07f;

	/** 등반 궤도 회전 속도(rad/s). 0.42 는 어지럽다는 사용자 피드백으로 약 1/4(2026-10-27). */
	UPROPERTY(EditAnywhere, Category = "Skyline|Camera")
	float ClimbYawSpeed = 0.10f;

	UPROPERTY(EditAnywhere, Category = "Skyline|Camera")
	float ResultYawSpeed = 0.07f;

	/** 시안 반지름 62/46/70 을 탑 폭 9 기준 비율로 cm 환산(탑 폭 3000cm). */
	UPROPERTY(EditAnywhere, Category = "Skyline|Camera", meta = (ClampMin = "100"))
	float LobbyDistCm = 20700.0f;

	UPROPERTY(EditAnywhere, Category = "Skyline|Camera", meta = (ClampMin = "100"))
	float ClimbDistCm = 15300.0f;

	UPROPERTY(EditAnywhere, Category = "Skyline|Camera", meta = (ClampMin = "100"))
	float ResultDistCm = 23300.0f;

	/** 카메라 높이 = 목표 층 + 오프셋(로비). 바라보는 점은 LookOffset. */
	UPROPERTY(EditAnywhere, Category = "Skyline|Camera")
	float HeightOffsetCm = 2330.0f;

	UPROPERTY(EditAnywhere, Category = "Skyline|Camera")
	float LookOffsetCm = 2000.0f;

	UPROPERTY(EditAnywhere, Category = "Skyline|Camera")
	float ClimbHeightOffsetCm = 1330.0f;

	/** 등반 중 보는 점 = 목표 층 + 이 값. 음수 = 층보다 아래를 봐서 층이 화면 가운데 약간 위(약 45%)에 온다 — 위 큰 층수와 아래 막대·카드 사이 가운데(2026-10-27 사용자). */
	UPROPERTY(EditAnywhere, Category = "Skyline|Camera")
	float ClimbLookOffsetCm = -650.0f;

	/** 1/s. 높이 보간 속도(로비·결과). 등반은 ClimbHeightLerpSpeed. */
	UPROPERTY(EditAnywhere, Category = "Skyline|Camera", meta = (ClampMin = "0.1"))
	float HeightLerpSpeed = 2.5f;

	UPROPERTY(EditAnywhere, Category = "Skyline|Camera", meta = (ClampMin = "0.1"))
	float ClimbHeightLerpSpeed = 5.0f;

	UPROPERTY(EditAnywhere, Category = "Skyline|Camera", meta = (ClampMin = "0.1"))
	float DistLerpSpeed = 2.0f;

	// ===== 등반 돌파 연출(시안 B: 단위 1 = 층 높이 0.62 → 220cm 기준 약 355cm) =====
	/** 1/s². 등반 높이 스프링 강성(시안 70). */
	UPROPERTY(EditAnywhere, Category = "Skyline|Climb Juice", meta = (ClampMin = "1"))
	float ClimbSpringStiffness = 70.0f;

	/** 1/s. 등반 높이 스프링 감쇠(시안 12 — 감쇠비 약 0.72, 한 번 살짝 지나침). */
	UPROPERTY(EditAnywhere, Category = "Skyline|Climb Juice", meta = (ClampMin = "0"))
	float ClimbSpringDamping = 12.0f;

	/** cm/s. 일반 층 돌파 속도 충격(시안 9단위/s × 355). */
	UPROPERTY(EditAnywhere, Category = "Skyline|Climb Juice")
	float SurgeVelocityCm = 3195.0f;

	/** cm/s. 랜드마크 돌파 속도 충격(시안 16단위/s × 355). */
	UPROPERTY(EditAnywhere, Category = "Skyline|Climb Juice")
	float LandmarkSurgeVelocityCm = 5680.0f;

	/** 도. 시야 당김 = 세로 시야각에서 빼는 값(시안 fovKick 1 × 2.6). */
	UPROPERTY(EditAnywhere, Category = "Skyline|Climb Juice")
	float FovPunchDeg = 2.6f;

	/** 랜드마크 시야 당김 배수(시안 1.4 → 3.64도). */
	UPROPERTY(EditAnywhere, Category = "Skyline|Climb Juice")
	float LandmarkFovPunchMul = 1.4f;

	/** 1/s. 시야 당김이 원복되는 비율(시안 4.5). */
	UPROPERTY(EditAnywhere, Category = "Skyline|Climb Juice", meta = (ClampMin = "0.1"))
	float FovPunchRecoverPerSec = 4.5f;

	UPROPERTY(EditAnywhere, Category = "Skyline|Climb Juice", meta = (ClampMin = "0"))
	float LandmarkShakeSeconds = 0.26f;

	/** cm/s. 흔들림 폭 = 남은 시간 × 이 값(시안 1.6단위 × 355 → 시작 폭 약 148cm = ±74). */
	UPROPERTY(EditAnywhere, Category = "Skyline|Climb Juice", meta = (ClampMin = "0"))
	float LandmarkShakeCmPerSec = 568.0f;

	/** Hz. 흔들림 무작위 값을 뽑는 빈도 — 프레임마다 새로 뽑으면 고주사율에서 떨림이 번진다, 그 사이는 보간. */
	UPROPERTY(EditAnywhere, Category = "Skyline|Climb Juice", meta = (ClampMin = "1"))
	float LandmarkShakeSampleHz = 30.0f;

	/** 화면 세로 시야각(도). 가로 시야각은 화면비에서 매 프레임 계산 — 넓은 화면일수록 옆이 더 보인다. */
	UPROPERTY(EditAnywhere, Category = "Skyline|Camera", meta = (ClampMin = "10", ClampMax = "120"))
	float VerticalFovDeg = 36.0f;

	/** 카메라가 내려갈 수 있는 최저 높이(몸통 시작면 기준 cm). */
	UPROPERTY(EditAnywhere, Category = "Skyline|Camera")
	float MinFocusHeightCm = 1240.0f;

	/** 결과 화면에서 켜진 구간 위아래로 남기는 여백 비율. */
	UPROPERTY(EditAnywhere, Category = "Skyline|Camera")
	float ResultFramePadding = 0.18f;

protected:
	virtual void BeginPlay() override;
	virtual void Tick(float DeltaSeconds) override;

private:
	UPROPERTY(VisibleAnywhere, Category = "Skyline|Camera")
	TObjectPtr<UCameraComponent> Camera;

	ESkylineCamMode Mode = ESkylineCamMode::Lobby;
	FVector OrbitCenter = FVector::ZeroVector;
	float BaseZ = 0.0f;
	float TopFloorZ = 0.0f;
	float TowerTopZ = 0.0f;
	float TargetFloorZ = 0.0f;
	float Yaw = 0.6f;
	float CurrentFocusZ = 0.0f;
	float CurrentDist = 20700.0f;
	float CurrentHeightOffset = 2330.0f;
	float CurrentLookOffset = 2000.0f;
	float CurrentVerticalDeg = 36.0f;
	bool bHasSnapped = false;
	float FocusVelocity = 0.0f;
	float FovPunch = 0.0f;
	float ShakeLeft = 0.0f;
	float ShakeSampleClock = 0.0f;
	FVector2D ShakeFrom = FVector2D::ZeroVector;
	FVector2D ShakeTo = FVector2D::ZeroVector;
	/** 이번 프레임 흔들림(-0.5~0.5 단위 · 궤도 접선 X / 위 Y) — 폭은 ApplyPose 에서 곱한다. */
	FVector2D ShakeUnit = FVector2D::ZeroVector;
	FRandomStream ShakeRng = FRandomStream(0x5C1E);

	void ComputeGoal(float& OutFocusZ, float& OutDist, float& OutHeightOffset, float& OutLookOffset) const;
	float ComputeGoalVerticalFov(float Dist) const;
	/** 결과 화면에서 담을 높이(몸통 시작면 기준). */
	float GetResultSpan() const;
	float GetYawSpeed() const;
	float GetAspectRatio() const;
	void ApplyPose();
};
