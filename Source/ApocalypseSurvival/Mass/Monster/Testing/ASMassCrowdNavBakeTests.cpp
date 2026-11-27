#if WITH_DEV_AUTOMATION_TESTS && WITH_EDITOR

#include "Mass/Monster/Crowd/ASMassCrowdFieldSubsystem.h"
#include "Mass/Monster/Crowd/ASMassCrowdNavMeshBaker.h"
#include "Mass/Monster/Crowd/ASMassCrowdSettings.h"
#include "Mass/Monster/Crowd/ASMassCrowdTypes.h"
#include "Mass/Monster/Subsystems/ASMonsterTargetSubsystem.h"
#include "Mass/Monster/Testing/ASMassCrowdNavBakeTestProbe.h"

#include "Components/SceneComponent.h"
#include "Engine/Engine.h"
#include "Engine/World.h"
#include "GameFramework/Actor.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/PlayerController.h"
#include "Items/Use/ASBarricadeActor.h"
#include "MassSimulationSubsystem.h"
#include "Misc/AutomationTest.h"
#include "NavAreas/NavArea_Null.h"
#include "NavModifierComponent.h"
#include "NavigationSystem.h"
#include "Templates/UnrealTemplate.h"
#include "Tests/AutomationCommon.h"
#include "UObject/StrongObjectPtr.h"

namespace ASMassCrowdNavBakeTests
{
	constexpr TCHAR MapPath[] = TEXT("/Game/ApocalypseSurvival/Tests/MassBenchmark/Map_MassMonster_FunctionalTest");
	constexpr TCHAR MapName[] = TEXT("Map_MassMonster_FunctionalTest");
	constexpr double TimeoutSeconds = 60.0;
	constexpr int32 ContinuityCycles = 10;
	constexpr double BarricadeObservationSeconds = 0.5;
	const FVector PlacementExtent(20.0, 100.0, 60.0);

	enum class EScenario
	{
		TileQuery,
		TileRefChanges,
		BarricadeNoRefChanges,
		EventOrder,
		FieldContinuity
	};

	UWorld* FindTestWorld()
	{
		for (const FWorldContext& Context : GEngine->GetWorldContexts())
		{
			UWorld* World = Context.World();
			if (World && World->IsGameWorld() && World->GetNetMode() != NM_Client
				&& World->GetMapName().EndsWith(MapName) && World->HasBegunPlay())
			{
				return World;
			}
		}
		return nullptr;
	}

	FIntPoint CacheTileAt(const FVector& Point, const float CellSize)
	{
		const double TileSizeCm = CellSize * ASMassCrowd::CacheTileSize;
		return FIntPoint(FMath::FloorToInt(Point.X / TileSizeCm), FMath::FloorToInt(Point.Y / TileSizeCm));
	}

	FString FormatTileRefs(const TConstArrayView<FNavTileRef> Refs)
	{
		return FString::JoinBy(Refs, TEXT(", "), [](const FNavTileRef Ref)
		{
			return LexToString(static_cast<uint64>(Ref));
		});
	}

	bool CheckTileQuery(FAutomationTestBase& Test, const ARecastNavMesh& NavMesh, const float CellSize,
		const float PlaneTolerance)
	{
		TArray<FNavTileRef> AllRefs;
		NavMesh.GetAllNavMeshTiles(AllRefs);
		TSet<FIntPoint> TestedTiles;
		const double TileSizeCm = CellSize * ASMassCrowd::CacheTileSize;
		for (const FNavTileRef Ref : AllRefs)
		{
			const FBox RefBounds = NavMesh.GetNavMeshTileBounds(Ref);
			if (!RefBounds.IsValid)
			{
				continue;
			}
			const FIntPoint Tile = CacheTileAt(RefBounds.GetCenter(), CellSize);
			if (TestedTiles.Contains(Tile))
			{
				continue;
			}
			TestedTiles.Add(Tile);
			FASCrowdNavTile Baked;
			if (!Test.TestTrue(TEXT("Cache tile bakes"), ASMassCrowdNavMeshBaker::BakeTile(NavMesh, Tile,
				CellSize, RefBounds.GetCenter().Z, PlaneTolerance, Baked)))
			{
				return false;
			}
			const FVector2D Min(Tile.X * TileSizeCm, Tile.Y * TileSizeCm);
			const FVector2D Max = Min + FVector2D(TileSizeCm, TileSizeCm);
			TArray<FNavTileRef> Expected;
			for (const FNavTileRef Candidate : AllRefs)
			{
				const FBox Bounds = NavMesh.GetNavMeshTileBounds(Candidate);
				if (Bounds.IsValid && Bounds.Min.X < Max.X && Bounds.Max.X > Min.X
					&& Bounds.Min.Y < Max.Y && Bounds.Max.Y > Min.Y)
				{
					Expected.Add(Candidate);
				}
			}
			Expected.Sort([](const FNavTileRef Left, const FNavTileRef Right)
			{
				return static_cast<uint64>(Left) < static_cast<uint64>(Right);
			});
			Test.AddInfo(FString::Printf(TEXT("TileQuery tile %s expected %d refs [%s], baked %d refs [%s]."),
				*Tile.ToString(), Expected.Num(), *FormatTileRefs(Expected), Baked.SourceRefs.Num(),
				*FormatTileRefs(Baked.SourceRefs)));
			Test.TestTrue(FString::Printf(TEXT("Cache tile %s has exactly the overlapping Recast references"),
				*Tile.ToString()), Expected == Baked.SourceRefs);
			if (TestedTiles.Num() == 3)
			{
				return true;
			}
		}
		return Test.TestEqual(TEXT("Map contains three distinct cache tiles"), TestedTiles.Num(), 3);
	}

