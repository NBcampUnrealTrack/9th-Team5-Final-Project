#pragma once

#include "CoreMinimal.h"
#include "Engine/DeveloperSettings.h"
#include "Mass/Monster/Data/ASMassMonsterAudioProfile.h"
#include "ASMonsterAudioSettings.generated.h"

class AActor;
class UAnimMontage;
class USoundAttenuation;
class USoundBase;
class USoundConcurrency;

/** Mixing rule for one monster audio event (hit, death, attack, suicide warning). */
USTRUCT()
struct APOCALYPSESURVIVAL_API FASMonsterAudioEventRule
{
	GENERATED_BODY()

	/** Voices of this event that may play at once across all monsters. */
	UPROPERTY(EditAnywhere, Category = "Rule", meta = (ClampMin = "0"))
	int32 MaxActive = 4;

	/** Excludes these voices from the shared and tier budgets while keeping the event limit. */
	UPROPERTY(EditAnywhere, Category = "Rule")
	bool bExemptFromVoiceBudget = false;

	/** Minimum time between two starts of this event for the same tier. */
	UPROPERTY(EditAnywhere, Category = "Rule", meta = (ClampMin = "0.0", Units = "s"))
	float MinInterval = 0.05f;

	/** Higher values win the voice budget first. Scaled down with listener distance. */
	UPROPERTY(EditAnywhere, Category = "Rule", meta = (ClampMin = "0.0"))
	float Importance = 0.3f;

	/** Swarm requests of this event close together in one frame become one louder voice. */
	UPROPERTY(EditAnywhere, Category = "Rule")
	bool bAllowMerge = true;

	/** Allows a small random start delay that breaks phase-aligned stacking. */
	UPROPERTY(EditAnywhere, Category = "Rule")
	bool bAllowStartJitter = true;

	/** Disabling this preserves the authored duration of a timed cue. */
	UPROPERTY(EditAnywhere, Category = "Rule")
	bool bAllowPitchVariation = true;

	/** Keeps requests beyond the cull distance, for warnings the player must notice. */
	UPROPERTY(EditAnywhere, Category = "Rule")
	bool bIgnoreCullDistance = false;

	/** Plays with the director's combat attenuation instead of the profile's attenuation. */
	UPROPERTY(EditAnywhere, Category = "Rule")
	bool bUseCombatAttenuation = false;

	/**
	 * Each voice of this event already playing lowers a new voice by this much.
	 * Several voices stay audible without their sum clipping.
	 */
	UPROPERTY(EditAnywhere, Category = "Rule", meta = (ClampMin = "0.0", Units = "dB"))
	float StackAttenuationDb = 0.0f;

	/** Level trim applied to every voice of this event on top of the profile's trim. */
	UPROPERTY(EditAnywhere, Category = "Rule", meta = (Units = "dB"))
	float VolumeDb = 0.0f;

	/** Safety-net group applied to every voice of this event. Empty uses the profile's group. */
	UPROPERTY(EditAnywhere, Category = "Rule")
	TSoftObjectPtr<USoundConcurrency> Concurrency;
};

/** Per profile and event trim, e.g. to silence one monster kind's clip without editing its profile. */
USTRUCT()
struct APOCALYPSESURVIVAL_API FASMonsterAudioProfileEventOverride
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, Category = "Override")
	TSoftObjectPtr<UASMassMonsterAudioProfile> Profile;

	UPROPERTY(EditAnywhere, Category = "Override")
	EASMassMonsterAudioEvent Event = EASMassMonsterAudioEvent::Hit;

	UPROPERTY(EditAnywhere, Category = "Override")
	bool bMute = false;

	UPROPERTY(EditAnywhere, Category = "Override", meta = (Units = "dB"))
	float VolumeDb = 0.0f;
};

/** Gives actor monsters of a class (elites) a profile whose footstep and montage sounds the director plays. */
USTRUCT()
struct APOCALYPSESURVIVAL_API FASMonsterActorAudioBinding
{
	GENERATED_BODY()

