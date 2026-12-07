#include "Mass/Monster/Presentation/ASMassMonsterISMComponent.h"

#include "Mass/Monster/Subsystems/ASMassMonsterPresentationSettingsSubsystem.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(ASMassMonsterISMComponent)

UASMassMonsterISMComponent::UASMassMonsterISMComponent(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer)
{
}

void UASMassMonsterISMComponent::OnRegister()
{
	Super::OnRegister();

	if (UASMassMonsterPresentationSettingsSubsystem* Settings =
		UASMassMonsterPresentationSettingsSubsystem::GetForWorld(GetWorld()))
	{
		if (const UStaticMesh* Mesh = GetStaticMesh(); Mesh && Settings->ExcludesFromDynamicIndirectLighting(*Mesh))
		{
			SetAffectDynamicIndirectLighting(false);
		}

		PresentationSettings = Settings;
		Settings->RegisterShadowCaster(*this);
	}
}

void UASMassMonsterISMComponent::OnUnregister()
{
	if (UASMassMonsterPresentationSettingsSubsystem* Settings = PresentationSettings.Get())
	{
		Settings->UnregisterShadowCaster(*this);
	}
	PresentationSettings.Reset();

	Super::OnUnregister();
}
