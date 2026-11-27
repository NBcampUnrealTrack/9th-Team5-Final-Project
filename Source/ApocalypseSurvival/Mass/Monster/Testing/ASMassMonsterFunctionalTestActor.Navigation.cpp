#include "Mass/Monster/Testing/ASMassMonsterFunctionalTestActor.h"

#include "AbilitySystemBlueprintLibrary.h"
#include "Algo/Find.h"
#include "Async/Future.h"
#include "Camera/CameraActor.h"
#include "Camera/CameraComponent.h"
#include "Components/BoxComponent.h"
#include "Components/CapsuleComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Core/Framework/ASGameMode.h"
#include "Engine/Engine.h"
#include "Engine/StaticMesh.h"
#include "Engine/StaticMeshActor.h"
#include "Engine/World.h"
#include "GameFramework/Character.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "GameFramework/PlayerController.h"
#include "HAL/FileManager.h"
#include "HAL/IConsoleManager.h"
#include "HAL/PlatformMisc.h"
#include "HAL/PlatformTime.h"
#include "Items/Use/ASBarricadeActor.h"
#include "MapSystem/Vision/ASFogOfWarManager.h"
#include "MapSystem/Vision/ASVisionWorldSubsystem.h"
#include "MassCommonFragments.h"
#include "MassEntityConfigAsset.h"
#include "MassEntitySubsystem.h"
#include "MassEntityTemplate.h"
#include "Mass/Monster/Crowd/ASMassCrowdFieldSubsystem.h"
#include "Mass/Monster/Crowd/ASMassCrowdGrid.h"
#include "Mass/Monster/Crowd/ASMassCrowdObstacles.h"
#include "Mass/Monster/Crowd/ASMassCrowdSettings.h"
#include "Mass/Monster/Crowd/ASMassCrowdTypes.h"
#include "Mass/Monster/Data/ASMassMonsterFragments.h"
#include "Mass/Monster/Data/Combat/ASMassMonsterAttackTiming.h"
#include "Mass/Monster/Processors/ASMassMonsterActorSeparationProcessor.h"
#include "Mass/Monster/Subsystems/ASMassMonsterSubsystem.h"
#include "Mass/Monster/Subsystems/ASMonsterTargetSubsystem.h"
#include "Mass/Monster/Testing/ASMassMonsterNavigationBenchmark.h"
#include "Misc/CommandLine.h"
#include "Misc/DefaultValueHelper.h"
#include "Misc/Parse.h"
#include "Misc/Paths.h"
#include "Misc/ScopedCVar.h"
#include "NavMesh/NavMeshBoundsVolume.h"
#include "NavMesh/RecastNavMesh.h"
#include "NavigationSystem.h"
#include "ProfilingDebugging/CpuProfilerTrace.h"
#include "ProfilingDebugging/CsvProfiler.h"
#include "ProfilingDebugging/TraceAuxiliary.h"
#include "TimerManager.h"
#include "UnrealClient.h"

namespace ASMassNavigationScenario
{
	constexpr TCHAR MapName[] = TEXT("Map_MassMonster_FunctionalTest");
	constexpr TCHAR MeleeConfigPath[] = TEXT("/Game/ApocalypseSurvival/Data/Enemy/MassEntityConfigs/DA_MassMonster_Melee.DA_MassMonster_Melee");
	constexpr double DefaultObservationSeconds = 30.0;
	constexpr double TraceDuration = 10.0;
	constexpr double CrowdDebugCaptureSeconds = 10.0;
	constexpr TCHAR CrowdDebugModeCVar[] = TEXT("as.MassMonster.Crowd.Debug");
	constexpr TCHAR CrowdDebugCenterCVar[] = TEXT("as.MassMonster.Crowd.DebugCenter");
	constexpr TCHAR CrowdDebugRadiusCVar[] = TEXT("as.MassMonster.Crowd.DebugRadius");
	constexpr double StartupTimeout = 60.0;
	constexpr double OutputTimeout = 30.0;
	constexpr int32 Rows = 20;
	constexpr int32 Columns = 15;
	constexpr int32 SlotCount = Rows * Columns;
	constexpr double SlotSpacing = 110.0;
	constexpr double PlayerTravel = 1100.0;
	constexpr double PlayerSpeed = 220.0;
	constexpr double PassageWidth = 320.0;
	constexpr double WideBarricadePassageWidth = 800.0;
	constexpr double CornerInsideWallX = 430.0;
	constexpr float CameraFov = 82.0f;
	constexpr double GateHalfHeight = 90.0;
	constexpr double DetourFloorHalfWidth = 2750.0;
	constexpr double DetourFloorTop = -1700.0;
	constexpr double DetourFloorBottom = 2550.0;
	constexpr double DetourBuildingHalfWidth = 850.0;
	constexpr double DetourBuildingTop = -250.0;
	constexpr double DetourFlankWidth = DetourFloorHalfWidth - DetourBuildingHalfWidth;
	constexpr double DetourTopWidth = DetourBuildingTop - DetourFloorTop;
	constexpr double DetourFlankCenter = DetourBuildingHalfWidth + DetourFlankWidth * 0.5;
	constexpr double DetourTopCenter = DetourFloorTop + DetourTopWidth * 0.5;
	constexpr double DetourExitGateY = 180.0;
	constexpr double ObservedCornerApproachDistance = 200.0;
	constexpr double ObservedCornerExitDistance = 300.0;
	constexpr int32 DetourWidthSamples = 10;
	constexpr double BarricadeHalfDepth = 20.0;
	constexpr double BarricadeApproachDistance = 140.0;
	constexpr double PartialBarricadeFraction = 0.30;
	constexpr int32 BarricadeCycleCount = 10;
	constexpr double BarricadeCycleHoldSeconds = 2.0;
	constexpr double BarricadeCyclePassTimeout = 2.0;
	const FVector ArenaOrigin(16000.0, 0.0, 6000.0);
	const FVector PlayerStart(590.0, 1850.0, 0.0);
	const FVector ObservedCornerPlayerStart(590.0, 1400.0, 0.0);
	const FVector DetourPlayerStart(DetourFlankCenter, 1250.0, 0.0);
	const FVector DetourFirstSpawn(-DetourFlankCenter, 180.0, 0.0);
	// Start the wider approach in front so both agents can reach the first bend together.
	const FVector DetourPairSpawnSlots[] = {
		FVector(-DetourFlankCenter - 350.0, 180.0, 0.0),
		FVector(-DetourFlankCenter + 350.0, 900.0, 0.0)
	};
	constexpr int32 DetourPairCount = UE_ARRAY_COUNT(DetourPairSpawnSlots);
	const FVector ProjectionExtent(30.0, 30.0, 40.0);
	const FVector CameraLocation = ArenaOrigin + FVector(-625, 1000, 5600);
	const FVector ObservedCornerCameraLocation = ArenaOrigin + FVector(-175, 475, 2700);
	const FVector DetourCameraLocation(0, (DetourFloorTop + DetourFloorBottom) * 0.5, 4900);
	const FRotator CameraRotation(-90, -90, 0);
	const FVector BarricadeCenter = ArenaOrigin + FVector(240, 0, 61);

	enum class EBarricadeTest : uint8
	{
		None,
		Full,
		Partial,
		Cycles
	};

	AASBarricadeActor* InstallTestBarricade(UWorld& World, const FVector& Center, double HalfWidth)
	{
		const FTransform Transform(FRotator::ZeroRotator, Center, FVector(1.0, HalfWidth / 100.0, 1.0));
		AASBarricadeActor* Barricade = World.SpawnActorDeferred<AASBarricadeActor>(AASBarricadeActor::StaticClass(),
			Transform, nullptr, nullptr, ESpawnActorCollisionHandlingMethod::AlwaysSpawn);
		if (Barricade)
		{
			Barricade->FinishSpawning(Transform);
			if (Barricade->PreparePlacement(1000000.0f, 0.0f))
			{
				Barricade->FinishPlacement();
				return Barricade;
			}
			Barricade->Destroy();
		}
		return nullptr;
	}

	struct FArenaFrame
	{
		FQuat Yaw = FQuat::Identity;
		bool bMirrored = false;

		FVector ToWorldDirection(FVector Direction) const
		{
			if (bMirrored)
			{
				Direction.X = -Direction.X;
			}
			return Yaw.RotateVector(Direction);
		}

		FVector ToWorldPoint(const FVector& Point) const
		{
			return ArenaOrigin + ToWorldDirection(Point);
		}
	};

	FASMassNavigationGate MakeDetourGate(const FArenaFrame& Frame, const FVector& LocalCenter,
		const FVector& LocalForward, double Width)
	{
		FASMassNavigationGate Gate;
		Gate.Center = Frame.ToWorldPoint(LocalCenter);
		Gate.Forward = Frame.ToWorldDirection(LocalForward);
		Gate.HalfWidth = Width * 0.5;
		Gate.HalfHeight = GateHalfHeight;
		return Gate;
	}

	enum class EArena : uint8
	{
		Open,
		Corner,
		WideDetour
	};

	struct FCondition
	{
		const TCHAR* Name;
		int32 Count;
		EArena Arena;
		bool bMoving;
	};

	constexpr FCondition Conditions[] = {
		{TEXT("Corner0"), 0, EArena::Corner, false},
		{TEXT("Corner1"), 1, EArena::Corner, false},
		{TEXT("Corner100"), 100, EArena::Corner, false},
		{TEXT("Corner300"), SlotCount, EArena::Corner, false},
		{TEXT("CornerMoving300"), SlotCount, EArena::Corner, true},
		{TEXT("OpenMoving300"), SlotCount, EArena::Open, true},
		{TEXT("WideDetour2"), DetourPairCount, EArena::WideDetour, false},
		{TEXT("WideDetour100"), 100, EArena::WideDetour, false},
		{TEXT("WideDetour300"), SlotCount, EArena::WideDetour, false},
	};

	bool IsValidRunId(const FString& RunId)
	{
		if (RunId.IsEmpty() || RunId.Len() > 64)
		{
			return false;
		}
		for (const TCHAR Character : RunId)
		{
			if (!(Character >= 'A' && Character <= 'Z') && !(Character >= 'a' && Character <= 'z')
				&& !(Character >= '0' && Character <= '9') && Character != '_' && Character != '-')
			{
				return false;
			}
		}
		return true;
	}

