#pragma once

#include "CoreMinimal.h"
#include "Engine/DataAsset.h"
#include "GameplayTagContainer.h"
#include "NativeGameplayTags.h"
#include "Templates/SubclassOf.h"
#include "ASMassMonsterAudioProfile.generated.h"

class UCameraShakeBase;
class USoundAttenuation;
class USoundBase;
class USoundConcurrency;
class USoundSubmix;
class UWorld;

UENUM(BlueprintType)
enum class EASMassMonsterAudioEvent : uint8
{
	Hit,
	Death,
	Attack,
	SuicideWarning,
	/** Suicide spider detonation, scheduled at fuse start so it lands on the blast frame. */
	Explosion,
	/** Actor monsters: one step per stride of ground travelled. */
	Footstep,
	/** Actor monsters: started by the montages mapped in Monster Audio settings. */
	ChargeWindup,
	ChargeLaunch,
	ChargeRecovery,
	/** Replaces ChargeRecovery when the actor stopped against a wall. */
	ChargeWall,
	/** Beam telegraph appears; the clip should build up to the shot. */
	BeamCharge,
	BeamFire,
	/** Lobbed ground-field projectile leaves the monster. */
	FieldThrow,
	FieldImpact,
	/** Looping sound for as long as the ground field exists. The wave must be set to loop. */
	FieldLoop,
	/** Actor monsters: one heavy step per ChargeStepDistance travelled while the charge launch montage plays. */
	ChargeStep,
	/**
	 * Pattern sounds found by gameplay tag in TagSounds. The event is the mix layer and decides the rule:
	 * warnings before an attack, hits, body movement, and loops that last while a pattern phase lasts.
	 */
	PatternTelegraph,
	PatternStrike,
	PatternBody,
	PatternSustain,
	Downed,
	GetUp,
	Finish,
	CastLoop,
	ReviveSuccess,
	Movement,
};

inline constexpr int32 ASMassMonsterAudioEventCount = static_cast<int32>(EASMassMonsterAudioEvent::Movement) + 1;

/** Mix layer of a tag sound. Maps to one of the Pattern* events and its rule in Monster Audio settings. */
UENUM(BlueprintType)
enum class EASMonsterAudioLayer : uint8
{
	/** Warns of an attack (roar, hiss, growl). Never culled by distance. */
	Telegraph,
	Strike,
	Body,
	/** Looping while a phase lasts. Started and stopped by the cue, not played once. */
	Sustain,
};

/** What a tag cue sent to every machine does with its sound. */
UENUM()
enum class EASMonsterAudioCueKind : uint8
{
	Play,
	/** Sustain layer: start (or join) the looping sound on the actor. */
	LoopStart,
	LoopStop,
};

/** One pattern sound looked up by gameplay tag. */
USTRUCT(BlueprintType)
struct APOCALYPSESURVIVAL_API FASMonsterTagSound
{
	GENERATED_BODY()

	/** Sustain sounds must be set to loop. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Audio")
	TObjectPtr<USoundBase> Sound;

	/**
	 * Other takes of the same sound. Each play picks Sound or one of these at random, never the take the
	 * same actor played last. Sustain loops use Sound only.
	 */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Audio")
	TArray<TObjectPtr<USoundBase>> Variants;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Audio", meta = (Units = "dB"))
	float VolumeDb = 0.0f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Audio")
	EASMonsterAudioLayer Layer = EASMonsterAudioLayer::Strike;

	/**
	 * Times the clip so it ends when the cue's magnitude in seconds runs out (a fall that lands then, a flight
	 * that arrives then): delayed when the clip is shorter, started partway when it is longer.
	 */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Audio")
	bool bEndAtMagnitude = false;

	/** Pitch drops by this fraction per cue index (shockwave 2 lower than 1). Negative raises it. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Audio", meta = (ClampMin = "-0.5", ClampMax = "0.5"))
	float PitchStepPerIndex = 0.0f;

	/** The monster's voice: a new voice fades out the one still playing, so roars never stack. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Audio")
	bool bVoice = false;

	/** Cues of this tag from the same actor closer together than this are dropped (fast repeated hits). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Audio", meta = (ClampMin = "0", Units = "s"))
	float MinInterval = 0.0f;

	/** Dropped while the monster's voice is playing, so a pain grunt never cuts a warning roar. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Audio")
	bool bSkipWhileVoicePlaying = false;

	/** Negative values keep the director's default for tagged loops. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Audio", meta = (ClampMin = "-1", Units = "s"))
	float LoopFadeTime = -1.0f;

	/** Negative values keep the director's random pitch range for the layer. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Audio", meta = (ClampMin = "-1", ClampMax = "0.5"))
	float PitchRandomRange = -1.0f;

	/** Sound plus Variants. */
	int32 GetTakeCount() const { return 1 + Variants.Num(); }

