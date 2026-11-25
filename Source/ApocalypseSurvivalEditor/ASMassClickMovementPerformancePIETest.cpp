#if WITH_DEV_AUTOMATION_TESTS

#include "Characters/Player/ASPlayerCharacter.h"
#include "Components/CapsuleComponent.h"
#include "Core/Framework/ASPlayerController.h"
#include "Core/Framework/ASPlayerGroundPathFollowingComponent.h"
#include "Editor.h"
#include "Engine/World.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "HAL/PlatformTime.h"
#include "Mass/Monster/Subsystems/ASMassMonsterSubsystem.h"
#include "Mass/Monster/Subsystems/ASMassMonsterTargetQuerySubsystem.h"
#include "MassEntityConfigAsset.h"
#include "Misc/AutomationTest.h"
#include "NavigationData.h"
#include "NavigationSystem.h"
#include "Tests/AutomationEditorCommon.h"

namespace
{
	DEFINE_LOG_CATEGORY_STATIC(LogASMassClickPerf, Log, All);

	constexpr TCHAR BenchmarkMap[] = TEXT("/Game/ApocalypseSurvival/Maps/Ruins2/Map_Ruins2");
	constexpr TCHAR MeleeConfig[] = TEXT("/Game/ApocalypseSurvival/Data/Enemy/MassEntityConfigs/DA_MassMonster_Melee.DA_MassMonster_Melee");
	constexpr double LaneLength = 925.0;

	double Percentile95(TArray<double> Samples)
	{
		Samples.Sort();
		return Samples.IsEmpty() ? 0.0 : Samples[FMath::CeilToInt(0.95 * Samples.Num()) - 1];
	}

	FVector CenterAt(const AASPlayerCharacter& Pawn, const FVector& Feet)
	{
		return Feet + FVector::UpVector * (Pawn.GetCapsuleComponent()->GetScaledCapsuleHalfHeight() + 2.2);
	}

	bool FindFloor(const AASPlayerCharacter& Pawn, const FVector& Near, FVector& Feet)
	{
		const UCapsuleComponent& Capsule = *Pawn.GetCapsuleComponent();
		FCollisionQueryParams Params(SCENE_QUERY_STAT(ASMassClickPerfFloor), false, &Pawn);
		FCollisionResponseParams Response;
		Capsule.InitSweepCollisionParams(Params, Response);
		Response.CollisionResponse.SetResponse(ECC_Pawn, ECR_Ignore);
		FHitResult Hit;
		const FVector Extent(0.0, 0.0, 120.0);
		if (!Pawn.GetWorld()->LineTraceSingleByChannel(Hit, Near + Extent, Near - Extent,
			Capsule.GetCollisionObjectType(), Params, Response) || !Pawn.GetCharacterMovement()->IsWalkable(Hit))
		{
			return false;
		}
		Feet = Hit.ImpactPoint;
		return true;
	}

	bool FindOpenLane(const AASPlayerCharacter& Pawn, FVector& Start, FVector& End)
	{
		auto* Nav = FNavigationSystem::GetCurrent<UNavigationSystemV1>(Pawn.GetWorld());
		const ANavigationData* Data = Nav ? Nav->GetNavDataForProps(Pawn.GetNavAgentPropertiesRef(), Pawn.GetNavAgentLocation()) : nullptr;
		if (!Data) return false;
		const FVector Origin(7283.33, 8524.67, 0.0);
		const FVector Extent(15.0, 15.0, 50.0);
		const UCapsuleComponent& Capsule = *Pawn.GetCapsuleComponent();
		const FCollisionShape Shape = FCollisionShape::MakeCapsule(Capsule.GetScaledCapsuleRadius(), Capsule.GetScaledCapsuleHalfHeight());
		FCollisionQueryParams Params(SCENE_QUERY_STAT(ASMassClickPerfLane), false, &Pawn);
		FCollisionResponseParams Response;
		Capsule.InitSweepCollisionParams(Params, Response);
		Response.CollisionResponse.SetResponse(ECC_Pawn, ECR_Ignore);
		for (const double Offset : {0.0, 400.0, 800.0})
		{
			for (int32 Bearing = 0; Bearing < 360; Bearing += 45)
			{
				const FVector Direction = FVector::ForwardVector.RotateAngleAxis(Bearing, FVector::UpVector);
				if (!FindFloor(Pawn, Origin + Direction * Offset, Start)
					|| !FindFloor(Pawn, Start + Direction * LaneLength, End)
					|| FMath::Abs(End.Z - Start.Z) > 2.0)
				{
					continue;
				}
				FNavLocation NavStart, NavEnd;
				FVector NavHit;
				FHitResult WorldHit;
				if (Nav->ProjectPointToNavigation(Start, NavStart, Extent, Data)
					&& Nav->ProjectPointToNavigation(End, NavEnd, Extent, Data)
					&& !Data->Raycast(NavStart.Location, NavEnd.Location, NavHit, Data->GetDefaultQueryFilter())
					&& !Pawn.GetWorld()->SweepSingleByChannel(WorldHit, CenterAt(Pawn, Start), CenterAt(Pawn, End),
						Capsule.GetComponentQuat(), Capsule.GetCollisionObjectType(), Shape, Params, Response))
				{
					return true;
				}
			}
		}
		return false;
	}

