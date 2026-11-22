#include "Mass/Monster/Processors/ASMassMonsterSeparationProcessor.h"

#include "Characters/ASCharacterBase.h"
#include "Components/CapsuleComponent.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "Mass/Monster/Combat/ASMassMonsterBodyCollision.h"
#include "Mass/Monster/Data/ASMassMonsterFragments.h"
#include "Mass/Monster/Data/ASMassMonsterTags.h"
#include "Mass/Monster/Processors/ASMassMonsterActorSeparationProcessor.h"
#include "Mass/Monster/Subsystems/ASMassMonsterTargetQuerySubsystem.h"
#include "MassCommonFragments.h"
#include "MassCommonTypes.h"
#include "MassEntityManager.h"
#include "MassExecutionContext.h"
#include "MassMovementFragments.h"
#include "Movement/MassMovementProcessors.h"
#include "NavigationData.h"
#include "NavigationSystem.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(ASMassMonsterSeparationProcessor)

namespace
{
	using ASMassMonsterBodyCollision::FBody;

	struct FAgentMove
	{
		FMassEntityHandle Entity;
		FBody Body;
		FVector Destination;
		bool bCanStopAtContact = false;
	};

	struct FBodyGrid
	{
		explicit FBodyGrid(TArray<FBody>& InBodies)
			: Bodies(InBodies)
		{
			for (const FBody& Body : Bodies)
			{
				MaxRadius = FMath::Max(MaxRadius, Body.Radius);
			}
			CellSize = FMath::Max(1.0f, MaxRadius * 2.0f);
			for (int32 Index = 0; Index < Bodies.Num(); ++Index)
			{
				Cells.FindOrAdd(GetCell(Bodies[Index].Base)).Add(Index);
			}
		}

		bool FindContact(int32 MoverIndex, const FBody& Mover, const FVector& Delta,
			double& InOutTime, FVector& OutNormal) const
		{
			const FVector End = Mover.Base + Delta;
			const FVector Padding(Mover.Radius + MaxRadius, Mover.Radius + MaxRadius, 0.0);
			const FIntPoint Min = GetCell(Mover.Base.ComponentMin(End) - Padding);
			const FIntPoint Max = GetCell(Mover.Base.ComponentMax(End) + Padding);
			bool bContact = false;
			for (int32 Y = Min.Y; Y <= Max.Y; ++Y)
			{
				for (int32 X = Min.X; X <= Max.X; ++X)
				{
					const TArray<int32>* Cell = Cells.Find(FIntPoint(X, Y));
					if (!Cell)
					{
						continue;
					}
					for (const int32 Index : *Cell)
					{
						if (Index != MoverIndex
							&& ASMassMonsterBodyCollision::FindContact(Mover, Delta, Bodies[Index], InOutTime, OutNormal))
						{
							bContact = true;
						}
					}
				}
			}
			return bContact;
		}

		void MoveBody(int32 Index, const FVector& Position)
		{
			FBody& Body = Bodies[Index];
			const FIntPoint OldCell = GetCell(Body.Base);
			const FIntPoint NewCell = GetCell(Position);
			if (OldCell != NewCell)
			{
				Cells.FindChecked(OldCell).RemoveSingleSwap(Index, EAllowShrinking::No);
				Cells.FindOrAdd(NewCell).Add(Index);
			}
			Body.Base = Position;
		}

	private:
		FIntPoint GetCell(const FVector& Location) const
		{
			return FIntPoint(FMath::FloorToInt(Location.X / CellSize), FMath::FloorToInt(Location.Y / CellSize));
		}

		TArray<FBody>& Bodies;
		TMap<FIntPoint, TArray<int32>> Cells;
		float MaxRadius = 0.0f;
		float CellSize = 1.0f;
	};

