#include "Core/Combat/ASCombatImpactSettings.h"

EASResolvedHitReaction UASCombatImpactSettings::ResolveMonsterReaction(
	const EASImpactPreset ImpactPreset,
	const EASStaggerResistance Resistance,
	const bool bHasSuperArmor) const
{
	if (ImpactPreset == EASImpactPreset::None || bHasSuperArmor)
	{
		return EASResolvedHitReaction::VisualOnly;
	}

	switch (ImpactPreset)
	{
	case EASImpactPreset::Standard:
	case EASImpactPreset::Rapid:
		return Resistance == EASStaggerResistance::Normal
			? EASResolvedHitReaction::WeakStagger
			: EASResolvedHitReaction::VisualOnly;
	case EASImpactPreset::Heavy:
		switch (Resistance)
		{
		case EASStaggerResistance::Normal:
			return EASResolvedHitReaction::StrongStagger;
		case EASStaggerResistance::Elite:
			return EASResolvedHitReaction::WeakStagger;
		case EASStaggerResistance::Boss:
		default:
			return EASResolvedHitReaction::VisualOnly;
		}
	case EASImpactPreset::Knockdown:
		switch (Resistance)
		{
		case EASStaggerResistance::Normal:
			return EASResolvedHitReaction::Knockdown;
		case EASStaggerResistance::Elite:
			return EASResolvedHitReaction::StrongStagger;
		case EASStaggerResistance::Boss:
		default:
			return EASResolvedHitReaction::WeakStagger;
		}
	case EASImpactPreset::None:
	default:
		return EASResolvedHitReaction::VisualOnly;
	}
}

EASResolvedHitReaction UASCombatImpactSettings::ResolvePlayerReaction(
	const EASImpactPreset ImpactPreset,
	const bool bHasSuperArmor,
	const bool bHasStaggerProtection) const
{
	if (ImpactPreset != EASImpactPreset::Heavy && ImpactPreset != EASImpactPreset::Knockdown)
	{
		return EASResolvedHitReaction::VisualOnly;
	}

	if (bHasSuperArmor || bHasStaggerProtection)
	{
		return EASResolvedHitReaction::VisualOnly;
	}

	return ImpactPreset == EASImpactPreset::Heavy
		? EASResolvedHitReaction::StrongStagger
		: EASResolvedHitReaction::Knockdown;
}

float UASCombatImpactSettings::GetMonsterReactionDuration(const EASResolvedHitReaction Reaction) const
{
	switch (Reaction)
	{
	case EASResolvedHitReaction::WeakStagger:
		return FMath::Max(0.0f, WeakStaggerDuration);
	case EASResolvedHitReaction::StrongStagger:
		return FMath::Max(0.0f, StrongStaggerDuration);
	case EASResolvedHitReaction::Knockdown:
		return FMath::Max(0.0f, KnockdownDuration);
	case EASResolvedHitReaction::None:
	case EASResolvedHitReaction::VisualOnly:
	default:
		return 0.0f;
	}
}

float UASCombatImpactSettings::GetPlayerReactionDuration(const EASResolvedHitReaction Reaction) const
{
	switch (Reaction)
	{
	case EASResolvedHitReaction::StrongStagger:
		return FMath::Max(0.0f, PlayerStaggerDuration);
	case EASResolvedHitReaction::Knockdown:
		return FMath::Max(0.0f, PlayerKnockdownDuration);
	case EASResolvedHitReaction::None:
	case EASResolvedHitReaction::VisualOnly:
	case EASResolvedHitReaction::WeakStagger:
	default:
		return 0.0f;
	}
}

float UASCombatImpactSettings::GetPlayerProtectionDuration(const EASResolvedHitReaction Reaction) const
{
	return Reaction == EASResolvedHitReaction::Knockdown
		? FMath::Max(0.0f, PlayerKnockdownProtectionDuration)
		: FMath::Max(0.0f, PlayerProtectionDuration);
}

EASElement UASCombatImpactSettings::GetWeaknessOf(const EASElement DefenderElement)
{
	// 상성: 불 > 얼음 > 대지 > 불, 빛 <-> 어둠. 반환값 = 이 속성을 이기는 속성
	switch (DefenderElement)
	{
	case EASElement::Fire:  return EASElement::Earth;
	case EASElement::Ice:   return EASElement::Fire;
	case EASElement::Earth: return EASElement::Ice;
	case EASElement::Light: return EASElement::Dark;
	case EASElement::Dark:  return EASElement::Light;
	case EASElement::None:
	default:
		return EASElement::None;
	}
}

float UASCombatImpactSettings::GetElementDamageMultiplier(const EASElement AttackElement, const EASElement DefenderElement) const
{
	if (AttackElement == EASElement::None || DefenderElement == EASElement::None)
	{
		return 1.0f;
	}
	return AttackElement == GetWeaknessOf(DefenderElement) ? FMath::Max(1.0f, ElementWeaknessMultiplier) : 1.0f;
}

float UASCombatImpactSettings::GetMeleeHitStopDuration(const EASImpactPreset ImpactPreset) const
{
	switch (ImpactPreset)
	{
	case EASImpactPreset::Standard:
		return FMath::Max(0.0f, MeleeStandardHitStop);
	case EASImpactPreset::Heavy:
		return FMath::Max(0.0f, MeleeHeavyHitStop);
	case EASImpactPreset::Knockdown:
		return FMath::Max(0.0f, MeleeKnockdownHitStop);
	case EASImpactPreset::None:
	case EASImpactPreset::Rapid:
	default:
		return 0.0f;
	}
}
