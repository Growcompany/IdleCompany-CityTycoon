#include "Components/BoxComponent.h"
#include "Engine/Engine.h"
#include "Engine/World.h"
#include "Entity/Officeworker/EmployeeBehaviorComponent.h"
#include "Entity/Officeworker/FunnyOfficeworker.h"
#include "GameFramework/Actor.h"
#include "GameFramework/WorldSettings.h"
#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace OfficeworkerMovementTests
{
class FScopedMovementWorld
{
public:
	FScopedMovementWorld()
	{
		TestWorld = UWorld::CreateWorld(EWorldType::Game, false);
		if (TestWorld && GEngine)
		{
			GEngine->CreateNewWorldContext(EWorldType::Game).SetCurrentWorld(TestWorld);
			TestWorld->InitializeActorsForPlay(FURL());
			// This world has no GameMode/GameState to forward BeginPlay to WorldSettings.
			TestWorld->GetWorldSettings()->NotifyBeginPlay();
		}
	}

	~FScopedMovementWorld()
	{
		if (TestWorld)
		{
			if (GEngine)
			{
				GEngine->DestroyWorldContext(TestWorld);
			}
			TestWorld->DestroyWorld(false);
		}
	}

	UWorld* Get() const { return TestWorld; }

	AActor* AddBlocker(const FVector& Center, const FVector& HalfExtent) const
	{
		AActor* Blocker = TestWorld ? TestWorld->SpawnActor<AActor>() : nullptr;
		if (!Blocker)
		{
			return nullptr;
		}

		UBoxComponent* Box = NewObject<UBoxComponent>(Blocker);
		Blocker->SetRootComponent(Box);
		Blocker->AddInstanceComponent(Box);
		Box->SetBoxExtent(HalfExtent);
		Box->SetCollisionObjectType(ECC_WorldStatic);
		Box->SetCollisionResponseToAllChannels(ECR_Block);
		Box->SetCollisionEnabled(ECollisionEnabled::QueryAndPhysics);
		Box->RegisterComponent();
		Blocker->SetActorLocation(Center);
		return Blocker;
	}

	AFunnyOfficeworker* AddWorker(const FVector& Center) const
	{
		if (!TestWorld)
		{
			return nullptr;
		}

		const FTransform Transform(Center);
		AFunnyOfficeworker* Worker = TestWorld->SpawnActorDeferred<AFunnyOfficeworker>(
			AFunnyOfficeworker::StaticClass(), Transform, nullptr, nullptr,
			ESpawnActorCollisionHandlingMethod::AlwaysSpawn);
		if (Worker)
		{
			// The office's delayed Idle initialization would start an unrelated random roam.
			Worker->BehaviorComponent->bSkipAutoInit = true;
			Worker->FinishSpawning(Transform);
			if (!Worker->HasActorBegunPlay())
			{
				Worker->DispatchBeginPlay();
			}
		}
		return Worker;
	}

private:
	UWorld* TestWorld = nullptr;
};

enum class EMovementScenario : uint8
{
	OverlappedEscape,
	HeadOn
};

struct FMovementState
{
	FScopedMovementWorld WorldScope;
	AFunnyOfficeworker* First = nullptr;
	AFunnyOfficeworker* Second = nullptr;
};

class FObserveMovement final : public IAutomationLatentCommand
{
public:
	FObserveMovement(const TSharedRef<FMovementState>& InState, FAutomationTestBase* InTest,
		EMovementScenario InScenario)
		: State(InState), Test(InTest), Scenario(InScenario)
	{
	}

	virtual bool Update() override
	{
		UWorld* TestWorld = State->WorldScope.Get();
		if (!Test || !TestWorld || !IsValid(State->First) || !IsValid(State->Second))
		{
			if (Test) Test->AddError(TEXT("movement test world or worker became invalid"));
			return true;
		}

		// Automation latent commands run across engine frames; ticking one world many times in
		// the same frame can be deduplicated by the engine's tick task manager.
		if (bHasTicked && LastEngineFrame == GFrameCounter)
		{
			return false;
		}
		bHasTicked = true;
		LastEngineFrame = GFrameCounter;

		State->First->AddMovementInput(FVector::ForwardVector);
		if (Scenario == EMovementScenario::HeadOn)
		{
			State->Second->AddMovementInput(-FVector::ForwardVector);
		}
		TestWorld->Tick(LEVELTICK_All, 1.f / 30.f);

		const FVector FirstPosition = State->First->GetActorLocation();
		const FVector SecondPosition = State->Second->GetActorLocation();
		GreatestHeightError = FMath::Max(GreatestHeightError,
			FMath::Abs(FirstPosition.Z - 92.04f));
		if (Scenario == EMovementScenario::HeadOn)
		{
			GreatestHeightError = FMath::Max(GreatestHeightError,
				FMath::Abs(SecondPosition.Z - 92.04f));
			GreatestSideStep = FMath::Max(GreatestSideStep,
				FMath::Max(FMath::Abs(FirstPosition.Y + 8.f), FMath::Abs(SecondPosition.Y - 8.f)));
			LowestCenterSeparation = FMath::Min(LowestCenterSeparation,
				FVector::Dist2D(FirstPosition, SecondPosition));
		}
		else
		{
			HighestOverlappedZ = FMath::Max(HighestOverlappedZ, FirstPosition.Z);
		}

		++CompletedFrames;
		// Editor CharacterMovement delays falling until the world has played for one second.
		if (CompletedFrames < (Scenario == EMovementScenario::HeadOn ? 150 : 90))
		{
			return false;
		}

		if (Scenario == EMovementScenario::HeadOn)
		{
			Test->AddInfo(FString::Printf(TEXT("Head-on movement: sidestep %.1f cm, minimum clearance %.1f cm, final X %.1f/%.1f cm, maximum ground-height error %.1f cm"),
				GreatestSideStep, LowestCenterSeparation, FirstPosition.X, SecondPosition.X, GreatestHeightError));
			Test->TestTrue(FString::Printf(TEXT("workers sidestep instead of walking through each other (%.1f cm)"),
				GreatestSideStep), GreatestSideStep > 15.f);
			Test->TestTrue(FString::Printf(TEXT("head-on workers keep body clearance (%.1f cm)"),
				LowestCenterSeparation), LowestCenterSeparation > 45.f);
			Test->TestTrue(TEXT("both workers advance past the meeting point"),
				FirstPosition.X > 50.f && SecondPosition.X < -50.f);
			Test->TestTrue(FString::Printf(TEXT("both workers stay at floor height (max error %.1f cm)"),
				GreatestHeightError), GreatestHeightError < 3.f);
		}
		else
		{
			Test->AddInfo(FString::Printf(TEXT("Initial-overlap escape: highest Z %.1f cm, final X %.1f cm, final Z %.1f cm"),
				HighestOverlappedZ, FirstPosition.X, FirstPosition.Z));
			Test->TestTrue(FString::Printf(TEXT("initially overlapping worker escapes forward (X %.1f)"),
				FirstPosition.X), FirstPosition.X > 60.f);
			Test->TestTrue(FString::Printf(TEXT("initial overlap never pushes higher worker upward (highest Z %.1f cm)"),
				HighestOverlappedZ), HighestOverlappedZ <= 92.04f + 70.f + 3.f);
			Test->TestTrue(FString::Printf(TEXT("higher worker returns to floor after escape (final Z %.1f cm)"),
				FirstPosition.Z), FMath::Abs(FirstPosition.Z - 92.04f) < 3.f);
		}
		return true;
	}

private:
	TSharedRef<FMovementState> State;
	FAutomationTestBase* Test = nullptr;
	EMovementScenario Scenario;
	uint64 LastEngineFrame = 0;
	int32 CompletedFrames = 0;
	float GreatestSideStep = 0.f;
	float LowestCenterSeparation = TNumericLimits<float>::Max();
	float GreatestHeightError = 0.f;
	float HighestOverlappedZ = 0.f;
	bool bHasTicked = false;
};
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FCGROfficeworkerCoworkerTraversalTest,
	"CGR.Office.Employee.Movement.CoworkerTraversalStaysLevel",
	EAutomationTestFlags::ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FCGROfficeworkerCoworkerTraversalTest::RunTest(const FString& Parameters)
{
	TSharedRef<OfficeworkerMovementTests::FMovementState> State =
		MakeShared<OfficeworkerMovementTests::FMovementState>();
	UWorld* TestWorld = State->WorldScope.Get();
	if (!TestNotNull(TEXT("transient game world"), TestWorld)) return false;
	if (!TestTrue(TEXT("transient world has begun play"), TestWorld->HasBegunPlay())) return false;

	constexpr float FloorHeight = 92.04f;
	constexpr float SweepHeight = FloorHeight + 2.f;
	AActor* Floor = State->WorldScope.AddBlocker(FVector(0.f, 0.f, -50.f), FVector(1000.f, 1000.f, 50.f));
	AFunnyOfficeworker* Moving = State->WorldScope.AddWorker(FVector(-150.f, 0.f, SweepHeight));
	AFunnyOfficeworker* Coworker = State->WorldScope.AddWorker(FVector(0.f, 0.f, FloorHeight));
	if (!TestNotNull(TEXT("flat floor"), Floor)
		|| !TestNotNull(TEXT("moving office worker"), Moving)
		|| !TestNotNull(TEXT("standing coworker"), Coworker)) return false;

	FHitResult Hit;
	Moving->SetActorLocation(FVector(150.f, 0.f, SweepHeight), true, &Hit);
	TestTrue(FString::Printf(TEXT("worker crosses standing coworker (X %.1f)"),
		Moving->GetActorLocation().X), Moving->GetActorLocation().X > 140.f);
	TestTrue(TEXT("crossing coworker does not raise worker"),
		FMath::IsNearlyEqual(Moving->GetActorLocation().Z, SweepHeight, 1.f));

	// A seated or slightly elevated worker must not turn into a step for another worker.
	Moving->SetActorLocation(FVector(-150.f, 0.f, SweepHeight), false);
	Coworker->SetActorLocation(FVector(0.f, 0.f, FloorHeight + 70.f), false);
	Hit = FHitResult();
	Moving->SetActorLocation(FVector(150.f, 0.f, SweepHeight), true, &Hit);
	TestTrue(FString::Printf(TEXT("worker crosses elevated coworker (X %.1f)"),
		Moving->GetActorLocation().X), Moving->GetActorLocation().X > 140.f);
	TestTrue(TEXT("elevated coworker cannot pop mover upward"),
		FMath::IsNearlyEqual(Moving->GetActorLocation().Z, SweepHeight, 1.f));

	// Start the mover above and inside the coworker's capsule so upward depenetration is observable.
	Coworker->SetActorLocation(FVector(0.f, 0.f, FloorHeight), false);
	Moving->SetActorLocation(FVector(0.f, 0.f, FloorHeight + 70.f), false);
	Moving->SpawnDefaultController();
	if (!TestNotNull(TEXT("moving worker AI controller"), Moving->GetController())) return false;
	State->First = Moving;
	State->Second = Coworker;
	ADD_LATENT_AUTOMATION_COMMAND(OfficeworkerMovementTests::FObserveMovement(
		State, this, OfficeworkerMovementTests::EMovementScenario::OverlappedEscape));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FCGROfficeworkerWorldCollisionTest,
	"CGR.Office.Employee.Movement.FloorAndWallStillBlock",
	EAutomationTestFlags::ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FCGROfficeworkerWorldCollisionTest::RunTest(const FString& Parameters)
{
	OfficeworkerMovementTests::FScopedMovementWorld Fixture;
	UWorld* TestWorld = Fixture.Get();
	if (!TestNotNull(TEXT("transient game world"), TestWorld)) return false;

	AActor* Floor = Fixture.AddBlocker(FVector(0.f, 0.f, -50.f), FVector(1000.f, 1000.f, 50.f));
	AActor* Wall = Fixture.AddBlocker(FVector(200.f, 0.f, 120.f), FVector(15.f, 200.f, 120.f));
	AFunnyOfficeworker* Worker = Fixture.AddWorker(FVector(0.f, 0.f, 292.04f));
	if (!TestNotNull(TEXT("floor"), Floor)
		|| !TestNotNull(TEXT("wall"), Wall)
		|| !TestNotNull(TEXT("worker"), Worker)) return false;

	FHitResult FloorHit;
	Worker->SetActorLocation(FVector(0.f, 0.f, -100.f), true, &FloorHit);
	TestTrue(TEXT("floor blocks downward worker movement"), FloorHit.bBlockingHit && FloorHit.GetActor() == Floor);
	TestTrue(FString::Printf(TEXT("worker stops on floor (Z %.1f)"), Worker->GetActorLocation().Z),
		FMath::IsNearlyEqual(Worker->GetActorLocation().Z, 92.04f, 2.f));

	Worker->SetActorLocation(FVector(0.f, 0.f, 140.f), false);
	FHitResult WallHit;
	Worker->SetActorLocation(FVector(350.f, 0.f, Worker->GetActorLocation().Z), true, &WallHit);
	TestTrue(TEXT("wall blocks horizontal worker movement"), WallHit.bBlockingHit && WallHit.GetActor() == Wall);
	TestTrue(TEXT("worker remains before wall"), Worker->GetActorLocation().X < 160.f);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FCGROfficeworkerHeadOnAvoidanceTest,
	"CGR.Office.Employee.Movement.HeadOnWorkersSidestepOnFloor",
	EAutomationTestFlags::ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FCGROfficeworkerHeadOnAvoidanceTest::RunTest(const FString& Parameters)
{
	TSharedRef<OfficeworkerMovementTests::FMovementState> State =
		MakeShared<OfficeworkerMovementTests::FMovementState>();
	UWorld* TestWorld = State->WorldScope.Get();
	if (!TestNotNull(TEXT("transient game world"), TestWorld)) return false;
	if (!TestTrue(TEXT("transient world has begun play"), TestWorld->HasBegunPlay())) return false;

	AActor* Floor = State->WorldScope.AddBlocker(FVector(0.f, 0.f, -50.f), FVector(1200.f, 1200.f, 50.f));
	AFunnyOfficeworker* Eastbound = State->WorldScope.AddWorker(FVector(-250.f, -8.f, 92.04f));
	AFunnyOfficeworker* Westbound = State->WorldScope.AddWorker(FVector(250.f, 8.f, 92.04f));
	if (!TestNotNull(TEXT("flat floor"), Floor)
		|| !TestNotNull(TEXT("eastbound worker"), Eastbound)
		|| !TestNotNull(TEXT("westbound worker"), Westbound)) return false;

	Eastbound->SpawnDefaultController();
	Westbound->SpawnDefaultController();
	if (!TestNotNull(TEXT("eastbound AI controller"), Eastbound->GetController())
		|| !TestNotNull(TEXT("westbound AI controller"), Westbound->GetController())) return false;

	State->First = Eastbound;
	State->Second = Westbound;
	ADD_LATENT_AUTOMATION_COMMAND(OfficeworkerMovementTests::FObserveMovement(
		State, this, OfficeworkerMovementTests::EMovementScenario::HeadOn));
	return true;
}

#endif