	/** Take 0 is Sound; 1.. are Variants. An empty or out of range variant falls back to Sound. */
	USoundBase* GetTake(const int32 Take) const
	{
		USoundBase* Variant = Take > 0 && Variants.IsValidIndex(Take - 1) ? Variants[Take - 1].Get() : nullptr;
		return Variant ? Variant : Sound.Get();
	}
};

USTRUCT(BlueprintType)
struct APOCALYPSESURVIVAL_API FASMonsterCameraShakeEntry
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, Category = "CameraShake")
	TSubclassOf<UCameraShakeBase> ShakeClass;

	UPROPERTY(EditAnywhere, Category = "CameraShake", meta = (ClampMin = "0"))
	float Scale = 1.0f;

	UPROPERTY(EditAnywhere, Category = "CameraShake", meta = (ClampMin = "0", Units = "cm"))
	float InnerRadius = 500.0f;

	UPROPERTY(EditAnywhere, Category = "CameraShake", meta = (ClampMin = "0", Units = "cm"))
	float OuterRadius = 1800.0f;

	UPROPERTY(EditAnywhere, Category = "CameraShake", meta = (ClampMin = "0", Units = "s"))
	float Delay = 0.0f;

	UPROPERTY(EditAnywhere, Category = "CameraShake", meta = (ClampMin = "0", Units = "s"))
	float MinInterval = 0.0f;

	/** Apply the interval to this tag across all sources in the local world. */
	UPROPERTY(EditAnywhere, Category = "CameraShake")
	bool bShareIntervalAcrossSources = false;

	UPROPERTY(EditAnywhere, Category = "CameraShake")
	int32 IndexBase = 0;

	UPROPERTY(EditAnywhere, Category = "CameraShake", meta = (ClampMin = "0"))
	float ScalePerIndexMultiplier = 1.0f;

	UPROPERTY(EditAnywhere, Category = "CameraShake")
	bool bOnlyFirstIndex = false;
};

/** Tags any actor monster sends on its own; each plays only when the monster's profile has a sound for it. */
namespace ASMonsterAudioTags
{
	/** Health dropped and the monster lives. Sent on every machine from the replicated health change. */
	UE_DECLARE_GAMEPLAY_TAG_EXTERN(Body_Hit);
	/** Same moment as Body_Hit; meant for an occasional pain voice (use MinInterval). */
	UE_DECLARE_GAMEPLAY_TAG_EXTERN(Body_HurtVoice);
	/** Health reached zero. */
	UE_DECLARE_GAMEPLAY_TAG_EXTERN(Body_Death);
	/** A group of feet lands (UASAnimNotify_MonsterFootstep in the walk and turn animations). */
	UE_DECLARE_GAMEPLAY_TAG_EXTERN(Body_Footstep);
	/** Concentric burst ring erupts (UASMonsterConcentricBurstAbility). Index = ring number from 0, for a pitch step. */
	UE_DECLARE_GAMEPLAY_TAG_EXTERN(Attack_RingBurst);
	/** Radial fissure warning while the sectors are shown. Magnitude = seconds until the first burst (end aligned). */
	UE_DECLARE_GAMEPLAY_TAG_EXTERN(Attack_FissureTelegraph);
	/** Radial fissure burst step moving outward. Index = step from 0. */
	UE_DECLARE_GAMEPLAY_TAG_EXTERN(Attack_FissureBurst);
}

namespace ASMonsterAudio
{
	APOCALYPSESURVIVAL_API EASMassMonsterAudioEvent GetLayerEvent(EASMonsterAudioLayer Layer);
	APOCALYPSESURVIVAL_API bool IsPatternEvent(EASMassMonsterAudioEvent Event);
}

/** Decides which mixing rules the audio director applies to a monster's sounds. */
UENUM(BlueprintType)
enum class EASMonsterAudioTier : uint8
{
	/** Large crowds: requests merge, compete for the shared budget, and can be dropped. */
	Swarm,
	/** Few important monsters: never merged and can use voices reserved from the swarm. */
	Elite,
};

inline constexpr int32 ASMonsterAudioTierCount = 2;

