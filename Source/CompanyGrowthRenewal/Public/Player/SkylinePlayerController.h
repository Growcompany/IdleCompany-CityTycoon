#pragma once

#include "CoreMinimal.h"
#include "GameFramework/PlayerController.h"
#include "SkylinePlayerController.generated.h"

/**
 * SkylineMap 컨트롤러 — 월드 입력 없이 위젯만 입력을 받는다. 치트(UCGCheatManager)를 쓸 수 있게 하는 것이 전부다.
 * MainMapPlayerController 는 도시 터치·카메라 입력을 끌고 오므로 재사용하지 않는다.
 */
UCLASS()
class COMPANYGROWTHRENEWAL_API ASkylinePlayerController : public APlayerController
{
	GENERATED_BODY()

public:
	ASkylinePlayerController();
};
