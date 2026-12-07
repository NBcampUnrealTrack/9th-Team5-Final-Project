#if WITH_DEV_AUTOMATION_TESTS

#include "Animation/AnimSequence.h"
#include "AnimToTextureDataAsset.h"
#include "Camera/CameraActor.h"
#include "Characters/Enemy/ASMonsterAttackIndicatorActor.h"
#include "Components/SceneCaptureComponent2D.h"
#include "Containers/Ticker.h"
#include "Engine/Engine.h"
#include "Engine/StaticMesh.h"
#include "Engine/TextureRenderTarget2D.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/PlayerController.h"
#include "HAL/IConsoleManager.h"
#include "ImageUtils.h"
#include "MapSystem/Vision/ASFogOfWarManager.h"
#include "MapSystem/Vision/ASVisionFunctionLibrary.h"
#include "Mass/Monster/Data/ASMassMonsterFragments.h"
#include "Mass/Monster/Data/Combat/ASMassMonsterFlankTypes.h"
#include "Mass/Monster/Data/Combat/ASMassMonsterReviveSupportTypes.h"
#include "Mass/Monster/Presentation/ASMassMonsterPresentationTypes.h"
#include "Mass/Monster/Presentation/ASMassMonsterSkeletalPresentationActor.h"
#include "Mass/Monster/Subsystems/ASMassMonsterSubsystem.h"
#include "Mass/Monster/Testing/ASMassMonsterISMSample.h"
#include "MassCommonFragments.h"
#include "MassEntityConfigAsset.h"
#include "MassEntityManager.h"
#include "MassEntityQuery.h"
#include "MassEntityUtils.h"
#include "MassExecutionContext.h"
#include "MassRepresentationFragments.h"
#include "Misc/App.h"
#include "Misc/CommandLine.h"
#include "Misc/DelayedAutoRegister.h"
#include "Misc/FileHelper.h"
#include "Misc/Parse.h"
#include "Misc/Paths.h"
#include "NavigationSystem.h"
#include "TextureResource.h"

namespace
{
	APlayerController* FindController(UWorld& World, const bool bLocal)
	{
		for (auto It = World.GetPlayerControllerIterator(); It; ++It)
		{
			APlayerController* Player = It->Get();
			if (Player && Player->IsLocalController() == bLocal && Player->GetPawn())
			{
				return Player;
			}
		}
		return nullptr;
	}

	FVector GroundPoint(UWorld& World, const FVector& Position)
	{
		FNavLocation Ground;
		UNavigationSystemV1* Navigation = UNavigationSystemV1::GetCurrent(&World);
		return Navigation && Navigation->ProjectPointToNavigation(Position, Ground) ? Ground.Location : Position;
	}

	TArray<FMassEntityHandle> Spawn(UWorld& World, UASMassMonsterSubsystem& Mass, const TCHAR* ConfigArgument,
		const FVector& Origin, const FRotator& Direction, TConstArrayView<FVector> Offsets, EASMassMonsterWorldBehavior Behavior)
	{
		FString Path;
		TArray<FMassEntityHandle> Entities;
		if (FParse::Value(FCommandLine::Get(), ConfigArgument, Path))
		{
			if (auto* Config = LoadObject<UMassEntityConfigAsset>(nullptr, *Path))
			{
				TArray<FTransform> Transforms;
				for (const FVector& Offset : Offsets)
				{
					Transforms.Emplace(Direction, GroundPoint(World, Origin + Offset));
				}
				const auto Result = Mass.SpawnMonsters(*Config, Transforms, Behavior, Entities);
				UE_LOG(LogTemp, Display, TEXT("[ZombieNetProbe] Spawn %s %d/%d"), *Path, Result.SpawnedCount, Offsets.Num());
			}
		}
		return Entities;
	}

	void HoldTerritory(UASMassMonsterSubsystem& Mass, TConstArrayView<FMassEntityHandle> Entities)
	{
		FASMassMonsterHomeSettings Home;
		Home.DetectionRadius = 1.0f;
		Mass.ConfigureMonsterHomes(Entities, Home);
	}

	struct FServerProbe
	{
		double StartTime = -1.0;
		FVector Origin = FVector::ZeroVector;
		FMassEntityHandle Walker;
		FMassEntityHandle Corpse;
		FMassEntityHandle Doctor;
		TArray<FMassEntityHandle> Dogs;
		bool bSawFlank = false;
		bool bSawCast = false;
		int32 Stage = 0;

