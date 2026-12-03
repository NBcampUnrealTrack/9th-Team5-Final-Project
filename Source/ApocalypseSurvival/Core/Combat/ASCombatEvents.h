#pragma once

#include "CoreMinimal.h"
#include "NativeGameplayTags.h"

class AController;
class AASMonsterCharacter;
struct FMassEntityHandle;
struct FASCombatImpactContext;

namespace ASCombatEvents
{
	APOCALYPSESURVIVAL_API UE_DECLARE_GAMEPLAY_TAG_EXTERN(EnemyKilled);
	APOCALYPSESURVIVAL_API UE_DECLARE_GAMEPLAY_TAG_EXTERN(DamageDealt);
	APOCALYPSESURVIVAL_API UE_DECLARE_GAMEPLAY_TAG_EXTERN(EnvironmentalDamageNumber);

	/** Call only after positive damage was actually executed, including non-Actor targets. */
	APOCALYPSESURVIVAL_API void ReportDamageDealt(AActor* Instigator, AActor* Target, float Damage);

	/** Report one confirmed monster hit for local damage-number presentation. */
	APOCALYPSESURVIVAL_API void ReportMonsterDamageNumber(const AActor* Instigator,
		const AASMonsterCharacter& Target, float Damage, bool bEnvironmentalDamageNumber);
	APOCALYPSESURVIVAL_API void ReportMonsterDamageNumber(UWorld* TargetWorld, const AActor* Instigator,
		const FMassEntityHandle& Target, const FVector& WorldPosition, float Height, float Damage,
		bool bCombatRevealed, bool bEnvironmentalDamageNumber);

	APOCALYPSESURVIVAL_API void ReportAmmoImpact(const FASCombatImpactContext& Impact, const AActor& Target);
	APOCALYPSESURVIVAL_API void ReportAmmoImpact(const FASCombatImpactContext& Impact, UWorld* World,
		const FMassEntityHandle& Target, const FVector& GroundPosition, float BodyHeight);

	/** Report one confirmed player kill on the server game thread, outside Mass iteration.
	 * Consumers decide whether their own conditions (health, cooldown, etc.) allow a reaction.
	 */
	APOCALYPSESURVIVAL_API void ReportEnemyKilled(AController* Killer);
}
