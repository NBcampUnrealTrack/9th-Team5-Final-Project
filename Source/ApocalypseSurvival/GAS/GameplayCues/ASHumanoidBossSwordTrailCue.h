#pragma once

#include "CoreMinimal.h"
#include "GameplayCueNotify_Actor.h"
#include "ASHumanoidBossSwordTrailCue.generated.h"

class UNiagaraComponent;
class UNiagaraSystem;

UCLASS(Blueprintable)
class APOCALYPSESURVIVAL_API AASHumanoidBossSwordTrailCue : public AGameplayCueNotify_Actor
{
	GENERATED_BODY()

public:
	AASHumanoidBossSwordTrailCue();
	virtual bool OnActive_Implementation(AActor* MyTarget, const FGameplayCueParameters& Parameters) override;
	virtual bool OnRemove_Implementation(AActor* MyTarget, const FGameplayCueParameters& Parameters) override;

protected:
	UPROPERTY(EditDefaultsOnly, Category = "AS|HumanoidBoss|VFX") TObjectPtr<UNiagaraSystem> TrailSystem;
	UPROPERTY(EditDefaultsOnly, Category = "AS|HumanoidBoss|VFX", meta = (ToolTip = "Name of the weapon SceneComponent to attach the trail to.")) FName AttachComponentName = TEXT("Greatsword");
	UPROPERTY(EditDefaultsOnly, Category = "AS|HumanoidBoss|VFX", meta = (Units = "cm", ToolTip = "Local offset from the weapon component, usually at the blade tip.")) FVector TrailLocalOffset = FVector::ZeroVector;
	UPROPERTY(EditDefaultsOnly, Category = "AS|HumanoidBoss|VFX", meta = (ToolTip = "Value sent to the trail system user parameter named by TrailColorParameter. Default is a pale grey.")) FLinearColor TrailColor = FLinearColor(0.75f, 0.75f, 0.78f, 0.6f);
	UPROPERTY(EditDefaultsOnly, Category = "AS|HumanoidBoss|VFX", meta = (ToolTip = "Niagara user parameter that receives TrailColor. Empty disables the color override.")) FName TrailColorParameter = TEXT("Color");

private:
	UPROPERTY(Transient) TObjectPtr<UNiagaraComponent> ActiveTrail;
};
