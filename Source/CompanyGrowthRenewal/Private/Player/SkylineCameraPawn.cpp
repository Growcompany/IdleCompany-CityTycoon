#include "Player/SkylineCameraPawn.h"

#include "Camera/CameraComponent.h"
#include "Engine/Engine.h"
#include "Engine/GameViewportClient.h"
#include "Manager/SettingsManagerSubsystem.h"

namespace SkylineCameraLocal
{
	constexpr float ResultMaxDistCm = 28000.0f;   // 바깥 링 배경(가장 가까운 벽 29000) 안쪽에 머문다
	constexpr float ResultMaxVerticalFovDeg = 60.0f;
	constexpr float ResultHeightRatio = 0.12f;
}

using namespace SkylineCameraLocal;

ASkylineCameraPawn::ASkylineCameraPawn()
{
	PrimaryActorTick.bCanEverTick = true;
	AutoPossessPlayer = EAutoReceiveInput::Disabled;

	Camera = CreateDefaultSubobject<UCameraComponent>(TEXT("Camera"));
	SetRootComponent(Camera);
	Camera->bConstrainAspectRatio = false;
	Camera->SetFieldOfView(60.0f);
	// 돌파 쑤욱·흔들림이 PC 기본 모션 블러로 화면 전체를 번지게 했다(모바일은 원래 없음) — 이 카메라만 끈다
	Camera->PostProcessSettings.bOverride_MotionBlurAmount = true;
	Camera->PostProcessSettings.MotionBlurAmount = 0.0f;
}

void ASkylineCameraPawn::BeginPlay()
{
	Super::BeginPlay();
	CurrentDist = LobbyDistCm;
	CurrentHeightOffset = HeightOffsetCm;
	CurrentLookOffset = LookOffsetCm;
}

void ASkylineCameraPawn::SetMode(ESkylineCamMode InMode)
{
	Mode = InMode;
}

void ASkylineCameraPawn::SetTargetFloorZ(float Z)
{
	TargetFloorZ = Z;
}

void ASkylineCameraPawn::PlayClimbSurge(bool bLandmark)
{
	if (Mode != ESkylineCamMode::Climb || USettingsManagerSubsystem::IsReduceMotion(this))
	{
		return;
	}
	FocusVelocity += bLandmark ? LandmarkSurgeVelocityCm : SurgeVelocityCm;
	FovPunch = bLandmark ? LandmarkFovPunchMul : 1.0f;
	if (bLandmark)
	{
		ShakeLeft = LandmarkShakeSeconds;
		ShakeSampleClock = 0.0f;
		ShakeFrom = FVector2D::ZeroVector;
		ShakeTo = FVector2D(ShakeRng.FRand() - 0.5f, ShakeRng.FRand() - 0.5f);
	}
}

void ASkylineCameraPawn::CancelClimbSurge()
{
	FocusVelocity = 0.0f;
	FovPunch = 0.0f;
	ShakeLeft = 0.0f;
	ShakeUnit = FVector2D::ZeroVector;
}

void ASkylineCameraPawn::SetOrbitCenter(FVector CenterXY, float BodyBaseZ, float InTopFloorZ, float InTowerTopZ)
{
	OrbitCenter = FVector(CenterXY.X, CenterXY.Y, 0.0f);
	BaseZ = BodyBaseZ;
	TopFloorZ = InTopFloorZ;
	TowerTopZ = InTowerTopZ;
}

float ASkylineCameraPawn::GetResultSpan() const
{
	// 꼭대기 층까지 켜졌으면 왕관·첨탑까지 한 화면에
	const bool bReachedTop = TopFloorZ > BaseZ && TargetFloorZ >= TopFloorZ - 1.0f;
	const float TopZ = bReachedTop ? FMath::Max(TargetFloorZ, TowerTopZ) : TargetFloorZ;
	return FMath::Max(MinFocusHeightCm, TopZ - BaseZ) * (1.0f + ResultFramePadding);
}

