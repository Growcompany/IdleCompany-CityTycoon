// Fill out your copyright notice in the Description page of Project Settings.

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "Enum/EmployeeEquipmentTypes.h"
#include "GachaCaptureStage.generated.h"

class USceneCaptureComponent2D;
class USceneComponent;
class USpotLightComponent;
class UPointLightComponent;
class UStaticMeshComponent;
class USkeletalMeshComponent;
class UMaterialInterface;
class UTextureRenderTarget2D;
class AFunnyOfficeworker;
struct FEmployeeInstance;

// 무대 위 애니 모드 — 가챠 리빌=랜덤 댄스, 직원창 히어로 라이브 뷰=제자리 걷기
enum class EStageAnimMode : uint8
{
	Dance,
	Walk,
	// 오버라이드 없음 — MOVE_None 에서 ABP 기본 아이들(숨쉬기). 직원창 히어로 뷰 기본(제자리 걷기는 러닝머신처럼 어색)
	Idle
};

/**
 * 직원 라이브 뷰용 격리 캡처 무대 (가챠 리빌 + 직원창 히어로 공용).
 * 먼 곳(Z=100000)에 스폰 + SceneCapture 의 PRM_UseShowOnlyList 로 라이브 맵을 제외하고
 * 대상 직원(코스메틱 적용)만 찍어 RenderTarget 으로 만든다. RT 알파는 반전(캐릭터=투명) —
 * 소비 위젯이 M_GachaRevealRT(OneMinus a)로 보정해 "캐릭터만 불투명 + 배경 투명" 컷아웃 표시.
 * 캡처는 소비 위젯이 열려있는 동안만 ON(ReleaseShared/EndReveal 에서 정리) — 모바일 성능.
 * 라이브 캡처 무대는 월드 동시 1개 원칙 — AcquireShared/ReleaseShared 로 소비처가 공유(새 홀더가 인계).
 */
UCLASS()
class COMPANYGROWTHRENEWAL_API AGachaCaptureStage : public AActor
{
	GENERATED_BODY()

public:
	AGachaCaptureStage();

	// 결과로 워커 스폰 + 코스메틱 + 애니(댄스/걷기) 시작 + 캡처 ON. 표시용 RT 반환.
	UTextureRenderTarget2D* BeginReveal(const FEmployeeInstance& Employee, EStageAnimMode AnimMode = EStageAnimMode::Dance);

	// [다시뽑기]/선택 변경: 기존 워커 destroy 후 새 대상으로 재구성(RT 재사용).
	UTextureRenderTarget2D* Rebuild(const FEmployeeInstance& Employee, EStageAnimMode AnimMode = EStageAnimMode::Dance);
	bool PreviewEquipmentAppearance(EEmployeeEquipmentSlot EquipmentSlot, EEquipmentAppearanceMode Mode, FName AppearanceId);
	void ClearEquipmentAppearancePreview();
	// 현재 소유자의 단일 직원 라이브 뷰만 수평 회전한다.
	bool RotatePreview(const UObject* Holder, float DeltaYaw);

	// 위젯 닫힐 때: 캡처 OFF + 워커/무대 정리.
	void EndReveal();

	// 살아있는 공유 무대를 인계받거나 스폰 — 매프레임 캡처 중복 방지(동시 1개)
	static AGachaCaptureStage* AcquireShared(UObject* Holder, UWorld* World, TSubclassOf<AGachaCaptureStage> StageClass);

	// Holder 가 현재 소유자일 때만 EndReveal — 다른 소비처가 인계했으면 no-op(그쪽이 반납)
	void ReleaseShared(const UObject* Holder);

	bool IsHeldBy(const UObject* Holder) const { return HolderWeak.Get() == Holder; }

	// 에디터/배치 인스턴스에서 ShowOnly(this) + 매프레임 캡처 → BP 뷰포트에서 프리뷰 직원이 RT 에 실시간으로 보임(프레이밍 튜닝용)
	virtual void OnConstruction(const FTransform& Transform) override;

protected:
	UPROPERTY(VisibleAnywhere, Category = "Stage") USceneCaptureComponent2D* Capture;
	UPROPERTY(VisibleAnywhere, Category = "Stage") USceneComponent* WorkerAnchor;   // 워커 스폰 위치
	UPROPERTY(VisibleAnywhere, Category = "Stage") USpotLightComponent* KeyLight;   // 격리 무대 키라이트
	UPROPERTY(VisibleAnywhere, Category = "Stage") UPointLightComponent* FillLight; // 전면 필 — 그늘부 컷아웃 임계값 확보(균일 밝힘)
	// 에디터 전용 프리뷰 직원 — 뷰포트에서 카메라/라이트 프레이밍 잡는 기준(런타임엔 숨김, 진짜 직원이 들어감)
	UPROPERTY(VisibleAnywhere, Category = "Stage") USkeletalMeshComponent* PreviewWorker;

	// 스폰할 스틱워커 BP. 생성자에서 BP_FunnyOfficeworker 자동 지정(수동 설정 불필요, BP 만들 필요 없음).
	UPROPERTY(EditDefaultsOnly, Category = "Stage") TSubclassOf<AFunnyOfficeworker> WorkerClass;

	UPROPERTY(EditDefaultsOnly, Category = "Stage") int32 RTWidth = 512;
	UPROPERTY(EditDefaultsOnly, Category = "Stage") int32 RTHeight = 640;

private:
	UPROPERTY() TArray<AFunnyOfficeworker*> CurrentWorkers; // 무대 위 워커(최대 1명)
	UPROPERTY() UTextureRenderTarget2D* RT = nullptr;

	// 현재 소유 소비처 (직원창/가챠 위젯) — ReleaseShared 판정용
	TWeakObjectPtr<const UObject> HolderWeak;

	AFunnyOfficeworker* SpawnAndDress(const FEmployeeInstance& Employee, EStageAnimMode AnimMode);
	void RefreshShowOnly();
	void DestroyCurrentWorkers();
	// BeginReveal 의 노출/CaptureSource/ShowFlags 불변식(결정성 계약, 룩 노브 아님)
	void ApplyCaptureInvariants();
};
