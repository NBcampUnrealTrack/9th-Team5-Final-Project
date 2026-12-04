#include "Mass/Monster/Audio/ASMonsterAudioSettings.h"

#include "Sound/SoundAttenuation.h"
#include "Sound/SoundBase.h"
#include "Sound/SoundConcurrency.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(ASMonsterAudioSettings)

UASMonsterAudioSettings::UASMonsterAudioSettings()
{
	HitRule.bUseCombatAttenuation = true;
	DeathRule.bUseCombatAttenuation = true;
	AttackRule.bUseCombatAttenuation = true;
	DeathRule.MinInterval = 0.06f;
	DeathRule.Importance = 0.5f;
	AttackRule.MaxActive = 3;
	AttackRule.MinInterval = 0.08f;
	AttackRule.Importance = 0.7f;
	SuicideWarningRule.MaxActive = 3;
	SuicideWarningRule.StackAttenuationDb = 4.0f;
	SuicideWarningRule.VolumeDb = -4.0f;
	SuicideWarningRule.bExemptFromVoiceBudget = true;
	SuicideWarningRule.MinInterval = 0.05f;
	SuicideWarningRule.Importance = 1.0f;
	SuicideWarningRule.bAllowMerge = false;
	SuicideWarningRule.bAllowStartJitter = false;
	SuicideWarningRule.bAllowPitchVariation = false;
	SuicideWarningRule.bIgnoreCullDistance = true;
	ExplosionRule.MaxActive = 3;
	ExplosionRule.StackAttenuationDb = 4.0f;
	ExplosionRule.VolumeDb = -6.0f;
	ExplosionRule.bUseCombatAttenuation = true;
	ExplosionRule.bExemptFromVoiceBudget = true;
	ExplosionRule.MinInterval = 0.03f;
	ExplosionRule.Importance = 1.0f;
	ExplosionRule.bAllowStartJitter = false;
	for (FASMonsterAudioEventRule* Rule : {&FootstepRule, &ChargeWindupRule, &ChargeLaunchRule, &ChargeRecoveryRule, &ChargeWallRule,
		&BeamChargeRule, &BeamFireRule, &FieldThrowRule, &FieldImpactRule, &FieldLoopRule, &ChargeStepRule,
		&PatternTelegraphRule, &PatternStrikeRule, &PatternBodyRule, &PatternSustainRule})
	{
		Rule->bAllowMerge = false;
		Rule->bAllowStartJitter = false;
		Rule->bUseCombatAttenuation = true;
		// Few actor monsters make these; they must not take voices from swarm combat sounds.
		Rule->bExemptFromVoiceBudget = true;
	}
	FootstepRule.MaxActive = 4;
	FootstepRule.MinInterval = 0.07f;
	FootstepRule.Importance = 0.1f;
	ChargeWindupRule.MaxActive = 2;
	ChargeWindupRule.Importance = 0.9f;
	ChargeLaunchRule.MaxActive = 2;
	ChargeLaunchRule.Importance = 0.8f;
	ChargeRecoveryRule.MaxActive = 2;
	ChargeRecoveryRule.Importance = 0.6f;
	ChargeWallRule.MaxActive = 2;
	ChargeWallRule.Importance = 0.9f;
	BeamChargeRule.MaxActive = 2;
	BeamChargeRule.Importance = 0.9f;
	// The build-up must end on the shot, so keep its authored length.
	BeamChargeRule.bAllowPitchVariation = false;
	BeamFireRule.MaxActive = 2;
	BeamFireRule.Importance = 1.0f;
	FieldThrowRule.MaxActive = 2;
	FieldThrowRule.Importance = 0.7f;
	FieldImpactRule.MaxActive = 3;
	FieldImpactRule.Importance = 0.8f;
	FieldLoopRule.MaxActive = 3;
	ChargeStepRule.MaxActive = 3;
	ChargeStepRule.MinInterval = 0.05f;
	ChargeStepRule.Importance = 0.4f;
	PatternTelegraphRule.MaxActive = 2;
	PatternTelegraphRule.Importance = 1.0f;
	PatternTelegraphRule.bIgnoreCullDistance = true;
	PatternTelegraphRule.bAllowPitchVariation = false;
	PatternStrikeRule.MaxActive = 4;
	PatternStrikeRule.MinInterval = 0.03f;
	PatternStrikeRule.Importance = 1.0f;
	PatternBodyRule.MaxActive = 3;
	PatternBodyRule.Importance = 0.5f;
	PatternSustainRule.MaxActive = 3;
	PatternSustainRule.Importance = 0.3f;
	PatternSustainRule.bAllowPitchVariation = false;
	for (FASMonsterAudioEventRule* Rule : {&DownedRule, &GetUpRule, &FinishRule, &CastLoopRule, &ReviveSuccessRule})
	{
		Rule->bAllowMerge = false;
		Rule->bAllowStartJitter = false;
		Rule->MinInterval = 0.0f;
		Rule->Importance = AttackRule.Importance;
	}
	DownedRule.Importance = SuicideWarningRule.Importance;
	DownedRule.bUseCombatAttenuation = true;
	GetUpRule.bIgnoreCullDistance = true;
	FinishRule.bUseCombatAttenuation = true;
	CastLoopRule.bAllowPitchVariation = false;
}

