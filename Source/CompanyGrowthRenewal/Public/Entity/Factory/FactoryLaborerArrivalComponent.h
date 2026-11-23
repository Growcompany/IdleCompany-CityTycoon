#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "FactoryLaborerArrivalComponent.generated.h"

class ABrickLaborer;
class UNiagaraComponent;

/** 구매한 인부에게 출근 오라를 표시한다. 생산과 보행에는 관여하지 않는다. */
UCLASS(ClassGroup=(Factory))
class COMPANYGROWTHRENEWAL_API UFactoryLaborerArrivalComponent : public UActorComponent
{
	GENERATED_BODY()
public:
	UFactoryLaborerArrivalComponent();
	void Play(const TArray<ABrickLaborer*>& NewLaborers);
	void Cancel();
	virtual void TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction) override;

	UFUNCTION(BlueprintPure, Category="Factory|Laborer Arrival")
	int32 GetActiveBurstCount() const { return Bursts.Num(); }
	UFUNCTION(BlueprintPure, Category="Factory|Laborer Arrival")
	int32 GetPendingFeedbackCount() const { return PendingFeedbackCount; }

protected:
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;

private:
	struct FBurst
	{
		TWeakObjectPtr<ABrickLaborer> Laborer;
		TWeakObjectPtr<UNiagaraComponent> Effect;
		float Age = 0.f;
		bool bStarted = false;
		bool bStoppedEmitting = false;
	};
	void StartBurst(FBurst& Burst);
	void StopBurst(FBurst& Burst);
	void FlushFeedback();

	TArray<FBurst> Bursts;
	TWeakObjectPtr<ABrickLaborer> FeedbackTarget;
	int32 PendingFeedbackCount = 0;
	float FeedbackCooldown = 0.f;
};
