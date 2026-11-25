#if WITH_DEV_AUTOMATION_TESTS

#include "AbilitySystemComponent.h"
#include "Animation/AnimInstance.h"
#include "Characters/Player/Data/ASCharacterDefinition.h"
#include "Characters/Player/ASPlayerCharacter.h"
#include "Components/BoxComponent.h"
#include "Components/CapsuleComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Core/Framework/ASPlayerController.h"
#include "Core/Framework/ASPlayerGroundPathFollowingComponent.h"
#include "Core/Framework/ASLobbyGameMode.h"
#include "Core/Framework/ASPlayerState.h"
#include "Editor.h"
#include "Engine/Engine.h"
#include "Engine/NetDriver.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "GameFramework/PlayerState.h"
#include "MapSystem/Vision/ASFogDisplayComponent.h"
#include "MapSystem/Vision/ASFogOfWarManager.h"
#include "MapSystem/Vision/ASVisionDefinition.h"
#include "MapSystem/Vision/ASVisionWorldSubsystem.h"
#include "HAL/IConsoleManager.h"
#include "Mass/Monster/Data/ASMassMonsterFragments.h"
#include "Mass/Monster/Data/ASMassMonsterTags.h"
#include "Mass/Monster/Replication/ASMassMonsterClientInterpolationFragment.h"
#include "Mass/Monster/Subsystems/ASMassMonsterSubsystem.h"
#include "Mass/Monster/Subsystems/ASMassMonsterTargetQuerySubsystem.h"
#include "MassCommonFragments.h"
#include "MassEntitySubsystem.h"
#include "MassMovementFragments.h"
#include "Math/Box.h"
#include "Misc/AutomationTest.h"
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"
#include "NavigationData.h"
#include "NavigationSystem.h"
#include "NavMesh/RecastNavMesh.h"
#include "PlayInEditorDataTypes.h"
#include "Settings/LevelEditorPlaySettings.h"
#include "Skills/Jaei/ASSkillZeroGravity.h"
#include "Skills/Jaei/ASZeroGravityAreaActor.h"
#include "Skills/Settings/ASSkillSettingsSubsystem.h"
#include "Tests/AutomationEditorCommon.h"
#include "UObject/UnrealType.h"

namespace
{
	DEFINE_LOG_CATEGORY_STATIC(LogASClickMovementPIE, Log, All);

	const TCHAR* RuinsMap = TEXT("/Game/ApocalypseSurvival/Maps/Ruins2/Map_Ruins2");
	const TCHAR* LobbyMap = TEXT("/Game/ApocalypseSurvival/Maps/Lobby_Proto");
	const FName Locomotion(TEXT("Locomotion"));
	const FName Idle(TEXT("Idle"));
	const FName WalkRun(TEXT("Walk / Run"));
	constexpr double HoldSeconds = 1.8;
	constexpr double NavReadyHoldSeconds = 1.0;

	struct FMoveFixture
	{
		FVector Feet = FVector::ZeroVector;
		FVector Direction = FVector::ZeroVector;
		double Length = 0.0;
	};

	bool GetFloor(const AASPlayerCharacter& Pawn, const FVector& Near, FVector& OutFeet, FHitResult* OutHit = nullptr)
	{
		const UCapsuleComponent& Capsule = *Pawn.GetCapsuleComponent();
		const FVector Offset(0.0, 0.0, 120.0);
		FCollisionQueryParams Params(SCENE_QUERY_STAT(ASClickMovementTestFloor), false, &Pawn);
		FCollisionResponseParams Response;
		Capsule.InitSweepCollisionParams(Params, Response);
		FHitResult Hit;
		const bool bHit = Pawn.GetWorld()->LineTraceSingleByChannel(Hit, Near + Offset, Near - Offset,
			Capsule.GetCollisionObjectType(), Params, Response);
		if (OutHit) *OutHit = Hit;
		if (!bHit || !Pawn.GetCharacterMovement()->IsWalkable(Hit))
		{
			return false;
		}
		OutFeet = Hit.ImpactPoint;
		return true;
	}

	FVector CapsuleCenter(const AASPlayerCharacter& Pawn, const FVector& Feet)
	{
		return Feet + FVector(0.0, 0.0, Pawn.GetCapsuleComponent()->GetScaledCapsuleHalfHeight() + 2.2);
	}

	bool Sweep(const AASPlayerCharacter& Pawn, const FVector& From, const FVector& To, FHitResult& Hit)
	{
		const UCapsuleComponent& Capsule = *Pawn.GetCapsuleComponent();
		FCollisionQueryParams Params(SCENE_QUERY_STAT(ASClickMovementTestCapsule), false, &Pawn);
		FCollisionResponseParams Response;
		Capsule.InitSweepCollisionParams(Params, Response);
		return Pawn.GetWorld()->SweepSingleByChannel(Hit, From, To, Capsule.GetComponentQuat(),
			Capsule.GetCollisionObjectType(),
			FCollisionShape::MakeCapsule(Capsule.GetScaledCapsuleRadius(), Capsule.GetScaledCapsuleHalfHeight()),
			Params, Response);
	}

	bool FindHoldLane(AASPlayerCharacter& Pawn, bool bRequireNavLane, bool bAllowPhysicalLane, FMoveFixture& Out,
		double SideClearance = 0.0, double RequestedLength = 0.0)
	{
		auto* Nav = FNavigationSystem::GetCurrent<UNavigationSystemV1>(Pawn.GetWorld());
		const ANavigationData* Data = Nav ? Nav->GetNavDataForProps(Pawn.GetNavAgentPropertiesRef(), Pawn.GetNavAgentLocation()) : nullptr;
		const double Speed = Pawn.GetCharacterMovement()->GetMaxSpeed();
		const double Length = RequestedLength > 0.0 ? RequestedLength
			: bRequireNavLane ? FMath::Clamp(Speed * NavReadyHoldSeconds + 325.0, 760.0, 1100.0)
			: FMath::Clamp(Speed * HoldSeconds + 450.0, 900.0, 1850.0);
		TArray<FVector> Centers = {Pawn.GetNavAgentLocation(), FVector(950, -6500, 0), FVector(850, -6900, 0),
			FVector(1250, -5600, 0), FVector(1300, -6400, 0), FVector(2100, -7300, 0), FVector(2200, -6000, 0),
			FVector(-500, -6250, 0), FVector(-750, -7300, 0), FVector(-1300, -6000, 0),
			FVector(650, -5250, 0), FVector(1650, -8100, 0)};
		const int32 LocalCenterCount = Centers.Num();
		const auto* Recast = Cast<ARecastNavMesh>(Data);
		const int32 ActiveTiles = Recast ? Recast->GetNumActiveTiles() : 0;
		if (bRequireNavLane && Recast)
		{
			TArray<FNavTileRef> Tiles;
			Recast->GetAllNavMeshTiles(Tiles);
			Tiles.RemoveAll([Recast](FNavTileRef Tile)
			{
				return !Recast->GetNavMeshTileBounds(Tile).IsValid;
			});
			const int32 TileSamples = FMath::Min(48, Tiles.Num());
			for (int32 TileSample = 0; TileSample < TileSamples; ++TileSample)
			{
				TArray<FNavPoly> Polys;
				Recast->GetPolysInTile(Tiles[TileSample * Tiles.Num() / TileSamples], Polys);
				const int32 PolySamples = FMath::Min(8, Polys.Num());
				for (int32 PolySample = 0; PolySample < PolySamples; ++PolySample)
				{
					Centers.Add(Polys[PolySample * Polys.Num() / PolySamples].Center);
				}
			}
		}
		const FVector Offsets[] = {FVector::ZeroVector, FVector(400, 0, 0), FVector(-400, 0, 0), FVector(0, 400, 0),
			FVector(0, -400, 0), FVector(750, 750, 0), FVector(-750, -750, 0), FVector(750, -750, 0), FVector(-750, 750, 0)};
		const FVector Directions[] = {FVector::ForwardVector, -FVector::ForwardVector, FVector::RightVector,
			-FVector::RightVector, FVector(1, 1, 0).GetSafeNormal(), FVector(1, -1, 0).GetSafeNormal(),
			FVector(-1, 1, 0).GetSafeNormal(), FVector(-1, -1, 0).GetSafeNormal()};
		const FVector ProjectExtent(25.0, 25.0, 55.0);
		const FVector GoalProjectExtent = SideClearance > 0.0 ? FVector(1.0, 1.0, 45.0) : ProjectExtent;
		int32 FloorStarts = 0;
		int32 NavStarts = 0;
		int32 OpenPhysicalLanes = 0;
		FMoveFixture PhysicalLane;
		for (int32 CenterIndex = 0; CenterIndex < Centers.Num(); ++CenterIndex)
		{
			const FVector& Center = Centers[CenterIndex];
			const int32 OffsetCount = CenterIndex < LocalCenterCount ? UE_ARRAY_COUNT(Offsets) : 1;
			for (int32 OffsetIndex = 0; OffsetIndex < OffsetCount; ++OffsetIndex)
			{
				FVector Feet;
				if (!GetFloor(Pawn, Center + Offsets[OffsetIndex], Feet)) continue;
				++FloorStarts;
				FNavLocation Start;
				const bool bStartNav = Data && Nav->ProjectPointToNavigation(Feet, Start, ProjectExtent, Data)
					&& FVector::DistSquared2D(Feet, Start.Location) <= FMath::Square(20.0);
				NavStarts += bStartNav;
				if (!bStartNav && !bAllowPhysicalLane) continue;
				for (const FVector& Direction : Directions)
				{
					const FVector Far = Feet + Direction * Length;
					FVector FarFeet;
					FVector MiddleFeet;
					FHitResult WorldHit;
					if (!GetFloor(Pawn, Far, FarFeet) || !GetFloor(Pawn, (Feet + FarFeet) * 0.5, MiddleFeet)
						|| FMath::Abs(FarFeet.Z - Feet.Z) > 32.0
						|| FMath::Abs(MiddleFeet.Z - (Feet.Z + FarFeet.Z) * 0.5) > 16.0
						|| (Sweep(Pawn, CapsuleCenter(Pawn, Feet), CapsuleCenter(Pawn, FarFeet), WorldHit)
							&& (WorldHit.bStartPenetrating || !Pawn.GetCharacterMovement()->IsWalkable(WorldHit))))
					{
						continue;
					}
					++OpenPhysicalLanes;
					FNavLocation End;
					FVector NavHit;
					if (bStartNav && Nav->ProjectPointToNavigation(FarFeet, End, GoalProjectExtent, Data)
						&& FVector::DistSquared2D(FarFeet, End.Location) <= FMath::Square(SideClearance > 0.0 ? 1.0 : 20.0)
						&& FMath::Abs(FarFeet.Z - End.Location.Z) <= GoalProjectExtent.Z
						&& !Data->Raycast(Start.Location, End.Location, NavHit, Data->GetDefaultQueryFilter()))
					{
						bool bSidesClear = true;
						if (SideClearance > 0.0)
						{
							const FVector Side = FVector::CrossProduct(FVector::UpVector, Direction) * SideClearance;
							for (const double Sign : {-1.0, 1.0})
							{
								const FVector SideStart = Feet + Direction * (Length * 0.2) + Side * Sign;
								const FVector SideEnd = Feet + Direction * (Length * 0.85) + Side * Sign;
								FVector StartSideFloor;
								FVector EndSideFloor;
								FNavLocation StartSideNav;
								FNavLocation EndSideNav;
								FHitResult SideHit;
								bSidesClear = GetFloor(Pawn, SideStart, StartSideFloor) && GetFloor(Pawn, SideEnd, EndSideFloor)
									&& FMath::Abs(StartSideFloor.Z - Feet.Z) <= 16.0 && FMath::Abs(EndSideFloor.Z - Feet.Z) <= 16.0
									&& Nav->ProjectPointToNavigation(StartSideFloor, StartSideNav, ProjectExtent, Data)
									&& Nav->ProjectPointToNavigation(EndSideFloor, EndSideNav, ProjectExtent, Data)
									&& !Data->Raycast(StartSideNav.Location, EndSideNav.Location, NavHit, Data->GetDefaultQueryFilter())
									&& !Sweep(Pawn, CapsuleCenter(Pawn, StartSideFloor), CapsuleCenter(Pawn, EndSideFloor), SideHit);
								if (!bSidesClear) break;
							}
						}
						if (!bSidesClear) continue;
						Out = {Feet, Direction, Length};
						UE_LOG(LogASClickMovementPIE, Display, TEXT("hold_lane mode=nav feet=%s direction=%s length_cm=%.1f active_tiles=%d"),
							*Feet.ToCompactString(), *Direction.ToCompactString(), Length, ActiveTiles);
						return true;
					}
					if (PhysicalLane.Length == 0.0) PhysicalLane = {Feet, Direction, Length};
				}
			}
		}
		UE_LOG(LogASClickMovementPIE, Display,
			TEXT("hold_lane_search nav=%s building=%d locked=%d active_tiles=%d centers=%d allow_physical=%d floor_starts=%d nav_starts=%d open_physical_lanes=%d length_cm=%.1f"),
			*GetNameSafe(Data), Nav && Nav->IsNavigationBuildInProgress(), Nav && Nav->IsNavigationBuildingLocked(),
			ActiveTiles, Centers.Num(), bAllowPhysicalLane,
			FloorStarts, NavStarts, OpenPhysicalLanes, Length);
		if (bAllowPhysicalLane && PhysicalLane.Length > 0.0)
		{
			Out = PhysicalLane;
			UE_LOG(LogASClickMovementPIE, Display, TEXT("hold_lane mode=physical feet=%s direction=%s length_cm=%.1f"),
				*Out.Feet.ToCompactString(), *Out.Direction.ToCompactString(), Out.Length);
			return true;
		}
		return false;
	}

	AActor* FindWreck(UWorld& World)
	{
		for (TActorIterator<AActor> It(&World); It; ++It)
		{
			if (It->GetFName() == FName(TEXT("BP_Car_C_16"))) return *It;
		}
		return nullptr;
	}

	AActor* SpawnTestWall(UWorld& World, const FMoveFixture& Lane, const FVector& BoxExtent = FVector(22.0, 150.0, 100.0),
		double LateralOffset = 0.0)
	{
		AActor* Wall = World.SpawnActor<AActor>();
		if (!Wall) return nullptr;
		UBoxComponent* Box = NewObject<UBoxComponent>(Wall, TEXT("GroundMoveTestWall"));
		Wall->SetRootComponent(Box);
		Box->SetBoxExtent(BoxExtent);
		Box->SetCollisionProfileName(TEXT("BlockAll"));
		Box->SetCanEverAffectNavigation(false);
		Box->RegisterComponent();
		const FVector Right = FVector::CrossProduct(FVector::UpVector, Lane.Direction);
		Wall->SetActorLocationAndRotation(Lane.Feet + Lane.Direction * 440.0 + Right * LateralOffset
			+ FVector(0.0, 0.0, BoxExtent.Z),
			Lane.Direction.Rotation(), false, nullptr, ETeleportType::TeleportPhysics);
		return Wall;
	}

	bool FindContactDeparture(const AASPlayerCharacter& Pawn, const AActor& Obstacle, FMoveFixture& Out)
	{
		FVector Origin, Extent;
		Obstacle.GetActorBounds(true, Origin, Extent);
		Origin.Z -= Extent.Z;
		const double Radius = Pawn.GetCapsuleComponent()->GetScaledCapsuleRadius();
		for (int32 Angle = 0; Angle < 360; Angle += 22)
		{
			const FVector Outside = FVector::ForwardVector.RotateAngleAxis(Angle, FVector::UpVector);
			const double Reach = FMath::Max(Extent.X, Extent.Y) + Radius + 120.0;
			FVector Floor;
			if (!GetFloor(Pawn, Origin + Outside * Reach, Floor)) continue;

			const FVector From = CapsuleCenter(Pawn, Floor);
			const FVector Into = From - Outside * Reach;
			FHitResult Hit;
			if (!Sweep(Pawn, From, Into, Hit) || Hit.bStartPenetrating || Hit.GetActor() != &Obstacle) continue;

			const FVector Away = Hit.Normal.GetSafeNormal2D();
			if (Away.IsNearlyZero()) continue;
			const FVector Contact = Hit.Location + Away * 0.55;
			FHitResult VerifyContact;
			FHitResult VerifyOpen;
			FVector EndFloor;
			const FVector ContactFeet = Contact - FVector(0.0, 0.0, Pawn.GetCapsuleComponent()->GetScaledCapsuleHalfHeight() + 2.2);
			if (!Sweep(Pawn, Contact, Contact - Away * 5.0, VerifyContact) || VerifyContact.GetActor() != &Obstacle
				|| VerifyContact.Distance > 2.5 || Sweep(Pawn, Contact, Contact + Away * 340.0, VerifyOpen)
				|| !GetFloor(Pawn, ContactFeet + Away * 340.0, EndFloor)
				|| FMath::Abs(ContactFeet.Z - EndFloor.Z) > 20.0)
			{
				continue;
			}
			UE_LOG(LogASClickMovementPIE, Display, TEXT("contact actor=%s component=%s gap_cm=%.2f feet=%s away=%s"),
				*GetNameSafe(&Obstacle), *GetNameSafe(VerifyContact.GetComponent()), VerifyContact.Distance,
				*ContactFeet.ToCompactString(), *Away.ToCompactString());
			Out = {ContactFeet, Away};
			return true;
		}
		return false;
	}

	double ReadGroundSpeed(const UAnimInstance& Anim)
	{
		const FNumericProperty* Speed = FindFProperty<FNumericProperty>(Anim.GetClass(), TEXT("GroundSpeed"));
		return Speed && Speed->IsFloatingPoint() ? Speed->GetFloatingPointPropertyValue(Speed->ContainerPtrToValuePtr<void>(&Anim)) : -1.0;
	}

	class FRunClickMovementPIE : public IAutomationLatentCommand
	{
	public:
		FRunClickMovementPIE(FAutomationTestBase& InTest, bool bInRequireNavLane)
			: Test(InTest), Deadline(FPlatformTime::Seconds() + 180.0), bRequireNavLane(bInRequireNavLane) {}

	private:
		enum class EScenario : uint8 { Hold, Wall, Car };