	FVector ResolveMovement(const FBodyGrid& Grid, const UNavigationSystemV1* Navigation,
		const int32 AgentIndex, const FAgentMove& Move, bool& bBlocked)
	{
		const FVector Delta = Move.Destination - Move.Body.Base;
		double ContactTime = 1.0;
		FVector Normal;
		if (!Move.bCanStopAtContact || Delta.SizeSquared2D() <= UE_SMALL_NUMBER
			|| !Grid.FindContact(AgentIndex, Move.Body, Delta, ContactTime, Normal))
		{
			return Move.Destination;
		}

		bBlocked = true;
		FBody AtContact = Move.Body;
		AtContact.Base += Delta * ContactTime;
		FVector Slide = FVector::VectorPlaneProject(Delta * (1.0 - ContactTime), Normal);
		Slide.Z = 0.0;
		if (!Navigation || Slide.IsNearlyZero())
		{
			return AtContact.Base;
		}

		double SlideTime = 1.0;
		FVector SlideNormal;
		Grid.FindContact(AgentIndex, AtContact, Slide, SlideTime, SlideNormal);
		const FVector SlideEnd = AtContact.Base + Slide * SlideTime;
		const FNavAgentProperties AgentProperties(Move.Body.Radius, Move.Body.Height);
		const ANavigationData* NavData = Navigation->GetNavDataForProps(AgentProperties, AtContact.Base);
		FVector NavHit;
		return NavData && !NavData->Raycast(AtContact.Base, SlideEnd, NavHit, NavData->GetDefaultQueryFilter())
			? SlideEnd : AtContact.Base;
	}
}

UASMassMonsterSeparationProcessor::UASMassMonsterSeparationProcessor()
	: EntityQuery(*this)
{
	bAutoRegisterWithProcessingPhases = true;
	bRequiresGameThreadExecution = true;
	ExecutionFlags = static_cast<int32>(EProcessorExecutionFlags::Standalone | EProcessorExecutionFlags::Server);
	ExecutionOrder.ExecuteInGroup = UE::Mass::ProcessorGroupNames::Movement;
	ExecutionOrder.ExecuteAfter.Add(UMassApplyMovementProcessor::StaticClass()->GetFName());
	ExecutionOrder.ExecuteAfter.Add(UASMassMonsterActorSeparationProcessor::StaticClass()->GetFName());
}

void UASMassMonsterSeparationProcessor::ConfigureQueries(const TSharedRef<FMassEntityManager>& EntityManager)
{
	EntityQuery.AddRequirement<FTransformFragment>(EMassFragmentAccess::ReadWrite);
	EntityQuery.AddRequirement<FMassVelocityFragment>(EMassFragmentAccess::ReadWrite, EMassFragmentPresence::Optional);
	EntityQuery.AddRequirement<FAgentRadiusFragment>(EMassFragmentAccess::ReadOnly);
	EntityQuery.AddRequirement<FAgentHeightFragment>(EMassFragmentAccess::ReadOnly);
	EntityQuery.AddRequirement<FASMassMonsterHealthFragment>(EMassFragmentAccess::ReadOnly);
	EntityQuery.AddRequirement<FASMassMonsterNavigationFragment>(EMassFragmentAccess::ReadOnly);
	EntityQuery.AddRequirement<FASMassMonsterCombatFragment>(EMassFragmentAccess::ReadOnly);
	EntityQuery.AddRequirement<FASMassMonsterHitReactionFragment>(EMassFragmentAccess::ReadOnly);
	EntityQuery.AddConstSharedRequirement<FASMassMonsterConfigFragment>(EMassFragmentPresence::All);
	EntityQuery.AddTagRequirement<FASMassMonsterTag>(EMassFragmentPresence::All);
}