	/** Matches this class and its children. */
	UPROPERTY(EditAnywhere, Category = "Binding")
	TSoftClassPtr<AActor> ActorClass;

	UPROPERTY(EditAnywhere, Category = "Binding")
	TSoftObjectPtr<UASMassMonsterAudioProfile> Profile;
};

/** Starting this montage on a bound actor plays the event's sound from that actor's profile. */
USTRUCT()
struct APOCALYPSESURVIVAL_API FASMonsterMontageAudioEvent
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, Category = "Montage")
	TSoftObjectPtr<UAnimMontage> Montage;

	UPROPERTY(EditAnywhere, Category = "Montage")
	EASMassMonsterAudioEvent Event = EASMassMonsterAudioEvent::ChargeWindup;
};

/** Project-wide monster audio mix. Values live in DefaultGame.ini. */
UCLASS(Config = Game, DefaultConfig, meta = (DisplayName = "Monster Audio"))
class APOCALYPSESURVIVAL_API UASMonsterAudioSettings : public UDeveloperSettings
{
	GENERATED_BODY()

public:
	UASMonsterAudioSettings();
	const FASMonsterAudioEventRule& GetRule(EASMassMonsterAudioEvent Event) const;
	/** Returns the extra trim for this profile and event; sets bOutMuted when the event is silenced. */
	float GetProfileEventTrimDb(const UASMassMonsterAudioProfile* Profile, EASMassMonsterAudioEvent Event, bool& bOutMuted) const;

	/** Budgeted monster voices across all tiers that may play at once. */
	UPROPERTY(Config, EditAnywhere, Category = "Budget", meta = (ClampMin = "1"))
	int32 MaxActiveVoices = 10;

	/** Part of MaxActiveVoices that swarm monsters may never take. */
	UPROPERTY(Config, EditAnywhere, Category = "Budget", meta = (ClampMin = "0"))
	int32 EliteReservedVoices = 2;

	/** Added to an elite request's score so it wins over swarm requests. */
	UPROPERTY(Config, EditAnywhere, Category = "Budget", meta = (ClampMin = "0.0"))
	float EliteImportanceBonus = 0.5f;

	UPROPERTY(Config, EditAnywhere, Category = "Events")
	FASMonsterAudioEventRule HitRule;

	UPROPERTY(Config, EditAnywhere, Category = "Events")
	FASMonsterAudioEventRule DeathRule;

	UPROPERTY(Config, EditAnywhere, Category = "Events")
	FASMonsterAudioEventRule AttackRule;

	UPROPERTY(Config, EditAnywhere, Category = "Events")
	FASMonsterAudioEventRule SuicideWarningRule;

	UPROPERTY(Config, EditAnywhere, Category = "Events")
	FASMonsterAudioEventRule ExplosionRule;

	UPROPERTY(Config, EditAnywhere, Category = "Events")
	FASMonsterAudioEventRule FootstepRule;

	UPROPERTY(Config, EditAnywhere, Category = "Events")
	FASMonsterAudioEventRule ChargeWindupRule;

	UPROPERTY(Config, EditAnywhere, Category = "Events")
	FASMonsterAudioEventRule ChargeLaunchRule;

	UPROPERTY(Config, EditAnywhere, Category = "Events")
	FASMonsterAudioEventRule ChargeRecoveryRule;

	UPROPERTY(Config, EditAnywhere, Category = "Events")
	FASMonsterAudioEventRule ChargeWallRule;

	UPROPERTY(Config, EditAnywhere, Category = "Events")
	FASMonsterAudioEventRule BeamChargeRule;

	UPROPERTY(Config, EditAnywhere, Category = "Events")
	FASMonsterAudioEventRule BeamFireRule;

	UPROPERTY(Config, EditAnywhere, Category = "Events")
	FASMonsterAudioEventRule FieldThrowRule;

	UPROPERTY(Config, EditAnywhere, Category = "Events")
	FASMonsterAudioEventRule FieldImpactRule;