float ASkylineCameraPawn::GetAspectRatio() const
{
	FVector2D ViewSize(16.0f, 9.0f);
	if (GEngine && GEngine->GameViewport)
	{
		GEngine->GameViewport->GetViewportSize(ViewSize);
	}
	return ViewSize.Y > 1.0 ? static_cast<float>(ViewSize.X / ViewSize.Y) : 16.0f / 9.0f;
}

void ASkylineCameraPawn::ComputeGoal(float& OutFocusZ, float& OutDist, float& OutHeightOffset, float& OutLookOffset) const
{
	const float MinFocus = BaseZ + MinFocusHeightCm;
	switch (Mode)
	{
	case ESkylineCamMode::Climb:
		OutFocusZ = FMath::Max(MinFocus, TargetFloorZ);
		OutDist = ClimbDistCm;
		OutHeightOffset = ClimbHeightOffsetCm;
		OutLookOffset = ClimbLookOffsetCm;
		break;
	case ESkylineCamMode::Result:
	{
		// 몸통 시작면 ~ 목표 층을 한 화면에: 가운데를 보고, 높이에 맞춰 뒤로 뺀다
		const float Span = GetResultSpan();
		const float HalfTan = FMath::Tan(FMath::DegreesToRadians(VerticalFovDeg * 0.5f));
		OutFocusZ = BaseZ + Span * 0.5f;
		OutDist = FMath::Clamp(Span * 0.5f / HalfTan, ResultDistCm, ResultMaxDistCm);
		OutHeightOffset = Span * ResultHeightRatio;
		OutLookOffset = 0.0f;
		break;
	}
	case ESkylineCamMode::Lobby:
	default:
		OutFocusZ = FMath::Max(MinFocus, TargetFloorZ);
		OutDist = LobbyDistCm;
		OutHeightOffset = HeightOffsetCm;
		OutLookOffset = LookOffsetCm;
		break;
	}
}

float ASkylineCameraPawn::GetYawSpeed() const
{
	switch (Mode)
	{
	case ESkylineCamMode::Climb: return ClimbYawSpeed;
	case ESkylineCamMode::Result: return ResultYawSpeed;
	case ESkylineCamMode::Lobby:
	default: return LobbyYawSpeed;
	}
}

float ASkylineCameraPawn::ComputeGoalVerticalFov(float Dist) const
{
	if (Mode != ESkylineCamMode::Result)
	{
		return VerticalFovDeg;
	}
	// 켜진 구간이 거리 상한 안에 다 안 들어오면 세로 시야를 넓힌다
	const float Span = GetResultSpan();
	const float NeededDeg = FMath::RadiansToDegrees(2.0f * FMath::Atan(Span * 0.5f / FMath::Max(1.0f, Dist)));
	return FMath::Clamp(NeededDeg, VerticalFovDeg, ResultMaxVerticalFovDeg);
}

void ASkylineCameraPawn::SnapToGoal()
{
	ComputeGoal(CurrentFocusZ, CurrentDist, CurrentHeightOffset, CurrentLookOffset);
	CurrentVerticalDeg = ComputeGoalVerticalFov(CurrentDist);
	CancelClimbSurge();
	bHasSnapped = true;
	ApplyPose();
}