	bool FindPlacement(UWorld& World, const ARecastNavMesh& NavMesh, const FVector& Origin,
		const double MinDistance, const double MaxDistance, FVector& OutLocation)
	{
		TArray<FNavTileRef> AllRefs;
		NavMesh.GetAllNavMeshTiles(AllRefs);
		const FCollisionShape Shape = FCollisionShape::MakeBox(PlacementExtent);
		const double MinDistanceSq = FMath::Square(MinDistance);
		const double MaxDistanceSq = FMath::Square(MaxDistance);
		double ClosestDistanceSq = MaxDistanceSq;
		for (const FNavTileRef TileRef : AllRefs)
		{
			TArray<FNavPoly> Polys;
			NavMesh.GetPolysInTile(TileRef, Polys);
			for (const FNavPoly& Poly : Polys)
			{
				const double DistanceSq = FVector::DistSquared2D(Poly.Center, Origin);
				if (DistanceSq < MinDistanceSq || DistanceSq >= ClosestDistanceSq || FMath::Abs(Poly.Center.Z - Origin.Z) > 200)
				{
					continue;
				}
				const FVector Location = Poly.Center + FVector(0.0, 0.0, PlacementExtent.Z + 5.0);
				if (!World.OverlapBlockingTestByChannel(Location, FQuat::Identity, ECC_Pawn, Shape))
				{
					OutLocation = Location;
					ClosestDistanceSq = DistanceSq;
				}
			}
		}
		return ClosestDistanceSq < MaxDistanceSq;
	}

	AActor* PlaceNavModifierFixture(UWorld& World, const FVector& Location)
	{
		FActorSpawnParameters SpawnParams;
		SpawnParams.ObjectFlags |= RF_Transient;
		AActor* Fixture = World.SpawnActor<AActor>(SpawnParams);
		if (!Fixture)
		{
			return nullptr;
		}

		USceneComponent* Root = NewObject<USceneComponent>(Fixture, TEXT("Root"));
		Fixture->AddInstanceComponent(Root);
		Fixture->SetRootComponent(Root);
		Root->RegisterComponent();
		Root->SetWorldLocation(Location);

		// A navigation-only modifier exercises ordinary Recast changes without blocking the game world.
		UNavModifierComponent* Modifier = NewObject<UNavModifierComponent>(Fixture, TEXT("NavModifier"));
		Modifier->FailsafeExtent = PlacementExtent;
		Modifier->SetAreaClass(UNavArea_Null::StaticClass());
		Fixture->AddInstanceComponent(Modifier);
		Modifier->RegisterComponent();
		return Fixture;
	}

	AASBarricadeActor* PlaceBarricade(UWorld& World, const FVector& Location)
	{
		FActorSpawnParameters SpawnParams;
		SpawnParams.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
		AASBarricadeActor* Barricade = World.SpawnActor<AASBarricadeActor>(Location, FRotator::ZeroRotator, SpawnParams);
		if (!Barricade)
		{
			return nullptr;
		}
		if (!Barricade->PreparePlacement(1000000.0f, 0.0f))
		{
			Barricade->Destroy();
			return nullptr;
		}
		Barricade->FinishPlacement();
		return Barricade;
	}

