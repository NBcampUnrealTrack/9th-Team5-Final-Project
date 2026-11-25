#if WITH_DEV_AUTOMATION_TESTS

#include "Abilities/GameplayAbility.h"
#include "AbilitySystemComponent.h"
#include "Blueprint/WidgetBlueprintLibrary.h"
#include "Characters/Enemy/ASMonsterCharacter.h"
#include "Characters/Player/ASPlayerCharacter.h"
#include "Characters/Player/Components/ASEquipmentComponent.h"
#include "Characters/Player/Components/ASPlayerAttackMoveComponent.h"
#include "Components/BoxComponent.h"
#include "Components/CapsuleComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Core/Combat/ASCombatTargetSubsystem.h"
#include "Core/Framework/ASPlayerController.h"
#include "Core/Framework/ASPlayerGroundPathFollowingComponent.h"
#include "Core/Settings/ASLocalSettingsSaveGame.h"
#include "Core/Settings/ASLocalSettingsSubsystem.h"
#include "Editor.h"
#include "Engine/LocalPlayer.h"
#include "Engine/World.h"
#include "Framework/Application/SlateApplication.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "Input/Events.h"
#include "Input/HittestGrid.h"
#include "InputKeyEventArgs.h"
#include "Items/ASItemInstance.h"
#include "Items/Data/ASItemDefinition.h"
#include "Items/Interaction/ASItemInteractionComponent.h"
#include "Items/Inventory/ASInventoryComponent.h"
#include "Items/Loot/ASDroppedItem.h"
#include "Items/Loot/ASLootChest.h"
#include "Items/UI/ASInventoryPanelWidget.h"
#include "Items/UI/ASLootWidget.h"
#include "Items/Use/ASBarricadeActor.h"
#include "Mass/Monster/Subsystems/ASMassMonsterSubsystem.h"
#include "Misc/AutomationTest.h"
#include "NavigationData.h"
#include "NavigationSystem.h"
#include "Quests/Dialogue/ASQuestNpc.h"
#include "Rendering/DrawElements.h"
#include "Tests/AutomationEditorCommon.h"
#include "Types/PaintArgs.h"
#include "UObject/UnrealType.h"
#include "Widgets/SWidget.h"
#include "Widgets/SWindow.h"

namespace
{
	DEFINE_LOG_CATEGORY_STATIC(LogASGroundMoveGeometryPIE, Log, All);

	constexpr double ArrivalRadius = 15.0;
	constexpr double LaneLength = 830.0;
	constexpr double WallDistance = 385.0;

	FVector CapsuleCenter(const AASPlayerCharacter& Pawn, const FVector& Floor)
	{
		return Floor + FVector(0.0, 0.0, Pawn.GetCapsuleComponent()->GetScaledCapsuleHalfHeight() + 2.2);
	}

	bool ProbeFloor(const AASPlayerCharacter& Pawn, const FVector& Point, FVector& Floor)
	{
		const UCapsuleComponent& Capsule = *Pawn.GetCapsuleComponent();
		FCollisionQueryParams Params(SCENE_QUERY_STAT(GroundMoveGeometryFloor), false, &Pawn);
		FCollisionResponseParams Response;
		Capsule.InitSweepCollisionParams(Params, Response);
		const FVector Probe(0.0, 0.0, 60.0);
		FHitResult Hit;
		if (!Pawn.GetWorld()->LineTraceSingleByChannel(Hit, Point + Probe, Point - Probe,
			Capsule.GetCollisionObjectType(), Params, Response) || !Pawn.GetCharacterMovement()->IsWalkable(Hit)) return false;
		Floor = Hit.ImpactPoint;
		return true;
	}

	bool SweepCapsule(const AASPlayerCharacter& Pawn, const FVector& From, const FVector& To, FHitResult& Hit)
	{
		const UCapsuleComponent& Capsule = *Pawn.GetCapsuleComponent();
		FCollisionQueryParams Params(SCENE_QUERY_STAT(GroundMoveGeometryCapsule), false, &Pawn);
		FCollisionResponseParams Response;
		Capsule.InitSweepCollisionParams(Params, Response);
		return Pawn.GetWorld()->SweepSingleByChannel(Hit, From, To, Capsule.GetComponentQuat(),
			Capsule.GetCollisionObjectType(),
			FCollisionShape::MakeCapsule(Capsule.GetScaledCapsuleRadius(), Capsule.GetScaledCapsuleHalfHeight()), Params, Response);
	}

	bool FindLane(const AASPlayerCharacter& Pawn, FVector& Start, FVector& Direction, FVector& Goal)
	{
		auto* Nav = FNavigationSystem::GetCurrent<UNavigationSystemV1>(Pawn.GetWorld());
		const ANavigationData* Data = Nav ? Nav->GetNavDataForProps(Pawn.GetNavAgentPropertiesRef(), Pawn.GetNavAgentLocation()) : nullptr;
		if (!Data) return false;
		const FVector Centers[] = {
			FVector(7283.33, 8524.67, 0.0), FVector(8664.0, 8599.40, 0.0),
			FVector(100, -6300, 0), FVector(950, -6500, 0), FVector(850, -6900, 0),
			FVector(1250, -5600, 0), FVector(2100, -7300, 0), FVector(-500, -6250, 0),
			FVector(-750, -7300, 0), FVector(1650, -8100, 0), Pawn.GetNavAgentLocation()
		};
		const FVector Directions[] = {
			FVector::ForwardVector, FVector::RightVector, -FVector::ForwardVector, -FVector::RightVector,
			FVector(1, 1, 0).GetSafeNormal(), FVector(-1, 1, 0).GetSafeNormal()
		};
		const FVector Extent(7.0, 7.0, 40.0);
		for (const FVector& Center : Centers)
		{
			for (const FVector& Offset : {FVector::ZeroVector, FVector(300, 0, 0), FVector(-300, 0, 0),
				FVector(0, 300, 0), FVector(0, -300, 0)})
			{
				FNavLocation NavStart;
				if (!ProbeFloor(Pawn, Center + Offset, Start) || !Nav->ProjectPointToNavigation(Start, NavStart, Extent, Data)) continue;
				for (const FVector& CandidateDirection : Directions)
				{
					FNavLocation NavGoal;
					FVector NavHit;
					FHitResult Contact;
					if (!ProbeFloor(Pawn, Start + CandidateDirection * LaneLength, Goal)
						|| FMath::Abs(Start.Z - Goal.Z) > 8.0
						|| !Nav->ProjectPointToNavigation(Goal, NavGoal, Extent, Data)
						|| Data->Raycast(NavStart.Location, NavGoal.Location, NavHit, Data->GetDefaultQueryFilter())
						|| SweepCapsule(Pawn, CapsuleCenter(Pawn, Start), CapsuleCenter(Pawn, Goal), Contact)) continue;

					bool bRoomToBypass = true;
					const FVector Side = FVector::CrossProduct(FVector::UpVector, CandidateDirection);
					for (const double Lateral : {-205.0, 0.0, 205.0})
					{
						const FVector From = Start + CandidateDirection * (WallDistance - 180.0) + Side * Lateral;
						const FVector To = Start + CandidateDirection * (WallDistance + 180.0) + Side * Lateral;
						FVector FromFloor, ToFloor;
						if (!ProbeFloor(Pawn, From, FromFloor) || !ProbeFloor(Pawn, To, ToFloor)
							|| FMath::Abs(FromFloor.Z - Start.Z) > 8.0 || FMath::Abs(ToFloor.Z - Start.Z) > 8.0
							|| SweepCapsule(Pawn, CapsuleCenter(Pawn, FromFloor), CapsuleCenter(Pawn, ToFloor), Contact))
						{
							bRoomToBypass = false;
							break;
						}
					}
					if (!bRoomToBypass) continue;
					Direction = CandidateDirection;
					return true;
				}
			}
		}
		return false;
	}

