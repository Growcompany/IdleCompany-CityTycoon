#pragma once

#include "CoreMinimal.h"
#include "Engine/GameInstance.h"
#include "Engine/World.h"

class FTimerManager;

namespace CGTimer
{
	// 살아 있는 GameInstance 의 타이머 관리자.
	// GameInstance 가 Shutdown 없이 GC 로 파괴되면(시작 맵 로드 실패 등) 엔진은 FinishDestroy 에서 타이머 관리자를 먼저 지우고,
	// 그 뒤 소멸자에서 서브시스템 Deinitialize 를 부른다. 그때는 걸려 있던 타이머도 함께 사라졌으므로 nullptr 를 돌려 해제를 건너뛰게 한다.
	inline FTimerManager* GetLive(const UGameInstance* GameInstance)
	{
		return (GameInstance && !GameInstance->HasAnyFlags(RF_FinishDestroyed)) ? &GameInstance->GetTimerManager() : nullptr;
	}

	// 월드의 타이머 관리자는 소유 GameInstance 의 것이므로 같은 규칙으로 판정한다
	inline FTimerManager* GetLive(const UWorld* World)
	{
		if (!World)
		{
			return nullptr;
		}
		if (const UGameInstance* OwningGameInstance = World->GetGameInstance())
		{
			return GetLive(OwningGameInstance);
		}
		return World->HasAnyFlags(RF_FinishDestroyed) ? nullptr : &World->GetTimerManager();
	}
}