	class FRunNavBakeScenario final : public IAutomationLatentCommand
	{
	public:
		FRunNavBakeScenario(FAutomationTestBase& InTest, const EScenario InScenario)
			: Test(InTest), Scenario(InScenario)
		{
		}

		~FRunNavBakeScenario()
		{
			if (GenerationProbe)
			{
				GenerationProbe->OnGenerationFinished = nullptr;
				if (UNavigationSystemV1* NavSystem = MeasuredNavSystem.Get())
				{
					NavSystem->OnNavigationGenerationFinishedDelegate.RemoveDynamic(GenerationProbe.Get(),
						&UASMassCrowdNavBakeTestProbe::HandleGenerationFinished);
				}
			}
			if (AASBarricadeActor* Existing = Barricade.Get())
			{
				Existing->Destroy();
			}
			if (AActor* Existing = NavModifierFixture.Get())
			{
				Existing->Destroy();
			}
			if (AActor* Existing = PreviousNavModifierFixture.Get())
			{
				Existing->Destroy();
			}
			if (UMassSimulationSubsystem* Simulation = MassSimulation.Get(); bResumeMassSimulation && Simulation)
			{
				Simulation->ResumeSimulation();
			}
		}

		bool Update() override
		{
			if (FPlatformTime::Seconds() - StartSeconds > TimeoutSeconds)
			{
				Test.AddError(FString::Printf(TEXT("Timed out waiting for %s."), *WaitingFor));
				return true;
			}
			UWorld* World = FindTestWorld();
			if (World && !MassSimulation.IsValid())
			{
				UMassSimulationSubsystem* Simulation = World->GetSubsystem<UMassSimulationSubsystem>();
				if (!Test.TestNotNull(TEXT("Find the host Mass simulation"), Simulation))
				{
					return true;
				}
				// The latent test drives Field updates with its own agent sample.
				bResumeMassSimulation = !Simulation->IsSimulationPaused();
				Simulation->PauseSimulation();
				MassSimulation = Simulation;
			}
			const ARecastNavMesh* NavMesh = World ? ASMassCrowdNavMeshBaker::FindNavMesh(*World) : nullptr;
			if (!NavMesh || NavMesh->GetNumActiveTiles() == 0 || UNavigationSystemV1::IsNavigationBeingBuilt(World))
			{
				// The player Field must remain published while dynamic navigation is building too.
				if (World && bInitialized && Scenario == EScenario::FieldContinuity)
				{
					return CheckContinuityWhileBuilding(*World);
				}
				return false;
			}
			const UASMassCrowdSettings& Settings = *GetDefault<UASMassCrowdSettings>();
			if (Scenario == EScenario::TileQuery)
			{
				CheckTileQuery(Test, *NavMesh, Settings.CellSize, Settings.PlaneToleranceCm);
				return true;
			}

			const APlayerController* Controller = World->GetFirstPlayerController();
			const APawn* Player = Controller ? Controller->GetPawn() : nullptr;
			const UASMonsterTargetSubsystem* Targets = World->GetSubsystem<UASMonsterTargetSubsystem>();
			const FASTargetHandle Target = Targets && Player ? Targets->FindTargetForActor(Player) : FASTargetHandle();
			const bool bNeedsField = Scenario == EScenario::EventOrder || Scenario == EScenario::FieldContinuity;
			if (!Player || (bNeedsField && !Target.IsValid()))
			{
				WaitingFor = TEXT("the game world's player and target registration");
				return false;
			}

			if (!bInitialized)
			{
				FVector ProjectedPlayer;
				if (!ASMassCrowdNavMeshBaker::ProjectToNavMesh(*World, *NavMesh, Player->GetActorLocation(), ProjectedPlayer))
				{
					WaitingFor = TEXT("a navigable player start");
					return false;
				}
				if (!Initialize(*World, *NavMesh, Settings, ProjectedPlayer, Target))
				{
					return true;
				}
			}

			if (Scenario == EScenario::TileRefChanges)
			{
				return CheckRefChanges(*NavMesh, Settings);
			}
			if (Scenario == EScenario::BarricadeNoRefChanges)
			{
				return CheckBarricadeRefs(*World, *NavMesh);
			}

			UASMassCrowdFieldSubsystem* Fields = World->GetSubsystem<UASMassCrowdFieldSubsystem>();
			if (!Test.TestNotNull(TEXT("Crowd subsystem exists on the host"), Fields))
			{
				return true;
			}
			UpdateField(*World, *Fields);
			return Scenario == EScenario::EventOrder ? CheckEventOrder(*World, *NavMesh, *Fields)
				: CheckContinuity(*World, *NavMesh, *Fields);
		}

