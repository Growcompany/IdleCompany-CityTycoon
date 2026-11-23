#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "FactoryLaborerViewComponent.generated.h"

class ABrickFactory;

DECLARE_MULTICAST_DELEGATE_OneParam(FOnFactoryLaborerViewChanged, bool /*bOnScreen*/);

/**
 * 공장 부지(잡부가 걷는 영역)가 로컬 플레이어 화면 안에 있는지 프레임마다 한 번 판정한다.
 * 카메라 갱신 뒤(TG_PostUpdateWork)에 판정하므로 같은 프레임에 그려질 화면을 기준으로 바뀐다.
 * 판정할 화면이 없으면(뷰포트 없음·투영 실패) 화면 안으로 본다 — 잡부 이동을 멈추지 않는다.
 */
UCLASS(ClassGroup=(Factory))
class COMPANYGROWTHRENEWAL_API UFactoryLaborerViewComponent : public UActorComponent
{
	GENERATED_BODY()
public:
	UFactoryLaborerViewComponent();
	virtual void TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction) override;

	bool IsOnScreen() const { return bOnScreen; }

	// 잡부가 있을 때만 판정한다. 끌 때는 화면 안으로 되돌려 다음에 오는 잡부가 바로 움직이게 한다.
	void SetMonitoring(bool bEnable);

	FOnFactoryLaborerViewChanged OnViewChanged;

private:
	bool TryEvaluateOnScreen(const ABrickFactory& Factory, bool& bOutOnScreen);

	bool bOnScreen = true;

	// 부지 사각형은 공장 액터 변환에만 의존하므로 변환이 바뀔 때만 다시 계산한다.
	bool bFootprintCached = false;
	FTransform FootprintSourceTransform = FTransform::Identity;
	FVector FootprintCenter = FVector::ZeroVector;
	FVector2D FootprintHalfExtent = FVector2D::ZeroVector;
};
