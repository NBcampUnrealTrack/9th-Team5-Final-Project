#include "Characters/Enemy/Data/ASHumanoidBossPatternSet.h"

#include "GAS/Characters/Enemies/Abilities/ASHumanoidBossMeleeAbility.h"
#include "GameplayEffect.h"
#include "GAS/Characters/Enemies/Abilities/ASHumanoidBossLeapAbility.h"
#include "GAS/Characters/Enemies/Abilities/ASHumanoidBossChargeAbility.h"
#include "Characters/Enemy/Data/ASHumanoidBossComboConfig.h"
#if WITH_EDITOR
#include "Misc/DataValidation.h"
#endif

bool FASHumanoidBossMeleeConfig::IsValid() const
{
	return RequiredPhase <= 2 && FMath::IsFinite(PlayerKnockbackSpeed) && PlayerKnockbackSpeed >= 0.0f
		&& DamageEffectClass && FMath::IsFinite(WindupTime) && WindupTime >= 0.0f
		&& (bUseMontageHitTiming || WindupTime > 0.0f)
		&& FMath::IsFinite(RecoveryTime) && RecoveryTime >= 0.0f
		&& FMath::IsFinite(WindupTimeScaleOverride) && WindupTimeScaleOverride >= 0
		&& (!bFitRecoveryMontageToTime || (bUseMontageHitTiming && RecoveryTime > 0))
		&& FMath::IsFinite(MontagePlayRate) && MontagePlayRate > 0.0f
		&& FMath::IsFinite(HitRadius) && HitRadius > 0.0f
		&& FMath::IsFinite(HitAngleDegrees) && HitAngleDegrees >= 1.0f && HitAngleDegrees <= 360.0f
		&& FMath::IsFinite(BaseDamage) && BaseDamage >= 0.0f
		&& FMath::IsFinite(AttackPowerScale) && AttackPowerScale >= 0.0f;
}

bool UASHumanoidBossPatternSet::SetPatternCooldown(UASHumanoidBossPatternSet* PatternSet, const FName PatternIdName, const float CooldownSeconds)
{
	if (!PatternSet || CooldownSeconds < 0.0f)
	{
		return false;
	}
	for (FASMonsterPatternEntry& Entry : PatternSet->PatternEntries)
	{
		if (Entry.PatternId.GetTagName() == PatternIdName)
		{
			Entry.Cooldown = CooldownSeconds;
			PatternSet->MarkPackageDirty();
			return true;
		}
	}
	return false;
}

UASHumanoidBossPatternSet::UASHumanoidBossPatternSet()
{
	bOverrideSelectionPolicy = true;
	SelectionPolicy = EASMonsterPatternSelectionPolicy::WeightedRandom;
	bOverrideInterPatternDelay = true;
	InterPatternDelay = 0.8f;
	Behavior.bIgnoreTargetingDistance = true;
	Behavior.bRetainPursuitOnceEngaged = true;
	Behavior.bAbilityOwnsPatternMovement = true;
	Behavior.bMeasureRangeFromCenter = true;
	Behavior.bApproachUsingReadyPatternsOnly = true;
}

#if WITH_EDITOR
EDataValidationResult UASHumanoidBossPatternSet::IsDataValid(FDataValidationContext& Context) const
{
	EDataValidationResult Result = Super::IsDataValid(Context);
	FASResolvedMonsterPatternSet Resolved;
	if (!ResolvePatternSet(Resolved)) return EDataValidationResult::Invalid;
	for (const FASMonsterPatternEntry& Entry : Resolved.PatternEntries)
	{
		if (Entry.bEnabled)
			if (const auto* Combo = Entry.RuntimeConfig.GetPtr<FASHumanoidBossComboConfig>(); Combo && !Combo->IsValid())
			{
				Context.AddError(FText::FromString(TEXT("Humanoid boss combo has invalid steps or guard/dodge settings.")));
				Result = EDataValidationResult::Invalid;
			}
		if (Entry.bEnabled && Entry.AbilityClass && !Entry.AbilityClass->IsChildOf(UASHumanoidBossPatternAbility::StaticClass()) && !Entry.AbilityClass->IsChildOf(UASHumanoidBossChargeAbility::StaticClass()))
		{
			Context.AddError(FText::FromString(FString::Printf(TEXT("Humanoid boss pattern %s must use ASHumanoidBossPatternAbility so its attack area is telegraphed."), *Entry.PatternId.ToString())));
			Result = EDataValidationResult::Invalid;
		}
		if (Entry.bEnabled && Entry.AbilityClass && Entry.AbilityClass->IsChildOf(UASHumanoidBossChargeAbility::StaticClass()))
		{
			const auto* Charge = Entry.RuntimeConfig.GetPtr<FASHumanoidBossChargeConfig>();
			if (!Charge || !Charge->IsValid()) { Context.AddError(FText::FromString(TEXT("Invalid humanoid Spider charge configuration."))); Result = EDataValidationResult::Invalid; }
		}
		if (Entry.bEnabled && Entry.AbilityClass && Entry.AbilityClass->IsChildOf(UASHumanoidBossLeapAbility::StaticClass()))
		{
			const auto* Leap = Entry.RuntimeConfig.GetPtr<FASHumanoidBossLeapConfig>();
			if (!Leap || !Leap->IsValid()) { Context.AddError(FText::FromString(TEXT("Invalid charged leap configuration."))); Result = EDataValidationResult::Invalid; }
		}
		if (!Entry.bEnabled || !Entry.AbilityClass || !Entry.AbilityClass->IsChildOf(UASHumanoidBossMeleeAbility::StaticClass())) continue;
		const auto* Config = Entry.RuntimeConfig.GetPtr<FASHumanoidBossMeleeConfig>();
		if (!Config || !Config->IsValid())
		{
			Context.AddError(FText::FromString(FString::Printf(TEXT("Pattern %s needs valid HumanoidBossMeleeConfig damage, timing and hit settings."), *Entry.PatternId.ToString())));
			Result = EDataValidationResult::Invalid;
		}
	}
	return Result;
}
#endif