		bool Update() override
		{
			if (FPlatformTime::Seconds() > Deadline)
			{
				Test.AddError(FString::Printf(TEXT("Click movement PIE timed out in scenario %d"), static_cast<int32>(Scenario)));
				return true;
			}
			UWorld* World = GEditor ? GEditor->PlayWorld.Get() : nullptr;
			auto* Controller = World ? Cast<AASPlayerController>(World->GetFirstPlayerController()) : nullptr;
			auto* Pawn = Controller ? Cast<AASPlayerCharacter>(Controller->GetPawn()) : nullptr;
			if (!Pawn || !Pawn->IsVisualReady() || !FindWreck(*World) || World->GetTimeSeconds() < 2.0) return false;
			UAnimInstance* Anim = Pawn->GetMesh()->GetAnimInstance();
			if (!Anim) return false;
			if (!bInitialized)
			{
				const double WorldSeconds = World->GetTimeSeconds();
				if (WorldSeconds < NextLaneSearch) return false;
				NextLaneSearch = WorldSeconds + 1.5;
				const bool bAllowPhysicalLane = !bRequireNavLane && WorldSeconds >= 9.0;
				if (!FindHoldLane(*Pawn, bRequireNavLane, bAllowPhysicalLane, HoldLane))
				{
					if (bRequireNavLane && !bDrainedNavigation && WorldSeconds >= 6.0)
					{
						TryDrainNavigation(*Pawn);
						NextLaneSearch = WorldSeconds;
						return false;
					}
					if (WorldSeconds < (bRequireNavLane ? 60.0 : 21.0)) return false;
					Test.AddError(TEXT("Could not find an open Ruins2 hold lane after retrying navigation and physical floor sweeps"));
					Scenario = EScenario::Car;
					if (!FindCarFixture(*World, *Pawn)) return true;
					Prepare(*Controller, *Pawn);
					bInitialized = true;
					return false;
				}
				Pawn->GetMesh()->VisibilityBasedAnimTickOption = EVisibilityBasedAnimTickOption::AlwaysTickPoseAndRefreshBones;
				Pawn->GetMesh()->bEnableUpdateRateOptimizations = false;
				const int32 Machine = Anim->GetStateMachineIndex(Locomotion);
				UE_LOG(LogASClickMovementPIE, Display, TEXT("fixture map=%s pawn=%s scale=%.2f anim=%s locomotion_machine=%d"),
					*World->GetMapName(), *Pawn->GetClass()->GetName(), Pawn->GetActorScale3D().X,
					*Anim->GetClass()->GetName(), Machine);
				Test.TestTrue(TEXT("Player animation blueprint supplies the Locomotion machine"), Machine != INDEX_NONE);
				Fixture = HoldLane;
				Prepare(*Controller, *Pawn);
				bInitialized = true;
				return false;
			}

			const double Now = World->GetTimeSeconds();
			if (Now < ReadyAt) return false;
			if (PressedAt < 0.0) PressedAt = Now;
			const double Elapsed = Now - PressedAt;
			const double Progress = FVector::DotProduct(Pawn->GetActorLocation() - StartLocation, Fixture.Direction);
			const double Lead = bRequireNavLane ? 250.0 : 375.0;
			const double AimDistance = Scenario == EScenario::Hold
				? FMath::Clamp(Progress + Lead, Lead, Fixture.Length - 30.0) : 340.0;
			const FVector Target = Fixture.Feet + Fixture.Direction * AimDistance;
			const bool bHeld = Scenario == EScenario::Hold || Elapsed < 0.06;
			if (!Test.TestTrue(TEXT("Enhanced Input test injection accepted"), Controller->SetGroundMoveTestInput(Target, bHeld)))
			{
				return true;
			}
			if (FirstMotion < 0.0 && Progress > 3.0) FirstMotion = Elapsed;
			RecordCurrentMove(*Controller);
			if (Scenario == EScenario::Hold)
			{
				// Continuous input is delivered on a later PIE tick. Measure the moving animation after movement begins.
				const double MotionElapsed = FirstMotion < 0.0 ? -1.0 : Elapsed - FirstMotion;
				if (MotionElapsed >= 0.38)
				{
					++AnimSamples;
					const FName State = Anim->GetCurrentStateName(Anim->GetStateMachineIndex(Locomotion));
					IdleSamples += State == Idle;
					WalkSamples += State == WalkRun;
					const FBoolProperty* ShouldMove = FindFProperty<FBoolProperty>(Anim->GetClass(), TEXT("ShouldMove"));
					ShouldMoveSamples += ShouldMove && ShouldMove->GetPropertyValue_InContainer(Anim);
					MinGroundSpeed = FMath::Min(MinGroundSpeed, ReadGroundSpeed(*Anim));
					MinActualSpeed = FMath::Min(MinActualSpeed, Pawn->GetVelocity().Size2D());
					MinAcceleration = FMath::Min(MinAcceleration, Pawn->GetCharacterMovement()->GetCurrentAcceleration().Size2D());
				}
				const double HoldDuration = bRequireNavLane ? NavReadyHoldSeconds : HoldSeconds;
				if (MotionElapsed < HoldDuration && (FirstMotion >= 0.0 || Elapsed < HoldDuration + 2.0)) return false;

				UE_LOG(LogASClickMovementPIE, Display,
					TEXT("hold seconds=%.3f first_motion_s=%.3f progress_cm=%.1f request_ids=%d nav_request_ids=%d samples=%d idle=%d walk_run=%d should_move=%d min_anim_ground_speed=%.1f min_actual_speed=%.1f min_acceleration=%.1f"),
					MotionElapsed, FirstMotion, Progress, ScenarioRequests.Num(), ScenarioNavRequests.Num(), AnimSamples, IdleSamples, WalkSamples, ShouldMoveSamples,
					MinGroundSpeed, MinActualSpeed, MinAcceleration);
				Test.TestTrue(TEXT("Held move covered distance with multiple accepted retargets"), Progress >= 250.0 && ScenarioRequests.Num() >= 2);
				if (bRequireNavLane)
				{
					Test.TestTrue(TEXT("Held move issued multiple NavMesh path-following requests"), ScenarioNavRequests.Num() >= 2);
				}
				Test.TestTrue(TEXT("Locomotion remains Walk / Run throughout the moving portion of the hold"),
					AnimSamples >= 10 && IdleSamples == 0 && WalkSamples == AnimSamples && ShouldMoveSamples == AnimSamples
					&& MinGroundSpeed > 1.0 && MinActualSpeed > 1.0);
				Scenario = EScenario::Wall;
				AActor* Wall = SpawnTestWall(*World, HoldLane);
				if (!Test.TestTrue(TEXT("Fixture capsule is touching the wall with an open departure direction"),
					Wall && FindContactDeparture(*Pawn, *Wall, Fixture)))
				{
					Scenario = EScenario::Car;
					if (!FindCarFixture(*World, *Pawn)) return true;
				}
			}
			else
			{
				if (Elapsed < 0.65) return false;
				const TCHAR* Label = Scenario == EScenario::Wall ? TEXT("wall") : TEXT("car");
				UE_LOG(LogASClickMovementPIE, Display, TEXT("departure obstacle=%s first_motion_s=%.3f progress_cm=%.1f elapsed=%.3f request_ids=%d nav_request_ids=%d"),
					Label, FirstMotion, Progress, Elapsed, ScenarioRequests.Num(), ScenarioNavRequests.Num());
				Test.TestTrue(FString::Printf(TEXT("Click moves immediately from %s contact"), Label),
					FirstMotion >= 0.0 && FirstMotion <= 0.20 && Progress >= 60.0);
				if (Scenario == EScenario::Car)
				{
					Controller->SetGroundMoveTestInput(Target, false);
					return true;
				}
				Scenario = EScenario::Car;
				if (!FindCarFixture(*World, *Pawn)) return true;
			}
			Prepare(*Controller, *Pawn);
			return false;
		}

		bool FindCarFixture(UWorld& World, const AASPlayerCharacter& Pawn)
		{
			AActor* Car = FindWreck(World);
			return Test.TestTrue(TEXT("Fixture capsule is touching the Ruins2 BP_Car_C_16 wreck with an open departure direction"),
				Car && FindContactDeparture(Pawn, *Car, Fixture));
		}

		void TryDrainNavigation(AASPlayerCharacter& Pawn)
		{
			bDrainedNavigation = true;
			auto* Nav = FNavigationSystem::GetCurrent<UNavigationSystemV1>(Pawn.GetWorld());
			auto* Recast = Nav ? Cast<ARecastNavMesh>(
				Nav->GetNavDataForProps(Pawn.GetNavAgentPropertiesRef(), Pawn.GetNavAgentLocation())) : nullptr;
			if (!Recast) return;
			UE_LOG(LogASClickMovementPIE, Display, TEXT("nav_drain begin building=%d locked=%d active_tiles=%d"),
				Nav->IsNavigationBuildInProgress(), Nav->IsNavigationBuildingLocked(), Recast->GetNumActiveTiles());
			Recast->EnsureBuildCompletion();
			UE_LOG(LogASClickMovementPIE, Display, TEXT("nav_drain end building=%d locked=%d active_tiles=%d"),
				Nav->IsNavigationBuildInProgress(), Nav->IsNavigationBuildingLocked(), Recast->GetNumActiveTiles());
		}

		void RecordCurrentMove(const AASPlayerController& Controller)
		{
			const auto* Following = Controller.FindComponentByClass<UASPlayerGroundPathFollowingComponent>();
			if (!Following) return;
			const FAIRequestID Request = Following->GetCurrentRequestId();
			if (!Request.IsValid()) return;
			ScenarioRequests.Add(Request.GetID());
			const FNavPathSharedPtr Path = Following->GetPath();
			if (Path.IsValid() && Path->GetNavigationDataUsed()) ScenarioNavRequests.Add(Request.GetID());
		}

		void Prepare(AASPlayerController& Controller, AASPlayerCharacter& Pawn)
		{
			Controller.SetGroundMoveTestInput(Fixture.Feet, false);
			Controller.StopMovement();
			Pawn.GetCharacterMovement()->StopMovementImmediately();
			Pawn.SetActorLocation(CapsuleCenter(Pawn, Fixture.Feet), false, nullptr, ETeleportType::TeleportPhysics);
			StartLocation = Pawn.GetActorLocation();
			ReadyAt = Pawn.GetWorld()->GetTimeSeconds() + 0.27;
			PressedAt = -1.0;
			FirstMotion = -1.0;
			ScenarioRequests.Reset();
			ScenarioNavRequests.Reset();
		}

		FAutomationTestBase& Test;
		double Deadline;
		bool bRequireNavLane;
		bool bDrainedNavigation = false;
		bool bInitialized = false;
		EScenario Scenario = EScenario::Hold;
		FMoveFixture HoldLane;
		FMoveFixture Fixture;
		FVector StartLocation = FVector::ZeroVector;
		double ReadyAt = 0.0;
		double NextLaneSearch = 0.0;
		double PressedAt = -1.0;
		double FirstMotion = -1.0;
		TSet<uint32> ScenarioRequests;
		TSet<uint32> ScenarioNavRequests;
		int32 AnimSamples = 0;
		int32 IdleSamples = 0;
		int32 WalkSamples = 0;
		int32 ShouldMoveSamples = 0;
		double MinGroundSpeed = TNumericLimits<double>::Max();
		double MinActualSpeed = TNumericLimits<double>::Max();
		double MinAcceleration = TNumericLimits<double>::Max();
	};

	class FRunSkillApproachPIE : public IAutomationLatentCommand
	{
	public:
		explicit FRunSkillApproachPIE(FAutomationTestBase& InTest) : Test(InTest) {}

	private:
		bool Update() override
		{
			if (GetCurrentRunTime() > 50.0)
			{
				Test.AddError(TEXT("Skill replay timed out preparing the Ruins2 NavMesh and pawn"));
				return true;
			}
			UWorld* World = GEditor ? GEditor->PlayWorld.Get() : nullptr;
			auto* Controller = World ? Cast<AASPlayerController>(World->GetFirstPlayerController()) : nullptr;
			auto* Pawn = Controller ? Cast<AASPlayerCharacter>(Controller->GetPawn()) : nullptr;
			if (!Pawn || !Pawn->IsVisualReady() || World->GetTimeSeconds() < 6.0) return false;
			auto* Following = Controller->FindComponentByClass<UASPlayerGroundPathFollowingComponent>();
			auto* Abilities = Cast<UAbilitySystemComponent>(Pawn->GetAbilitySystemComponent());
			auto* Settings = UASSkillSettingsSubsystem::Get(Controller);
			if (!Test.TestTrue(TEXT("Skill replay has its local settings, ASC and PathFollowing"), Settings && Abilities && Following)) return true;

			const double Now = World->GetTimeSeconds();
			if (!StartTime.IsSet())
			{
				if (Now < NextLaneCheck) return false;
				NextLaneCheck = Now + 0.3;
				if (!SkillClass)
				{
					SkillClass = LoadClass<UASSkillZeroGravity>(nullptr, TEXT(
						"/Game/ApocalypseSurvival/Skills/Blueprints/Jaei/BP_Jaei_ZeroGravity.BP_Jaei_ZeroGravity_C"));
					if (!Test.TestTrue(TEXT("The authored Jaei Zero Gravity ability loads"), SkillClass != nullptr)) return true;
					const auto* Defaults = SkillClass->GetDefaultObject<UASSkillZeroGravity>();
					const UASSkillData* SkillData = Defaults->GetSkillData();
					if (const FASSkillStatsRow* Stats = SkillData ? SkillData->FindStats() : nullptr) CastRange = Stats->MaxCastRange;
					else if (const auto* Range = FindFProperty<FFloatProperty>(SkillClass, TEXT("MaxCastRange")))
						CastRange = Range->GetPropertyValue_InContainer(Defaults);
					if (!Test.TestTrue(TEXT("Zero Gravity has a positive cast range"), CastRange > 0.0)) return true;
				}
				FMoveFixture Lane;
				if (!FindHoldLane(*Pawn, true, false, Lane, 0.0, CastRange + 250.0))
				{
					if (Now >= 10.0 && !bBuiltNavigation)
					{
						if (auto* Nav = FNavigationSystem::GetCurrent<UNavigationSystemV1>(World)) Nav->Build();
						bBuiltNavigation = true;
					}
					return false;
				}
				Controller->StopMovement();
				Pawn->GetCharacterMovement()->StopMovementImmediately();
				Pawn->SetActorLocation(CapsuleCenter(*Pawn, Lane.Feet), false, nullptr, ETeleportType::TeleportPhysics);
				Start = Pawn->GetActorLocation();
				if (!GetFloor(*Pawn, Lane.Feet + Lane.Direction * Lane.Length, Target))
				{
					Test.AddError(TEXT("The selected skill lane has no target floor"));
					return true;
				}
				Settings->SetWalkToCastTestSettings();
				const FGameplayAbilitySpec* Existing = Abilities->FindAbilitySpecFromClass(SkillClass);
				const FGameplayAbilitySpecHandle Handle = Existing ? Existing->Handle : Abilities->GiveAbility(FGameplayAbilitySpec(SkillClass));
				// Supply the shared cursor trace only during confirmation, before Enhanced Input ticks.
				const bool bCursorSet = Controller->SetGroundMoveTestInput(Target, true);
				const bool bActivated = bCursorSet && Abilities->TryActivateAbility(Handle);
				if (bActivated) Abilities->LocalInputConfirm();
				Controller->SetGroundMoveTestInput(Target, false);
				Request = Following->GetCurrentRequestId();
				const bool bApproach = bActivated && Request.IsValid() && Following->GetActiveDebugClickId() == 0;
				UE_LOG(LogASClickMovementPIE, Display,
					TEXT("skill_replay approach ability=%s request=%u range_cm=%.1f initial_distance_cm=%.1f legacy_path=%d"),
					*GetNameSafe(SkillClass), Request.GetID(), CastRange, FVector::Dist2D(Start, Target), bApproach);
				if (!Test.TestTrue(TEXT("Out-of-range cast starts the skill's movement request"), bApproach)) return true;
				StartTime = Now;
				return false;
			}

			const FAIRequestID Current = Following->GetCurrentRequestId();
			if (Current.IsValid() && Current != Request)
			{
				Test.AddError(TEXT("The skill approach request was replaced during the cast"));
				return true;
			}
			for (TActorIterator<AASZeroGravityAreaActor> Area(World); Area; ++Area)
			{
				const double Walked = FVector::Dist2D(Start, Pawn->GetActorLocation());
				const double Remaining = FVector::Dist2D(Pawn->GetActorLocation(), Target);
				const double TargetOffset = FVector::Dist2D(Area->GetActorLocation(), Target);
				UE_LOG(LogASClickMovementPIE, Display,
					TEXT("skill_replay cast request=%u walked_cm=%.1f cast_distance_cm=%.1f target_offset_cm=%.1f"),
					Request.GetID(), Walked, Remaining, TargetOffset);
				Test.TestTrue(TEXT("The player walks into range, then casts on the selected floor"),
					Walked >= 30.0 && Remaining <= CastRange + 10.0 && TargetOffset <= 15.0);
				return true;
			}
			if (Now - StartTime.GetValue() < 7.0) return false;
			Test.AddError(TEXT("Zero Gravity did not cast after the approach"));
			return true;
		}

		FAutomationTestBase& Test;
		TSubclassOf<UASSkillZeroGravity> SkillClass;
		FVector Start = FVector::ZeroVector;
		FVector Target = FVector::ZeroVector;
		double CastRange = 0.0;
		double NextLaneCheck = 0.0;
		TOptional<double> StartTime;
		FAIRequestID Request;
		bool bBuiltNavigation = false;
	};

	class FRunGroundMoveInterruptionPIE : public IAutomationLatentCommand
	{
	public:
		explicit FRunGroundMoveInterruptionPIE(FAutomationTestBase& InTest) : Test(InTest) {}

	private:
		enum class EStage { FindLane, Knockback, HoldAfterKnockback, PressForReplacement, Replace, HoldOnReplacement, FreshPress };

		bool Update() override
		{
			if (GetCurrentRunTime() > 55.0)
			{
				Test.AddError(FString::Printf(TEXT("Ground movement interruption timed out at stage %d"), static_cast<int32>(Stage)));
				return true;
			}
			UWorld* World = GEditor ? GEditor->PlayWorld.Get() : nullptr;
			auto* Controller = World ? Cast<AASPlayerController>(World->GetFirstPlayerController()) : nullptr;
			auto* Pawn = Controller ? Cast<AASPlayerCharacter>(Controller->GetPawn()) : nullptr;
			if (!Pawn || !Pawn->IsVisualReady() || World->GetTimeSeconds() < 6.0) return false;
			auto* Following = Controller->FindComponentByClass<UASPlayerGroundPathFollowingComponent>();
			if (!Test.TestNotNull(TEXT("The interruption replay uses player PathFollowing"), Following)) return true;
			auto& Movement = *Pawn->GetCharacterMovement();
			const double Now = World->GetTimeSeconds();
			if (Now < ReadyAt) return false;

			switch (Stage)
			{
			case EStage::FindLane:
				if (!FindHoldLane(*Pawn, true, false, Lane, 180.0))
				{
					if (!bRebuiltNavigation && Now >= 10.0)
					{
						if (auto* Nav = FNavigationSystem::GetCurrent<UNavigationSystemV1>(World)) Nav->Build();
						bRebuiltNavigation = true;
					}
					ReadyAt = Now + 0.25;
					return false;
				}
				if (auto* Monsters = World->GetSubsystem<UASMassMonsterSubsystem>()) Monsters->DestroyAllManagedMonsters();
				Pawn->SetActorLocation(CapsuleCenter(*Pawn, Lane.Feet), false, nullptr, ETeleportType::TeleportPhysics);
				Movement.StopMovementImmediately();
				Side = FVector::CrossProduct(FVector::UpVector, Lane.Direction);
				Goal = Lane.Feet + Lane.Direction * Lane.Length;
				Controller->SetGroundMoveTestInput(Goal, true);
				Stage = EStage::Knockback;
				return false;
			case EStage::Knockback:
				Request = Following->GetCurrentRequestId();
				if (!Request.IsValid() || Movement.Velocity.Size2D() < 100.0) return false;
				BeforeImpact = Pawn->GetActorLocation();
				{
					FASCombatImpactContext Impact;
					Impact.Preset = EASImpactPreset::Heavy;
					Pawn->ApplyImpactReaction(Impact);
					if (!Test.TestTrue(TEXT("Server charge knockback is applied"),
						Pawn->ApplyChargeKnockback(Side, true))) return true;
				}
				Stage = EStage::HoldAfterKnockback;
				ReadyAt = Now + 0.85;
				return false;
			case EStage::HoldAfterKnockback:
				if (Pawn->IsStaggered() || !Movement.IsMovingOnGround() || Movement.HasRootMotionSources()) return false;
				{
					const double ForcedDistance = FVector::DotProduct(Pawn->GetActorLocation() - BeforeImpact, Side);
					const bool bRequestCleared = !Following->GetCurrentRequestId().IsValid();
					UE_LOG(LogASClickMovementPIE, Display, TEXT("interruption_replay knockback old_request=%u forced_cm=%.1f held_idle=%d"),
						Request.GetID(), ForcedDistance, bRequestCleared);
					Test.TestTrue(TEXT("Forced motion ran and the previous held click stayed stopped"),
						ForcedDistance >= 80.0 && bRequestCleared && Movement.Velocity.Size2D() < 5.0);
				}
				Controller->SetGroundMoveTestInput(Goal, false);
				Stage = EStage::PressForReplacement;
				ReadyAt = Now + 0.14;
				return false;
			case EStage::PressForReplacement:
				Pawn->SetActorLocation(CapsuleCenter(*Pawn, Lane.Feet), false, nullptr, ETeleportType::TeleportPhysics);
				Movement.StopMovementImmediately();
				Controller->SetGroundMoveTestInput(Goal, true);
				Stage = EStage::Replace;
				return false;
			case EStage::Replace:
				Request = Following->GetCurrentRequestId();
				if (!Request.IsValid() || Movement.Velocity.Size2D() < 100.0) return false;
				{
					// A genuine possession change also exercises the replacement movement cache.
					FActorSpawnParameters Params;
					Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
					const FVector NewCenter = CapsuleCenter(*Pawn, Lane.Feet + Lane.Direction * 240.0);
					auto* Next = World->SpawnActor<AASPlayerCharacter>(Pawn->GetClass(), NewCenter, Pawn->GetActorRotation(), Params);
					if (!Test.TestNotNull(TEXT("The replacement Pawn spawned"), Next)) return true;
					Controller->Possess(Next);
					if (!Test.TestTrue(TEXT("Possession changes to the new Pawn"), Controller->GetPawn() == Next)) return true;
					Pawn->Destroy();
				}
				Stage = EStage::HoldOnReplacement;
				ReadyAt = Now + 0.45;
				return false;
			case EStage::HoldOnReplacement:
				Test.TestTrue(TEXT("The old held move did not follow to the replacement Pawn"),
					!Following->GetCurrentRequestId().IsValid() && Movement.Velocity.Size2D() < 5.0);
				Controller->SetGroundMoveTestInput(Goal, false);
				Stage = EStage::FreshPress;
				ReadyAt = Now + 0.14;
				return false;
			case EStage::FreshPress:
				if (!bFreshPressed)
				{
					Controller->SetGroundMoveTestInput(Goal, true);
					FreshStart = Pawn->GetActorLocation();
					bFreshPressed = true;
					ReadyAt = Now + 0.24;
					return false;
				}
				break;
			}
			const FAIRequestID FreshRequest = Following->GetCurrentRequestId();
			const double FreshDistance = FVector::Dist2D(FreshStart, Pawn->GetActorLocation());
			Controller->SetGroundMoveTestInput(Goal, false);
			UE_LOG(LogASClickMovementPIE, Display,
				TEXT("interruption_replay replacement old_request=%u fresh_request=%u moved_cm=%.1f"),
				Request.GetID(), FreshRequest.GetID(), FreshDistance);
			Test.TestTrue(TEXT("A new click moves the replacement through its own request"),
				FreshRequest.IsValid() && FreshRequest != Request && FreshDistance >= 3.0);
			return true;
		}

		FAutomationTestBase& Test;
		EStage Stage = EStage::FindLane;
		FMoveFixture Lane;
		FVector Side = FVector::ZeroVector;
		FVector Goal = FVector::ZeroVector;
		FVector BeforeImpact = FVector::ZeroVector;
		FVector FreshStart = FVector::ZeroVector;
		FAIRequestID Request;
		double ReadyAt = 0.0;
		bool bRebuiltNavigation = false;
		bool bFreshPressed = false;
	};

	struct FGroundClickRepro
	{
		int32 LogClick;
		FVector StartFloor;
		FVector CollisionProbe;
		FVector Cursor;
		FVector ReferenceNavGoal;
		double MaxGoalCorrection = 0.0;
		bool bExpectWreckBlock = true;
		const TCHAR* ExpectedRoomFloor = nullptr;
		const TCHAR* ExpectedBlocker = nullptr;
		bool bExpectColdDetour = false;
		const TCHAR* ExpectedRoomBuilding = TEXT("BP_BuildingFlat1_Modular1_C_4");
	};

