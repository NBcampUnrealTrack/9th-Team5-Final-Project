#include "MapSystem/Vision/ASVisionWorldSubsystem.h"

#include "Engine/Texture2D.h"
#include "Engine/World.h"
#include "GameFramework/Actor.h"
#include "MapSystem/Vision/ASBushArea.h"
#include "MapSystem/Vision/ASFogOfWarManager.h"
#include "MapSystem/Vision/ASFogMaterialBinding.h"
#include "MapSystem/Vision/ASVisibilityComponent.h"
#include "MapSystem/Vision/ASVisionSourceComponent.h"
#include "Materials/MaterialInstanceDynamic.h"

namespace
{
	const FName FogMaskReadyParameter(TEXT("FogMaskReady"));

	void ApplyFogMaterialState(UMaterialInstanceDynamic& Material, const FASFogMaterialState& State, bool bEnabled)
	{
		if (State.FogTexture)
		{
			Material.SetTextureParameterValue(TEXT("FogTexture"), State.FogTexture);
		}
		Material.SetVectorParameterValue(TEXT("MapWorldMin"), FLinearColor(State.MapWorldMin.X, State.MapWorldMin.Y, 0.0f, 0.0f));
		Material.SetVectorParameterValue(TEXT("MapWorldSize"), FLinearColor(State.MapWorldSize.X, State.MapWorldSize.Y, 0.0f, 0.0f));
		Material.SetVectorParameterValue(TEXT("LocalVisionCenter"), FLinearColor(State.LocalVisionCenter.X, State.LocalVisionCenter.Y, 0.0f, 0.0f));
		Material.SetScalarParameterValue(TEXT("LocalVisionRadius"), State.LocalVisionRadius);
		Material.SetScalarParameterValue(TEXT("LocalVisionSoftness"), State.LocalVisionSoftness);
		Material.SetScalarParameterValue(FogMaskReadyParameter, State.bHasLocalVisionMask && State.FogTexture ? 1.0f : 0.0f);
		Material.SetScalarParameterValue(TEXT("FogEnabled"), bEnabled ? 1.0f : 0.0f);
	}
}

bool ASFogMaterialBinding::SupportsFog(const UMaterialInterface* Material)
{
	static const FHashedMaterialParameterInfo Parameter{FogMaskReadyParameter};
	float Value = 0.0f;
	return Material && Material->GetScalarParameterValue(Parameter, Value);
}

void ASFogMaterialBinding::Register(AActor& Owner, UMaterialInstanceDynamic& Material, bool bBypassFog)
{
	if (UASVisionWorldSubsystem* Subsystem = UASVisionWorldSubsystem::Get(&Owner);
		Subsystem && Owner.GetNetMode() != NM_DedicatedServer)
	{
		Subsystem->RegisterFogMaterial(Material, bBypassFog);
	}
}

UASVisionWorldSubsystem* UASVisionWorldSubsystem::Get(const UObject* WorldContextObject)
{
	const UWorld* World = WorldContextObject ? WorldContextObject->GetWorld() : nullptr;
	return World ? World->GetSubsystem<UASVisionWorldSubsystem>() : nullptr;
}

bool UASVisionWorldSubsystem::DoesSupportWorldType(const EWorldType::Type WorldType) const
{
	return WorldType == EWorldType::Game || WorldType == EWorldType::PIE || WorldType == EWorldType::Editor;
}

void UASVisionWorldSubsystem::RegisterBush(AASBushArea* Bush)
{
	if (Bush)
	{
		Bushes.AddUnique(Bush);
	}
}

void UASVisionWorldSubsystem::UnregisterBush(AASBushArea* Bush)
{
	Bushes.Remove(Bush);
}

TArray<AASBushArea*> UASVisionWorldSubsystem::GetBushes() const
{
	return ResolveWeak(Bushes);
}

FName UASVisionWorldSubsystem::FindBushIdAtLocation(const FVector& Location) const
{
	for (const TWeakObjectPtr<AASBushArea>& Bush : Bushes)
	{
		if (Bush.IsValid() && Bush->ContainsLocation(Location))
		{
			return Bush->GetBushId();
		}
	}
	return NAME_None;
}

void UASVisionWorldSubsystem::RegisterVisionSource(UASVisionSourceComponent* Source)
{
	if (Source)
	{
		VisionSources.AddUnique(Source);
	}
}

void UASVisionWorldSubsystem::UnregisterVisionSource(UASVisionSourceComponent* Source)
{
	VisionSources.Remove(Source);
}

TArray<UASVisionSourceComponent*> UASVisionWorldSubsystem::GetVisionSources() const
{
	return ResolveWeak(VisionSources);
}

void UASVisionWorldSubsystem::RegisterVisibilityTarget(UASVisibilityComponent* Target)
{
	if (Target)
	{
		VisibilityTargets.AddUnique(Target);
	}
}

void UASVisionWorldSubsystem::UnregisterVisibilityTarget(UASVisibilityComponent* Target)
{
	VisibilityTargets.Remove(Target);
}

TArray<UASVisibilityComponent*> UASVisionWorldSubsystem::GetVisibilityTargets() const
{
	return ResolveWeak(VisibilityTargets);
}

void UASVisionWorldSubsystem::SetFogOfWarManager(AASFogOfWarManager* Manager)
{
	if (!Manager || !FogOfWarManager.IsValid())
	{
		FogOfWarManager = Manager;
		RefreshFogMaterials();
	}
}

void UASVisionWorldSubsystem::RegisterFogMaterial(UMaterialInstanceDynamic& Material, bool bBypassFog)
{
	const TWeakObjectPtr<UMaterialInstanceDynamic> Key(&Material);
	if (const bool* Existing = FogMaterials.Find(Key); Existing && *Existing == bBypassFog)
	{
		return;
	}
	FogMaterials.Add(Key, bBypassFog);
	ApplyFogMaterialState(Material, MaterialState, bMaterialFogEnabled && !bBypassFog);
}

void UASVisionWorldSubsystem::RefreshFogMaterials()
{
	const AASFogOfWarManager* Manager = GetFogOfWarManager();
	const FASFogMaterialState State = Manager ? Manager->GetFogMaterialState() : FASFogMaterialState();
	const bool bEnabled = Manager && !Manager->IsDebugMapRevealed();
	const bool bChanged = !(State == MaterialState) || bEnabled != bMaterialFogEnabled;
	MaterialState = State;
	bMaterialFogEnabled = bEnabled;

	for (auto It = FogMaterials.CreateIterator(); It; ++It)
	{
		UMaterialInstanceDynamic* Material = It.Key().Get();
		if (!Material)
		{
			It.RemoveCurrent();
		}
		else if (bChanged)
		{
			ApplyFogMaterialState(*Material, State, bEnabled && !It.Value());
		}
	}
}