	AActor* AddGeometry(UWorld& World, const FVector& Center, const FRotator& Rotation, const FVector& Extent)
	{
		AActor* Actor = World.SpawnActor<AActor>();
		if (!Actor) return nullptr;
		UBoxComponent* Box = NewObject<UBoxComponent>(Actor);
		Actor->SetRootComponent(Box);
		Box->SetBoxExtent(Extent);
		Box->SetCollisionProfileName(TEXT("BlockAll"));
		Box->SetCanEverAffectNavigation(false);
		Box->RegisterComponent();
		Actor->SetActorLocationAndRotation(Center, Rotation);
		return Actor;
	}

	void ClearAmbientMass(UWorld& World)
	{
		if (auto* Monsters = World.GetSubsystem<UASMassMonsterSubsystem>())
		{
			UE_LOG(LogASGroundMoveGeometryPIE, Display, TEXT("fixture_cleared_ambient_mass count=%d"), Monsters->GetManagedMonsterCount());
			Monsters->DestroyAllManagedMonsters();
		}
	}

	class FCheckGroundMoveGeometry : public IAutomationLatentCommand
	{
	public:
		explicit FCheckGroundMoveGeometry(FAutomationTestBase& InTest) : Test(InTest) {}
		~FCheckGroundMoveGeometry() override
		{
			if (auto* Following = Observed.Get()) Following->OnRequestFinished.Remove(FinishHandle);
		}

	private:
		enum class EStep : uint8 { Initialize, StartBarricade, Barricade, AfterRemoval, ThinWall, Slope, StackedFloor };