/** Selects the crowd ambience this Mass profile contributes to. */
UENUM(BlueprintType)
enum class EASMonsterSwarmBed : uint8
{
	Default,
	Zombie,
	None,
};

/** Sounds for one monster kind. Requests go through UASMonsterAudioDirector, which picks what is heard. */
UCLASS(BlueprintType, Const)
class APOCALYPSESURVIVAL_API UASMassMonsterAudioProfile : public UDataAsset
{
	GENERATED_BODY()

public:
	void PlayEventAtLocation(UWorld* World, EASMassMonsterAudioEvent EventType, const FVector& WorldLocation,
		float StartTime = 0.0f) const;
	void PlaySuicideWarningAtLocation(UWorld* World, const FVector& WorldLocation, float SecondsUntilExplosion) const;
	/** Plays the explosion when the fuse runs out. Call once when the fuse starts (server) or is first seen (client). */
	void PlaySuicideExplosionAtLocation(UWorld* World, const FVector& WorldLocation, float SecondsUntilExplosion) const;

	USoundBase* GetSound(EASMassMonsterAudioEvent EventType) const;
	EASMassMonsterAudioEvent GetDeathEvent(bool bFinishedWhileDowned) const
	{
		return bFinishedWhileDowned && FinishSound ? EASMassMonsterAudioEvent::Finish : EASMassMonsterAudioEvent::Death;
	}
	/** Null when the tag has no sound or its sound is empty. */
	const FASMonsterTagSound* FindTagSound(const FGameplayTag& Tag) const;

	/**
	 * Editor scripting (spider_audio_setup.py): sets or reads one TagSounds entry by tag name, because Python
	 * cannot build a gameplay tag. Returns false when the tag is not registered.
	 */
	UFUNCTION(BlueprintCallable, Category = "Audio|Editor")
	static bool SetProfileTagSound(UASMassMonsterAudioProfile* Profile, FName TagName, const FASMonsterTagSound& Entry);

	/** Removes the tag's sound so the moment stays silent. Returns false only when the tag is not registered. */
	UFUNCTION(BlueprintCallable, Category = "Audio|Editor")
	static bool RemoveProfileTagSound(UASMassMonsterAudioProfile* Profile, FName TagName);

	UFUNCTION(BlueprintCallable, Category = "Audio|Editor")
	static bool GetProfileTagSound(const UASMassMonsterAudioProfile* Profile, FName TagName, FASMonsterTagSound& OutEntry);

	UFUNCTION(BlueprintCallable, Category = "Audio|Editor")
	static TArray<FName> GetProfileTagNames(const UASMassMonsterAudioProfile* Profile);

	/** Editor scripting: builds a gameplay tag from its name (Python cannot). Returns an empty tag when it is not registered. */
	UFUNCTION(BlueprintCallable, Category = "Audio|Editor")
	static FGameplayTag MakeAudioTag(FName TagName);
	USoundAttenuation* GetAttenuation(EASMassMonsterAudioEvent EventType) const;
	USoundConcurrency* GetConcurrency(EASMassMonsterAudioEvent EventType) const;
	float GetVolumeDb(EASMassMonsterAudioEvent EventType) const;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Audio")
	EASMonsterAudioTier Tier = EASMonsterAudioTier::Swarm;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Audio|Mass")
	EASMonsterSwarmBed SwarmBed = EASMonsterSwarmBed::Default;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Audio")
	TObjectPtr<USoundBase> HitSound;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Audio")
	TObjectPtr<USoundBase> DeathSound;

	UPROPERTY(EditAnywhere, Category = "Audio")
	TObjectPtr<USoundBase> AttackSound;

	/** Seconds before a melee hit to start an attack clip with an audible lead-in. */
	UPROPERTY(EditAnywhere, Category = "Audio", meta = (ClampMin = "0.0", Units = "s"))
	float MeleeAttackSoundLeadTime = 0.0f;

	UPROPERTY(EditAnywhere, Category = "Audio")
	TObjectPtr<USoundBase> SuicideWarningSound;

	/** Empty uses the project default explosion sound from Monster Audio settings. */
	UPROPERTY(EditAnywhere, Category = "Audio")
	TObjectPtr<USoundBase> ExplosionSound;

	/** Actor monsters only. Played every FootstepStrideDistance of ground travel while moving. */
	UPROPERTY(EditAnywhere, Category = "Audio|Actor")
	TObjectPtr<USoundBase> FootstepSound;

	UPROPERTY(EditAnywhere, Category = "Audio|Actor", meta = (ClampMin = "1.0", Units = "cm"))
	float FootstepStrideDistance = 110.0f;

