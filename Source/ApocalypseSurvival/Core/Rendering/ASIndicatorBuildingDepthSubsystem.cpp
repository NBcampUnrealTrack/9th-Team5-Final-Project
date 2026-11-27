#include "Core/Rendering/ASIndicatorBuildingDepthSubsystem.h"

#include "Components/PrimitiveComponent.h"
#include "Components/SceneCaptureComponent2D.h"
#include "Core/Rendering/ASOcclusionSilhouetteSubsystem.h"
#include "CoreGlobals.h"
#include "Engine/TextureRenderTarget2D.h"
#include "Engine/World.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Misc/App.h"
#include "PixelFormat.h"

namespace
{
	const FName BuildingDepthTextureParameter(TEXT("BuildingOccluderDepthTexture"));
	const FName BuildingDepthEnabledParameter(TEXT("BuildingOccluderDepthEnabled"));
}

bool UASIndicatorBuildingDepthSubsystem::ShouldCreateSubsystem(UObject* Outer) const
{
	const UWorld* World = Cast<UWorld>(Outer);
	return Super::ShouldCreateSubsystem(Outer) && World && World->IsGameWorld()
		&& !IsRunningDedicatedServer() && FApp::CanEverRender();
}

void UASIndicatorBuildingDepthSubsystem::Deinitialize()
{
	SetDepthEnabled(false);
	Indicators.Reset();
	LastBindingFrame.Reset();
	if (Capture)
	{
		Capture->DestroyComponent();
		Capture = nullptr;
	}
	DepthTarget = nullptr;
	Super::Deinitialize();
}

bool UASIndicatorBuildingDepthSubsystem::IsTickable() const
{
	return Super::IsTickable() && !Indicators.IsEmpty();
}

TStatId UASIndicatorBuildingDepthSubsystem::GetStatId() const
{
	RETURN_QUICK_DECLARE_CYCLE_STAT(UASIndicatorBuildingDepthSubsystem, STATGROUP_Tickables);
}

void UASIndicatorBuildingDepthSubsystem::Tick(float DeltaTime)
{
	Super::Tick(DeltaTime);
	UpdateCapture();
}

void UASIndicatorBuildingDepthSubsystem::BindIndicator(UPrimitiveComponent& Indicator, UMaterialInstanceDynamic& Material)
{
	if (!EnsureCapture())
	{
		Material.SetScalarParameterValue(BuildingDepthEnabledParameter, 0.0f);
		return;
	}

	Indicators.Add(&Indicator, &Material);
	Material.SetTextureParameterValue(BuildingDepthTextureParameter, DepthTarget);
	LastBindingFrame = GFrameCounter;
	UpdateCapture();
	Material.SetScalarParameterValue(BuildingDepthEnabledParameter, bDepthEnabled ? 1.0f : 0.0f);
}

bool UASIndicatorBuildingDepthSubsystem::EnsureCapture()
{
	UWorld* World = GetWorld();
	if (!World || !World->Scene || World->GetNetMode() == NM_DedicatedServer)
	{
		return false;
	}
	if (Capture)
	{
		return Capture->IsRegistered();
	}

	DepthTarget = NewObject<UTextureRenderTarget2D>(this, NAME_None, RF_Transient);
	DepthTarget->ClearColor = FLinearColor::Black;
	DepthTarget->Filter = TF_Nearest;
	// The main-view capture resizes its render resource to the viewport before drawing.
	DepthTarget->InitCustomFormat(1, 1, PF_R32_FLOAT, true);
	DepthTarget->UpdateResourceImmediate(true);

	Capture = NewObject<USceneCaptureComponent2D>(this, NAME_None, RF_Transient);
	Capture->TextureTarget = DepthTarget;
	Capture->CaptureSource = SCS_SceneDepth;
	Capture->PrimitiveRenderMode = ESceneCapturePrimitiveRenderMode::PRM_UseShowOnlyList;
	Capture->bCaptureEveryFrame = false;
	Capture->bCaptureOnMovement = false;
	Capture->bRenderInMainRenderer = true;
	Capture->bMainViewCamera = true;
	Capture->bMainViewResolution = true;
	Capture->bIgnoreScreenPercentage = true;
	Capture->bExcludeFromSceneTextureExtents = true;
	Capture->RegisterComponentWithWorld(World);
	return Capture->IsRegistered();
}

void UASIndicatorBuildingDepthSubsystem::UpdateCapture()
{
	bool bHasVisibleIndicator = false;
	for (auto It = Indicators.CreateIterator(); It; ++It)
	{
		const UPrimitiveComponent* Indicator = It.Key().Get();
		if (!Indicator || !It.Value().IsValid())
		{
			It.RemoveCurrent();
			continue;
		}
		bHasVisibleIndicator |= Indicator->IsRegistered() && Indicator->ShouldRender();
	}

	const bool bBindingThisFrame = LastBindingFrame.IsSet() && LastBindingFrame.GetValue() == GFrameCounter;
	if (Indicators.IsEmpty() || (!bHasVisibleIndicator && !bBindingThisFrame) || !Capture || !Capture->IsRegistered())
	{
		SetDepthEnabled(false);
		return;
	}

	UASOcclusionSilhouetteSubsystem* Occlusion = GetWorld()->GetSubsystem<UASOcclusionSilhouetteSubsystem>();
	if (!Occlusion)
	{
		SetDepthEnabled(false);
		return;
	}

	Capture->ShowOnlyComponents.Reset();
	for (const TWeakObjectPtr<UPrimitiveComponent>& Candidate : Occlusion->GetIndicatorBuildingOccluders())
	{
		const UPrimitiveComponent* Building = Candidate.Get();
		if (Building && Building->IsRegistered() && Building->ShouldRender())
		{
			Capture->ShowOnlyComponents.Add(Candidate);
		}
	}
	if (Capture->ShowOnlyComponents.IsEmpty())
	{
		SetDepthEnabled(false);
		return;
	}

	Capture->CaptureSceneDeferred();
	SetDepthEnabled(true);
}

void UASIndicatorBuildingDepthSubsystem::SetDepthEnabled(bool bEnabled)
{
	if (bDepthEnabled != bEnabled)
	{
		bDepthEnabled = bEnabled;
		for (const TPair<TWeakObjectPtr<UPrimitiveComponent>, TWeakObjectPtr<UMaterialInstanceDynamic>>& Binding : Indicators)
		{
			if (UMaterialInstanceDynamic* Material = Binding.Value.Get())
			{
				Material->SetScalarParameterValue(BuildingDepthEnabledParameter, bEnabled ? 1.0f : 0.0f);
			}
		}
	}
}