		bool Update() override
		{
			if (GetCurrentRunTime() > 55.0)
			{
				Test.AddError(TEXT("Geometry replay exceeded 55 seconds waiting on PIE, navigation or a move"));
				return true;
			}
			UWorld* World = GEditor->PlayWorld.Get();
			auto* Controller = World ? Cast<AASPlayerController>(World->GetFirstPlayerController()) : nullptr;
			auto* Pawn = Controller ? Cast<AASPlayerCharacter>(Controller->GetPawn()) : nullptr;
			auto* Following = Controller ? Controller->FindComponentByClass<UASPlayerGroundPathFollowingComponent>() : nullptr;
			if (!Pawn || !Pawn->IsVisualReady() || !Following) return false;
			const double Now = World->GetTimeSeconds();
			if (Step == EStep::Initialize)
			{
				if (Now < NextProbe) return false;
				NextProbe = Now + 0.5;
				if (!FindLane(*Pawn, Start, Direction, Goal))
				{
					if (!bRebuiltNav && Now > 8.0)
					{
						if (auto* Nav = FNavigationSystem::GetCurrent<UNavigationSystemV1>(World)) Nav->Build();
						bRebuiltNav = true;
					}
					return false;
				}
				Observed = Following;
				ClearAmbientMass(*World);
				FinishHandle = Following->OnRequestFinished.AddLambda([this](FAIRequestID Id, const FPathFollowingResult& Result)
				{
					Completed.Add(Id.GetID(), Result.Code);
				});
				Side = FVector::CrossProduct(FVector::UpVector, Direction);
				UE_LOG(LogASGroundMoveGeometryPIE, Display, TEXT("fixture start=%s goal=%s"), *Start.ToCompactString(), *Goal.ToCompactString());
				Reset(*Controller, *Pawn, Now);
				Step = EStep::StartBarricade;
				return false;
			}
			if (Now < ReadyAt) return false;

			if (Step == EStep::StartBarricade)
			{
				if (!Click(*Controller, *Following, Goal, Now)) return false;
				if (!AssertRouteTo(*Following, Goal, true, TEXT("Barricade fixture starts with an actual NavMesh route"))) return true;
				AASBarricadeActor* Barricade = World->SpawnActor<AASBarricadeActor>();
				FTransform Placement;
				if (!Test.TestTrue(TEXT("Barricade placed and activated through the native deployable API"),
					Barricade && Barricade->TryGetPlacementTransform(Pawn, Start + Direction * WallDistance, 600.0f, Placement)
					&& Barricade->SetActorTransform(Placement) && Barricade->PreparePlacement(100.0f, 0.0f))) return true;
				Barricade->FinishPlacement();
				Obstacle = Barricade;
				FHitResult Hit;
				if (!Test.TestTrue(TEXT("Placed barricade obstructs the previously clear capsule route"),
					Barricade->IsPlaced() && SweepCapsule(*Pawn, Pawn->GetActorLocation(), CapsuleCenter(*Pawn, Goal), Hit)
						&& Hit.GetActor() == Barricade)) return true;
				PlacedAt = Now;
				Step = EStep::Barricade;
				return false;
			}
			if (Step == EStep::Barricade)
			{
				const FAIRequestID Active = Following->GetCurrentRequestId();
				bRequestReplaced |= Active.IsValid() && Active != Request;
				CaptureCrossing(*Pawn);
				if (Now - PlacedAt < 0.95 && !Completed.Contains(Request.GetID())) return false;
				const auto* Result = Completed.Find(Request.GetID());
				const bool bUnsafeCrossing = bCrossed && CrossingSide < Pawn->GetCapsuleComponent()->GetScaledCapsuleRadius() + 85.0;
				const bool bTerminated = Result && (*Result == EPathFollowingResult::Blocked || *Result == EPathFollowingResult::Aborted);
				UE_LOG(LogASGroundMoveGeometryPIE, Display,
					TEXT("barricade request=%u active=%u terminal=%d elapsed=%.3f crossed=%d side_cm=%.1f"),
					Request.GetID(), Active.GetID(), Result ? static_cast<int32>(*Result) : -1, Now - PlacedAt, bCrossed, CrossingSide);
				Test.TestTrue(TEXT("The inserted barricade does not lead to a replacement request or a capsule crossing the blocked lane"),
					!bRequestReplaced && !bUnsafeCrossing);
				Test.TestTrue(TEXT("The original route remains under the same request or terminates because of the obstruction"),
					Active == Request || bTerminated || (Result && *Result == EPathFollowingResult::Success && bCrossed));
				if (Obstacle.IsValid()) Obstacle->Destroy();
				Obstacle.Reset();
				Reset(*Controller, *Pawn, Now, 1.0);
				Step = EStep::AfterRemoval;
				return false;
			}
			if (Step == EStep::AfterRemoval)
			{
				if (!Request.IsValid())
				{
					if (!Click(*Controller, *Following, Goal, Now)) return false;
					if (!AssertRouteTo(*Following, Goal, true, TEXT("Removed barricade allows a new NavMesh request to the same goal"))) return true;
				}
				if (!Finished(*Pawn, Goal, Now, TEXT("barricade_removed"))) return false;
				Reset(*Controller, *Pawn, Now);
				ClearAmbientMass(*World);
				Obstacle = AddGeometry(*World, Start + Direction * WallDistance + FVector(0, 0, 100),
					Direction.Rotation(), FVector(4, 105, 100));
				FHitResult Hit;
				if (!Test.TestTrue(TEXT("The synthetic thin wall intersects the previously unobstructed straight route"),
					Obstacle.IsValid() && SweepCapsule(*Pawn, CapsuleCenter(*Pawn, Start), CapsuleCenter(*Pawn, Goal), Hit)
					&& Hit.GetActor() == Obstacle.Get())) return true;
				Step = EStep::ThinWall;
				return false;
			}
			if (Step == EStep::ThinWall)
			{
				if (!Request.IsValid())
				{
					if (!Click(*Controller, *Following, Goal, Now)) return false;
					if (!AssertRouteTo(*Following, Goal, true, TEXT("The thin wall keeps the clicked goal and uses a verified NavMesh detour"))) return true;
				}
				CaptureCrossing(*Pawn);
				if (!Finished(*Pawn, Goal, Now, TEXT("thin_wall"))) return false;
				UE_LOG(LogASGroundMoveGeometryPIE, Display, TEXT("thin_wall crossed=%d side_cm=%.1f"), bCrossed, CrossingSide);
				Test.TestTrue(TEXT("Path crosses the thin divider at its open side before reporting arrival"),
					bCrossed && CrossingSide >= Pawn->GetCapsuleComponent()->GetScaledCapsuleRadius() + 100.0);
				Obstacle->Destroy();
				Reset(*Controller, *Pawn, Now);
				const FRotator RampRotation(8.0, Direction.Rotation().Yaw, 0.0);
				const FVector Up = RampRotation.RotateVector(FVector::UpVector);
				const FVector RampForward = RampRotation.RotateVector(FVector::ForwardVector);
				const FVector TopCenter = Start + Direction * 520.0 + FVector(0.0, 0.0, 175.0 * RampForward.Z - 3.0);
				Obstacle = AddGeometry(*World, TopCenter - Up * 10.0, RampRotation, FVector(175.0, 170.0, 10.0));
				if (!Test.TestTrue(TEXT("Synthetic slope has a walkable raised target connected to the lower lane"),
					Obstacle.IsValid() && ProbeFloor(*Pawn, TopCenter + RampForward * 95.0, SlopeGoal)
					&& SlopeGoal.Z - Start.Z > 25.0)) return true;
				Step = EStep::Slope;
				return false;
			}
			if (Step == EStep::Slope)
			{
				if (!Request.IsValid())
				{
					if (!Click(*Controller, *Following, SlopeGoal, Now)) return false;
					if (!AssertRouteTo(*Following, SlopeGoal, false, TEXT("The walkable slope is accepted at the clicked XY"))) return true;
				}
				if (!Finished(*Pawn, SlopeGoal, Now, TEXT("slope"), 5.0)) return false;
				Test.TestTrue(TEXT("Arrival is supported by the slope surface"), Pawn->GetCharacterMovement()->CurrentFloor.HitResult.GetActor() == Obstacle.Get());
				Obstacle->Destroy();
				Reset(*Controller, *Pawn, Now);
				UpperGoal = Start + Direction * 8.0 + FVector(0, 0, 350);
				Obstacle = AddGeometry(*World, UpperGoal - FVector(0, 0, 10), FRotator::ZeroRotator, FVector(100, 100, 10));
				FVector UpperFloor;
				if (!Test.TestTrue(TEXT("Fixture has a walkable upper surface within the lower floor's planar arrival radius"),
					Obstacle.IsValid() && ProbeFloor(*Pawn, UpperGoal, UpperFloor) && FMath::Abs(UpperFloor.Z - UpperGoal.Z) < 1.0)) return true;
				Step = EStep::StackedFloor;
				return false;
			}

			if (PressedAt < 0.0)
			{
				PressedAt = Now;
				if (!Test.TestTrue(TEXT("The stacked-floor click went through the real Enhanced Input binding"),
					Controller->SetGroundMoveTestInput(UpperGoal, true))) return true;
				return false;
			}
			if (Now - PressedAt > 0.06) Controller->SetGroundMoveTestInput(UpperGoal, false);
			const FNavPathSharedPtr Path = Following->GetPath();
			if (Path.IsValid() && Following->GetCurrentRequestId().IsValid())
			{
				bAcceptedUpper |= FMath::Abs(Path->GetEndLocation().Z - UpperGoal.Z) <= 45.0;
			}
			if (Now - PressedAt < 0.7) return false;
			const FVector Feet = Pawn->GetCharacterMovement()->GetFeetLocation();
			UE_LOG(LogASGroundMoveGeometryPIE, Display, TEXT("stacked_floor upper=%s feet=%s upper_accepted=%d"),
				*UpperGoal.ToCompactString(), *Feet.ToCompactString(), bAcceptedUpper);
			Test.TestTrue(TEXT("The disconnected upper floor is never accepted from the lower floor at nearly the same XY"),
				!bAcceptedUpper && FMath::Abs(Feet.Z - Start.Z) < 10.0);
			return true;
		}