	bool AddGeometry(UWorld& World, UStaticMesh& Cube, const FArenaFrame& Frame, const FVector& Min, const FVector& Max)
	{
		// The Engine Cube is 100 cm per side. Keep the component Static so Recast exports its collision geometry.
		const FTransform Transform(Frame.Yaw, Frame.ToWorldPoint((Min + Max) * 0.5), (Max - Min) / 100.0);
		AStaticMeshActor* Actor = World.SpawnActorDeferred<AStaticMeshActor>(AStaticMeshActor::StaticClass(),
			Transform, nullptr, nullptr, ESpawnActorCollisionHandlingMethod::AlwaysSpawn);
		if (!Actor)
		{
			return false;
		}
		UStaticMeshComponent* Mesh = Actor->GetStaticMeshComponent();
		// Deferred spawning has already registered native components. Unregister before assigning a static mesh.
		Mesh->UnregisterComponent();
		if (!Mesh->SetStaticMesh(&Cube))
		{
			Actor->Destroy();
			return false;
		}
		Mesh->SetCollisionProfileName(TEXT("BlockAll"));
		Mesh->SetCanEverAffectNavigation(true);
		Mesh->RegisterComponent();
		Actor->FinishSpawning(Transform);
		return true;
	}

	bool BuildArena(UWorld& World, UNavigationSystemV1& Navigation, const EArena Arena, const FArenaFrame& Frame,
		double CornerPassageWidth)
	{
		UStaticMesh* Cube = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Cube.Cube"));
		if (!Cube)
		{
			return false;
		}
		const auto Floor = [&World, Cube, &Frame](const FVector2D& Min, const FVector2D& Max)
		{
			return AddGeometry(World, *Cube, Frame, FVector(Min.X, Min.Y, -100), FVector(Max.X, Max.Y, 0));
		};
		const auto Wall = [&World, Cube, &Frame](const FVector2D& Min, const FVector2D& Max)
		{
			return AddGeometry(World, *Cube, Frame, FVector(Min.X, Min.Y, -10), FVector(Max.X, Max.Y, 450));
		};

		if (Arena == EArena::WideDetour)
		{
			// In the overhead camera -Y is up. The building extends below the floor's lower edge.
			if (!Floor({-DetourFloorHalfWidth, DetourFloorTop}, {DetourFloorHalfWidth, DetourFloorBottom})
				|| !Wall({-DetourBuildingHalfWidth, DetourBuildingTop}, {DetourBuildingHalfWidth, DetourFloorBottom + 100.0}))
			{
				return false;
			}
		}
		else if (Arena == EArena::Corner)
		{
			const double HalfWidth = CornerPassageWidth * 0.5;
			const double OuterWallX = CornerInsideWallX + CornerPassageWidth;
			// Adjacent floor slabs overlap at the entrances to the two rooms and at the right-angle turn.
			if (!Floor({-2700, -1450}, {-120, 1400}) || !Floor({-145, -HalfWidth}, {OuterWallX, HalfWidth})
				|| !Floor({CornerInsideWallX, HalfWidth - 20.0}, {OuterWallX, 910}) || !Floor({0, 880}, {1450, 3450})
				|| !Wall({-120, -HalfWidth - 70.0}, {OuterWallX, -HalfWidth})
				|| !Wall({-120, HalfWidth}, {CornerInsideWallX, HalfWidth + 70.0})
				|| !Wall({CornerInsideWallX - 70.0, HalfWidth}, {CornerInsideWallX, 880})
				|| !Wall({OuterWallX, -HalfWidth - 70.0}, {OuterWallX + 70.0, 880}))
			{
				return false;
			}
		}
		else if (!Floor({-2700, -1450}, {1450, 3450}))
		{
			return false;
		}

		// Only in the opt-in run, add an isolated runtime volume. NavigationSystem reads the registered primitive bounds.
		const bool bWideDetour = Arena == EArena::WideDetour;
		const FVector BoundsCenter = Frame.ToWorldPoint(bWideDetour
			? FVector(0, (DetourFloorTop + DetourFloorBottom) * 0.5, 0) : FVector(-625, 1000, 0));
		const FVector BoundsExtent = bWideDetour
			? FVector(DetourFloorHalfWidth + 200.0, (DetourFloorBottom - DetourFloorTop) * 0.5 + 200.0, 300)
			: FVector(2275, 2650, 300);
		const FVector WorldBoundsExtent = Frame.ToWorldDirection(FVector(BoundsExtent.X, 0, 0)).GetAbs()
			+ Frame.ToWorldDirection(FVector(0, BoundsExtent.Y, 0)).GetAbs() + FVector(0, 0, BoundsExtent.Z);
		ANavMeshBoundsVolume* Volume = World.SpawnActor<ANavMeshBoundsVolume>(BoundsCenter, FRotator::ZeroRotator);
		if (!Volume)
		{
			return false;
		}
		UBoxComponent* Box = NewObject<UBoxComponent>(Volume, TEXT("BenchmarkBounds"));
		Volume->AddInstanceComponent(Box);
		Box->SetupAttachment(Volume->GetRootComponent());
		Box->SetMobility(EComponentMobility::Static);
		Box->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		Box->SetCanEverAffectNavigation(false);
		Box->SetBoxExtent(WorldBoundsExtent);
		Box->RegisterComponent();
		Navigation.OnNavigationBoundsUpdated(Volume);
		return true;
	}

	bool ProjectFloor(const UNavigationSystemV1& Navigation, const ANavigationData& NavData,
		const FVector& Location, FNavLocation& Projected)
	{
		return Navigation.ProjectPointToNavigation(Location, Projected, ProjectionExtent, &NavData)
			&& FMath::Abs(Projected.Location.Z - ArenaOrigin.Z) <= ProjectionExtent.Z
			&& FVector::DistSquared2D(Projected.Location, Location) <= FMath::Square(ProjectionExtent.X);
	}

	bool ValidatePartialBarricadeBypass(UWorld& World, const AASBarricadeActor& Barricade, const FASMassNavigationRunInfo& Run)
	{
		const auto* Box = Cast<UBoxComponent>(Barricade.GetRootComponent());
		const auto* Navigation = UNavigationSystemV1::GetCurrent(&World);
		FNavAgentProperties Agent(Run.AgentRadius, Run.AgentHeight);
		Agent.SetPreferredNavData(ARecastNavMesh::StaticClass());
		const auto* NavData = Navigation ? Navigation->GetNavDataForProps(Agent, Barricade.GetActorLocation()) : nullptr;
		if (!Box || !NavData)
		{
			return false;
		}
		const FVector Extent = Box->GetScaledBoxExtent();
		if (!FMath::IsNearlyEqual(Extent.Y * 2.0, Run.CornerWidth * PartialBarricadeFraction, 0.1))
		{
			return false;
		}
		const double OpenWidth = Run.CornerWidth * 0.5 - Extent.Y;
		const float Radius = Run.AgentRadius + GetDefault<UASMassMonsterActorSeparationProcessor>()->GetSeparationPadding();
		const float HalfHeight = FMath::Max(Radius, Run.AgentHeight * 0.5f);
		if (OpenWidth * 0.25 <= Radius)
		{
			return false;
		}
		const FCollisionShape Capsule = FCollisionShape::MakeCapsule(Radius, HalfHeight);
		const double TrackHalfLength = Extent.X + 2.0 * Radius + 25.0;
		for (const double Side : {-1.0, 1.0})
		{
			for (const double Offset : {0.25, 0.75})
			{
				const FVector TrackCenter(Barricade.GetActorLocation().X,
					Barricade.GetActorLocation().Y + Side * (Extent.Y + OpenWidth * Offset), ArenaOrigin.Z);
				const FVector Start = TrackCenter - FVector(TrackHalfLength, 0.0, 0.0);
				const FVector End = TrackCenter + FVector(TrackHalfLength, 0.0, 0.0);
				const FVector CapsuleOffset(0.0, 0.0, HalfHeight + 5.0);
				FNavLocation ProjectedStart;
				FNavLocation ProjectedEnd;
				FVector Hit;
				if (!ProjectFloor(*Navigation, *NavData, Start, ProjectedStart) || !ProjectFloor(*Navigation, *NavData, End, ProjectedEnd)
					|| FVector::DistSquared2D(Start, ProjectedStart.Location) > 4.0 || FVector::DistSquared2D(End, ProjectedEnd.Location) > 4.0
					|| NavData->Raycast(ProjectedStart.Location, ProjectedEnd.Location, Hit, NavData->GetDefaultQueryFilter(), &Barricade)
					|| World.SweepTestByChannel(Start + CapsuleOffset, End + CapsuleOffset, FQuat::Identity, ECC_Pawn, Capsule))
				{
					return false;
				}
			}
		}
		UE_LOG(LogTemp, Display, TEXT("[MassNavigationBenchmark] Wide barricade bypass verified: %.1fcm on each side, two %.1fcm-radius capsule tracks per side"),
			OpenWidth, Radius);
		return true;
	}

	TOptional<double> FindPathGateCrossing(const FNavigationPath& Path, const FASMassNavigationGate& Gate,
		double AfterPathProgress = -1.0)
	{
		const FVector Side(-Gate.Forward.Y, Gate.Forward.X, 0);
		const TArray<FNavPathPoint>& Points = Path.GetPathPoints();
		for (int32 Index = 1; Index < Points.Num(); ++Index)
		{
			const FVector Before = Points[Index - 1].Location - Gate.Center;
			const FVector After = Points[Index].Location - Gate.Center;
			const double BeforeAlong = FVector::DotProduct(Before, Gate.Forward);
			const double AfterAlong = FVector::DotProduct(After, Gate.Forward);
			if (BeforeAlong < 0.0 && AfterAlong >= 0.0)
			{
				const double Fraction = -BeforeAlong / (AfterAlong - BeforeAlong);
				const double PathProgress = (Index - 1) + Fraction;
				const FVector Crossing = FMath::Lerp(Before, After, Fraction);
				if (PathProgress > AfterPathProgress && FMath::Abs(FVector::DotProduct(Crossing, Side)) <= Gate.HalfWidth
					&& FMath::Abs(Crossing.Z) <= Gate.HalfHeight)
				{
					return PathProgress;
				}
			}
		}
		return {};
	}

	TOptional<double> MeasureDetourCrossSection(const UNavigationSystemV1& Navigation, const ANavigationData& NavData,
		const FASMassNavigationGate& Gate, double AgentRadius, const UObject& Querier)
	{
		const FVector Side(-Gate.Forward.Y, Gate.Forward.X, 0);
		const double SampleHalfWidth = Gate.HalfWidth - AgentRadius - ProjectionExtent.X;
		if (SampleHalfWidth <= 0.0)
		{
			return {};
		}

		FVector FirstCenter = FVector::ZeroVector;
		FVector LastCenter = FVector::ZeroVector;
		for (int32 Sample = 0; Sample < DetourWidthSamples; ++Sample)
		{
			const double Along = FMath::Lerp(-SampleHalfWidth, SampleHalfWidth,
				static_cast<double>(Sample) / (DetourWidthSamples - 1));
			FNavLocation Projected;
			if (!ProjectFloor(Navigation, NavData, Gate.Center + Side * Along, Projected)
				|| FMath::Abs(FVector::DotProduct(Projected.Location - Gate.Center, Side)) + AgentRadius > Gate.HalfWidth
				|| (Sample > 0 && FVector::DotProduct(Projected.Location - LastCenter, Side) < 2.0 * AgentRadius))
			{
				return {};
			}
			if (Sample == 0)
			{
				FirstCenter = Projected.Location;
			}
			LastCenter = Projected.Location;
		}

		FVector Hit;
		if (NavData.Raycast(FirstCenter, LastCenter, Hit, NavData.GetDefaultQueryFilter(), &Querier))
		{
			return {};
		}
		return FVector::DotProduct(LastCenter - FirstCenter, Side);
	}
}

