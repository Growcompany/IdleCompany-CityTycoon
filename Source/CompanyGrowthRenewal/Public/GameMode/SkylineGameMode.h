#pragma once

#include "CoreMinimal.h"
#include "GameFramework/GameModeBase.h"
#include "SkylineGameMode.generated.h"

class ASkylineTowerActor;
class ASkylineCameraPawn;
class UMaterialParameterCollection;

/**
 * SkylineMap 전용 GameMode — 로비·등반·결과가 모두 이 맵 안에서 돈다.
 * 월드 입력은 없다: 카메라 폰은 궤도만 돌고, 커서를 띄운 채 위젯만 입력을 받는다.
 * BeginPlay 에서 맵에 놓인 탑·카메라를 찾아(없으면 만들어) 기본 탑을 최고 층까지 켠 로비 구도로 둔다.
 */
UCLASS()
class COMPANYGROWTHRENEWAL_API ASkylineGameMode : public AGameModeBase
{
	GENERATED_BODY()

public:
	ASkylineGameMode();

	UFUNCTION(BlueprintPure, Category = "Skyline")
	ASkylineTowerActor* GetTower() const { return Tower; }

	UFUNCTION(BlueprintPure, Category = "Skyline")
	ASkylineCameraPawn* GetCameraPawn() const { return CameraPawn; }

	/** 탑을 바꾸고 최고 층까지 켠 로비 구도로 맞춘다(레일 탭·첫 진입 공용). */
	UFUNCTION(BlueprintCallable, Category = "Skyline")
	void ShowTowerLobby(FName TowerKey);

	// 등반 재생용 3D 연출 — 판정은 이미 끝났고, 위젯이 층을 꺼낼 때마다 불·링·카메라만 맞춘다.

	/** 등반 시작: 탑을 FromFloor 까지 켠 상태로 두고 카메라를 등반 구도로 바꾼다. */
	void BeginClimbPresentation(FName TowerKey, int32 FromFloor);

	/** 지금 도전하는 층으로 카메라를 올린다. */
	void FocusClimbFloor(int32 Floor);

	/** 돌파한 층에 불을 켜고(번쩍임) 링을 그 층에 둔다. */
	void MarkClimbFloorCleared(int32 Floor);

	/** 층 돌파 연출(B안): 판 툭 튀기·불꽃·고리 + 카메라 쑤욱·시야 당김(랜드마크 흔들림). 모션 최소화면 각자 건너뛴다. */
	void PlayClimbClearJuice(int32 Floor, bool bLandmark);

	/** 건너뛰기 — 남은 3D 연출(불꽃·고리·카메라 충격)을 즉시 지운다. */
	void CutClimbJuice();

	/** 재생 끝(또는 건너뛰기): 도달 층까지 한 번에 켜고 결과 구도로 뺀다. */
	void ShowClimbResult(int32 ReachedFloor);

protected:
	virtual void BeginPlay() override;
	virtual void StartPlay() override;

	/** 항상 밤 — 창문·장애등 머티리얼이 구독하는 Night_Intensity 값. 메인맵 밤과 같은 1.2. */
	UPROPERTY(EditAnywhere, Category = "Skyline")
	float NightIntensity = 1.2f;

private:
	UPROPERTY(Transient)
	TObjectPtr<ASkylineTowerActor> Tower;

	UPROPERTY(Transient)
	TObjectPtr<ASkylineCameraPawn> CameraPawn;

	UPROPERTY()
	TObjectPtr<UMaterialParameterCollection> WindowLightMPC;

	void ApplyAlwaysNight();
};
