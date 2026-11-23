#include "Misc/AutomationTest.h"
#include "Data/EmployeeTypes.h"
#include "Data/SideContentRules.h"
#include "Data/SideContentSaveData.h"
#include "Data/SkylinePlayback.h"
#include "Engine/GameInstance.h"
#include "Manager/SideContentSubsystem.h"
#include "Manager/TableManagerSubsystem.h"
#include "Tests/SkylineSubsystemTestAccessor.h"
#include "UObject/StrongObjectPtr.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace CGRSkylinePlaybackTests
{
	const FName GameTower(TEXT("Game"));
	constexpr int32 GameBuilding = 720001;

	FSkylineRunResult MakeResult(int32 FromFloor, int32 FloorCount, bool bLastPassed)
	{
		FSkylineRunResult Result;
		Result.TowerKey = GameTower;
		Result.FromFloor = FromFloor;
		for (int32 Index = 0; Index < FloorCount; ++Index)
		{
			FSkylineFloorBeat& Beat = Result.Floors.AddDefaulted_GetRef();
			Beat.Floor = FromFloor + 1 + Index;
			Beat.bBoss = Beat.Floor % 10 == 0;
			Beat.bPassed = bLastPassed || Index < FloorCount - 1;
			if (Beat.bPassed) Result.ClearedFloors.Add(Beat.Floor);
		}
		Result.ReachedFloor = Result.ClearedFloors.Num() > 0 ? Result.ClearedFloors.Last() : FromFloor;
		return Result;
	}

	FString ExportSave(const USideContentSubsystem& Side)
	{
		FString Out;
		FSideContentSaveData::StaticStruct()->ExportText(Out, &Side.GetSideContentData(), nullptr, nullptr, PPF_None, nullptr);
		return Out;
	}

	FEmployeeInstance MakeGameEmployee(int32 EmployeeID, int32 Points)
	{
		FEmployeeInstance Employee;
		Employee.EmployeeID = EmployeeID;
		Employee.AssignedBuildingIndex = GameBuilding;
		Employee.bIsAssigned = true;
		Employee.DisciplinePoints.Init(0, GetDisciplineCountForCompany(ECompanyType::Game));
		Employee.DisciplinePoints[0] = Points;
		return Employee;
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FCGRSkylinePlaybackTest,
	"CGR.SideContent.Skyline.Playback",
	EAutomationTestFlags::ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FCGRSkylinePlaybackTest::RunTest(const FString& Parameters)
{
	using namespace CGRSkylinePlaybackTests;

	// ① 13층 결과 → Advance 13번이 0..12 를 차례로 꺼내고, 그다음은 INDEX_NONE
	{
		const FSkylineRunResult Result = MakeResult(37, 13, false);
		FSkylinePlayback Playback;
		TestFalse(TEXT("시작 전엔 시작 안 됨"), Playback.IsStarted());
		Playback.Start(Result);
		TestTrue(TEXT("Start 뒤 시작됨"), Playback.IsStarted());
		TestFalse(TEXT("Start 직후 끝나지 않음"), Playback.IsFinished());
		for (int32 Index = 0; Index < 13; ++Index)
		{
			TestEqual(*FString::Printf(TEXT("Advance #%d = %d"), Index + 1, Index), Playback.Advance(), Index);
			TestEqual(TEXT("현재 인덱스 = 방금 꺼낸 것"), Playback.GetCurrentIndex(), Index);
		}
		TestTrue(TEXT("13번 뒤 끝"), Playback.IsFinished());
		TestEqual(TEXT("14번째 Advance = INDEX_NONE"), Playback.Advance(), static_cast<int32>(INDEX_NONE));
		TestEqual(TEXT("끝난 뒤에도 INDEX_NONE"), Playback.Advance(), static_cast<int32>(INDEX_NONE));
		TestEqual(TEXT("재생기 결과 = 받은 결과(층 수)"), Playback.GetResult().Floors.Num(), 13);
		TestEqual(TEXT("재생기 결과 = 받은 결과(도달 층)"), Playback.GetResult().ReachedFloor, Result.ReachedFloor);
	}

	// ② 건너뛰기 = 즉시 끝, 그 뒤 Advance 는 INDEX_NONE. 두 번 불러도 같다.
	{
		FSkylinePlayback Playback;
		Playback.Start(MakeResult(5, 13, false));
		TestEqual(TEXT("첫 층"), Playback.Advance(), 0);
		Playback.SkipToEnd();
		TestTrue(TEXT("SkipToEnd 뒤 끝"), Playback.IsFinished());
		TestEqual(TEXT("SkipToEnd 뒤 Advance = INDEX_NONE"), Playback.Advance(), static_cast<int32>(INDEX_NONE));
		Playback.SkipToEnd();
		TestTrue(TEXT("두 번째 SkipToEnd 도 끝"), Playback.IsFinished());
	}

	// ③ 빈 결과(층 0개)는 시작하자마자 끝
	{
		FSkylinePlayback Playback;
		Playback.Start(FSkylineRunResult());
		TestTrue(TEXT("빈 결과 = 즉시 끝"), Playback.IsFinished());
		TestEqual(TEXT("빈 결과 Advance = INDEX_NONE"), Playback.Advance(), static_cast<int32>(INDEX_NONE));
	}

	// ④ 박자 = 기존 박자표 그대로(배속 조작 없음)
	{
		const FSkylineRunResult Result = MakeResult(8, 4, true); // 9, 10(보스), 11, 12
		const FSkylineBeatTuning Tuning;
		FSkylinePlayback Playback;
		Playback.Start(Result);
		for (int32 Index = 0; Index < Result.Floors.Num(); ++Index)
		{
			const FSkylineBeatDurations Table = FSkylineBeatTimeline::ComputeFloorBeats(Tuning, Index, Result.Floors[Index].bBoss);
			const FSkylineBeatDurations Normal = Playback.GetBeat(Tuning, Index);
			TestEqual(*FString::Printf(TEXT("층 %d 작업 비트 = 박자표"), Index), Normal.WorkMs, Table.WorkMs);
			TestEqual(*FString::Printf(TEXT("층 %d 돌파 비트 = 박자표"), Index), Normal.SlamMs, Table.SlamMs);
		}
		TestTrue(TEXT("전제: 두 번째 층은 보스"), Result.Floors[1].bBoss);
		TestTrue(TEXT("보스 층 비트가 일반 층보다 길다"),
			Playback.GetBeat(Tuning, 1).WorkMs > FSkylineBeatTimeline::ComputeFloorBeats(Tuning, 1, false).WorkMs);
		TestEqual(TEXT("범위 밖 인덱스 = 0"), Playback.GetBeat(Tuning, 99).WorkMs, 0);
	}

	// ⑤ 재생은 결과를 바꾸지 않는다 — 실제 Climb 뒤 세이브 상태(입장권·최고 층·받은 보상 층)가 Start/Advance/SkipToEnd x2 전후 동일
	{
		TStrongObjectPtr<UGameInstance> GameInstance(NewObject<UGameInstance>());
		TStrongObjectPtr<USideContentSubsystem> Side(NewObject<USideContentSubsystem>(GameInstance.Get()));
		TStrongObjectPtr<UTableManagerSubsystem> Tables(NewObject<UTableManagerSubsystem>(GameInstance.Get()));
		FSkylineSubsystemTestAccessor::InitTables(*Tables);
		if (!TestNotNull(TEXT("탑 DT 로드"), Tables->GetSkylineTower(GameTower))) return false;

		TArray<FEmployeeInstance> Roster;
		FSkylineEnv Env;
		Env.Tables = Tables.Get();
		Env.HQLevel = 10;
		Env.AvailableIndustries.Add(ECompanyType::Game);
		Env.UnlockedIndustries.Add(ECompanyType::Game);
		Env.BuildingIndustry.Add(GameBuilding, ECompanyType::Game);
		Env.Roster = &Roster;
		FSkylineSubsystemTestAccessor::SetEnv(*Side, Env);
		FSideContentSaveData Save;
		Save.SkylineEntries = 3;
		Save.LastRefillDayKey = TEXT("2026-10-25");
		Side->SetSideContentData(Save);

		// 조건 없이도 1층을 넘는 가장 약한 에이스 1명 — 한 층 이상 오르는 실제 결과
		const float Floor1 = Side->GetSkylineRequirement(GameTower, 1);
		int32 Points = INDEX_NONE;
		for (int32 Candidate = 1; Candidate <= 400 && Points == INDEX_NONE; ++Candidate)
		{
			FEmployeeInstance Probe = MakeGameEmployee(0, Candidate);
			if (FSideContentRules::SoloPower(Probe, EProductionDiscipline::Plan) >= Floor1) Points = Candidate;
		}
		if (!TestTrue(TEXT("1층을 넘는 점수가 있다"), Points != INDEX_NONE)) return false;
		Roster.Add(MakeGameEmployee(1, Points));

		FSkylineRunResult Result;
		if (!TestTrue(TEXT("Climb 성공"), Side->Climb(GameTower, Result))) return false;
		if (!TestTrue(TEXT("전제: 한 층 이상 올랐다"), Result.DidClimb())) return false;

		const FString Before = ExportSave(*Side);
		const int32 EntriesBefore = Side->GetSkylineEntries();
		const int32 BestBefore = Side->GetSkylineBestFloor(GameTower);
		const int32 RewardsBefore = Result.Rewards.Num();

		FSkylinePlayback Playback;
		Playback.Start(Result);
		int32 Shown = 0;
		while (Playback.Advance() != INDEX_NONE && Shown < 1000) ++Shown;
		TestEqual(TEXT("층 수만큼 꺼냈다"), Shown, Result.Floors.Num());
		Playback.SkipToEnd();
		Playback.SkipToEnd();

		TestEqual(TEXT("입장권 불변"), Side->GetSkylineEntries(), EntriesBefore);
		TestEqual(TEXT("최고 층 불변"), Side->GetSkylineBestFloor(GameTower), BestBefore);
		TestEqual(TEXT("세이브 전체 불변(받은 보상 층 포함)"), ExportSave(*Side), Before);
		TestEqual(TEXT("재생기 결과의 보상 = Climb 결과(지급 재계산 없음)"), Playback.GetResult().Rewards.Num(), RewardsBefore);
		TestEqual(TEXT("재생기 도달 층 = Climb 도달 층"), Playback.GetResult().ReachedFloor, Result.ReachedFloor);
	}
	return true;
}

#endif