	private:
		bool Initialize(UWorld& World, const ARecastNavMesh& NavMesh, const UASMassCrowdSettings& Settings,
			const FVector& PlayerFloor, const FASTargetHandle Target)
		{
			PlaneZ = PlayerFloor.Z;
			Sample.Position = FVector2D(PlayerFloor.X, PlayerFloor.Y);
			Sample.Radius = 40.0f;
			Sample.ChaseTarget = Target;
			if (!Test.TestTrue(TEXT("Find open NavMesh near the player for the test placement"),
				FindPlacement(World, NavMesh, PlayerFloor, 250.0, 2200.0, Placement)))
			{
				return false;
			}
			Tile = CacheTileAt(Placement, Settings.CellSize);
			bInitialized = true;
			switch (Scenario)
			{
			case EScenario::TileRefChanges:
			{
				FVector FarPlacement;
				if (!Test.TestTrue(TEXT("Find a NavMesh cache tile at least 50m from the modifier"),
					FindPlacement(World, NavMesh, Placement, 5000.0, 1000000.0, FarPlacement)))
				{
					return false;
				}
				const FIntPoint FarTile = CacheTileAt(FarPlacement, Settings.CellSize);
				if (!BakeProbe(NavMesh, Settings, FarTile, FarBefore)
					|| !BakeProbe(NavMesh, Settings, Tile, Before))
				{
					return false;
				}
				UNavigationSystemV1* NavSystem = FNavigationSystem::GetCurrent<UNavigationSystemV1>(&World);
				if (!Test.TestNotNull(TEXT("Observe the NavMesh generation-finished event"), NavSystem))
				{
					return false;
				}
				MeasuredNavSystem = NavSystem;
				GenerationProbe.Reset(NewObject<UASMassCrowdNavBakeTestProbe>());
				GenerationProbe->OnGenerationFinished = [this, ObservedNavMesh = TWeakObjectPtr<const ARecastNavMesh>(&NavMesh)]
					(ANavigationData* FinishedNavData)
				{
					const ARecastNavMesh* Observed = ObservedNavMesh.Get();
					if (Observed && FinishedNavData == Observed && RebuildStartedAt.IsSet() && !RebuildElapsedMs.IsSet())
					{
						const double FinishedAt = FPlatformTime::Seconds();
						if (ASMassCrowdNavMeshBaker::HasChangedRefs(*Observed, Before))
						{
							RebuildElapsedMs = (FinishedAt - RebuildStartedAt.GetValue()) * 1000.0;
						}
					}
				};
				NavSystem->OnNavigationGenerationFinishedDelegate.AddDynamic(GenerationProbe.Get(),
					&UASMassCrowdNavBakeTestProbe::HandleGenerationFinished);
				RebuildStartedAt = FPlatformTime::Seconds();
				NavModifierFixture = PlaceNavModifierFixture(World, Placement);
				WaitingFor = TEXT("changed nearby Recast references after installation");
				return Test.TestTrue(TEXT("Install the navigation modifier"), NavModifierFixture.IsValid());
			}
			case EScenario::BarricadeNoRefChanges:
			{
				if (!BakeProbe(NavMesh, Settings, Tile, Before))
				{
					return false;
				}
				Barricade = PlaceBarricade(World, Placement);
				BarricadeChangedAt = World.GetTimeSeconds();
				WaitingFor = TEXT("settled navigation after placing the barricade");
				return Test.TestTrue(TEXT("Install the gameplay barricade"), Barricade.IsValid() && Barricade->IsPlaced());
			}
			case EScenario::EventOrder:
			{
				FVector PreviousPlacement;
				if (!Test.TestTrue(TEXT("Find a separate location for the first modifier"),
					FindPlacement(World, NavMesh, Placement, 1200.0, 2200.0, PreviousPlacement))
					|| !BakeProbe(NavMesh, Settings, CacheTileAt(PreviousPlacement, Settings.CellSize), Before))
				{
					return false;
				}
				PreviousNavModifierFixture = PlaceNavModifierFixture(World, PreviousPlacement);
				WaitingFor = TEXT("the first modifier to reach navigation and the Field cache");
				return Test.TestTrue(TEXT("Install first navigation modifier"), PreviousNavModifierFixture.IsValid());
			}
			default:
				WaitingFor = TEXT("the initial player Field");
				return true;
			}
		}