	// Ruins2 coordinates from the player's click 215 and 227 PIE log entries.
	const FGroundClickRepro CarClickRepros[] =
	{
		{215, FVector(458.32, -6309.24, 0.0), FVector(513.0, -6365.0, 10.0),
			FVector(509.43, -6969.37, 0.0), FVector(509.43, -6969.37, 10.0)},
		{227, FVector(435.46, -6862.58, 0.0), FVector(361.0, -6859.0, 10.0),
			FVector(162.69, -6473.57, 0.0), FVector(162.69, -6473.57, 10.0)},
	};

	// The first click previously ended before the wreck; clicks 55–58 had the same start and ground target.
	const FGroundClickRepro CarFarSideClickRepros[] =
	{
		{48, FVector(568.29, -6568.57, 0.0), FVector(244.92, -6552.75, 0.0),
			FVector(244.92, -6552.75, 0.0), FVector(218.01, -6548.90, 10.0), 35.0},
		{55, FVector(538.75, -6555.90, 0.0), FVector(266.48, -6562.29, 0.0),
			FVector(266.48, -6562.29, 0.0), FVector(217.11, -6555.24, 10.0), 58.0},
	};

	const FGroundClickRepro OutdoorColdRepro{
		193, FVector(1267.94, -6785.88, 0.0), FVector(2218.86, -6907.01, 0.0),
		FVector(2218.86, -6907.01, 0.0), FVector::ZeroVector, 58.0, false, nullptr, TEXT("StaticMeshActor_2301")
	};

	const FGroundClickRepro CarBeforeNavigationClickRepros[] =
	{
		// Click 47 in the same PIE log as clicks 48 and 55 was already a valid standing point across the wreck.
		{47, FVector(214.60, -6566.96, 0.0), FVector(568.13, -6569.86, 0.0),
			FVector(568.13, -6569.86, 0.0), FVector::ZeroVector, 2.0},
		CarFarSideClickRepros[0],
		CarFarSideClickRepros[1],
		OutdoorColdRepro,
	};

	// The low wall blocked the straight route from this Ruins2 pose to the logged walkable floor.
	const FGroundClickRepro WallBeforeNavigationClickRepros[] =
	{
		{154, FVector(1048.98, -4417.83, 0.0), FVector(817.47, -5119.81, 0.0),
			FVector(817.47, -5119.81, 0.0), FVector(817.47, -5119.81, 2.15),
			0.0, false, nullptr, TEXT("StaticMeshActor_1272"), true},
	};

	// Ruins2 clicks recorded in modular buildings, including outdoor approaches to corrected indoor goals.
	constexpr const TCHAR* CorrectedRoomBuilding = TEXT("BP_BuildingFlat1_Modular1_C_7");
	const FGroundClickRepro C7ExteriorRoomClick{
		217, FVector(-841.54, -2163.11, 0.0), FVector(-893.95, -2210.27, 0.0),
		FVector(-1292.29, -2202.69, 0.0), FVector(-1295.43, -2223.75, 10.0), 50.0, false, nullptr, CorrectedRoomBuilding
	};
	const FGroundClickRepro C7RoomExitClick{
		256, FVector(-1824.24, -1833.26, 9.75), FVector(-1416.93, -2227.15, 0.0),
		FVector(-1416.93, -2227.15, 0.0), FVector(-1416.93, -2227.15, 10.0), 0.0, false,
		TEXT("StaticMeshComponent0"), nullptr, false, TEXT("StaticMeshActor_0")
	};
	const FGroundClickRepro NetworkRoomClickRepros[] = {C7ExteriorRoomClick, C7RoomExitClick};
	const FGroundClickRepro RoomClickRepros[] =
	{
		{222, FVector(-1279.10, -7622.39, 9.75), FVector(-1285.95, -7949.75, 9.75),
			FVector(-1285.95, -7949.75, 9.75), FVector(-1285.95, -7949.75, 10.0), 0.0, false, TEXT("StaticMesh56")},
		{224, FVector(-1377.57, -7978.15, 9.75), FVector(-1173.41, -7416.08, 9.75),
			FVector(-1173.41, -7416.08, 9.75), FVector(-1173.41, -7416.08, 10.0), 0.0, false, TEXT("StaticMesh")},
		{249, FVector(-732.02, -9169.69, 0.0), FVector(-1291.59, -7969.56, 9.75),
			FVector(-1291.59, -7969.56, 9.75), FVector(-1291.59, -7969.56, 10.0), 0.0, false, TEXT("StaticMesh56")},
		// Recast returned complete paths to these nearby goals, but the first leg hit the exterior wall.
		{304, FVector(-995.0, -2219.33, 0.0), FVector(-1610.98, -1014.02, 9.75),
			FVector(-1610.98, -1014.02, 9.75), FVector(-1565.24, -1081.95, 10.0), 150.0, false,
			TEXT("StaticMesh51"), CorrectedRoomBuilding, false, CorrectedRoomBuilding},
		{305, FVector(-995.0, -2219.33, 0.0), FVector(-1591.72, -1026.37, 9.75),
			FVector(-1591.72, -1026.37, 9.75), FVector(-1548.76, -1085.14, 10.0), 150.0, false,
			TEXT("StaticMesh51"), CorrectedRoomBuilding, false, CorrectedRoomBuilding},
		// Advancing past the 2.9 cm departure waypoint aimed directly into the exterior door jamb.
		C7ExteriorRoomClick,
		// The C7 route exits through the doorway and continues along the exterior wall.
		C7RoomExitClick,
	};

	UWorld* FindNetworkPIEWorld(ENetMode ExpectedNetMode)
	{
		for (const FWorldContext& Context : GEngine->GetWorldContexts())
		{
			UWorld* World = Context.World();
			if (World && Context.WorldType == EWorldType::PIE && World->GetNetMode() == ExpectedNetMode)
			{
				return World;
			}
		}
		return nullptr;
	}

	class FStartNetworkClickPIE : public IAutomationLatentCommand
	{
		bool Update() override
		{
			auto* Settings = DuplicateObject(GetDefault<ULevelEditorPlaySettings>(), GetTransientPackage());
			Settings->SetPlayNetMode(EPlayNetMode::PIE_ListenServer);
			Settings->SetRunUnderOneProcess(true);
			Settings->SetPlayNumberOfClients(2);
			Settings->bLaunchSeparateServer = false;
			FRequestPlaySessionParams Params;
			Params.EditorPlaySettings = Settings;
			Params.bAllowOnlineSubsystem = false;
			// The native lobby establishes the connection without the Blueprint's viewport widget.
			// Seamless travel still loads the authored Ruins2 gameplay mode and controllers.
			Params.GameModeOverride = AASLobbyGameMode::StaticClass();
			GEditor->RequestPlaySession(Params);
			return true;
		}
	};

	class FTravelNetworkClickPIE : public IAutomationLatentCommand
	{
	public:
		explicit FTravelNetworkClickPIE(FAutomationTestBase& InTest) : Test(InTest) {}

	private:
		bool Update() override
		{
			if (GetCurrentRunTime() > 90.0)
			{
				Test.AddError(TEXT("The two network PIE players did not connect and travel from the lobby to Ruins2."));
				return true;
			}

			UWorld* ListenWorld = FindNetworkPIEWorld(NM_ListenServer);
			UWorld* ClientWorld = FindNetworkPIEWorld(NM_Client);
			if (!ListenWorld || !ClientWorld || !ClientWorld->GetFirstPlayerController()) return false;
			if (bTravelRequested)
			{
				return ListenWorld->GetMapName().EndsWith(TEXT("Map_Ruins2"))
					&& ClientWorld->GetMapName().EndsWith(TEXT("Map_Ruins2"));
			}

			auto* Lobby = ListenWorld->GetAuthGameMode<AASLobbyGameMode>();
			if (!Lobby || Lobby->GetNumPlayers() != 2) return false;
			TArray<AASPlayerState*> Players;
			for (FConstPlayerControllerIterator It = ListenWorld->GetPlayerControllerIterator(); It; ++It)
			{
				if (const APlayerController* Controller = It->Get())
				{
					if (auto* Player = Controller->GetPlayerState<AASPlayerState>()) Players.Add(Player);
				}
			}
			if (Players.Num() != 2) return false;
			const auto* Jaei = LoadObject<UASCharacterDefinition>(nullptr,
				TEXT("/Game/ApocalypseSurvival/Data/Player/Characters/DA_Character_Jaei.DA_Character_Jaei"));
			if (!Test.TestNotNull(TEXT("The original replay's Jaei character definition is available"), Jaei)) return true;
			for (AASPlayerState* Player : Players)
			{
				Player->SetCharacterDefinition(Jaei);
				Player->MarkCharacterSelectionReceived();
			}
			// Gameplay rejects fresh joins. Preserve the real connection through seamless travel from the lobby.
			bTravelRequested = ListenWorld->ServerTravel(FString(RuinsMap) + TEXT("?listen"), true);
			UE_LOG(LogASClickMovementPIE, Display, TEXT("network_replay seamless_travel players=%d requested=%d"),
				Players.Num(), bTravelRequested);
			return !Test.TestTrue(TEXT("Connected lobby players begin seamless travel to Ruins2"), bTravelRequested);
		}

		FAutomationTestBase& Test;
		bool bTravelRequested = false;
	};

	class FConfigureGroundClickNetworkImpairment : public IAutomationLatentCommand
	{
	public:
		explicit FConfigureGroundClickNetworkImpairment(FAutomationTestBase& InTest) : Test(InTest) {}

	private:
		bool Update() override
		{
#if DO_ENABLE_NET_TEST
			UWorld* Host = FindNetworkPIEWorld(NM_ListenServer);
			UWorld* Client = FindNetworkPIEWorld(NM_Client);
			UNetDriver* HostDriver = Host ? Host->GetNetDriver() : nullptr;
			UNetDriver* ClientDriver = Client ? Client->GetNetDriver() : nullptr;
			if (!HostDriver || !ClientDriver || !ClientDriver->ServerConnection)
			{
				if (GetCurrentRunTime() < 5.0) return false;
				Test.AddError(TEXT("Ruins2 PIE network drivers were not ready for packet emulation."));
				return true;
			}
			FPacketSimulationSettings Settings;
			Settings.PktLag = 80;
			Settings.PktLoss = 5;
			HostDriver->SetPacketSimulationSettings(Settings);
			ClientDriver->SetPacketSimulationSettings(Settings);
			Test.TestTrue(TEXT("Both PIE drivers use the requested outgoing lag and loss"),
				HostDriver->PacketSimulationSettings.PktLag == Settings.PktLag
				&& HostDriver->PacketSimulationSettings.PktLoss == Settings.PktLoss
				&& ClientDriver->PacketSimulationSettings.PktLag == Settings.PktLag
				&& ClientDriver->PacketSimulationSettings.PktLoss == Settings.PktLoss);
			UE_LOG(LogASClickMovementPIE, Display,
				TEXT("network_replay emulation host=%s client=%s one_way_ms=%d outgoing_loss_pct=%d"),
				*GetNameSafe(HostDriver), *GetNameSafe(ClientDriver), Settings.PktLag, Settings.PktLoss);
#else
			Test.AddError(TEXT("This Unreal Editor build does not support packet emulation."));
#endif
			return true;
		}

		FAutomationTestBase& Test;
	};

	class FRunGroundClickReplayPIE : public IAutomationLatentCommand
	{
	public:
		FRunGroundClickReplayPIE(FAutomationTestBase& InTest, TConstArrayView<FGroundClickRepro> InReplays,
			bool bInRequireColdNavigation = false, ENetMode InNetMode = NM_Standalone, bool bInReproduceHostHandoff = false)
			: Test(InTest), Replays(InReplays), Deadline(FPlatformTime::Seconds() + 180.0),
			bRequireColdNavigation(bInRequireColdNavigation), NetMode(InNetMode), bReproduceHostHandoff(bInReproduceHostHandoff) {}
		~FRunGroundClickReplayPIE() override
		{
			UnbindCompletion();
			if (PreviousCorrectionLogging.IsSet())
			{
				IConsoleManager::Get().FindConsoleVariable(TEXT("p.NetShowCorrections"))->Set(PreviousCorrectionLogging.GetValue(), ECVF_SetByConsole);
			}
			if (UNavigationSystemV1* Nav = OwnedColdNavigationLock.Get())
			{
				Nav->RemoveNavigationBuildLock(ENavigationBuildLock::Custom, UNavigationSystemV1::ELockRemovalRebuildAction::NoRebuild);
			}
		}

		static AASPlayerCharacter* FindAuthorityPawn(const AASPlayerController& Controller, AASPlayerCharacter& Pawn)
		{
			if (Pawn.HasAuthority()) return &Pawn;
			const APlayerState* PlayerState = Controller.GetPlayerState<APlayerState>();
			UWorld* ListenWorld = FindNetworkPIEWorld(NM_ListenServer);
			if (!PlayerState || !ListenWorld) return nullptr;
			for (TActorIterator<AASPlayerController> It(ListenWorld); It; ++It)
			{
				const APlayerState* ServerState = It->GetPlayerState<APlayerState>();
				if (!It->IsLocalController() && ServerState && ServerState->GetPlayerId() == PlayerState->GetPlayerId())
				{
					return Cast<AASPlayerCharacter>(It->GetPawn());
				}
			}
			return nullptr;
		}

		static void PlacePawn(AASPlayerCharacter& Pawn, const FVector& Location)
		{
			Pawn.GetCharacterMovement()->StopMovementImmediately();
			Pawn.SetActorLocation(Location, false, nullptr, ETeleportType::TeleportPhysics);
		}

	private:
		static const AASPlayerCharacter* FindHostProxy(UWorld& ClientWorld, const AASPlayerCharacter& Host)
		{
			const APlayerState* HostState = Host.GetPlayerState();
			if (!HostState) return nullptr;
			for (TActorIterator<AASPlayerCharacter> It(&ClientWorld); It; ++It)
			{
				const APlayerState* State = It->GetPlayerState();
				if (It->GetLocalRole() == ROLE_SimulatedProxy && State && State->GetPlayerId() == HostState->GetPlayerId())
				{
					return *It;
				}
			}
			return nullptr;
		}

		static const AASPlayerCharacter* GetLocalPlayer(UWorld* World)
		{
			const APlayerController* Controller = World ? World->GetFirstPlayerController() : nullptr;
			return Controller && Controller->IsLocalController() ? Cast<AASPlayerCharacter>(Controller->GetPawn()) : nullptr;
		}

		static bool ReadReplicatedHostGoal(const AASPlayerCharacter& Host, const FVector& Cursor, FHitResult& FloorHit)
		{
			UWorld* ClientWorld = FindNetworkPIEWorld(NM_Client);
			const AASPlayerCharacter* Client = GetLocalPlayer(ClientWorld);
			const AASPlayerCharacter* HostProxy = Client ? FindHostProxy(*ClientWorld, Host) : nullptr;
			FVector Feet;
			return HostProxy && !GetFloor(*Client, Cursor, Feet, &FloorHit)
				&& FloorHit.GetComponent() == HostProxy->GetCapsuleComponent();
		}