		void Tick(UWorld& World, APlayerController& Remote)
		{
			auto* Mass = World.GetSubsystem<UASMassMonsterSubsystem>();
			FMassEntityManager& Manager = UE::Mass::Utils::GetEntityManagerChecked(World);
			const double Now = World.GetTimeSeconds();
			APawn* Pawn = Remote.GetPawn();
			if (Stage == 0)
			{
				Mass->DestroyAllManagedMonsters();
				StartTime = Now;
				Origin = GroundPoint(World, Pawn->GetActorLocation());
				const FVector WalkerPosition[] = {FVector(220, 120, 0)};
				const auto Walkers = Spawn(World, *Mass, TEXT("ZombieNetWalker="), Origin, FRotator(0, 190, 0),
					WalkerPosition, EASMassMonsterWorldBehavior::DayTerritory);
				if (!Walkers.IsEmpty())
				{
					Walker = Walkers[0];
					HoldTerritory(*Mass, Walkers);
				}
				const FVector DogPositions[] = {{620, -100, 0}, {600, 80, 0}, {650, 170, 0}, {660, 250, 0}};
				Dogs = Spawn(World, *Mass, TEXT("ZombieNetDog="), Origin, FRotator(0, 180, 0), DogPositions,
					EASMassMonsterWorldBehavior::NightAssault);
				++Stage;
			}
			if (!bSawFlank)
			{
				for (const FMassEntityHandle Dog : Dogs)
				{
					const auto* Flank = Manager.GetFragmentDataPtr<FASMassMonsterFlankFragment>(Dog);
					if (Flank && Flank->bHasFlankGoal)
					{
						UE_LOG(LogTemp, Display, TEXT("[ZombieNetProbe] ServerDogFlank angle=%.2f goal=%s"),
							Flank->SignedAngleDegrees, *Flank->FlankGoal.ToCompactString());
						bSawFlank = true;
						break;
					}
				}
			}
			if (Stage == 1 && Now - StartTime >= 2.0)
			{
				const auto* Health = Manager.IsEntityValid(Walker)
					? Manager.GetFragmentDataPtr<FASMassMonsterHealthFragment>(Walker) : nullptr;
				if (Health)
				{
					Mass->ApplyDamageToTarget(Walker.AsNumber(), Health->CurrentHealth * 100.0f, Pawn);
				}
				++Stage;
			}
			if (Stage == 2 && Now - StartTime >= 10.0)
			{
				const FVector CorpsePosition[] = {FVector(215, -140, 0)};
				const auto Corpses = Spawn(World, *Mass, TEXT("ZombieNetWalker="), Origin, FRotator(0, 190, 0),
					CorpsePosition, EASMassMonsterWorldBehavior::DayTerritory);
				if (!Corpses.IsEmpty())
				{
					HoldTerritory(*Mass, Corpses);
					Corpse = Corpses[0];
				}
				++Stage;
			}
			if (Stage == 3 && Now - StartTime >= 11.0)
			{
				if (Manager.IsEntityValid(Corpse))
				{
					const auto& Health = Manager.GetFragmentDataChecked<FASMassMonsterHealthFragment>(Corpse);
					Mass->ApplyDamageToTarget(Corpse.AsNumber(), Health.CurrentHealth * 100.0f, Pawn);
					Mass->ApplyDamageToTarget(Corpse.AsNumber(), Health.CurrentHealth * 100.0f, Pawn);
				}
				++Stage;
			}
			if (Stage == 4 && Now - StartTime >= 11.5)
			{
				const FVector DoctorPosition[] = {FVector(280, -245, 0)};
				const auto Doctors = Spawn(World, *Mass, TEXT("ZombieNetDoctor="), Origin, FRotator(0, 130, 0),
					DoctorPosition, EASMassMonsterWorldBehavior::DayTerritory);
				if (!Doctors.IsEmpty())
				{
					Doctor = Doctors[0];
					HoldTerritory(*Mass, Doctors);
				}
				++Stage;
			}
			if (!bSawCast && Manager.IsEntityValid(Doctor))
			{
				const auto* Support = Manager.GetFragmentDataPtr<FASMassMonsterReviveSupportFragment>(Doctor);
				if (Support && !Support->Targets.IsEmpty())
				{
					bSawCast = true;
					UE_LOG(LogTemp, Display, TEXT("[ZombieNetProbe] ServerDoctorCast targets=%d"), Support->Targets.Num());
				}
			}
		}
	};