		bool BakeProbe(const ARecastNavMesh& NavMesh, const UASMassCrowdSettings& Settings,
			const FIntPoint TileCoord, FASCrowdNavTile& TileData)
		{
			return Test.TestTrue(TEXT("Bake a map cache tile with navigation"),
				ASMassCrowdNavMeshBaker::BakeTile(NavMesh, TileCoord, Settings.CellSize, PlaneZ,
					Settings.PlaneToleranceCm, TileData) && !TileData.SourceRefs.IsEmpty());
		}

		bool CheckRefChanges(const ARecastNavMesh& NavMesh, const UASMassCrowdSettings& Settings)
		{
			if (!RebuildElapsedMs.IsSet())
			{
				return false;
			}
			const bool bFarRefsChanged = ASMassCrowdNavMeshBaker::HasChangedRefs(NavMesh, FarBefore);
			Test.TestFalse(TEXT("Distant tile refs stay unchanged"), bFarRefsChanged);
			FASCrowdNavTile After;
			if (!BakeProbe(NavMesh, Settings, Tile, After))
			{
				return true;
			}
			Test.AddInfo(FString::Printf(TEXT("TileRefChangesOnRegen %s to generation-finished event %.3f ms. Near tile %s refs [%s] -> [%s]. Far refs unchanged: %s."),
				bDestroyed ? TEXT("destruction") : TEXT("installation"), RebuildElapsedMs.GetValue(), *Tile.ToString(),
				*FormatTileRefs(Before.SourceRefs), *FormatTileRefs(After.SourceRefs), bFarRefsChanged ? TEXT("false") : TEXT("true")));
			if (bDestroyed)
			{
				return true;
			}
			AActor* Existing = NavModifierFixture.Get();
			if (!Test.TestNotNull(TEXT("The navigation modifier survives until the destruction check"), Existing))
			{
				return true;
			}
			Before = MoveTemp(After);
			RebuildElapsedMs.Reset();
			RebuildStartedAt = FPlatformTime::Seconds();
			Existing->Destroy();
			NavModifierFixture.Reset();
			bDestroyed = true;
			WaitingFor = TEXT("changed nearby Recast references after destruction");
			return false;
		}

		bool CheckBarricadeRefs(UWorld& World, const ARecastNavMesh& NavMesh)
		{
			if (!Test.TestFalse(bDestroyed ? TEXT("Removing a barricade preserves nearby Recast refs")
				: TEXT("Placing a barricade preserves nearby Recast refs"),
				ASMassCrowdNavMeshBaker::HasChangedRefs(NavMesh, Before)))
			{
				return true;
			}
			const UNavigationSystemV1* NavSystem = FNavigationSystem::GetCurrent<UNavigationSystemV1>(&World);
			// Observe each transition beyond the normal navigation dirty-area update interval.
			if (World.GetTimeSeconds() - BarricadeChangedAt < BarricadeObservationSeconds
				|| (NavSystem && NavSystem->IsNavigationDirty()))
			{
				return false;
			}
			if (bDestroyed)
			{
				Test.AddInfo(FString::Printf(TEXT("Barricade placement and removal preserved Recast refs [%s] for cache tile %s."),
					*FormatTileRefs(Before.SourceRefs), *Tile.ToString()));
				return true;
			}
			AASBarricadeActor* Existing = Barricade.Get();
			if (!Test.TestNotNull(TEXT("The barricade survives until the removal check"), Existing))
			{
				return true;
			}
			if (!Test.TestTrue(TEXT("Remove the gameplay barricade"), Existing->Destroy()))
			{
				return true;
			}
			Barricade.Reset();
			BarricadeChangedAt = World.GetTimeSeconds();
			bDestroyed = true;
			WaitingFor = TEXT("settled navigation after removing the barricade");
			return false;
		}