	class FRunMassClickPerformancePIE : public IAutomationLatentCommand
	{
	public:
		explicit FRunMassClickPerformancePIE(FAutomationTestBase& InTest) : Test(InTest) {}
		~FRunMassClickPerformancePIE() override { UnbindCompletion(); }

	private:
		bool Update() override
		{
			if (GetCurrentRunTime() > 80.0)
			{
				Test.AddError(TEXT("Mass click performance PIE did not establish a playable benchmark lane."));
				return true;
			}
			UWorld* World = GEditor->PlayWorld.Get();
			if (!World || World->GetNetMode() != NM_Standalone) return false;

			auto* Controller = Cast<AASPlayerController>(World->GetFirstPlayerController());
			auto* Pawn = Controller ? Cast<AASPlayerCharacter>(Controller->GetPawn()) : nullptr;
			auto* Monsters = World->GetSubsystem<UASMassMonsterSubsystem>();
			auto* Queries = World->GetSubsystem<UASMassMonsterTargetQuerySubsystem>();
			auto* Following = Controller ? Controller->FindComponentByClass<UASPlayerGroundPathFollowingComponent>() : nullptr;
			if (!Pawn || !Pawn->IsVisualReady() || !Monsters || !Queries || !Following) return false;

			const double Now = World->GetTimeSeconds();
			if (Now < 6.0) return false;
			if (!bClearedAmbientMonsters)
			{
				// Use the real Ruins2 player and navigation, while controlling just the benchmark cohort.
				Monsters->DestroyAllManagedMonsters();
				bClearedAmbientMonsters = true;
			}
			if (ReadyAt < 0.0)
			{
				if (Cohort == 0 && !FindOpenLane(*Pawn, Start, Goal))
				{
					if (Now >= 10.0 && !bRebuiltNavigation)
					{
						if (auto* Nav = FNavigationSystem::GetCurrent<UNavigationSystemV1>(World)) Nav->Build();
						bRebuiltNavigation = true;
					}
					return false;
				}
				if (!SpawnCohort(*Controller, *Pawn, *Monsters)) return true;
				ReadyAt = Now + 0.65;
				return false;
			}
			if (Now < ReadyAt) return false;
			if (PressedAt < 0.0)
			{
				if (!Test.TestEqual(TEXT("Living Mass monsters before click"), Monsters->GetAliveManagedMonsterCount(), Counts[Cohort])) return true;
				if (!MeasureQueries(*Pawn, *Queries)) return true;
				CompletionSource = Following;
				Binding = Following->OnRequestFinished.AddLambda([this](FAIRequestID Id, const FPathFollowingResult& Result)
				{
					CompletedId = Id;
					Completion = Result.Code;
				});
				PressedAt = Now;
				LastFrameTime = FPlatformTime::Seconds();
			}
			const double Elapsed = Now - PressedAt;
			const double FrameTime = FPlatformTime::Seconds();
			FrameSamples.Add((FrameTime - LastFrameTime) * 1000.0);
			LastFrameTime = FrameTime;
			if (!bReleased)
			{
				const bool bPressed = Elapsed < 0.06;
				if (!Test.TestTrue(TEXT("Benchmark Enhanced Input accepted"), Controller->SetGroundMoveTestInput(Goal, bPressed))) return true;
				bReleased = !bPressed;
			}
			const FAIRequestID Current = Following->GetCurrentRequestId();
			const FVector Feet = Pawn->GetCharacterMovement()->GetFeetLocation();
			const UCapsuleComponent* Capsule = Pawn->GetCapsuleComponent();
			// A small margin detects a grazing stop at the normal contact boundary.
			bBodyContact |= Queries->IsBodyOccupied({Feet, Capsule->GetScaledCapsuleRadius() + 0.75f,
				2.0f * Capsule->GetScaledCapsuleHalfHeight()});
			const FVector FlatFeet(Feet.X, Feet.Y, 0.0);
			const FVector FlatStart(Start.X, Start.Y, 0.0);
			const FVector FlatGoal(Goal.X, Goal.Y, 0.0);
			MaxLateral = FMath::Max(MaxLateral,
				FVector::Dist(FlatFeet, FMath::ClosestPointOnSegment(FlatFeet, FlatStart, FlatGoal)));
			if (Current.IsValid())
			{
				Requests.Add(Current.GetID());
				const FNavPathSharedPtr Path = Following->GetPath();
				bExactNativeGoal |= Path.IsValid() && Path->IsValid() && !Path->IsPartial()
					&& Path->GetNavigationDataUsed() && FVector::Dist2D(Path->GetEndLocation(), Goal) <= 2.0;
			}
			if (!CompletedId.IsValid() && Elapsed < 6.0) return false;

			const double Remaining = FVector::Dist2D(Feet, Goal);
			UE_LOG(LogASMassClickPerf, Display,
				TEXT("mass_click_perf_result living=%d requests=%d result=%d exact_nav_goal=%d seconds=%.3f remaining_cm=%.2f body_contact=%d lateral_cm=%.2f samples=%d frame_p95_ms=%.3f"),
				Counts[Cohort], Requests.Num(), static_cast<int32>(Completion), bExactNativeGoal, Elapsed, Remaining,
				bBodyContact, MaxLateral, FrameSamples.Num(), Percentile95(FrameSamples));
			Test.TestTrue(TEXT("One exact native request reaches the same click for each cohort"),
				Requests.Num() == 1 && Requests.Contains(CompletedId.GetID()) && !Current.IsValid() && bExactNativeGoal && bReleased
				&& Completion == EPathFollowingResult::Success && Remaining <= 15.0);
			Test.TestTrue(TEXT("The character steers around the foreground body without contact"),
				!bBodyContact && MaxLateral > 30.0);
			UnbindCompletion();
			Controller->SetGroundMoveTestInput(Goal, false);
			Controller->StopMovement();
			Monsters->DestroyMonsters(Spawned);
			Spawned.Reset();
			ReadyAt = PressedAt = -1.0;
			CompletedId = FAIRequestID::InvalidRequest;
			Completion = EPathFollowingResult::Invalid;
			Requests.Reset();
			FrameSamples.Reset();
			MaxLateral = 0.0;
			bReleased = bExactNativeGoal = bBodyContact = false;
			return ++Cohort == UE_ARRAY_COUNT(Counts);
		}