	/** Below this ground speed the monster counts as standing and makes no steps. */
	UPROPERTY(EditAnywhere, Category = "Audio|Actor", meta = (ClampMin = "0.0", Units = "cm/s"))
	float FootstepMinSpeed = 40.0f;

	UPROPERTY(EditAnywhere, Category = "Audio|Actor")
	TObjectPtr<USoundBase> ChargeWindupSound;

	UPROPERTY(EditAnywhere, Category = "Audio|Actor")
	TObjectPtr<USoundBase> ChargeLaunchSound;

	UPROPERTY(EditAnywhere, Category = "Audio|Actor")
	TObjectPtr<USoundBase> ChargeRecoverySound;

	/** Empty plays ChargeRecoverySound for wall stops too. */
	UPROPERTY(EditAnywhere, Category = "Audio|Actor")
	TObjectPtr<USoundBase> ChargeWallSound;

	/**
	 * Empty keeps the run inside ChargeLaunchSound (short charges).
	 * Set it for long charges: the launch clip stays short and steps follow the real travel distance.
	 */
	UPROPERTY(EditAnywhere, Category = "Audio|Actor")
	TObjectPtr<USoundBase> ChargeStepSound;

	UPROPERTY(EditAnywhere, Category = "Audio|Actor", meta = (ClampMin = "1.0", Units = "cm"))
	float ChargeStepDistance = 200.0f;

	/**
	 * Pattern sounds by gameplay tag: presentation cues the server sends (GameplayCue.*) and audio-only moments
	 * (MonsterAudio.*). A tag missing here stays silent for this monster.
	 */
	UPROPERTY(EditAnywhere, Category = "Audio|Pattern", meta = (Categories = "GameplayCue,MonsterAudio"))
	TMap<FGameplayTag, FASMonsterTagSound> TagSounds;

	/** Camera shakes triggered by gameplay tags independently of TagSounds. */
	UPROPERTY(EditAnywhere, Category = "CameraShake")
	TMap<FGameplayTag, FASMonsterCameraShakeEntry> CameraShakes;

	UPROPERTY(EditAnywhere, Category = "Audio|Actor")
	TObjectPtr<USoundBase> BeamChargeSound;

	UPROPERTY(EditAnywhere, Category = "Audio|Actor")
	TObjectPtr<USoundBase> BeamFireSound;

	UPROPERTY(EditAnywhere, Category = "Audio|Actor")
	TObjectPtr<USoundBase> FieldThrowSound;

	UPROPERTY(EditAnywhere, Category = "Audio|Actor")
	TObjectPtr<USoundBase> FieldImpactSound;

	UPROPERTY(EditAnywhere, Category = "Audio|Actor")
	TObjectPtr<USoundBase> FieldLoopSound;

	/** Per-event level trims so sources authored at different loudness sit together. */
	UPROPERTY(EditAnywhere, Category = "Audio|Level", meta = (Units = "dB"))
	float HitVolumeDb = 0.0f;

	UPROPERTY(EditAnywhere, Category = "Audio|Level", meta = (Units = "dB"))
	float DeathVolumeDb = 0.0f;

	UPROPERTY(EditAnywhere, Category = "Audio|Level", meta = (Units = "dB"))
	float AttackVolumeDb = 0.0f;

	UPROPERTY(EditAnywhere, Category = "Audio|Level", meta = (Units = "dB"))
	float SuicideWarningVolumeDb = 0.0f;

	UPROPERTY(EditAnywhere, Category = "Audio|Level", meta = (Units = "dB"))
	float ExplosionVolumeDb = 0.0f;

	UPROPERTY(EditAnywhere, Category = "Audio|Level", meta = (Units = "dB"))
	float FootstepVolumeDb = 0.0f;

	UPROPERTY(EditAnywhere, Category = "Audio|Level", meta = (Units = "dB"))
	float ChargeWindupVolumeDb = 0.0f;

	UPROPERTY(EditAnywhere, Category = "Audio|Level", meta = (Units = "dB"))
	float ChargeLaunchVolumeDb = 0.0f;

	UPROPERTY(EditAnywhere, Category = "Audio|Level", meta = (Units = "dB"))
	float ChargeRecoveryVolumeDb = 0.0f;

	UPROPERTY(EditAnywhere, Category = "Audio|Level", meta = (Units = "dB"))
	float ChargeWallVolumeDb = 0.0f;

