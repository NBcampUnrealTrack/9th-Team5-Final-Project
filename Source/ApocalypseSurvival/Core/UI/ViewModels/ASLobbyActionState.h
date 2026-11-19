#pragma once
#include "CoreMinimal.h"

class AASLobbyGameState;
class APlayerState;

/** Shared local action policy for both lobby presentations. Server RPCs remain authoritative. */
struct APOCALYPSESURVIVAL_API FASLobbyActionState
{
	bool bHost = false;
	bool bLocalReady = false;
	bool bReadyEnabled = false;
	bool bStartEnabled = false;
	FText ReadyLabel;
	FText Status;
	static FASLobbyActionState Evaluate(const AASLobbyGameState* State, const APlayerState* LocalPlayer,
		bool bInRoom, bool bProfileReady);
};