		bool SpawnCohort(AASPlayerController& Controller, AASPlayerCharacter& Pawn, UASMassMonsterSubsystem& Monsters)
		{
			auto* Config = LoadObject<UMassEntityConfigAsset>(nullptr, MeleeConfig);
			if (!Test.TestNotNull(TEXT("Real melee Mass entity configuration"), Config)) return false;
			Controller.StopMovement();
			Pawn.GetCharacterMovement()->StopMovementImmediately();
			Pawn.SetActorLocation(CenterAt(Pawn, Start), false, nullptr, ETeleportType::TeleportPhysics);
			FVector Foreground = FMath::Lerp(Start, Goal, 0.5);
			if (!FindFloor(Pawn, Foreground, Foreground)) return false;
			TArray<FTransform> Spawns{FTransform(Foreground)};
			for (int32 X = -12; X <= 12 && Spawns.Num() < Counts[Cohort]; ++X)
			{
				for (int32 Y = -12; Y <= 12 && Spawns.Num() < Counts[Cohort]; ++Y)
				{
					FVector Feet;
					const FVector Guess = Foreground + FVector(160.0 * X, 160.0 * Y, 0.0);
					if (FVector::DistSquared2D(Guess, FMath::ClosestPointOnSegment(Guess, Start, Goal)) >= FMath::Square(430.0)
						&& FindFloor(Pawn, Guess, Feet))
					{
						Spawns.Emplace(Feet);
					}
				}
			}
			if (!Test.TestEqual(TEXT("Walkable locations for the complete benchmark cohort"), Spawns.Num(), Counts[Cohort])) return false;
			const FASMassMonsterSpawnResult Result = Monsters.SpawnMonsters(*Config, Spawns, EASMassMonsterWorldBehavior::DayTerritory, Spawned);
			if (!Test.TestTrue(FString::Printf(TEXT("Real Mass cohort spawned: %s"), *Result.ErrorMessage),
				Result.IsSuccess() && Result.SpawnedCount == Counts[Cohort])) return false;
			FASMassMonsterHomeSettings Home;
			Home.DetectionRadius = 0.0f;
			Home.LoseTargetRadius = 0.0f;
			return Test.TestEqual(TEXT("The cohort remains in its assigned homes"),
				Monsters.ConfigureMonsterHomes(Spawned, Home), Counts[Cohort]);
		}