		void Reset(AASPlayerController& Controller, AASPlayerCharacter& Pawn, double Now, double Settle = 0.23)
		{
			Controller.SetGroundMoveTestInput(Goal, false);
			Controller.StopMovement();
			Pawn.GetCharacterMovement()->StopMovementImmediately();
			Pawn.SetActorLocation(CapsuleCenter(Pawn, Start), false, nullptr, ETeleportType::TeleportPhysics);
			Completed.Reset();
			Request = FAIRequestID::InvalidRequest;
			ReadyAt = Now + Settle;
			PressedAt = -1.0;
			bCrossed = false;
			CrossingSide = 0.0;
		}

		bool Click(AASPlayerController& Controller, UASPlayerGroundPathFollowingComponent& Following, const FVector& Target, double Now)
		{
			if (PressedAt < 0.0)
			{
				PressedAt = Now;
				Controller.SetGroundMoveTestInput(Target, true);
				return false;
			}
			Request = Following.GetCurrentRequestId();
			if (!Request.IsValid() && Now - PressedAt < 0.6) return false;
			Controller.SetGroundMoveTestInput(Target, false);
			return true;
		}

		bool AssertRouteTo(const UASPlayerGroundPathFollowingComponent& Following, const FVector& Target, bool bNav, const TCHAR* What)
		{
			const FNavPathSharedPtr Path = Following.GetPath();
			return Test.TestTrue(What, Request.IsValid() && Path.IsValid() && !Path->IsPartial()
				&& (!bNav || Path->GetNavigationDataUsed())
				&& FVector::Dist2D(Path->GetEndLocation(), Target) <= 2.0);
		}

		void CaptureCrossing(const AASPlayerCharacter& Pawn)
		{
			const FVector Relative = Pawn.GetActorLocation() - Start;
			if (!bCrossed && FVector::DotProduct(Relative, Direction) >= WallDistance)
			{
				bCrossed = true;
				CrossingSide = FMath::Abs(FVector::DotProduct(Relative, Side));
			}
		}

		bool Finished(const AASPlayerCharacter& Pawn, const FVector& Target, double Now, const TCHAR* Case, double FloorTolerance = 2.0)
		{
			const auto* Result = Completed.Find(Request.GetID());
			if (!Result && Now - PressedAt < 4.5) return false;
			const auto& Move = *Pawn.GetCharacterMovement();
			const FVector Feet = Move.GetFeetLocation();
			const double Distance = FVector::Dist2D(Feet, Target);
			const bool bOnGoalFloor = Move.CurrentFloor.IsWalkableFloor()
				&& FMath::Abs(Move.CurrentFloor.HitResult.ImpactPoint.Z - Target.Z) < FloorTolerance;
			UE_LOG(LogASGroundMoveGeometryPIE, Display, TEXT("%s request=%u result=%d remaining_cm=%.1f same_floor=%d"),
				Case, Request.GetID(), Result ? static_cast<int32>(*Result) : -1, Distance, bOnGoalFloor);
			Test.TestTrue(FString::Printf(TEXT("%s reaches the original goal within 15 cm on its floor"), Case),
				Result && *Result == EPathFollowingResult::Success && Distance <= ArrivalRadius && bOnGoalFloor);
			return true;
		}

		FAutomationTestBase& Test;
		TWeakObjectPtr<UASPlayerGroundPathFollowingComponent> Observed;
		TWeakObjectPtr<AActor> Obstacle;
		FDelegateHandle FinishHandle;
		TMap<uint32, EPathFollowingResult::Type> Completed;
		FAIRequestID Request = FAIRequestID::InvalidRequest;
		EStep Step = EStep::Initialize;
		FVector Start = FVector::ZeroVector;
		FVector Direction = FVector::ZeroVector;
		FVector Side = FVector::ZeroVector;
		FVector Goal = FVector::ZeroVector;
		FVector SlopeGoal = FVector::ZeroVector;
		FVector UpperGoal = FVector::ZeroVector;
		double PlacedAt = 0.0;
		double ReadyAt = 0.0;
		double PressedAt = -1.0;
		double NextProbe = 3.0;
		double CrossingSide = 0.0;
		bool bRebuiltNav = false;
		bool bRequestReplaced = false;
		bool bCrossed = false;
		bool bAcceptedUpper = false;
	};

	template <typename WidgetClass>
	WidgetClass* FindViewportWidget(const UObject* Context)
	{
		TArray<UUserWidget*> Widgets;
		UWidgetBlueprintLibrary::GetAllWidgetsOfClass(Context, Widgets, WidgetClass::StaticClass());
		for (UUserWidget* Widget : Widgets)
		{
			if (Widget && Widget->IsInViewport()) return Cast<WidgetClass>(Widget);
		}
		return nullptr;
	}

	bool RightClickWidget(UUserWidget& Widget, const FVector2D& Position)
	{
		const TSet<FKey> Buttons{EKeys::RightMouseButton};
		const FPointerEvent Click(0, Position, Position, Buttons, EKeys::RightMouseButton, 0.0f, FModifierKeysState());
		return Widget.TakeWidget()->OnMouseButtonDown(Widget.GetCachedGeometry(), Click).IsEventHandled();
	}

	bool ArrangeLootPanel(UASLootWidget& Loot, const UWidget& Panel)
	{
		if (!Panel.GetCachedGeometry().GetLocalSize().IsNearlyZero()) return true;
		if (!FSlateApplication::IsInitialized()) return false;
		const TSharedRef<SWidget> Root = Loot.TakeWidget();
		Loot.ForceLayoutPrepass();
		// NullRHI can leave the viewport unpainted. Arrange the real WBP once into an
		// in-memory element list so its native handler has a current panel geometry.
		const FVector2D Size(1280.0, 720.0);
		TSharedPtr<SWindow> Window = FSlateApplication::Get().FindWidgetWindow(Root);
		if (!Window.IsValid()) Window = SNew(SWindow).ClientSize(Size);
		FHittestGrid Grid;
		Grid.SetHittestArea(FVector2D::ZeroVector, Size);
		const FPaintArgs Args(nullptr, Grid, FVector2D::ZeroVector, FPlatformTime::Seconds(), 0.0f);
		FSlateWindowElementList Elements(Window);
		Root->Paint(Args, FGeometry::MakeRoot(Size, FSlateLayoutTransform()),
			FSlateRect(0.0f, 0.0f, 1280.0f, 720.0f), Elements, 0, FWidgetStyle(), true);
		const bool bHasGeometry = !Panel.GetCachedGeometry().GetLocalSize().IsNearlyZero();
		UE_LOG(LogASGroundMoveGeometryPIE, Display, TEXT("input_loot offscreen_layout=%d"), bHasGeometry);
		return bHasGeometry;
	}

