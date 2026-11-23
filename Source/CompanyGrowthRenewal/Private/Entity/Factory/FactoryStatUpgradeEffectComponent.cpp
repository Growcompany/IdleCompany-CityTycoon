#include "Entity/Factory/FactoryStatUpgradeEffectComponent.h"

#include "Entity/Factory/BrickFactory.h"
#include "Entity/Factory/BrickLaborer.h"
#include "Engine/GameInstance.h"
#include "Engine/World.h"
#include "GameFramework/PlayerController.h"
#include "Manager/SettingsManagerSubsystem.h"
#include "Manager/TableManagerSubsystem.h"
#include "NiagaraComponent.h"
#include "NiagaraFunctionLibrary.h"
#include "NiagaraSystem.h"
#include "Table/VFXTable.h"

namespace
{
	constexpr float StatStreakLifeSeconds = 2.8f;
	constexpr float StatStreakEmissionSeconds = 1.8f;
	constexpr int32 MaximumWorkerAuras = 4;
}

UFactoryStatUpgradeEffectComponent::UFactoryStatUpgradeEffectComponent()
{
	PrimaryComponentTick.bCanEverTick = true;
	PrimaryComponentTick.bStartWithTickEnabled = false;
}

void UFactoryStatUpgradeEffectComponent::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	Cancel();
	Super::EndPlay(EndPlayReason);
}

void UFactoryStatUpgradeEffectComponent::Play(EFactoryUpgradeType UpgradeType,
	const TArray<ABrickLaborer*>& Laborers)
{
	ABrickFactory* Factory = Cast<ABrickFactory>(GetOwner());
	if (!IsValid(Factory) || Factory->IsHidden()
		|| USettingsManagerSubsystem::IsReduceMotion(this)) return;
	if (UpgradeType != EFactoryUpgradeType::HoldProductionSpeed
		&& UpgradeType != EFactoryUpgradeType::HoldProductionAmount
		&& UpgradeType != EFactoryUpgradeType::AutoCollectionCapacity) return;
	if (bPlaying && ActiveType == UpgradeType) return;
	Cancel();
	if (UpgradeType == EFactoryUpgradeType::HoldProductionSpeed
		|| UpgradeType == EFactoryUpgradeType::HoldProductionAmount)
	{
		APlayerController* PC = GetWorld() ? GetWorld()->GetFirstPlayerController() : nullptr;
		FVector CameraLocation = Factory->GetActorLocation();
		FRotator CameraRotation;
		if (PC) PC->GetPlayerViewPoint(CameraLocation, CameraRotation);
		TArray<ABrickLaborer*> Candidates;
		for (ABrickLaborer* Laborer : Laborers)
		{
			if (IsValid(Laborer) && Laborer->GetOwner() == Factory && !Laborer->IsHidden())
			{
				Candidates.Add(Laborer);
			}
		}
		Candidates.Sort([&CameraLocation](const ABrickLaborer& Left, const ABrickLaborer& Right)
		{
			const bool bLeftVisible = Left.WasRecentlyRendered(0.2f);
			const bool bRightVisible = Right.WasRecentlyRendered(0.2f);
			if (bLeftVisible != bRightVisible) return bLeftVisible;
			return FVector::DistSquared(Left.GetActorLocation(), CameraLocation)
				< FVector::DistSquared(Right.GetActorLocation(), CameraLocation);
		});
		for (ABrickLaborer* Laborer : Candidates)
		{
			Targets.Add(Laborer);
			if (Targets.Num() == MaximumWorkerAuras) break;
		}
	}

	ActiveType = UpgradeType;
	Elapsed = 0.f;
	bPlaying = true;
	bSpawned = false;
	bEmissionStopped = false;
	Factory->StartUpgradeStreaks(UpgradeType);
	SetComponentTickEnabled(true);
}

void UFactoryStatUpgradeEffectComponent::Cancel()
{
	for (const TWeakObjectPtr<UNiagaraComponent>& Effect : ActiveEffects)
	{
		if (UNiagaraComponent* Component = Effect.Get())
		{
			Component->DeactivateImmediate();
			Component->DestroyComponent();
		}
	}
	ActiveEffects.Reset();
	Targets.Reset();
	if (ABrickFactory* Factory = Cast<ABrickFactory>(GetOwner()))
	{
		Factory->ClearUpgradeStreaks();
	}
	bPlaying = false;
	bSpawned = false;
	bEmissionStopped = false;
	Elapsed = 0.f;
	SetComponentTickEnabled(false);
}

void UFactoryStatUpgradeEffectComponent::TickComponent(float DeltaTime, ELevelTick TickType,
	FActorComponentTickFunction* ThisTickFunction)
{
	Super::TickComponent(DeltaTime, TickType, ThisTickFunction);
	ABrickFactory* Factory = Cast<ABrickFactory>(GetOwner());
	if (!bPlaying || !IsValid(Factory) || Factory->IsHidden()
		|| USettingsManagerSubsystem::IsReduceMotion(this))
	{
		Cancel();
		return;
	}

	Elapsed += DeltaTime;
	if (Elapsed >= StatStreakLifeSeconds)
	{
		Cancel();
		return;
	}
	if (!bSpawned && Elapsed < StatStreakEmissionSeconds) SpawnWorkerEffects();
	if (!bEmissionStopped && Elapsed >= StatStreakEmissionSeconds)
	{
		Factory->StopUpgradeStreaks();
		for (const TWeakObjectPtr<UNiagaraComponent>& Effect : ActiveEffects)
		{
			if (UNiagaraComponent* Component = Effect.Get()) Component->Deactivate();
		}
		bEmissionStopped = true;
	}
}

void UFactoryStatUpgradeEffectComponent::SpawnWorkerEffects()
{
	if (Targets.IsEmpty())
	{
		bSpawned = true;
		return;
	}
	UWorld* World = GetWorld();
	if (!World || !World->GetFirstPlayerController()) return;
	UGameInstance* GameInstance = World->GetGameInstance();
	UTableManagerSubsystem* TableMgr = GameInstance ? GameInstance->GetSubsystem<UTableManagerSubsystem>() : nullptr;
	if (!TableMgr) return;
	bSpawned = true;

	bool bHasRow = false;
	const FVFXTableRow RowData = TableMgr->GetVFXData(EVFXType::DevCrit, bHasRow);
	if (!bHasRow) return;
	UNiagaraSystem* System = TableMgr->GetVFXAsset(EVFXType::DevCrit);
	if (!System) return;
	FVector Offset = RowData.LocationOffset;
	Offset.Z += 80.f;
	for (const TWeakObjectPtr<ABrickLaborer>& Target : Targets)
	{
		ABrickLaborer* Laborer = Target.Get();
		if (!IsValid(Laborer) || Laborer->IsHidden() || !Laborer->GetRootComponent()) continue;
		UNiagaraComponent* Component = UNiagaraFunctionLibrary::SpawnSystemAttached(
			System, Laborer->GetRootComponent(), NAME_None, Laborer->GetActorLocation() + Offset,
			FRotator::ZeroRotator, FVector(RowData.DefaultScale), EAttachLocation::KeepWorldPosition,
			false, ENCPoolMethod::None, true, false);
		if (Component)
		{
			if (ActiveType == EFactoryUpgradeType::HoldProductionSpeed)
			{
				Component->SetVariableLinearColor(TEXT("User.AuraColor"), FLinearColor(0.45f, 0.82f, 1.2f, 1.f));
				Component->SetVariableBool(TEXT("User.ActivateLightning"), true);
			}
			ActiveEffects.Add(Component);
		}
	}
}
