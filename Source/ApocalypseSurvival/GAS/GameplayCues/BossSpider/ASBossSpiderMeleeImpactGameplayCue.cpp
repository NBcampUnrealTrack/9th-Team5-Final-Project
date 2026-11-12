#include "GAS/GameplayCues/BossSpider/ASBossSpiderMeleeImpactGameplayCue.h"

#include "NiagaraComponent.h"
#include "NiagaraFunctionLibrary.h"
#include "NiagaraSystem.h"

bool UASBossSpiderMeleeImpactGameplayCue::OnExecute_Implementation(AActor* MyTarget,
	const FGameplayCueParameters& Parameters) const
{
	if (!IsValid(MyTarget) || !ImpactSystem || MyTarget->GetNetMode() == NM_DedicatedServer)
	{
		return false;
	}

	UWorld* World = MyTarget->GetWorld();
	if (!World)
	{
		return false;
	}

	const FVector ImpactDirection = Parameters.Normal.GetSafeNormal();
	const FRotator ImpactRotation = ImpactDirection.IsNearlyZero()
		? FRotator::ZeroRotator
		: ImpactDirection.Rotation();
	UNiagaraComponent* Component = UNiagaraFunctionLibrary::SpawnSystemAtLocation(
		World, ImpactSystem, Parameters.Location, ImpactRotation, EffectScale,
		true, false, ENCPoolMethod::None, true);
	if (!IsValid(Component))
	{
		return false;
	}

	Component->SetVariableVec3(TEXT("User.Color"), ImpactColor);
	Component->SetVariableFloat(TEXT("User.Brightness"), FMath::Max(0.0f, Brightness));
	Component->SetVariableFloat(TEXT("User.Alpha_Flare"), FMath::Max(0.0f, FlareAlpha));
	Component->SetVariableFloat(TEXT("User.Lifetime Spark"), FMath::Max(0.01f, SparkLifetime));
	Component->SetVariableFloat(TEXT("User.Lifetime_Flare"), FMath::Max(0.01f, FlareLifetime));
	Component->SetVariableFloat(TEXT("User.Lifetime_Refraction"), FMath::Max(0.01f, RefractionLifetime));
	Component->SetVariableVec2(TEXT("User.Size_Flare"), FlareSize);
	Component->SetVariableFloat(TEXT("User.size_Refraction"), FMath::Max(0.0f, RefractionSize));
	Component->SetVariableFloat(TEXT("User.Size_Spark"), FMath::Max(0.0f, SparkSize));
	Component->SetVariableInt(TEXT("User.Spawn Count_Spark"), FMath::Max(0, SparkCount));
	Component->SetVariableFloat(TEXT("User.Velocity Spark"), FMath::Max(0.0f, SparkVelocity));
	Component->Activate(true);
	UE_LOG(LogTemp, Log,
		TEXT("[BossSpiderMeleeVFX] Impact Cue spawned. Target=%s System=%s Location=%s"),
		*GetNameSafe(MyTarget), *GetNameSafe(ImpactSystem), *Parameters.Location.ToCompactString());
	return true;
}