	class FCheckGroundMoveInput : public IAutomationLatentCommand
	{
	public:
		explicit FCheckGroundMoveInput(FAutomationTestBase& InTest) : Test(InTest) {}
		~FCheckGroundMoveInput() override
		{
			if (auto* Save = ChangedSettings.Get()) Save->bRightClickAttackEnabled = bPreviousRightClickAttack;
		}

	private:
		enum class EStep : uint8
		{
			Initialize, Inventory, Npc, DroppedItem, PickupMontage, Loot, RightClickAttack,
			PrimeAttackMove, PressAttackMove, ArmAttackMove, ConfirmAttackMove
		};

		bool Update() override
		{
			if (GetCurrentRunTime() > 60.0)
			{
				Test.AddError(TEXT("Input priority replay timed out waiting for navigation, widgets or authored combat"));
				return true;
			}
			UWorld* World = GEditor->PlayWorld.Get();
			auto* Controller = World ? Cast<AASPlayerController>(World->GetFirstPlayerController()) : nullptr;
			auto* Pawn = Controller ? Cast<AASPlayerCharacter>(Controller->GetPawn()) : nullptr;
			auto* Following = Controller ? Controller->FindComponentByClass<UASPlayerGroundPathFollowingComponent>() : nullptr;
			if (!Pawn || !Pawn->IsVisualReady() || !Following) return false;
			auto& Items = *Controller->GetItemInteractionComponent();
			auto& Attack = *Controller->GetAttackMoveComponent();
			const double Now = World->GetTimeSeconds();
			if (Now < NextAt) return false;

			if (Step == EStep::Initialize)
			{
				if (!FindLane(*Pawn, Start, Direction, Goal))
				{
					NextAt = Now + 0.5;
					if (Now > 8.0 && !bRebuiltNav)
					{
						if (auto* Nav = FNavigationSystem::GetCurrent<UNavigationSystemV1>(World)) Nav->Build();
						bRebuiltNav = true;
					}
					return false;
				}
				ClearAmbientMass(*World);
				Pawn->GetMesh()->VisibilityBasedAnimTickOption = EVisibilityBasedAnimTickOption::AlwaysTickPoseAndRefreshBones;
				Reset(*Controller, *Pawn, Now);
				Controller->ToggleInventory();
				if (!Test.TestTrue(TEXT("The real inventory widget opens"), Items.IsInventoryOpen())) return true;
				Step = EStep::Inventory;
				return false;
			}
			if (Step == EStep::Inventory)
			{
				if (!bSentInput)
				{
					auto* Inventory = FindViewportWidget<UASInventoryPanelWidget>(World);
					if (!Test.TestTrue(TEXT("Inventory consumes its native right-button event"),
						Inventory && RightClickWidget(*Inventory, Inventory->GetCachedGeometry().GetAbsolutePosition()))) return true;
					BeginClick(*Controller, Goal, Now);
					return false;
				}
				const bool bIgnored = !Following->GetCurrentRequestId().IsValid();
				UE_LOG(LogASGroundMoveGeometryPIE, Display, TEXT("input_inventory opened=%d move_ignored=%d"), Items.IsInventoryOpen(), bIgnored);
				Test.TestTrue(TEXT("An Enhanced Input move does not escape an open inventory"), bIgnored && Items.IsInventoryOpen());
				Reset(*Controller, *Pawn, Now);
				Items.CloseInventory();
				Target = World->SpawnActor<AASQuestNpc>(Start + Direction * 530.0 + FVector(0, 0, 80), FRotator::ZeroRotator);
				if (!Test.TestTrue(TEXT("Quest NPC fixture spawned for world click"), Target.IsValid())) return true;
				Step = EStep::Npc;
				return false;
			}
			if (Step == EStep::Npc)
			{
				if (!bSentInput)
				{
					BeginClick(*Controller, Target->GetActorLocation(), Now);
					return false;
				}
				const bool bPending = Items.HasPendingInteraction();
				const bool bOrdinaryMove = Following->GetCurrentRequestId().IsValid() && Following->GetActiveDebugClickId() == 0;
				UE_LOG(LogASGroundMoveGeometryPIE, Display, TEXT("input_npc pending=%d ordinary_approach=%d"), bPending, bOrdinaryMove);
				Test.TestTrue(TEXT("A world right-click on an out-of-range NPC selects the old approach path before ground movement"),
					bPending && bOrdinaryMove);
				Target->Destroy();
				Reset(*Controller, *Pawn, Now);
				ItemDefinition = LoadObject<UASItemDefinition>(nullptr,
					TEXT("/Game/ApocalypseSurvival/Items/Definitions/PDA_Item_ManaPotion.PDA_Item_ManaPotion"));
				auto* Drop = World->SpawnActor<AASDroppedItem>(Start + Direction * 565.0, FRotator::ZeroRotator);
				if (!Test.TestTrue(TEXT("Dropped item fixture initialized with a real inventory item"),
					Drop && ItemDefinition.IsValid() && Drop->GetLootInventory()->AddItem(ItemDefinition.Get(), 1) == 1)) return true;
				Target = Drop;
				Step = EStep::DroppedItem;
				return false;
			}
			if (Step == EStep::DroppedItem)
			{
				if (!bSentInput)
				{
					if (!Test.TestTrue(TEXT("The dropped item label's pickup command initiates its ordinary range approach"),
						Items.RequestPickupDroppedItem(Cast<AASDroppedItem>(Target.Get())) && Items.HasPendingInteraction()
						&& Following->GetCurrentRequestId().IsValid() && Following->GetActiveDebugClickId() == 0)) return true;
					bSentInput = true;
					ReadyAt = Now + 2.2;
				}
				if (Items.HasPendingInteraction() && Now < ReadyAt) return false;
				auto* Drop = Cast<AASDroppedItem>(Target.Get());
				const bool bPickedUp = !Drop || !Drop->GetDroppedItem();
				UE_LOG(LogASGroundMoveGeometryPIE, Display, TEXT("input_drop picked_up=%d pending=%d"), bPickedUp, Items.HasPendingInteraction());
				Test.TestTrue(TEXT("Approach completes the dropped-item pickup"), bPickedUp && !Items.HasPendingInteraction());
				if (Drop) Drop->Destroy();
				// The shipped pickup cue locks movement for its montage. Check loot/click
				// priorities after the control lock expires through normal gameplay.
				Step = EStep::PickupMontage;
				ReadyAt = Now + 4.0;
				return false;
			}
			if (Step == EStep::PickupMontage)
			{
				if (Pawn->IsUsingItem() && Now < ReadyAt) return false;
				if (!Test.TestTrue(TEXT("The pickup montage naturally releases control before the next unrelated scenario"), !Pawn->IsUsingItem())) return true;
				Reset(*Controller, *Pawn, Now);
				const FVector ChestPosition = Start + FVector::CrossProduct(FVector::UpVector, Direction) * 115.0
					+ FVector(0, 0, 50.0);
				auto* Chest = World->SpawnActorDeferred<AASLootChest>(AASLootChest::StaticClass(), FTransform(ChestPosition));
				if (!Test.TestTrue(TEXT("Loot context uses a real chest and item"),
					Chest && Chest->SetInitialLoot({FASItemGrant{ItemDefinition.Get(), 1}}))) return true;
				Chest->FinishSpawning(FTransform(ChestPosition));
				Target = Chest;
				Step = EStep::Loot;
				return false;
			}
			if (Step == EStep::Loot)
			{
				if (!bSentInput)
				{
					if (!Test.TestTrue(TEXT("Server interaction opens the real loot widget"),
						Items.TryInteractWith(Target.Get()) && Items.IsLootOpen())) return true;
					bSentInput = true;
					ReadyAt = Now + 3.0;
					return false;
				}
				auto* Loot = FindViewportWidget<UASLootWidget>(World);
				auto* Panel = Loot ? Loot->GetWidgetFromName(TEXT("LootPanel")) : nullptr;
				if (!Panel && Now < ReadyAt) return false;
				if (Test.TestTrue(TEXT("The loot panel has a Slate layout for native pointer routing"),
					Panel && ArrangeLootPanel(*Loot, *Panel)))
				{
					const FGeometry& PanelGeometry = Panel->GetCachedGeometry();
					const FVector2D Inside = PanelGeometry.LocalToAbsolute(PanelGeometry.GetLocalSize() * 0.5f);
					const FVector2D Outside = PanelGeometry.LocalToAbsolute(FVector2D(-20.0, -20.0));
					Controller->SetGroundMoveTestInput(Goal, true);
					const bool bInsideHandled = RightClickWidget(*Loot, Inside);
					const bool bInsideStayed = !Following->GetCurrentRequestId().IsValid() && Items.IsLootOpen();
					const bool bOutsideHandled = RightClickWidget(*Loot, Outside);
					const FNavPathSharedPtr Path = Following->GetPath();
					const bool bOutsideMoved = Following->GetCurrentRequestId().IsValid()
						&& Path.IsValid() && FVector::Dist2D(Path->GetEndLocation(), Goal) <= 2.0;
					Controller->SetGroundMoveTestInput(Goal, false);
					UE_LOG(LogASGroundMoveGeometryPIE, Display,
						TEXT("input_loot inside_stayed=%d outside_ground_move=%d handled=%d using_item=%d inventory_under_cursor=%d"),
						bInsideStayed, bOutsideMoved, bOutsideHandled, Pawn->IsUsingItem(), Items.IsCursorOverInventory());
					Test.TestTrue(TEXT("A right-click inside the loot widget stays inside and outside forwards it to exact ground movement"),
						bInsideHandled && bInsideStayed && bOutsideHandled && bOutsideMoved);
				}
				Items.CloseLoot();
				Target->Destroy();
				Reset(*Controller, *Pawn, Now);
				if (!PrepareCombat(*World, *Pawn, *Controller)) return true;
				Step = EStep::RightClickAttack;
				ReadyAt = Now + 5.0;
				return false;
			}
			if (Step == EStep::RightClickAttack)
			{
				if (!bSentInput)
				{
					const bool bWeaponReady = FixtureWeapon.IsValid()
						&& Pawn->GetEquipmentComponent()->GetEquippedItem() == FixtureWeapon.Get();
					if ((!bWeaponReady || !CanPickCombatTarget(*World, *Pawn)) && Now < ReadyAt) return false;
					if (!Test.TestTrue(TEXT("The inventory-equipped dagger is ready for the authored primary attack"), bWeaponReady)) return true;
					if (!Test.TestTrue(TEXT("An actual visible hostile is eligible for the right-click target picker"),
						CanPickCombatTarget(*World, *Pawn))) return true;
					BeginClick(*Controller, Target->GetActorLocation(), Now);
					return false;
				}
				const bool bTargetAttack = Attack.HasActiveCommand() && Following->GetActiveDebugClickId() == 0;
				UE_LOG(LogASGroundMoveGeometryPIE, Display, TEXT("input_right_click targeted_attack=%d active_path=%d"),
					bTargetAttack, Following->GetCurrentRequestId().IsValid());
				Test.TestTrue(TEXT("The real MoveAction gives priority to an out-of-range right-click attack"),
					bTargetAttack && Following->GetCurrentRequestId().IsValid());
				Reset(*Controller, *Pawn, Now);
				Attack.CancelAttackMove();
				if (Target.IsValid()) Target->Destroy();
				Controller->ToggleInventory();
				if (!Test.TestTrue(TEXT("Inventory is open while the test primes its world cursor"),
					Items.IsInventoryOpen())) return true;
				Step = EStep::PrimeAttackMove;
				return false;
			}
			if (Step == EStep::PrimeAttackMove)
			{
				if (!bSentInput)
				{
					// The initial MoveAction is consumed by the inventory. Its injected cursor remains
					// available to the actual remapped A/left-click input after the inventory closes.
					BeginClick(*Controller, Goal, Now);
					return false;
				}
				Items.CloseInventory();
				// Focus handoff can flush input at the end of the current tick. Submit A
				// after the viewport has settled rather than in the inventory-close frame.
				NextAt = Now + 0.2;
				ReadyAt = Now + 3.0;
				Step = EStep::PressAttackMove;
				return false;
			}
			if (Step == EStep::PressAttackMove)
			{
				const FGameplayTag Tag = FGameplayTag::RequestGameplayTag(TEXT("InputTag.Attack.Prepare"));
				PrepareKey = Controller->GetAbilityInputKey(Tag);
				const FGameplayTag ClickTag = FGameplayTag::RequestGameplayTag(TEXT("InputTag.Attack.Primary"));
				ConfirmKey = Controller->GetAbilityInputKey(ClickTag);
				if (!Test.TestTrue(TEXT("Attack-move prepare and confirm have real input mappings"),
					PrepareKey.IsValid() && ConfirmKey.IsValid())) return true;
				if (!Controller->IsPrimaryAttackReady() && Now < ReadyAt) return false;
				const bool bDispatched = static_cast<APlayerController*>(Controller)->InputKey(
					FInputKeyEventArgs::CreateSimulated(PrepareKey, IE_Pressed, 1.0f));
				UE_LOG(LogASGroundMoveGeometryPIE, Display, TEXT("input_a_press key=%s handled=%d attack_ready=%d inventory_open=%d"),
					*PrepareKey.ToString(), bDispatched, Controller->IsPrimaryAttackReady(), Items.IsInventoryOpen());
				NextAt = Now + 0.12;
				ReadyAt = Now + 0.4;
				Step = EStep::ArmAttackMove;
				return false;
			}
			if (Step == EStep::ArmAttackMove)
			{
				FGameplayTagContainer Tags;
				if (const auto* ASC = Pawn->GetAbilitySystemComponent()) ASC->GetOwnedGameplayTags(Tags);
				const bool bDirectional = Tags.HasTagExact(FGameplayTag::RequestGameplayTag(TEXT("State.Targeting.DirectionalAttack")));
				const bool bPrepared = bExerciseAttackMove ? Attack.IsArmed() : bDirectional && !Attack.IsArmed();
				if (!bPrepared && Now < ReadyAt) return false;
				UE_LOG(LogASGroundMoveGeometryPIE, Display, TEXT("input_a_arm exercise_attack_move=%d armed=%d down=%d tags=%s"),
					bExerciseAttackMove, Attack.IsArmed(), Controller->IsInputKeyDown(PrepareKey), *Tags.ToStringSimple());
				if (!Test.TestTrue(bExerciseAttackMove
					? TEXT("The real A action arms the authored attack-move ability")
					: TEXT("The real A action arms only the default directional attack"), bPrepared)) return true;
				static_cast<APlayerController*>(Controller)->InputKey(FInputKeyEventArgs::CreateSimulated(PrepareKey, IE_Released, 0.0f));
				static_cast<APlayerController*>(Controller)->InputKey(FInputKeyEventArgs::CreateSimulated(ConfirmKey, IE_Pressed, 1.0f));
				NextAt = Now + 0.12;
				Step = EStep::ConfirmAttackMove;
				return false;
			}
			const bool bAttackMoving = !Attack.IsArmed() && Attack.HasActiveCommand()
				&& Following->GetActiveDebugClickId() == 0 && Following->GetCurrentRequestId().IsValid();
			static_cast<APlayerController*>(Controller)->InputKey(FInputKeyEventArgs::CreateSimulated(ConfirmKey, IE_Released, 0.0f));
			if (!bExerciseAttackMove)
			{
				const bool bHasPath = Following->GetCurrentRequestId().IsValid();
				UE_LOG(LogASGroundMoveGeometryPIE, Display, TEXT("input_a_directional_click active_move=%d active_path=%d"),
					Attack.HasActiveCommand(), bHasPath);
				Test.TestTrue(TEXT("A plus left-click in the default directional mode issues no movement request"),
					!Attack.HasActiveCommand() && !bHasPath);
				if (!GrantAttackMoveAbility(*Pawn)) return true;
				bExerciseAttackMove = true;
				NextAt = Now + 0.2;
				ReadyAt = Now + 3.0;
				Step = EStep::PressAttackMove;
				return false;
			}
			Controller->SetGroundMoveTestInput(Goal, false);
			UE_LOG(LogASGroundMoveGeometryPIE, Display, TEXT("input_a_click attack_move=%d regular_request=%u"),
				bAttackMoving, Following->GetCurrentRequestId().GetID());
			Test.TestTrue(TEXT("A plus left-click confirms a regular attack approach"), bAttackMoving);
			return true;
		}