void ASkylineCameraPawn::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);

	const float Dt = FMath::Min(DeltaSeconds, 0.05f);
	if (!bHasSnapped)
	{
		SnapToGoal();
	}
	const bool bReduceMotion = USettingsManagerSubsystem::IsReduceMotion(this);
	if (!bReduceMotion)
	{
		Yaw = FMath::Fmod(Yaw + Dt * GetYawSpeed(), 2.0f * PI);
	}

	float GoalFocus = 0.0f;
	float GoalDist = 0.0f;
	float GoalHeight = 0.0f;
	float GoalLook = 0.0f;
	ComputeGoal(GoalFocus, GoalDist, GoalHeight, GoalLook);
	const float HeightAlpha = FMath::Min(1.0f, Dt * (Mode == ESkylineCamMode::Climb ? ClimbHeightLerpSpeed : HeightLerpSpeed));
	const float DistAlpha = FMath::Min(1.0f, Dt * DistLerpSpeed);
	if (Mode == ESkylineCamMode::Climb && !bReduceMotion)
	{
		// 시안 tick 과 같은 반암시적 오일러 — dt 상한 0.05 에서 ω·dt ≈ 0.42 로 안정
		FocusVelocity += ((GoalFocus - CurrentFocusZ) * ClimbSpringStiffness - FocusVelocity * ClimbSpringDamping) * Dt;
		CurrentFocusZ += FocusVelocity * Dt;
	}
	else
	{
		FocusVelocity = 0.0f;
		CurrentFocusZ += (GoalFocus - CurrentFocusZ) * HeightAlpha;
	}
	FovPunch = bReduceMotion ? 0.0f : FMath::Max(0.0f, FovPunch - Dt * FovPunchRecoverPerSec);
	ShakeLeft = bReduceMotion ? 0.0f : FMath::Max(0.0f, ShakeLeft - Dt);
	if (ShakeLeft > 0.0f)
	{
		const float Interval = 1.0f / FMath::Max(LandmarkShakeSampleHz, 1.0f);
		ShakeSampleClock += Dt;
		while (ShakeSampleClock >= Interval)
		{
			ShakeSampleClock -= Interval;
			ShakeFrom = ShakeTo;
			ShakeTo = FVector2D(ShakeRng.FRand() - 0.5f, ShakeRng.FRand() - 0.5f);
		}
		ShakeUnit = FMath::Lerp(ShakeFrom, ShakeTo, ShakeSampleClock / Interval);
	}
	else
	{
		ShakeUnit = FVector2D::ZeroVector;
	}
	CurrentHeightOffset += (GoalHeight - CurrentHeightOffset) * HeightAlpha;
	CurrentLookOffset += (GoalLook - CurrentLookOffset) * HeightAlpha;
	CurrentDist += (GoalDist - CurrentDist) * DistAlpha;
	CurrentVerticalDeg += (ComputeGoalVerticalFov(GoalDist) - CurrentVerticalDeg) * DistAlpha;
	ApplyPose();
}

void ASkylineCameraPawn::ApplyPose()
{
	FVector Eye = OrbitCenter + FVector(FMath::Cos(Yaw) * CurrentDist, FMath::Sin(Yaw) * CurrentDist,
		CurrentFocusZ + CurrentHeightOffset);
	const FVector LookAt(OrbitCenter.X, OrbitCenter.Y, CurrentFocusZ + CurrentLookOffset);
	if (ShakeLeft > 0.0f)
	{
		// 시안처럼 눈 위치만 흔든다(보는 점 고정) — 궤도 접선 방향 좌우 + 위아래
		const float Amp = ShakeLeft * LandmarkShakeCmPerSec;
		const FVector Tangent(-FMath::Sin(Yaw), FMath::Cos(Yaw), 0.0f);
		Eye += Tangent * (ShakeUnit.X * Amp) + FVector(0.0f, 0.0f, ShakeUnit.Y * Amp);
	}
	SetActorLocationAndRotation(Eye, (LookAt - Eye).Rotation());

	// 세로 시야각 고정 → 가로는 화면비로 매 프레임 계산
	const float HalfV = FMath::DegreesToRadians(FMath::Max(10.0f, CurrentVerticalDeg - FovPunch * FovPunchDeg) * 0.5f);
	const float HorizontalDeg = FMath::RadiansToDegrees(2.0f * FMath::Atan(FMath::Tan(HalfV) * GetAspectRatio()));
	Camera->SetFieldOfView(FMath::Clamp(HorizontalDeg, 10.0f, 170.0f));
}