struct FASMassMonsterNavigationScenario
{
	FASMassNavigationRunInfo Run;
	FASMassNavigationGate Entrance;
	FASMassNavigationGate Exit;
	TUniquePtr<FASMassMonsterNavigationBenchmark> Collector;
	TWeakObjectPtr<ACharacter> Player;
	TWeakObjectPtr<APlayerController> Controller;
	TWeakObjectPtr<ACameraActor> Camera;
	TWeakObjectPtr<AActor> PreviousViewTarget;
	TWeakObjectPtr<AASFogOfWarManager> FogManager;
	TSharedFuture<FString> CsvOutput;
	FDelegateHandle TickHandle;
	FVector PlayerStart = FVector::ZeroVector;
	double Deadline = 0.0;
	double StartSeconds = -1.0;
	double ObservationSeconds = ASMassNavigationScenario::DefaultObservationSeconds;
	double TraceStartSeconds = 0.0;
	double ActualTraceStartSeconds = -1.0;
	TUniquePtr<FScopedCVar<int32>> CrowdDebugModeOverride;
	TUniquePtr<FScopedCVar<const TCHAR*>> CrowdDebugCenterOverride;
	TUniquePtr<FScopedCVar<int32>> CrowdDebugRadiusOverride;
	TWeakObjectPtr<AASGameMode> PausedGameMode;
	TWeakObjectPtr<AASBarricadeActor> TestBarricade;
	TArray<FMassEntityHandle> BarricadeTestMonsters;
	TSet<FMassEntityHandle> BarricadeApproach;
	TSet<FMassEntityHandle> DetourPasses;
	ASMassNavigationScenario::EBarricadeTest BarricadeTest = ASMassNavigationScenario::EBarricadeTest::None;
	double NextBarricadeCycle = 1.0;
	double BarricadeInstalledAt = -1.0;
	double BarricadeReleasedAt = -1.0;
	int32 BarricadeCyclesStarted = 0;
	bool bRecordedBarricadeFlow = false;
	bool bRecordedBarricadePassage = false;
	int32 NextCrowdDebugScreenshot = 0;
	ASMassNavigationScenario::EArena Arena = ASMassNavigationScenario::EArena::Open;
	ASMassNavigationScenario::FArenaFrame ArenaFrame;
	bool bMoving = false;
	bool bTrace = false;
	bool bExit = false;
	bool bDisableFog = false;
	bool bWasMapRevealed = false;
	bool bRestoreControllerInput = false;
	bool bRestorePawnInput = false;
	bool bWasAutoManageCameraTarget = false;
	bool bCsvRequested = false;
	bool bRunRecorded = false;
	bool bCaptureCrowdDebug = false;
};

namespace ASMassNavigationScenario
{
	bool PointsAcrossBarricade(const FASCrowdField& Field, const FVector& WorldPosition, double BarricadeHalfWidth)
	{
		const FVector Position = WorldPosition - BarricadeCenter;
		if (Position.X >= BarricadeHalfDepth)
		{
			return false;
		}
		const float CellSize = GetDefault<UASMassCrowdSettings>()->CellSize;
		FVector2f Direction;
		float TimeToGoal;
		if (!ASMassCrowdGrid::Sample(Field.Window.OriginCell, Field.Window.Size, CellSize, Field.Walkable,
			Field.TimeToGoal, Field.Direction, FVector2D(WorldPosition), Direction, TimeToGoal)
			|| Direction.X <= UE_SMALL_NUMBER)
		{
			return false;
		}
		const double LateralSlope = Direction.Y / Direction.X;
		const double EntryX = FMath::Max(Position.X, -BarricadeHalfDepth);
		return FMath::Abs(Position.Y + (EntryX - Position.X) * LateralSlope) <= BarricadeHalfWidth
			&& FMath::Abs(Position.Y + (BarricadeHalfDepth - Position.X) * LateralSlope) <= BarricadeHalfWidth;
	}

	bool ObserveBarricadeTraversal(UWorld& World, FASMassMonsterNavigationScenario& Scenario, double Elapsed)
	{
		const bool bPartial = Scenario.BarricadeTest == EBarricadeTest::Partial;
		if (!bPartial && Scenario.BarricadeTest != EBarricadeTest::Cycles)
		{
			return true;
		}
		const double PassageHalfWidth = Scenario.Run.CornerWidth * 0.5;
		const double BarricadeHalfWidth = bPartial ? PassageHalfWidth * PartialBarricadeFraction : PassageHalfWidth + 1.0;
		const bool bReleasing = !bPartial && Scenario.TestBarricade.IsValid()
			&& Elapsed >= Scenario.BarricadeInstalledAt + BarricadeCycleHoldSeconds;
		const bool bAfterRelease = Scenario.BarricadeReleasedAt >= 0.0;
		TSharedPtr<const FASCrowdField> ReleasedField;
		if (bAfterRelease && !Scenario.bRecordedBarricadeFlow)
		{
			const auto* Fields = World.GetSubsystem<UASMassCrowdFieldSubsystem>();
			const auto* Targets = World.GetSubsystem<UASMonsterTargetSubsystem>();
			if (Fields && Targets && !Fields->GetSolverObstacles().ContainsByPredicate([](const FASCrowdObstacle& Obstacle)
			{
				return ASMassCrowdObstacles::Contains(Obstacle, FVector2D(BarricadeCenter));
			}))
			{
				// Sample the published chase direction separately from attack recovery and actual travel.
				ReleasedField = Fields->FindField(Targets->FindTargetForActor(Scenario.Player.Get()));
			}
		}
		if (bPartial || bReleasing || bAfterRelease)
		{
			if (bReleasing)
			{
				Scenario.BarricadeApproach.Reset();
			}
			const FMassEntityManager& Manager = World.GetSubsystem<UMassEntitySubsystem>()->GetEntityManager();
			for (const FMassEntityHandle Entity : Scenario.BarricadeTestMonsters)
			{
				if (!Manager.IsEntityValid(Entity))
				{
					continue;
				}
				const FVector WorldPosition = Manager.GetFragmentDataChecked<FTransformFragment>(Entity).GetTransform().GetLocation();
				const FVector Position = WorldPosition - BarricadeCenter;
				const double Lateral = FMath::Abs(Position.Y);
				const bool bInLane = Lateral <= PassageHalfWidth;
				if (Position.X < 0.0 && bInLane && (bPartial || (bReleasing && Position.X >= -BarricadeApproachDistance)))
				{
					Scenario.BarricadeApproach.Add(Entity);
				}
				if (!bInLane || !Scenario.BarricadeApproach.Contains(Entity))
				{
					continue;
				}
				if (ReleasedField && !Scenario.bRecordedBarricadeFlow && Position.X >= -BarricadeApproachDistance
					&& PointsAcrossBarricade(*ReleasedField, WorldPosition, BarricadeHalfWidth))
				{
					Scenario.bRecordedBarricadeFlow = true;
					UE_LOG(LogTemp, Display, TEXT("[MassNavigationBenchmark] Barricade cycle %d Flow across footprint %.6fs after destruction"),
						Scenario.BarricadeCyclesStarted, Elapsed - Scenario.BarricadeReleasedAt);
				}
				if (Position.X < BarricadeHalfDepth || Position.X > BarricadeHalfDepth + 80.0)
				{
					continue;
				}
				if (bPartial && Lateral > BarricadeHalfWidth)
				{
					Scenario.DetourPasses.Add(Entity);
				}
				else if (bAfterRelease && !Scenario.bRecordedBarricadePassage)
				{
					Scenario.bRecordedBarricadePassage = true;
					UE_LOG(LogTemp, Display, TEXT("[MassNavigationBenchmark] Barricade cycle %d first crossing %.6fs after destruction"),
						Scenario.BarricadeCyclesStarted, Elapsed - Scenario.BarricadeReleasedAt);
				}
			}
		}
		if (bPartial)
		{
			return Scenario.TestBarricade.IsValid();
		}
		if (bReleasing)
		{
			// Start the latency window only when the horde has reached the barricade.
			if (Scenario.BarricadeApproach.IsEmpty())
			{
				return true;
			}
			if (!Scenario.TestBarricade->Destroy())
			{
				return false;
			}
			Scenario.TestBarricade.Reset();
			Scenario.BarricadeReleasedAt = Elapsed;
			Scenario.bRecordedBarricadeFlow = false;
			Scenario.bRecordedBarricadePassage = false;
			UE_LOG(LogTemp, Display, TEXT("[MassNavigationBenchmark] Barricade cycle %d destroyed at %.6fs"), Scenario.BarricadeCyclesStarted, Elapsed);
		}
		else if (Scenario.BarricadeReleasedAt >= 0.0)
		{
			const bool bTimedOut = Elapsed >= Scenario.BarricadeReleasedAt + BarricadeCyclePassTimeout;
			if (bTimedOut || (Scenario.bRecordedBarricadeFlow && Scenario.bRecordedBarricadePassage))
			{
				if (!Scenario.bRecordedBarricadeFlow)
				{
					UE_LOG(LogTemp, Display, TEXT("[MassNavigationBenchmark] Barricade cycle %d Flow direction timed out"), Scenario.BarricadeCyclesStarted);
				}
				if (!Scenario.bRecordedBarricadePassage)
				{
					UE_LOG(LogTemp, Display, TEXT("[MassNavigationBenchmark] Barricade cycle %d crossing timed out"), Scenario.BarricadeCyclesStarted);
				}
				Scenario.BarricadeReleasedAt = -1.0;
				Scenario.NextBarricadeCycle = Elapsed + 0.5;
			}
		}
		else if (!Scenario.TestBarricade.IsValid() && Scenario.BarricadeCyclesStarted < BarricadeCycleCount
			&& Elapsed >= Scenario.NextBarricadeCycle)
		{
			Scenario.BarricadeApproach.Reset();
			Scenario.TestBarricade = InstallTestBarricade(World, BarricadeCenter, BarricadeHalfWidth);
			Scenario.BarricadeInstalledAt = Elapsed;
			++Scenario.BarricadeCyclesStarted;
			UE_LOG(LogTemp, Display, TEXT("[MassNavigationBenchmark] Barricade cycle %d installed at %.6fs"), Scenario.BarricadeCyclesStarted, Elapsed);
			return Scenario.TestBarricade.IsValid();
		}
		return true;
	}
}

