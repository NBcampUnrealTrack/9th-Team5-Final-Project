#include "Mass/Monster/Processors/ASMassMonsterClientInterpolationProcessor.h"

#include "Engine/World.h"
#include "MassCommonFragments.h"
#include "MassCommonTypes.h"
#include "MassExecutionContext.h"
#include "Mass/Monster/Replication/ASMassMonsterClientInterpolationFragment.h"
#include "MassNavigationProcessors.h"
#include "MassRepresentationTypes.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(ASMassMonsterClientInterpolationProcessor)

UASMassMonsterClientInterpolationProcessor::UASMassMonsterClientInterpolationProcessor()
	: EntityQuery(*this)
{
	bAutoRegisterWithProcessingPhases = true;
	bRequiresGameThreadExecution = true;
	ExecutionFlags = static_cast<int32>(EProcessorExecutionFlags::Client);
	// 이동·회전·Nav 높이 보정이 모두 끝난 뒤 수신 스냅샷만 Transform에 반영한다.
	ExecutionOrder.ExecuteAfter.Add(UE::Mass::ProcessorGroupNames::Movement);
	ExecutionOrder.ExecuteAfter.Add(UMassNavigationSmoothHeightProcessor::StaticClass()->GetFName());
	ExecutionOrder.ExecuteBefore.Add(UE::Mass::ProcessorGroupNames::Representation);
}

void UASMassMonsterClientInterpolationProcessor::ConfigureQueries(
	const TSharedRef<FMassEntityManager>& EntityManager)
{
	EntityQuery.AddRequirement<FTransformFragment>(EMassFragmentAccess::ReadWrite);
	EntityQuery.AddRequirement<FASMassMonsterClientInterpolationFragment>(EMassFragmentAccess::ReadWrite);
	EntityQuery.AddTagRequirement<FASMassMonsterClientReplicaTag>(EMassFragmentPresence::All);
}

void UASMassMonsterClientInterpolationProcessor::Execute(
	FMassEntityManager& EntityManager, FMassExecutionContext& Context)
{
	const UWorld* World = GetWorld();
	if (!World)
	{
		return;
	}

	const float DeltaTime = FMath::Max(0.0f, Context.GetDeltaTimeSeconds());
	const double LocalTime = World->GetTimeSeconds();
	EntityQuery.ForEachEntityChunk(Context, [DeltaTime, LocalTime](FMassExecutionContext& QueryContext)
	{
		const TArrayView<FTransformFragment> Transforms =
			QueryContext.GetMutableFragmentView<FTransformFragment>();
		const TArrayView<FASMassMonsterClientInterpolationFragment> Interpolations =
			QueryContext.GetMutableFragmentView<FASMassMonsterClientInterpolationFragment>();

		for (FMassExecutionContext::FEntityIterator EntityIt = QueryContext.CreateEntityIterator(); EntityIt; ++EntityIt)
		{
			FASMassMonsterClientInterpolationFragment& Interpolation = Interpolations[EntityIt];
			if (!Interpolation.bInitialized)
			{
				continue;
			}

			Interpolation.ElapsedSeconds = FMath::Min(
				Interpolation.ElapsedSeconds + DeltaTime, Interpolation.DurationSeconds);
			const float Alpha = Interpolation.DurationSeconds > UE_SMALL_NUMBER
				? Interpolation.ElapsedSeconds / Interpolation.DurationSeconds
				: 1.0f;
			float InterpolatedYaw = Interpolation.StartYawRadians
				+ FMath::FindDeltaAngleRadians(Interpolation.StartYawRadians, Interpolation.TargetYawRadians)
					* FMath::Clamp(Alpha, 0.0f, 1.0f);

			FVector Location = FMath::Lerp(Interpolation.StartLocation, Interpolation.TargetLocation, Alpha);
			const double ChargeTime = LocalTime + Interpolation.ChargeServerClockOffset;
			FTransform& Transform = Transforms[EntityIt].GetMutableTransform();
			if (Interpolation.Charge.Duration > 0.0f && ChargeTime >= Interpolation.Charge.LaunchServerTime)
			{
				FVector ChargeLocation = Interpolation.Charge.GetLocationAtTime(ChargeTime);
				const FVector CurrentLocation = Transform.GetLocation();
				// Let a newly slowed schedule catch up to the rendered position without reversing.
				if (Interpolation.bDisplayingCharge
					&& FVector::DotProduct(ChargeLocation - CurrentLocation, Interpolation.Charge.Velocity) < 0.0)
				{
					ChargeLocation = CurrentLocation;
				}
				Location.X = ChargeLocation.X;
				Location.Y = ChargeLocation.Y;
				InterpolatedYaw = static_cast<float>(
					FMath::Atan2(Interpolation.Charge.Velocity.Y, Interpolation.Charge.Velocity.X));
				Interpolation.bDisplayingCharge = true;
			}
			else
			{
				Interpolation.bDisplayingCharge = false;
			}
			Transform.SetLocation(Location);
			Transform.SetRotation(FQuat(FVector::UpVector, InterpolatedYaw));
		}
	});
}
