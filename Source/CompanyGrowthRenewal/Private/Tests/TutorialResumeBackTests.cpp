#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Core/CGGameInstance.h"
#include "Engine/Engine.h"
#include "Engine/World.h"
#include "Global/CGDevSettings.h"
#include "Manager/MissionManagerSubsystem.h"
#include "Manager/TableManagerSubsystem.h"
#include "Misc/ScopeExit.h"
#include "Table/MissionTable.h"

namespace TutorialResumeBackTests
{
	const FName ChainStartID(TEXT("M1_CollectBricks"));

	void CloseInstance(UCGGameInstance*& Instance)
	{
		if (!Instance) { return; }
		UWorld* TestWorld = static_cast<UGameInstance*>(Instance)->GetWorld();
		static_cast<UGameInstance*>(Instance)->Shutdown();
		if (TestWorld && GEngine)
		{
			TestWorld->SetGameInstance(nullptr);
			GEngine->DestroyWorldContext(TestWorld);
			TestWorld->DestroyWorld(false);
		}
		Instance = nullptr;
	}
}

// 맵이 없는 독립 게임 인스턴스 ― 세이브를 읽거나 쓰지 않고 미션 상태만 바꾼다
IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FCGRTutorialResumeBackTest,
	"CGR.Tutorial.ResumeBack.BuildLockAndBackGate",
	EAutomationTestFlags::ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FCGRTutorialResumeBackTest::RunTest(const FString& Parameters)
{
	using namespace TutorialResumeBackTests;
	if (!TestTrue(TEXT("Engine is available"), GEngine != nullptr)) { return false; }
	if (UCGGameInstance::GetInstance())
	{
		AddWarning(TEXT("Skipped: a playable game instance is active"));
		return true;
	}

	UCGDevSettings* Settings = GetMutableDefault<UCGDevSettings>();
	const ECGBackendMode PreviousMode = Settings->BackendMode;
	const bool bPreviousWipe = Settings->bWipeSaveOnLaunch;
	Settings->BackendMode = ECGBackendMode::Local;
	Settings->bWipeSaveOnLaunch = false;
	UCGGameInstance* Instance = NewObject<UCGGameInstance>(GEngine);
	ON_SCOPE_EXIT
	{
		CloseInstance(Instance);
		Settings->BackendMode = PreviousMode;
		Settings->bWipeSaveOnLaunch = bPreviousWipe;
	};
	Instance->InitializeStandalone();

	UMissionManagerSubsystem* Missions = Instance->GetSubsystem<UMissionManagerSubsystem>();
	const UTableManagerSubsystem* Tables = Instance->GetSubsystem<UTableManagerSubsystem>();
	if (!TestTrue(TEXT("Mission and table subsystems exist"), Missions && Tables)) { return false; }

	TestFalse(TEXT("미션이 없으면 [건설]을 잠그지 않는다"),
		Missions->IsLockedUntilTutorialMission(EMissionConditionType::BuildFirstBuilding));

	// 체인을 실제 순서대로 걸으며 「첫 건설 미션 전에만 잠김」을 확인한다 ― CSV 순서가 바뀌어도 같은 규칙이어야 한다
	bool bReachedBuildMission = false;
	bool bCheckedGateWithoutOverlay = false;
	TSet<FName> Visited;
	for (FName MissionID = ChainStartID; !MissionID.IsNone() && !Visited.Contains(MissionID);)
	{
		Visited.Add(MissionID);
		bool bFound = false;
		const FMissionTable Row = Tables->GetMissionData(MissionID, bFound);
		if (!TestTrue(FString::Printf(TEXT("%s 행이 DT_Mission 에 있다"), *MissionID.ToString()), bFound)) { return false; }
		bReachedBuildMission |= Row.ConditionType == EMissionConditionType::BuildFirstBuilding;

		Missions->DevJumpToMission(MissionID);
		if (!TestEqual(TEXT("점프한 미션이 활성"), Missions->GetActiveMissionID(), MissionID)) { return false; }
		TestEqual(FString::Printf(TEXT("%s: 첫 건설 미션 전에만 [건설]을 잠근다"), *MissionID.ToString()),
			Missions->IsLockedUntilTutorialMission(EMissionConditionType::BuildFirstBuilding), !bReachedBuildMission);

		// 게이트 판정은 켜졌어도 오버레이가 실제로 막지 않으면 뒤로가기도 막지 않는다. 도출형 걸음은 화면 상태가 필요해 비도출만 본다
		if (!Row.bDerivedGuide && Missions->IsInputGated())
		{
			bCheckedGateWithoutOverlay = true;
			TestFalse(FString::Printf(TEXT("%s: 오버레이 없이 게이트만 켜진 상태는 뒤로가기를 막지 않는다"), *MissionID.ToString()),
				Missions->IsGuideGateBlocking());
		}
		MissionID = Row.NextMissionID;
	}
	TestTrue(TEXT("체인에 첫 건설 미션이 있다"), bReachedBuildMission);
	TestTrue(TEXT("게이트만 켜진 걸음을 한 번 이상 확인했다"), bCheckedGateWithoutOverlay);
	TestFalse(TEXT("체인 밖 조건은 잠그지 않는다"), Missions->IsLockedUntilTutorialMission(EMissionConditionType::None));
	return true;
}

#endif
