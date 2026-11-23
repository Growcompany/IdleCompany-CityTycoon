#include "Player/SkylinePlayerController.h"

#include "Player/CGCheatManager.h"

ASkylinePlayerController::ASkylinePlayerController()
{
	CheatClass = UCGCheatManager::StaticClass();
	bShowMouseCursor = true;
	bEnableClickEvents = false;
	bEnableTouchEvents = false;
}
