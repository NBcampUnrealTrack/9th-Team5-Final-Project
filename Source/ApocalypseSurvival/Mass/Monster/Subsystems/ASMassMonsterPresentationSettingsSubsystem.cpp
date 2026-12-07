#include "Mass/Monster/Subsystems/ASMassMonsterPresentationSettingsSubsystem.h"

#include "Components/PrimitiveComponent.h"
#include "Engine/GameInstance.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(ASMassMonsterPresentationSettingsSubsystem)

UASMassMonsterPresentationSettingsSubsystem* UASMassMonsterPresentationSettingsSubsystem::GetForWorld(const UWorld* World)
{
	if (!World || !World->IsGameWorld() || World->IsNetMode(NM_DedicatedServer))
	{
		return nullptr;
	}

	return UGameInstance::GetSubsystem<UASMassMonsterPresentationSettingsSubsystem>(World->GetGameInstance());
}

bool UASMassMonsterPresentationSettingsSubsystem::ExcludesFromDynamicIndirectLighting(const UStaticMesh& Mesh) const
{
	return MeshesExcludedFromDynamicIndirectLighting.Contains(FSoftObjectPath(&Mesh));
}

void UASMassMonsterPresentationSettingsSubsystem::SetMassMonsterShadowsEnabled(const bool bEnabled)
{
	if (bMassMonsterShadowsEnabled == bEnabled)
	{
		return;
	}

	bMassMonsterShadowsEnabled = bEnabled;
	for (auto It = ShadowCasters.CreateIterator(); It; ++It)
	{
		if (UPrimitiveComponent* Component = It->Get())
		{
			Component->SetCastShadow(bEnabled);
		}
		else
		{
			It.RemoveCurrent();
		}
	}
}

void UASMassMonsterPresentationSettingsSubsystem::RegisterShadowCaster(UPrimitiveComponent& Component)
{
	ShadowCasters.Add(&Component);
	Component.SetCastShadow(bMassMonsterShadowsEnabled);
}

void UASMassMonsterPresentationSettingsSubsystem::UnregisterShadowCaster(UPrimitiveComponent& Component)
{
	ShadowCasters.Remove(&Component);
}
