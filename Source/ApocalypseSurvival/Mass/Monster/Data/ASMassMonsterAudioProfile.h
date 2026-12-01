#pragma once

#include "CoreMinimal.h"
#include "Engine/DataAsset.h"
#include "ASMassMonsterAudioProfile.generated.h"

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
};

inline constexpr int32 ASMassMonsterAudioEventCount = 15;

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
	USoundAttenuation* GetAttenuation(EASMassMonsterAudioEvent EventType) const;
	USoundConcurrency* GetConcurrency(EASMassMonsterAudioEvent EventType) const;
	float GetVolumeDb(EASMassMonsterAudioEvent EventType) const;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Audio")
	EASMonsterAudioTier Tier = EASMonsterAudioTier::Swarm;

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
	float BeamChargeVolumeDb = 0.0f;

	UPROPERTY(EditAnywhere, Category = "Audio|Level", meta = (Units = "dB"))
	float BeamFireVolumeDb = 0.0f;

	UPROPERTY(EditAnywhere, Category = "Audio|Level", meta = (Units = "dB"))
	float FieldThrowVolumeDb = 0.0f;

	UPROPERTY(EditAnywhere, Category = "Audio|Level", meta = (Units = "dB"))
	float FieldImpactVolumeDb = 0.0f;

	UPROPERTY(EditAnywhere, Category = "Audio|Level", meta = (Units = "dB"))
	float FieldLoopVolumeDb = 0.0f;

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
};
