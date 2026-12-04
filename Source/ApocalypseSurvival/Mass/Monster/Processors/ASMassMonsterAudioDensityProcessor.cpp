#include "Mass/Monster/Processors/ASMassMonsterAudioDensityProcessor.h"

#include "ApocalypseSurvival.h"
#include "Engine/World.h"
#include "HAL/IConsoleManager.h"
#include "Mass/Monster/Audio/ASMonsterAudioDirector.h"
#include "Mass/Monster/Audio/ASMonsterAudioSettings.h"
#include "Mass/Monster/Data/ASMassMonsterFragments.h"
#include "Mass/Monster/Presentation/ASMassMonsterPresentationTypes.h"
#include "MassCommonFragments.h"
#include "MassExecutionContext.h"
#include "Sound/SoundBase.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(ASMassMonsterAudioDensityProcessor)

namespace
{
	struct FMovementVoiceSource
	{
		const UASMassMonsterAudioProfile* Profile = nullptr;
		FMassEntityHandle Entity;
		FVector Position = FVector::ZeroVector;
		double DistanceSquared = TNumericLimits<double>::Max();
	};

	void RequestMovement(UWorld& World, const UASMonsterAudioSettings& Settings, const UASMassMonsterAudioProfile& Profile,
		const FVector& Position, const double Now, double& NextRequestTime)
	{
		const double MinInterval = FMath::Max(Profile.MovementInterval.X, static_cast<double>(Settings.UpdateInterval));
		const double MaxInterval = FMath::Max(MinInterval, Profile.MovementInterval.Y);
		if (NextRequestTime == 0.0)
		{
			NextRequestTime = Now + FMath::FRandRange(0.0, MinInterval);
		}
		if (Now < NextRequestTime)
		{
			return;
		}
		const FASMonsterAudioEventRule& Rule = Settings.GetRule(EASMassMonsterAudioEvent::Movement);
		const float MinPitch = Rule.bAllowPitchVariation
			? FMath::Max(UE_KINDA_SMALL_NUMBER, 1.0f - Settings.PitchRandomRange) : 1.0f;
		const float MaxDelay = Rule.bAllowStartJitter ? Settings.StartJitterMax : 0.0f;
		const double MaxVoiceTime = Profile.MovementSound->GetDuration() / MinPitch + MaxDelay;
		NextRequestTime = Now + FMath::Max(FMath::FRandRange(MinInterval, MaxInterval), MaxVoiceTime);
		Profile.PlayEventAtLocation(&World, EASMassMonsterAudioEvent::Movement, Position);
	}
}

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
	EntityQuery.AddRequirement<FASMassMonsterMovementAudioFragment>(EMassFragmentAccess::ReadWrite, EMassFragmentPresence::Optional);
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
	if (Now < NextSampleTime)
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
	if (Listeners.IsEmpty())
	{
		Director->SetSwarmDensity(EASMonsterSwarmBed::Default, 0.0f, FVector::ZeroVector);
		Director->SetSwarmDensity(EASMonsterSwarmBed::Zombie, 0.0f, FVector::ZeroVector);
		return;
	}
	struct FListenerDensity
	{
		double Weight = 0.0;
		FVector WeightedPosition = FVector::ZeroVector;
	};
	using FListenerSamples = TArray<FListenerDensity, TInlineAllocator<4>>;
	FListenerSamples DefaultSamples;
	FListenerSamples ZombieSamples;
	if (!Settings.BedSound.IsNull() && Radius > 0.0)
	{
		DefaultSamples.SetNum(Listeners.Num());
	}
	if (!Settings.ZombieBedSound.IsNull() && Radius > 0.0)
	{
		ZombieSamples.SetNum(Listeners.Num());
	}
	const double RadiusSquared = FMath::Square(Radius);
	const double CullDistanceSquared = FMath::Square(static_cast<double>(Settings.CullDistance));
	TMap<uint32, FMovementVoiceSource> GroupSources;
	EntityQuery.ForEachEntityChunk(Context, [&](FMassExecutionContext& Chunk)
	{
		const UASMassMonsterAudioProfile* Profile =
			Chunk.GetConstSharedFragment<FASMassMonsterConfigFragment>().AudioProfile.Get();
		if (!Profile || Profile->Tier != EASMonsterAudioTier::Swarm)
		{
			return;
		}
		FListenerSamples* Samples = Profile->SwarmBed == EASMonsterSwarmBed::Default ? &DefaultSamples
			: Profile->SwarmBed == EASMonsterSwarmBed::Zombie ? &ZombieSamples : nullptr;
		const bool bSampleBed = Samples && !Samples->IsEmpty();
		const auto Healths = Chunk.GetFragmentView<FASMassMonsterHealthFragment>();
		const auto Transforms = Chunk.GetFragmentView<FTransformFragment>();
		const TConstArrayView<FASMassMonsterVATPlaybackFragment> Playbacks = Chunk.GetFragmentView<FASMassMonsterVATPlaybackFragment>();
		const TConstArrayView<FASMassMonsterBehaviorFragment> Behaviors = Chunk.GetFragmentView<FASMassMonsterBehaviorFragment>();
		const auto MovementAudio = Chunk.GetMutableFragmentView<FASMassMonsterMovementAudioFragment>();
		const bool bHasMovementSound = Profile->MovementSound && !MovementAudio.IsEmpty();
		if (!bSampleBed && !bHasMovementSound)
		{
			return;
		}
		for (FMassExecutionContext::FEntityIterator EntityIt = Chunk.CreateEntityIterator(); EntityIt; ++EntityIt)
		{
			if (Healths[EntityIt].CurrentHealth <= 0.0f)
			{
				continue;
			}
			const bool bWalking = !Playbacks.IsEmpty()
				? Playbacks[EntityIt].Clip == EASMassMonsterVATClip::Walk
				: !Behaviors.IsEmpty() && (Behaviors[EntityIt].State == EASMassMonsterState::Chase
					|| Behaviors[EntityIt].State == EASMassMonsterState::ReturnHome);
			const bool bRunning = !Playbacks.IsEmpty() && Playbacks[EntityIt].Clip == EASMassMonsterVATClip::Run;
			const bool bMovingForBed = bWalking || (Profile->SwarmBed == EASMonsterSwarmBed::Zombie && bRunning);
			const bool bUpdateBed = bSampleBed && (!Settings.bBedCountsOnlyWalkingMonsters || bMovingForBed
				|| (Playbacks.IsEmpty() && Behaviors.IsEmpty()));
			const bool bRequestMovement = bHasMovementSound && !Healths[EntityIt].bIncapacitated && (bWalking || bRunning);
			if (!bUpdateBed && !bRequestMovement)
			{
				continue;
			}
			const FVector Position = Transforms[EntityIt].GetTransform().GetLocation();
			double ClosestListener = TNumericLimits<double>::Max();
			for (int32 Index = 0; Index < Listeners.Num(); ++Index)
			{
				const double DistanceSquared = FVector::DistSquared(Position, Listeners[Index]);
				ClosestListener = FMath::Min(ClosestListener, DistanceSquared);
				if (bUpdateBed && DistanceSquared < RadiusSquared)
				{
					const double Weight = 1.0 - FMath::Sqrt(DistanceSquared) / Radius;
					FListenerDensity& Sample = (*Samples)[Index];
					Sample.Weight += Weight;
					Sample.WeightedPosition += Position * Weight;
				}
			}
			if (!bRequestMovement || ClosestListener > CullDistanceSquared)
			{
				continue;
			}
			FASMassMonsterMovementAudioFragment& Audio = MovementAudio[EntityIt];
			if (!Profile->bOneMovementSoundPerSpawnGroup)
			{
				RequestMovement(*World, Settings, *Profile, Position, Now, Audio.NextRequestTime);
			}
			else if (Audio.SpawnGroupId != 0)
			{
				FMovementVoiceSource& Representative = GroupSources.FindOrAdd(Audio.SpawnGroupId);
				if (ClosestListener < Representative.DistanceSquared)
				{
					Representative = {Profile, Chunk.GetEntity(EntityIt), Position, ClosestListener};
				}
			}
		}
	});

	const IConsoleVariable* AudioDebug = IConsoleManager::Get().FindConsoleVariable(TEXT("as.MonsterAudio.Debug"));
	for (const auto& [GroupId, Source] : GroupSources)
	{
		double& NextRequest = NextGroupRequestTimes.FindOrAdd(GroupId);
		const bool bDue = NextRequest > 0.0 && Now >= NextRequest;
		RequestMovement(*World, Settings, *Source.Profile, Source.Position, Now, NextRequest);
		if (bDue && AudioDebug && AudioDebug->GetInt() > 1)
		{
			UE_LOG(LogApocalypseSurvival, Display, TEXT("[MassMovementAudio] %s net %d group %u representative %d game time %.3f"),
				*World->GetName(), static_cast<int32>(World->GetNetMode()), GroupId, Source.Entity.Index, Now);
		}
	}
	for (auto It = NextGroupRequestTimes.CreateIterator(); It; ++It)
	{
		// Keep the cooldown until a queued or playing one-shot has had time to finish.
		if (Now >= It.Value() && !GroupSources.Contains(It.Key()))
		{
			It.RemoveCurrent();
		}
	}

	const auto SubmitDensity = [Director](const EASMonsterSwarmBed Bed, const FListenerSamples& Samples)
	{
		FListenerDensity Strongest;
		for (const FListenerDensity& Sample : Samples)
		{
			if (Sample.Weight > Strongest.Weight)
			{
				Strongest = Sample;
			}
		}
		const FVector Centroid = Strongest.Weight > 0.0
			? Strongest.WeightedPosition / Strongest.Weight : FVector::ZeroVector;
		Director->SetSwarmDensity(Bed, static_cast<float>(Strongest.Weight), Centroid);
	};
	SubmitDensity(EASMonsterSwarmBed::Default, DefaultSamples);
	SubmitDensity(EASMonsterSwarmBed::Zombie, ZombieSamples);
}