	UPROPERTY(Config, EditAnywhere, Category = "Events")
	FASMonsterAudioEventRule FieldLoopRule;

	UPROPERTY(Config, EditAnywhere, Category = "Events")
	FASMonsterAudioEventRule ChargeStepRule;

	/** Tag sounds (TagSounds on profiles) use the rule of their layer. */
	UPROPERTY(Config, EditAnywhere, Category = "Pattern Layers")
	FASMonsterAudioEventRule PatternTelegraphRule;

	UPROPERTY(Config, EditAnywhere, Category = "Pattern Layers")
	FASMonsterAudioEventRule PatternStrikeRule;

	UPROPERTY(Config, EditAnywhere, Category = "Pattern Layers")
	FASMonsterAudioEventRule PatternBodyRule;

	UPROPERTY(Config, EditAnywhere, Category = "Pattern Layers")
	FASMonsterAudioEventRule PatternSustainRule;

	UPROPERTY(Config, EditAnywhere, Category = "Mass Monsters")
	FASMonsterAudioEventRule DownedRule;

	UPROPERTY(Config, EditAnywhere, Category = "Mass Monsters")
	FASMonsterAudioEventRule GetUpRule;

	UPROPERTY(Config, EditAnywhere, Category = "Mass Monsters")
	FASMonsterAudioEventRule FinishRule;

	UPROPERTY(Config, EditAnywhere, Category = "Mass Monsters")
	FASMonsterAudioEventRule CastLoopRule;

	UPROPERTY(Config, EditAnywhere, Category = "Mass Monsters")
	FASMonsterAudioEventRule ReviveSuccessRule;

	UPROPERTY(Config, EditAnywhere, Category = "Mass Monsters")
	FASMonsterAudioEventRule MovementRule;

	UPROPERTY(Config, EditAnywhere, Category = "Mass Monsters", meta = (ClampMin = "0.0", Units = "s"))
	float CastCancelFadeTime = 0.0f;

	/** A new voice tag sound (bVoice) fades out the monster's previous voice over this time. */
	UPROPERTY(Config, EditAnywhere, Category = "Pattern Layers", meta = (ClampMin = "0.0", Units = "s"))
	float VoiceReplaceFadeTime = 0.1f;

	/** Fade when a sustain tag loop is stopped by its cue. */
	UPROPERTY(Config, EditAnywhere, Category = "Pattern Layers", meta = (ClampMin = "0.0", Units = "s"))
	float PatternSustainFadeTime = 0.15f;

	/**
	 * Actor monsters that get footstep and montage sounds. Swarm (Mass) monsters use the swarm bed instead.
	 * Actors a bound monster owns (beam telegraphs, projectiles, ground fields) use the same profile.
	 */
	UPROPERTY(Config, EditAnywhere, Category = "Actor Monsters")
	TArray<FASMonsterActorAudioBinding> ActorAudioProfiles;

	/** Montages whose start plays an event on bound actors. Unbound actors sharing a montage stay silent. */
	UPROPERTY(Config, EditAnywhere, Category = "Actor Monsters")
	TArray<FASMonsterMontageAudioEvent> MontageAudioEvents;

	/** Fade when the last source of a shared actor loop (e.g. every poison pool) is gone. */
	UPROPERTY(Config, EditAnywhere, Category = "Actor Monsters", meta = (ClampMin = "0.0", Units = "s"))
	float ActorLoopFadeTime = 0.4f;

	/** Time for the shared loop to glide to a new nearest source. */
	UPROPERTY(Config, EditAnywhere, Category = "Actor Monsters", meta = (ClampMin = "0.0", Units = "s"))
	float ActorLoopMoveSmoothTime = 0.15f;

	/** Each source beyond the first raises the shared loop by this much, so more pools sound more dangerous. */
	UPROPERTY(Config, EditAnywhere, Category = "Actor Monsters", meta = (ClampMin = "0.0", Units = "dB"))
	float ActorLoopGainPerExtraSourceDb = 1.0f;