		bool Update() override
		{
			if (FPlatformTime::Seconds() > Deadline)
			{
				Test.AddError(TEXT("Ruins2 ground click replay timed out waiting for PIE"));
				return true;
			}
			UWorld* World = NetMode == NM_Standalone ? GEditor->PlayWorld.Get() : FindNetworkPIEWorld(NetMode);
			if (World && bRequireColdNavigation && !PrepareColdNavigation(*World)) return true;
			auto* Controller = World ? Cast<AASPlayerController>(World->GetFirstPlayerController()) : nullptr;
			auto* Pawn = Controller ? Cast<AASPlayerCharacter>(Controller->GetPawn()) : nullptr;
			auto* AuthorityPawn = Pawn ? FindAuthorityPawn(*Controller, *Pawn) : nullptr;
			const FGroundClickRepro& Repro = Replays[CaseIndex];
			const bool bMeasureDoorwayMotion = Repro.LogClick == C7ExteriorRoomClick.LogClick || Repro.LogClick == C7RoomExitClick.LogClick;
			AActor* Wreck = World && Repro.bExpectWreckBlock ? FindWreck(*World) : nullptr;
			if (!Pawn || !Pawn->IsVisualReady() || !AuthorityPawn || !AuthorityPawn->IsVisualReady()
				|| (Repro.bExpectWreckBlock && !Wreck)
				|| World->GetTimeSeconds() < (bRequireColdNavigation ? 2.0 : 6.0)) return false;
			auto* Following = Controller->FindComponentByClass<UASPlayerGroundPathFollowingComponent>();
			if (!Test.TestNotNull(TEXT("Player ground path following component exists"), Following)) return true;
			const double Now = World->GetTimeSeconds();
			const TCHAR* LogPrefix = NetMode == NM_Client ? TEXT("remote_client_replay")
				: NetMode == NM_ListenServer ? TEXT("listen_host_replay")
				: Repro.bExpectColdDetour ? TEXT("wall_replay")
				: Repro.ExpectedRoomFloor || bMeasureDoorwayMotion ? TEXT("room_replay") : TEXT("car_replay");

			if (ReadyAt < 0.0)
			{
				if (NetMode == NM_Client)
				{
					// The preceding listen-host replay used the same goal. Wait for its restore to reach this world.
					if (HostHandoffStartedAt < 0.0) HostHandoffStartedAt = Now;
					const AASPlayerCharacter* Host = GetLocalPlayer(FindNetworkPIEWorld(NM_ListenServer));
					const AASPlayerCharacter* Proxy = Host ? FindHostProxy(*World, *Host) : nullptr;
					const bool bHostRestored = Proxy && FVector::DistSquared2D(Proxy->GetActorLocation(), Host->GetActorLocation()) <= FMath::Square(5.0);
					if (!bHostRestored && Now - HostHandoffStartedAt < 3.0) return false;
					UE_LOG(LogASClickMovementPIE, Display, TEXT("%s host_handoff click=%d settled=%d wait_s=%.3f authority=%s proxy=%s"),
						LogPrefix, Repro.LogClick, bHostRestored, Now - HostHandoffStartedAt,
						Host ? *Host->GetActorLocation().ToCompactString() : TEXT("missing"),
						Proxy ? *Proxy->GetActorLocation().ToCompactString() : TEXT("missing"));
					if (!Test.TestTrue(TEXT("The listen host's restored position reaches its simulated proxy before the remote replay"), bHostRestored))
					{
						return AdvanceCase();
					}
				}
				if (!bRequireColdNavigation && Now < NextNavProbeAt) return false;
				FVector StartFloor = Repro.StartFloor;
				if (Repro.ExpectedRoomFloor && !Test.TestTrue(FString::Printf(TEXT("Click %d start has its logged walkable floor"), Repro.LogClick),
					GetFloor(*Pawn, Repro.StartFloor, StartFloor) && FMath::Abs(StartFloor.Z - Repro.StartFloor.Z) <= 2.0))
				{
					return AdvanceCase();
				}
				if (bRequireColdNavigation)
				{
					RemoveLocalNavigation(*Pawn, Repro);
				}
				else
				{
					NextNavProbeAt = Now + 0.25;
					auto* Nav = FNavigationSystem::GetCurrent<UNavigationSystemV1>(World);
					const ANavigationData* Data = Nav ? Nav->GetNavDataForProps(Pawn->GetNavAgentPropertiesRef(), StartFloor) : nullptr;
					const FVector LoggedFeet = StartFloor + FVector(0.0, 0.0, 2.15);
					if (!FindReplayPath(*Controller, *Pawn, Nav, Data, LoggedFeet, Repro).IsValid() && Now < 32.0)
					{
						if (Nav && !bRebuiltNavigation && Now >= 10.0)
						{
							bRebuiltNavigation = true;
							Nav->Build();
						}
						return false;
					}
				}
				Controller->SetGroundMoveTestInput(Repro.Cursor, false);
				Controller->StopMovement();
				OriginalPawnLocation = Pawn->GetActorLocation();
				OriginalAuthorityLocation = AuthorityPawn->GetActorLocation();
				if (AuthorityPawn != Pawn)
				{
					PlacePawn(*AuthorityPawn, CapsuleCenter(*AuthorityPawn, StartFloor));
				}
				PlacePawn(*Pawn, CapsuleCenter(*Pawn, StartFloor));
				ReadyAt = Now + 0.27;
				return false;
			}
			if (Now < ReadyAt) return false;
			if (PressedAt < 0.0)
			{
				if (!VerifyFixture(*Controller, *Pawn, Wreck, Repro, LogPrefix)) return AdvanceCase();
				if (bMeasureDoorwayMotion)
				{
					USkeletalMeshComponent& Mesh = *Pawn->GetMesh();
					Mesh.VisibilityBasedAnimTickOption = EVisibilityBasedAnimTickOption::AlwaysTickPoseAndRefreshBones;
					Mesh.bEnableUpdateRateOptimizations = false;
					const UAnimInstance* Anim = Mesh.GetAnimInstance();
					Test.TestTrue(TEXT("Room replay uses the player's Locomotion state machine"),
						Anim && Anim->GetStateMachineIndex(Locomotion) != INDEX_NONE);
				}
				if (NetMode != NM_Standalone)
				{
					const ENetRole ExpectedRole = NetMode == NM_Client ? ROLE_AutonomousProxy : ROLE_Authority;
					const bool bCorrectRoles = Controller->IsLocalController() && Pawn->GetLocalRole() == ExpectedRole
						&& AuthorityPawn->GetWorld()->GetNetMode() == NM_ListenServer && AuthorityPawn->HasAuthority()
						&& (NetMode == NM_Client ? AuthorityPawn != Pawn : AuthorityPawn == Pawn);
					UE_LOG(LogASClickMovementPIE, Display,
						TEXT("%s roles click=%d pawn=%s role=%d authority_pawn=%s authority_role=%d authority_start=%s"),
						LogPrefix, Repro.LogClick, *GetNameSafe(Pawn), static_cast<int32>(Pawn->GetLocalRole()),
						*GetNameSafe(AuthorityPawn), static_cast<int32>(AuthorityPawn->GetLocalRole()),
						*AuthorityPawn->GetActorLocation().ToCompactString());
					if (!Test.TestTrue(FString::Printf(TEXT("%s uses its expected roles and authority replica"), LogPrefix),
						bCorrectRoles && FVector::DistSquared2D(AuthorityPawn->GetActorLocation(), Repro.StartFloor) <= FMath::Square(2.0)))
					{
						return AdvanceCase();
					}
				}
				CompletionSource = Following;
				CompletionHandle = Following->OnRequestFinished.AddLambda([this](FAIRequestID Request, const FPathFollowingResult& Result)
				{
					CompletedRequests.Add(Request.GetID(), Result);
					bCompletedAfterRelease = bReleased;
				});
				StartLocation = Pawn->GetActorLocation();
				PressedAt = Now;
				if (NetMode == NM_Client && !PreviousCorrectionLogging.IsSet())
				{
					if (IConsoleVariable* NetCorrections = IConsoleManager::Get().FindConsoleVariable(TEXT("p.NetShowCorrections")))
					{
						PreviousCorrectionLogging = NetCorrections->GetInt();
						NetCorrections->Set(1, ECVF_SetByConsole);
						UE_LOG(LogASClickMovementPIE, Display, TEXT("remote_client_replay correction_window_started click=%d"), Repro.LogClick);
					}
				}
			}
			const double Elapsed = Now - PressedAt;
			const bool bPressed = Elapsed < 0.06;
			if (!bReleased && !Controller->SetGroundMoveTestInput(Repro.Cursor, bPressed))
			{
				Test.AddError(TEXT("Enhanced Input rejected the Ruins2 ground click replay"));
				return true;
			}
			bReleased = !bPressed;
			if (bTerminalPoseTickPaused)
			{
				Pawn->GetCharacterMovement()->SetComponentTickEnabled(true);
				bTerminalPoseTickPaused = false;
			}
			const FVector Location = Pawn->GetActorLocation();
			const double Displacement = FVector::Dist2D(StartLocation, Location);
			if (FirstMotion < 0.0 && Displacement >= 3.0) FirstMotion = Elapsed;
			const FAIRequestID Request = Following->GetCurrentRequestId();
			if (bMeasureDoorwayMotion && Request.IsValid())
			{
				SampleRoomMotion(*Pawn, *Following, LogPrefix, Repro.LogClick, Elapsed, bAcceptedGoal);
			}
			if (bMeasureDoorwayMotion && bAcceptedGoal && Request.IsValid() && FirstMotion >= 0.0 && Elapsed - FirstMotion >= 0.20
				&& FVector::DistSquared2D(Location, GoalFloor) > FMath::Square(75.0))
			{
				const FVector Velocity = Pawn->GetVelocity();
				const double Speed = Velocity.Size2D();
				const FVector PathDirection = Following->GetCurrentDirection().GetSafeNormal2D();
				const double ForwardSpeed = FVector::DotProduct(Velocity, PathDirection);
				LowestDoorwaySpeed = FMath::Min(LowestDoorwaySpeed, Speed);
				FastestDoorwayForwardSpeed = FMath::Max(FastestDoorwayForwardSpeed, ForwardSpeed);
				++DoorwaySamples;
				DoorwaySlowSamples += Speed < 60.0;
				DoorwayNearStopSamples += Speed <= 10.0;
				if (PreviousDoorwayLocation.IsSet())
				{
					const double ForwardStep = FVector::DotProduct(Location - *PreviousDoorwayLocation, PreviousDoorwayDirection);
					DoorwayForwardDistance += FMath::Max(0.0, ForwardStep);
					DoorwayReverseSamples += ForwardStep < -1.0;
				}
				PreviousDoorwayLocation = Location;
				PreviousDoorwayDirection = PathDirection;
				const FVector AccelerationDirection = Pawn->GetCharacterMovement()->GetCurrentAcceleration().GetSafeNormal2D();
				const FVector ProbeDirection = AccelerationDirection.IsNearlyZero() ? PathDirection : AccelerationDirection;
				FHitResult ProbeHit;
				// The capsule probe gives context for slow samples. The corresponding physical_hit logs report actual contacts.
				const bool bWorldProbeBlocked = !ProbeDirection.IsNearlyZero()
					&& Sweep(*Pawn, Location, Location + ProbeDirection * 16.0, ProbeHit)
					&& ProbeHit.GetComponent() && ProbeHit.GetComponent()->GetCollisionObjectType() != ECC_Pawn
					&& !Pawn->GetCharacterMovement()->IsWalkable(ProbeHit);
				DoorwayBlockedProbeSamples += bWorldProbeBlocked;
				DoorwayBlockedNearStopSamples += bWorldProbeBlocked && Speed <= 10.0;
			}
			else if (bMeasureDoorwayMotion)
			{
				PreviousDoorwayLocation.Reset();
			}
			if (Request.IsValid() && !Requests.Contains(Request.GetID()))
			{
				Requests.Add(Request.GetID());
				const FNavPathSharedPtr Path = Following->GetPath();
				const ANavigationData* Data = Path.IsValid() ? Path->GetNavigationDataUsed() : nullptr;
				const int32 PointCount = Path.IsValid() ? Path->GetPathPoints().Num() : 0;
				const FVector FirstPathPoint = PointCount >= 2 ? Path->GetPathPoints()[1].Location : FVector::ZeroVector;
				const FVector PathEnd = Path.IsValid() ? Path->GetEndLocation() : FVector::ZeroVector;
				const bool bExpectedPathMode = bRequireColdNavigation
					? !Data && PointCount >= ((Repro.bExpectWreckBlock || Repro.bExpectColdDetour) ? 3 : 2)
					: Data && Data == ReplayNavData.Get();
				bAcceptedGoal = bExpectedPathMode && Path.IsValid() && Path->IsValid() && !Path->IsPartial()
					&& VerifyAcceptedGoal(*Pawn, Wreck, Repro, PathEnd);
				UE_LOG(LogASClickMovementPIE, Display, TEXT("%s request click=%d request=%u mode=%s points=%d nav=%s first_leg=%s goal=%s goal_offset_cm=%.1f valid_goal=%d"),
					LogPrefix, Repro.LogClick, Request.GetID(), Data ? TEXT("nav") : TEXT("direct"),
					PointCount, *GetNameSafe(Data), *FirstPathPoint.ToCompactString(), *PathEnd.ToCompactString(),
					FVector::Dist2D(PathEnd, Repro.Cursor), bAcceptedGoal);
				if (bMeasureDoorwayMotion)
				{
					UE_LOG(LogASClickMovementPIE, Display, TEXT("%s room_motion_request click=%d request=%u debug_click=%u"),
						LogPrefix, Repro.LogClick, Request.GetID(), Following->GetActiveDebugClickId());
				}
			}
			if (Repro.LogClick == 48 && bReleased && bAcceptedGoal && Request.IsValid() && !bReplayedTerminalPose
				&& !bRequireColdNavigation && FVector::DistSquared2D(Pawn->GetActorLocation(), GoalFloor) <= FMath::Square(22.0)
				&& FParse::Param(FCommandLine::Get(), TEXT("ASReplayCarTerminalPose")))
			{
				// Replay the logged stop in the active final segment without replacing the request.
				const FVector TerminalFloor(217.76, -6554.81, 0.0);
				Pawn->ConsumeMovementInputVector();
				Pawn->GetCharacterMovement()->Velocity = FVector::ZeroVector;
				Pawn->SetActorLocation(CapsuleCenter(*Pawn, TerminalFloor), false, nullptr, ETeleportType::TeleportPhysics);
				// Keep residual input from shifting the capsule before the next arrival evaluation.
				Pawn->GetCharacterMovement()->SetComponentTickEnabled(false);
				bTerminalPoseTickPaused = true;
				bReplayedTerminalPose = true;
				UE_LOG(LogASClickMovementPIE, Display, TEXT("car_terminal_pose click=%d request=%u feet=%s"),
					Repro.LogClick, Request.GetID(), *Pawn->GetCharacterMovement()->GetFeetLocation().ToCompactString());
				return false;
			}
			if ((Request.IsValid() || CompletedRequests.IsEmpty()) && Elapsed < (Repro.ExpectedRoomFloor ? 8.0 : 4.5)) return false;
			const double RemainingToGoal = FVector::Dist2D(Pawn->GetActorLocation(), GoalFloor);
			const double RemainingToClick = FVector::Dist2D(Pawn->GetActorLocation(), Repro.Cursor);
			const FPathFollowingResult* Completion = Requests.Num() == 1 ? CompletedRequests.Find(*Requests.CreateConstIterator()) : nullptr;
			const bool bSuccess = Completion && Completion->Code == EPathFollowingResult::Success && Completion->IsSuccess();
			const bool bSameSurface = FinishedOnGoalSurface(*Pawn);
			if (bSuccess && bReproduceHostHandoff)
			{
				// Reproduce the prior bad floor sample using the real replicated arrival pose.
				FHitResult ReplicatedFloor;
				const bool bHostCapsuleHit = ReadReplicatedHostGoal(*Pawn, Repro.Cursor, ReplicatedFloor);
				if (!bHostCapsuleHit && Elapsed < 6.0) return false;
				Test.TestTrue(TEXT("The arriving host's simulated capsule invalidates the remote fixture's raw floor trace"), bHostCapsuleHit);
			}
			if (NetMode != NM_Standalone)
			{
				const UCharacterMovementComponent& AuthorityMovement = *AuthorityPawn->GetCharacterMovement();
				const double AuthorityRemaining = FVector::Dist2D(AuthorityPawn->GetActorLocation(), GoalFloor);
				const double ClientDifference = FVector::Dist2D(AuthorityPawn->GetActorLocation(), Pawn->GetActorLocation());
				const bool bServerArrived = AuthorityRemaining <= 15.5 && ClientDifference <= 5.0
					&& AuthorityMovement.IsMovingOnGround() && AuthorityMovement.CurrentFloor.IsWalkableFloor()
					&& FMath::Abs(AuthorityMovement.CurrentFloor.HitResult.ImpactPoint.Z - GoalFloor.Z) <= 2.0;
				if (bSuccess && !bServerArrived && Elapsed < 6.0) return false;
				UE_LOG(LogASClickMovementPIE, Display,
					TEXT("%s authority_result click=%d authority_feet=%s movement_mode=%d goal_remaining_cm=%.1f local_difference_cm=%.1f arrived=%d"),
					LogPrefix, Repro.LogClick, *AuthorityMovement.GetFeetLocation().ToCompactString(),
					static_cast<int32>(AuthorityMovement.MovementMode), AuthorityRemaining, ClientDifference, bServerArrived);
				Test.TestTrue(FString::Printf(TEXT("%s server pawn reaches the approved goal on the ground"), LogPrefix), bServerArrived);
			}
			if (bMeasureDoorwayMotion)
			{
				Test.TestTrue(FString::Printf(TEXT("%s click %d made forward progress between departure and final braking"), LogPrefix, Repro.LogClick),
					DoorwaySamples > 0 && DoorwayForwardDistance > 30.0 && FastestDoorwayForwardSpeed > 60.0);
				Test.TestTrue(FString::Printf(TEXT("%s click %d kept Walk / Run during intermediate movement"), LogPrefix, Repro.LogClick),
					RoomWalkSamples > 0 && RoomIdleSamples == 0 && RoomWalkSamples == RoomAnimSamples);
				UE_LOG(LogASClickMovementPIE, Display,
					TEXT("%s room_animation click=%d samples=%d idle=%d walk_run=%d min_anim_ground_speed=%.1f turns=%d"),
					LogPrefix, Repro.LogClick, RoomAnimSamples, RoomIdleSamples, RoomWalkSamples,
					RoomAnimSamples > 0 ? RoomMinAnimGroundSpeed : -1.0, RoomTurnSamples);
				UE_LOG(LogASClickMovementPIE, Display,
					TEXT("%s motion click=%d samples=%d slow_frames=%d near_stop_frames=%d reverse_steps=%d min_speed_cm_s=%.1f peak_forward_cm_s=%.1f forward_cm=%.1f blocked_probe_frames=%d blocked_probe_near_stops=%d"),
					LogPrefix, Repro.LogClick, DoorwaySamples, DoorwaySlowSamples, DoorwayNearStopSamples, DoorwayReverseSamples,
					DoorwaySamples > 0 ? LowestDoorwaySpeed : -1.0, FastestDoorwayForwardSpeed, DoorwayForwardDistance,
					DoorwayBlockedProbeSamples, DoorwayBlockedNearStopSamples);
			}
			UE_LOG(LogASClickMovementPIE, Display,
				TEXT("%s result click=%d first_motion_s=%.3f displacement_cm=%.1f remaining_cm=%.1f remaining_to_click_cm=%.1f elapsed=%.3f code=%d success=%d released=%d same_surface=%d request_ids=%d completed_ids=%d"),
				LogPrefix, Repro.LogClick, FirstMotion, Displacement, RemainingToGoal, RemainingToClick, Elapsed,
				Completion ? static_cast<int32>(Completion->Code.GetValue()) : INDEX_NONE, bSuccess,
				bCompletedAfterRelease, bSameSurface, Requests.Num(), CompletedRequests.Num());
			Test.TestTrue(FString::Printf(TEXT("Click %d moves at least 3 cm within 0.25 s"), Repro.LogClick),
				FirstMotion >= 0.0 && FirstMotion <= 0.25);
			Test.TestTrue(FString::Printf(TEXT("Click %d completes one %s request to its approved goal after release"),
				Repro.LogClick, bRequireColdNavigation ? TEXT("direct") : TEXT("NavMesh")),
				bAcceptedGoal && bSuccess && bCompletedAfterRelease && CompletedRequests.Num() == 1);
			Test.TestTrue(FString::Printf(TEXT("Click %d stops within 15 cm of its approved goal on the original walkable surface"), Repro.LogClick),
				!Request.IsValid() && RemainingToGoal <= 15.0 && bSameSurface);
			if (NetMode != NM_Standalone)
			{
				if (AuthorityPawn != Pawn) PlacePawn(*AuthorityPawn, OriginalAuthorityLocation);
				PlacePawn(*Pawn, OriginalPawnLocation);
				if (NetMode == NM_ListenServer)
				{
					Pawn->ForceNetUpdate();
					if (bReproduceHostHandoff)
					{
						FHitResult StaleFloor;
						const bool bStaleCapsuleHit = ReadReplicatedHostGoal(*Pawn, Repro.Cursor, StaleFloor);
						UE_LOG(LogASClickMovementPIE, Display,
							TEXT("%s stale_host_floor click=%d stale_capsule=%d authority=%s remote_actor=%s component=%s impact=%s normal=%s penetrating=%d"),
							LogPrefix, Repro.LogClick, bStaleCapsuleHit, *Pawn->GetActorLocation().ToCompactString(),
							*GetNameSafe(StaleFloor.GetActor()), *GetNameSafe(StaleFloor.GetComponent()), *StaleFloor.ImpactPoint.ToCompactString(),
							*StaleFloor.ImpactNormal.ToCompactString(), StaleFloor.bStartPenetrating);
						Test.TestTrue(TEXT("A stale host proxy can still block the remote floor probe immediately after authority restoration"), bStaleCapsuleHit);
					}
				}
			}
			return AdvanceCase();
		}

		void SampleRoomMotion(const AASPlayerCharacter& Pawn, const UASPlayerGroundPathFollowingComponent& Following,
			const TCHAR* LogPrefix, int32 Click, double Elapsed, bool bGoalAccepted)
		{
			const UCharacterMovementComponent& Movement = *Pawn.GetCharacterMovement();
			const UAnimInstance* Anim = Pawn.GetMesh()->GetAnimInstance();
			const int32 Machine = Anim ? Anim->GetStateMachineIndex(Locomotion) : INDEX_NONE;
			const FName State = Machine != INDEX_NONE ? Anim->GetCurrentStateName(Machine) : NAME_None;
			const FRoomMotionSample Sample{Movement.GetFeetLocation(), Following.GetCurrentTargetLocation(),
				Following.GetCurrentDirection().GetSafeNormal2D(), Movement.Velocity,
				Movement.CurrentFloor.HitResult.GetComponent(), State};
			if (PreviousRoomMotion.IsSet())
			{
				const FRoomMotionSample& Previous = *PreviousRoomMotion;
				const double DirectionDot = FVector::DotProduct(Previous.Direction, Sample.Direction);
				if (!Previous.Target.Equals(Sample.Target, 0.25) && DirectionDot < 0.999)
				{
					++RoomTurnSamples;
					UE_LOG(LogASClickMovementPIE, Display,
						TEXT("%s room_turn click=%d elapsed=%.3f feet_before=%s feet_after=%s corner=%s target=%s path_dir_dot=%.3f speed_before=%.1f speed_after=%.1f velocity_before=%s velocity_after=%s anim_before=%s anim_after=%s"),
						LogPrefix, Click, Elapsed, *Previous.Feet.ToCompactString(), *Sample.Feet.ToCompactString(),
						*Previous.Target.ToCompactString(), *Sample.Target.ToCompactString(), DirectionDot,
						Previous.Velocity.Size2D(), Sample.Velocity.Size2D(), *Previous.Velocity.ToCompactString(),
						*Sample.Velocity.ToCompactString(), *Previous.AnimState.ToString(), *State.ToString());
				}
				if (Previous.Floor != Sample.Floor)
				{
					UE_LOG(LogASClickMovementPIE, Display,
						TEXT("%s room_floor click=%d elapsed=%.3f feet_before=%s feet_after=%s old=%s new=%s speed=%.1f anim=%s"),
						LogPrefix, Click, Elapsed, *Previous.Feet.ToCompactString(), *Sample.Feet.ToCompactString(),
						*GetPathNameSafe(Previous.Floor.Get()), *GetPathNameSafe(Sample.Floor.Get()),
						Sample.Velocity.Size2D(), *State.ToString());
				}
			}
			PreviousRoomMotion = Sample;
			if (bGoalAccepted && FirstMotion >= 0.0 && Elapsed - FirstMotion >= 0.20
				&& FVector::DistSquared2D(Sample.Feet, GoalFloor) > FMath::Square(75.0))
			{
				++RoomAnimSamples;
				RoomIdleSamples += State == Idle;
				RoomWalkSamples += State == WalkRun;
				if (Anim)
				{
					RoomMinAnimGroundSpeed = FMath::Min(RoomMinAnimGroundSpeed, ReadGroundSpeed(*Anim));
				}
				if (State != WalkRun || Sample.Velocity.Size2D() < 60.0)
				{
					UE_LOG(LogASClickMovementPIE, Display,
						TEXT("%s room_slow_sample click=%d elapsed=%.3f feet=%s target=%s speed=%.1f anim=%s"),
						LogPrefix, Click, Elapsed, *Sample.Feet.ToCompactString(), *Sample.Target.ToCompactString(),
						Sample.Velocity.Size2D(), *State.ToString());
				}
			}
		}

