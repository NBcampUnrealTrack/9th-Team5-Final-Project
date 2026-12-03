#include "Skills/ASSkillHitSoundCue.h"

#include "Core/Audio/ASSoundSubsystem.h"
#include "Sound/SoundAttenuation.h"
#include "Sound/SoundBase.h"

bool UASSkillHitSoundCue::OnExecute_Implementation(AActor* MyTarget, const FGameplayCueParameters& Parameters) const
{
	USoundBase* Sound = const_cast<USoundBase*>(Cast<USoundBase>(Parameters.SourceObject.Get()));
	const UObject* WorldContext = MyTarget ? MyTarget : Parameters.Instigator.Get();
	if (!Sound || !WorldContext)
	{
		return false;
	}

	const float Volume = Parameters.RawMagnitude > 0.0f ? Parameters.RawMagnitude : 1.0f;
	UASSoundSubsystem::PlayManagedSoundAtLocation(WorldContext, Sound, Parameters.Location, FRotator::ZeroRotator,
		Volume, 1.0f, 0.0f, Attenuation);
	return true;
}
