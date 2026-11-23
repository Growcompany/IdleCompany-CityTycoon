#pragma once

#include "CoreMinimal.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Manager/SideContentSubsystem.h"
#include "Manager/TableManagerSubsystem.h"

// 게임 인스턴스 서브시스템 컬렉션 없이 돌린다 — 실제 세이브·서버를 건드리지 않도록 바깥 상태는 FSkylineEnv 로 주입한다.
// 여러 테스트 파일이 같은 friend 이름을 쓰므로 정의는 여기 한 곳(유니티 블롭에서 재정의 충돌 방지).
struct FSkylineSubsystemTestAccessor
{
	static void InitTables(UTableManagerSubsystem& Tables)
	{
		Tables.InitializeSideContentTables();
		Tables.InitializeMenuUnlockTable();
	}
	static void SetEnv(USideContentSubsystem& Side, const FSkylineEnv& Env) { Side.SkylineEnvOverride = Env; }
	static int32 SaveRequestCount(const USideContentSubsystem& Side) { return Side.SaveRequestCount; }
	static void ChangeDayKey(USideContentSubsystem& Side, const FString& DayKey) { Side.HandleDayKeyChanged(DayKey); }
	static void ChangeWeekKey(USideContentSubsystem& Side, const FString& WeekKey) { Side.HandleWeekKeyChanged(WeekKey); }
	static void ServerTimeBecameValid(USideContentSubsystem& Side) { Side.HandleServerTimeValidityChanged(true); }
	static void GameDataLoaded(USideContentSubsystem& Side) { Side.HandleGameDataLoaded(); }
};

#endif
