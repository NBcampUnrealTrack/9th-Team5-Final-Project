#include "GAS/GameplayCues/ASHumanoidBossSwordTrailCue.h"

#include "Components/SceneComponent.h"
#include "NiagaraComponent.h"
#include "NiagaraFunctionLibrary.h"
#include "NiagaraSystem.h"

AASHumanoidBossSwordTrailCue::AASHumanoidBossSwordTrailCue()
{
	bAutoDestroyOnRemove = true;
}

bool AASHumanoidBossSwordTrailCue::OnActive_Implementation(AActor* MyTarget, const FGameplayCueParameters& Parameters)
{
	if (!MyTarget || !TrailSystem)
	{
		UE_LOG(LogTemp, Warning, TEXT("[HumanoidBossVFX] Sword trail cue active but target or TrailSystem is missing"));
		return false;
	}
	TArray<USceneComponent*> Components;
	MyTarget->GetComponents<USceneComponent>(Components);
	USceneComponent* const* FoundComponent = Components.FindByPredicate([this](const USceneComponent* Component)
	{
		return Component && Component->GetFName() == AttachComponentName;
	});
	USceneComponent* AttachComponent = FoundComponent ? *FoundComponent : nullptr;
	if (!AttachComponent)
	{
		UE_LOG(LogTemp, Warning, TEXT("[HumanoidBossVFX] Sword trail component '%s' missing on %s"), *AttachComponentName.ToString(), *GetNameSafe(MyTarget));
		return false;
	}
	ActiveTrail = UNiagaraFunctionLibrary::SpawnSystemAttached(TrailSystem, AttachComponent, NAME_None,
		TrailLocalOffset, FRotator::ZeroRotator, EAttachLocation::KeepRelativeOffset, true);
	if (ActiveTrail && !TrailColorParameter.IsNone()) ActiveTrail->SetVariableLinearColor(TrailColorParameter, TrailColor);
	UE_LOG(LogTemp, Display, TEXT("[HumanoidBossVFX] Sword trail %s on %s (system %s)"),
		ActiveTrail ? TEXT("attached") : TEXT("FAILED to attach"), *GetNameSafe(MyTarget), *GetNameSafe(TrailSystem));
	return ActiveTrail != nullptr;
}

bool AASHumanoidBossSwordTrailCue::OnRemove_Implementation(AActor* MyTarget, const FGameplayCueParameters& Parameters)
{
	if (ActiveTrail)
	{
		ActiveTrail->Deactivate();
		ActiveTrail = nullptr;
	}
	return true;
}