	UPROPERTY(Config, EditAnywhere, Category = "Actor Monsters", meta = (ClampMin = "0.0", Units = "dB"))
	float ActorLoopMaxExtraGainDb = 3.0f;

	/** A ChargeRecovery montage counts as a wall stop when world geometry lies this far beyond the capsule ahead. */
	UPROPERTY(Config, EditAnywhere, Category = "Actor Monsters", meta = (ClampMin = "0.0", Units = "cm"))
	float ChargeWallProbeDistance = 80.0f;

	/**
	 * After standing still, the first footstep comes once this fraction of the stride is walked.
	 * Monsters that move in short bursts (shorter than one stride) would otherwise never step.
	 */
	UPROPERTY(Config, EditAnywhere, Category = "Actor Monsters", meta = (ClampMin = "0.0", ClampMax = "1.0"))
	float FootstepFirstStepFraction = 0.25f;

	/** Explosion used by profiles that leave ExplosionSound empty. */
	UPROPERTY(Config, EditAnywhere, Category = "Events")
	TSoftObjectPtr<USoundBase> DefaultExplosionSound;

	UPROPERTY(Config, EditAnywhere, Category = "Events")
	TArray<FASMonsterAudioProfileEventOverride> ProfileEventOverrides;

	UPROPERTY(Config, EditAnywhere, Category = "Merge", meta = (ClampMin = "0.0", Units = "cm"))
	float MergeRadius = 500.0f;

	UPROPERTY(Config, EditAnywhere, Category = "Merge", meta = (ClampMin = "0.0", Units = "dB"))
	float MergeGainPerDoublingDb = 3.0f;

	UPROPERTY(Config, EditAnywhere, Category = "Merge", meta = (ClampMin = "0.0", Units = "dB"))
	float MergeGainMaxDb = 6.0f;

	/** Pitch multiplier varies by up to this fraction either way. */
	UPROPERTY(Config, EditAnywhere, Category = "Variation", meta = (ClampMin = "0.0", ClampMax = "0.5"))
	float PitchRandomRange = 0.06f;

	UPROPERTY(Config, EditAnywhere, Category = "Variation", meta = (ClampMin = "0.0", Units = "dB"))
	float VolumeRandomDb = 2.0f;

	UPROPERTY(Config, EditAnywhere, Category = "Variation", meta = (ClampMin = "0.0", Units = "s"))
	float StartJitterMax = 0.03f;

	/** Requests farther than this from every local listener are dropped. */
	UPROPERTY(Config, EditAnywhere, Category = "Distance", meta = (ClampMin = "0.0", Units = "cm"))
	float CullDistance = 2500.0f;

	/** Minimum fraction of event importance retained at the cull boundary and beyond. */
	UPROPERTY(Config, EditAnywhere, Category = "Distance", meta = (ClampMin = "0.0", ClampMax = "1.0"))
	float MinimumDistanceWeight = 0.05f;

	/**
	 * Measures distance from each local player's pawn instead of the audio listener.
	 * Leave off while the camera moves the listener's attenuation origin to its ground focus,
	 * so culling and ranking use the same point as the engine's volume falloff.
	 */
	UPROPERTY(Config, EditAnywhere, Category = "Distance")
	bool bUsePawnAsListener = false;

	/** Builds the combat attenuation below at runtime and uses it for rules that opt in and for the swarm bed. */
	UPROPERTY(Config, EditAnywhere, Category = "Combat Attenuation")
	bool bOverrideCombatAttenuation = false;

	/**
	 * Full-volume radius around the listener's attenuation origin (the camera focus) at full zoom-in.
	 * The radius blends toward the max-zoom value with the camera zoom, so the screen edge sounds alike at any zoom.
	 */
	UPROPERTY(Config, EditAnywhere, Category = "Combat Attenuation", meta = (ClampMin = "0.0", Units = "cm"))
	float CombatAttenuationInnerRadiusAtMinZoom = 0.0f;

