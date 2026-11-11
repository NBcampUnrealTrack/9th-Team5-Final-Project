#pragma once

#include "CoreMinimal.h"
#include "NativeGameplayTags.h"

class AController;

namespace ASCombatEvents
{
	APOCALYPSESURVIVAL_API UE_DECLARE_GAMEPLAY_TAG_EXTERN(EnemyKilled);

	/** Report one confirmed player kill on the server game thread, outside Mass iteration.
	 * Consumers decide whether their own conditions (health, cooldown, etc.) allow a reaction.
	 */
	APOCALYPSESURVIVAL_API void ReportEnemyKilled(AController* Killer);
}