		bool GrantAttackMoveAbility(AASPlayerCharacter& Pawn)
		{
			auto* ASC = Pawn.GetAbilitySystemComponent();
			const auto Ability = LoadClass<UGameplayAbility>(nullptr,
				TEXT("/Game/ApocalypseSurvival/GAS/Characters/Player/Abilities/GA_CharacterPrimaryAttack.GA_CharacterPrimaryAttack_C"));
			if (!Test.TestTrue(TEXT("The shipped attack-move ability is available to the disposable PIE player"),
				ASC && Ability && Pawn.HasAuthority())) return false;

			const FGameplayTag PrepareTag = FGameplayTag::RequestGameplayTag(TEXT("InputTag.Attack.Prepare"));
			TArray<FGameplayAbilitySpecHandle> DirectionalSpecs;
			for (const FGameplayAbilitySpec& Spec : ASC->GetActivatableAbilities())
			{
				if (Spec.GetDynamicSpecSourceTags().HasTagExact(PrepareTag)) DirectionalSpecs.Add(Spec.Handle);
			}
			if (!Test.TestEqual(TEXT("The authored loadout has one ability bound to attack prepare"), DirectionalSpecs.Num(), 1))
				return false;

			// Exercise the other shipped ability using the same input bindings in this PIE world.
			const FGameplayAbilitySpecHandle DirectionalHandle = DirectionalSpecs[0];
			ASC->CancelAbilityHandle(DirectionalHandle);
			ASC->ClearAbility(DirectionalHandle);
			FGameplayAbilitySpec AttackMoveSpec(Ability, 1, INDEX_NONE, &Pawn);
			AttackMoveSpec.GetDynamicSpecSourceTags().AddTag(PrepareTag);
			return Test.TestTrue(TEXT("The attack-move ability is granted in the disposable PIE loadout"),
				ASC->GiveAbility(AttackMoveSpec).IsValid());
		}

