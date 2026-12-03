#pragma once

#include "CoreMinimal.h"
#include "Modules/Data/ASModuleTypes.h"
#include "ASModuleReaction.generated.h"

/** Events are confirmed by the authoritative ASC, never by raw key presses. */
UENUM(BlueprintType)
enum class EASModuleTrigger : uint8
{
	None, WhileCondition, Kill, Hit, DamageTaken, BasicAttack, Dodge, Skill,
	SkillQ, SkillW, SkillE, SkillR, ManaSpent, StaminaSpent,
	LowHealth, LowMana, LowStamina, CombatStart, CombatEnd, MoveStart, MoveStop,
	SkillEnd, DodgeEnd, ComboHit, KillStreak, HitAfterDodge, HitAfterDamage, AvatarReady, EnemyDamageTaken
};

UENUM(BlueprintType)
enum class EASModuleCondition : uint8
{
	Always, LowHealth, HighHealth, LowMana, HighMana, LowStamina, HighStamina,
	Moving, Stationary, InCombat, OutOfCombat, Casting, Dodging,
	HurtRecently, HitRecently, Alone, NearAlly, NearDownedAlly, OutOfEnemyCombat
};

UENUM(BlueprintType)
enum class EASModuleAction : uint8
{
	StatBonus, RestoreHealth, RestoreMana, RestoreStamina, RegenerateHealth, RegenerateMana, RegenerateStamina,
	RestoreAllyHealth, RestoreAllyMana, RestoreAllyStamina,
	Barrier, RestoreRecentDamage, RefundMana, RefundStamina,
	RegenerateAllyHealth, RegenerateAllyMana, RegenerateAllyStamina,
	NextBasicAttackDamage UMETA(Hidden),
	ReduceEnemyDamage
};

/** CoreValue is the stat bonus, instant restoration, or restoration per second.
 * Trigger/condition/action/stat define the effect family; magnitude and timing never do.
 */
USTRUCT(BlueprintType)
struct APOCALYPSESURVIVAL_API FASModuleReaction
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Reaction")
	EASModuleTrigger Trigger = EASModuleTrigger::None;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Reaction")
	EASModuleCondition Condition = EASModuleCondition::Always;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Reaction")
	EASModuleAction Action = EASModuleAction::StatBonus;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Reaction")
	EASModuleStat Stat = EASModuleStat::None;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Reaction", meta = (ClampMin = "0.1"))
	float Duration = 5.0f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Reaction", meta = (ClampMin = "0"))
	float Cooldown = 8.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Reaction")
	EASModuleCondition SecondaryCondition = EASModuleCondition::Always;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Reaction", meta = (ClampMin = "1", ClampMax = "10"))
	int32 MaxStacks = 1;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Reaction")
	bool ConsumeOnHit = false;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Reaction", meta = (ClampMin = "0"))
	float Warmup = 0.0f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Reaction")
	bool ScaleWithAllies = false;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Reaction", meta = (ClampMin = "0", ClampMax = "10"))
	float MemoryWindow = 3.0f;

	bool IsEnabled() const { return Trigger != EASModuleTrigger::None; }
	bool Validate(FString& OutError) const;
	FName GetIdentity() const;
};