void UASMassMonsterSeparationProcessor::Execute(FMassEntityManager& EntityManager, FMassExecutionContext& Context)
{
	UWorld* World = Context.GetWorld();
	if (!World)
	{
		return;
	}

	const uint64 CurrentFrame = GFrameCounter;
	const double CurrentTime = World->GetTimeSeconds();
	TArray<FAgentMove> Moves;
	EntityQuery.ForEachEntityChunk(Context, [&Moves, CurrentFrame, CurrentTime](FMassExecutionContext& Chunk)
	{
		const auto Transforms = Chunk.GetFragmentView<FTransformFragment>();
		const auto Radii = Chunk.GetFragmentView<FAgentRadiusFragment>();
		const auto Heights = Chunk.GetFragmentView<FAgentHeightFragment>();
		const auto Healths = Chunk.GetFragmentView<FASMassMonsterHealthFragment>();
		const auto Navigation = Chunk.GetFragmentView<FASMassMonsterNavigationFragment>();
		const auto Combats = Chunk.GetFragmentView<FASMassMonsterCombatFragment>();
		const auto HitReactions = Chunk.GetFragmentView<FASMassMonsterHitReactionFragment>();
		const auto& Config = Chunk.GetConstSharedFragment<FASMassMonsterConfigFragment>();

		Moves.Reserve(Moves.Num() + Chunk.GetNumEntities());
		for (FMassExecutionContext::FEntityIterator It = Chunk.CreateEntityIterator(); It; ++It)
		{
			if (Healths[It].CurrentHealth <= 0.0f)
			{
				continue;
			}
			const bool bExecutingCharge = Config.AttackPattern == EASMassMonsterAttackPattern::Charge
				&& Combats[It].AttackState == EASMassMonsterAttackState::Executing;
			const bool bCanStopAtContact = Navigation[It].MovementStartFrame == CurrentFrame
				&& !bExecutingCharge && !HitReactions[It].IsControlActive(CurrentTime);
			const FVector Destination = Transforms[It].GetTransform().GetLocation();
			const FVector Start = bCanStopAtContact ? Navigation[It].MovementStart : Destination;
			Moves.Add({Chunk.GetEntity(It), {Start, FMath::Max(1.0f, Radii[It].Radius), Heights[It].Height},
				Destination, bCanStopAtContact});
		}
	});

	auto* Targets = World->GetSubsystem<UASMassMonsterTargetQuerySubsystem>();
	if (Moves.IsEmpty())
	{
		if (Targets)
		{
			Targets->SetBodySnapshot({});
		}
		return;
	}

	// Keep unresolved bodies at their start positions until their moves have been committed.
	Moves.Sort([](const FAgentMove& A, const FAgentMove& B) { return A.Entity.Index < B.Entity.Index; });
	TArray<FBody> Bodies;
	Bodies.Reserve(Moves.Num());
	for (const FAgentMove& Move : Moves)
	{
		Bodies.Add(Move.Body);
	}

	for (TActorIterator<AASCharacterBase> It(World); It; ++It)
	{
		const UCapsuleComponent* Capsule = It->GetCapsuleComponent();
		if (!It->GetActorEnableCollision() || !Capsule || !Capsule->IsQueryCollisionEnabled()
			|| Capsule->GetCollisionResponseToChannel(ECC_Pawn) != ECR_Block)
		{
			continue;
		}

		const float HalfHeight = Capsule->GetScaledCapsuleHalfHeight();
		Bodies.Add({Capsule->GetComponentLocation() - FVector(0.0, 0.0, HalfHeight),
			Capsule->GetScaledCapsuleRadius(), HalfHeight * 2.0f});
	}

	FBodyGrid Grid(Bodies);
	const auto* Navigation = FNavigationSystem::GetCurrent<UNavigationSystemV1>(World);
	const float DeltaTime = FMath::Min(0.1f, Context.GetDeltaTimeSeconds());
	for (int32 Index = 0; Index < Moves.Num(); ++Index)
	{
		const FAgentMove& Move = Moves[Index];
		bool bBlocked = false;
		const FVector Position = ResolveMovement(Grid, Navigation, Index, Move, bBlocked);
		if (bBlocked)
		{
			EntityManager.GetFragmentDataChecked<FTransformFragment>(Move.Entity).GetMutableTransform().SetLocation(Position);
			if (FMassVelocityFragment* Velocity = EntityManager.GetFragmentDataPtr<FMassVelocityFragment>(Move.Entity);
				Velocity && DeltaTime > UE_SMALL_NUMBER)
			{
				Velocity->Value.X = (Position.X - Move.Body.Base.X) / DeltaTime;
				Velocity->Value.Y = (Position.Y - Move.Body.Base.Y) / DeltaTime;
			}
		}
		Grid.MoveBody(Index, Position);
	}

	if (Targets)
	{
		Bodies.SetNum(Moves.Num(), EAllowShrinking::No);
		Targets->SetBodySnapshot(MoveTemp(Bodies));
	}
}