	/** Full-volume radius at full zoom-out. */
	UPROPERTY(Config, EditAnywhere, Category = "Combat Attenuation", meta = (ClampMin = "0.0", Units = "cm"))
	float CombatAttenuationInnerRadiusAtMaxZoom = 0.0f;

	/** Falloff length beyond the inner radius at full zoom-in. */
	UPROPERTY(Config, EditAnywhere, Category = "Combat Attenuation", meta = (ClampMin = "0.0", Units = "cm"))
	float CombatAttenuationFalloffDistanceAtMinZoom = 0.0f;

	/** Falloff length beyond the inner radius at full zoom-out. */
	UPROPERTY(Config, EditAnywhere, Category = "Combat Attenuation", meta = (ClampMin = "0.0", Units = "cm"))
	float CombatAttenuationFalloffDistanceAtMaxZoom = 0.0f;

	/** Level at the end of the falloff (natural sound model). The engine default is -60. */
	UPROPERTY(Config, EditAnywhere, Category = "Combat Attenuation", meta = (ClampMax = "0.0", Units = "dB"))
	float CombatAttenuationDbAtMax = -60.0f;

	/**
	 * Zoom change (0-1) that re-applies the attenuation to long-lived voices (swarm bed, actor loops).
	 * New voices always use the current zoom; settled zoom is also re-applied once.
	 */
	UPROPERTY(Config, EditAnywhere, Category = "Combat Attenuation", meta = (ClampMin = "0.0", ClampMax = "1.0"))
	float CombatAttenuationRefreshZoomDelta = 0.05f;

	UPROPERTY(Config, EditAnywhere, Category = "Swarm Bed")
	TSoftObjectPtr<USoundBase> BedSound;

	/** Loop for profiles assigned to the zombie crowd bed. */
	UPROPERTY(Config, EditAnywhere, Category = "Swarm Bed")
	TSoftObjectPtr<USoundBase> ZombieBedSound;

	/** Counts only monsters playing their walk clip, so standing or attacking swarms stay silent. */
	UPROPERTY(Config, EditAnywhere, Category = "Swarm Bed")
	bool bBedCountsOnlyWalkingMonsters = false;

	UPROPERTY(Config, EditAnywhere, Category = "Swarm Bed")
	TSoftObjectPtr<USoundAttenuation> BedAttenuation;

	UPROPERTY(Config, EditAnywhere, Category = "Swarm Bed")
	FName BedDensityParameterName;

	UPROPERTY(Config, EditAnywhere, Category = "Swarm Bed", meta = (ClampMin = "0.0", Units = "cm"))
	float BedRadius;

	UPROPERTY(Config, EditAnywhere, Category = "Swarm Bed", meta = (ClampMin = "0.0"))
	float FullDensityCount;

	UPROPERTY(Config, EditAnywhere, Category = "Swarm Bed", meta = (ClampMin = "0.0", Units = "s"))
	float DensityAttackTime;

	UPROPERTY(Config, EditAnywhere, Category = "Swarm Bed", meta = (ClampMin = "0.0", Units = "s"))
	float DensityReleaseTime;

	UPROPERTY(Config, EditAnywhere, Category = "Swarm Bed", meta = (ClampMin = "0.0", ClampMax = "1.0"))
	float BedStartThreshold;

	UPROPERTY(Config, EditAnywhere, Category = "Swarm Bed", meta = (ClampMin = "0.0", Units = "s"))
	float BedFadeTime;

	UPROPERTY(Config, EditAnywhere, Category = "Swarm Bed", meta = (ClampMin = "0.0", Units = "s"))
	float BedStopDelay;

	UPROPERTY(Config, EditAnywhere, Category = "Swarm Bed", meta = (Units = "dB"))
	float BedVolumeDb;

	UPROPERTY(Config, EditAnywhere, Category = "Swarm Bed", meta = (ClampMin = "0.0", Units = "s"))
	float UpdateInterval;
};
