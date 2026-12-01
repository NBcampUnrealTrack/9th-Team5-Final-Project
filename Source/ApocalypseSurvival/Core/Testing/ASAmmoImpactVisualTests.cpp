#if WITH_DEV_AUTOMATION_TESTS

#include "Core/Combat/ASCombatEvents.h"
#include "Core/Framework/ASPlayerController.h"
#include "Components/CapsuleComponent.h"
#include "Engine/Engine.h"
#include "Engine/GameInstance.h"
#include "Engine/GameViewportClient.h"
#include "Engine/LocalPlayer.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/Character.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "GameFramework/WorldSettings.h"
#include "Components/HeterogeneousVolumeComponent.h"
#include "Items/Data/ASAmmoCatalog.h"
#include "Items/Inventory/ASInventoryComponent.h"
#include "Mass/EntityHandle.h"
#include "Misc/App.h"
#include "Misc/AutomationTest.h"
#include "Misc/ScopeExit.h"
#include "Particles/ParticleSystemComponent.h"
#include "UObject/UObjectIterator.h"
#include "UObject/UObjectGlobals.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FASAmmoImpactVisualTest, "ApocalypseSurvival.Combat.AmmoImpactVisuals",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FASAmmoImpactVisualTest::RunTest(const FString& Parameters)
{
	UGameInstance* Instance = NewObject<UGameInstance>(GEngine);
	Instance->InitializeStandalone(FName(TEXT("AmmoImpactVisualTest")));
	UWorld* World = Instance->GetWorld();
	ON_SCOPE_EXIT
	{
		if (World->HasBegunPlay())
		{
			World->EndPlay(EEndPlayReason::Quit);
		}
		Instance->Shutdown();
		GEngine->DestroyWorldContext(World);
		World->DestroyWorld(false);
	};
	World->InitializeActorsForPlay(FURL());
	auto* Viewport = NewObject<UGameViewportClient>(GEngine);
	Instance->GetWorldContext()->GameViewport = Viewport;
	Viewport->Init(*Instance->GetWorldContext(), Instance, false);
	FString LocalPlayerError;
	ULocalPlayer* Local = Instance->CreateLocalPlayer(0, LocalPlayerError, false);
	if (!TestNotNull(TEXT("The effect viewer has a local player"), Local)) return false;
	UClass* PlayerClass = LoadClass<AASPlayerController>(nullptr,
		TEXT("/Game/ApocalypseSurvival/Core/Framework/BP_PlayerController.BP_PlayerController_C"));
	if (!TestNotNull(TEXT("The gameplay controller Blueprint loads"), PlayerClass)) return false;
	auto* Player = World->SpawnActor<AASPlayerController>(PlayerClass);
	auto* Target = World->SpawnActor<ACharacter>(FVector(200.0, 0.0, 100.0), FRotator::ZeroRotator);
	if (!TestNotNull(TEXT("The effect viewer can spawn"), Player) || !TestNotNull(TEXT("The target can spawn"), Target)) return false;
	Target->GetCharacterMovement()->DisableMovement();
	Player->SetPlayer(Local);
	if (!TestTrue(TEXT("The local viewer is registered for combat notifications"), World->GetFirstPlayerController() == Player)) return false;
	World->GetWorldSettings()->NotifyBeginPlay();

	const UASAmmoCatalog* Catalog = Player->GetInventoryComponent()->GetAmmoCatalog();
	if (!TestNotNull(TEXT("The gameplay controller uses the configured ammo catalog"), Catalog)) return false;
	// Finish only the async requests made by production code. Loading test assets directly masks missing preloads.
	FlushAsyncLoading();
	const bool bCanPlayVolumes = FASAmmoImpactVisual::CanPlayVolume(*World);
	for (const EASElement Element : {EASElement::Fire, EASElement::Light, EASElement::Ice, EASElement::Dark})
	{
		const FASAmmoImpactVisual* Style = Catalog->ImpactVisuals.Find(Element);
		if (!TestNotNull(TEXT("Every special ammo has an authored visual"), Style)) return false;
		UFXSystemAsset* Asset = Style->Effect.Get();
		if (!TestNotNull(TEXT("The controller preloads the effect asset"), Asset)) return false;
		UClass* VolumeClass = Style->VolumeEffectClass.Get();
		if (Element == EASElement::Fire && bCanPlayVolumes
			&& !TestNotNull(TEXT("The controller preloads the explosive volume"), VolumeClass)) return false;
		if (Element == EASElement::Fire)
		{
			TestTrue(TEXT("Explosive ammunition shows its particle hit even while volume frames stream"),
				Style->bPlayEffectWithVolume);
		}
		if (!FApp::CanEverRender())
		{
			continue;
		}

		const bool bExpectVolume = VolumeClass && bCanPlayVolumes;
		FASCombatImpactContext Impact;
		Impact.Element = Element;
		Impact.bElementalAmmo = true;
		if (Element == EASElement::Fire)
		{
			Impact.AmmoSplashRadius = 220.f;
			Impact.AmmoSplashDamageMultiplier = 0.3f;
		}
		const FVector Center = Target->GetCapsuleComponent()->GetComponentLocation();
		const float Radius = Target->GetCapsuleComponent()->GetScaledCapsuleRadius();
		for (const bool bMassTarget : {false, true})
		{
			for (const double Offset : {0.0, -12.0, 12.0})
			{
				Impact.SetAmmoVisualTrace(Center - FVector(150.0, 0.0, 0.0), Center);
				Impact.AmmoVisualOffset.X = Offset;
				if (bMassTarget)
				{
					ASCombatEvents::ReportAmmoImpact(Impact, World, FMassEntityHandle(),
						Center - FVector(0.0, 0.0, Radius), Radius * 2.0f);
				}
				else
				{
					ASCombatEvents::ReportAmmoImpact(Impact, *Target);
				}

				const FVector Expected = Center + FVector(
					-FMath::Sqrt(FMath::Square(static_cast<double>(Radius)) - FMath::Square(Offset)),
					Offset, Style->HeightOffset);
				if (bExpectVolume)
				{
					TActorIterator<AActor> Volumes(World, VolumeClass);
					AActor* SpawnedVolume = Volumes ? *Volumes : nullptr;
					if (!TestNotNull(TEXT("The hit spawns the volume Blueprint"), SpawnedVolume)) continue;
					TestTrue(TEXT("The volume follows the incoming shot at its burst offset"),
						SpawnedVolume->GetActorLocation().Equals(Expected, 1.0));
					TestFalse(TEXT("The cosmetic volume does not collide"), SpawnedVolume->GetActorEnableCollision());
					TestTrue(TEXT("The volume has a short lifespan"), SpawnedVolume->GetLifeSpan() > 0.0f && SpawnedVolume->GetLifeSpan() < 0.65f);
					const auto* Volume = SpawnedVolume->FindComponentByClass<UHeterogeneousVolumeComponent>();
					if (TestNotNull(TEXT("The spawned Blueprint has a renderable volume"), Volume))
					{
						TestFalse(TEXT("Volume frames stream without blocking the render thread"), Volume->bIssueBlockingRequests != 0);
						TestTrue(TEXT("The explosion stays compact and close to the hit"),
							Volume->Bounds.BoxExtent.GetMax() < 22.0 && Volume->Bounds.BoxExtent.Z > 0.0);
						const float InitialFrame = Volume->Frame;
						++GFrameCounter;
						World->Tick(LEVELTICK_All, 0.04f);
						TestTrue(TEXT("The volume advances its animation immediately after the hit"), Volume->Frame > InitialFrame);
					}
					SpawnedVolume->Destroy();
					if (!Style->bPlayEffectWithVolume) continue;
				}
				UFXSystemComponent* Spawned = nullptr;
				for (TObjectIterator<UFXSystemComponent> It; It; ++It)
				{
					if (It->GetWorld() == World && It->IsRegistered() && It->GetFXSystemAsset() == Asset)
					{
						Spawned = *It;
						break;
					}
				}
				if (TestNotNull(FString::Printf(TEXT("The hit plays %s"), *GetNameSafe(Asset)), Spawned))
				{
					TestTrue(TEXT("The effect follows the incoming shot at its burst offset"),
						Spawned->GetComponentLocation().Equals(Expected, 1.0));
					if (UParticleSystemComponent* Sprites = Cast<UParticleSystemComponent>(Spawned))
					{
						for (int32 Frame = 0; Frame < 4; ++Frame)
						{
							++GFrameCounter;
							World->Tick(LEVELTICK_All, 0.02f);
						}
						TestTrue(FString::Printf(TEXT("%s emits particles during the first 80 ms"), *GetNameSafe(Asset)),
							Sprites->GetNumActiveParticles() >= (Element == EASElement::Ice ? 2 : 1));
					}
					Spawned->DestroyComponent();
				}
			}
		}
	}
	return true;
}

#endif