	struct FClientProbe
	{
		TWeakObjectPtr<ACameraActor> Camera;
		TWeakObjectPtr<USceneCaptureComponent2D> SceneCapture;
		TSet<FString> Recorded;
		FString Folder;
		FIntPoint CaptureSize = FIntPoint::ZeroValue;

		void Capture(const FString& Name, const FASMassMonsterVATPlaybackFragment& Playback,
			const FASMassMonsterPresentationConfigFragment& Config, const FVector& Location, const int32 Representation,
			const ASMassMonsterTesting::FISMSample& Instance, const bool bCloseUp = true)
		{
			if (Recorded.Contains(Name))
			{
				return;
			}
			Recorded.Add(Name);
			const FString File = Folder / (Name + TEXT(".png"));
			int32 ActorCount = 0;
			for (TActorIterator<AASMassMonsterSkeletalPresentationActor> It(Instance.Component->GetWorld()); It; ++It)
			{
				++ActorCount;
			}
			UE_LOG(LogTemp, Display, TEXT("[ZombieNetProbe] Remote %s clip=%d asset=%s frame=%.2f time=%.2f enrage=%.1f representation=%d location=%s file=%s ISMCount=%d ISMId=%d ISMFrame=%.2f PreviousWeight=%.3f HitFlash=%.3f PresentationActors=%d"),
				*Name, static_cast<int32>(Playback.Clip), *GetNameSafe(Config.GetAnimation(Playback.Clip)), Playback.Frame,
				Playback.PlaybackTime, Playback.EnrageAmount, Representation, *Location.ToCompactString(), *File,
				Instance.Count, Instance.InstanceId, Instance.CustomData[0], Playback.PreviousWeight, Playback.HitFlashAmount, ActorCount);
			USceneCaptureComponent2D* CaptureComponent = SceneCapture.Get();
			if (!CaptureComponent || !CaptureComponent->TextureTarget)
			{
				return;
			}
			const FTransform WideView = CaptureComponent->GetComponentTransform();
			if (const UStaticMesh* Mesh = Instance.Component->GetStaticMesh(); bCloseUp && Mesh)
			{
				const FBoxSphereBounds Bounds = Mesh->GetBounds().TransformBy(Instance.InstanceTransform);
				const FVector Direction = WideView.GetRotation().GetForwardVector();
				const double Distance = Bounds.SphereRadius / FMath::Sin(FMath::DegreesToRadians(CaptureComponent->FOVAngle / 2.0));
				CaptureComponent->SetWorldLocationAndRotation(Bounds.Origin - Direction * Distance, WideView.GetRotation());
			}
			CaptureComponent->CaptureScene();
			CaptureComponent->SetWorldTransform(WideView);
			TArray<FColor> Pixels;
			FTextureRenderTargetResource* Resource = CaptureComponent->TextureTarget->GameThread_GetRenderTargetResource();
			if (Resource && Resource->ReadPixels(Pixels))
			{
				for (FColor& Pixel : Pixels)
				{
					Pixel.A = 255;
				}
				TArray64<uint8> Png;
				FImageUtils::PNGCompressImageArray(CaptureSize.X, CaptureSize.Y,
					TArrayView64<const FColor>(Pixels.GetData(), Pixels.Num()), Png);
				if (FFileHelper::SaveArrayToFile(Png, *File))
				{
					UE_LOG(LogTemp, Display, TEXT("[ZombieNetProbe] Saved %s (%lld bytes)"), *File, Png.Num());
				}
			}
		}

