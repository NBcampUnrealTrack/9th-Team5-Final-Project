#include "Mass/Monster/Data/ASMassMonsterAudioProfile.h"

#include "Engine/World.h"
#include "Mass/Monster/Audio/ASMonsterAudioDirector.h"
#include "Mass/Monster/Audio/ASMonsterAudioSettings.h"
#include "Sound/SoundAttenuation.h"
#include "Sound/SoundBase.h"
#include "Sound/SoundConcurrency.h"
#include "Sound/SoundSubmix.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(ASMassMonsterAudioProfile)

namespace ASMonsterAudioTags
{
	UE_DEFINE_GAMEPLAY_TAG(Body_Hit, "MonsterAudio.Body.Hit");
	UE_DEFINE_GAMEPLAY_TAG(Body_HurtVoice, "MonsterAudio.Body.HurtVoice");
	UE_DEFINE_GAMEPLAY_TAG(Body_Death, "MonsterAudio.Body.Death");
	UE_DEFINE_GAMEPLAY_TAG(Body_Footstep, "MonsterAudio.Body.Footstep");
	UE_DEFINE_GAMEPLAY_TAG(Attack_RingBurst, "MonsterAudio.Attack.RingBurst");
	UE_DEFINE_GAMEPLAY_TAG(Attack_FissureTelegraph, "MonsterAudio.Attack.FissureTelegraph");
	UE_DEFINE_GAMEPLAY_TAG(Attack_FissureBurst, "MonsterAudio.Attack.FissureBurst");
}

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
			: GetDefault<UASMonsterAudioSettings>()->DefaultExplosionSound.Get();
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
	case EASMassMonsterAudioEvent::ChargeStep: return ChargeStepSound.Get();
	case EASMassMonsterAudioEvent::Downed: return DownedSound.Get();
	case EASMassMonsterAudioEvent::GetUp: return GetUpSound.Get();
	case EASMassMonsterAudioEvent::Finish: return FinishSound.Get();
	case EASMassMonsterAudioEvent::CastLoop: return CastLoopSound.Get();
	case EASMassMonsterAudioEvent::ReviveSuccess: return ReviveSuccessSound.Get();
	case EASMassMonsterAudioEvent::Movement: return MovementSound.Get();
	case EASMassMonsterAudioEvent::PatternTelegraph:
	case EASMassMonsterAudioEvent::PatternStrike:
	case EASMassMonsterAudioEvent::PatternBody:
	case EASMassMonsterAudioEvent::PatternSustain:
		// Pattern events resolve their sound by tag.
		return nullptr;
	}
	return nullptr;
}

const FASMonsterTagSound* UASMassMonsterAudioProfile::FindTagSound(const FGameplayTag& Tag) const
{
	const FASMonsterTagSound* Entry = Tag.IsValid() ? TagSounds.Find(Tag) : nullptr;
	return Entry && Entry->Sound ? Entry : nullptr;
}

bool UASMassMonsterAudioProfile::SetProfileTagSound(UASMassMonsterAudioProfile* Profile, const FName TagName,
	const FASMonsterTagSound& Entry)
{
	const FGameplayTag Tag = FGameplayTag::RequestGameplayTag(TagName, false);
	if (!Profile || !Tag.IsValid())
	{
		return false;
	}
	Profile->Modify();
	Profile->TagSounds.Add(Tag, Entry);
	return true;
}

bool UASMassMonsterAudioProfile::RemoveProfileTagSound(UASMassMonsterAudioProfile* Profile, const FName TagName)
{
	const FGameplayTag Tag = FGameplayTag::RequestGameplayTag(TagName, false);
	if (!Profile || !Tag.IsValid())
	{
		return false;
	}
	if (Profile->TagSounds.Contains(Tag))
	{
		Profile->Modify();
		Profile->TagSounds.Remove(Tag);
	}
	return true;
}

