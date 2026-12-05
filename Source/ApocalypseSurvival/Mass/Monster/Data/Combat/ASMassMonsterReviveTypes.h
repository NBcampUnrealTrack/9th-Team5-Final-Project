#pragma once

#include "CoreMinimal.h"
#include "MassEntityTypes.h"
#include "ASMassMonsterReviveTypes.generated.h"

struct FMassEntityHandle;
struct FASMassMonsterCombatFragment;
struct FASMassMonsterHealthFragment;
struct FASMassMonsterRuntimeStatsFragment;
struct FASMassMonsterVisualStateFragment;
struct FMassEntityManager;

enum class EASMassMonsterReviveState : uint8
{
	Alive,
	Downed,
	GettingUp,
	Enraged,
	Dead
};

USTRUCT()
struct FASMassMonsterReviveFragment : public FMassFragment
{
	GENERATED_BODY()

	EASMassMonsterReviveState State = EASMassMonsterReviveState::Alive;
	double StateEndTimeSeconds = 0.0;
	float MoveSpeedBeforeEnrage = 0.0f;
	float AttackPowerBeforeEnrage = 0.0f;
	bool bCanSelfRevive = false;
	bool bRevivedOnce = false;
	bool bRaisedByOther = false;

	bool IsIncapacitated() const
	{
		return State == EASMassMonsterReviveState::Downed || State == EASMassMonsterReviveState::GettingUp;
	}
};

USTRUCT()
struct APOCALYPSESURVIVAL_API FASMassMonsterReviveConfigFragment : public FMassConstSharedFragment
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, Category = "Revive")
	bool bCanSelfRevive = false;

	UPROPERTY(EditAnywhere, Category = "Revive")
	bool bCanBeRaisedByOther = false;

	bool CanBeRaisedByOther() const
	{
		return bCanSelfRevive || bCanBeRaisedByOther;
	}

	UPROPERTY(EditAnywhere, Category = "Revive", meta = (ClampMin = "0.0", Units = "s"))
	float DownedDuration = 2.5f;

	/** Unscaled duration of the GetUp clip, or Death when GetUp is absent. */
	UPROPERTY(EditAnywhere, Category = "Revive", meta = (ClampMin = "0.0", Units = "s"))
	float GetUpDuration = 0.0f;

	UPROPERTY(EditAnywhere, Category = "Revive", meta = (ClampMin = "0.01"))
	float GetUpPlayRate = 1.3f;

	UPROPERTY(EditAnywhere, Category = "Revive", meta = (ClampMin = "0.01", ClampMax = "1.0"))
	float EnragedHealthFraction = 0.6f;

	UPROPERTY(EditAnywhere, Category = "Revive", meta = (ClampMin = "0.0"))
	float EnragedMoveSpeedMultiplier = 1.6f;

	UPROPERTY(EditAnywhere, Category = "Revive", meta = (ClampMin = "0.0"))
	float EnragedAttackPowerMultiplier = 1.3f;

	UPROPERTY(EditAnywhere, Category = "Revive", meta = (ClampMin = "0.0"))
	float EnragedAttackCooldownMultiplier = 0.75f;

	UPROPERTY(EditAnywhere, Category = "Revive", meta = (ClampMin = "0.0", Units = "s"))
	float CorpseDuration = 8.0f;
};

namespace ASMassMonsterRevive
{
	void ApplyDamage(FMassEntityManager& EntityManager, FMassEntityHandle Entity,
		FASMassMonsterHealthFragment& Health, float Damage, double Now);
	void Update(FASMassMonsterReviveFragment& Revive, const FASMassMonsterReviveConfigFragment& Config,
		FASMassMonsterVisualStateFragment& Visual, FASMassMonsterRuntimeStatsFragment& Stats,
		FASMassMonsterHealthFragment& Health, FASMassMonsterCombatFragment& Combat, double Now,
		bool bCanStartGettingUp = true);
}
