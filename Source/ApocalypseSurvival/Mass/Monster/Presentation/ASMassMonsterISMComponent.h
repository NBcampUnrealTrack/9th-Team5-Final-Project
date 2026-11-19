#pragma once

#include "Components/InstancedStaticMeshComponent.h"
#include "ASMassMonsterISMComponent.generated.h"

class UASMassMonsterPresentationSettingsSubsystem;

UCLASS(NotBlueprintable)
class APOCALYPSESURVIVAL_API UASMassMonsterISMComponent final : public UInstancedStaticMeshComponent
{
	GENERATED_BODY()

public:
	UASMassMonsterISMComponent(const FObjectInitializer& ObjectInitializer);

protected:
	virtual void OnRegister() override;
	virtual void OnUnregister() override;

private:
	TWeakObjectPtr<UASMassMonsterPresentationSettingsSubsystem> PresentationSettings;
};