bool AASMassMonsterFunctionalTestActor::ConfigureNavigationBenchmark()
{
	using namespace ASMassNavigationScenario;
	const TCHAR* CommandLine = FCommandLine::Get();
	FString ConditionName;
	if (!FParse::Value(CommandLine, TEXT("ASMassNavBenchmark="), ConditionName))
	{
		return false;
	}

	NavigationBenchmark = MakeShared<FASMassMonsterNavigationScenario>();
	FASMassMonsterNavigationScenario& Scenario = *NavigationBenchmark;
	Scenario.bCaptureCrowdDebug = FParse::Param(CommandLine, TEXT("ASMassNavCaptureCrowdDebug"));
	Scenario.bExit = FParse::Param(CommandLine, TEXT("ASMassNavExit"));
	const FCondition* Condition = Algo::FindByPredicate(Conditions, [&ConditionName](const FCondition& Candidate)
	{
		return ConditionName.Equals(Candidate.Name, ESearchCase::IgnoreCase);
	});
	FString Capture;
	FString RunId;
	UWorld* World = GetWorld();
	if (!Condition || !FParse::Value(CommandLine, TEXT("ASMassNavCapture="), Capture)
		|| !(Capture.Equals(TEXT("CSV")) || Capture.Equals(TEXT("Trace")))
		|| !FParse::Value(CommandLine, TEXT("ASMassNavRepeat="), Scenario.Run.Repeat)
		|| Scenario.Run.Repeat < 1 || Scenario.Run.Repeat > 3
		|| !FParse::Value(CommandLine, TEXT("ASMassNavRunId="), RunId) || !IsValidRunId(RunId)
		|| !World || World->GetNetMode() != NM_Standalone || World->GetMapName() != MapName)
	{
		FailNavigationBenchmark(TEXT("Use the functional test map in standalone with a valid condition, capture, repeat (1..3), and run ID."));
		return true;
	}

	Scenario.Arena = Condition->Arena;
	Scenario.bMoving = Condition->bMoving;
	Scenario.bTrace = Capture.Equals(TEXT("Trace"));
	Scenario.bDisableFog = FParse::Param(CommandLine, TEXT("ASMassNavNoFog"));
	FASMassNavigationRunInfo& Run = Scenario.Run;
	const bool bWideDetour = Scenario.Arena == EArena::WideDetour;
	const bool bDetourPair = bWideDetour && Condition->Count == DetourPairCount;
	FString ArenaYaw;
	const bool bHasArenaYaw = FParse::Value(CommandLine, TEXT("ASMassNavArenaYaw="), ArenaYaw);
	Run.bArenaMirrored = FParse::Param(CommandLine, TEXT("ASMassNavArenaMirror"));
	if ((bHasArenaYaw && ArenaYaw != TEXT("0") && ArenaYaw != TEXT("45") && ArenaYaw != TEXT("90"))
		|| ((bHasArenaYaw || Run.bArenaMirrored) && !bWideDetour))
	{
		FailNavigationBenchmark(TEXT("Arena yaw (0, 45, or 90 degrees) and mirroring are available only on WideDetour conditions."));
		return true;
	}
	Run.ArenaYawDegrees = bHasArenaYaw ? static_cast<float>(FCString::Atoi(*ArenaYaw)) : 0.0f;
	Scenario.ArenaFrame.Yaw = FRotator(0.0, Run.ArenaYawDegrees, 0.0).Quaternion();
	Scenario.ArenaFrame.bMirrored = Run.bArenaMirrored;
	const bool bTransformedArena = Run.ArenaYawDegrees != 0.0f || Run.bArenaMirrored;
	const bool bFullBarricade = FParse::Param(CommandLine, TEXT("ASMassNavFullBarricade"));
	const bool bPartialBarricade = FParse::Param(CommandLine, TEXT("ASMassNavPartialBarricade"));
	const bool bCycleBarricade = FParse::Param(CommandLine, TEXT("ASMassNavBarricadeCycles"));
	const bool bWideBarricadeArena = FParse::Param(CommandLine, TEXT("ASMassNavWideBarricadeArena"));
	const double CornerPassageWidth = bWideBarricadeArena ? WideBarricadePassageWidth : PassageWidth;
	if (bWideBarricadeArena && (Condition->Count != SlotCount || Scenario.Arena != EArena::Corner
		|| Scenario.bMoving || bTransformedArena || Scenario.bTrace))
	{
		FailNavigationBenchmark(TEXT("ASMassNavWideBarricadeArena requires untransformed Corner300 and CSV capture."));
		return true;
	}
	if (bFullBarricade || bPartialBarricade || bCycleBarricade)
	{
		if (static_cast<int32>(bFullBarricade) + bPartialBarricade + bCycleBarricade != 1
			|| Condition->Count != SlotCount || Scenario.Arena != EArena::Corner
			|| Scenario.bMoving || bTransformedArena || Scenario.bTrace)
		{
			FailNavigationBenchmark(TEXT("Use one barricade test with untransformed Corner300 and CSV capture."));
			return true;
		}
		Scenario.BarricadeTest = bFullBarricade ? EBarricadeTest::Full : (bPartialBarricade ? EBarricadeTest::Partial : EBarricadeTest::Cycles);
	}
	FString ObservationSeconds;
	if (FParse::Value(CommandLine, TEXT("ASMassNavObserveSeconds="), ObservationSeconds)
		&& (!FDefaultValueHelper::ParseDouble(ObservationSeconds, Scenario.ObservationSeconds)
			|| !FMath::IsFinite(Scenario.ObservationSeconds) || Scenario.ObservationSeconds <= 0.0))
	{
		FailNavigationBenchmark(TEXT("ASMassNavObserveSeconds must be a finite positive duration."));
		return true;
	}
	if (bWideDetour && !Scenario.bDisableFog)
	{
		FailNavigationBenchmark(TEXT("WideDetour conditions require ASMassNavNoFog."));
		return true;
	}
	if ((Scenario.bTrace && !CPUPROFILERTRACE_ENABLED) || (!Scenario.bTrace && !CSV_PROFILER))
	{
		FailNavigationBenchmark(TEXT("This executable does not support the selected profiler."));
		return true;
	}
	FParse::Value(CommandLine, TEXT("ASMassNavTraceStart="), Scenario.TraceStartSeconds);
	SpawnBatchSize = bDetourPair ? Condition->Count : 30;
	FParse::Value(CommandLine, TEXT("ASMassNavSpawnBatch="), SpawnBatchSize);
	if (!FMath::IsFinite(Scenario.TraceStartSeconds) || Scenario.TraceStartSeconds < 0.0
		|| (Scenario.bTrace && Scenario.TraceStartSeconds + TraceDuration > Scenario.ObservationSeconds)
		|| SpawnBatchSize < 1 || SpawnBatchSize > SlotCount)
	{
		FailNavigationBenchmark(TEXT("The trace window must fit inside the observation duration and spawn batch size must be 1..300."));
		return true;
	}
	if (bDetourPair && SpawnBatchSize < Condition->Count)
	{
		FailNavigationBenchmark(FString::Printf(TEXT("%s requires both monsters in the first spawn batch."), Condition->Name));
		return true;
	}

	AASGameMode* GameMode = World->GetAuthGameMode<AASGameMode>();
	const bool bWasDayNightTimerPaused = GameMode && GameMode->IsDebugDayNightTimerPaused();
	if (!GameMode || !GameMode->SetDebugDayNightTimerPaused(true))
	{
		FailNavigationBenchmark(TEXT("Could not pause the day/night timer before the capture."));
		return true;
	}
	if (!bWasDayNightTimerPaused)
	{
		Scenario.PausedGameMode = GameMode;
	}
	Run.bDayNightTimerPaused = true;
	UE_LOG(LogTemp, Display, TEXT("[MassNavigationBenchmark] Day/night timer paused"));

	SpawnInterval = 0.10f;
	MonsterCount = Condition->Count;
	WorldBehavior = EASMassMonsterWorldBehavior::NightAssault;
	EntityConfig = LoadObject<UMassEntityConfigAsset>(nullptr, MeleeConfigPath);
	UNavigationSystemV1* Navigation = UNavigationSystemV1::GetCurrent(World);
	if (!EntityConfig || !Navigation || !BuildArena(*World, *Navigation, Scenario.Arena, Scenario.ArenaFrame, CornerPassageWidth))
	{
		FailNavigationBenchmark(TEXT("The production melee config, world navigation, or runtime arena could not be initialized."));
		return true;
	}

	Run.Condition = Condition->Name;
	Run.Capture = Scenario.bTrace ? TEXT("Trace") : TEXT("CSV");
	Run.EntityConfig = EntityConfig->GetPathName();
	Run.ExpectedCount = MonsterCount;
	Run.PlayerTravelDistance = Scenario.bMoving ? PlayerTravel : 0.0;
	Run.PlayerSpeed = Scenario.bMoving ? PlayerSpeed : 0.0;
	Run.SpawnBatchSize = SpawnBatchSize;
	Run.SpawnInterval = SpawnInterval;
	Run.TraceStartSeconds = Scenario.bTrace ? Scenario.TraceStartSeconds : 0.0;
	Run.TraceDurationSeconds = Scenario.bTrace ? TraceDuration : 0.0;
	Run.OutputDirectory = FPaths::ConvertRelativePathToFull(FPaths::Combine(FPaths::ProjectSavedDir(),
		TEXT("Profiling"), TEXT("MassNavigationBenchmark"), RunId, Run.Condition,
		FString::Printf(TEXT("repeat-%d"), Run.Repeat), Run.Capture));
	IFileManager& Files = IFileManager::Get();
	if (Files.DirectoryExists(*Run.OutputDirectory) || !Files.MakeDirectory(*Run.OutputDirectory, true))
	{
		FailNavigationBenchmark(FString::Printf(TEXT("Use a fresh, writable output directory: %s"), *Run.OutputDirectory));
		return true;
	}

	Scenario.Entrance.HalfHeight = GateHalfHeight;
	if (bWideDetour)
	{
		const FArenaFrame& Frame = Scenario.ArenaFrame;
		Scenario.Entrance = MakeDetourGate(Frame, FVector(-DetourFlankCenter, 80.0, 0), -FVector::RightVector, DetourFlankWidth);
		Scenario.Exit = MakeDetourGate(Frame, FVector(DetourFlankCenter, DetourExitGateY, 0), FVector::RightVector, DetourFlankWidth);
		Run.TurnCenter = Frame.ToWorldPoint(FVector(-DetourFlankCenter, DetourTopCenter, 0));
		Run.SecondTurnCenter = Frame.ToWorldPoint(FVector(DetourFlankCenter, DetourTopCenter, 0));
		Run.StationaryCorners = {
			Frame.ToWorldPoint(FVector(-DetourBuildingHalfWidth, DetourBuildingTop, 0)),
			Frame.ToWorldPoint(FVector(DetourBuildingHalfWidth, DetourBuildingTop, 0))
		};
		const auto AddObservedCorner = [&Run](uint64 Id, const FASMassNavigationGate& Approach, const FASMassNavigationGate& Turn)
		{
			FASMassNavigationCornerSample& Corner = Run.ObservedCorners.AddDefaulted_GetRef();
			Corner.CornerId = Id;
			Corner.Entrance = Approach;
			Corner.Turn = Turn;
			Corner.Exit = Turn;
			Corner.Exit.Center += Turn.Forward * ObservedCornerExitDistance;
			Corner.TurnSign = FMath::Sign(FVector::CrossProduct(Approach.Forward, Turn.Forward).Z);
		};
		AddObservedCorner(1, MakeDetourGate(Frame, FVector(-DetourFlankCenter, DetourBuildingTop + ObservedCornerApproachDistance, 0),
			-FVector::RightVector, DetourFlankWidth), MakeDetourGate(Frame, FVector(-DetourBuildingHalfWidth, DetourTopCenter, 0),
			FVector::ForwardVector, DetourTopWidth));
		AddObservedCorner(2, MakeDetourGate(Frame, FVector(DetourBuildingHalfWidth - ObservedCornerApproachDistance, DetourTopCenter, 0),
			FVector::ForwardVector, DetourTopWidth), MakeDetourGate(Frame, FVector(DetourFlankCenter, DetourBuildingTop, 0),
			FVector::RightVector, DetourFlankWidth));
		Run.CornerWidth = static_cast<float>(FMath::Min(DetourFlankWidth, DetourTopWidth));
	}
	else if (Scenario.Arena == EArena::Corner)
	{
		const double TurnCenterX = CornerInsideWallX + CornerPassageWidth * 0.5;
		// Sample the entrance inside the straight throat, past the corner of the approach wall.
		// Keep the original mouth plane for the approach queue and spawn facing.
		Scenario.Entrance.Center = ArenaOrigin + FVector(80, 0, 0);
		Scenario.Entrance.HalfWidth = CornerPassageWidth * 0.5;
		Scenario.Entrance.QueuePlaneOffset = -170.0;
		Scenario.Exit = Scenario.Entrance;
		Scenario.Exit.QueuePlaneOffset = 0.0;
		Scenario.Exit.Center = ArenaOrigin + FVector(TurnCenterX, 750, 0);
		Scenario.Exit.Forward = FVector::RightVector;
		Run.TurnCenter = ArenaOrigin + FVector(TurnCenterX, 0, 0);
		Run.CornerWidth = CornerPassageWidth;
	}
	else
	{
		Scenario.Entrance.Center = ArenaOrigin + FVector(-90, 1000, 0);
		Scenario.Entrance.HalfWidth = 2450.0;
		Scenario.Exit = Scenario.Entrance;
		Scenario.Exit.Center.X = ArenaOrigin.X;
	}

	Scenario.Deadline = FPlatformTime::Seconds() + StartupTimeout;
	GetWorldTimerManager().SetTimer(StartTimer, this, &AASMassMonsterFunctionalTestActor::TryStartTest, 3.0f, false);
	UE_LOG(LogTemp, Display, TEXT("[MassNavigationBenchmark] Configured %s repeat=%d capture=%s output=%s"),
		*Run.Condition, Run.Repeat, *Run.Capture, *Run.OutputDirectory);
	if (bDetourPair || bTransformedArena)
	{
		UE_LOG(LogTemp, Display, TEXT("[MassNavigationBenchmark] Arena yaw=%.0f mirrored=%d"),
			Run.ArenaYawDegrees, Run.bArenaMirrored);
	}
	return true;
}

