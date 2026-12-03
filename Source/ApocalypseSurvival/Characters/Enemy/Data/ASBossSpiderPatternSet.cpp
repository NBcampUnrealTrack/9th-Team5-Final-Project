#include "Characters/Enemy/Data/ASBossSpiderPatternSet.h"

UASBossSpiderPatternSet::UASBossSpiderPatternSet()
{
    // Former hard-coded boss checks in the AI controller and monster character.
    Behavior.bIgnoreTargetingDistance = true;
    Behavior.MoveSpeedMultiplier = 1.3f;
}

#if WITH_EDITOR

#include "Characters/Enemy/BossSpider/ASBossSpiderEgg.h"
#include <Characters/Enemy/BossSpider/ASBossSpiderWebTrap.h>

#include "Characters/Enemy/ASMonsterAttackIndicatorActor.h"
#include "Characters/Enemy/ASMonsterSlowFieldActor.h"
#include "Misc/DataValidation.h"

EDataValidationResult UASBossSpiderPatternSet::IsDataValid(FDataValidationContext& Context) const
{
    EDataValidationResult Result = Super::IsDataValid(Context);
    auto AddError = [&Context, &Result](const FString& Message)
    {
        Context.AddError(FText::FromString(Message));
        Result = EDataValidationResult::Invalid;
    };

    FASResolvedMonsterPatternSet ResolvedSet;
    if (!ResolvePatternSet(ResolvedSet))
    {
        return EDataValidationResult::Invalid;
    }

    if (OverlapResolution.PlayerSeparationPadding < 0.0f)
    {
        AddError(TEXT("Boss Spider OverlapResolution PlayerSeparationPadding cannot be negative."));
    }
    if (OverlapResolution.MaxResolutionPasses < 1 || OverlapResolution.MaxResolutionPasses > 4)
    {
        AddError(TEXT("Boss Spider OverlapResolution MaxResolutionPasses must be in [1, 4]."));
    }

	const FASBossSpiderStateTreeConfig* StateTreeConfig =
		ResolvedSet.SelectionPolicyConfig.GetPtr<FASBossSpiderStateTreeConfig>();
	if (!StateTreeConfig)
    {
		AddError(TEXT("Boss Spider PatternSet requires FASBossSpiderStateTreeConfig in SelectionPolicyConfig."));
    }
    else
    {
		if (StateTreeConfig->DecisionInterval <= 0.0f)
        {
			AddError(TEXT("Boss Spider StateTree DecisionInterval must be greater than zero."));
        }

		const FASBossSpiderTacticalMovementConfig& Movement = StateTreeConfig->TacticalMovement;
		if (!(Movement.CloseEnterDistance < Movement.CloseExitDistance
			&& Movement.CloseExitDistance <= Movement.FarExitDistance
			&& Movement.FarExitDistance < Movement.FarEnterDistance))
		{
			AddError(TEXT("Boss Spider tactical distances must satisfy CloseEnter < CloseExit <= FarExit < FarEnter."));
		}
		if (Movement.MaxDuration <= 0.0f || Movement.MaxTravelDistance <= 0.0f
			|| Movement.RepathInterval <= 0.0f || Movement.NoProgressTimeout <= 0.0f)
		{
			AddError(TEXT("Boss Spider tactical movement budgets must all be greater than zero."));
		}
		if (Movement.MaxConsecutiveSameMove < 1)
		{
			AddError(TEXT("Boss Spider MaxConsecutiveSameMove must be at least one."));
		}

		const FASBossSpiderCombatFacingConfig& Facing = StateTreeConfig->CombatFacing;
		if (!(Facing.IdleTurnStopAngle < Facing.IdleTurnStartAngle))
		{
			AddError(TEXT("Boss Spider combat facing angles must satisfy IdleTurnStopAngle < IdleTurnStartAngle."));
		}
		if (Facing.IdleTurnMaxYawRate <= 0.0f || Facing.IdleTurnYawAcceleration <= 0.0f
			|| Facing.MovingTurnRate <= 0.0f)
		{
			AddError(TEXT("Boss Spider combat facing turn rates and acceleration must be greater than zero."));
		}
		if (Facing.MinTurnCommitTime < 0.0f || Facing.MoveStartSpeed < 0.0f)
		{
			AddError(TEXT("Boss Spider combat facing time and movement threshold cannot be negative."));
		}
		if (Facing.ReverseTurnThreshold < Facing.IdleTurnStartAngle)
		{
			AddError(TEXT("Boss Spider ReverseTurnThreshold must be at least IdleTurnStartAngle."));
		}
		if (Facing.IdleTurnMaxYawRate > 92.0f + KINDA_SMALL_NUMBER)
		{
			Context.AddWarning(FText::FromString(
				TEXT("Boss Spider IdleTurnMaxYawRate exceeds the current Turn Additive coverage (46 deg/s * 2.0 play rate).")));
		}
		if (StateTreeConfig->MaxFacingDuration <= 0.0f)
		{
			AddError(TEXT("Boss Spider MaxFacingDuration must be greater than zero."));
		}
		if (StateTreeConfig->SamePatternRepeatMultiplier < 0.0f
			|| StateTreeConfig->RecentPatternRepeatMultiplier < 0.0f)
		{
			AddError(TEXT("Boss Spider repeat multipliers cannot be negative."));
		}
		if (!StateTreeConfig->BasicMelee1PatternId.IsValid()
			|| !StateTreeConfig->BasicMelee2PatternId.IsValid()
			|| !StateTreeConfig->CloseEscapePatternId.IsValid()
			|| !StateTreeConfig->FanPatternId.IsValid()
			|| !StateTreeConfig->ChargePatternId.IsValid()
			|| !StateTreeConfig->WebTrapPatternId.IsValid()
			|| !StateTreeConfig->EggSummonPatternId.IsValid()
			|| !StateTreeConfig->CeilingSlamPatternId.IsValid()
			|| !StateTreeConfig->CaptureChargePatternId.IsValid())
        {
			AddError(TEXT("Boss Spider StateTree pattern IDs must all be configured."));
        }

		TSet<FGameplayTag> GeneralPatternIds;
		const FGameplayTag EggSummonPatternId = StateTreeConfig->EggSummonPatternId;
		const auto ValidateGeneralPattern = [&ResolvedSet, &Context, &AddError, &GeneralPatternIds, EggSummonPatternId](
			const FGameplayTag PatternId, const TCHAR* PatternLabel)
		{
			if (!PatternId.IsValid())
			{
				return;
			}

			if (GeneralPatternIds.Contains(PatternId))
			{
				AddError(FString::Printf(TEXT("Boss Spider general pattern ID '%s' is configured more than once (%s)."),
					*PatternId.ToString(), PatternLabel));
				return;
			}
			GeneralPatternIds.Add(PatternId);

			const FASMonsterPatternEntry* Pattern = ResolvedSet.FindPattern(PatternId);
			if (!Pattern)
			{
				Context.AddWarning(FText::FromString(FString::Printf(
					TEXT("Boss Spider general pattern %s '%s' has no enabled PatternEntry yet. This is allowed during incremental pattern migration."),
					PatternLabel, *PatternId.ToString())));
				return;
			}

			if (Pattern->SelectionWeight <= KINDA_SMALL_NUMBER)
			{
				AddError(FString::Printf(TEXT("Boss Spider general pattern %s '%s' requires a positive SelectionWeight."),
					PatternLabel, *PatternId.ToString()));
			}
			if (!PatternId.MatchesTagExact(EggSummonPatternId)
				&& (Pattern->MinOwnerHealthPercent > KINDA_SMALL_NUMBER
					|| Pattern->MaxOwnerHealthPercent < 1.0f - KINDA_SMALL_NUMBER))
			{
				AddError(FString::Printf(TEXT("Boss Spider general pattern %s '%s' must not use a health gate."),
					PatternLabel, *PatternId.ToString()));
			}
		};

		ValidateGeneralPattern(StateTreeConfig->BasicMelee1PatternId, TEXT("BasicMelee1PatternId"));
		ValidateGeneralPattern(StateTreeConfig->BasicMelee2PatternId, TEXT("BasicMelee2PatternId"));
		ValidateGeneralPattern(StateTreeConfig->FanPatternId, TEXT("FanPatternId"));
		ValidateGeneralPattern(StateTreeConfig->ChargePatternId, TEXT("ChargePatternId"));
		ValidateGeneralPattern(StateTreeConfig->WebTrapPatternId, TEXT("WebTrapPatternId"));
		ValidateGeneralPattern(StateTreeConfig->CeilingSlamPatternId, TEXT("CeilingSlamPatternId"));
		ValidateGeneralPattern(EggSummonPatternId, TEXT("EggSummonPatternId"));

		const auto ValidateMeleeRuntimeConfig = [&ResolvedSet, &AddError](
			const FGameplayTag PatternId, const TCHAR* PatternLabel)
		{
			const FASMonsterPatternEntry* Pattern = ResolvedSet.FindPattern(PatternId);
			if (Pattern && !Pattern->RuntimeConfig.GetPtr<FASBossSpiderMeleeConfig>())
			{
				AddError(FString::Printf(TEXT("Boss Spider %s '%s' requires FASBossSpiderMeleeConfig."),
					PatternLabel, *PatternId.ToString()));
			}
		};
		ValidateMeleeRuntimeConfig(StateTreeConfig->BasicMelee1PatternId, TEXT("BasicMelee1PatternId"));
		ValidateMeleeRuntimeConfig(StateTreeConfig->BasicMelee2PatternId, TEXT("BasicMelee2PatternId"));

		if (StateTreeConfig->CloseEscapePatternId.IsValid())
		{
			if (GeneralPatternIds.Contains(StateTreeConfig->CloseEscapePatternId))
			{
				AddError(TEXT("Boss Spider CloseEscapePatternId must not be part of the general pattern pool."));
			}

			const FASMonsterPatternEntry* CloseEscapePattern =
				ResolvedSet.FindPattern(StateTreeConfig->CloseEscapePatternId);
			if (!CloseEscapePattern)
			{
				Context.AddWarning(FText::FromString(FString::Printf(
					TEXT("Boss Spider CloseEscapePatternId '%s' has no enabled PatternEntry yet. This is allowed during incremental pattern migration."),
					*StateTreeConfig->CloseEscapePatternId.ToString())));
			}
			else
			{
				if (CloseEscapePattern->SelectionWeight > KINDA_SMALL_NUMBER)
				{
					AddError(TEXT("Boss Spider CloseEscape must keep SelectionWeight at zero because it is pressure-only."));
				}
				if (!CloseEscapePattern->RuntimeConfig.GetPtr<FASBossSpiderCloseEscapeConfig>())
				{
					AddError(TEXT("Boss Spider CloseEscape requires FASBossSpiderCloseEscapeConfig."));
				}
				if (CloseEscapePattern->MinOwnerHealthPercent > KINDA_SMALL_NUMBER
					|| CloseEscapePattern->MaxOwnerHealthPercent < 1.0f - KINDA_SMALL_NUMBER)
				{
					AddError(TEXT("Boss Spider CloseEscape must not use a health gate."));
				}
			}
		}

		if (StateTreeConfig->CaptureChargePatternId.IsValid())
		{
			if (GeneralPatternIds.Contains(StateTreeConfig->CaptureChargePatternId))
			{
				AddError(TEXT("Boss Spider CaptureChargePatternId must not be part of the general pattern pool."));
			}
			if (StateTreeConfig->CaptureChargePatternId.MatchesTagExact(
				StateTreeConfig->CloseEscapePatternId))
			{
				AddError(TEXT("Boss Spider CaptureChargePatternId and CloseEscapePatternId must be different."));
			}

			const FASMonsterPatternEntry* CaptureChargePattern =
				ResolvedSet.FindPattern(StateTreeConfig->CaptureChargePatternId);
			if (!CaptureChargePattern)
			{
				Context.AddWarning(FText::FromString(FString::Printf(
					TEXT("Boss Spider CaptureChargePatternId '%s' has no enabled PatternEntry yet. This is allowed during incremental pattern migration."),
					*StateTreeConfig->CaptureChargePatternId.ToString())));
			}
			else if (CaptureChargePattern->SelectionWeight > KINDA_SMALL_NUMBER)
			{
				AddError(TEXT("Boss Spider CaptureCharge must keep SelectionWeight at zero because it is Event-only."));
			}
		}
    }

    for (const FASMonsterPatternEntry& Entry : ResolvedSet.PatternEntries)
    {
        if (!Entry.bEnabled)
        {
            continue;
        }

		if (const FASBossSpiderMeleeConfig* MeleeConfig =
			Entry.RuntimeConfig.GetPtr<FASBossSpiderMeleeConfig>())
		{
			if (!MeleeConfig->DamageEffectClass)
			{
				AddError(FString::Printf(TEXT("BasicMelee pattern '%s' requires DamageEffectClass."),
					*Entry.PatternId.ToString()));
			}
			if (MeleeConfig->MontagePlayRate <= 0.0f
				|| MeleeConfig->FacingTrackingDuration < 0.0f
				|| MeleeConfig->MinimumFacingLockLeadTime < 0.0f
				|| MeleeConfig->FacingUpdateInterval <= 0.0f
				|| MeleeConfig->MaxHitWaitTime <= 0.0f
				|| MeleeConfig->RecoveryTime < 0.0f)
			{
				AddError(FString::Printf(TEXT("BasicMelee pattern '%s' has invalid play rate, tracking, facing-lock, hit-wait, or recovery timing."),
					*Entry.PatternId.ToString()));
			}
			if (MeleeConfig->HitRadius <= 0.0f
				|| MeleeConfig->HitAngleDegrees < 1.0f || MeleeConfig->HitAngleDegrees > 360.0f)
			{
				AddError(FString::Printf(TEXT("BasicMelee pattern '%s' requires a positive HitRadius and HitAngleDegrees in [1, 360]."),
					*Entry.PatternId.ToString()));
			}
		}

		if (const FASBossSpiderCloseEscapeConfig* CloseEscapeConfig =
			Entry.RuntimeConfig.GetPtr<FASBossSpiderCloseEscapeConfig>())
		{
			if (!(CloseEscapeConfig->PressureEnterDistance < CloseEscapeConfig->PressureExitDistance))
			{
				AddError(FString::Printf(TEXT("CloseEscape pattern '%s' requires PressureEnterDistance < PressureExitDistance."),
					*Entry.PatternId.ToString()));
			}
			if (CloseEscapeConfig->RequiredPressureDuration < 0.0f
				|| CloseEscapeConfig->EscapeCooldown < 0.0f
				|| CloseEscapeConfig->TravelDuration <= 0.0f
				|| CloseEscapeConfig->RecoveryTime < 0.0f)
			{
				AddError(FString::Printf(TEXT("CloseEscape pattern '%s' has invalid pressure, cooldown, movement, or recovery timing."),
					*Entry.PatternId.ToString()));
			}
			if (CloseEscapeConfig->TravelDistance <= 0.0f
				|| CloseEscapeConfig->MinimumTravelDistance < 0.0f
				|| CloseEscapeConfig->MinimumTravelDistance > CloseEscapeConfig->TravelDistance
				|| CloseEscapeConfig->ArcHeight < 0.0f
				|| CloseEscapeConfig->BlockerSafetyPadding < 0.0f)
			{
				AddError(FString::Printf(TEXT("CloseEscape pattern '%s' has invalid movement distance or safety geometry."),
					*Entry.PatternId.ToString()));
			}
		}

        if (const FASBossSpiderWebTrapConfig* WebTrapConfig =
            Entry.RuntimeConfig.GetPtr<FASBossSpiderWebTrapConfig>())
        {
            if (!WebTrapConfig->TrapActorClass)
            {
                AddError(FString::Printf(TEXT("WebTrap pattern '%s' requires TrapActorClass."),
                    *Entry.PatternId.ToString()));
            }
            if (!WebTrapConfig->IndicatorClass)
            {
                AddError(FString::Printf(TEXT("WebTrap pattern '%s' requires IndicatorClass."),
                    *Entry.PatternId.ToString()));
            }
            if (!WebTrapConfig->WebBoundEffectClass)
            {
                AddError(FString::Printf(TEXT("WebTrap pattern '%s' requires WebBoundEffectClass."),
                    *Entry.PatternId.ToString()));
            }
            if (WebTrapConfig->BoundDuration + KINDA_SMALL_NUMBER
                < WebTrapConfig->EscapeInputWindow + WebTrapConfig->EscapeInputGrace)
            {
                AddError(FString::Printf(TEXT("WebTrap pattern '%s' has BoundDuration shorter than its escape window plus grace."),
                    *Entry.PatternId.ToString()));
            }
            if (WebTrapConfig->MaxTrapCount < 1 || WebTrapConfig->MaxTrapCount > 3)
            {
                AddError(FString::Printf(TEXT("WebTrap pattern '%s' MaxTrapCount must be in [1, 3]."),
                    *Entry.PatternId.ToString()));
            }
            if (WebTrapConfig->CastWindupTime <= 0.0f
                || WebTrapConfig->ProjectileFlightTime <= 0.0f || WebTrapConfig->RecoveryTime <= 0.0f)
            {
                AddError(FString::Printf(TEXT("WebTrap pattern '%s' requires positive Windup, Flight, and Recovery durations."),
                    *Entry.PatternId.ToString()));
            }
        }

        if (const FASBossSpiderEggSummonConfig* EggConfig =
            Entry.RuntimeConfig.GetPtr<FASBossSpiderEggSummonConfig>())
        {
            if (!EggConfig->EggActorClass)
            {
                AddError(FString::Printf(TEXT("EggSummon pattern '%s' requires EggActorClass."),
                    *Entry.PatternId.ToString()));
            }
            if (!EggConfig->EliteMinionClass)
            {
                AddError(FString::Printf(TEXT("EggSummon pattern '%s' requires EliteMinionClass."),
                    *Entry.PatternId.ToString()));
            }
            if (EggConfig->BaseEggCount < 1 || EggConfig->MaxEggCount < EggConfig->BaseEggCount
                || EggConfig->MaxEggCount > 6)
            {
                AddError(FString::Printf(TEXT("EggSummon pattern '%s' requires 1 <= BaseEggCount <= MaxEggCount <= 6."),
                    *Entry.PatternId.ToString()));
            }
            if (EggConfig->SpawnMinRadius > EggConfig->SpawnMaxRadius)
            {
                AddError(FString::Printf(TEXT("EggSummon pattern '%s' SpawnMinRadius cannot exceed SpawnMaxRadius."),
                    *Entry.PatternId.ToString()));
            }
            if (EggConfig->MinEggSpacing <= 0.0f || EggConfig->HatchDelay <= 0.0f)
            {
                AddError(FString::Printf(TEXT("EggSummon pattern '%s' requires positive MinEggSpacing and HatchDelay."),
                    *Entry.PatternId.ToString()));
            }
            if (EggConfig->CastWindupTime <= 0.0f || EggConfig->ActionDuration <= 0.0f
                || EggConfig->RecoveryTime <= 0.0f || EggConfig->EggDescentDuration <= 0.0f)
            {
                AddError(FString::Printf(TEXT("EggSummon pattern '%s' requires positive Windup, Action, Recovery, and EggDescent durations."),
                    *Entry.PatternId.ToString()));
            }
            if (EggConfig->ActionSpawnDelay < 0.0f || EggConfig->ActionSpawnDelay > EggConfig->ActionDuration)
            {
                AddError(FString::Printf(TEXT("EggSummon pattern '%s' ActionSpawnDelay must be within ActionDuration."),
                    *Entry.PatternId.ToString()));
            }
        }

        if (const FASBossSpiderCeilingSlamConfig* CeilingSlamConfig =
            Entry.RuntimeConfig.GetPtr<FASBossSpiderCeilingSlamConfig>())
        {
            if (!CeilingSlamConfig->IndicatorClass)
            {
                AddError(FString::Printf(TEXT("CeilingSlam pattern '%s' requires IndicatorClass."),
                    *Entry.PatternId.ToString()));
            }
            if (!CeilingSlamConfig->DamageEffectClass)
            {
                AddError(FString::Printf(TEXT("CeilingSlam pattern '%s' requires DamageEffectClass."),
                    *Entry.PatternId.ToString()));
            }
            if (!CeilingSlamConfig->CeilingUntargetableEffectClass)
            {
                AddError(FString::Printf(TEXT("CeilingSlam pattern '%s' requires CeilingUntargetableEffectClass."),
                    *Entry.PatternId.ToString()));
            }
            if (CeilingSlamConfig->LandingRadius <= 0.0f || CeilingSlamConfig->ShockwaveRadius <= 0.0f
                || CeilingSlamConfig->RiseDuration <= 0.0f || CeilingSlamConfig->LandingTelegraphDuration <= 0.0f
                || CeilingSlamConfig->RecoveryTime <= 0.0f)
            {
                AddError(FString::Printf(TEXT("CeilingSlam pattern '%s' requires positive RiseDuration, LandingTelegraphDuration, RecoveryTime, LandingRadius and ShockwaveRadius."),
                    *Entry.PatternId.ToString()));
            }
            if (CeilingSlamConfig->LandingCapsuleClearance < 0.0f)
            {
                AddError(FString::Printf(TEXT("CeilingSlam pattern '%s' LandingCapsuleClearance cannot be negative."),
                    *Entry.PatternId.ToString()));
            }
            if (CeilingSlamConfig->LandingKnockbackClearance <= 0.0f || CeilingSlamConfig->LandingKnockbackHeight <= 0.0f
                || CeilingSlamConfig->LandingKnockbackDuration <= 0.0f)
            {
                AddError(FString::Printf(TEXT("CeilingSlam pattern '%s' requires positive landing knockback clearance, height and duration."),
                    *Entry.PatternId.ToString()));
            }
            if (CeilingSlamConfig->ShockwaveCount < 0 || CeilingSlamConfig->ShockwaveCount > 3)
            {
                AddError(FString::Printf(TEXT("CeilingSlam pattern '%s' ShockwaveCount must be in [0, 3]."),
                    *Entry.PatternId.ToString()));
            }
        }

        if (const FASBossSpiderFanConfig* FanConfig = Entry.RuntimeConfig.GetPtr<FASBossSpiderFanConfig>())
        {
            if (!FanConfig->IndicatorClass)
            {
                AddError(FString::Printf(TEXT("Fan pattern '%s' requires a Sector IndicatorClass."),
                    *Entry.PatternId.ToString()));
            }
            if (!FanConfig->DamageEffectClass)
            {
                AddError(FString::Printf(TEXT("Fan pattern '%s' requires DamageEffectClass."),
                    *Entry.PatternId.ToString()));
            }
        }

        if (const FASBossSpiderPoisonOrbConfig* PoisonOrbConfig = Entry.RuntimeConfig.GetPtr<FASBossSpiderPoisonOrbConfig>())
        {
            const FString PatternId = Entry.PatternId.ToString();
            if (!PoisonOrbConfig->DamageEffectClass)
            {
                AddError(FString::Printf(TEXT("PoisonOrb pattern '%s' requires DamageEffectClass."), *PatternId));
            }
            if (!PoisonOrbConfig->OrbVFX || !PoisonOrbConfig->BeamVFX)
            {
                AddError(FString::Printf(TEXT("PoisonOrb pattern '%s' requires OrbVFX and BeamVFX."), *PatternId));
            }
            if (!FMath::IsFinite(PoisonOrbConfig->OrbWindupHotTime) || PoisonOrbConfig->OrbWindupHotTime < 0.0f)
            {
                AddError(FString::Printf(TEXT("PoisonOrb pattern '%s' requires a finite OrbWindupHotTime >= 0 s."), *PatternId));
            }
            if (!PoisonOrbConfig->PuddleFieldClass || !PoisonOrbConfig->PuddleMaterial || PoisonOrbConfig->PuddleRadius < 1.0f)
            {
                AddError(FString::Printf(TEXT("PoisonOrb pattern '%s' requires PuddleFieldClass, PuddleMaterial and PuddleRadius >= 1 cm."),
                    *PatternId));
            }
            if (PoisonOrbConfig->PiercePassCount < 1)
            {
                AddError(FString::Printf(TEXT("PoisonOrb pattern '%s' requires PiercePassCount >= 1."), *PatternId));
            }
            if (PoisonOrbConfig->PuddleSpreadDuration > PoisonOrbConfig->OrbRiseDelay
                || PoisonOrbConfig->OrbRiseDelay + PoisonOrbConfig->OrbSpawnTime + PoisonOrbConfig->OrbRiseTime
                    > PoisonOrbConfig->WindupTime)
            {
                AddError(FString::Printf(TEXT("PoisonOrb pattern '%s' requires puddle spread before orb formation and orb rise to complete by the end of WindupTime."),
                    *PatternId));
            }
            if (!PoisonOrbConfig->ScorchDecalMaterial || !PoisonOrbConfig->HoleDecalMaterial)
            {
                AddError(FString::Printf(TEXT("PoisonOrb pattern '%s' requires ScorchDecalMaterial and HoleDecalMaterial."),
                    *PatternId));
            }
            if (!PoisonOrbConfig->IndicatorClass)
            {
                AddError(FString::Printf(TEXT("PoisonOrb pattern '%s' requires a Rectangle IndicatorClass."),
                    *PatternId));
            }
            if (PoisonOrbConfig->OrbCount < FASBossSpiderPoisonOrbConfig::MinOrbCount
                || PoisonOrbConfig->OrbCount > FASBossSpiderPoisonOrbConfig::MaxOrbCount)
            {
                AddError(FString::Printf(TEXT("PoisonOrb pattern '%s' requires OrbCount in [%d, %d]."),
                    *PatternId, FASBossSpiderPoisonOrbConfig::MinOrbCount, FASBossSpiderPoisonOrbConfig::MaxOrbCount));
            }
            if (PoisonOrbConfig->BlockingObjectTypes.IsEmpty())
            {
                AddError(FString::Printf(TEXT("PoisonOrb pattern '%s' requires at least one BlockingObjectTypes entry."),
                    *PatternId));
            }
            if (PoisonOrbConfig->IgniteDelay >= PoisonOrbConfig->ActionToLoopTime)
            {
                AddError(FString::Printf(TEXT("PoisonOrb pattern '%s' requires IgniteDelay < ActionToLoopTime."),
                    *PatternId));
            }
            if (PoisonOrbConfig->WindupTime <= 0.0f || PoisonOrbConfig->FireDuration <= 0.0f
                || PoisonOrbConfig->PierceRearmTime <= 0.0f)
            {
                AddError(FString::Printf(
                    TEXT("PoisonOrb pattern '%s' requires WindupTime, FireDuration and PierceRearmTime to be positive."),
                    *PatternId));
            }
        }
    }

    return Result;
}

#endif
