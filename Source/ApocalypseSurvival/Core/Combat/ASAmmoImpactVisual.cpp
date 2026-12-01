#include "Core/Combat/ASAmmoImpactVisual.h"

#include "Components/HeterogeneousVolumeComponent.h"
#include "Core/Framework/ASPlayerController.h"
#include "Engine/AssetManager.h"
#include "Engine/StreamableManager.h"
#include "Engine/World.h"
#include "HAL/IConsoleManager.h"
#include "Items/Data/ASAmmoCatalog.h"
#include "Items/Inventory/ASInventoryComponent.h"
#include "Materials/MaterialInterface.h"
#include "Misc/App.h"
#include "Particles/ParticleSystemComponent.h"
#include "Skills/ASSkillFX.h"
#include "SparseVolumeTexture/SparseVolumeTexture.h"
#include "TimerManager.h"

namespace
{
	void SpawnAmmoImpactParticles(UWorld& World, UFXSystemAsset* Asset, const FVector& Position,
		const float Scale, const float Lifetime)
	{
		if (UFXSystemComponent* FX = ASSkillFX::SpawnAtLocation(&World, Asset, Position, FRotator::ZeroRotator, FVector(Scale)))
		{
			FTimerHandle CleanupTimer;
			World.GetTimerManager().SetTimer(CleanupTimer, FTimerDelegate::CreateWeakLambda(FX, [FX]
			{
				FX->DestroyComponent();
			}), Lifetime, false);
		}
	}
}

bool FASAmmoImpactVisual::CanPlayVolume(const UWorld& World)
{
	static const IConsoleVariable* Enabled = IConsoleManager::Get().FindConsoleVariable(TEXT("r.HeterogeneousVolumes"));
	static const IConsoleVariable* Allowed = IConsoleManager::Get().FindConsoleVariable(TEXT("r.HeterogeneousVolumes.Allowed"));
	return FApp::CanEverRender() && World.GetFeatureLevel() >= ERHIFeatureLevel::SM6
		&& (!Enabled || Enabled->GetInt() != 0) && (!Allowed || Allowed->GetInt() != 0);
}

void FASAmmoImpactVisual::PrefetchVolumeStart() const
{
	UClass* VolumeClass = VolumeEffectClass.Get();
	if (!VolumeClass) return;
	const auto* Volume = AActor::GetActorClassDefaultComponent<UHeterogeneousVolumeComponent>(VolumeClass);
	const UMaterialInterface* Material = Volume ? Volume->GetMaterial(0) : nullptr;
	if (!Material) return;

	TArray<FMaterialParameterInfo> Parameters;
	TArray<FGuid> ParameterIds;
	Material->GetAllSparseVolumeTextureParameterInfo(Parameters, ParameterIds);
	USparseVolumeTexture* Texture = nullptr;
	if (!Parameters.IsEmpty() && Material->GetSparseVolumeTextureParameterValue(Parameters[0], Texture) && Texture)
	{
		// The SVT streaming manager also requests the asset's configured look-ahead frames.
		USparseVolumeTextureFrame::GetFrameAndIssueStreamingRequest(Texture, GetTypeHash(Volume), Volume->FrameRate,
			Volume->StartFrame, /*MipLevel=*/ 0.0f, /*bBlocking=*/ false, /*bHasValidFrameRate=*/ true);
	}
}

void AASPlayerController::PreloadAmmoImpactVisuals()
{
	const UASAmmoCatalog* Catalog = InventoryComponent ? InventoryComponent->GetAmmoCatalog() : nullptr;
	const UWorld* World = GetWorld();
	if (!Catalog || !World || World->GetNetMode() == NM_DedicatedServer || AmmoImpactVisualLoad.IsValid()) return;
	const TArray<FSoftObjectPath> Paths = Catalog->GetImpactVisualPaths(FASAmmoImpactVisual::CanPlayVolume(*World));
	if (!Paths.IsEmpty())
	{
		AmmoImpactVisualLoad = UAssetManager::GetStreamableManager().RequestAsyncLoad(Paths,
			FStreamableDelegate::CreateWeakLambda(this, [this, WeakCatalog = TWeakObjectPtr<const UASAmmoCatalog>(Catalog)]
			{
				if (const UWorld* CurrentWorld = GetWorld(); CurrentWorld && !CurrentWorld->bIsTearingDown
					&& FASAmmoImpactVisual::CanPlayVolume(*CurrentWorld))
				{
					if (const UASAmmoCatalog* LoadedCatalog = WeakCatalog.Get()) LoadedCatalog->PrefetchVolumeImpacts();
				}
			}));
	}
}