		bool VerifyFixture(const AASPlayerController& Controller, const AASPlayerCharacter& Pawn, const AActor* Wreck,
			const FGroundClickRepro& Repro, const TCHAR* LogPrefix)
		{
			const FVector Center = Pawn.GetActorLocation();
			const bool bProbeFullDistance = Repro.MaxGoalCorrection > 0.0 || Repro.ExpectedRoomFloor;
			const FVector ProbeEnd = bProbeFullDistance ? CapsuleCenter(Pawn, Repro.CollisionProbe)
				: Center + (Repro.CollisionProbe - Center).GetSafeNormal2D() * 16.0;
			FHitResult Hit;
			const bool bProbeHit = Sweep(Pawn, Center, ProbeEnd, Hit);
			const bool bBlockedByWreck = Wreck && bProbeHit
				&& !Hit.bStartPenetrating && Hit.GetActor() == Wreck && (bProbeFullDistance || Hit.Distance <= 6.0)
				&& Hit.GetComponent() && Hit.GetComponent()->GetFName() == FName(TEXT("Car"));
			FHitResult FloorHit;
			const bool bWalkableGoal = GetFloor(Pawn, Repro.Cursor, GoalFloor, &FloorHit)
				&& FMath::Abs(GoalFloor.Z - Repro.Cursor.Z) <= 2.0;
			GoalSurface = FloorHit.GetComponent();
			const bool bExpectedFloor = !Repro.ExpectedRoomFloor || (FloorHit.GetActor() && FloorHit.GetComponent()
				&& FloorHit.GetActor()->GetFName() == FName(Repro.ExpectedRoomBuilding)
				&& FloorHit.GetComponent()->GetFName() == FName(Repro.ExpectedRoomFloor));
			const bool bExpectedBlocker = !Repro.ExpectedBlocker || (bProbeHit && !Hit.bStartPenetrating
				&& Hit.GetActor() && Hit.GetActor()->GetFName() == FName(Repro.ExpectedBlocker));
			auto* Nav = FNavigationSystem::GetCurrent<UNavigationSystemV1>(Pawn.GetWorld());
			ANavigationData* Data = Nav ? Nav->GetNavDataForProps(Pawn.GetNavAgentPropertiesRef(), Pawn.GetNavAgentLocation()) : nullptr;
			ReplayNavData = Data;
			const bool bValidGeometry = Test.TestTrue(
				FString::Printf(TEXT("Click %d reproduces its walkable ground and expected capsule blocker"), Repro.LogClick),
				FVector::DistSquared2D(Center, Repro.StartFloor) <= FMath::Square(2.0)
				&& (!Repro.bExpectWreckBlock || bBlockedByWreck) && bWalkableGoal && bExpectedFloor && bExpectedBlocker);
			if (bRequireColdNavigation)
			{
				const double CapsuleRadius = Pawn.GetCapsuleComponent()->GetScaledCapsuleRadius();
				FNavLocation Start, Goal;
				const bool bStartProjected = Data && Nav->ProjectPointToNavigation(Pawn.GetNavAgentLocation(), Start,
					FVector(CapsuleRadius, CapsuleRadius, 45.0), Data);
				const bool bGoalProjected = Data && Nav->ProjectPointToNavigation(Repro.Cursor, Goal, FVector(50.0, 50.0, 45.0), Data);
				UE_LOG(LogASClickMovementPIE, Display,
					TEXT("%s cold_fixture click=%d capsule=%s cursor=%s blocker=%s walkable_goal=%d nav=%s locked=%d start_projected=%d goal_projected=%d floor_actor=%s floor_role=%d floor_component=%s floor_impact=%s floor_normal=%s floor_penetrating=%d"),
					LogPrefix, Repro.LogClick, *Center.ToCompactString(), *Repro.Cursor.ToCompactString(), *GetNameSafe(Hit.GetActor()),
					bWalkableGoal, *GetNameSafe(Data), Nav && Nav->IsNavigationBuildingLocked(), bStartProjected, bGoalProjected,
					*GetNameSafe(FloorHit.GetActor()), FloorHit.GetActor() ? static_cast<int32>(FloorHit.GetActor()->GetLocalRole()) : INDEX_NONE,
					*GetNameSafe(FloorHit.GetComponent()), *FloorHit.ImpactPoint.ToCompactString(), *FloorHit.ImpactNormal.ToCompactString(), FloorHit.bStartPenetrating);
				const bool bMissingNav = Test.TestTrue(
					FString::Printf(TEXT("Click %d has no local projection at the player or cursor before input"), Repro.LogClick),
					!bStartProjected && !bGoalProjected);
				return bValidGeometry && bMissingNav;
			}
			const FNavPathSharedPtr Path = FindReplayPath(Controller, Pawn, Nav, Data, Pawn.GetNavAgentLocation(), Repro);
			const FVector PathEnd = Path.IsValid() ? Path->GetEndLocation() : FVector::ZeroVector;
			UE_LOG(LogASClickMovementPIE, Display,
				TEXT("%s fixture click=%d capsule=%s collision_probe=%s cursor=%s blocker=%s component=%s gap_cm=%.2f penetration=%d walkable_goal=%d floor_actor=%s floor_component=%s nav=%s nav_goal=%s complete_points=%d"),
				LogPrefix, Repro.LogClick, *Center.ToCompactString(), *Repro.CollisionProbe.ToCompactString(), *Repro.Cursor.ToCompactString(),
				*GetNameSafe(Hit.GetActor()), *GetNameSafe(Hit.GetComponent()), Hit.Distance, Hit.bStartPenetrating,
				bWalkableGoal, *GetNameSafe(FloorHit.GetActor()), *GetNameSafe(FloorHit.GetComponent()),
				*GetNameSafe(Data), *PathEnd.ToCompactString(), Path.IsValid() ? Path->GetPathPoints().Num() : 0);
			const bool bValidPath = Test.TestTrue(
				FString::Printf(TEXT("Click %d has a complete NavMesh route to the logged reference goal"), Repro.LogClick), Path.IsValid());
			return bValidGeometry && bValidPath;
		}

		bool PrepareColdNavigation(UWorld& World)
		{
			if (bColdNavigationPrepared) return true;
			if (!Test.TestTrue(TEXT("Cold navigation replay uses the expected PIE world"),
				World.WorldType == EWorldType::PIE && World.GetNetMode() == NetMode)) return false;
			auto* Nav = FNavigationSystem::GetCurrent<UNavigationSystemV1>(&World);
			if (!Nav) return true;
			if (!Nav->IsNavigationBuildingLocked(ENavigationBuildLock::Custom))
			{
				Nav->AddNavigationBuildLock(ENavigationBuildLock::Custom);
				OwnedColdNavigationLock = Nav;
			}
			Nav->CancelBuild();
			bColdNavigationPrepared = true;
			return true;
		}

	public:
		static void RemoveLocalNavigation(const AASPlayerCharacter& Pawn, const FGroundClickRepro& Repro)
		{
			const auto* Nav = FNavigationSystem::GetCurrent<UNavigationSystemV1>(Pawn.GetWorld());
			auto* Recast = Nav ? Cast<ARecastNavMesh>(Nav->GetNavDataForProps(Pawn.GetNavAgentPropertiesRef(), Repro.StartFloor)) : nullptr;
			if (!Recast) return;

			FBox LocalBounds(EForceInit::ForceInit);
			LocalBounds += Repro.StartFloor;
			LocalBounds += Repro.Cursor;
			LocalBounds = LocalBounds.ExpandBy(200.0);
			TArray<FNavTileRef> Tiles;
			Recast->GetAllNavMeshTiles(Tiles);
			TArray<FIntPoint> LocalTiles;
			for (const FNavTileRef Tile : Tiles)
			{
				const FBox TileBounds = Recast->GetNavMeshTileBounds(Tile);
				int32 X, Y, Layer;
				if (TileBounds.IsValid && LocalBounds.IntersectXY(TileBounds) && Recast->GetNavMeshTileXY(Tile, X, Y, Layer))
				{
					LocalTiles.AddUnique(FIntPoint(X, Y));
				}
			}
			// Only the disposable PIE instance loses tiles. Distant loaded tiles still participate in fallback selection.
			Recast->RemoveTiles(LocalTiles);
			UE_LOG(LogASClickMovementPIE, Display, TEXT("car_replay cold_tiles click=%d local_remove=%d remaining_active=%d"),
				Repro.LogClick, LocalTiles.Num(), Recast->GetNumActiveTiles());
		}

	private:
		static FNavPathSharedPtr FindReplayPath(const AASPlayerController& Controller, const AASPlayerCharacter& Pawn,
			UNavigationSystemV1* Nav, const ANavigationData* Data, const FVector& Feet, const FGroundClickRepro& Repro)
		{
			const FVector QueryPoint = Repro.MaxGoalCorrection > 0.0 ? Repro.ReferenceNavGoal : Repro.Cursor;
			FNavLocation Goal;
			if (!Data || !Nav->ProjectPointToNavigation(QueryPoint, Goal, FVector(15.0, 15.0, 45.0), Data)
				|| !Goal.Location.Equals(Repro.ReferenceNavGoal, 2.0))
			{
				return nullptr;
			}
			FPathFindingQuery Query(&Controller, *Data, Feet, Goal.Location, Data->GetDefaultQueryFilter());
			Query.SetNavAgentProperties(Pawn.GetNavAgentPropertiesRef()).SetAllowPartialPaths(false);
			const FPathFindingResult Result = Nav->FindPathSync(Query);
			return Result.IsSuccessful() && Result.Path.IsValid() && Result.Path->IsValid() && !Result.Path->IsPartial()
				&& Result.Path->GetEndLocation().Equals(Repro.ReferenceNavGoal, 2.0) ? Result.Path : nullptr;
		}

		bool VerifyAcceptedGoal(const AASPlayerCharacter& Pawn, const AActor* Wreck, const FGroundClickRepro& Repro, const FVector& Goal)
		{
			if (Repro.MaxGoalCorrection <= 0.0) return Goal.Equals(Repro.ReferenceNavGoal, 2.0);
			if (Wreck)
			{
				const FVector TowardClick = (Repro.Cursor - Repro.StartFloor).GetSafeNormal2D();
				FVector WreckOrigin, WreckExtent;
				Wreck->GetActorBounds(true, WreckOrigin, WreckExtent);
				if (FVector::DotProduct(Repro.StartFloor - WreckOrigin, TowardClick) >= 0.0
					|| FVector::DotProduct(Goal - WreckOrigin, TowardClick) <= 0.0) return false;
			}
			FVector AdjustedFloor;
			FHitResult FloorHit;
			if (FVector::DistSquared2D(Goal, Repro.Cursor) > FMath::Square(Repro.MaxGoalCorrection)
				|| !GetFloor(Pawn, Goal, AdjustedFloor, &FloorHit) || FloorHit.GetComponent() != GoalSurface.Get()
				|| FMath::Abs(AdjustedFloor.Z - GoalFloor.Z) > 2.0)
			{
				return false;
			}
			const UCapsuleComponent& Capsule = *Pawn.GetCapsuleComponent();
			FCollisionQueryParams Params(SCENE_QUERY_STAT(ASClickMovementTestGoal), false, &Pawn);
			FCollisionResponseParams Response;
			Capsule.InitSweepCollisionParams(Params, Response);
			if (Pawn.GetWorld()->OverlapBlockingTestByChannel(CapsuleCenter(Pawn, AdjustedFloor), Capsule.GetComponentQuat(),
				Capsule.GetCollisionObjectType(),
				FCollisionShape::MakeCapsule(Capsule.GetScaledCapsuleRadius(), Capsule.GetScaledCapsuleHalfHeight()), Params, Response))
			{
				return false;
			}
			GoalFloor = AdjustedFloor;
			return true;
		}

		bool FinishedOnGoalSurface(const AASPlayerCharacter& Pawn) const
		{
			const UCharacterMovementComponent& Movement = *Pawn.GetCharacterMovement();
			FHitResult Hit;
			return GoalSurface.IsValid() && Movement.IsMovingOnGround() && Movement.CurrentFloor.IsWalkableFloor()
				&& Movement.CurrentFloor.HitResult.GetComponent() == GoalSurface.Get()
				&& FMath::Abs(Movement.CurrentFloor.HitResult.ImpactPoint.Z - GoalFloor.Z) <= 2.0
				&& !Sweep(Pawn, Pawn.GetActorLocation(), CapsuleCenter(Pawn, GoalFloor), Hit);
		}

		void UnbindCompletion()
		{
			if (UASPlayerGroundPathFollowingComponent* Source = CompletionSource.Get())
			{
				Source->OnRequestFinished.Remove(CompletionHandle);
			}
			CompletionSource.Reset();
			CompletionHandle.Reset();
		}

		bool AdvanceCase()
		{
			UnbindCompletion();
			ReadyAt = -1.0;
			HostHandoffStartedAt = -1.0;
			PressedAt = -1.0;
			FirstMotion = -1.0;
			LowestDoorwaySpeed = TNumericLimits<double>::Max();
			FastestDoorwayForwardSpeed = 0.0;
			DoorwayForwardDistance = 0.0;
			PreviousDoorwayLocation.Reset();
			PreviousDoorwayDirection = FVector::ZeroVector;
			DoorwaySamples = 0;
			DoorwaySlowSamples = 0;
			DoorwayNearStopSamples = 0;
			DoorwayReverseSamples = 0;
			DoorwayBlockedProbeSamples = 0;
			DoorwayBlockedNearStopSamples = 0;
			PreviousRoomMotion.Reset();
			RoomAnimSamples = 0;
			RoomIdleSamples = 0;
			RoomWalkSamples = 0;
			RoomTurnSamples = 0;
			RoomMinAnimGroundSpeed = TNumericLimits<double>::Max();
			Requests.Reset();
			CompletedRequests.Reset();
			bAcceptedGoal = false;
			bReleased = false;
			bCompletedAfterRelease = false;
			bReplayedTerminalPose = false;
			return ++CaseIndex == Replays.Num();
		}

		FAutomationTestBase& Test;
		TConstArrayView<FGroundClickRepro> Replays;
		double Deadline;
		bool bRequireColdNavigation;
		ENetMode NetMode;
		bool bReproduceHostHandoff;
		int32 CaseIndex = 0;
		double ReadyAt = -1.0;
		double HostHandoffStartedAt = -1.0;
		double NextNavProbeAt = 0.0;
		double PressedAt = -1.0;
		double FirstMotion = -1.0;
		double LowestDoorwaySpeed = TNumericLimits<double>::Max();
		double FastestDoorwayForwardSpeed = 0.0;
		double DoorwayForwardDistance = 0.0;
		TOptional<FVector> PreviousDoorwayLocation;
		FVector PreviousDoorwayDirection = FVector::ZeroVector;
		int32 DoorwaySamples = 0;
		int32 DoorwaySlowSamples = 0;
		int32 DoorwayNearStopSamples = 0;
		int32 DoorwayReverseSamples = 0;
		int32 DoorwayBlockedProbeSamples = 0;
		int32 DoorwayBlockedNearStopSamples = 0;
		struct FRoomMotionSample
		{
			FVector Feet;
			FVector Target;
			FVector Direction;
			FVector Velocity;
			TWeakObjectPtr<UPrimitiveComponent> Floor;
			FName AnimState;
		};
		TOptional<FRoomMotionSample> PreviousRoomMotion;
		int32 RoomAnimSamples = 0;
		int32 RoomIdleSamples = 0;
		int32 RoomWalkSamples = 0;
		int32 RoomTurnSamples = 0;
		double RoomMinAnimGroundSpeed = TNumericLimits<double>::Max();
		FVector StartLocation = FVector::ZeroVector;
		FVector OriginalPawnLocation = FVector::ZeroVector;
		FVector OriginalAuthorityLocation = FVector::ZeroVector;
		FVector GoalFloor = FVector::ZeroVector;
		TWeakObjectPtr<UPrimitiveComponent> GoalSurface;
		TWeakObjectPtr<ANavigationData> ReplayNavData;
		TWeakObjectPtr<UNavigationSystemV1> OwnedColdNavigationLock;
		TWeakObjectPtr<UASPlayerGroundPathFollowingComponent> CompletionSource;
		FDelegateHandle CompletionHandle;
		TSet<uint32> Requests;
		TMap<uint32, FPathFollowingResult> CompletedRequests;
		TOptional<int32> PreviousCorrectionLogging;
		bool bRebuiltNavigation = false;
		bool bColdNavigationPrepared = false;
		bool bAcceptedGoal = false;
		bool bReleased = false;
		bool bCompletedAfterRelease = false;
		bool bReplayedTerminalPose = false;
		bool bTerminalPoseTickPaused = false;
	};

	struct FMassClickBody
	{
		static constexpr float Radius = 42.0f;
		static constexpr float Height = 180.0f;
		TWeakObjectPtr<UMassEntitySubsystem> Subsystem;
		FMassEntityHandle Entity;

		bool Spawn(UWorld& World, const FVector& Feet, bool bVisible, float InRadius = Radius, bool bUseSteeringVelocity = false)
		{
			Subsystem = World.GetSubsystem<UMassEntitySubsystem>();
			if (!Subsystem.IsValid()) return false;
			FMassEntityManager& Manager = Subsystem->GetMutableEntityManager();
			TArray<const UScriptStruct*> Types = {
				FASMassMonsterTag::StaticStruct(), FTransformFragment::StaticStruct(),
				FAgentRadiusFragment::StaticStruct(), FAgentHeightFragment::StaticStruct(),
				FASMassMonsterHealthFragment::StaticStruct(), FASMassMonsterFogVisibilityFragment::StaticStruct()
			};
			const bool bClient = World.GetNetMode() == NM_Client;
			if (bClient)
			{
				Types.Add(FASMassMonsterClientReplicaTag::StaticStruct());
				Types.Add(FASMassMonsterClientInterpolationFragment::StaticStruct());
			}
			else if (bUseSteeringVelocity)
			{
				Types.Add(FMassVelocityFragment::StaticStruct());
			}
			Entity = Manager.CreateEntity(Manager.CreateArchetype(Types));
			Manager.GetFragmentDataChecked<FTransformFragment>(Entity).GetMutableTransform().SetLocation(Feet);
			Manager.GetFragmentDataChecked<FAgentRadiusFragment>(Entity).Radius = InRadius;
			Manager.GetFragmentDataChecked<FAgentHeightFragment>(Entity).Height = Height;
			auto& Fog = Manager.GetFragmentDataChecked<FASMassMonsterFogVisibilityFragment>(Entity);
			Fog.bInitialized = true;
			Fog.bVisibleToLocalTeam = bVisible;
			if (bClient)
			{
				auto& Interpolation = Manager.GetFragmentDataChecked<FASMassMonsterClientInterpolationFragment>(Entity);
				Interpolation.StartLocation = Feet;
				Interpolation.TargetLocation = Feet;
				Interpolation.bInitialized = true;
			}
			return true;
		}

		void MoveTo(const FVector& Feet, const FVector& Velocity = FVector::ZeroVector, float PredictionSeconds = 0.0f)
		{
			if (!Subsystem.IsValid() || !Entity.IsSet()) return;
			FMassEntityManager& Manager = Subsystem->GetMutableEntityManager();
			Manager.GetFragmentDataChecked<FTransformFragment>(Entity).GetMutableTransform().SetLocation(Feet);
			if (auto* Interpolation = Manager.GetFragmentDataPtr<FASMassMonsterClientInterpolationFragment>(Entity))
			{
				Interpolation->StartLocation = Feet;
				Interpolation->TargetLocation = Feet + Velocity * PredictionSeconds;
				Interpolation->ElapsedSeconds = 0.0f;
				Interpolation->DurationSeconds = PredictionSeconds;
			}
			if (auto* Movement = Manager.GetFragmentDataPtr<FMassVelocityFragment>(Entity))
			{
				Movement->Value = Velocity;
			}
		}

		void Remove()
		{
			if (Subsystem.IsValid() && Entity.IsSet())
			{
				FMassEntityManager& Manager = Subsystem->GetMutableEntityManager();
				if (Manager.IsEntityValid(Entity)) Manager.DestroyEntity(Entity);
			}
			Entity = {};
		}
	};

	enum class EMassReplaySuite : uint8 { Standard, HeldRetarget, ClusterBypass };

	// A stationary snapshot of a naturally spawned Ruins2 cluster observed by an autonomous player.
	const FVector ClusterBodies[] = {FVector(7984.10, 8592.55, 10.0), FVector(7997.72, 8466.70, 10.0),
		FVector(7799.25, 8394.19, 10.0)};
	constexpr float ClusterBodyRadius = 40.0f;
	// Retarget #35 with the later authority-side upper body position and the observed #37 sidestep.
	const FVector MomentumBodies[] = {FVector(7800.0, 8469.28, 10.0), FVector(7962.35, 8504.98, 10.0),
		FVector(7956.64, 8644.84, 10.0)};
	const FVector MomentumGoal(8095.17, 8524.67, 0.0);

	class FRunMassGroundClickPIE : public IAutomationLatentCommand
	{
	public:
		FRunMassGroundClickPIE(FAutomationTestBase& InTest, ENetMode InMode, bool bInDirect = false,
			EMassReplaySuite InSuite = EMassReplaySuite::Standard)
			: Test(InTest), Mode(InMode), bDirect(bInDirect), Suite(InSuite)
			, Case(Suite == EMassReplaySuite::ClusterBypass ? ECase::ClusterBypass
				: Suite == EMassReplaySuite::HeldRetarget ? ECase::DetourControl : ECase::Visible)
		{
		}

		~FRunMassGroundClickPIE() override
		{
			ClearCase();
			if (Controller.IsValid()) Controller->StopMovement();
			// Do not leave the listen host on the shared lane when the client's replay starts.
			if (PlacedAuthority.IsValid() && PlacedAuthority != PlacedPawn)
			{
				FRunGroundClickReplayPIE::PlacePawn(*PlacedAuthority, OriginalAuthorityLocation);
			}
			if (PlacedPawn.IsValid()) FRunGroundClickReplayPIE::PlacePawn(*PlacedPawn, OriginalPawnLocation);
			if (FixtureFog.IsValid())
			{
				auto* Vision = UASVisionWorldSubsystem::Get(FixtureFog.Get());
				FixtureFog->Destroy();
				if (Vision && PreviousFog.IsValid()) Vision->SetFogOfWarManager(PreviousFog.Get());
			}
			if (UNavigationSystemV1* Nav = ColdNavigationLock.Get())
			{
				Nav->RemoveNavigationBuildLock(ENavigationBuildLock::Custom, UNavigationSystemV1::ELockRemovalRebuildAction::NoRebuild);
			}
		}

	private:
		enum class ECase : uint8 { Visible, VisibleMoving, Narrow, Hidden, OccupiedResume, OccupiedHold, ExplicitStop,
			DetourControl, DetourRetarget, DetourCornerControl, DetourCornerRetarget, DetourMomentumRetarget,
			ClusterBypass, ClusterBlocked, Count };
		enum class EStage : uint8 { Prepare, AwaitSnapshot, Moving, HeldAfterFinish, HeldSmallShift, HeldLargeShift, Released, FreshClick };

		bool UsesCornerRetargetLane() const
		{
			return Case == ECase::DetourCornerControl || Case == ECase::DetourCornerRetarget;
		}

		bool ShiftsHeldGoal() const
		{
			return Case == ECase::DetourRetarget || Case == ECase::DetourCornerRetarget || Case == ECase::DetourMomentumRetarget;
		}

