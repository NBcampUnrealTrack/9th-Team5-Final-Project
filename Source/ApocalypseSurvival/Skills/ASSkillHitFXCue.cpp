#include "Skills/ASSkillHitFXCue.h"

#include "Engine/World.h"
#include "Particles/ParticleSystem.h"
#include "Skills/ASSkillFX.h"

bool UASSkillHitFXCue::OnExecute_Implementation(AActor* MyTarget, const FGameplayCueParameters& Parameters) const
{
	UFXSystemAsset* FX = const_cast<UFXSystemAsset*>(Cast<UFXSystemAsset>(Parameters.SourceObject.Get()));
	const UObject* WorldContext = MyTarget ? MyTarget : Parameters.Instigator.Get();
	const UWorld* World = WorldContext ? WorldContext->GetWorld() : nullptr;
	if (!FX || !World || World->GetNetMode() == NM_DedicatedServer)
	{
		return false;
	}

	const float Scale = Parameters.RawMagnitude > 0.0f ? Parameters.RawMagnitude : 1.0f;
	ASSkillFX::SpawnAtLocation(WorldContext, FX, Parameters.Location, FRotator::ZeroRotator, FVector(Scale));
	return true;
}