void AASPlayerController::ClientPlayAmmoImpact_Implementation(const EASElement Element,
	const FVector_NetQuantize Location, const float SplashRadius)
{
	UWorld* World = GetWorld();
	const UASAmmoCatalog* Catalog = InventoryComponent ? InventoryComponent->GetAmmoCatalog() : nullptr;
	const FASAmmoImpactVisual* Style = Catalog ? Catalog->ImpactVisuals.Find(Element) : nullptr;
	if (!World || World->GetNetMode() == NM_DedicatedServer || !Style)
	{
		return;
	}
	const TSoftClassPtr<AActor> VolumeClass = FASAmmoImpactVisual::CanPlayVolume(*World) ? Style->VolumeEffectClass : nullptr;
	if (VolumeClass.IsNull() && Style->Effect.IsNull())
	{
		return;
	}

	const float RadiusScale = Style->ReferenceRadius > 0.0f && SplashRadius > 0.0f
		? SplashRadius / Style->ReferenceRadius : 1.0f;
	const float Scale = FMath::Clamp(Style->Scale * RadiusScale, 0.01f, 10.0f);
	const FVector Position = FVector(Location) + FVector(0.0, 0.0, Style->HeightOffset);
	const float Lifetime = FMath::Max(0.1f, Style->Lifetime);
	const double ExpiresAt = World->GetTimeSeconds() + FMath::Max(0.f, Catalog->MaxVisualLoadDelay);
	TSoftObjectPtr<UFXSystemAsset> ParticleAsset = Style->Effect;
	if (Style->bPlayEffectWithVolume && ParticleAsset.IsValid())
	{
		SpawnAmmoImpactParticles(*World, ParticleAsset.Get(), Position, Scale, Lifetime);
		ParticleAsset.Reset();
	}
	auto Spawn = [WeakWorld = TWeakObjectPtr<UWorld>(World), WeakPlayer = TWeakObjectPtr<AASPlayerController>(this),
		ParticleAsset, VolumeClass, Position, Scale, Lifetime, ExpiresAt, bPlayEffectWithVolume = Style->bPlayEffectWithVolume]()
	{
		UWorld* CurrentWorld = WeakWorld.Get();
		const auto* Player = WeakPlayer.Get();
		if (!CurrentWorld || !Player || Player->GetWorld() != CurrentWorld || CurrentWorld->bIsTearingDown
			|| CurrentWorld->GetTimeSeconds() > ExpiresAt)
		{
			return;
		}
		if (UClass* LoadedVolume = VolumeClass.Get())
		{
			FActorSpawnParameters Parameters;
			Parameters.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
			const FTransform Transform(FRotator::ZeroRotator, Position, FVector(Scale));
			if (AActor* Volume = CurrentWorld->SpawnActor<AActor>(LoadedVolume, Transform, Parameters))
			{
				Volume->SetActorEnableCollision(false);
				Volume->SetLifeSpan(Lifetime);
				if (!bPlayEffectWithVolume) return;
			}
		}
		SpawnAmmoImpactParticles(*CurrentWorld, ParticleAsset.Get(), Position, Scale, Lifetime);
	};

	TArray<FSoftObjectPath> PendingPaths;
	if (!VolumeClass.IsNull() && !VolumeClass.IsValid())
	{
		PendingPaths.Add(VolumeClass.ToSoftObjectPath());
	}
	if ((Style->bPlayEffectWithVolume || !VolumeClass.IsValid()) && ParticleAsset.IsPending())
	{
		PendingPaths.Add(ParticleAsset.ToSoftObjectPath());
	}
	if (PendingPaths.IsEmpty())
	{
		Spawn();
	}
	else
	{
		UAssetManager::GetStreamableManager().RequestAsyncLoad(PendingPaths,
			FStreamableDelegate::CreateLambda(MoveTemp(Spawn)));
	}
}