		void Tick(UWorld& World, APlayerController& Remote)
		{
			if (!Camera.IsValid())
			{
				const FVector Origin = GroundPoint(World, Remote.GetPawn()->GetActorLocation());
				const FVector Location = Origin + FVector(850, -700, 620);
				const FVector Target = Origin + FVector(240, 0, 50);
				const FRotator Rotation = (Target - Location).Rotation();
				float ViewDistance = 0.0f;
				FParse::Value(FCommandLine::Get(), TEXT("ZombieNetViewDistance="), ViewDistance);
				const FVector ViewLocation = ViewDistance > 0.0f ? Target - Rotation.Vector() * ViewDistance : Location;
				Camera = World.SpawnActor<ACameraActor>(ViewLocation, Rotation);
				Remote.SetViewTarget(Camera.Get());
				if (Camera.IsValid() && CaptureSize.X > 0 && CaptureSize.Y > 0 && FApp::CanEverRender())
				{
					auto* Component = NewObject<USceneCaptureComponent2D>(Camera.Get());
					Camera->AddInstanceComponent(Component);
					Component->SetupAttachment(Camera->GetRootComponent());
					Component->bCaptureEveryFrame = false;
					Component->bCaptureOnMovement = false;
					Component->CaptureSource = ESceneCaptureSource::SCS_FinalColorLDR;
					Component->TextureTarget = NewObject<UTextureRenderTarget2D>(Component);
					Component->TextureTarget->RenderTargetFormat = ETextureRenderTargetFormat::RTF_RGBA8;
					Component->TextureTarget->InitAutoFormat(CaptureSize.X, CaptureSize.Y);
					Component->RegisterComponent();
					Component->SetWorldLocationAndRotation(Location, Rotation);
					SceneCapture = Component;
				}
				for (TActorIterator<AASFogOfWarManager> It(&World); It; ++It)
				{
					It->SetDebugMapRevealed(true);
				}
			}

			UMassRepresentationSubsystem* RepresentationSubsystem = World.GetSubsystem<UMassRepresentationSubsystem>();
			if (!RepresentationSubsystem)
			{
				return;
			}
			const double ServerTime = UASVisionFunctionLibrary::GetServerTimeSeconds(&World);
			FMassEntityManager& Manager = UE::Mass::Utils::GetEntityManagerChecked(World);
			FMassEntityQuery Query(Manager.AsShared());
			Query.AddRequirement<FASMassMonsterVATPlaybackFragment>(EMassFragmentAccess::ReadOnly);
			Query.AddRequirement<FASMassMonsterVisualStateFragment>(EMassFragmentAccess::ReadOnly, EMassFragmentPresence::Optional);
			Query.AddRequirement<FTransformFragment>(EMassFragmentAccess::ReadOnly);
			Query.AddRequirement<FMassRepresentationFragment>(EMassFragmentAccess::ReadOnly);
			Query.AddConstSharedRequirement<FASMassMonsterConfigFragment>();
			Query.AddConstSharedRequirement<FASMassMonsterPresentationConfigFragment>();
			FMassExecutionContext Context(Manager, 0.0f, false);
			Query.ForEachEntityChunk(Context, [this, &World, RepresentationSubsystem, ServerTime](FMassExecutionContext& Chunk)
			{
				const auto& Config = Chunk.GetConstSharedFragment<FASMassMonsterConfigFragment>();
				const auto& Presentation = Chunk.GetConstSharedFragment<FASMassMonsterPresentationConfigFragment>();
				const auto Tracks = Chunk.GetFragmentView<FASMassMonsterVATPlaybackFragment>();
				const auto States = Chunk.GetFragmentView<FASMassMonsterVisualStateFragment>();
				const auto Transforms = Chunk.GetFragmentView<FTransformFragment>();
				const auto Representations = Chunk.GetFragmentView<FMassRepresentationFragment>();
				for (FMassExecutionContext::FEntityIterator It = Chunk.CreateEntityIterator(); It; ++It)
				{
					const auto& Track = Tracks[It];
					const FVector Location = Transforms[It].GetTransform().GetLocation();
					const auto& RenderState = Representations[It];
					const auto Instance = ASMassMonsterTesting::SampleISM(*RepresentationSubsystem, Chunk.GetEntity(It), RenderState);
					if (RenderState.CurrentRepresentation != EMassRepresentationType::StaticMeshInstance || Instance.Count != 1
						|| !Instance.CustomData.IsValidIndex(0) || !FMath::IsNearlyEqual(Instance.CustomData[0], Track.Frame))
					{
						continue;
					}
					const int32 Representation = static_cast<int32>(RenderState.CurrentRepresentation);
					if (Config.MonsterTypeId == TEXT("ZombieDog"))
					{
						if (Track.Clip == EASMassMonsterVATClip::Walk && Track.PlaybackTime >= 0.08f)
						{
							Capture(TEXT("dogs-chasing"), Track, Presentation, Location, Representation, Instance, false);
						}
						continue;
					}
					const auto* State = States.IsEmpty() ? nullptr : &States[It];
					switch (State ? State->State : EASMassMonsterVisualState::Automatic)
					{
					case EASMassMonsterVisualState::Downed:
					{
						const auto* VAT = Presentation.VertexAnimation.Get();
						const int32 Index = Presentation.GetVATAnimationIndex(EASMassMonsterVATClip::Death);
						if (!VAT || VAT->SampleRate <= 0.0f || !VAT->Animations.IsValidIndex(Index))
						{
							break;
						}
						const auto& Frames = VAT->Animations[Index];
						const float DeathDuration = (Frames.EndFrame - Frames.StartFrame) / VAT->SampleRate;
						if (Track.Clip == EASMassMonsterVATClip::Death && Track.PlaybackTime >= DeathDuration * 0.75f)
						{
							Capture(TEXT("walker-fall"), Track, Presentation, Location, Representation, Instance);
						}
						const bool bHeldDeathPose = Track.Clip == EASMassMonsterVATClip::Death && Track.Frame >= Frames.EndFrame
							&& ServerTime - State->StartTimeSeconds >= DeathDuration + 0.27f;
						if (bHeldDeathPose || (Track.Clip == EASMassMonsterVATClip::DownedLoop && Track.PlaybackTime >= 0.27f))
						{
							Capture(TEXT("walker-downed"), Track, Presentation, Location, Representation, Instance);
						}
						break;
					}
					case EASMassMonsterVisualState::GettingUp:
						if (Track.Clip == EASMassMonsterVATClip::GetUp && Presentation.GetUpAnimation
							&& Track.PlaybackTime >= Presentation.GetUpAnimation->GetPlayLength() * 0.5f)
						{
							Capture(TEXT("walker-getup"), Track, Presentation, Location, Representation, Instance);
						}
						break;
					case EASMassMonsterVisualState::Enraged:
						if (Track.EnrageAmount > 0.99f && Instance.CustomData.IsValidIndex(1) && Instance.CustomData[1] > 0.99f)
						{
							Capture(TEXT("walker-enraged"), Track, Presentation, Location, Representation, Instance);
						}
						break;
					case EASMassMonsterVisualState::Casting:
						if (Track.Clip == EASMassMonsterVATClip::Cast && Track.PlaybackTime >= 0.9f
							&& !Recorded.Contains(TEXT("doctor-cast")))
						{
							UE_LOG(LogTemp, Display, TEXT("[ZombieNetProbe] Remote Doctor indicator=%s"),
								TActorIterator<AASMonsterAttackIndicatorActor>(&World) ? TEXT("replicated") : TEXT("unavailable"));
							Capture(TEXT("doctor-cast"), Track, Presentation, Location, Representation, Instance);
						}
						break;
					default: break;
					}
				}
			});
		}
	};