void AASMassMonsterFunctionalTestActor::WaitForNavigationBenchmark(const FString& Reason)
{
	if (FPlatformTime::Seconds() >= NavigationBenchmark->Deadline)
	{
		FailNavigationBenchmark(FString::Printf(TEXT("Setup timed out: %s"), *Reason));
		return;
	}
	GetWorldTimerManager().SetTimer(StartTimer, this, &AASMassMonsterFunctionalTestActor::TryStartTest, 0.25f, false);
}

void AASMassMonsterFunctionalTestActor::PrepareNavigationBenchmark()
{
	using namespace ASMassNavigationScenario;
	FASMassMonsterNavigationScenario& Scenario = *NavigationBenchmark;
	FASMassNavigationRunInfo& Run = Scenario.Run;
	UWorld& World = *GetWorld();
	APlayerController* Controller = World.GetFirstPlayerController();
	ACharacter* Player = Controller ? Cast<ACharacter>(Controller->GetPawn()) : nullptr;
	if (!Player || !Player->GetCapsuleComponent() || !Controller->PlayerCameraManager
		|| !UAbilitySystemBlueprintLibrary::GetAbilitySystemComponent(Player))
	{
		WaitForNavigationBenchmark(TEXT("Player Pawn and its ability system are unavailable."));
		return;
	}
	const UASVisionWorldSubsystem* Vision = Scenario.bDisableFog ? UASVisionWorldSubsystem::Get(&World) : nullptr;
	AASFogOfWarManager* FogManager = Vision ? Vision->GetFogOfWarManager() : nullptr;
	if (Scenario.bDisableFog && !FogManager)
	{
		WaitForNavigationBenchmark(TEXT("The fog-of-war manager is unavailable for the no-fog observation."));
		return;
	}

	UASMassMonsterSubsystem* MonsterSubsystem = World.GetSubsystem<UASMassMonsterSubsystem>();
	if (!MonsterSubsystem || MonsterSubsystem->GetManagedMonsterCount() != 0)
	{
		FailNavigationBenchmark(TEXT("The benchmark requires an empty Mass monster world before spawning."));
		return;
	}
	const FMassEntityTemplate& EntityTemplate = EntityConfig->GetOrCreateEntityTemplate(World);
	const FMassElementBitSet& Elements = EntityTemplate.GetCompositionDescriptor().GetElementsBitSet();
	const FASMassMonsterConfigFragment* Config = nullptr;
	for (const FConstSharedStruct& Fragment : EntityTemplate.GetSharedFragmentValues().GetConstSharedFragments())
	{
		if (const FASMassMonsterConfigFragment* Match = Fragment.GetPtr<FASMassMonsterConfigFragment>())
		{
			Config = Match;
			break;
		}
	}
	if (!EntityTemplate.IsValid() || !Config || !ASMassMonsterUsesPrimaryMelee(Config->AttackPattern)
		|| !Elements.Contains<FAgentRadiusFragment>() || !Elements.Contains<FAgentHeightFragment>())
	{
		FailNavigationBenchmark(TEXT("The production template is missing the melee Mass configuration or navigation agent fragments."));
		return;
	}
	if ((Scenario.BarricadeTest == EBarricadeTest::Full || Scenario.BarricadeTest == EBarricadeTest::Partial)
		&& !Elements.Contains<FASMassMonsterAttackTimingFragment>())
	{
		FailNavigationBenchmark(TEXT("The barricade contact sample requires the scheduled melee attack-start fragment."));
		return;
	}
	Run.AgentRadius = FAgentRadiusFragment().Radius;
	Run.AgentHeight = FAgentHeightFragment().Height;
	for (const FInstancedStruct& Fragment : EntityTemplate.GetInitialFragmentValues())
	{
		if (const FAgentRadiusFragment* Radius = Fragment.GetPtr<FAgentRadiusFragment>())
		{
			Run.AgentRadius = Radius->Radius;
		}
		if (const FAgentHeightFragment* Height = Fragment.GetPtr<FAgentHeightFragment>())
		{
			Run.AgentHeight = Height->Height;
		}
	}
	Run.PathRefreshInterval = Config->PathRefreshInterval;
	Run.TargetMoveRepathDistance = Config->TargetMoveRepathDistance;
	if (Run.AgentRadius <= 0.0f || Run.AgentHeight <= 0.0f || Run.AgentRadius * 2.0 > SlotSpacing
		|| (Scenario.bMoving && PlayerTravel <= Run.TargetMoveRepathDistance))
	{
		FailNavigationBenchmark(TEXT("The production agent dimensions or repath distance exceed the scenario's spacing or player travel."));
		return;
	}

	// Same approach limit used by the engagement subsystem. Test against the nearest point on the exit plane.
	const bool bWideDetour = Scenario.Arena == EArena::WideDetour;
	const bool bDetourPair = bWideDetour && MonsterCount == DetourPairCount;
	const bool bObserveCorner = Scenario.bDisableFog && Scenario.Arena == EArena::Corner && !Scenario.bMoving;
	const FArenaFrame& Frame = Scenario.ArenaFrame;
	FVector LocalPlayerStart = bWideDetour ? DetourPlayerStart : bObserveCorner ? ObservedCornerPlayerStart : PlayerStart;
	if (Scenario.Arena == EArena::Corner)
	{
		LocalPlayerStart.X = Run.TurnCenter.GetValue().X - ArenaOrigin.X;
	}
	const FVector GroundPlayerStart = Frame.ToWorldPoint(LocalPlayerStart);
	const double EngagementDistance = Player->GetCapsuleComponent()->GetScaledCapsuleRadius()
		+ Config->AttackRange + Config->HitRadius + FMath::Max(200.0f, Run.AgentRadius * 3.0f);
	Run.MinDistanceToEngagement = FVector::DotProduct(GroundPlayerStart - Scenario.Exit.Center, Scenario.Exit.Forward);
	if (Run.MinDistanceToEngagement <= EngagementDistance)
	{
		FailNavigationBenchmark(FString::Printf(TEXT("The exit is too close to a possible engagement slot: %.1f cm vs %.1f cm."),
			Run.MinDistanceToEngagement, EngagementDistance));
		return;
	}

	const UNavigationSystemV1* Navigation = UNavigationSystemV1::GetCurrent(&World);
	FNavAgentProperties Agent(Run.AgentRadius, Run.AgentHeight);
	Agent.SetPreferredNavData(ARecastNavMesh::StaticClass());
	const FVector LocalFirstSlot = bWideDetour ? (bDetourPair ? DetourPairSpawnSlots[0] : DetourFirstSpawn)
		: FVector(-340, 0, 0);
	const FVector FirstSlot = Frame.ToWorldPoint(LocalFirstSlot);
	const ANavigationData* NavData = Navigation ? Navigation->GetNavDataForProps(Agent, FirstSlot) : nullptr;
	FNavLocation StartGoal;
	FNavLocation EndGoal;
	if (!NavData || !ProjectFloor(*Navigation, *NavData, GroundPlayerStart, StartGoal)
		|| (Scenario.bMoving && !ProjectFloor(*Navigation, *NavData, GroundPlayerStart
			+ FVector(0, PlayerTravel, 0), EndGoal)))
	{
		WaitForNavigationBenchmark(TEXT("The production agent's NavData cannot project the benchmark target to the arena floor."));
		return;
	}
	Run.NavData = NavData->GetPathName();
	Run.NavDataRadius = NavData->GetConfig().AgentRadius;
	Run.NavDataHeight = NavData->GetConfig().AgentHeight;
	if (const ARecastNavMesh* Recast = Cast<ARecastNavMesh>(NavData))
	{
		Run.NavDataMaxSlope = Recast->AgentMaxSlope;
	}

	FASMassNavigationGate DetourTopGate;
	if (bWideDetour)
	{
		DetourTopGate = MakeDetourGate(Frame, FVector(0, DetourTopCenter, 0), FVector::ForwardVector, DetourTopWidth);
		const auto EntranceSpan = MeasureDetourCrossSection(*Navigation, *NavData, Scenario.Entrance, Run.AgentRadius, *this);
		const auto TopSpan = MeasureDetourCrossSection(*Navigation, *NavData, DetourTopGate, Run.AgentRadius, *this);
		const auto ExitSpan = MeasureDetourCrossSection(*Navigation, *NavData, Scenario.Exit, Run.AgentRadius, *this);
		if (!EntranceSpan || !TopSpan || !ExitSpan)
		{
			WaitForNavigationBenchmark(FString::Printf(
				TEXT("NavData %s has no continuous cross-section for %d agent centers at the detour entrance, top, or exit."),
				*Run.NavData, DetourWidthSamples));
			return;
		}
		Run.MinimumNavGateWidthCm = static_cast<float>(FMath::Min3(*EntranceSpan, *TopSpan, *ExitSpan));
	}

	const int32 ProjectedSlotCount = bDetourPair ? MonsterCount : SlotCount;
	PendingSpawnTransforms.Reset(ProjectedSlotCount);
	for (int32 Index = 0; Index < ProjectedSlotCount; ++Index)
	{
		const int32 Column = Index % Columns;
		const int32 Side = Column % 2 == 0 ? -Column / 2 : (Column + 1) / 2;
		const double RowOffset = SlotSpacing * (Index / Columns);
		const double SideOffset = SlotSpacing * Side;
		const FVector LocalSlot = bDetourPair ? DetourPairSpawnSlots[Index]
			: LocalFirstSlot + (bWideDetour ? FVector(SideOffset, RowOffset, 0) : FVector(-RowOffset, SideOffset, 0));
		const FVector Slot = Frame.ToWorldPoint(LocalSlot);
		FNavLocation Projected;
		if (Navigation->GetNavDataForProps(Agent, Slot) != NavData
			|| !ProjectFloor(*Navigation, *NavData, Slot, Projected)
			|| FVector::DotProduct(Projected.Location - Scenario.Entrance.Center, Scenario.Entrance.Forward) >= 0.0)
		{
			WaitForNavigationBenchmark(FString::Printf(TEXT("NavData %s cannot project spawn slot %d to the same floor before the entrance."),
				*Run.NavData, Index));
			return;
		}
		const FVector& SpawnLocation = Projected.Location;
		for (const FTransform& Other : PendingSpawnTransforms)
		{
			if (FVector::DistSquared2D(Other.GetLocation(), SpawnLocation) < FMath::Square(2.0 * Run.AgentRadius))
			{
				FailNavigationBenchmark(FString::Printf(TEXT("Spawn slot %d overlaps another agent body."), Index));
				return;
			}
		}
		const FVector Opening = Scenario.Entrance.Center + Scenario.Entrance.Forward * Scenario.Entrance.QueuePlaneOffset;
		const FRotator Facing = bWideDetour ? Scenario.Entrance.Forward.Rotation()
			: (Opening - SpawnLocation).GetSafeNormal2D().Rotation();
		PendingSpawnTransforms.Emplace(Facing, SpawnLocation);
	}

	const auto FindFullPath = [&](const FVector& From, const FVector& Goal) -> FNavPathSharedPtr
	{
		FPathFindingQuery Query(this, *NavData, From, Goal);
		Query.SetAllowPartialPaths(false);
		const FPathFindingResult Result = NavData->FindPath(Agent, Query);
		const bool bHasFullPath = Result.IsSuccessful() && Result.Path.IsValid() && !Result.Path->IsPartial();
		return bHasFullPath ? Result.Path : FNavPathSharedPtr{};
	};
	const auto CheckApproach = [&](int32 SlotIndex, const FNavLocation& Goal)
	{
		const FNavPathSharedPtr Path = FindFullPath(PendingSpawnTransforms[SlotIndex].GetLocation(), Goal.Location);
		if (!Path.IsValid())
		{
			return false;
		}
		const auto EntranceCrossing = FindPathGateCrossing(*Path, Scenario.Entrance);
		if (!bWideDetour)
		{
			return EntranceCrossing.IsSet() && FindPathGateCrossing(*Path, Scenario.Exit).IsSet();
		}
		const auto TopCrossing = EntranceCrossing
			? FindPathGateCrossing(*Path, DetourTopGate, *EntranceCrossing) : TOptional<double>{};
		if (!TopCrossing || !FindPathGateCrossing(*Path, Scenario.Exit, *TopCrossing).IsSet())
		{
			return false;
		}
		if (bDetourPair)
		{
			TOptional<double> Previous = EntranceCrossing;
			for (const FASMassNavigationCornerSample& Corner : Run.ObservedCorners)
			{
				for (const FASMassNavigationGate* Gate : {&Corner.Entrance, &Corner.Turn, &Corner.Exit})
				{
					Previous = FindPathGateCrossing(*Path, *Gate, *Previous);
					if (!Previous)
					{
						return false;
					}
				}
			}
		}
		return true;
	};
	if (!CheckApproach(0, StartGoal) || (Scenario.bMoving && !CheckApproach(0, EndGoal)))
	{
		WaitForNavigationBenchmark(FString::Printf(TEXT("Representative full path through both gates is unavailable on %s."), *Run.NavData));
		return;
	}
	if (bWideDetour)
	{
		const int32 PairSlots[] = {1};
		const int32 GridSlots[] = {Columns - 2, Columns - 1, SlotCount - Columns};
		const TConstArrayView<int32> RepresentativeSlots = bDetourPair
			? MakeArrayView(PairSlots, ProjectedSlotCount - 1) : MakeArrayView(GridSlots);
		for (const int32 SlotIndex : RepresentativeSlots)
		{
			if (!CheckApproach(SlotIndex, StartGoal))
			{
				WaitForNavigationBenchmark(FString::Printf(
					TEXT("NavData %s cannot connect slot %d through the entrance, around the building, and through the exit."),
					*Run.NavData, SlotIndex));
				return;
			}
		}
		UE_LOG(LogTemp, Display,
			TEXT("[MassNavigationBenchmark] Wide detour nominal minimum width=%.1f cm sampled NavData center span=%.1f cm centers=%d"),
			Run.CornerWidth, Run.MinimumNavGateWidthCm, DetourWidthSamples);
	}

	PendingSpawnTransforms.SetNum(MonsterCount, EAllowShrinking::No);
	Scenario.Player = Player;
	Scenario.Controller = Controller;
	Scenario.PlayerStart = GroundPlayerStart
		+ FVector(0, 0, Player->GetCapsuleComponent()->GetScaledCapsuleHalfHeight() + 2.0);
	if (!Player->SetActorLocationAndRotation(Scenario.PlayerStart, FRotator(0, -90.0 + Run.ArenaYawDegrees, 0), false,
			nullptr, ETeleportType::TeleportPhysics))
	{
		FailNavigationBenchmark(TEXT("Failed to place the server Pawn on the benchmark floor."));
		return;
	}
	Player->GetCharacterMovement()->StopMovementImmediately();
	Scenario.bRestoreControllerInput = Controller->InputEnabled();
	Scenario.bRestorePawnInput = Player->InputEnabled();
	Controller->DisableInput(Controller);
	Player->DisableInput(Controller);
	const FRotator ArenaCameraRotation(CameraRotation.Pitch, CameraRotation.Yaw + Run.ArenaYawDegrees, CameraRotation.Roll);
	ACameraActor* Camera = World.SpawnActor<ACameraActor>(
		bWideDetour ? Frame.ToWorldPoint(DetourCameraLocation) : bObserveCorner ? ObservedCornerCameraLocation : CameraLocation,
		ArenaCameraRotation);
	if (!Camera)
	{
		FailNavigationBenchmark(TEXT("Could not create the fixed benchmark camera."));
		return;
	}
	Scenario.Camera = Camera;
	Scenario.PreviousViewTarget = Controller->GetViewTarget();
	Scenario.bWasAutoManageCameraTarget = Controller->bAutoManageActiveCameraTarget;
	Controller->bAutoManageActiveCameraTarget = false;
	Camera->GetCameraComponent()->SetFieldOfView(CameraFov);
	Camera->GetCameraComponent()->SetAspectRatio(16.0f / 9.0f);
	Camera->GetCameraComponent()->SetConstraintAspectRatio(true);
	Controller->SetViewTarget(Camera);
	Run.CameraLocation = Camera->GetActorLocation();
	Run.CameraRotation = Camera->GetActorRotation();
	Run.CameraFov = Camera->GetCameraComponent()->FieldOfView;
	if (FogManager)
	{
		Scenario.FogManager = FogManager;
		Scenario.bWasMapRevealed = FogManager->IsDebugMapRevealed();
		FogManager->SetDebugMapRevealed(true);
		Run.bFogDisabled = FogManager->IsDebugMapRevealed() && FogManager->IsLocationVisibleLocally(FirstSlot);
		if (!Run.bFogDisabled)
		{
			FailNavigationBenchmark(TEXT("Could not disable fog of war for the benchmark arena."));
			return;
		}
	}
	GrantPlayerInvulnerability();
	if (ModifiedAbilitySystems.IsEmpty())
	{
		FailNavigationBenchmark(TEXT("The server Pawn did not receive the functional test invulnerability tag."));
		return;
	}

#if CSV_PROFILER
	if (!Scenario.bTrace)
	{
		FCsvProfiler* Csv = FCsvProfiler::Get();
		if (FCsvProfiler::IsCapturing() || Csv->IsWritingFile() || Csv->IsEndCapturePending())
		{
			FailNavigationBenchmark(TEXT("An existing CSV profile capture is active."));
			return;
		}
		Csv->BeginCapture(-1, Run.OutputDirectory, TEXT("profile.csv"));
		Scenario.bCsvRequested = true;
	}
#endif
	Scenario.Deadline = FPlatformTime::Seconds() + OutputTimeout;
	Scenario.TickHandle = FWorldDelegates::OnWorldPreActorTick.AddUObject(this,
		&AASMassMonsterFunctionalTestActor::TickNavigationBenchmark);
}