		void UpdateField(UWorld& World, UASMassCrowdFieldSubsystem& Fields) const
		{
			FASCrowdFrameStats FrameStats;
			if (Scenario == EScenario::EventOrder && bSecondPlaced)
			{
				// Isolate the navigation notification from both obstacle discovery and periodic polling.
				const TGuardValue<float> Interval(GetMutableDefault<UASMassCrowdSettings>()->TileValidateIntervalSeconds,
					3600.0f);
				Fields.Update(MakeArrayView(&Sample, 1), World.GetDeltaSeconds(), FrameStats, false);
				return;
			}
			Fields.Update(MakeArrayView(&Sample, 1), World.GetDeltaSeconds(), FrameStats);
		}

		bool CheckEventOrder(UWorld& World, const ARecastNavMesh& NavMesh, const UASMassCrowdFieldSubsystem& Fields)
		{
			const FASCrowdNavTile* Cached = Fields.FindCachedTile(Tile);
			if (!bSecondPlaced)
			{
				if (!Cached || ASMassCrowdNavMeshBaker::HasChangedRefs(NavMesh, *Cached)
					|| !Fields.FindField(Sample.ChaseTarget) || !ASMassCrowdNavMeshBaker::HasChangedRefs(NavMesh, Before))
				{
					return false;
				}
				Before = *Cached;
				NavModifierFixture = PlaceNavModifierFixture(World, Placement);
				WaitingFor = TEXT("the second modifier's navigation-event-only rebake");
				bSecondPlaced = true;
				return !Test.TestTrue(TEXT("Install second navigation modifier"), NavModifierFixture.IsValid());
			}
			if (!Cached || Cached->Version <= Before.Version || Cached->SourceRefs == Before.SourceRefs
				|| ASMassCrowdNavMeshBaker::HasChangedRefs(NavMesh, *Cached))
			{
				return false;
			}
			Test.AddInfo(FString::Printf(TEXT("EventOrderIndependence tile %s version %u -> %u, refs [%s] -> [%s] (matches live Recast refs). Obstacle snapshot updates and periodic validation disabled for the second modifier."),
				*Tile.ToString(), Before.Version, Cached->Version, *FormatTileRefs(Before.SourceRefs), *FormatTileRefs(Cached->SourceRefs)));
			return true;
		}

		bool CheckContinuityWhileBuilding(UWorld& World)
		{
			UASMassCrowdFieldSubsystem* Fields = World.GetSubsystem<UASMassCrowdFieldSubsystem>();
			if (!Fields)
			{
				Test.AddError(TEXT("The Crowd subsystem disappeared while navigation was regenerating."));
				return true;
			}
			UpdateField(World, *Fields);
			if (PreviousField.IsValid())
			{
				++ContinuityFramesChecked;
			}
			return PreviousField.IsValid() && !Test.TestTrue(TEXT("Player Field stays published during NavMesh regeneration"),
				Fields->FindField(Sample.ChaseTarget).IsValid());
		}

		bool CheckContinuity(UWorld& World, const ARecastNavMesh& NavMesh, const UASMassCrowdFieldSubsystem& Fields)
		{
			if (PreviousField.IsValid())
			{
				++ContinuityFramesChecked;
			}
			const TSharedPtr<const FASCrowdField> Field = Fields.FindField(Sample.ChaseTarget);
			if (!Field)
			{
				return PreviousField.IsValid() && !Test.TestTrue(TEXT("Player Field stays published"), false);
			}
			const FASCrowdNavTile* Cached = Fields.FindCachedTile(Tile);
			if (!Cached || ASMassCrowdNavMeshBaker::HasChangedRefs(NavMesh, *Cached))
			{
				return false;
			}
			if (PreviousField.IsValid())
			{
				if (Field == PreviousField || !ASMassCrowdNavMeshBaker::HasChangedRefs(NavMesh, Before))
				{
					return false;
				}
				++CompletedTransitions;
				if (CompletedTransitions == ContinuityCycles * 2)
				{
					Test.AddInfo(FString::Printf(TEXT("FieldContinuity observed %d of %d install/remove transitions with updated Recast refs and distinct Field publications. The published Field was present in all %d frames checked after initial publication."),
						CompletedTransitions, ContinuityCycles * 2, ContinuityFramesChecked));
					return true;
				}
			}
			Before = *Cached;
			PreviousField = Field;
			if (AActor* Existing = NavModifierFixture.Get())
			{
				Existing->Destroy();
				NavModifierFixture.Reset();
			}
			else
			{
				NavModifierFixture = PlaceNavModifierFixture(World, Placement);
				if (!Test.TestTrue(TEXT("Place navigation modifier for continuity cycle"), NavModifierFixture.IsValid()))
				{
					return true;
				}
			}
			WaitingFor = FString::Printf(TEXT("next Field publication after transition %d of %d"),
				CompletedTransitions + 1, ContinuityCycles * 2);
			return false;
		}