		bool PrepareCombat(UWorld& World, AASPlayerCharacter& Pawn, AASPlayerController& Controller)
		{
			auto* Dagger = LoadObject<UASItemDefinition>(nullptr,
				TEXT("/Game/ApocalypseSurvival/Items/Definitions/PDA_Item_Dagger.PDA_Item_Dagger"));
			UASInventoryComponent* Inventory = Controller.GetInventoryComponent();
			if (!Test.TestTrue(TEXT("The shipped dagger can be granted by the regular player inventory"),
				Dagger && Inventory && Inventory->AddItem(Dagger, 1) == 1)) return false;
			UASItemInstance* Weapon = nullptr;
			for (UASItemInstance* Item : Inventory->GetItems())
			{
				if (Item && Item->GetItemDefinition() == Dagger)
				{
					Weapon = Item;
					break;
				}
			}
			if (!Test.TestTrue(TEXT("The shipped dagger equips on the real character"),
				Weapon && Inventory->EquipItem(Weapon->GetInstanceId(), &Pawn))) return false;
			FixtureWeapon = Weapon;
			if (auto* Settings = ULocalPlayer::GetSubsystem<UASLocalSettingsSubsystem>(Controller.GetLocalPlayer());
				Settings && !Settings->IsRightClickAttackEnabled())
			{
				// Enable the coverage branch in memory only. The public UI setter saves to disk.
				const auto* Property = FindFProperty<FObjectPropertyBase>(Settings->GetClass(), TEXT("Settings"));
				auto* Save = Property ? Cast<UASLocalSettingsSaveGame>(Property->GetObjectPropertyValue_InContainer(Settings)) : nullptr;
				if (!Test.TestNotNull(TEXT("Per-player settings can supply the right-click attack fixture"), Save)) return false;
				ChangedSettings = Save;
				bPreviousRightClickAttack = Save->bRightClickAttackEnabled;
				Save->bRightClickAttackEnabled = true;
			}
			const auto EnemyClass = LoadClass<AASMonsterCharacter>(nullptr,
				TEXT("/Game/ApocalypseSurvival/Tests/ActorBenchmark/BP_ActorBench_Monster_Optimized.BP_ActorBench_Monster_Optimized_C"));
			const FTransform Pose((Start - Goal).Rotation(), Start + Direction * 530.0 + FVector(0, 0, 75));
			auto* Monster = EnemyClass ? World.SpawnActorDeferred<AASMonsterCharacter>(EnemyClass, Pose) : nullptr;
			if (!Test.TestNotNull(TEXT("Combat priority uses an actual authored monster"), Monster)) return false;
			Monster->AutoPossessAI = EAutoPossessAI::Disabled;
			Monster->FinishSpawning(Pose);
			Target = Monster;
			return true;
		}

