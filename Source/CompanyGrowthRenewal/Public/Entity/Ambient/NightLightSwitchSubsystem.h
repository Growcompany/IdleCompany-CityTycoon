#pragma once

#include "CoreMinimal.h"
#include "Subsystems/WorldSubsystem.h"
#include "UObject/ObjectKey.h"
#include "NightLightSwitchSubsystem.generated.h"

class ATimeCycleManager;

// 낮밤 경계에서 발광 묶음 표시 전환을 여러 프레임에 나눈다. 한 프레임에 몰리면 프록시 재생성과 첫 셰이더 컴파일이 겹쳐 순간 끊긴다.
class COMPANYGROWTHRENEWAL_API FNightLightSwitchQueue
{
public:
	void Register(UObject* Owner, bool bHeavy, TFunction<void()> Apply);
	void Unregister(const UObject* Owner);
	bool Request(const UObject* Owner);
	void Drain(int32 HeavyBudget, int32 LightBudget);
	void ApplyAllNow();
	int32 NumPending() const { return Pending.Num(); }

	void BeginWarmup(int32 Frames);
	void TickWarmup();
	bool HasStartedWarmup() const { return bWarmupStarted; }
	bool IsWarmingUp() const { return WarmupFramesLeft > 0; }

private:
	struct FEntry
	{
		TWeakObjectPtr<UObject> Owner;
		bool bHeavy = false;
		TFunction<void()> Apply;
	};
	using FBatch = TArray<TPair<TWeakObjectPtr<UObject>, TFunction<void()>>>;
	static void Run(const FBatch& Batch);

	TMap<TObjectKey<UObject>, FEntry> Entries;
	TArray<TObjectKey<UObject>> Pending;
	int32 WarmupFramesLeft = 0;
	bool bWarmupStarted = false;
};

UCLASS()
class COMPANYGROWTHRENEWAL_API UNightLightSwitchSubsystem : public UTickableWorldSubsystem
{
	GENERATED_BODY()

public:
	virtual bool ShouldCreateSubsystem(UObject* InOuter) const override;
	virtual void Tick(float DeltaTime) override;
	virtual TStatId GetStatId() const override;
	virtual bool IsTickable() const override;

	// 시계가 없으면 켠다(발광 소유자들의 기존 규약). 진입 막 뒤 예열 중엔 낮이어도 켠다.
	static bool IsLitFor(const UObject* WorldContext, const ATimeCycleManager* Clock);
	static bool IsWarmingUpIn(const UObject* WorldContext);
	static void RegisterOwner(UObject* Owner, bool bHeavy, TFunction<void()> Apply);
	static void UnregisterOwner(UObject* Owner);
	// 대기열에 넣었으면 true — 호출자는 직접 적용하지 않는다. 서브시스템이 없는 월드면 false.
	static bool Defer(UObject* Owner);

	// 레벨 진입 막이 걷히기 전 매 폴링마다 호출. 첫 호출에 예열을 시작하고, 원상 복구까지 끝나면 true.
	bool AdvanceWarmupGate();

private:
	FNightLightSwitchQueue Queue;
};