void AASMassMonsterFunctionalTestActor::TickNavigationBenchmark(UWorld* World, ELevelTick TickType, float)
{
	using namespace ASMassNavigationScenario;
	if (World != GetWorld() || TickType != LEVELTICK_All || !NavigationBenchmark)
	{
		return;
	}
	FASMassMonsterNavigationScenario& Scenario = *NavigationBenchmark;
	if (Scenario.bRunRecorded)
	{
		CompleteNavigationBenchmarkRun();
		return;
	}
	ACharacter* Player = Scenario.Player.Get();
	const APlayerController* Controller = Scenario.Controller.Get();
	if (!Player || !Controller || Controller->GetPawn() != Player
		|| !Scenario.Camera.IsValid() || Controller->GetViewTarget() != Scenario.Camera.Get())
	{
		FailNavigationBenchmark(TEXT("The controlled server Pawn or fixed camera changed during the run."));
		return;
	}
	const AASFogOfWarManager* FogManager = Scenario.FogManager.Get();
	if (Scenario.bDisableFog && (!FogManager || !FogManager->IsDebugMapRevealed()))
	{
		FailNavigationBenchmark(TEXT("Fog of war was restored during the no-fog benchmark."));
		return;
	}
	if (Scenario.StartSeconds < 0.0)
	{
#if CSV_PROFILER
		if (!Scenario.bTrace && !FCsvProfiler::IsCapturing())
		{
			if (FPlatformTime::Seconds() >= Scenario.Deadline)
			{
				FailNavigationBenchmark(TEXT("CSV capture did not start."));
			}
			return;
		}
#endif
		StartNavigationBenchmarkRun();
		return;
	}

	const double Elapsed = World->GetTimeSeconds() - Scenario.StartSeconds;
	if (!ObserveBarricadeTraversal(*World, Scenario, Elapsed))
	{
		FailNavigationBenchmark(TEXT("Barricade installation or removal failed during the capture."));
		return;
	}
	static constexpr int32 CrowdDebugModes[] = { 1, 2 };
	if (Scenario.bCaptureCrowdDebug && Elapsed >= CrowdDebugCaptureSeconds && !FScreenshotRequest::IsScreenshotRequested())
	{
		if (Scenario.NextCrowdDebugScreenshot < UE_ARRAY_COUNT(CrowdDebugModes))
		{
			IConsoleManager& Console = IConsoleManager::Get();
			IConsoleVariable* DebugMode = Console.FindConsoleVariable(CrowdDebugModeCVar);
			IConsoleVariable* DebugCenter = Console.FindConsoleVariable(CrowdDebugCenterCVar);
			IConsoleVariable* DebugRadius = Console.FindConsoleVariable(CrowdDebugRadiusCVar);
			if (!DebugMode || !DebugCenter || !DebugRadius)
			{
				FailNavigationBenchmark(TEXT("The Mass monster crowd debug console variables are not registered."));
				return;
			}
			if (!Scenario.CrowdDebugCenterOverride)
			{
				Scenario.CrowdDebugCenterOverride = MakeUnique<FScopedCVar<const TCHAR*>>(CrowdDebugCenterCVar, TEXT("15150 -250"));
				Scenario.CrowdDebugRadiusOverride = MakeUnique<FScopedCVar<int32>>(CrowdDebugRadiusCVar, 4000);
			}
			const int32 Mode = CrowdDebugModes[Scenario.NextCrowdDebugScreenshot];
			Scenario.CrowdDebugModeOverride.Reset();
			Scenario.CrowdDebugModeOverride = MakeUnique<FScopedCVar<int32>>(CrowdDebugModeCVar, Mode);
			if (DebugMode->GetInt() != Mode || DebugCenter->GetString() != TEXT("15150 -250") || DebugRadius->GetFloat() != 4000.0f)
			{
				FailNavigationBenchmark(TEXT("The Mass monster crowd capture settings were overridden by higher-priority console settings."));
				return;
			}
			const FString File = FPaths::Combine(Scenario.Run.OutputDirectory, FString::Printf(TEXT("CrowdDebug-%d.png"), Mode));
			FScreenshotRequest::RequestScreenshot(File, false, false, false);
			++Scenario.NextCrowdDebugScreenshot;
			UE_LOG(LogTemp, Display, TEXT("[MassNavigationBenchmark] Crowd debug %d screenshot requested at %.3fs center='%s' radius=%.0f: %s"),
				Mode, Elapsed, *DebugCenter->GetString(), DebugRadius->GetFloat(), *File);
		}
		else
		{
			Scenario.CrowdDebugModeOverride.Reset();
			Scenario.CrowdDebugRadiusOverride.Reset();
			Scenario.CrowdDebugCenterOverride.Reset();
			Scenario.bCaptureCrowdDebug = false;
		}
	}
	if (Scenario.bTrace)
	{
		if (Scenario.ActualTraceStartSeconds < 0.0 && Elapsed >= Scenario.TraceStartSeconds
			&& !StartNavigationBenchmarkTrace())
		{
			return;
		}
		if (bTraceCaptureActive && Elapsed >= Scenario.TraceStartSeconds + TraceDuration)
		{
			TRACE_BOOKMARK(TEXT("MassNavigationBenchmark.TraceWindowEnd %.3f"), Elapsed);
			if (!FTraceAuxiliary::Stop())
			{
				FailNavigationBenchmark(TEXT("The Insights trace stopped before its requested window ended."));
				return;
			}
			bTraceCaptureActive = false;
			UE_LOG(LogTemp, Display, TEXT("[MassNavigationBenchmark] Trace window %.3f–%.3f s"),
				Scenario.ActualTraceStartSeconds, Elapsed);
		}
	}
	if (Elapsed >= Scenario.ObservationSeconds)
	{
		if (Scenario.BarricadeTest == EBarricadeTest::Partial)
		{
			UE_LOG(LogTemp, Display, TEXT("[MassNavigationBenchmark] Partial barricade passed=%d spawned=%d"),
				Scenario.DetourPasses.Num(), MonsterCount);
		}
		// This is a pre-actor tick. The preceding complete frame is the last one inside the observation window.
		const UASMassMonsterSubsystem* MonsterSubsystem = World->GetSubsystem<UASMassMonsterSubsystem>();
		if (!MonsterSubsystem || NextSpawnIndex != MonsterCount || MonsterSubsystem->GetManagedMonsterCount() != MonsterCount)
		{
			FailNavigationBenchmark(TEXT("The final Mass monster count differs from the scenario input."));
			return;
		}
#if CSV_PROFILER
		if (!Scenario.bTrace)
		{
			if (!FCsvProfiler::IsCapturing())
			{
				FailNavigationBenchmark(TEXT("The CSV profiler stopped before its requested window ended."));
				return;
			}
			CSV_EVENT_GLOBAL(TEXT("MassNavigationBenchmark.End %.3f"), Elapsed);
			Scenario.CsvOutput = FCsvProfiler::Get()->EndCapture();
			bCsvCaptureActive = false;
		}
#endif
		if (!Scenario.Collector->Finish(Scenario.ObservationSeconds))
		{
			FailNavigationBenchmark(TEXT("Could not finish the benchmark counters and summary."));
			return;
		}
		Scenario.Collector.Reset();
		Scenario.bRunRecorded = true;
		Scenario.Deadline = FPlatformTime::Seconds() + OutputTimeout;
		return;
	}

	const double RoundTrip = 2.0 * PlayerTravel;
	const double Along = FMath::Fmod(Elapsed * PlayerSpeed, RoundTrip);
	const double Offset = Scenario.bMoving ? FMath::Min(Along, RoundTrip - Along) : 0.0;
	const FVector DesiredLocation = Scenario.PlayerStart + FVector(0, Offset, 0);
	Player->SetActorLocation(DesiredLocation, false, nullptr, ETeleportType::TeleportPhysics);
	if (FVector::DistSquared2D(Player->GetActorLocation(), DesiredLocation) > 1.0)
	{
		FailNavigationBenchmark(TEXT("The authoritative player location did not follow the benchmark path."));
		return;
	}
	Scenario.Collector->RecordPlayerLocation(Player->GetActorLocation());
}

