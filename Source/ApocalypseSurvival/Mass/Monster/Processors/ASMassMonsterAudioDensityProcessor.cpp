#include "Mass/Monster/Processors/ASMassMonsterAudioDensityProcessor.h"

#include "Engine/World.h"
#include "Mass/Monster/Audio/ASMonsterAudioDirector.h"
#include "Mass/Monster/Audio/ASMonsterAudioSettings.h"
#include "Mass/Monster/Data/ASMassMonsterFragments.h"
#include "Mass/Monster/Presentation/ASMassMonsterPresentationTypes.h"
#include "MassCommonFragments.h"
#include "MassExecutionContext.h"
#include "Sound/SoundBase.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(ASMassMonsterAudioDensityProcessor)

UASMassMonsterAudioDensityProcessor::UASMassMonsterAudioDensityProcessor()
	: EntityQuery(*this)
{
	bAutoRegisterWithProcessingPhases = true;
	bRequiresGameThreadExecution = true;
	ExecutionFlags = static_cast<int32>(EProcessorExecutionFlags::AllNetModes);
	ProcessingPhase = EMassProcessingPhase::PostPhysics;
	// Even with no matching archetype, the director needs a zero-density sample.
	QueryBasedPruning = EMassQueryBasedPruning::Never;
}

void UASMassMonsterAudioDensityProcessor::ConfigureQueries(const TSharedRef<FMassEntityManager>&)
{
	EntityQuery.AddRequirement<FTransformFragment>(EMassFragmentAccess::ReadOnly);
	EntityQuery.AddRequirement<FASMassMonsterHealthFragment>(EMassFragmentAccess::ReadOnly);
	EntityQuery.AddConstSharedRequirement<FASMassMonsterConfigFragment>();
	// The local VAT clip already tells walking from standing on servers and replicated clients alike.
	EntityQuery.AddRequirement<FASMassMonsterVATPlaybackFragment>(EMassFragmentAccess::ReadOnly, EMassFragmentPresence::Optional);
	EntityQuery.AddRequirement<FASMassMonsterBehaviorFragment>(EMassFragmentAccess::ReadOnly, EMassFragmentPresence::Optional);
}

void UASMassMonsterAudioDensityProcessor::Execute(FMassEntityManager&, FMassExecutionContext& Context)
{
	UWorld* World = GetWorld();
	if (!World || World->GetNetMode() == NM_DedicatedServer || !World->bAllowAudioPlayback)
	{
		return;
	}
	const UASMonsterAudioSettings& Settings = *GetDefault<UASMonsterAudioSettings>();
	const double Now = World->GetTimeSeconds();
	if (Now < NextSampleTime || Settings.BedSound.IsNull())
	{
		return;
	}
	UASMonsterAudioDirector* Director = World->GetSubsystem<UASMonsterAudioDirector>();
	if (!Director)
	{
		return;
	}
	NextSampleTime = Now + Settings.UpdateInterval;

	TArray<FVector, TInlineAllocator<4>> Listeners;
	Director->GatherListenerPositions(*World, Listeners);
	const double Radius = Settings.BedRadius;
	if (Listeners.IsEmpty() || Radius <= 0.0)
	{
		Director->SetSwarmDensity(0.0f, FVector::ZeroVector);
		return;
	}
	struct FListenerDensity
	{
		double Weight = 0.0;
		FVector WeightedPosition = FVector::ZeroVector;
	};
	TArray<FListenerDensity, TInlineAllocator<4>> Samples;
	Samples.SetNum(Listeners.Num());
	const double RadiusSquared = FMath::Square(Radius);
	EntityQuery.ForEachEntityChunk(Context, [&](FMassExecutionContext& Chunk)
	{
		const UASMassMonsterAudioProfile* Profile =
			Chunk.GetConstSharedFragment<FASMassMonsterConfigFragment>().AudioProfile.Get();
		if (!Profile || Profile->Tier != EASMonsterAudioTier::Swarm)
		{
			return;
		}
		const auto Healths = Chunk.GetFragmentView<FASMassMonsterHealthFragment>();
		const auto Transforms = Chunk.GetFragmentView<FTransformFragment>();
		const TConstArrayView<FASMassMonsterVATPlaybackFragment> Playbacks = Chunk.GetFragmentView<FASMassMonsterVATPlaybackFragment>();
		const TConstArrayView<FASMassMonsterBehaviorFragment> Behaviors = Chunk.GetFragmentView<FASMassMonsterBehaviorFragment>();
		for (FMassExecutionContext::FEntityIterator EntityIt = Chunk.CreateEntityIterator(); EntityIt; ++EntityIt)
		{
			if (Healths[EntityIt].CurrentHealth <= 0.0f)
			{
				continue;
			}
			if (Settings.bBedCountsOnlyWalkingMonsters)
			{
				const bool bWalking = !Playbacks.IsEmpty()
					? Playbacks[EntityIt].Clip == EASMassMonsterVATClip::Walk
					: Behaviors.IsEmpty() || Behaviors[EntityIt].State == EASMassMonsterState::Chase
						|| Behaviors[EntityIt].State == EASMassMonsterState::ReturnHome;
				if (!bWalking)
				{
					continue;
				}
			}
			const FVector Position = Transforms[EntityIt].GetTransform().GetLocation();
			for (int32 Index = 0; Index < Listeners.Num(); ++Index)
			{
				const double DistanceSquared = FVector::DistSquared(Position, Listeners[Index]);
				if (DistanceSquared < RadiusSquared)
				{
					const double Weight = 1.0 - FMath::Sqrt(DistanceSquared) / Radius;
					Samples[Index].Weight += Weight;
					Samples[Index].WeightedPosition += Position * Weight;
				}
			}
		}
	});

	const FListenerDensity* Strongest = &Samples[0];
	for (const FListenerDensity& Sample : Samples)
	{
		if (Sample.Weight > Strongest->Weight)
		{
			Strongest = &Sample;
		}
	}
	const FVector Centroid = Strongest->Weight > 0.0
		? Strongest->WeightedPosition / Strongest->Weight : FVector::ZeroVector;
	Director->SetSwarmDensity(static_cast<float>(Strongest->Weight), Centroid);
}
