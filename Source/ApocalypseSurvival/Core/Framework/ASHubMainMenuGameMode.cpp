#include "Core/Framework/ASHubMainMenuGameMode.h"
#include "Core/Framework/ASHubMainMenuPlayerController.h"

AASHubMainMenuGameMode::AASHubMainMenuGameMode()
{
	DefaultPawnClass = nullptr;
	PlayerControllerClass = AASHubMainMenuPlayerController::StaticClass();
}