void AASMassMonsterFunctionalTestActor::StartNavigationBenchmarkRun()
{
	using namespace ASMassNavigationScenario;
	FASMassMonsterNavigationScenario& Scenario = *NavigationBenchmark;
	UWorld& World = *GetWorld();
	if (FASMassMonsterNavigationBenchmark::Find(&World))
	{
		FailNavigationBenchmark(TEXT("This world is already running another navigation benchmark."));
		return;
	}
	Scenario.StartSeconds = World.GetTimeSeconds();
	Scenario.Run.FrameRateLimit = GEngine ? GEngine->GetMaxFPS() : 0.0f;
	Scenario.Player->SetActorLocation(Scenario.PlayerStart, false, nullptr, ETeleportType::TeleportPhysics);
	Scenario.Run.PlayerStart = Scenario.Player->GetActorLocation();
	if (Scenario.bTrace && Scenario.TraceStartSeconds == 0.0 && !StartNavigationBenchmarkTrace())
	{
		return;
	}
	bCsvCaptureActive = !Scenario.bTrace;
	if (Scenario.bCaptureCrowdDebug
		&& Scenario.ObservationSeconds <= ASMassNavigationScenario::CrowdDebugCaptureSeconds)
	{
		FailNavigationBenchmark(TEXT("Crowd debug screenshots require an observation longer than 10 seconds."));
		return;
	}
	Scenario.Collector = MakeUnique<FASMassMonsterNavigationBenchmark>(World, Scenario.Run, Scenario.Entrance, Scenario.Exit);
	Scenario.Collector->RecordPlayerLocation(Scenario.Run.PlayerStart);
	if (Scenario.BarricadeTest == EBarricadeTest::Full || Scenario.BarricadeTest == EBarricadeTest::Partial)
	{
		// Install after the fixture's unobstructed path checks, before spawning the horde.
		const bool bPartial = Scenario.BarricadeTest == EBarricadeTest::Partial;
		const double PassageHalfWidth = Scenario.Run.CornerWidth * 0.5;
		const double BarricadeHalfWidth = bPartial ? PassageHalfWidth * PartialBarricadeFraction : PassageHalfWidth + 1.0;
		Scenario.TestBarricade = InstallTestBarricade(World, BarricadeCenter, BarricadeHalfWidth);
		if (!Scenario.TestBarricade.IsValid())
		{
			FailNavigationBenchmark(TEXT("Could not install the benchmark barricade."));
			return;
		}
		if (bPartial && Scenario.Run.CornerWidth == WideBarricadePassageWidth
			&& !ValidatePartialBarricadeBypass(World, *Scenario.TestBarricade.Get(), Scenario.Run))
		{
			FailNavigationBenchmark(TEXT("The partial barricade fixture did not leave two clear body tracks on each side."));
			return;
		}
		const auto* Targets = World.GetSubsystem<UASMonsterTargetSubsystem>();
		FASTargetSnapshot BarricadeTarget;
		if (!Targets || !Targets->ResolveTarget(Targets->FindTargetForActor(Scenario.TestBarricade.Get()), BarricadeTarget)
			|| BarricadeTarget.Capabilities != EASMonsterTargetCapability::BlockingTarget)
		{
			FailNavigationBenchmark(TEXT("The benchmark barricade did not register as a BlockingTarget-only actor."));
			return;
		}
		Scenario.Collector->SetBarricadeAttackFixture(Scenario.TestBarricade.Get());
		UE_LOG(LogTemp, Display, TEXT("[MassNavigationBenchmark] Installed %s barricade at %s target=%d:%d"),
			bPartial ? TEXT("partial") : TEXT("full-width"), *BarricadeCenter.ToString(),
			BarricadeTarget.Handle.Id, BarricadeTarget.Handle.Generation);
	}
	NextSpawnIndex = 0;
	TRACE_BOOKMARK(TEXT("MassNavigationBenchmark.RunStart %s repeat=%d"), *Scenario.Run.Condition, Scenario.Run.Repeat);
	CSV_EVENT_GLOBAL(TEXT("MassNavigationBenchmark.RunStart %s repeat=%d"), *Scenario.Run.Condition, Scenario.Run.Repeat);
	const bool bDetourPair = Scenario.Arena == EArena::WideDetour && MonsterCount == DetourPairCount;
	const int32 ProjectedSlotCount = bDetourPair ? MonsterCount : SlotCount;
	UE_LOG(LogTemp, Display,
		TEXT("[MassNavigationBenchmark] Run start condition=%s repeat=%d projected_slots=%d fogDisabled=%d player=(%s) camera=(%s, %s, fov=%.1f)"),
		*Scenario.Run.Condition, Scenario.Run.Repeat, ProjectedSlotCount,
		Scenario.Run.bFogDisabled ? 1 : 0, *Scenario.Run.PlayerStart.ToString(), *Scenario.Run.CameraLocation.ToString(),
		*Scenario.Run.CameraRotation.ToString(), Scenario.Run.CameraFov);
	if (MonsterCount == 0)
	{
		HandleSpawnComplete();
		return;
	}
	SpawnNextBatch();
	if (NavigationBenchmark && NextSpawnIndex < PendingSpawnTransforms.Num())
	{
		GetWorldTimerManager().SetTimer(SpawnBatchTimer, this,
			&AASMassMonsterFunctionalTestActor::SpawnNextBatch, SpawnInterval, true);
	}
}