		bool CanPickCombatTarget(UWorld& World, AASPlayerCharacter& Pawn) const
		{
			const auto* Targets = World.GetSubsystem<UASCombatTargetSubsystem>();
			if (!Target.IsValid() || !Targets) return false;
			FASCombatTargetQuery Query;
			Query.SearchOrigin = Target->GetActorLocation();
			Query.Instigator = &Pawn;
			Query.SearchRadius = 80.0;
			Query.bRequireVisibleToLocalTeam = true;
			FASCombatTargetRef Candidate;
			return Targets->FindBestTarget(Query, Candidate) && Candidate.GetActor() == Target.Get();
		}

		void BeginClick(AASPlayerController& Controller, const FVector& At, double Now)
		{
			Controller.SetGroundMoveTestInput(At, true);
			bSentInput = true;
			NextAt = Now + 0.15;
		}

		void Reset(AASPlayerController& Controller, AASPlayerCharacter& Pawn, double Now)
		{
			Controller.SetGroundMoveTestInput(Goal, false);
			Controller.StopMovement();
			Controller.GetItemInteractionComponent()->CancelPendingInteraction();
			Pawn.GetCharacterMovement()->StopMovementImmediately();
			Pawn.SetActorLocation(CapsuleCenter(Pawn, Start), false, nullptr, ETeleportType::TeleportPhysics);
			bSentInput = false;
			NextAt = Now + 0.24;
		}

		FAutomationTestBase& Test;
		TWeakObjectPtr<AActor> Target;
		TWeakObjectPtr<UASItemDefinition> ItemDefinition;
		TWeakObjectPtr<UASItemInstance> FixtureWeapon;
		TWeakObjectPtr<UASLocalSettingsSaveGame> ChangedSettings;
		FVector Start = FVector::ZeroVector;
		FVector Direction = FVector::ZeroVector;
		FVector Goal = FVector::ZeroVector;
		FKey PrepareKey;
		FKey ConfirmKey;
		EStep Step = EStep::Initialize;
		double NextAt = 3.0;
		double ReadyAt = 0.0;
		bool bRebuiltNav = false;
		bool bSentInput = false;
		bool bPreviousRightClickAttack = true;
		bool bExerciseAttackMove = false;
	};
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FASGroundMoveGeometryPIE, "ApocalypseSurvival.Movement.GroundMoveGeometryPIE",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FASGroundMoveGeometryPIE::RunTest(const FString& Parameters)
{
	if (!GEditor || GEditor->PlayWorld)
	{
		AddError(TEXT("Geometry replay requires an editor with no active PIE world"));
		return false;
	}
	ADD_LATENT_AUTOMATION_COMMAND(FEditorLoadMap(TEXT("/Game/ApocalypseSurvival/Maps/Ruins2/Map_Ruins2")));
	ADD_LATENT_AUTOMATION_COMMAND(FStartPIECommand(false));
	ADD_LATENT_AUTOMATION_COMMAND(FCheckGroundMoveGeometry(*this));
	ADD_LATENT_AUTOMATION_COMMAND(FEndPlayMapCommand());
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FASGroundMoveInputPriorityPIE, "ApocalypseSurvival.Movement.GroundMoveInputPriorityPIE",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FASGroundMoveInputPriorityPIE::RunTest(const FString& Parameters)
{
	if (!GEditor || GEditor->PlayWorld)
	{
		AddError(TEXT("Input replay requires an editor with no active PIE world"));
		return false;
	}
	ADD_LATENT_AUTOMATION_COMMAND(FEditorLoadMap(TEXT("/Game/ApocalypseSurvival/Maps/Ruins2/Map_Ruins2")));
	ADD_LATENT_AUTOMATION_COMMAND(FStartPIECommand(false));
	ADD_LATENT_AUTOMATION_COMMAND(FCheckGroundMoveInput(*this));
	ADD_LATENT_AUTOMATION_COMMAND(FEndPlayMapCommand());
	return true;
}

#endif
