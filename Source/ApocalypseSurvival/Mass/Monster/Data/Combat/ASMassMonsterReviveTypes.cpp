#include "Mass/Monster/Data/Combat/ASMassMonsterReviveTypes.h"

#include "MassEntityManager.h"
#include "MassCommonFragments.h"
#include "Mass/Monster/Data/ASMassMonsterAudioProfile.h"
#include "Mass/Monster/Data/ASMassMonsterFragments.h"
#include "Mass/Monster/Presentation/ASMassMonsterPresentationTypes.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(ASMassMonsterReviveTypes)

void ASMassMonsterRevive::ApplyDamage(FMassEntityManager& EntityManager, const FMassEntityHandle Entity,
	FASMassMonsterHealthFragment& Health, const float Damage, const double Now)
{
	if (Damage > 0.0f && Health.CurrentHealth > 0.0f)
	{
		Health.bHasTakenDamage = true;
		if (FASMassMonsterHitReactionFragment* HitReaction =
			EntityManager.GetFragmentDataPtr<FASMassMonsterHitReactionFragment>(Entity))
		{
			++HitReaction->DamageSequence;
		}
	}
	FASMassMonsterReviveFragment* Revive = EntityManager.GetFragmentDataPtr<FASMassMonsterReviveFragment>(Entity);
	Health.CurrentHealth = Revive && Revive->IsIncapacitated() && Damage > 0.0f
		? 0.0f : FMath::Max(0.0f, Health.CurrentHealth - Damage);
	if (!Revive || Health.CurrentHealth > 0.0f)
	{
		return;
	}

	FASMassMonsterVisualStateFragment* Visual = EntityManager.GetFragmentDataPtr<FASMassMonsterVisualStateFragment>(Entity);
	const FASMassMonsterReviveConfigFragment* Config =
		EntityManager.GetConstSharedFragmentDataPtr<FASMassMonsterReviveConfigFragment>(Entity);
	if (Config && Visual && Revive->State == EASMassMonsterReviveState::Alive
		&& Revive->bCanSelfRevive && !Revive->bRevivedOnce)
	{
		Health.CurrentHealth = 1.0f;
		Health.bIncapacitated = true;
		Revive->State = EASMassMonsterReviveState::Downed;
		Revive->StateEndTimeSeconds = Now + Config->DownedDuration;
		Visual->State = EASMassMonsterVisualState::Downed;
		Visual->StartTimeSeconds = Now;
		Visual->PlayRate = 1.0f;
		const auto* Monster = EntityManager.GetConstSharedFragmentDataPtr<FASMassMonsterConfigFragment>(Entity);
		const auto* Transform = EntityManager.GetFragmentDataPtr<FTransformFragment>(Entity);
		if (const UASMassMonsterAudioProfile* Profile = Monster ? Monster->AudioProfile.Get() : nullptr;
			Profile && Profile->DownedSound && Transform)
		{
			++Health.ReviveAudio.DownedSequence;
			Profile->PlayEventAtLocation(EntityManager.GetWorld(), EASMassMonsterAudioEvent::Downed,
				Transform->GetTransform().GetLocation());
		}
		if (FASMassMonsterCombatFragment* Combat = EntityManager.GetFragmentDataPtr<FASMassMonsterCombatFragment>(Entity))
		{
			Combat->AttackState = EASMassMonsterAttackState::Ready;
			Combat->AttackStartTimeSeconds = 0.0;
			Combat->PhaseEndTimeSeconds = 0.0;
		}
		return;
	}

	Health.ReviveAudio.bFinishedWhileDowned = Damage > 0.0f && !Revive->bRaisedByOther
		&& Revive->State == EASMassMonsterReviveState::Downed;
	Revive->State = EASMassMonsterReviveState::Dead;
	Revive->StateEndTimeSeconds = 0.0;
	Health.bIncapacitated = false;
	if (Visual)
	{
		*Visual = {};
	}
}

void ASMassMonsterRevive::Update(FASMassMonsterReviveFragment& Revive, const FASMassMonsterReviveConfigFragment& Config,
	FASMassMonsterVisualStateFragment& Visual, FASMassMonsterRuntimeStatsFragment& Stats,
	FASMassMonsterHealthFragment& Health, FASMassMonsterCombatFragment& Combat, const double Now,
	const bool bCanStartGettingUp)
{
	if (!Revive.IsIncapacitated() || Now < Revive.StateEndTimeSeconds || Health.CurrentHealth <= 0.0f)
	{
		return;
	}

	if (Revive.State == EASMassMonsterReviveState::Downed)
	{
		if (!bCanStartGettingUp)
		{
			return;
		}
		const float PlayRate = FMath::Max(UE_SMALL_NUMBER, Config.GetUpPlayRate);
		Revive.State = EASMassMonsterReviveState::GettingUp;
		Revive.StateEndTimeSeconds = Now + Config.GetUpDuration / PlayRate;
		Visual.State = EASMassMonsterVisualState::GettingUp;
		Visual.StartTimeSeconds = Now;
		Visual.PlayRate = PlayRate;
		return;
	}

	Health.bIncapacitated = false;
	Revive.bRevivedOnce = true;
	Revive.StateEndTimeSeconds = 0.0;
	Visual.StartTimeSeconds = Now;
	Visual.PlayRate = 1.0f;
	Combat.NextAttackTimeSeconds = Now;
	if (Revive.bRaisedByOther)
	{
		Revive.State = EASMassMonsterReviveState::Alive;
		Health.CurrentHealth = Stats.MaxHealth;
		Visual.State = EASMassMonsterVisualState::Automatic;
	}
	else
	{
		Revive.State = EASMassMonsterReviveState::Enraged;
		Health.CurrentHealth = Stats.MaxHealth * Config.EnragedHealthFraction;
		Revive.MoveSpeedBeforeEnrage = Stats.MoveSpeed;
		Revive.AttackPowerBeforeEnrage = Stats.AttackPower;
		Stats.MoveSpeed *= Config.EnragedMoveSpeedMultiplier;
		Stats.AttackPower *= Config.EnragedAttackPowerMultiplier;
		Combat.AttackCooldownMultiplier = Config.EnragedAttackCooldownMultiplier;
		Visual.State = EASMassMonsterVisualState::Enraged;
	}
}
