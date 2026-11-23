#include "Entity/Ambient/NightLightSwitchSubsystem.h"

#include "Curves/CurveFloat.h"
#include "Misc/AutomationTest.h"
#include "UObject/Package.h"
#include "UObject/StrongObjectPtr.h"

#if WITH_DEV_AUTOMATION_TESTS
namespace NightLightSwitchTests
{
struct FOwners
{
	TArray<TStrongObjectPtr<UObject>> Objects;

	// UObject 자체는 추상이라 NewObject 가 ensure 를 낸다 — 가벼운 구체 클래스로 소유자 키만 만든다.
	UObject* Make()
	{
		Objects.Emplace(NewObject<UCurveFloat>(GetTransientPackage()));
		return Objects.Last().Get();
	}
};

int32 CountFrame(const TArray<int32>& Frames, int32 Frame)
{
	return Frames.FilterByPredicate([Frame](int32 Value) { return Value == Frame; }).Num();
}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCGRNightLightSwitchStaggerTest, "CGR.NightLights.Switch.StaggersHeavyAndLight",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FCGRNightLightSwitchStaggerTest::RunTest(const FString& Parameters)
{
	using namespace NightLightSwitchTests;
	FOwners Owners;
	FNightLightSwitchQueue Queue;
	int32 Frame = 0;
	TArray<int32> HeavyFrames;
	TArray<int32> LightFrames;
	for (int32 Index = 0; Index < 3; ++Index)
	{
		UObject* Owner = Owners.Make();
		Queue.Register(Owner, true, [&HeavyFrames, &Frame]() { HeavyFrames.Add(Frame); });
		TestTrue(TEXT("registered heavy owner is queued"), Queue.Request(Owner));
	}
	for (int32 Index = 0; Index < 20; ++Index)
	{
		UObject* Owner = Owners.Make();
		Queue.Register(Owner, false, [&LightFrames, &Frame]() { LightFrames.Add(Frame); });
		TestTrue(TEXT("registered light owner is queued"), Queue.Request(Owner));
	}

	for (Frame = 0; Frame < 5; ++Frame)
	{
		Queue.Drain(1, 8);
		TestTrue(*FString::Printf(TEXT("frame %d applies at most one heavy owner"), Frame), CountFrame(HeavyFrames, Frame) <= 1);
		TestTrue(*FString::Printf(TEXT("frame %d applies at most eight light owners"), Frame), CountFrame(LightFrames, Frame) <= 8);
	}
	TestEqual(TEXT("every heavy owner applied once"), HeavyFrames.Num(), 3);
	TestEqual(TEXT("every light owner applied once"), LightFrames.Num(), 20);
	TestEqual(TEXT("queue drains"), Queue.NumPending(), 0);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCGRNightLightSwitchUnstaggeredTest, "CGR.NightLights.Switch.UnstaggeredAppliesAllAtOnce",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FCGRNightLightSwitchUnstaggeredTest::RunTest(const FString& Parameters)
{
	using namespace NightLightSwitchTests;
	FOwners Owners;
	FNightLightSwitchQueue Queue;
	int32 Applied = 0;
	for (int32 Index = 0; Index < 12; ++Index)
	{
		UObject* Owner = Owners.Make();
		Queue.Register(Owner, Index % 2 == 0, [&Applied]() { ++Applied; });
		Queue.Request(Owner);
	}
	Queue.Drain(MAX_int32, MAX_int32);
	TestEqual(TEXT("unlimited budgets apply every owner in one drain"), Applied, 12);
	TestEqual(TEXT("queue drains"), Queue.NumPending(), 0);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCGRNightLightSwitchRequestRulesTest, "CGR.NightLights.Switch.RequestRules",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FCGRNightLightSwitchRequestRulesTest::RunTest(const FString& Parameters)
{
	using namespace NightLightSwitchTests;
	FOwners Owners;
	FNightLightSwitchQueue Queue;

	UObject* Stranger = Owners.Make();
	TestFalse(TEXT("unregistered owner is not queued"), Queue.Request(Stranger));

	int32 Repeated = 0;
	UObject* RepeatedOwner = Owners.Make();
	Queue.Register(RepeatedOwner, true, [&Repeated]() { ++Repeated; });
	Queue.Request(RepeatedOwner);
	Queue.Request(RepeatedOwner);
	TestEqual(TEXT("repeated requests collapse into one pending entry"), Queue.NumPending(), 1);
	Queue.Drain(1, 1);
	TestEqual(TEXT("repeated owner applies once"), Repeated, 1);

	int32 Removed = 0;
	UObject* RemovedOwner = Owners.Make();
	Queue.Register(RemovedOwner, true, [&Removed]() { ++Removed; });
	Queue.Request(RemovedOwner);
	Queue.Unregister(RemovedOwner);
	TestEqual(TEXT("unregister drops the pending request"), Queue.NumPending(), 0);
	Queue.Drain(1, 1);
	TestEqual(TEXT("unregistered owner never applies"), Removed, 0);

	int32 Dead = 0;
	UObject* DeadOwner = Owners.Make();
	Queue.Register(DeadOwner, false, [&Dead]() { ++Dead; });
	Queue.Request(DeadOwner);
	DeadOwner->MarkAsGarbage();
	Queue.Drain(1, 8);
	TestEqual(TEXT("garbage owner is skipped"), Dead, 0);
	TestEqual(TEXT("garbage owner leaves the queue"), Queue.NumPending(), 0);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCGRNightLightSwitchWarmupTest, "CGR.NightLights.Switch.WarmupForcesThenRestores",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FCGRNightLightSwitchWarmupTest::RunTest(const FString& Parameters)
{
	using namespace NightLightSwitchTests;
	FOwners Owners;
	FNightLightSwitchQueue Queue;
	TArray<bool> SeenWarm;
	UObject* Owner = Owners.Make();
	Queue.Register(Owner, true, [&Queue, &SeenWarm]() { SeenWarm.Add(Queue.IsWarmingUp()); });
	Queue.Request(Owner);

	TestFalse(TEXT("warmup has not started"), Queue.HasStartedWarmup());
	Queue.BeginWarmup(3);
	TestTrue(TEXT("warmup started"), Queue.HasStartedWarmup());
	TestTrue(TEXT("warmup is active"), Queue.IsWarmingUp());
	TestEqual(TEXT("begin applies every owner once while warm"), SeenWarm.Num(), 1);
	TestTrue(TEXT("begin applies with the forced lit state"), SeenWarm.Num() == 1 && SeenWarm[0]);
	TestEqual(TEXT("begin clears earlier pending requests"), Queue.NumPending(), 0);

	Queue.TickWarmup();
	Queue.TickWarmup();
	TestTrue(TEXT("warmup still active before the last frame"), Queue.IsWarmingUp());
	TestEqual(TEXT("no reapply during warmup"), SeenWarm.Num(), 1);
	Queue.TickWarmup();
	TestFalse(TEXT("warmup ends after the requested frames"), Queue.IsWarmingUp());
	TestEqual(TEXT("end reapplies every owner once"), SeenWarm.Num(), 2);
	TestTrue(TEXT("end applies with the real state"), SeenWarm.Num() == 2 && !SeenWarm[1]);
	Queue.TickWarmup();
	TestEqual(TEXT("finished warmup stays idle"), SeenWarm.Num(), 2);

	FNightLightSwitchQueue Disabled;
	int32 DisabledApplied = 0;
	UObject* DisabledOwner = Owners.Make();
	Disabled.Register(DisabledOwner, true, [&DisabledApplied]() { ++DisabledApplied; });
	Disabled.BeginWarmup(0);
	TestTrue(TEXT("zero-frame warmup counts as started"), Disabled.HasStartedWarmup());
	TestFalse(TEXT("zero-frame warmup is never active"), Disabled.IsWarmingUp());
	TestEqual(TEXT("zero-frame warmup applies nothing"), DisabledApplied, 0);
	return true;
}
#endif
