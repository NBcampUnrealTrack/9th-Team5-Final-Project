#include "Mass/Monster/Data/ASMassMonsterAudioProfile.h"

#include "Engine/World.h"
#include "Mass/Monster/Audio/ASMonsterAudioDirector.h"
#include "Mass/Monster/Audio/ASMonsterAudioSettings.h"
#include "Sound/SoundAttenuation.h"
#include "Sound/SoundBase.h"
#include "Sound/SoundConcurrency.h"
#include "Sound/SoundSubmix.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(ASMassMonsterAudioProfile)

USoundBase* UASMassMonsterAudioProfile::GetSound(const EASMassMonsterAudioEvent EventType) const
{
	switch (EventType)
	{
	case EASMassMonsterAudioEvent::Hit: return HitSound.Get();
	case EASMassMonsterAudioEvent::Death: return DeathSound.Get();
	case EASMassMonsterAudioEvent::Attack: return AttackSound.Get();
	case EASMassMonsterAudioEvent::SuicideWarning: return SuicideWarningSound.Get();
	case EASMassMonsterAudioEvent::Explosion:
		return ExplosionSound ? ExplosionSound.Get()
			: GetDefault<UASMonsterAudioSettings>()->DefaultExplosionSound.LoadSynchronous();
	case EASMassMonsterAudioEvent::Footstep: return FootstepSound.Get();
	case EASMassMonsterAudioEvent::ChargeWindup: return ChargeWindupSound.Get();
	case EASMassMonsterAudioEvent::ChargeLaunch: return ChargeLaunchSound.Get();
	case EASMassMonsterAudioEvent::ChargeRecovery: return ChargeRecoverySound.Get();
	case EASMassMonsterAudioEvent::ChargeWall: return ChargeWallSound.Get();
	case EASMassMonsterAudioEvent::BeamCharge: return BeamChargeSound.Get();
	case EASMassMonsterAudioEvent::BeamFire: return BeamFireSound.Get();
	case EASMassMonsterAudioEvent::FieldThrow: return FieldThrowSound.Get();
	case EASMassMonsterAudioEvent::FieldImpact: return FieldImpactSound.Get();
	case EASMassMonsterAudioEvent::FieldLoop: return FieldLoopSound.Get();
	}
	return nullptr;
}

USoundConcurrency* UASMassMonsterAudioProfile::GetConcurrency(const EASMassMonsterAudioEvent EventType) const
{
	switch (EventType)
	{
	case EASMassMonsterAudioEvent::Hit: return HitConcurrency.Get();
	case EASMassMonsterAudioEvent::Death: return DeathConcurrency.Get();
	case EASMassMonsterAudioEvent::Attack: return AttackConcurrency.Get();
	case EASMassMonsterAudioEvent::SuicideWarning: return SuicideWarningConcurrency.Get();
	default: return nullptr;
	}
}

USoundAttenuation* UASMassMonsterAudioProfile::GetAttenuation(const EASMassMonsterAudioEvent EventType) const
{
	return EventType == EASMassMonsterAudioEvent::SuicideWarning && SuicideWarningAttenuation
		? SuicideWarningAttenuation.Get() : Attenuation.Get();
}

float UASMassMonsterAudioProfile::GetVolumeDb(const EASMassMonsterAudioEvent EventType) const
{
	switch (EventType)
	{
	case EASMassMonsterAudioEvent::Hit: return HitVolumeDb;
	case EASMassMonsterAudioEvent::Death: return DeathVolumeDb;
	case EASMassMonsterAudioEvent::Attack: return AttackVolumeDb;
	case EASMassMonsterAudioEvent::SuicideWarning: return SuicideWarningVolumeDb;
	case EASMassMonsterAudioEvent::Explosion: return ExplosionVolumeDb;
	case EASMassMonsterAudioEvent::Footstep: return FootstepVolumeDb;
	case EASMassMonsterAudioEvent::ChargeWindup: return ChargeWindupVolumeDb;
	case EASMassMonsterAudioEvent::ChargeLaunch: return ChargeLaunchVolumeDb;
	case EASMassMonsterAudioEvent::ChargeRecovery: return ChargeRecoveryVolumeDb;
	case EASMassMonsterAudioEvent::ChargeWall: return ChargeWallVolumeDb;
	case EASMassMonsterAudioEvent::BeamCharge: return BeamChargeVolumeDb;
	case EASMassMonsterAudioEvent::BeamFire: return BeamFireVolumeDb;
	case EASMassMonsterAudioEvent::FieldThrow: return FieldThrowVolumeDb;
	case EASMassMonsterAudioEvent::FieldImpact: return FieldImpactVolumeDb;
	case EASMassMonsterAudioEvent::FieldLoop: return FieldLoopVolumeDb;
	}
	return 0.0f;
}

void UASMassMonsterAudioProfile::PlayEventAtLocation(UWorld* World, const EASMassMonsterAudioEvent EventType,
	const FVector& WorldLocation, const float StartTime) const
{
	check(IsInGameThread());
	if (!World || World->GetNetMode() == NM_DedicatedServer || !GetSound(EventType))
	{
		return;
	}

	if (UASMonsterAudioDirector* Director = World->GetSubsystem<UASMonsterAudioDirector>())
	{
		Director->RequestSound(*this, EventType, WorldLocation, StartTime);
	}
}

void UASMassMonsterAudioProfile::PlaySuicideExplosionAtLocation(UWorld* World, const FVector& WorldLocation,
	const float SecondsUntilExplosion) const
{
	check(IsInGameThread());
	if (!World || World->GetNetMode() == NM_DedicatedServer || SecondsUntilExplosion < 0.0f
		|| !GetSound(EASMassMonsterAudioEvent::Explosion))
	{
		return;
	}
	if (UASMonsterAudioDirector* Director = World->GetSubsystem<UASMonsterAudioDirector>())
	{
		Director->RequestSoundAfter(*this, EASMassMonsterAudioEvent::Explosion, WorldLocation, SecondsUntilExplosion);
	}
}

void UASMassMonsterAudioProfile::PlaySuicideWarningAtLocation(UWorld* World, const FVector& WorldLocation,
	const float SecondsUntilExplosion) const
{
	if (SuicideWarningSound && SecondsUntilExplosion > 0.0f)
	{
		// A remote listener can enter the bubble partway through the countdown.
		const float StartTime = FMath::Max(0.0f, SuicideWarningSound->GetDuration() - SecondsUntilExplosion);
		PlayEventAtLocation(World, EASMassMonsterAudioEvent::SuicideWarning, WorldLocation, StartTime);
	}
}