const FASMonsterAudioEventRule& UASMonsterAudioSettings::GetRule(const EASMassMonsterAudioEvent Event) const
{
	switch (Event)
	{
	case EASMassMonsterAudioEvent::Hit: return HitRule;
	case EASMassMonsterAudioEvent::Death: return DeathRule;
	case EASMassMonsterAudioEvent::Attack: return AttackRule;
	case EASMassMonsterAudioEvent::SuicideWarning: return SuicideWarningRule;
	case EASMassMonsterAudioEvent::Explosion: return ExplosionRule;
	case EASMassMonsterAudioEvent::Footstep: return FootstepRule;
	case EASMassMonsterAudioEvent::ChargeWindup: return ChargeWindupRule;
	case EASMassMonsterAudioEvent::ChargeLaunch: return ChargeLaunchRule;
	case EASMassMonsterAudioEvent::ChargeRecovery: return ChargeRecoveryRule;
	case EASMassMonsterAudioEvent::ChargeWall: return ChargeWallRule;
	case EASMassMonsterAudioEvent::BeamCharge: return BeamChargeRule;
	case EASMassMonsterAudioEvent::BeamFire: return BeamFireRule;
	case EASMassMonsterAudioEvent::FieldThrow: return FieldThrowRule;
	case EASMassMonsterAudioEvent::FieldImpact: return FieldImpactRule;
	case EASMassMonsterAudioEvent::FieldLoop: return FieldLoopRule;
	case EASMassMonsterAudioEvent::ChargeStep: return ChargeStepRule;
	case EASMassMonsterAudioEvent::PatternTelegraph: return PatternTelegraphRule;
	case EASMassMonsterAudioEvent::PatternStrike: return PatternStrikeRule;
	case EASMassMonsterAudioEvent::PatternBody: return PatternBodyRule;
	case EASMassMonsterAudioEvent::PatternSustain: return PatternSustainRule;
	case EASMassMonsterAudioEvent::Downed: return DownedRule;
	case EASMassMonsterAudioEvent::GetUp: return GetUpRule;
	case EASMassMonsterAudioEvent::Finish: return FinishRule;
	case EASMassMonsterAudioEvent::CastLoop: return CastLoopRule;
	case EASMassMonsterAudioEvent::ReviveSuccess: return ReviveSuccessRule;
	case EASMassMonsterAudioEvent::Movement: return MovementRule;
	}
	return HitRule;
}

float UASMonsterAudioSettings::GetProfileEventTrimDb(const UASMassMonsterAudioProfile* Profile,
	const EASMassMonsterAudioEvent Event, bool& bOutMuted) const
{
	bOutMuted = false;
	float TrimDb = 0.0f;
	for (const FASMonsterAudioProfileEventOverride& Override : ProfileEventOverrides)
	{
		if (Override.Event == Event && Profile && Override.Profile.Get() == Profile)
		{
			bOutMuted |= Override.bMute;
			TrimDb += Override.VolumeDb;
		}
	}
	return TrimDb;
}
