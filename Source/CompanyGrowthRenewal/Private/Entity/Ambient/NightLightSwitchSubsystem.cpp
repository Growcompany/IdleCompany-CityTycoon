#include "Entity/Ambient/NightLightSwitchSubsystem.h"

#include "Engine/World.h"
#include "HAL/IConsoleManager.h"
#include "TimeCycle/TimeCycleManager.h"

static TAutoConsoleVariable<int32> CVarNightLightsStagger(
	TEXT("cg.NightLights.Stagger"), 1,
	TEXT("1 = 낮밤 경계의 발광 전환을 프레임마다 무거운 묶음 1개 + 가벼운 묶음 LightPerFrame개로 나눈다. 0 = 한 프레임에 전부(A/B 비교용)."));

static TAutoConsoleVariable<int32> CVarNightLightsLightPerFrame(
	TEXT("cg.NightLights.LightPerFrame"), 8,
	TEXT("나눠 켜기에서 한 프레임에 처리할 가벼운 묶음(건물 옥상 비콘) 수."));

static TAutoConsoleVariable<int32> CVarNightLightsWarmupFrames(
	TEXT("cg.NightLights.WarmupFrames"), 3,
	TEXT("도시 진입 막이 걷히기 전 밤 발광을 강제로 켜 두는 프레임 수(첫 전환의 셰이더 컴파일을 막 뒤로 당긴다). 0 = 끔."));

void FNightLightSwitchQueue::Register(UObject* Owner, bool bHeavy, TFunction<void()> Apply)
{
	if (!Owner) { return; }
	FEntry& Entry = Entries.FindOrAdd(TObjectKey<UObject>(Owner));
	Entry.Owner = Owner;
	Entry.bHeavy = bHeavy;
	Entry.Apply = MoveTemp(Apply);
}

void FNightLightSwitchQueue::Unregister(const UObject* Owner)
{
	const TObjectKey<UObject> Key(Owner);
	Entries.Remove(Key);
	Pending.Remove(Key);
}

bool FNightLightSwitchQueue::Request(const UObject* Owner)
{
	const TObjectKey<UObject> Key(Owner);
	if (!Owner || !Entries.Contains(Key)) { return false; }
	Pending.AddUnique(Key);
	return true;
}

void FNightLightSwitchQueue::Drain(int32 HeavyBudget, int32 LightBudget)
{
	FBatch Batch;
	for (int32 Index = 0; Index < Pending.Num() && (HeavyBudget > 0 || LightBudget > 0);)
	{
		const FEntry* Entry = Entries.Find(Pending[Index]);
		if (!Entry || !Entry->Owner.IsValid())
		{
			Pending.RemoveAt(Index);
			continue;
		}
		int32& Budget = Entry->bHeavy ? HeavyBudget : LightBudget;
		if (Budget <= 0)
		{
			++Index;
			continue;
		}
		--Budget;
		Batch.Emplace(Entry->Owner, Entry->Apply);
		Pending.RemoveAt(Index);
	}
	Run(Batch);
}

void FNightLightSwitchQueue::ApplyAllNow()
{
	Pending.Reset();
	FBatch Batch;
	for (auto It = Entries.CreateIterator(); It; ++It)
	{
		if (!It.Value().Owner.IsValid())
		{
			It.RemoveCurrent();
			continue;
		}
		Batch.Emplace(It.Value().Owner, It.Value().Apply);
	}
	Run(Batch);
}

void FNightLightSwitchQueue::BeginWarmup(int32 Frames)
{
	bWarmupStarted = true;
	WarmupFramesLeft = FMath::Max(0, Frames);
	if (WarmupFramesLeft > 0) { ApplyAllNow(); }
}

void FNightLightSwitchQueue::TickWarmup()
{
	if (WarmupFramesLeft > 0 && --WarmupFramesLeft == 0)
	{
		ApplyAllNow();
	}
}

void FNightLightSwitchQueue::Run(const FBatch& Batch)
{
	// 적용 콜백이 등록·해제로 맵을 바꿀 수 있어 사본을 돈다.
	for (const TPair<TWeakObjectPtr<UObject>, TFunction<void()>>& Item : Batch)
	{
		if (Item.Key.IsValid() && Item.Value) { Item.Value(); }
	}
}

bool UNightLightSwitchSubsystem::ShouldCreateSubsystem(UObject* InOuter) const
{
	if (!Super::ShouldCreateSubsystem(InOuter))
	{
		return false;
	}
	const UWorld* OuterWorld = Cast<UWorld>(InOuter);
	return OuterWorld && OuterWorld->IsGameWorld();
}

void UNightLightSwitchSubsystem::Tick(float DeltaTime)
{
	Super::Tick(DeltaTime);

	Queue.TickWarmup();
	if (CVarNightLightsStagger.GetValueOnGameThread() != 0)
	{
		Queue.Drain(1, FMath::Max(1, CVarNightLightsLightPerFrame.GetValueOnGameThread()));
	}
	else
	{
		Queue.Drain(MAX_int32, MAX_int32);
	}
}

TStatId UNightLightSwitchSubsystem::GetStatId() const
{
	RETURN_QUICK_DECLARE_CYCLE_STAT(UNightLightSwitchSubsystem, STATGROUP_Tickables);
}

bool UNightLightSwitchSubsystem::IsTickable() const
{
	return Queue.NumPending() > 0 || Queue.IsWarmingUp();
}

bool UNightLightSwitchSubsystem::IsLitFor(const UObject* WorldContext, const ATimeCycleManager* Clock)
{
	return IsWarmingUpIn(WorldContext) || !Clock || Clock->IsVisualNight();
}

bool UNightLightSwitchSubsystem::IsWarmingUpIn(const UObject* WorldContext)
{
	const UWorld* World = WorldContext ? WorldContext->GetWorld() : nullptr;
	const UNightLightSwitchSubsystem* NightLights = World ? World->GetSubsystem<UNightLightSwitchSubsystem>() : nullptr;
	return NightLights && NightLights->Queue.IsWarmingUp();
}

void UNightLightSwitchSubsystem::RegisterOwner(UObject* Owner, bool bHeavy, TFunction<void()> Apply)
{
	UWorld* World = Owner ? Owner->GetWorld() : nullptr;
	if (UNightLightSwitchSubsystem* NightLights = World ? World->GetSubsystem<UNightLightSwitchSubsystem>() : nullptr)
	{
		NightLights->Queue.Register(Owner, bHeavy, MoveTemp(Apply));
	}
}

void UNightLightSwitchSubsystem::UnregisterOwner(UObject* Owner)
{
	UWorld* World = Owner ? Owner->GetWorld() : nullptr;
	if (UNightLightSwitchSubsystem* NightLights = World ? World->GetSubsystem<UNightLightSwitchSubsystem>() : nullptr)
	{
		NightLights->Queue.Unregister(Owner);
	}
}

bool UNightLightSwitchSubsystem::Defer(UObject* Owner)
{
	UWorld* World = Owner ? Owner->GetWorld() : nullptr;
	UNightLightSwitchSubsystem* NightLights = World ? World->GetSubsystem<UNightLightSwitchSubsystem>() : nullptr;
	return NightLights && NightLights->Queue.Request(Owner);
}

bool UNightLightSwitchSubsystem::AdvanceWarmupGate()
{
	if (!Queue.HasStartedWarmup())
	{
		Queue.BeginWarmup(CVarNightLightsWarmupFrames.GetValueOnGameThread());
	}
	return !Queue.IsWarmingUp();
}