		void ClearCase()
		{
			if (Following.IsValid()) Following->OnRequestFinished.Remove(Completion);
			if (Controller.IsValid()) Controller->SetGroundMoveTestInput(Goal, false);
			Body.Remove();
			AuthorityBody.Remove();
			SideBody.Remove();
			AuthoritySideBody.Remove();
			for (FMassClickBody& Extra : ClusterExtras) Extra.Remove();
			for (FMassClickBody& Extra : AuthorityClusterExtras) Extra.Remove();
			for (const TWeakObjectPtr<AActor>& Wall : Walls)
			{
				if (Wall.IsValid()) Wall->Destroy();
			}
			Walls.Reset();
		}

		bool EnsureFixtureFog(UWorld& World)
		{
			auto* Vision = UASVisionWorldSubsystem::Get(&World);
			if (!Vision) return false;
			if (auto* GameFog = Vision->GetFogOfWarManager(); GameFog && GameFog->HasLocalVisionMask()) return true;
			if (!FixtureFog.IsValid())
			{
				PreviousFog = Vision->GetFogOfWarManager();
				auto* Fog = World.SpawnActorDeferred<AASFogOfWarManager>(AASFogOfWarManager::StaticClass(), FTransform::Identity);
				if (!Fog) return false;
				FixtureFog = Fog;
				Fog->SetReplicates(false);
				Fog->VisionDefinition = NewObject<UASVisionDefinition>(Fog);
				Fog->VisionDefinition->Settings.MaskResolution = 64;
				Fog->VisionDefinition->AutoVisionSourceClasses.Reset();
				Fog->VisionDefinition->AutoVisibilityTargetClasses.Reset();
				Vision->SetFogOfWarManager(nullptr);
				Fog->FinishSpawning(FTransform::Identity);
				if (auto* Display = Fog->FindComponentByClass<UASFogDisplayComponent>())
				{
					const FVector2D Center(Lane.Feet.X, Lane.Feet.Y);
					Display->Configure(Fog->VisionDefinition, Center - FVector2D(2400.0), Center + FVector2D(2400.0));
					Display->UpdateLocalMask();
				}
			}
			return FixtureFog->HasLocalVisionMask();
		}

		void RemoveObstruction(double Now)
		{
			Body.Remove();
			AuthorityBody.Remove();
			bBodyRemoved = true;
			RemovedAt = Now;
		}

		void PlaceReplayPawns(AASPlayerCharacter& Pawn, AASPlayerCharacter& Authority)
		{
			if (&Pawn != &Authority)
			{
				const FVector ServerStart = CapsuleCenter(Authority, Lane.Feet);
				FRunGroundClickReplayPIE::PlacePawn(Authority, ServerStart);
				Authority.ForceNetUpdate();
				if (AController* ServerController = Authority.GetController())
				{
					ServerController->ClientSetLocation(ServerStart, Authority.GetActorRotation());
				}
			}
			FRunGroundClickReplayPIE::PlacePawn(Pawn, CapsuleCenter(Pawn, Lane.Feet));
		}

		bool HasAuthorityArrived(const AASPlayerCharacter& Pawn, const AASPlayerCharacter& Authority) const
		{
			const UCharacterMovementComponent& Movement = *Authority.GetCharacterMovement();
			const FVector ServerFeet = Movement.GetFeetLocation();
			return FVector::Dist2D(ServerFeet, Goal) <= 15.5
				&& FVector::Dist2D(ServerFeet, Pawn.GetCharacterMovement()->GetFeetLocation()) <= 5.0
				&& Movement.IsMovingOnGround() && Movement.CurrentFloor.IsWalkableFloor()
				&& FMath::Abs(Movement.CurrentFloor.HitResult.ImpactPoint.Z - Goal.Z) <= 3.0;
		}

		bool HasExactNavGoal(const AASPlayerCharacter& Pawn) const
		{
			auto* Nav = FNavigationSystem::GetCurrent<UNavigationSystemV1>(Pawn.GetWorld());
			const auto* Data = Nav ? Nav->GetNavDataForProps(Pawn.GetNavAgentPropertiesRef(), Pawn.GetNavAgentLocation()) : nullptr;
			FNavLocation ProjectedStart;
			FNavLocation ProjectedGoal;
			FVector RayHit;
			// The controller rejects a projection whose XY offset is more than 1 cm for exact floor clicks.
			// The general hold fixture allows a 20 cm snap, which can select the direct fallback.
			return Data && Nav->ProjectPointToNavigation(Goal, ProjectedGoal, FVector(1.0, 1.0, 45.0), Data)
				&& FVector::DistSquared2D(ProjectedGoal.Location, Goal) <= 1.0
				&& FMath::Abs(ProjectedGoal.Location.Z - Goal.Z) <= 45.0
				&& Nav->ProjectPointToNavigation(Pawn.GetNavAgentLocation(), ProjectedStart, FVector(25.0, 25.0, 45.0), Data)
				&& !Data->Raycast(ProjectedStart.Location, ProjectedGoal.Location, RayHit, Data->GetDefaultQueryFilter());
		}

		bool AuditMassBypass(const AASPlayerCharacter& Pawn,
			const UASMassMonsterTargetQuerySubsystem& Query, const FVector& Destination, bool bBlocked = false) const
		{
			using ASMassMonsterBodyCollision::FBody;
			const UCapsuleComponent& Capsule = *Pawn.GetCapsuleComponent();
			const float Radius = Capsule.GetScaledCapsuleRadius();
			const float Height = Capsule.GetScaledCapsuleHalfHeight() * 2.0f;
			const FVector Start = Pawn.GetCharacterMovement()->GetFeetLocation();
			double Time = 1.0;
			FVector Normal;
			const bool bDirectContact = Query.FindVisibleBodyContact({Start, Radius, Height}, Destination - Start, Time, Normal);
			const bool bGoalFree = !Query.IsBodyOccupied({Destination, Radius, Height});
			auto* Nav = FNavigationSystem::GetCurrent<UNavigationSystemV1>(Pawn.GetWorld());
			const auto* Data = Nav ? Nav->GetNavDataForProps(Pawn.GetNavAgentPropertiesRef(), Pawn.GetNavAgentLocation()) : nullptr;
			if (!Data) return false;
			const bool bMomentum = Case == ECase::DetourMomentumRetarget;
			const FVector Via[] = {
				bMomentum ? FVector(7747.71, 8771.55, 0.0) : FVector(7846.62, 8704.67, 0.0),
				bMomentum ? FVector(8044.41, 8775.86, 0.0) : FVector(8117.0, 8704.67, 0.0), Destination};
			FVector LegStart = Start;
			bool bWitnessClear = true;
			for (int32 Index = 0; Index < UE_ARRAY_COUNT(Via); ++Index)
			{
				const FVector& Point = Via[Index];
				FVector LegEnd;
				FVector NavHit;
				FNavLocation StartNav;
				FNavLocation EndNav;
				FHitResult WorldHit;
				const FVector Extent(1.0, 1.0, 45.0);
				Time = 1.0;
				const bool bFloor = GetFloor(Pawn, Point, LegEnd);
				const bool bNavStart = Nav->ProjectPointToNavigation(LegStart, StartNav, Extent, Data);
				const bool bNavEnd = bFloor && Nav->ProjectPointToNavigation(LegEnd, EndNav, Extent, Data);
				const bool bNavClear = bNavStart && bNavEnd
					&& !Data->Raycast(StartNav.Location, EndNav.Location, NavHit, Data->GetDefaultQueryFilter());
				const bool bWorldClear = bFloor && (!Sweep(Pawn, CapsuleCenter(Pawn, LegStart), CapsuleCenter(Pawn, LegEnd), WorldHit)
					|| (!WorldHit.bStartPenetrating && Pawn.GetCharacterMovement()->IsWalkable(WorldHit)));
				const bool bMassClear = bFloor && !Query.FindBodyContact(FBody{LegStart, Radius, Height}, LegEnd - LegStart, Time, Normal);
				bWitnessClear = bNavClear && bWorldClear && bMassClear;
				if (bMomentum)
				{
					UE_LOG(LogASClickMovementPIE, Display,
						TEXT("mass_held_momentum audit_leg mode=%d world_mode=%d leg=%d start=%s target=%s floor=%d nav_start=%d nav_end=%d nav_clear=%d world_clear=%d world_actor=%s world_component=%s mass_clear=%d mass_time=%.3f"),
						static_cast<int32>(Mode), static_cast<int32>(Pawn.GetNetMode()), Index + 1, *LegStart.ToCompactString(),
						*Point.ToCompactString(), bFloor, bNavStart, bNavEnd, bNavClear, bWorldClear, *GetNameSafe(WorldHit.GetActor()),
						*GetNameSafe(WorldHit.GetComponent()), bMassClear, Time);
				}
				if (!bWitnessClear) break;
				LegStart = LegEnd;
			}
			UE_LOG(LogASClickMovementPIE, Display,
				TEXT("mass_cluster audit mode=%d case=%s world_mode=%d direct_contact=%d goal_free=%d two_waypoint_route=%d"),
				static_cast<int32>(Mode), CaseName(), static_cast<int32>(Pawn.GetNetMode()), bDirectContact, bGoalFree, bWitnessClear);
			return bDirectContact && bGoalFree && bWitnessClear != bBlocked;
		}

		bool UpdateHeldDetourReplay(AASPlayerCharacter& Pawn, AASPlayerCharacter& Authority,
			const UASMassMonsterTargetQuerySubsystem& Query, const FVector& Feet, const FVector& Right, double Now)
		{
			if (!FirstRequest.IsValid() || RetargetSamplesDone) return true;
			const double Along = FVector::DotProduct(Feet - Lane.Feet, Lane.Direction);
			const double Lateral = FVector::DotProduct(Feet - Lane.Feet, Right);
			const double Side = UsesCornerRetargetLane() ? -1.0 : 1.0;
			if (!bSideBodyRelocated)
			{
				if (Along < 255.0 || FMath::Abs(Lateral) < 38.0) return true;
				if (Along > 375.0 || Lateral * Side < 0.0) return false;
				const FVector SideGuess = Lane.Feet + Lane.Direction * 450.0 + Right * (285.0 * Side);
				const FVector GoalGuess = Lane.Feet + Lane.Direction * 830.0 + Right * (45.0 * Side);
				if (!GetFloor(Pawn, SideGuess, SideBodyFeet) || !GetFloor(Pawn, GoalGuess, ShiftGoal)) return false;
				SideBody.MoveTo(SideBodyFeet);
				AuthoritySideBody.MoveTo(SideBodyFeet);
				bSideBodyRelocated = true;
				return true;
			}
			if (ProbeStartedAt < 0.0)
			{
				const ASMassMonsterBodyCollision::FBody SideProbe{SideBodyFeet, 1.0f, FMassClickBody::Height};
				const auto* AuthorityQuery = Authority.GetWorld()->GetSubsystem<UASMassMonsterTargetQuerySubsystem>();
				if (!AuthorityQuery || !Query.IsBodyOccupied(SideProbe) || !AuthorityQuery->IsBodyOccupied(SideProbe)) return true;
				ProbeStartedAt = Now;
				ProbeStartFeet = Feet;
				UE_LOG(LogASClickMovementPIE, Display,
					TEXT("mass_held_retarget begin mode=%d case=%s request=%u feet=%s along=%.1f lateral=%.1f side_body=%s new_goal=%s speed=%.1f"),
					static_cast<int32>(Mode), CaseName(), FirstRequest.GetID(), *Feet.ToCompactString(), Along, Lateral,
					*SideBodyFeet.ToCompactString(), *ShiftGoal.ToCompactString(), Pawn.GetVelocity().Size2D());
				if (ShiftsHeldGoal())
				{
					Goal = ShiftGoal;
					return Controller->SetGroundMoveTestInput(Goal, true);
				}
			}
			SampleHeldDetour(Pawn, Feet, Now);
			return true;
		}

		bool UpdateMomentumRetarget(AASPlayerCharacter& Pawn, AASPlayerCharacter& Authority,
			const UASMassMonsterTargetQuerySubsystem& Query, const FVector& Feet, double Now)
		{
			if (!FirstRequest.IsValid() || RetargetSamplesDone) return true;
			if (Feet.X < 7550.0 && MomentumBodyMoveAt < 0.0) return true;
			if (MomentumBodyMoveAt < 0.0) MomentumBodyMoveAt = Now;
			const double BodyShift = FMath::Clamp((Now - MomentumBodyMoveAt) * 155.0, 0.0, 40.0);
			const float PredictionSeconds = static_cast<float>(FMath::Min(0.12, (40.0 - BodyShift) / 155.0));
			const FVector BodyVelocity = PredictionSeconds > 0.0f ? -Lane.Direction * 155.0 : FVector::ZeroVector;
			BodyFeet = InitialBodyFeet - Lane.Direction * BodyShift;
			Body.MoveTo(BodyFeet, BodyVelocity, PredictionSeconds);
			AuthorityBody.MoveTo(BodyFeet, BodyVelocity, PredictionSeconds);
			LargestBodyShift = FMath::Max(LargestBodyShift, BodyShift);
			if (ProbeStartedAt < 0.0)
			{
				// The held cursor is sampled at 100 ms intervals. Leave a full sampling interval
				// of travel before the first goal's arrival radius so this is an in-flight replacement.
				if (Feet.X < 7575.0) return true;
				const auto* ServerQuery = Authority.GetWorld()->GetSubsystem<UASMassMonsterTargetQuerySubsystem>();
				const double Speed = Pawn.GetVelocity().X;
				if (Speed < 500.0 || FMath::Abs(Feet.Y - Lane.Feet.Y) > 5.0 || !ServerQuery
					|| !GetFloor(Pawn, MomentumGoal, ShiftGoal) || !AuditMassBypass(Pawn, Query, ShiftGoal)
					|| (&Pawn != &Authority && !AuditMassBypass(Authority, *ServerQuery, ShiftGoal))) return false;
				ProbeStartedAt = Now;
				ProbeStartFeet = Feet;
				Goal = ShiftGoal;
				UE_LOG(LogASClickMovementPIE, Display,
					TEXT("mass_held_momentum begin mode=%d request=%u feet=%s speed_cm_s=%.1f approaching_body=%s goal=%s"),
					static_cast<int32>(Mode), FirstRequest.GetID(), *Feet.ToCompactString(), Speed, *BodyFeet.ToCompactString(), *Goal.ToCompactString());
				return Controller->SetGroundMoveTestInput(Goal, true);
			}
			SampleHeldDetour(Pawn, Feet, Now);
			return true;
		}

		void SampleHeldDetour(const AASPlayerCharacter& Pawn, const FVector& Feet, double Now)
		{
			if (Now - ProbeStartedAt > 0.50)
			{
				RetargetSamplesDone = true;
				return;
			}
			const UCharacterMovementComponent& Move = *Pawn.GetCharacterMovement();
			const UAnimInstance* Anim = Pawn.GetMesh()->GetAnimInstance();
			const double Speed = Move.Velocity.Size2D();
			MinProbeSpeed = FMath::Min(MinProbeSpeed, Speed);
			ProbeProgress = Case == ECase::DetourMomentumRetarget ? FVector::Dist2D(Feet, ProbeStartFeet)
				: FVector::DotProduct(Feet - ProbeStartFeet, Lane.Direction);
			++ProbeSamples;
			MovingAnimSamples += Speed > 25.0;
			if (Anim)
			{
				const FName State = Anim->GetCurrentStateName(Anim->GetStateMachineIndex(Locomotion));
				IdleAnimSamples += State == Idle;
				WalkAnimSamples += State == WalkRun;
			}
		}

		bool NextCase()
		{
			ClearCase();
			Stage = EStage::Prepare;
			FirstContact = -1.0;
			FirstTurnDistance = -1.0;
			MinSeparation = TNumericLimits<double>::Max();
			MinAuthoritySeparation = TNumericLimits<double>::Max();
			MaxLateral = 0.0;
			LargestBodyShift = 0.0;
			ResumeAt = -1.0;
			RemovedAt = -1.0;
			LocalSuccessAt = -1.0;
			StartPlacementAttempts = 0;
			NavLaneRetries = 0;
			FirstRequest = FAIRequestID::InvalidRequest;
			ShiftRequest = FAIRequestID::InvalidRequest;
			Requests.Reset();
			Results.Reset();
			bBodyRemoved = false;
			bAcceptedGoal = false;
			bIssuedStop = false;
			bMeasureAtRest = false;
			bLoggedRemoval = false;
			bSideBodyRelocated = false;
			MomentumBodyMoveAt = -1.0;
			ProbeStartedAt = -1.0;
			ProbeProgress = 0.0;
			MinProbeSpeed = TNumericLimits<double>::Max();
			ProbeSamples = 0;
			MovingAnimSamples = 0;
			IdleAnimSamples = 0;
			WalkAnimSamples = 0;
			RetargetSamplesDone = false;
			bAcceptedShiftGoal = false;
			ShiftPathPoints = 0;
			ShiftFirstPoint = FVector::ZeroVector;
			ClusterWalkFrames = 0;
			ClusterIdleFrames = 0;
			const int32 NextIndex = bDirect && Case == ECase::Visible
				? static_cast<int32>(ECase::Hidden) : static_cast<int32>(Case) + 1;
			Case = static_cast<ECase>(NextIndex);
			if (Case == ECase::DetourMomentumRetarget) Lane = {};
			return (bDirect && NextIndex > static_cast<int32>(ECase::OccupiedHold))
				|| (Suite == EMassReplaySuite::Standard && Case == ECase::DetourControl)
				|| (Suite == EMassReplaySuite::HeldRetarget && Case == ECase::ClusterBypass) || Case == ECase::Count;
		}

		const TCHAR* CaseName() const
		{
			const TCHAR* Names[] = {TEXT("visible"), TEXT("visible_moving"), TEXT("narrow"), TEXT("hidden"),
				TEXT("occupied_resume"), TEXT("occupied_hold"), TEXT("explicit_stop"), TEXT("detour_control"), TEXT("detour_retarget"),
				TEXT("detour_corner_control"), TEXT("detour_corner_retarget"),
				TEXT("detour_momentum_retarget"),
				TEXT("cluster_bypass"), TEXT("cluster_blocked")};
			return Names[static_cast<int32>(Case)];
		}

