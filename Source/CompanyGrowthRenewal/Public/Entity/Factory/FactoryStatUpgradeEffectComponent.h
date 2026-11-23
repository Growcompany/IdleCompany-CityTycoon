#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "Data/FactorySaveData.h"
#include "FactoryStatUpgradeEffectComponent.generated.h"

class ABrickLaborer;
class UNiagaraComponent;

/** Stat purchases display rising factory streaks and selected worker auras. */
UCLASS(ClassGroup=(Factory))
class COMPANYGROWTHRENEWAL_API UFactoryStatUpgradeEffectComponent : public UActorComponent
{
	GENERATED_BODY()

public:
	UFactoryStatUpgradeEffectComponent();

	void Play(EFactoryUpgradeType UpgradeType, const TArray<ABrickLaborer*>& Laborers);
	void Cancel();
	bool IsPlaying() const { return bPlaying; }

	virtual void TickComponent(float DeltaTime, ELevelTick TickType,
		FActorComponentTickFunction* ThisTickFunction) override;

protected:
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;

private:
	void SpawnWorkerEffects();

	TArray<TWeakObjectPtr<ABrickLaborer>> Targets;
	TArray<TWeakObjectPtr<UNiagaraComponent>> ActiveEffects;
	EFactoryUpgradeType ActiveType = EFactoryUpgradeType::HoldProductionSpeed;
	float Elapsed = 0.f;
	bool bPlaying = false;
	bool bSpawned = false;
	bool bEmissionStopped = false;
};