		bool MeasureQueries(const AASPlayerCharacter& Pawn, const UASMassMonsterTargetQuerySubsystem& Queries)
		{
			const auto* Capsule = Pawn.GetCapsuleComponent();
			const ASMassMonsterBodyCollision::FBody Body{Pawn.GetCharacterMovement()->GetFeetLocation(),
				Capsule->GetScaledCapsuleRadius(), 2.0f * Capsule->GetScaledCapsuleHalfHeight()};
			const FVector Delta = Goal - Start;
			double HitTime = 1.0;
			FVector Normal;
			const bool bPhysical = Queries.FindBodyContact(Body, Delta, HitTime, Normal);
			HitTime = 1.0;
			const bool bVisible = Queries.FindVisibleBodyContact(Body, Delta, HitTime, Normal);
			if (!Test.TestTrue(TEXT("Real foreground body participates in visible avoidance and physical contact"), bPhysical && bVisible)) return false;
			TArray<double> PhysicalSamples;
			TArray<double> VisibleSamples;
			TArray<double> OccupancySamples;
			for (int32 Batch = 0; Batch < 24; ++Batch)
			{
				const auto MeasureBatch = [](auto&& Query)
				{
					constexpr int32 CallsPerBatch = 32;
					const double Before = FPlatformTime::Seconds();
					for (int32 Call = 0; Call < CallsPerBatch; ++Call)
					{
						Query();
					}
					return (FPlatformTime::Seconds() - Before) * 1000000.0 / CallsPerBatch;
				};
				PhysicalSamples.Add(MeasureBatch([&]
				{
					double Time = 1.0;
					FVector Direction;
					Queries.FindBodyContact(Body, Delta, Time, Direction);
				}));
				VisibleSamples.Add(MeasureBatch([&]
				{
					double Time = 1.0;
					FVector Direction;
					Queries.FindVisibleBodyContact(Body, Delta, Time, Direction);
				}));
				OccupancySamples.Add(MeasureBatch([&] { Queries.IsBodyOccupied(Body); }));
			}
			UE_LOG(LogASMassClickPerf, Display,
				TEXT("mass_click_perf_queries living=%d physical_us_p95=%.3f visible_us_p95=%.3f occupancy_us_p95=%.3f samples_per_query=768"),
				Counts[Cohort], Percentile95(PhysicalSamples), Percentile95(VisibleSamples), Percentile95(OccupancySamples));
			return true;
		}

		void UnbindCompletion()
		{
			if (UASPlayerGroundPathFollowingComponent* Source = CompletionSource.Get())
			{
				Source->OnRequestFinished.Remove(Binding);
			}
			CompletionSource.Reset();
			Binding.Reset();
		}

		FAutomationTestBase& Test;
		static constexpr int32 Counts[] = {1, 300};
		TArray<FMassEntityHandle> Spawned;
		TSet<uint32> Requests;
		TArray<double> FrameSamples;
		TWeakObjectPtr<UASPlayerGroundPathFollowingComponent> CompletionSource;
		FDelegateHandle Binding;
		FAIRequestID CompletedId;
		EPathFollowingResult::Type Completion = EPathFollowingResult::Invalid;
		FVector Start = FVector::ZeroVector;
		FVector Goal = FVector::ZeroVector;
		double ReadyAt = -1.0;
		double PressedAt = -1.0;
		double LastFrameTime = 0.0;
		double MaxLateral = 0.0;
		int32 Cohort = 0;
		bool bClearedAmbientMonsters = false;
		bool bRebuiltNavigation = false;
		bool bReleased = false;
		bool bExactNativeGoal = false;
		bool bBodyContact = false;
	};
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FASMass300ClickPerformancePIETest, "ApocalypseSurvival.Movement.Mass300ClickPerformancePIE",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FASMass300ClickPerformancePIETest::RunTest(const FString& Parameters)
{
	if (!GEditor || GEditor->PlayWorld)
	{
		AddError(TEXT("Mass click performance requires an editor with no active PIE world."));
		return false;
	}
	ADD_LATENT_AUTOMATION_COMMAND(FEditorLoadMap(BenchmarkMap));
	ADD_LATENT_AUTOMATION_COMMAND(FStartPIECommand(false));
	ADD_LATENT_AUTOMATION_COMMAND(FRunMassClickPerformancePIE(*this));
	ADD_LATENT_AUTOMATION_COMMAND(FEndPlayMapCommand());
	return true;
}

#endif