		bool Update() override
		{
			if (GetCurrentRunTime() > 110.0)
			{
				Test.AddError(FString::Printf(TEXT("Mass click PIE timed out mode=%d direct=%d case=%s stage=%d"),
					static_cast<int32>(Mode), bDirect, CaseName(), static_cast<int32>(Stage)));
				return true;
			}
			UWorld* World = Mode == NM_Standalone ? GEditor->PlayWorld.Get() : FindNetworkPIEWorld(Mode);
			Controller = World ? Cast<AASPlayerController>(World->GetFirstPlayerController()) : nullptr;
			AASPlayerCharacter* Pawn = Controller.IsValid() ? Cast<AASPlayerCharacter>(Controller->GetPawn()) : nullptr;
			AASPlayerCharacter* Authority = Pawn ? FRunGroundClickReplayPIE::FindAuthorityPawn(*Controller, *Pawn) : nullptr;
			if (!Pawn || !Pawn->IsVisualReady() || !Authority || !Authority->IsVisualReady() || World->GetTimeSeconds() < 6.0) return false;
			Following = Controller->FindComponentByClass<UASPlayerGroundPathFollowingComponent>();
			if (!Test.TestNotNull(TEXT("Mass replay has player ground path following"), Following.Get())) return true;
			const double Now = World->GetTimeSeconds();
			const bool bRetargetOnly = Suite == EMassReplaySuite::HeldRetarget;
			const bool bCluster = Suite == EMassReplaySuite::ClusterBypass;
			const bool bMomentum = Case == ECase::DetourMomentumRetarget;
			const bool bClusterBlocked = Case == ECase::ClusterBlocked;
			const TConstArrayView<FVector> FixtureBodies = bMomentum ? MakeArrayView(MomentumBodies) : MakeArrayView(ClusterBodies);
			const float BodyRadius = bCluster || bMomentum ? ClusterBodyRadius : FMassClickBody::Radius;
			const double RadiusSum = Pawn->GetCapsuleComponent()->GetScaledCapsuleRadius() + BodyRadius;
			const bool bPassVisible = bRetargetOnly || Case == ECase::Visible || Case == ECase::VisibleMoving;
			const bool bVisible = bPassVisible || Case == ECase::Narrow || bCluster;
			const bool bOccupiedGoal = Case == ECase::OccupiedResume || Case == ECase::OccupiedHold;
			const bool bHasBody = Case != ECase::ExplicitStop;
			const FString Label = FString::Printf(TEXT("Mass click %s mode=%d direct=%d"), CaseName(), static_cast<int32>(Mode), bDirect);
			if (Stage == EStage::Prepare)
			{
				if (Lane.Length == 0.0)
				{
					if (Now < NextLaneProbe) return false;
					NextLaneProbe = Now + 0.5;
					if (auto* Nav = FNavigationSystem::GetCurrent<UNavigationSystemV1>(World); Nav && !bBuiltNavigation && Now >= 9.0)
					{
						Nav->Build();
						bBuiltNavigation = true;
					}
					if (bCluster)
					{
						Lane = {FVector(7795.12, 8524.67, 0.0), FVector::ForwardVector, 321.88};
					}
					else if (bMomentum)
					{
						Lane = {FVector(7449.44, 8524.67, 0.0), FVector::ForwardVector, 233.25};
					}
					else if (bRetargetOnly)
					{
						// Use the same tested passage, two-body placement and cursor shift in both network worlds.
						Lane = {FVector(550.0, -7350.0, 0.0), FVector(1.0, 1.0, 0.0).GetSafeNormal(), 925.0};
					}
					else if (!FindHoldLane(*Pawn, true, false, Lane, Pawn->GetCapsuleComponent()->GetScaledCapsuleRadius() * 3.2))
					{
						if (GetCurrentRunTime() <= 45.0) return false;
						Test.AddError(Label + TEXT(" requires a walkable lane with space to pass on both sides"));
						return true;
					}
				}
				if (!Test.TestTrue(Label + TEXT(" has a walkable goal and body fixture"),
					GetFloor(*Pawn, Lane.Feet + Lane.Direction * Lane.Length, Goal)
					&& (bOccupiedGoal || bCluster || bMomentum || GetFloor(*Pawn, Lane.Feet + Lane.Direction * (Lane.Length * 0.45), BodyFeet)))) return true;
				if (bOccupiedGoal) BodyFeet = Goal;
				if (bCluster || bMomentum) BodyFeet = FixtureBodies[0];
				InitialBodyFeet = BodyFeet;
				if (!Test.TestTrue(Label + TEXT(" has a local fog visibility mask"), EnsureFixtureFog(*World))) return true;
				if (bDirect && !ColdNavigationLock.IsValid())
				{
					if (auto* Nav = FNavigationSystem::GetCurrent<UNavigationSystemV1>(World))
					{
						Nav->AddNavigationBuildLock(ENavigationBuildLock::Custom);
						Nav->CancelBuild();
						ColdNavigationLock = Nav;
					}
					FGroundClickRepro Repro{};
					Repro.StartFloor = Lane.Feet;
					Repro.Cursor = Goal;
					FRunGroundClickReplayPIE::RemoveLocalNavigation(*Pawn, Repro);
				}
				Controller->StopMovement();
				const bool bFirstPlacement = !PlacedPawn.IsValid();
				if (bFirstPlacement)
				{
					PlacedPawn = Pawn;
					PlacedAuthority = Authority;
					OriginalPawnLocation = Pawn->GetActorLocation();
					OriginalAuthorityLocation = Authority->GetActorLocation();
				}
				if (bFirstPlacement || bMomentum)
				{
					if (auto* Monsters = Authority->GetWorld()->GetSubsystem<UASMassMonsterSubsystem>())
					{
						// Keep this replay deterministic if the actual Ruins2 day spawner ran first.
						const int32 Previous = Monsters->GetManagedMonsterCount();
						Monsters->DestroyAllManagedMonsters();
						UE_LOG(LogASClickMovementPIE, Display,
							TEXT("mass_replay fixture isolation mode=%d direct=%d removed_managed=%d managed_remaining=%d"),
							static_cast<int32>(Mode), bDirect, Previous - Monsters->GetManagedMonsterCount(),
							Monsters->GetManagedMonsterCount());
					}
				}
				PlaceReplayPawns(*Pawn, *Authority);
				if (Case == ECase::Narrow || bClusterBlocked)
				{
					const auto AddLaneWalls = [&](UWorld& WallWorld)
					{
						const double LateralOffset = Pawn->GetCapsuleComponent()->GetScaledCapsuleRadius() + 17.0;
						const double HalfLength = bClusterBlocked ? 750.0 : Lane.Length * 0.51;
						for (const double Sign : {-1.0, 1.0})
						{
							AActor* Wall = SpawnTestWall(WallWorld, Lane, FVector(HalfLength, 8.0, 175.0), Sign * LateralOffset);
							if (!Wall) return false;
							Walls.Add(Wall);
						}
						return true;
					};
					if (!Test.TestTrue(Label + TEXT(" has blocking walls on both sides"),
						AddLaneWalls(*World) && (Pawn == Authority || AddLaneWalls(*Authority->GetWorld())))) return true;
				}
				if (bHasBody && !Test.TestTrue(Label + TEXT(" spawned real Mass bodies in the participating worlds"),
					Body.Spawn(*World, BodyFeet, bVisible, BodyRadius, bMomentum)
					&& (Pawn == Authority || AuthorityBody.Spawn(*Authority->GetWorld(), BodyFeet, bVisible, BodyRadius, bMomentum)))) return true;
				if (bRetargetOnly && !bMomentum)
				{
					// Occupy the two initial sidestep candidates on the opposite side, without covering the centreline.
					const FVector Right = FVector::CrossProduct(FVector::UpVector, Lane.Direction);
					const double Opposite = UsesCornerRetargetLane() ? 1.0 : -1.0;
					const FVector BiasGuess = BodyFeet + Right * (210.0 * Opposite);
					if (!Test.TestTrue(Label + TEXT(" stages the temporary side selection body in both worlds"),
						GetFloor(*Pawn, BiasGuess, SideBodyFeet) && SideBody.Spawn(*World, SideBodyFeet, true)
						&& (Pawn == Authority || AuthoritySideBody.Spawn(*Authority->GetWorld(), SideBodyFeet, true)))) return true;
				}
				if (bCluster || bMomentum)
				{
					for (int32 Index = 0; Index < UE_ARRAY_COUNT(ClusterExtras); ++Index)
					{
						const FVector& Position = FixtureBodies[Index + 1];
						if (!Test.TestTrue(Label + TEXT(" spawned each additional body from the witnessed cluster"),
							ClusterExtras[Index].Spawn(*World, Position, true, BodyRadius)
							&& (Pawn == Authority || AuthorityClusterExtras[Index].Spawn(*Authority->GetWorld(), Position, true, BodyRadius)))) return true;
					}
				}
				Completion = Following->OnRequestFinished.AddLambda([this](FAIRequestID Request, const FPathFollowingResult& Result)
				{
					Requests.Add(Request.GetID());
					Results.Add(Request.GetID(), Result.Code.GetValue());
				});
				Stage = EStage::AwaitSnapshot;
				StageAt = Now;
				return false;
			}

			auto* Query = World->GetSubsystem<UASMassMonsterTargetQuerySubsystem>();
			const FVector Feet = Pawn->GetCharacterMovement()->GetFeetLocation();
			const FVector Right = FVector::CrossProduct(FVector::UpVector, Lane.Direction);
			const double Lateral = FMath::Abs(FVector::DotProduct(Feet - Lane.Feet, Right));
			const double Separation = FVector::Dist2D(Feet, BodyFeet);
			const ASMassMonsterBodyCollision::FBody Probe{BodyFeet, 1.0f, FMassClickBody::Height};
			if (bBodyRemoved && !bLoggedRemoval && Now - RemovedAt >= 0.10)
			{
				bLoggedRemoval = true;
				auto* AuthorityQuery = Authority->GetWorld()->GetSubsystem<UASMassMonsterTargetQuerySubsystem>();
				const bool bStillOccupied = Query && Query->IsBodyOccupied(Probe);
				const bool bAuthorityOccupied = AuthorityQuery && AuthorityQuery->IsBodyOccupied(Probe);
				UE_LOG(LogASClickMovementPIE, Display,
					TEXT("mass_replay removal mode=%d direct=%d case=%s elapsed_s=%.3f local_occupied=%d authority_occupied=%d"),
					static_cast<int32>(Mode), bDirect, CaseName(), Now - RemovedAt, bStillOccupied, bAuthorityOccupied);
				Test.TestTrue(Label + TEXT(" clears the removed body from the local and authoritative snapshots"),
					Query && AuthorityQuery && !bStillOccupied && !bAuthorityOccupied);
			}
			if (Stage == EStage::AwaitSnapshot)
			{
				if (Now - StageAt < 0.3) return false;
				const double LocalStartDelta = FVector::Dist2D(Feet, Lane.Feet);
				const double ServerStartDelta = FVector::Dist2D(Authority->GetCharacterMovement()->GetFeetLocation(), Lane.Feet);
				const bool bExpectedStart = LocalStartDelta <= 4.0 && ServerStartDelta <= 4.0;
				if (!bExpectedStart && Mode == NM_Client && StartPlacementAttempts < 3)
				{
					++StartPlacementAttempts;
					UE_LOG(LogASClickMovementPIE, Display,
						TEXT("mass_replay awaiting server teleport case=%s try=%d client_start_cm=%.1f authority_start_cm=%.1f"),
						CaseName(), StartPlacementAttempts, LocalStartDelta, ServerStartDelta);
					PlaceReplayPawns(*Pawn, *Authority);
					StageAt = Now;
					return false;
				}
				if (bExpectedStart && !bDirect && !HasExactNavGoal(*Pawn))
				{
					if (Now - StageAt < 1.15) return false;
					if (NavLaneRetries++ < 2)
					{
						UE_LOG(LogASClickMovementPIE, Display,
							TEXT("mass_replay exact nav goal unavailable after teleport mode=%d case=%s map_ready_retry=%d goal=%s"),
							static_cast<int32>(Mode), CaseName(), NavLaneRetries, *Goal.ToCompactString());
						ClearCase();
						Lane = {};
						Stage = EStage::Prepare;
						return false;
					}
					Test.AddError(Label + TEXT(" exact goal left the navigation mesh after placing the pawn"));
					return NextCase();
				}
				bool bSnapshotMatches = true;
				if (bHasBody)
				{
					const UCapsuleComponent* Capsule = Pawn->GetCapsuleComponent();
					const ASMassMonsterBodyCollision::FBody PawnBody{Feet, Capsule->GetScaledCapsuleRadius(),
						Capsule->GetScaledCapsuleHalfHeight() * 2.0f};
					const FVector Delta = BodyFeet - Feet;
					double Time = 1.0;
					FVector Normal;
					const bool bOccupied = Query && Query->IsBodyOccupied(Probe);
					const bool bPhysical = Query && Query->FindBodyContact(PawnBody, Delta, Time, Normal);
					Time = 1.0;
					const bool bObservedVisible = Query && Query->FindVisibleBodyContact(PawnBody, Delta, Time, Normal);
					bSnapshotMatches = bOccupied && bPhysical && bObservedVisible == bVisible;
					UE_LOG(LogASClickMovementPIE, Display,
						TEXT("mass_replay fixture mode=%d direct=%d case=%s expected_visible=%d observed_visible=%d occupied=%d contact=%d fixture_fog=%d"),
						static_cast<int32>(Mode), bDirect, CaseName(), bVisible, bObservedVisible, bOccupied, bPhysical,
						FixtureFog.IsValid());
				}
				if (!Test.TestTrue(Label + TEXT(" observed expected visibility and physical body in the Mass snapshot"), bSnapshotMatches)
					|| !Test.TestTrue(Label + TEXT(" local and authority pawns acknowledge their shared starting pose"), bExpectedStart)) return NextCase();
				if (bRetargetOnly && !bMomentum)
				{
					const ASMassMonsterBodyCollision::FBody SideProbe{SideBodyFeet, 1.0f, FMassClickBody::Height};
					const auto* AuthorityQuery = Authority->GetWorld()->GetSubsystem<UASMassMonsterTargetQuerySubsystem>();
					if (!Test.TestTrue(Label + TEXT(" observes the side selection body in both snapshots"),
						Query && AuthorityQuery && Query->IsBodyOccupied(SideProbe) && AuthorityQuery->IsBodyOccupied(SideProbe))) return NextCase();
				}
				if (bCluster || bMomentum)
				{
					const auto* AuthorityQuery = Authority->GetWorld()->GetSubsystem<UASMassMonsterTargetQuerySubsystem>();
					bool bBodiesReady = Query && AuthorityQuery;
					for (const FVector& Position : FixtureBodies)
					{
						const ASMassMonsterBodyCollision::FBody BodyProbe{Position, 1.0f, FMassClickBody::Height};
						bBodiesReady = bBodiesReady && Query->IsBodyOccupied(BodyProbe) && AuthorityQuery->IsBodyOccupied(BodyProbe);
					}
					if (!Test.TestTrue(Label + TEXT(" captures the whole cluster in the local and server body snapshots"), bBodiesReady)) return NextCase();
					if (bCluster && !Test.TestTrue(Label + TEXT(" confirms the occupied direct leg and the expected two-waypoint route availability"),
						AuditMassBypass(*Pawn, *Query, Goal, bClusterBlocked))) return NextCase();
				}
				if (!Test.TestTrue(Label + TEXT(" accepts Enhanced Input"), Controller->SetGroundMoveTestInput(Goal, true))) return NextCase();
				Stage = EStage::Moving;
				StageAt = Now;
				return false;
			}

			const FAIRequestID Current = Following->GetCurrentRequestId();
			if (Current.IsValid())
			{
				Requests.Add(Current.GetID());
				if (!FirstRequest.IsValid())
				{
					FirstRequest = Current;
					const FNavPathSharedPtr Path = Following->GetPath();
					bAcceptedGoal = Path.IsValid() && Path->IsValid() && !Path->IsPartial()
						&& (Path->GetNavigationDataUsed() == nullptr) == bDirect && FVector::Dist2D(Path->GetEndLocation(), Goal) <= 2.0;
				}
				else if ((Stage == EStage::HeldLargeShift || ShiftsHeldGoal()) && Current != FirstRequest && !ShiftRequest.IsValid())
				{
					ShiftRequest = Current;
					const FNavPathSharedPtr Path = Following->GetPath();
					bAcceptedShiftGoal = Path.IsValid() && Path->IsValid() && !Path->IsPartial()
						&& Path->GetNavigationDataUsed() && FVector::Dist2D(Path->GetEndLocation(), ShiftGoal) <= 2.0;
					ShiftPathPoints = Path.IsValid() ? Path->GetPathPoints().Num() : 0;
					if (ShiftPathPoints >= 2) ShiftFirstPoint = Path->GetPathPoints()[1].Location;
				}
			}
			if (Stage == EStage::Moving)
			{
				if (bMomentum)
				{
					for (int32 Index = 1; Index < FixtureBodies.Num(); ++Index)
					{
						MinSeparation = FMath::Min(MinSeparation, FVector::Dist2D(Feet, FixtureBodies[Index]));
						MinAuthoritySeparation = FMath::Min(MinAuthoritySeparation,
							FVector::Dist2D(Authority->GetCharacterMovement()->GetFeetLocation(), FixtureBodies[Index]));
					}
				}
				if (bCluster)
				{
					const FVector ServerFeet = Authority->GetCharacterMovement()->GetFeetLocation();
					for (const FVector& Position : ClusterBodies)
					{
						MinSeparation = FMath::Min(MinSeparation, FVector::Dist2D(Feet, Position));
						MinAuthoritySeparation = FMath::Min(MinAuthoritySeparation, FVector::Dist2D(ServerFeet, Position));
					}
					const UAnimInstance* Anim = Pawn->GetMesh()->GetAnimInstance();
					if (Anim && Current.IsValid() && FVector::Dist2D(Feet, Goal) > 60.0)
					{
						const FName State = Anim->GetCurrentStateName(Anim->GetStateMachineIndex(Locomotion));
						ClusterWalkFrames += State == WalkRun;
						ClusterIdleFrames += ClusterWalkFrames > 0 && State == Idle;
					}
				}
				if (bRetargetOnly && (!Query || !(bMomentum ? UpdateMomentumRetarget(*Pawn, *Authority, *Query, Feet, Now)
					: UpdateHeldDetourReplay(*Pawn, *Authority, *Query, Feet, Right, Now))))
				{
					Test.AddError(Label + TEXT(" could not confirm the planned geometry and movement state before retargeting"));
					return NextCase();
				}
				if (bHasBody && !bBodyRemoved)
				{
					MinSeparation = FMath::Min(MinSeparation, Separation);
					MinAuthoritySeparation = FMath::Min(MinAuthoritySeparation,
						FVector::Dist2D(Authority->GetCharacterMovement()->GetFeetLocation(), BodyFeet));
					MaxLateral = FMath::Max(MaxLateral, Lateral);
					if (FirstTurnDistance < 0.0 && Lateral >= 8.0) FirstTurnDistance = Separation;
					if (FirstContact < 0.0 && Separation <= RadiusSum + 5.0) FirstContact = Now;
				}
				if (Case == ECase::VisibleMoving)
				{
					const double Shift = FMath::Clamp((Now - StageAt) * 84.0, 0.0, 38.0);
					BodyFeet = InitialBodyFeet + Right * Shift;
					Body.MoveTo(BodyFeet);
					AuthorityBody.MoveTo(BodyFeet);
					LargestBodyShift = FMath::Max(LargestBodyShift, Shift);
				}
				const FAIRequestID GoalRequest = ShiftsHeldGoal() ? ShiftRequest : FirstRequest;
				const auto* Result = GoalRequest.IsValid() ? Results.Find(GoalRequest.GetID()) : nullptr;
				if (Case == ECase::ExplicitStop && !bIssuedStop && FVector::Dist2D(Feet, Lane.Feet) >= 200.0)
				{
					bIssuedStop = true;
					Controller->StopMovement();
					Stage = EStage::HeldAfterFinish;
					StageAt = Now;
					HeldLocation = Feet;
					return false;
				}
				if ((Case == ECase::Hidden || Case == ECase::OccupiedResume) && !bBodyRemoved
					&& FirstContact >= 0.0 && Now - FirstContact >= 0.19 && Current.IsValid())
				{
					RemoveObstruction(Now);
					Controller->SetGroundMoveTestInput(Goal, false);
				}
				if (Case == ECase::Narrow && !bBodyRemoved && Current.IsValid())
				{
					const UCharacterMovementComponent& Movement = *Pawn->GetCharacterMovement();
					if (ResumeAt < 0.0 && Movement.Velocity.Size2D() < 10.0
						&& FVector::Dist2D(Feet, Lane.Feet) > 80.0 && Separation <= RadiusSum + 170.0)
					{
						ResumeAt = Now + 0.2;
					}
					if (ResumeAt >= 0.0 && Now >= ResumeAt)
					{
						RemoveObstruction(Now);
						Controller->SetGroundMoveTestInput(Goal, false);
					}
				}
				if (!Result && Now - StageAt < 4.5) return false;

				const EPathFollowingResult::Type Code = Result ? *Result : EPathFollowingResult::Invalid;
				const double GoalDistance = FVector::Dist2D(Feet, Goal);
				const FVector AuthorityFeet = Authority->GetCharacterMovement()->GetFeetLocation();
				const double AuthorityDistance = FVector::Dist2D(AuthorityFeet, Goal);
				const bool bServerArrived = HasAuthorityArrived(*Pawn, *Authority);
				if (Code == EPathFollowingResult::Success && Mode == NM_Client && !bServerArrived)
				{
					if (LocalSuccessAt < 0.0) LocalSuccessAt = Now;
					if (Now - LocalSuccessAt < 0.65) return false;
				}
				const double Waited = FirstContact >= 0.0 ? Now - FirstContact : -1.0;
				UE_LOG(LogASClickMovementPIE, Display,
					TEXT("mass_replay mode=%d direct=%d case=%s requests=%d code=%d goal_cm=%.1f authority_goal_cm=%.1f min_sep=%.1f authority_sep=%.1f radius_sum=%.1f lateral=%.1f first_turn_sep=%.1f since_contact_s=%.3f removed=%d body_shift_cm=%.1f network_delta_cm=%.1f settle_s=%.3f"),
					static_cast<int32>(Mode), bDirect, CaseName(), Requests.Num(), static_cast<int32>(Code), GoalDistance, AuthorityDistance,
					MinSeparation, MinAuthoritySeparation, RadiusSum, MaxLateral, FirstTurnDistance, Waited, bBodyRemoved, LargestBodyShift,
					FVector::Dist2D(Feet, AuthorityFeet), LocalSuccessAt < 0.0 ? 0.0 : Now - LocalSuccessAt);
				if (bRetargetOnly)
				{
					const bool bRetarget = ShiftsHeldGoal();
					const auto* FirstResult = FirstRequest.IsValid() ? Results.Find(FirstRequest.GetID()) : nullptr;
					UE_LOG(LogASClickMovementPIE, Display,
						TEXT("mass_held_retarget result mode=%d case=%s sample_frames=%d moving_anim=%d walk=%d idle=%d min_speed=%.1f probe_progress_cm=%.1f requests=%d original=%u replacement=%u accepted=%d replacement_points=%d first_point=%s"),
						static_cast<int32>(Mode), CaseName(), ProbeSamples, MovingAnimSamples, WalkAnimSamples, IdleAnimSamples,
						MinProbeSpeed, ProbeProgress, Requests.Num(), FirstRequest.GetID(), ShiftRequest.GetID(), bAcceptedShiftGoal,
						ShiftPathPoints, *ShiftFirstPoint.ToCompactString());
					Test.TestTrue(Label + TEXT(" preserves the expected original and held replacement requests"), bAcceptedGoal
						&& Requests.Num() == (bRetarget ? 2 : 1)
						&& (!bRetarget || (bAcceptedShiftGoal && FirstResult && *FirstResult == EPathFollowingResult::Aborted)));
					if (Case == ECase::DetourCornerRetarget)
					{
						Test.TestTrue(Label + TEXT(" reproduces the three-point replacement and its earlier corner"),
							ShiftPathPoints == 3 && FVector::Dist2D(ShiftFirstPoint, FVector(988.0, -6916.0, 0.0)) <= 25.0);
					}
					if (bMomentum)
					{
						Test.TestTrue(Label + TEXT(" the approaching body moved and neither pawn reached body contact"),
							LargestBodyShift >= 30.0 && MinSeparation > RadiusSum + 0.25 && MinAuthoritySeparation > RadiusSum + 0.25);
					}
					Test.TestTrue(Label + TEXT(" continues moving and stays in locomotion throughout the held cursor change"),
						ProbeSamples >= 6 && MinProbeSpeed > 25.0 && ProbeProgress > 75.0
						&& MovingAnimSamples == ProbeSamples && IdleAnimSamples == 0 && WalkAnimSamples == ProbeSamples);
				}
				else
				{
					Test.TestTrue(Label + TEXT(" keeps one request with the original goal"), bAcceptedGoal && Requests.Num() == 1);
				}
				if (bCluster)
				{
					UE_LOG(LogASClickMovementPIE, Display,
						TEXT("mass_cluster result mode=%d case=%s request=%u result=%d elapsed_s=%.3f walk=%d idle_after_walk=%d lateral_cm=%.1f local_clearance_cm=%.1f authority_clearance_cm=%.1f"),
						static_cast<int32>(Mode), CaseName(), FirstRequest.GetID(), static_cast<int32>(Code), Now - StageAt,
						ClusterWalkFrames, ClusterIdleFrames, MaxLateral, MinSeparation - RadiusSum, MinAuthoritySeparation - RadiusSum);
					Test.TestTrue(Label + TEXT(" preserves physical Mass clearance locally and on the server"),
						MinSeparation >= RadiusSum - 3.0 && MinAuthoritySeparation >= RadiusSum - 3.0);
					if (bClusterBlocked)
					{
						Test.TestTrue(Label + TEXT(" waits then finishes Blocked with both sides physically closed"),
							Code == EPathFollowingResult::Blocked && Now - StageAt >= 0.70 && Now - StageAt <= 1.55 && MaxLateral <= 12.0);
						if (Code != EPathFollowingResult::Blocked) return NextCase();
						Stage = EStage::HeldAfterFinish;
						StageAt = Now;
						HeldLocation = Feet;
						return false;
					}
					Test.TestTrue(Label + TEXT(" takes the open side and maintains locomotion through the bypass"),
						MaxLateral >= 150.0 && ClusterWalkFrames >= 8 && ClusterIdleFrames == 0);
				}
				if (bPassVisible)
				{
					Test.TestTrue(Label + TEXT(" steers aside before body contact"), FirstTurnDistance > RadiusSum + 6.0 && MaxLateral > 35.0);
				}
				if (Case == ECase::VisibleMoving)
				{
					Test.TestTrue(Label + TEXT(" encountered a moving Mass body"), LargestBodyShift >= 25.0);
				}
				if (Case == ECase::Narrow)
				{
					Test.TestTrue(Label + TEXT(" waits with both sides blocked and resumes as the passage opens"),
						bBodyRemoved && MaxLateral < 12.0 && MinSeparation >= RadiusSum - 3.0 && MinAuthoritySeparation >= RadiusSum - 3.0);
				}
				if (Case == ECase::Hidden || Case == ECase::OccupiedResume || Case == ECase::OccupiedHold)
				{
					Test.TestTrue(Label + TEXT(" reaches physical contact without proactive steering or penetration"),
						FirstContact >= 0.0 && MaxLateral < 12.0 && MinSeparation >= RadiusSum - 3.0 && MinAuthoritySeparation >= RadiusSum - 3.0);
				}
				if (Case == ECase::OccupiedHold)
				{
					Test.TestTrue(Label + TEXT(" waits then returns Blocked near the 0.75 s limit"),
						Code == EPathFollowingResult::Blocked && Waited >= 0.60 && Waited <= 1.02);
					if (Code != EPathFollowingResult::Blocked) return NextCase();
					RemoveObstruction(Now);
					Stage = EStage::HeldAfterFinish;
					StageAt = Now;
					HeldLocation = Feet;
					return false;
				}
				if (Case == ECase::Hidden || Case == ECase::OccupiedResume)
				{
					Test.TestTrue(Label + TEXT(" resumes the original request after the body vacates"), bBodyRemoved);
				}
				Test.TestTrue(Label + TEXT(" reaches the same surface with client and server within tolerance"),
					Code == EPathFollowingResult::Success && GoalDistance <= 15.0 && bServerArrived
					&& FMath::Abs(Pawn->GetCharacterMovement()->CurrentFloor.HitResult.ImpactPoint.Z - Goal.Z) <= 3.0);
				return NextCase();
			}

			if (Stage == EStage::HeldAfterFinish)
			{
				if (bIssuedStop && !bMeasureAtRest)
				{
					if (Pawn->GetCharacterMovement()->Velocity.Size2D() > 5.0 && Now - StageAt < 0.4) return false;
					Test.TestTrue(Label + TEXT(" brakes to a stop after explicit movement cancellation"),
						Pawn->GetCharacterMovement()->Velocity.Size2D() <= 5.0);
					bMeasureAtRest = true;
					StageAt = Now;
					HeldLocation = Feet;
					return false;
				}
				if (Now - StageAt < 0.40) return false;
				const double MovedWhileHeld = FVector::Dist2D(Feet, HeldLocation);
				UE_LOG(LogASClickMovementPIE, Display,
					TEXT("mass_replay hold mode=%d direct=%d case=%s requests=%d active=%d moved_cm=%.1f"),
					static_cast<int32>(Mode), bDirect, CaseName(), Requests.Num(), Current.IsValid(), MovedWhileHeld);
				Test.TestTrue(Label + TEXT(" the same held cursor never creates a replacement"),
					bAcceptedGoal && FirstRequest.IsValid() && Requests.Num() == 1 && !Current.IsValid() && MovedWhileHeld <= 8.0);
				if (bClusterBlocked) return NextCase();
				if (Case == ECase::OccupiedHold)
				{
					Controller->SetGroundMoveTestInput(Goal - Lane.Direction * 20.0, true);
					Stage = EStage::HeldSmallShift;
					StageAt = Now;
					return false;
				}
				Controller->SetGroundMoveTestInput(Goal, false);
				Stage = EStage::Released;
				StageAt = Now;
				return false;
			}
			if (Stage == EStage::HeldSmallShift)
			{
				if (Now - StageAt < 0.20) return false;
				Test.TestTrue(Label + TEXT(" a 20 cm held cursor change does not restart the blocked request"),
					Requests.Num() == 1 && !Current.IsValid());
				ShiftGoal = Goal - Lane.Direction * 50.0;
				Controller->SetGroundMoveTestInput(ShiftGoal, true);
				Stage = EStage::HeldLargeShift;
				StageAt = Now;
				return false;
			}
			if (Stage == EStage::HeldLargeShift)
			{
				const auto* ShiftResult = ShiftRequest.IsValid() ? Results.Find(ShiftRequest.GetID()) : nullptr;
				if (!ShiftResult && Now - StageAt < 3.0) return false;
				UE_LOG(LogASClickMovementPIE, Display,
					TEXT("mass_replay retarget mode=%d direct=%d requests=%d shift_request=%u shift_goal_cm=%.1f"),
					static_cast<int32>(Mode), bDirect, Requests.Num(), ShiftRequest.GetID(), FVector::Dist2D(Feet, ShiftGoal));
				Test.TestTrue(Label + TEXT(" a 50 cm held cursor change starts one new request"),
					Requests.Num() == 2 && ShiftResult && *ShiftResult == EPathFollowingResult::Success
					&& FVector::Dist2D(Feet, ShiftGoal) <= 15.0);
				Controller->SetGroundMoveTestInput(Goal, false);
				Stage = EStage::Released;
				StageAt = Now;
				return false;
			}
			if (Stage == EStage::Released)
			{
				if (Now - StageAt < 0.10) return false;
				Controller->SetGroundMoveTestInput(Goal, true);
				Stage = EStage::FreshClick;
				StageAt = Now;
				LocalSuccessAt = -1.0;
				return false;
			}
			if (Now - StageAt < 0.15) return false;
			Controller->SetGroundMoveTestInput(Goal, false);
			const int32 ExpectedRequests = Case == ECase::OccupiedHold ? 3 : 2;
			if (Now - StageAt < 4.0 && (Current.IsValid() || Requests.Num() < ExpectedRequests)) return false;
			bool bFreshSucceeded = false;
			for (const auto& Result : Results)
			{
				if (Result.Key != FirstRequest.GetID() && Result.Key != ShiftRequest.GetID()
					&& Result.Value == EPathFollowingResult::Success) bFreshSucceeded = true;
			}
			const bool bServerArrived = HasAuthorityArrived(*Pawn, *Authority);
			if (bFreshSucceeded && Mode == NM_Client && !bServerArrived)
			{
				if (LocalSuccessAt < 0.0) LocalSuccessAt = Now;
				if (Now - LocalSuccessAt < 0.65) return false;
			}
			Test.TestTrue(Label + TEXT(" a fresh press creates exactly one successful request after release"),
				Requests.Num() == ExpectedRequests && Results.Contains(FirstRequest.GetID()) && bFreshSucceeded
				&& FVector::Dist2D(Feet, Goal) <= 15.0 && bServerArrived);
			return NextCase();
		}