bool UASMassMonsterAudioProfile::GetProfileTagSound(const UASMassMonsterAudioProfile* Profile, const FName TagName,
	FASMonsterTagSound& OutEntry)
{
	const FGameplayTag Tag = FGameplayTag::RequestGameplayTag(TagName, false);
	const FASMonsterTagSound* Entry = Profile && Tag.IsValid() ? Profile->TagSounds.Find(Tag) : nullptr;
	if (Entry)
	{
		OutEntry = *Entry;
	}
	return Entry != nullptr;
}

FGameplayTag UASMassMonsterAudioProfile::MakeAudioTag(FName TagName)
{
	return FGameplayTag::RequestGameplayTag(TagName, false);
}

TArray<FName> UASMassMonsterAudioProfile::GetProfileTagNames(const UASMassMonsterAudioProfile* Profile)
{
	TArray<FName> Names;
	if (Profile)
	{
		for (const TPair<FGameplayTag, FASMonsterTagSound>& Pair : Profile->TagSounds)
		{
			Names.Add(Pair.Key.GetTagName());
		}
	}
	return Names;
}

EASMassMonsterAudioEvent ASMonsterAudio::GetLayerEvent(const EASMonsterAudioLayer Layer)
{
	switch (Layer)
	{
	case EASMonsterAudioLayer::Telegraph: return EASMassMonsterAudioEvent::PatternTelegraph;
	case EASMonsterAudioLayer::Strike: return EASMassMonsterAudioEvent::PatternStrike;
	case EASMonsterAudioLayer::Body: return EASMassMonsterAudioEvent::PatternBody;
	case EASMonsterAudioLayer::Sustain: return EASMassMonsterAudioEvent::PatternSustain;
	}
	return EASMassMonsterAudioEvent::PatternStrike;
}

bool ASMonsterAudio::IsPatternEvent(const EASMassMonsterAudioEvent Event)
{
	return Event == EASMassMonsterAudioEvent::PatternTelegraph || Event == EASMassMonsterAudioEvent::PatternStrike
		|| Event == EASMassMonsterAudioEvent::PatternBody || Event == EASMassMonsterAudioEvent::PatternSustain;
}

USoundConcurrency* UASMassMonsterAudioProfile::GetConcurrency(const EASMassMonsterAudioEvent EventType) const
{
	switch (EventType)
	{
	case EASMassMonsterAudioEvent::Hit: return HitConcurrency.Get();
	case EASMassMonsterAudioEvent::Death: return DeathConcurrency.Get();
	case EASMassMonsterAudioEvent::Attack: return AttackConcurrency.Get();
	case EASMassMonsterAudioEvent::SuicideWarning: return SuicideWarningConcurrency.Get();
	case EASMassMonsterAudioEvent::Footstep:
	case EASMassMonsterAudioEvent::ChargeStep: return FootstepConcurrency.Get();
	default: return nullptr;
	}
}

USoundAttenuation* UASMassMonsterAudioProfile::GetAttenuation(const EASMassMonsterAudioEvent EventType) const
{
	if (EventType == EASMassMonsterAudioEvent::GetUp && GetUpAttenuation)
	{
		return GetUpAttenuation.Get();
	}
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
	case EASMassMonsterAudioEvent::ChargeStep: return ChargeStepVolumeDb;
	case EASMassMonsterAudioEvent::Downed: return DownedVolumeDb;
	case EASMassMonsterAudioEvent::GetUp: return GetUpVolumeDb;
	case EASMassMonsterAudioEvent::Finish: return FinishVolumeDb;
	case EASMassMonsterAudioEvent::CastLoop: return CastLoopVolumeDb;
	case EASMassMonsterAudioEvent::ReviveSuccess: return ReviveSuccessVolumeDb;
	case EASMassMonsterAudioEvent::Movement: return MovementVolumeDb;
	case EASMassMonsterAudioEvent::PatternTelegraph:
	case EASMassMonsterAudioEvent::PatternStrike:
	case EASMassMonsterAudioEvent::PatternBody:
	case EASMassMonsterAudioEvent::PatternSustain:
		// Pattern levels live on each tag sound.
		return 0.0f;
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