	void StartProbe(const TArray<FString>&, UWorld*)
	{
		static bool bStarted = false;
		if (bStarted)
		{
			return;
		}
		bStarted = true;
		UE_LOG(LogTemp, Display, TEXT("[ZombieNetProbe] Installed"));
		const auto Server = MakeShared<FServerProbe>();
		const auto Client = MakeShared<FClientProbe>();
		FParse::Value(FCommandLine::Get(), TEXT("ZombieNetOutput="), Client->Folder);
		FParse::Value(FCommandLine::Get(), TEXT("ResX="), Client->CaptureSize.X);
		FParse::Value(FCommandLine::Get(), TEXT("ResY="), Client->CaptureSize.Y);
		FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateLambda([Server, Client](const float)
		{
			for (const FWorldContext& WorldContext : GEngine->GetWorldContexts())
			{
				UWorld* World = WorldContext.World();
				if (!World || !World->IsGameWorld() || !World->HasBegunPlay())
				{
					continue;
				}
				if (World->GetNetMode() == NM_ListenServer)
				{
					if (APlayerController* Remote = FindController(*World, false))
					{
						Server->Tick(*World, *Remote);
					}
				}
				else if (World->GetNetMode() == NM_Client && !Client->Folder.IsEmpty())
				{
					if (APlayerController* Remote = FindController(*World, true))
					{
						Client->Tick(*World, *Remote);
					}
				}
			}
			return true;
		}), 0.03f);
	}

	FAutoConsoleCommandWithWorldAndArgs NetProbeCommand(TEXT("AS.ZombieTask02.NetProbe"),
		TEXT("Observe real split-process Mass replication in the Zombie Task02 network test."),
		FConsoleCommandWithWorldAndArgsDelegate::CreateStatic(&StartProbe));

	FDelayedAutoRegisterHelper RegisterNetProbe(EDelayedRegisterRunPhase::EndOfEngineInit, []
	{
		if (FParse::Param(FCommandLine::Get(), TEXT("ZombieNetworkProbe")))
		{
			StartProbe({}, nullptr);
		}
	});
}

#endif