		FAutomationTestBase& Test;
		ENetMode Mode;
		bool bDirect;
		EMassReplaySuite Suite;
		ECase Case;
		EStage Stage = EStage::Prepare;
		FMoveFixture Lane;
		FVector Goal = FVector::ZeroVector;
		FVector BodyFeet = FVector::ZeroVector;
		FVector InitialBodyFeet = FVector::ZeroVector;
		FVector HeldLocation = FVector::ZeroVector;
		FVector ShiftGoal = FVector::ZeroVector;
		FMassClickBody Body;
		FMassClickBody AuthorityBody;
		FMassClickBody SideBody;
		FMassClickBody AuthoritySideBody;
		FMassClickBody ClusterExtras[UE_ARRAY_COUNT(ClusterBodies) - 1];
		FMassClickBody AuthorityClusterExtras[UE_ARRAY_COUNT(ClusterBodies) - 1];
		int32 ClusterWalkFrames = 0;
		int32 ClusterIdleFrames = 0;
		FVector SideBodyFeet = FVector::ZeroVector;
		FVector ProbeStartFeet = FVector::ZeroVector;
		TWeakObjectPtr<AASPlayerController> Controller;
		TWeakObjectPtr<AASFogOfWarManager> FixtureFog;
		TWeakObjectPtr<AASFogOfWarManager> PreviousFog;
		TWeakObjectPtr<AASPlayerCharacter> PlacedPawn;
		TWeakObjectPtr<AASPlayerCharacter> PlacedAuthority;
		FVector OriginalPawnLocation = FVector::ZeroVector;
		FVector OriginalAuthorityLocation = FVector::ZeroVector;
		TWeakObjectPtr<UASPlayerGroundPathFollowingComponent> Following;
		TWeakObjectPtr<UNavigationSystemV1> ColdNavigationLock;
		FDelegateHandle Completion;
		FAIRequestID FirstRequest = FAIRequestID::InvalidRequest;
		FAIRequestID ShiftRequest = FAIRequestID::InvalidRequest;
		TArray<TWeakObjectPtr<AActor>> Walls;
		TSet<uint32> Requests;
		TMap<uint32, EPathFollowingResult::Type> Results;
		double NextLaneProbe = 0.0;
		double StageAt = 0.0;
		double ProbeStartedAt = -1.0;
		double MomentumBodyMoveAt = -1.0;
		double ProbeProgress = 0.0;
		double MinProbeSpeed = TNumericLimits<double>::Max();
		int32 ProbeSamples = 0;
		int32 MovingAnimSamples = 0;
		int32 IdleAnimSamples = 0;
		int32 WalkAnimSamples = 0;
		bool bSideBodyRelocated = false;
		bool RetargetSamplesDone = false;
		bool bAcceptedShiftGoal = false;
		int32 ShiftPathPoints = 0;
		FVector ShiftFirstPoint = FVector::ZeroVector;
		double FirstContact = -1.0;
		double FirstTurnDistance = -1.0;
		double MinSeparation = TNumericLimits<double>::Max();
		double MinAuthoritySeparation = TNumericLimits<double>::Max();
		double MaxLateral = 0.0;
		double LargestBodyShift = 0.0;
		double ResumeAt = -1.0;
		double RemovedAt = -1.0;
		double LocalSuccessAt = -1.0;
		int32 StartPlacementAttempts = 0;
		int32 NavLaneRetries = 0;
		bool bBuiltNavigation = false;
		bool bBodyRemoved = false;
		bool bAcceptedGoal = false;
		bool bIssuedStop = false;
		bool bMeasureAtRest = false;
		bool bLoggedRemoval = false;
	};

	template <typename Command, typename... Args>
	bool QueueClickMovementPIE(FAutomationTestBase& Test, Args&&... CommandArgs)
	{
		if (!GEditor || GEditor->PlayWorld)
		{
			Test.AddError(TEXT("The click movement verification requires an editor with no existing PIE session."));
			return false;
		}
		ADD_LATENT_AUTOMATION_COMMAND(FEditorLoadMap(RuinsMap));
		ADD_LATENT_AUTOMATION_COMMAND(FStartPIECommand(false));
		ADD_LATENT_AUTOMATION_COMMAND(Command(Test, Forward<Args>(CommandArgs)...));
		ADD_LATENT_AUTOMATION_COMMAND(FEndPlayMapCommand());
		return true;
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FASClickMovementPIETest, "ApocalypseSurvival.Movement.ClickMovementPIE",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FASClickMovementPIETest::RunTest(const FString& Parameters)
{
	return QueueClickMovementPIE<FRunClickMovementPIE>(*this, false);
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FASNavReadyClickMovementPIETest, "ApocalypseSurvival.Movement.NavReadyClickMovementPIE",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FASNavReadyClickMovementPIETest::RunTest(const FString& Parameters)
{
	return QueueClickMovementPIE<FRunClickMovementPIE>(*this, true);
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FASCarClickMovementPIETest, "ApocalypseSurvival.Movement.CarClickMovementPIE",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FASCarClickMovementPIETest::RunTest(const FString& Parameters)
{
	return QueueClickMovementPIE<FRunGroundClickReplayPIE>(*this, MakeArrayView(CarClickRepros));
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FASCarFarSideClickMovementPIETest, "ApocalypseSurvival.Movement.CarFarSideClickMovementPIE",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FASCarFarSideClickMovementPIETest::RunTest(const FString& Parameters)
{
	return QueueClickMovementPIE<FRunGroundClickReplayPIE>(*this, MakeArrayView(CarFarSideClickRepros));
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FASCarBeforeNavigationClickMovementPIETest, "ApocalypseSurvival.Movement.CarBeforeNavigationClickMovementPIE",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FASCarBeforeNavigationClickMovementPIETest::RunTest(const FString& Parameters)
{
	return QueueClickMovementPIE<FRunGroundClickReplayPIE>(*this, MakeArrayView(CarBeforeNavigationClickRepros), true);
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FASWallBeforeNavigationClickMovementPIETest, "ApocalypseSurvival.Movement.WallBeforeNavigationClickMovementPIE",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FASWallBeforeNavigationClickMovementPIETest::RunTest(const FString& Parameters)
{
	return QueueClickMovementPIE<FRunGroundClickReplayPIE>(*this, MakeArrayView(WallBeforeNavigationClickRepros), true);
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FASSkillApproachPIETest, "ApocalypseSurvival.Movement.SkillApproachPIE",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FASSkillApproachPIETest::RunTest(const FString& Parameters)
{
	return QueueClickMovementPIE<FRunSkillApproachPIE>(*this);
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FASGroundMoveInterruptionPIETest, "ApocalypseSurvival.Movement.GroundMoveInterruptionPIE",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FASGroundMoveInterruptionPIETest::RunTest(const FString& Parameters)
{
	return QueueClickMovementPIE<FRunGroundMoveInterruptionPIE>(*this);
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FASRoomClickMovementPIETest, "ApocalypseSurvival.Movement.RoomClickMovementPIE",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FASRoomClickMovementPIETest::RunTest(const FString& Parameters)
{
	return QueueClickMovementPIE<FRunGroundClickReplayPIE>(*this, MakeArrayView(RoomClickRepros));
}

static bool QueueNetworkGroundClickReplay(FAutomationTestBase& Test, TConstArrayView<FGroundClickRepro> Replay,
	bool bRequireColdNavigation, bool bEmulateNetwork = false)
{
	if (!GEditor || GEditor->PlayWorld)
	{
		Test.AddError(TEXT("The click movement verification requires an editor with no existing PIE session."));
		return false;
	}
	ADD_LATENT_AUTOMATION_COMMAND(FEditorLoadMap(LobbyMap));
	ADD_LATENT_AUTOMATION_COMMAND(FStartNetworkClickPIE());
	ADD_LATENT_AUTOMATION_COMMAND(FTravelNetworkClickPIE(Test));
	if (bEmulateNetwork) ADD_LATENT_AUTOMATION_COMMAND(FConfigureGroundClickNetworkImpairment(Test));
	ADD_LATENT_AUTOMATION_COMMAND(FRunGroundClickReplayPIE(Test, Replay, bRequireColdNavigation, NM_ListenServer, bEmulateNetwork));
	ADD_LATENT_AUTOMATION_COMMAND(FRunGroundClickReplayPIE(Test, Replay, bRequireColdNavigation, NM_Client));
	ADD_LATENT_AUTOMATION_COMMAND(FEndPlayMapCommand());
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FASNetworkColdClickMovementPIETest, "ApocalypseSurvival.Movement.NetworkColdClickMovementPIE",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FASNetworkColdClickMovementPIETest::RunTest(const FString& Parameters)
{
	return QueueNetworkGroundClickReplay(*this, TConstArrayView<FGroundClickRepro>(&OutdoorColdRepro, 1), true);
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FASNetworkImpairedClickMovementPIETest, "ApocalypseSurvival.Movement.NetworkImpairedClickMovementPIE",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FASNetworkImpairedClickMovementPIETest::RunTest(const FString& Parameters)
{
	return QueueNetworkGroundClickReplay(*this, TConstArrayView<FGroundClickRepro>(&OutdoorColdRepro, 1), true, true);
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FASNetworkRoomClickMovementPIETest, "ApocalypseSurvival.Movement.NetworkRoomClickMovementPIE",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FASNetworkRoomClickMovementPIETest::RunTest(const FString& Parameters)
{
	return QueueNetworkGroundClickReplay(*this, MakeArrayView(NetworkRoomClickRepros), false);
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FASMassClickMovementPIETest, "ApocalypseSurvival.Movement.MassClickMovementPIE",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FASMassClickMovementPIETest::RunTest(const FString& Parameters)
{
	return QueueClickMovementPIE<FRunMassGroundClickPIE>(*this, NM_Standalone);
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FASMassDirectClickMovementPIETest, "ApocalypseSurvival.Movement.MassDirectClickMovementPIE",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FASMassDirectClickMovementPIETest::RunTest(const FString& Parameters)
{
	return QueueClickMovementPIE<FRunMassGroundClickPIE>(*this, NM_Standalone, true);
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FASNetworkMassClickMovementPIETest, "ApocalypseSurvival.Movement.NetworkMassClickMovementPIE",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FASNetworkMassClickMovementPIETest::RunTest(const FString& Parameters)
{
	if (!GEditor || GEditor->PlayWorld)
	{
		AddError(TEXT("The Mass click movement verification requires an editor with no existing PIE session."));
		return false;
	}
	ADD_LATENT_AUTOMATION_COMMAND(FEditorLoadMap(LobbyMap));
	ADD_LATENT_AUTOMATION_COMMAND(FStartNetworkClickPIE());
	ADD_LATENT_AUTOMATION_COMMAND(FTravelNetworkClickPIE(*this));
	ADD_LATENT_AUTOMATION_COMMAND(FRunMassGroundClickPIE(*this, NM_ListenServer));
	ADD_LATENT_AUTOMATION_COMMAND(FRunMassGroundClickPIE(*this, NM_Client));
	ADD_LATENT_AUTOMATION_COMMAND(FEndPlayMapCommand());
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FASNetworkMassHeldRetargetPIETest, "ApocalypseSurvival.Movement.NetworkMassHeldRetargetPIE",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FASNetworkMassHeldRetargetPIETest::RunTest(const FString& Parameters)
{
	if (!GEditor || GEditor->PlayWorld)
	{
		AddError(TEXT("The held Mass retarget verification requires an editor with no existing PIE session."));
		return false;
	}
	ADD_LATENT_AUTOMATION_COMMAND(FEditorLoadMap(LobbyMap));
	ADD_LATENT_AUTOMATION_COMMAND(FStartNetworkClickPIE());
	ADD_LATENT_AUTOMATION_COMMAND(FTravelNetworkClickPIE(*this));
	ADD_LATENT_AUTOMATION_COMMAND(FRunMassGroundClickPIE(*this, NM_ListenServer, false, EMassReplaySuite::HeldRetarget));
	ADD_LATENT_AUTOMATION_COMMAND(FRunMassGroundClickPIE(*this, NM_Client, false, EMassReplaySuite::HeldRetarget));
	ADD_LATENT_AUTOMATION_COMMAND(FEndPlayMapCommand());
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FASNetworkMassClusterBypassPIETest, "ApocalypseSurvival.Movement.NetworkMassClusterBypassPIE",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FASNetworkMassClusterBypassPIETest::RunTest(const FString& Parameters)
{
	if (!GEditor || GEditor->PlayWorld)
	{
		AddError(TEXT("The Mass cluster bypass verification requires an editor with no existing PIE session."));
		return false;
	}
	ADD_LATENT_AUTOMATION_COMMAND(FEditorLoadMap(LobbyMap));
	ADD_LATENT_AUTOMATION_COMMAND(FStartNetworkClickPIE());
	ADD_LATENT_AUTOMATION_COMMAND(FTravelNetworkClickPIE(*this));
	ADD_LATENT_AUTOMATION_COMMAND(FRunMassGroundClickPIE(*this, NM_ListenServer, false, EMassReplaySuite::ClusterBypass));
	ADD_LATENT_AUTOMATION_COMMAND(FRunMassGroundClickPIE(*this, NM_Client, false, EMassReplaySuite::ClusterBypass));
	ADD_LATENT_AUTOMATION_COMMAND(FEndPlayMapCommand());
	return true;
}

#endif
