// Fill out your copyright notice in the Description page of Project Settings.

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "Components/TimelineComponent.h"
#include "InteractiveDoorActor.generated.h"

/**
 * 문 액터 C++ 베이스 클래스
 * - BP_Door를 이 클래스로 reparent하면 기존 비주얼 유지 + C++ 제어 가능
 * - 오피스 채용 입장 흐름이 OpenDoorForRecruitment()/CloseDoorForRecruitment()로 연다·닫는다
 * - BeginPlay에서 HingeComponentName에 해당하는 컴포넌트를 자동 탐색
 */
UCLASS()
class COMPANYGROWTHRENEWAL_API AInteractiveDoorActor : public AActor
{
	GENERATED_BODY()

public:
	AInteractiveDoorActor();

	// 채용 입장음은 호출자가 관리한다. 실제 상태가 바뀔 때만 true.
	bool OpenDoorForRecruitment();
	bool CloseDoorForRecruitment();

	// 현재 열림 상태
	UFUNCTION(BlueprintPure, Category = "Door")
	bool IsOpen() const { return bIsOpen; }

	// 수동 상호작용(오버랩+클릭) 허용 여부 — BP 의 키 입력 토글이 읽는다
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Door|Config")
	bool bAllowManualInteraction = true;

protected:
	virtual void BeginPlay() override;
	virtual void Tick(float DeltaTime) override;

	// ── 자동 탐색 설정 ──────────────────────────────
	// BeginPlay에서 이 이름의 컴포넌트를 찾아 HingeComponent에 할당
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Door|Components")
	FName HingeComponentName = TEXT("Chinge");

	// 자동 탐색된 힌지 컴포넌트 (회전 대상)
	UPROPERTY(BlueprintReadOnly, Category = "Door|Components")
	TObjectPtr<USceneComponent> HingeComponent;

	// ── 설정값 ───────────────────────────────────────
	// 문이 열릴 때의 회전 (BP_Door 기본: Yaw 90도)
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Door|Config")
	FRotator DoorOpenRotation = FRotator(0.f, 90.f, 0.f);

	// 애니메이션 소요 시간 (초)
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Door|Config", meta = (ClampMin = "0.1"))
	float OpenDuration = 1.0f;

private:
	bool SetDoorOpen(bool bOpen);
	FTimeline DoorTimeline;

	UPROPERTY()
	TObjectPtr<UCurveFloat> DoorCurve;

	bool bIsOpen = false;

	UFUNCTION()
	void OnTimelineUpdate(float Alpha);

	UFUNCTION()
	void OnTimelineFinished();
};
