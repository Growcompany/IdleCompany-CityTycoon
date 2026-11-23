// Fill out your copyright notice in the Description page of Project Settings.

#pragma once

#include "CoreMinimal.h"
#include "UObject/WeakObjectPtrTemplates.h"

class AMainMapPlayerController;

class CoordinateUtils
{

private:
	// 레벨 전환으로 컨트롤러가 사라져도 이전 월드의 객체를 가리키지 않도록 약한 참조로 둔다.
	static TWeakObjectPtr<AMainMapPlayerController> PlayerController;
	static AMainMapPlayerController* GetPlayerController();
	static FVector2D LastTouchEventPosition;

public:
	static void SetPlayerController(AMainMapPlayerController* Controller);

	// 등록된 컨트롤러가 Controller 일 때만 비운다 — 새 월드에서 먼저 등록된 컨트롤러를 지우지 않는다.
	static void ClearPlayerController(const AMainMapPlayerController* Controller);

	// 짧은 탭은 누름·뗌이 한 프레임에 들어와 처리 시점의 터치 상태가 이미 '뗌'이다 — 이벤트가 준 위치를 기억해 둔다.
	static void RecordTouchEventPosition(const FVector2D& ScreenPos)
	{
		LastTouchEventPosition = ScreenPos;
	}
	static FVector2D GetLastTouchEventPosition() { return LastTouchEventPosition; }

	// 등록된 컨트롤러가 없으면 (0,0) 을 돌려준다.
	static FVector2D GetViewportCenter();
	static void ProjectViewportCenterToGroundPlane(FVector& IntersectionPos);
	static bool ProjectScreenPosToGroundPlane(FVector2D ScreenPos, FVector& IntersectionPos);
	static bool ProjectTouchToGroundPlane(FVector2D& ScreenPos, FVector& IntersectionPos);
	// 두 번째 손가락이 닿아 있지 않으면 true. 등록된 컨트롤러가 없으면 멀티터치를 알 수 없으므로 true.
	static bool SingleTouchCheck();
	static FVector SteppedPosition(const FVector& position);
};