		FAutomationTestBase& Test;
		const EScenario Scenario;
		const double StartSeconds = FPlatformTime::Seconds();
		FString WaitingFor = TEXT("functional test map navigation");
		FVector Placement = FVector::ZeroVector;
		FIntPoint Tile = FIntPoint::ZeroValue;
		FASCrowdNavTile Before;
		FASCrowdNavTile FarBefore;
		FASCrowdAgentSample Sample;
		TWeakObjectPtr<AASBarricadeActor> Barricade;
		TWeakObjectPtr<AActor> NavModifierFixture;
		TWeakObjectPtr<AActor> PreviousNavModifierFixture;
		TWeakObjectPtr<UMassSimulationSubsystem> MassSimulation;
		TWeakObjectPtr<UNavigationSystemV1> MeasuredNavSystem;
		TStrongObjectPtr<UASMassCrowdNavBakeTestProbe> GenerationProbe;
		TOptional<double> RebuildStartedAt;
		TOptional<double> RebuildElapsedMs;
		TSharedPtr<const FASCrowdField> PreviousField;
		double BarricadeChangedAt = 0.0;
		float PlaneZ = 0.0f;
		int32 CompletedTransitions = 0;
		int32 ContinuityFramesChecked = 0;
		bool bInitialized = false;
		bool bDestroyed = false;
		bool bSecondPlaced = false;
		bool bResumeMassSimulation = false;
	};

	bool Run(FAutomationTestBase& Test, const EScenario Scenario)
	{
		Test.AddExpectedError(TEXT("Map initialization failed with 1 error(s)."), EAutomationExpectedErrorFlags::Exact, 1, false);
		// The map validator indents each individual error in the raw UE_LOG message.
		Test.AddExpectedError(TEXT("  Zone actor ASMapZone_0 has no ZoneId."), EAutomationExpectedErrorFlags::Exact, 1, false);
		Test.AddExpectedError(TEXT("Map flow could not initialize the map. Fix the errors above."), EAutomationExpectedErrorFlags::Exact, 1, false);
		if (!Test.TestTrue(TEXT("Open the Mass monster functional test map"), AutomationOpenMap(MapPath, true)))
		{
			return false;
		}
		ADD_LATENT_AUTOMATION_COMMAND(FRunNavBakeScenario(Test, Scenario));
		return true;
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FASMassCrowdTileQueryTest, "AS.Mass.Crowd.NavBake.TileQuery",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FASMassCrowdTileQueryTest::RunTest(const FString& Parameters)
{
	return ASMassCrowdNavBakeTests::Run(*this, ASMassCrowdNavBakeTests::EScenario::TileQuery);
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FASMassCrowdTileRefChangesTest, "AS.Mass.Crowd.NavBake.TileRefChangesOnRegen",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FASMassCrowdTileRefChangesTest::RunTest(const FString& Parameters)
{
	return ASMassCrowdNavBakeTests::Run(*this, ASMassCrowdNavBakeTests::EScenario::TileRefChanges);
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FASMassCrowdBarricadeNoRefChangesTest, "AS.Mass.Crowd.NavBake.BarricadeDoesNotChangeRefs",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FASMassCrowdBarricadeNoRefChangesTest::RunTest(const FString& Parameters)
{
	return ASMassCrowdNavBakeTests::Run(*this, ASMassCrowdNavBakeTests::EScenario::BarricadeNoRefChanges);
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FASMassCrowdEventOrderTest, "AS.Mass.Crowd.NavBake.EventOrderIndependence",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FASMassCrowdEventOrderTest::RunTest(const FString& Parameters)
{
	return ASMassCrowdNavBakeTests::Run(*this, ASMassCrowdNavBakeTests::EScenario::EventOrder);
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FASMassCrowdFieldContinuityTest, "AS.Mass.Crowd.NavBake.FieldContinuity",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FASMassCrowdFieldContinuityTest::RunTest(const FString& Parameters)
{
	return ASMassCrowdNavBakeTests::Run(*this, ASMassCrowdNavBakeTests::EScenario::FieldContinuity);
}

#endif