bool AASMassMonsterFunctionalTestActor::StartNavigationBenchmarkTrace()
{
	FASMassMonsterNavigationScenario& Scenario = *NavigationBenchmark;
	const FString TraceFile = FPaths::Combine(Scenario.Run.OutputDirectory, TEXT("profile.utrace"));
	if (FTraceAuxiliary::IsConnected()
		|| !FTraceAuxiliary::Start(FTraceAuxiliary::EConnectionType::File, *TraceFile, TEXT("cpu,frame,bookmark")))
	{
		FailNavigationBenchmark(TEXT("Could not start the Insights trace. Check for an existing connection and a writable destination."));
		return false;
	}
	bTraceCaptureActive = true;
	Scenario.ActualTraceStartSeconds = GetWorld()->GetTimeSeconds() - Scenario.StartSeconds;
	TRACE_BOOKMARK(TEXT("MassNavigationBenchmark.TraceWindowStart %.3f"), Scenario.ActualTraceStartSeconds);
	return true;
}

FASMassMonsterSpawnResult AASMassMonsterFunctionalTestActor::SpawnNavigationBenchmarkBatch(
	UASMassMonsterSubsystem& Subsystem, const TArray<FTransform>& Batch)
{
	TRACE_CPUPROFILER_EVENT_SCOPE(ASMassNavigationBenchmark_SpawnBatch);
	CSV_SCOPED_TIMING_STAT_EXCLUSIVE(ASMassNavigationBenchmark_SpawnBatch);
	if (NextSpawnIndex == 0)
	{
		TRACE_BOOKMARK(TEXT("MassNavigationBenchmark.FirstSpawn"));
		CSV_EVENT_GLOBAL(TEXT("MassNavigationBenchmark.FirstSpawn"));
	}
	TArray<FMassEntityHandle> Entities;
	FASMassMonsterSpawnResult Result = Subsystem.SpawnMonsters(*EntityConfig, Batch, WorldBehavior, Entities);
	if (!Result.IsSuccess())
	{
		return Result;
	}

	const FASMassNavigationRunInfo& Run = NavigationBenchmark->Run;
	if (NavigationBenchmark->BarricadeTest == ASMassNavigationScenario::EBarricadeTest::Partial
		|| NavigationBenchmark->BarricadeTest == ASMassNavigationScenario::EBarricadeTest::Cycles)
	{
		NavigationBenchmark->BarricadeTestMonsters.Append(Entities);
	}
	const FMassEntityManager& Manager = GetWorld()->GetSubsystem<UMassEntitySubsystem>()->GetEntityManager();
	for (const FMassEntityHandle Entity : Entities)
	{
		const float Radius = Manager.GetFragmentDataChecked<FAgentRadiusFragment>(Entity).Radius;
		const float Height = Manager.GetFragmentDataChecked<FAgentHeightFragment>(Entity).Height;
		if (!FMath::IsNearlyEqual(Radius, Run.AgentRadius) || !FMath::IsNearlyEqual(Height, Run.AgentHeight))
		{
			Result.Status = EASMassMonsterSpawnStatus::InvalidEntityConfig;
			Result.ErrorMessage = TEXT("The spawned Mass navigation agent differs from its production template.");
			return Result;
		}
		NavigationBenchmark->Collector->RegisterSpawn(Entity,
			Manager.GetFragmentDataChecked<FTransformFragment>(Entity).GetTransform().GetLocation());
	}
	return Result;
}

void AASMassMonsterFunctionalTestActor::CompleteNavigationBenchmarkSpawning()
{
	NavigationBenchmark->Collector->MarkSpawnComplete();
	const double Elapsed = GetWorld()->GetTimeSeconds() - NavigationBenchmark->StartSeconds;
	TRACE_BOOKMARK(TEXT("MassNavigationBenchmark.SpawnComplete count=%d t=%.3f"), NextSpawnIndex, Elapsed);
	CSV_EVENT_GLOBAL(TEXT("MassNavigationBenchmark.SpawnComplete count=%d t=%.3f"), NextSpawnIndex, Elapsed);
	UE_LOG(LogTemp, Display, TEXT("[MassNavigationBenchmark] Spawn complete count=%d t=%.3f"), NextSpawnIndex, Elapsed);
}

void AASMassMonsterFunctionalTestActor::CompleteNavigationBenchmarkRun()
{
	const FASMassMonsterNavigationScenario& Scenario = *NavigationBenchmark;
	const FString Profile = FPaths::Combine(Scenario.Run.OutputDirectory,
		Scenario.bTrace ? TEXT("profile.utrace") : TEXT("profile.csv"));
	const bool bCaptureReady = Scenario.bTrace || Scenario.CsvOutput.IsReady();
	if (!bCaptureReady || IFileManager::Get().FileSize(*Profile) <= 0)
	{
		if (FPlatformTime::Seconds() >= Scenario.Deadline)
		{
			FailNavigationBenchmark(FString::Printf(TEXT("Capture output was not finalized: %s"), *Profile));
		}
		return;
	}
	UE_LOG(LogTemp, Display, TEXT("[MassNavigationBenchmark] Complete %s repeat=%d capture=%s output=%s"),
		*Scenario.Run.Condition, Scenario.Run.Repeat, *Scenario.Run.Capture, *Scenario.Run.OutputDirectory);
	const bool bExit = Scenario.bExit;
	EndNavigationBenchmark();
	if (bExit)
	{
		FPlatformMisc::RequestExitWithStatus(false, 0, TEXT("MassNavigationBenchmark"));
	}
}

void AASMassMonsterFunctionalTestActor::EndNavigationBenchmark()
{
	if (!NavigationBenchmark)
	{
		return;
	}
	const FASMassMonsterNavigationScenario& Scenario = *NavigationBenchmark;
	FWorldDelegates::OnWorldPreActorTick.Remove(Scenario.TickHandle);
	GetWorldTimerManager().ClearTimer(StartTimer);
	GetWorldTimerManager().ClearTimer(SpawnBatchTimer);
#if CSV_PROFILER
	if (Scenario.bCsvRequested && !Scenario.CsvOutput.IsValid())
	{
		FCsvProfiler::Get()->EndCapture();
	}
#endif
	bCsvCaptureActive = false;
	if (bTraceCaptureActive)
	{
		FTraceAuxiliary::Stop();
		bTraceCaptureActive = false;
	}
	APlayerController* Controller = Scenario.Controller.Get();
	if (Controller && Scenario.bRestoreControllerInput)
	{
		Controller->EnableInput(Controller);
	}
	if (ACharacter* Player = Scenario.Player.Get(); Player && Scenario.bRestorePawnInput)
	{
		Player->EnableInput(Controller);
	}
	if (ACameraActor* Camera = Scenario.Camera.Get())
	{
		if (Controller)
		{
			Controller->bAutoManageActiveCameraTarget = Scenario.bWasAutoManageCameraTarget;
			Controller->SetViewTarget(Scenario.PreviousViewTarget.Get());
		}
		Camera->Destroy();
	}
	if (AASFogOfWarManager* FogManager = Scenario.FogManager.Get())
	{
		FogManager->SetDebugMapRevealed(Scenario.bWasMapRevealed);
	}
	if (AASGameMode* GameMode = Scenario.PausedGameMode.Get())
	{
		GameMode->SetDebugDayNightTimerPaused(false);
	}
	if (AASBarricadeActor* Barricade = Scenario.TestBarricade.Get())
	{
		Barricade->Destroy();
	}
	RemoveGrantedInvulnerability();
	NavigationBenchmark.Reset();
}

void AASMassMonsterFunctionalTestActor::FailNavigationBenchmark(const FString& Reason)
{
	UE_LOG(LogTemp, Error, TEXT("[MassNavigationBenchmark] Failed %s"), *Reason);
	const bool bExit = NavigationBenchmark && NavigationBenchmark->bExit;
	EndNavigationBenchmark();
	if (bExit)
	{
		FPlatformMisc::RequestExitWithStatus(false, 1, TEXT("MassNavigationBenchmark"));
	}
}
