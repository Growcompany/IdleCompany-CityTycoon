#include "Entity/Factory/FactoryLaborerArrivalComponent.h"

#include "Entity/Factory/BrickLaborer.h"
#include "Components/SceneComponent.h"
#include "Engine/GameInstance.h"
#include "Engine/World.h"
#include "GameFramework/PlayerController.h"
#include "Manager/SettingsManagerSubsystem.h"
#include "Manager/SoundManagerSubsystem.h"
#include "Manager/TableManagerSubsystem.h"
#include "Manager/UIManagerSubsystem.h"
#include "NiagaraComponent.h"
#include "NiagaraFunctionLibrary.h"
#include "NiagaraSystem.h"
#include "UI/Panel/InGameLayerWidget.h"
#include "UI/UISoundTags.h"

namespace
{
	constexpr float BurstLife = 2.40f;
	constexpr float EmitDuration = 1.80f;
	constexpr float FeedbackInterval = 0.15f;
	constexpr int32 MaximumBursts = 8;
}

UFactoryLaborerArrivalComponent::UFactoryLaborerArrivalComponent()
{
	PrimaryComponentTick.bCanEverTick = true;
	PrimaryComponentTick.bStartWithTickEnabled = false;
}

void UFactoryLaborerArrivalComponent::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	Cancel();
	Super::EndPlay(EndPlayReason);
}

void UFactoryLaborerArrivalComponent::Play(const TArray<ABrickLaborer*>& NewLaborers)
{
	const bool bReduced = USettingsManagerSubsystem::IsReduceMotion(this);
	int32 BatchIndex = 0;
	for (ABrickLaborer* Laborer : NewLaborers)
	{
		if (!IsValid(Laborer) || Laborer->GetOwner() != GetOwner()) continue;
		++PendingFeedbackCount;
		FeedbackTarget = Laborer;
		if (!bReduced)
		{
			if (Bursts.Num() >= MaximumBursts)
			{
				StopBurst(Bursts[0]);
				Bursts.RemoveAt(0, 1, EAllowShrinking::No);
			}
			FBurst& Burst = Bursts.AddDefaulted_GetRef();
			Burst.Laborer = Laborer;
			Burst.Age = -FMath::Min(BatchIndex * 0.035f, 0.24f);
		}
		++BatchIndex;
	}
	if (PendingFeedbackCount > 0) SetComponentTickEnabled(true);
}

void UFactoryLaborerArrivalComponent::Cancel()
{
	UGameInstance* Instance = GetWorld() ? GetWorld()->GetGameInstance() : nullptr;
	if (Instance)
	{
		if (UUIManagerSubsystem* UI = Instance->GetSubsystem<UUIManagerSubsystem>())
		{
			if (UInGameLayerWidget* HUD = UI->GetInGameLayer()) HUD->CancelLaborerHireFeedback(GetOwner());
		}
	}
	for (FBurst& Burst : Bursts) StopBurst(Burst);
	Bursts.Reset();
	FeedbackTarget.Reset();
	PendingFeedbackCount = 0;
	FeedbackCooldown = 0.f;
	SetComponentTickEnabled(false);
}

void UFactoryLaborerArrivalComponent::StartBurst(FBurst& Burst)
{
	Burst.bStarted = true;
	ABrickLaborer* Laborer = Burst.Laborer.Get();
	UWorld* World = GetWorld();
	UGameInstance* Instance = World ? World->GetGameInstance() : nullptr;
	if (!IsValid(Laborer) || !IsValid(Laborer->GetRootComponent()) || !World ||
		!World->GetFirstPlayerController() || !Instance) return;

	UTableManagerSubsystem* TableMgr = Instance->GetSubsystem<UTableManagerSubsystem>();
	if (!TableMgr) return;
	bool bHasVFXRow = false;
	const FVFXTableRow VFXRow = TableMgr->GetVFXData(EVFXType::DevCrit, bHasVFXRow);
	if (!bHasVFXRow) return;
	UNiagaraSystem* CritSystem = TableMgr->GetVFXAsset(EVFXType::DevCrit);
	if (!CritSystem) return;

	// KeepWorldPosition은 인부 루트의 스케일을 상쇄하면서 현재 위치와 DT 스케일을 보존한다.
	Burst.Effect = UNiagaraFunctionLibrary::SpawnSystemAttached(
		CritSystem, Laborer->GetRootComponent(), NAME_None,
		Laborer->GetActorLocation() + FVector(0.f, 0.f, 80.f) + VFXRow.LocationOffset,
		FRotator::ZeroRotator, FVector(VFXRow.DefaultScale), EAttachLocation::KeepWorldPosition,
		false, ENCPoolMethod::None, true, false);
}

void UFactoryLaborerArrivalComponent::StopBurst(FBurst& Burst)
{
	if (UNiagaraComponent* Effect = Burst.Effect.Get())
	{
		Effect->DeactivateImmediate();
		Effect->DestroyComponent();
	}
	Burst.Effect.Reset();
}

void UFactoryLaborerArrivalComponent::FlushFeedback()
{
	const int32 AddedCount = PendingFeedbackCount;
	PendingFeedbackCount = 0;
	FeedbackCooldown = FeedbackInterval;
	UGameInstance* Instance = GetWorld() ? GetWorld()->GetGameInstance() : nullptr;
	if (!Instance || AddedCount <= 0) return;
	if (UUIManagerSubsystem* UI = Instance->GetSubsystem<UUIManagerSubsystem>())
	{
		if (UInGameLayerWidget* HUD = UI->GetInGameLayer()) HUD->PlayLaborerHireFeedback(FeedbackTarget.Get(), AddedCount);
	}
	if (USoundManagerSubsystem* Sound = Instance->GetSubsystem<USoundManagerSubsystem>())
	{
		Sound->PlayUISoundWithParams(CGUISoundTags::NotificationSuccess, 0.90f, 0.92f);
	}
}

void UFactoryLaborerArrivalComponent::TickComponent(float DeltaTime, ELevelTick TickType,
	FActorComponentTickFunction* ThisTickFunction)
{
	Super::TickComponent(DeltaTime, TickType, ThisTickFunction);
	if (!IsValid(GetOwner()) || GetOwner()->IsHidden())
	{
		Cancel();
		return;
	}
	FeedbackCooldown -= DeltaTime;
	if (PendingFeedbackCount > 0 && FeedbackCooldown <= 0.f) FlushFeedback();
	const bool bReduced = USettingsManagerSubsystem::IsReduceMotion(this);
	for (int32 Index = Bursts.Num() - 1; Index >= 0; --Index)
	{
		FBurst& Burst = Bursts[Index];
		Burst.Age += DeltaTime;
		if (bReduced || Burst.Age >= BurstLife || !Burst.Laborer.IsValid() || Burst.Laborer->IsHidden())
		{
			StopBurst(Burst);
			Bursts.RemoveAt(Index, 1, EAllowShrinking::No);
			continue;
		}
		if (!Burst.bStarted && Burst.Age >= 0.f) StartBurst(Burst);
		if (Burst.bStarted && !Burst.bStoppedEmitting && Burst.Age >= EmitDuration)
		{
			if (UNiagaraComponent* Effect = Burst.Effect.Get()) Effect->Deactivate();
			Burst.bStoppedEmitting = true;
		}
	}
	if (Bursts.IsEmpty() && PendingFeedbackCount == 0 && FeedbackCooldown <= 0.f)
	{
		FeedbackTarget.Reset();
		SetComponentTickEnabled(false);
	}
}