	UPROPERTY(EditAnywhere, Category = "Audio|Level", meta = (Units = "dB"))
	float ChargeStepVolumeDb = 0.0f;

	UPROPERTY(EditAnywhere, Category = "Audio|Level", meta = (Units = "dB"))
	float BeamChargeVolumeDb = 0.0f;

	UPROPERTY(EditAnywhere, Category = "Audio|Level", meta = (Units = "dB"))
	float BeamFireVolumeDb = 0.0f;

	UPROPERTY(EditAnywhere, Category = "Audio|Level", meta = (Units = "dB"))
	float FieldThrowVolumeDb = 0.0f;

	UPROPERTY(EditAnywhere, Category = "Audio|Level", meta = (Units = "dB"))
	float FieldImpactVolumeDb = 0.0f;

	UPROPERTY(EditAnywhere, Category = "Audio|Level", meta = (Units = "dB"))
	float FieldLoopVolumeDb = 0.0f;

	UPROPERTY(EditAnywhere, Category = "Audio|Mass")
	TObjectPtr<USoundBase> DownedSound;

	UPROPERTY(EditAnywhere, Category = "Audio|Mass")
	TObjectPtr<USoundBase> GetUpSound;

	UPROPERTY(EditAnywhere, Category = "Audio|Mass")
	TObjectPtr<USoundBase> FinishSound;

	/** A looping cue owned by the active cast. */
	UPROPERTY(EditAnywhere, Category = "Audio|Mass")
	TObjectPtr<USoundBase> CastLoopSound;

	UPROPERTY(EditAnywhere, Category = "Audio|Mass")
	TObjectPtr<USoundBase> ReviveSuccessSound;

	UPROPERTY(EditAnywhere, Category = "Audio|Mass")
	TObjectPtr<USoundBase> MovementSound;

	UPROPERTY(EditAnywhere, Category = "Audio|Mass", meta = (ClampMin = "0.0", Units = "s"))
	FVector2D MovementInterval = FVector2D::ZeroVector;

	UPROPERTY(EditAnywhere, Category = "Audio|Mass")
	bool bOneMovementSoundPerSpawnGroup = false;

	UPROPERTY(EditAnywhere, Category = "Audio|Mass", meta = (Units = "dB"))
	float DownedVolumeDb = 0.0f;

	UPROPERTY(EditAnywhere, Category = "Audio|Mass", meta = (Units = "dB"))
	float GetUpVolumeDb = 0.0f;

	UPROPERTY(EditAnywhere, Category = "Audio|Mass", meta = (Units = "dB"))
	float FinishVolumeDb = 0.0f;

	UPROPERTY(EditAnywhere, Category = "Audio|Mass", meta = (Units = "dB"))
	float CastLoopVolumeDb = 0.0f;

	UPROPERTY(EditAnywhere, Category = "Audio|Mass", meta = (Units = "dB"))
	float ReviveSuccessVolumeDb = 0.0f;

	UPROPERTY(EditAnywhere, Category = "Audio|Mass", meta = (Units = "dB"))
	float MovementVolumeDb = 0.0f;

	UPROPERTY(EditAnywhere, Category = "Audio|Mass")
	TObjectPtr<USoundAttenuation> GetUpAttenuation;

	UPROPERTY(EditAnywhere, Category = "Audio")
	TObjectPtr<USoundAttenuation> Attenuation;

	UPROPERTY(EditAnywhere, Category = "Audio")
	TObjectPtr<USoundAttenuation> SuicideWarningAttenuation;

	UPROPERTY(EditAnywhere, Category = "Audio")
	TObjectPtr<USoundSubmix> Submix;

	/** Fallback groups. The director's per-event concurrency from project settings takes precedence. */
	UPROPERTY(EditAnywhere, Category = "Audio|Concurrency")
	TObjectPtr<USoundConcurrency> HitConcurrency;

	UPROPERTY(EditAnywhere, Category = "Audio|Concurrency")
	TObjectPtr<USoundConcurrency> DeathConcurrency;

	UPROPERTY(EditAnywhere, Category = "Audio|Concurrency")
	TObjectPtr<USoundConcurrency> AttackConcurrency;

	UPROPERTY(EditAnywhere, Category = "Audio|Concurrency")
	TObjectPtr<USoundConcurrency> SuicideWarningConcurrency;

	/** Shared by walking and charge footsteps. */
	UPROPERTY(EditAnywhere, Category = "Audio|Concurrency")
	TObjectPtr<USoundConcurrency> FootstepConcurrency;
};
