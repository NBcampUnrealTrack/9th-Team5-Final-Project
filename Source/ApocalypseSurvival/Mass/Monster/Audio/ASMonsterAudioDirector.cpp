#include "Mass/Monster/Audio/ASMonsterAudioDirector.h"

#include "Animation/AnimInstance.h"
#include "Animation/AnimMontage.h"
#include "AudioDevice.h"
#include "Characters/Enemy/ASMonsterCharacter.h"
#include "Components/AudioComponent.h"
#include "Components/CapsuleComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Core/Framework/ASPlayerCameraManager.h"
#include "EngineUtils.h"
#include "GameFramework/Character.h"
#include "Core/Audio/ASSoundSubsystem.h"
#include "Engine/Engine.h"
#include "Engine/GameInstance.h"
#include "Engine/World.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/PlayerController.h"
#include "HAL/IConsoleManager.h"
#include "Mass/Monster/Audio/ASMonsterAudioSettings.h"
#include "Sound/SoundAttenuation.h"
#include "Sound/SoundBase.h"
#include "Sound/SoundConcurrency.h"
#include "Sound/SoundCue.h"
#include "Sound/SoundNodeWavePlayer.h"
#include "Sound/SoundSubmix.h"
#include "Sound/SoundWave.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(ASMonsterAudioDirector)

DEFINE_LOG_CATEGORY_STATIC(LogASMonsterAudio, Log, All);

namespace
{
	int32 GMonsterAudioDebug = 0;
	FAutoConsoleVariableRef CVarMonsterAudioDebug(TEXT("as.MonsterAudio.Debug"), GMonsterAudioDebug,
		TEXT("1: show monster audio director counts on screen and log active frames; 2: also log each voice start."));

	int32 EventIndex(const EASMassMonsterAudioEvent Event) { return static_cast<int32>(Event); }
	int32 TierIndex(const EASMonsterAudioTier Tier) { return static_cast<int32>(Tier); }

	void CountActiveVoice(FASMonsterAudioBudgetState& State, const EASMassMonsterAudioEvent Event,
		const EASMonsterAudioTier Tier, const FASMonsterAudioEventRule& Rule)
	{
		++State.ActivePerEvent[EventIndex(Event)];
		if (!Rule.bExemptFromVoiceBudget)
		{
			++State.ActivePerTier[TierIndex(Tier)];
		}
	}
}

FASMonsterAudioBudgetState::FASMonsterAudioBudgetState()
{
	for (int32 Tier = 0; Tier < ASMonsterAudioTierCount; ++Tier)
	{
		for (int32 Event = 0; Event < ASMassMonsterAudioEventCount; ++Event)
		{
			LastStartTime[Tier][Event] = -TNumericLimits<double>::Max();
		}
	}
}

void FASMonsterAudioBudgetState::ResetActive()
{
	FMemory::Memzero(ActivePerEvent);
	FMemory::Memzero(ActivePerTier);
}

float ASMonsterAudio::NormalizeSwarmDensity(const float WeightedCount, const float FullDensityCount)
{
	return FullDensityCount > 0.0f ? FMath::Clamp(WeightedCount / FullDensityCount, 0.0f, 1.0f) : 0.0f;
}

float ASMonsterAudio::SmoothSwarmDensity(const float Current, const float Target, const float DeltaSeconds,
	const UASMonsterAudioSettings& Settings)
{
	const float TransitionTime = Target > Current ? Settings.DensityAttackTime : Settings.DensityReleaseTime;
	return TransitionTime > 0.0f
		? FMath::FInterpConstantTo(Current, Target, DeltaSeconds, 1.0f / TransitionTime)
		: Target;
}

ASMonsterAudio::ESwarmBedAction ASMonsterAudio::UpdateSwarmBedPlayback(const float Density, const float DeltaSeconds,
	const bool bPlaying, const UASMonsterAudioSettings& Settings, float& BelowThresholdTime)
{
	if (Density > Settings.BedStartThreshold)
	{
		BelowThresholdTime = 0.0f;
		return bPlaying ? ESwarmBedAction::None : ESwarmBedAction::Start;
	}
	if (!bPlaying)
	{
		BelowThresholdTime = 0.0f;
		return ESwarmBedAction::None;
	}
	BelowThresholdTime += DeltaSeconds;
	return BelowThresholdTime >= Settings.BedStopDelay ? ESwarmBedAction::Stop : ESwarmBedAction::None;
}

FVector ASMonsterAudio::SelectListenerPosition(const bool bUsePawnAsListener, const FVector* PawnLocation,
	const FVector& AudioListenerLocation)
{
	return bUsePawnAsListener && PawnLocation ? *PawnLocation : AudioListenerLocation;
}

ASMonsterAudio::FCombatAttenuationShape ASMonsterAudio::ComputeCombatAttenuationShape(
	const UASMonsterAudioSettings& Settings, const float ZoomAlpha)
{
	const float Alpha = FMath::Clamp(ZoomAlpha, 0.0f, 1.0f);
	FCombatAttenuationShape Shape;
	Shape.InnerRadius = FMath::Max(0.0f, FMath::Lerp(Settings.CombatAttenuationInnerRadiusAtMinZoom,
		Settings.CombatAttenuationInnerRadiusAtMaxZoom, Alpha));
	Shape.FalloffDistance = FMath::Max(0.0f, FMath::Lerp(Settings.CombatAttenuationFalloffDistanceAtMinZoom,
		Settings.CombatAttenuationFalloffDistanceAtMaxZoom, Alpha));
	return Shape;
}

bool ASMonsterAudio::ShouldRefreshLongVoiceAttenuation(const float ZoomAlpha, const float PreviousFrameZoomAlpha,
	const float AppliedZoomAlpha, const float Threshold)
{
	constexpr float Tolerance = 0.001f;
	const float Change = FMath::Abs(ZoomAlpha - AppliedZoomAlpha);
	if (Change <= Tolerance)
	{
		return false;
	}
	// Mid-zoom steps are batched; the final resting zoom is always applied.
	return Change >= Threshold || FMath::IsNearlyEqual(ZoomAlpha, PreviousFrameZoomAlpha, Tolerance);
}

TArray<FASMonsterAudioPlan> ASMonsterAudio::SelectPlans(const TConstArrayView<FASMonsterAudioRequest> Requests,
	const TConstArrayView<FVector> ListenerPositions, const UASMonsterAudioSettings& Settings,
	FASMonsterAudioBudgetState& State, const double Now, FASMonsterAudioFrameStats* OutStats)
{
	FASMonsterAudioFrameStats Stats;
	Stats.Requests = Requests.Num();

	struct FGroup
	{
		FASMonsterAudioPlan Plan;
		FVector LocationSum = FVector::ZeroVector;
		double Distance = 0.0;
	};
	TArray<FGroup> Groups;
	const double MergeRadiusSquared = FMath::Square(static_cast<double>(Settings.MergeRadius));

	for (const FASMonsterAudioRequest& Request : Requests)
	{
		const UASMassMonsterAudioProfile* Profile = Request.Profile.Get();
		if (!Profile || !Profile->GetSound(Request.Event))
		{
			++Stats.Rejected;
			continue;
		}
		const FASMonsterAudioEventRule& Rule = Settings.GetRule(Request.Event);

		double Distance = ListenerPositions.IsEmpty() ? 0.0 : TNumericLimits<double>::Max();
		for (const FVector& Listener : ListenerPositions)
		{
			Distance = FMath::Min(Distance, FVector::Dist(Listener, Request.Location));
		}
		if (!Rule.bIgnoreCullDistance && Distance > Settings.CullDistance)
		{
			++Stats.Culled;
			continue;
		}

		if (Profile->Tier == EASMonsterAudioTier::Swarm && Rule.bAllowMerge)
		{
			FGroup* Existing = Groups.FindByPredicate([&](const FGroup& Group)
			{
				return Group.Plan.Profile == Profile && Group.Plan.Event == Request.Event
					&& FVector::DistSquared(Group.Plan.Location, Request.Location) <= MergeRadiusSquared;
			});
			if (Existing)
			{
				++Existing->Plan.MergedCount;
				Existing->LocationSum += Request.Location;
				Existing->Distance = FMath::Min(Existing->Distance, Distance);
				++Stats.Merged;
				continue;
			}
		}

		FGroup& Group = Groups.AddDefaulted_GetRef();
		Group.Plan.Profile = Profile;
		Group.Plan.Event = Request.Event;
		// The first request anchors the merge area; the played position becomes the centroid.
		Group.Plan.Location = Request.Location;
		Group.Plan.StartTime = Request.StartTime;
		Group.LocationSum = Request.Location;
		Group.Distance = Distance;
	}

	for (FGroup& Group : Groups)
	{
		FASMonsterAudioPlan& Plan = Group.Plan;
		const FASMonsterAudioEventRule& Rule = Settings.GetRule(Plan.Event);
		const double DistanceWeight = Settings.CullDistance > 0.0f
			? FMath::Max(static_cast<double>(Settings.MinimumDistanceWeight), 1.0 - Group.Distance / Settings.CullDistance)
			: 1.0;
		Plan.Score = Rule.Importance * DistanceWeight
			+ (Plan.Profile->Tier == EASMonsterAudioTier::Elite ? Settings.EliteImportanceBonus : 0.0f);
		Plan.Location = Group.LocationSum / Plan.MergedCount;
		Plan.MergeGainDb = FMath::Min(Settings.MergeGainMaxDb,
			Settings.MergeGainPerDoublingDb * static_cast<float>(FMath::Log2(static_cast<double>(Plan.MergedCount))));
	}
	Groups.StableSort([](const FGroup& A, const FGroup& B) { return A.Plan.Score > B.Plan.Score; });

	const int32 SwarmCap = FMath::Max(0, Settings.MaxActiveVoices - Settings.EliteReservedVoices);
	TArray<FASMonsterAudioPlan> Accepted;
	for (const FGroup& Group : Groups)
	{
		const FASMonsterAudioPlan& Plan = Group.Plan;
		const FASMonsterAudioEventRule& Rule = Settings.GetRule(Plan.Event);
		const int32 Event = EventIndex(Plan.Event);
		const int32 Tier = TierIndex(Plan.Profile->Tier);
		const int32 TotalActive = State.ActivePerTier[0] + State.ActivePerTier[1];

		const bool bTooSoon = Now - State.LastStartTime[Tier][Event] < Rule.MinInterval;
		const bool bEventFull = State.ActivePerEvent[Event] >= Rule.MaxActive;
		const bool bTotalFull = TotalActive >= Settings.MaxActiveVoices;
		const bool bSwarmFull = Plan.Profile->Tier == EASMonsterAudioTier::Swarm
			&& State.ActivePerTier[TierIndex(EASMonsterAudioTier::Swarm)] >= SwarmCap;
		if (bTooSoon || bEventFull || (!Rule.bExemptFromVoiceBudget && (bTotalFull || bSwarmFull)))
		{
			++Stats.Rejected;
			continue;
		}

		FASMonsterAudioPlan& AcceptedPlan = Accepted.Add_GetRef(Plan);
		AcceptedPlan.StackGainDb = -Rule.StackAttenuationDb * State.ActivePerEvent[Event];
		CountActiveVoice(State, Plan.Event, Plan.Profile->Tier, Rule);
		State.LastStartTime[Tier][Event] = Now;
	}

	Stats.Played = Accepted.Num();
	if (OutStats)
	{
		*OutStats = Stats;
	}
	return Accepted;
}

bool UASMonsterAudioDirector::DoesSupportWorldType(const EWorldType::Type WorldType) const
{
	return WorldType == EWorldType::Game || WorldType == EWorldType::PIE;
}

void UASMonsterAudioDirector::Initialize(FSubsystemCollectionBase& Collection)
{
	Super::Initialize(Collection);
	const UASMonsterAudioSettings* Settings = GetDefault<UASMonsterAudioSettings>();
	EventConcurrency.SetNum(ASMassMonsterAudioEventCount);
	for (int32 Event = 0; Event < ASMassMonsterAudioEventCount; ++Event)
	{
		EventConcurrency[Event] = Settings->GetRule(static_cast<EASMassMonsterAudioEvent>(Event)).Concurrency.LoadSynchronous();
	}
	if (Settings->bOverrideCombatAttenuation)
	{
		CombatAttenuation = NewObject<USoundAttenuation>(this);
		FSoundAttenuationSettings& Attenuation = CombatAttenuation->Attenuation;
		Attenuation.bAttenuate = true;
		Attenuation.bSpatialize = true;
		Attenuation.bAttenuateWithLPF = false;
		Attenuation.DistanceAlgorithm = EAttenuationDistanceModel::NaturalSound;
		Attenuation.AttenuationShape = EAttenuationShape::Sphere;
		// The camera starts fully zoomed out; Flush follows the real zoom from the first frame.
		ApplyCombatAttenuationShape(*Settings, 1.0f);
	}
	for (const FASMonsterActorAudioBinding& Binding : Settings->ActorAudioProfiles)
	{
		UClass* ActorClass = Binding.ActorClass.LoadSynchronous();
		UASMassMonsterAudioProfile* Profile = Binding.Profile.LoadSynchronous();
		if (ActorClass && Profile)
		{
			BoundActorClasses.Add(ActorClass);
			BoundActorProfiles.Add(Profile);
		}
		else
		{
			UE_LOG(LogASMonsterAudio, Warning, TEXT("Actor audio binding skipped: class %s, profile %s"),
				*Binding.ActorClass.ToString(), *Binding.Profile.ToString());
		}
	}
	for (const FASMonsterMontageAudioEvent& Entry : Settings->MontageAudioEvents)
	{
		if (UAnimMontage* Montage = Entry.Montage.LoadSynchronous())
		{
			MontageEvents.Add(Montage, Entry.Event);
		}
	}
	if (!BoundActorClasses.IsEmpty())
	{
		ActorSpawnedHandle = GetWorld()->AddOnActorSpawnedHandler(
			FOnActorSpawned::FDelegate::CreateUObject(this, &ThisClass::HandleActorSpawned));
	}
	// Runs after Mass processing and client replication have submitted this frame's requests.
	WorldTickEndHandle = FWorldDelegates::OnWorldTickEnd.AddUObject(this, &ThisClass::Flush);
}

void UASMonsterAudioDirector::OnWorldBeginPlay(UWorld& InWorld)
{
	Super::OnWorldBeginPlay(InWorld);
	if (BoundActorClasses.IsEmpty())
	{
		return;
	}
	for (TActorIterator<ACharacter> It(&InWorld); It; ++It)
	{
		TrackActor(*It);
	}
}

void UASMonsterAudioDirector::HandleActorSpawned(AActor* Actor)
{
	TrackActor(Actor);
}

void UASMonsterAudioDirector::TrackActor(AActor* Actor)
{
	ACharacter* Character = Cast<ACharacter>(Actor);
	const UWorld* World = GetWorld();
	if (!Character || !World || World->GetNetMode() == NM_DedicatedServer)
	{
		return;
	}
	for (int32 Index = 0; Index < BoundActorClasses.Num(); ++Index)
	{
		if (Character->IsA(BoundActorClasses[Index]))
		{
			if (!TrackedActors.ContainsByPredicate([Character](const FTrackedActor& Tracked) { return Tracked.Character == Character; }))
			{
				FTrackedActor& Tracked = TrackedActors.AddDefaulted_GetRef();
				Tracked.Character = Character;
				Tracked.Profile = BoundActorProfiles[Index];
			}
			return;
		}
	}
}

const UASMassMonsterAudioProfile* UASMonsterAudioDirector::FindActorProfile(const AActor* Actor) const
{
	for (const AActor* Current = Actor; Current; Current = Current->GetOwner())
	{
		for (int32 Index = 0; Index < BoundActorClasses.Num(); ++Index)
		{
			if (Current->IsA(BoundActorClasses[Index]))
			{
				return BoundActorProfiles[Index];
			}
		}
	}
	return nullptr;
}

void UASMonsterAudioDirector::PlayActorEvent(const AActor* Actor, const EASMassMonsterAudioEvent Event,
	const FVector& Location, const float StartTime)
{
	UWorld* World = Actor ? Actor->GetWorld() : nullptr;
	if (!World || World->GetNetMode() == NM_DedicatedServer)
	{
		return;
	}
	UASMonsterAudioDirector* Director = World->GetSubsystem<UASMonsterAudioDirector>();
	const UASMassMonsterAudioProfile* Profile = Director ? Director->FindActorProfile(Actor) : nullptr;
	if (Profile && Profile->GetSound(Event))
	{
		Director->RequestSound(*Profile, Event, Location, StartTime);
	}
}

void UASMonsterAudioDirector::PlayActorEventEndingIn(const AActor* Actor, const EASMassMonsterAudioEvent Event,
	const FVector& Location, const float SecondsUntilEnd)
{
	UWorld* World = Actor ? Actor->GetWorld() : nullptr;
	if (!World || World->GetNetMode() == NM_DedicatedServer || SecondsUntilEnd <= 0.0f)
	{
		return;
	}
	UASMonsterAudioDirector* Director = World->GetSubsystem<UASMonsterAudioDirector>();
	const UASMassMonsterAudioProfile* Profile = Director ? Director->FindActorProfile(Actor) : nullptr;
	const USoundBase* Sound = Profile ? Profile->GetSound(Event) : nullptr;
	if (!Sound)
	{
		return;
	}
	const float Duration = Sound->GetDuration();
	if (SecondsUntilEnd >= Duration)
	{
		Director->RequestSoundAfter(*Profile, Event, Location, SecondsUntilEnd - Duration);
	}
	else
	{
		Director->RequestSound(*Profile, Event, Location, Duration - SecondsUntilEnd);
	}
}

void UASMonsterAudioDirector::RegisterActorLoop(AActor* Actor, const EASMassMonsterAudioEvent Event)
{
	UWorld* World = Actor ? Actor->GetWorld() : nullptr;
	if (!World || World->GetNetMode() == NM_DedicatedServer)
	{
		return;
	}
	UASMonsterAudioDirector* Director = World->GetSubsystem<UASMonsterAudioDirector>();
	const UASMassMonsterAudioProfile* Profile = Director ? Director->FindActorProfile(Actor) : nullptr;
	if (!Profile || !Profile->GetSound(Event))
	{
		return;
	}
	FActorLoopGroup* Group = Director->ActorLoops.FindByPredicate([Profile, Event](const FActorLoopGroup& Candidate)
	{
		return Candidate.Profile == Profile && Candidate.Event == Event;
	});
	if (!Group)
	{
		Group = &Director->ActorLoops.AddDefaulted_GetRef();
		Group->Profile = Profile;
		Group->Event = Event;
	}
	Group->Sources.AddUnique(Actor);
}

void UASMonsterAudioDirector::UnregisterActorLoop(AActor* Actor)
{
	UWorld* World = Actor ? Actor->GetWorld() : nullptr;
	UASMonsterAudioDirector* Director = World ? World->GetSubsystem<UASMonsterAudioDirector>() : nullptr;
	if (!Director)
	{
		return;
	}
	// Empty groups fade out on the next update, so a field replaced in the same frame does not restart the loop.
	for (FActorLoopGroup& Group : Director->ActorLoops)
	{
		Group.Sources.Remove(Actor);
	}
}

UAudioComponent* UASMonsterAudioDirector::StartLoopVoice(UWorld& World, const UASMassMonsterAudioProfile& Profile,
	const EASMassMonsterAudioEvent Event, const FVector& Location, float& OutBaseVolume)
{
	UGameInstance* GameInstance = World.GetGameInstance();
	UASSoundSubsystem* Audio = GameInstance ? GameInstance->GetSubsystem<UASSoundSubsystem>() : nullptr;
	if (!Audio || !Profile.GetSound(Event))
	{
		return nullptr;
	}
	const UASMonsterAudioSettings& Settings = *GetDefault<UASMonsterAudioSettings>();
	const FASMonsterAudioEventRule& Rule = Settings.GetRule(Event);
	bool bMuted = false;
	const float VolumeDb = Profile.GetVolumeDb(Event) + Rule.VolumeDb + Settings.GetProfileEventTrimDb(&Profile, Event, bMuted);
	if (bMuted)
	{
		return nullptr;
	}
	OutBaseVolume = FMath::Pow(10.0f, VolumeDb / 20.0f);
	USoundAttenuation* Attenuation = Rule.bUseCombatAttenuation && CombatAttenuation
		? CombatAttenuation.Get() : Profile.GetAttenuation(Event);
	return Audio->PlayWorldSound(GetPlaybackSound(Profile, Event), Location, OutBaseVolume, 1.0f, Attenuation,
		GetEventConcurrency(Event), FRotator::ZeroRotator, 0.0f);
}

void UASMonsterAudioDirector::UpdateActorLoops(UWorld& World, const float DeltaSeconds,
	const UASMonsterAudioSettings& Settings)
{
	if (ActorLoops.IsEmpty())
	{
		return;
	}
	TArray<FVector, TInlineAllocator<4>> Listeners;
	GatherListenerPositions(World, Listeners);
	for (int32 Index = ActorLoops.Num() - 1; Index >= 0; --Index)
	{
		FActorLoopGroup& Group = ActorLoops[Index];
		Group.Sources.RemoveAll([](const TWeakObjectPtr<AActor>& Source) { return !Source.IsValid(); });
		UAudioComponent* Component = Group.Component.Get();
		const UASMassMonsterAudioProfile* Profile = Group.Profile.Get();
		if (Group.Sources.IsEmpty() || !Profile)
		{
			if (Component && Component->GetPlayState() != EAudioComponentPlayState::FadingOut)
			{
				Component->FadeOut(Settings.ActorLoopFadeTime, 0.0f);
			}
			ActorLoops.RemoveAtSwap(Index, EAllowShrinking::No);
			continue;
		}

		// The source that matters is the one a player is about to step into.
		FVector Nearest = Group.Sources[0]->GetActorLocation();
		double NearestDistanceSquared = TNumericLimits<double>::Max();
		for (const TWeakObjectPtr<AActor>& Source : Group.Sources)
		{
			const FVector SourceLocation = Source->GetActorLocation();
			for (const FVector& Listener : Listeners)
			{
				const double DistanceSquared = FVector::DistSquared(SourceLocation, Listener);
				if (DistanceSquared < NearestDistanceSquared)
				{
					NearestDistanceSquared = DistanceSquared;
					Nearest = SourceLocation;
				}
			}
		}

		if (!Component || !Component->IsPlaying() || Component->GetPlayState() == EAudioComponentPlayState::FadingOut)
		{
			Component = StartLoopVoice(World, *Profile, Group.Event, Nearest, Group.BaseVolume);
			Group.Component = Component;
			Group.Location = Nearest;
			if (!Component)
			{
				continue;
			}
		}
		else
		{
			// Glide to a new nearest source instead of jumping.
			const float Alpha = Settings.ActorLoopMoveSmoothTime > 0.0f
				? 1.0f - FMath::Exp(-DeltaSeconds / Settings.ActorLoopMoveSmoothTime) : 1.0f;
			Group.Location = FMath::Lerp(Group.Location, Nearest, Alpha);
			Component->SetWorldLocation(Group.Location);
		}
		const float ExtraGainDb = FMath::Min(Settings.ActorLoopMaxExtraGainDb,
			Settings.ActorLoopGainPerExtraSourceDb * static_cast<float>(Group.Sources.Num() - 1));
		Component->SetVolumeMultiplier(Group.BaseVolume * FMath::Pow(10.0f, ExtraGainDb / 20.0f));
	}
}

void UASMonsterAudioDirector::StopActorLoops()
{
	for (FActorLoopGroup& Group : ActorLoops)
	{
		if (UAudioComponent* Component = Group.Component.Get())
		{
			Component->Stop();
		}
	}
	ActorLoops.Reset();
}

bool UASMonsterAudioDirector::IsBlockedAhead(const ACharacter& Character) const
{
	const UWorld* World = GetWorld();
	const UCapsuleComponent* Capsule = Character.GetCapsuleComponent();
	if (!World || !Capsule)
	{
		return false;
	}
	const FVector Start = Character.GetActorLocation();
	const FVector Forward = Character.GetActorForwardVector().GetSafeNormal2D();
	const float Reach = Capsule->GetScaledCapsuleRadius() + GetDefault<UASMonsterAudioSettings>()->ChargeWallProbeDistance;
	FCollisionQueryParams Query(SCENE_QUERY_STAT(MonsterAudioWallProbe), false, &Character);
	FHitResult Hit;
	return World->LineTraceSingleByObjectType(Hit, Start, Start + Forward * Reach,
		FCollisionObjectQueryParams(ECC_WorldStatic), Query);
}

void UASMonsterAudioDirector::UpdateTrackedActors()
{
	// Steps farther apart than this in one frame are teleports or pool reuse, not walking.
	constexpr float MaxFrameTravel = 1000.0f;
	for (int32 Index = TrackedActors.Num() - 1; Index >= 0; --Index)
	{
		FTrackedActor& Tracked = TrackedActors[Index];
		ACharacter* Character = Tracked.Character.Get();
		const UASMassMonsterAudioProfile* Profile = Tracked.Profile.Get();
		if (!Character || !Profile)
		{
			TrackedActors.RemoveAtSwap(Index, EAllowShrinking::No);
			continue;
		}
		const AASMonsterCharacter* Monster = Cast<AASMonsterCharacter>(Character);
		if (Character->IsHidden() || (Monster && Monster->IsDead()))
		{
			Tracked.bHasLocation = false;
			Tracked.DistanceSinceStep = 0.0f;
			Tracked.LastMontageInstanceId = INDEX_NONE;
			continue;
		}

		const FVector Location = Character->GetActorLocation();
		const float HalfHeight = Character->GetCapsuleComponent()
			? Character->GetCapsuleComponent()->GetScaledCapsuleHalfHeight() : 0.0f;
		const FVector GroundLocation = Location - FVector(0.0, 0.0, HalfHeight);
		const float Travel = Tracked.bHasLocation ? FVector::Dist2D(Location, Tracked.LastLocation) : 0.0f;
		Tracked.LastLocation = Location;
		Tracked.bHasLocation = true;

		const USkeletalMeshComponent* Mesh = Character->GetMesh();
		UAnimInstance* AnimInstance = Mesh ? Mesh->GetAnimInstance() : nullptr;
		const FAnimMontageInstance* MontageInstance = AnimInstance ? AnimInstance->GetActiveMontageInstance() : nullptr;
		const EASMassMonsterAudioEvent* MontageEvent = MontageInstance && MontageInstance->Montage
			? MontageEvents.Find(MontageInstance->Montage) : nullptr;

		// Mapped montages (a charge) carry their own movement sound, so strides stay silent meanwhile.
		if (Profile->FootstepSound && !MontageEvent && Travel < MaxFrameTravel
			&& Character->GetVelocity().Size2D() >= Profile->FootstepMinSpeed)
		{
			Tracked.DistanceSinceStep += Travel;
			if (Tracked.DistanceSinceStep >= Profile->FootstepStrideDistance)
			{
				Tracked.DistanceSinceStep = FMath::Fmod(Tracked.DistanceSinceStep, Profile->FootstepStrideDistance);
				RequestSound(*Profile, EASMassMonsterAudioEvent::Footstep, GroundLocation);
			}
		}
		else
		{
			Tracked.DistanceSinceStep = 0.0f;
		}

		const int32 MontageInstanceId = MontageInstance ? MontageInstance->GetInstanceID() : INDEX_NONE;
		if (MontageInstanceId != Tracked.LastMontageInstanceId)
		{
			Tracked.LastMontageInstanceId = MontageInstanceId;
			EASMassMonsterAudioEvent Event = MontageEvent ? *MontageEvent : EASMassMonsterAudioEvent::Hit;
			if (MontageEvent && Event == EASMassMonsterAudioEvent::ChargeRecovery && Profile->ChargeWallSound
				&& IsBlockedAhead(*Character))
			{
				Event = EASMassMonsterAudioEvent::ChargeWall;
			}
			if (MontageEvent && Profile->GetSound(Event))
			{
				RequestSound(*Profile, Event, GroundLocation);
			}
		}
	}
}

void UASMonsterAudioDirector::Deinitialize()
{
	FWorldDelegates::OnWorldTickEnd.Remove(WorldTickEndHandle);
	if (UWorld* World = GetWorld(); World && ActorSpawnedHandle.IsValid())
	{
		World->RemoveOnActorSpawnedHandler(ActorSpawnedHandle);
	}
	TrackedActors.Reset();
	StopActorLoops();
	StopSwarmBed();
	PendingRequests.Reset();
	DelayedRequests.Reset();
	ScheduledVoices.Reset();
	ActiveVoices.Reset();
	Super::Deinitialize();
}

void UASMonsterAudioDirector::SetSwarmDensity(const float WeightedCount, const FVector Centroid)
{
	check(IsInGameThread());
	TargetBedDensity = ASMonsterAudio::NormalizeSwarmDensity(WeightedCount, GetDefault<UASMonsterAudioSettings>()->FullDensityCount);
	if (TargetBedDensity > 0.0f)
	{
		BedCentroid = Centroid;
	}
}

void UASMonsterAudioDirector::StopSwarmBed()
{
	if (IsValid(BedComponent))
	{
		BedComponent->DestroyComponent();
	}
	BedComponent = nullptr;
	BedDensity = 0.0f;
	TargetBedDensity = 0.0f;
	BedBelowThresholdTime = 0.0f;
}

void UASMonsterAudioDirector::UpdateSwarmBed(UWorld& World, const float DeltaSeconds, const UASMonsterAudioSettings& Settings)
{
	BedDensity = ASMonsterAudio::SmoothSwarmDensity(BedDensity, TargetBedDensity, DeltaSeconds, Settings);
	const bool bPlaying = IsValid(BedComponent) && BedComponent->IsPlaying();
	const ASMonsterAudio::ESwarmBedAction Action = ASMonsterAudio::UpdateSwarmBedPlayback(
		BedDensity, DeltaSeconds, bPlaying, Settings, BedBelowThresholdTime);

	if (!bPlaying)
	{
		if (IsValid(BedComponent))
		{
			BedComponent->DestroyComponent();
		}
		BedComponent = nullptr;
	}
	if (Action == ASMonsterAudio::ESwarmBedAction::Start)
	{
		if (!bBedAssetsLoaded)
		{
			LoadedBedSound = Settings.BedSound.LoadSynchronous();
			LoadedBedAttenuation = Settings.BedAttenuation.LoadSynchronous();
			bBedAssetsLoaded = true;
		}
		if (!LoadedBedSound)
		{
			return;
		}
		FAudioDevice::FCreateComponentParams Params(&World);
		Params.SetLocation(BedCentroid);
		Params.AttenuationSettings = CombatAttenuation ? CombatAttenuation.Get() : LoadedBedAttenuation.Get();
		Params.bPlay = false;
		BedComponent = FAudioDevice::CreateComponent(LoadedBedSound, Params);
		if (BedComponent)
		{
			BedComponent->bAutoDestroy = true;
			if (const UASSoundSubsystem* Audio = World.GetGameInstance()->GetSubsystem<UASSoundSubsystem>())
			{
				BedComponent->SoundClassOverride = Audio->GetEffectsSoundClass();
			}
			BedComponent->SetVolumeMultiplier(FMath::Pow(10.0f, Settings.BedVolumeDb / 20.0f));
			BedComponent->SetFloatParameter(Settings.BedDensityParameterName, BedDensity);
			BedComponent->FadeIn(Settings.BedFadeTime);
		}
		return;
	}
	if (bPlaying)
	{
		BedComponent->SetWorldLocation(BedCentroid);
		BedComponent->SetFloatParameter(Settings.BedDensityParameterName, BedDensity);
		if (Action == ASMonsterAudio::ESwarmBedAction::Stop && BedComponent->GetPlayState() != EAudioComponentPlayState::FadingOut)
		{
			BedComponent->FadeOut(Settings.BedFadeTime, 0.0f);
		}
	}
}

void UASMonsterAudioDirector::RequestSound(const UASMassMonsterAudioProfile& Profile,
	const EASMassMonsterAudioEvent Event, const FVector& Location, const float StartTime)
{
	check(IsInGameThread());
	const UWorld* World = GetWorld();
	if (!World || World->GetNetMode() == NM_DedicatedServer)
	{
		return;
	}
	bool bMuted = false;
	GetDefault<UASMonsterAudioSettings>()->GetProfileEventTrimDb(&Profile, Event, bMuted);
	if (bMuted)
	{
		return;
	}
	PendingRequests.Add({&Profile, Event, Location, StartTime});
}

void UASMonsterAudioDirector::RequestSoundAfter(const UASMassMonsterAudioProfile& Profile,
	const EASMassMonsterAudioEvent Event, const FVector& Location, const float DelaySeconds)
{
	check(IsInGameThread());
	const UWorld* World = GetWorld();
	if (!World || World->GetNetMode() == NM_DedicatedServer)
	{
		return;
	}
	DelayedRequests.Emplace(World->GetTimeSeconds() + FMath::Max(0.0f, DelaySeconds),
		FASMonsterAudioRequest{&Profile, Event, Location, 0.0f});
}

void UASMonsterAudioDirector::RequestMonsterSound(const UObject* WorldContextObject,
	const UASMassMonsterAudioProfile* Profile, const EASMassMonsterAudioEvent Event, const FVector Location)
{
	UWorld* World = GEngine ? GEngine->GetWorldFromContextObject(WorldContextObject, EGetWorldErrorMode::ReturnNull) : nullptr;
	if (Profile && World)
	{
		Profile->PlayEventAtLocation(World, Event, Location);
	}
}

USoundConcurrency* UASMonsterAudioDirector::GetEventConcurrency(const EASMassMonsterAudioEvent Event) const
{
	const int32 Index = EventIndex(Event);
	return EventConcurrency.IsValidIndex(Index) ? EventConcurrency[Index].Get() : nullptr;
}

void UASMonsterAudioDirector::GatherListenerPositions(UWorld& World, TArray<FVector, TInlineAllocator<4>>& OutPositions) const
{
	if (GetDefault<UASMonsterAudioSettings>()->bUsePawnAsListener)
	{
		for (FConstPlayerControllerIterator It = World.GetPlayerControllerIterator(); It; ++It)
		{
			const APlayerController* Controller = It->Get();
			const APawn* Pawn = Controller && Controller->IsLocalController() ? Controller->GetPawn() : nullptr;
			if (Pawn)
			{
				const FVector PawnLocation = Pawn->GetActorLocation();
				OutPositions.Add(ASMonsterAudio::SelectListenerPosition(true, &PawnLocation, PawnLocation));
			}
		}
		if (!OutPositions.IsEmpty())
		{
			return;
		}
	}

	const FAudioDeviceHandle AudioDevice = World.GetAudioDevice();
	if (AudioDevice.IsValid())
	{
		uint32 ListenerWorldId = 0;
		for (int32 Index = 0; AudioDevice->GetListenerWorldID(Index, ListenerWorldId); ++Index)
		{
			FVector Position;
			if (ListenerWorldId == World.GetUniqueID() && AudioDevice->GetListenerPosition(Index, Position, true))
			{
				OutPositions.Add(Position);
			}
		}
	}

	// A local controller can provide a listener before the audio device publishes its first update.
	if (OutPositions.IsEmpty())
	{
		for (FConstPlayerControllerIterator It = World.GetPlayerControllerIterator(); It; ++It)
		{
			const APlayerController* Controller = It->Get();
			if (Controller && Controller->IsLocalController())
			{
				FVector Position, Front, Right;
				if (!Controller->GetAudioListenerAttenuationOverridePosition(Position))
				{
					Controller->GetAudioListenerPosition(Position, Front, Right);
				}
				OutPositions.Add(Position);
			}
		}
	}
}

float UASMonsterAudioDirector::GetLocalCameraZoomAlpha(UWorld& World) const
{
	for (FConstPlayerControllerIterator It = World.GetPlayerControllerIterator(); It; ++It)
	{
		const APlayerController* Controller = It->Get();
		if (Controller && Controller->IsLocalController())
		{
			if (const AASPlayerCameraManager* Camera = Cast<AASPlayerCameraManager>(Controller->PlayerCameraManager))
			{
				return Camera->GetZoomAlpha();
			}
		}
	}
	return 1.0f;
}

void UASMonsterAudioDirector::ApplyCombatAttenuationShape(const UASMonsterAudioSettings& Settings, const float ZoomAlpha)
{
	const ASMonsterAudio::FCombatAttenuationShape Shape = ASMonsterAudio::ComputeCombatAttenuationShape(Settings, ZoomAlpha);
	FSoundAttenuationSettings& Attenuation = CombatAttenuation->Attenuation;
	Attenuation.AttenuationShapeExtents = FVector(Shape.InnerRadius, 0.0, 0.0);
	Attenuation.FalloffDistance = Shape.FalloffDistance;
	Attenuation.dBAttenuationAtMax = Settings.CombatAttenuationDbAtMax;
	CombatAttenuationZoomAlpha = ZoomAlpha;
}

void UASMonsterAudioDirector::UpdateCombatAttenuation(UWorld& World, const UASMonsterAudioSettings& Settings)
{
	if (!CombatAttenuation)
	{
		return;
	}
	const float ZoomAlpha = GetLocalCameraZoomAlpha(World);

	// The asset only affects voices started after this; it is cheap, so it tracks every zoom step.
	if (!FMath::IsNearlyEqual(ZoomAlpha, CombatAttenuationZoomAlpha, 0.001f))
	{
		ApplyCombatAttenuationShape(Settings, ZoomAlpha);
	}

	// Playing voices keep the settings they started with, so long ones are updated explicitly.
	if (ASMonsterAudio::ShouldRefreshLongVoiceAttenuation(ZoomAlpha, PreviousFrameZoomAlpha,
		LongVoiceAttenuationZoomAlpha, Settings.CombatAttenuationRefreshZoomDelta))
	{
		const FSoundAttenuationSettings& Attenuation = CombatAttenuation->Attenuation;
		if (IsValid(BedComponent) && BedComponent->IsPlaying())
		{
			BedComponent->AdjustAttenuation(Attenuation);
		}
		for (const FActorLoopGroup& Group : ActorLoops)
		{
			UAudioComponent* Component = Group.Component.Get();
			if (Component && Component->IsPlaying() && Settings.GetRule(Group.Event).bUseCombatAttenuation)
			{
				Component->AdjustAttenuation(Attenuation);
			}
		}
		LongVoiceAttenuationZoomAlpha = ZoomAlpha;
	}
	PreviousFrameZoomAlpha = ZoomAlpha;
}

void UASMonsterAudioDirector::RefreshBudget(const UASMonsterAudioSettings& Settings)
{
	ActiveVoices.RemoveAllSwap([](const FActiveVoice& Voice)
	{
		return !Voice.Component.IsValid() || !Voice.Component->IsPlaying();
	});
	Budget.ResetActive();
	for (const FActiveVoice& Voice : ActiveVoices)
	{
		CountActiveVoice(Budget, Voice.Event, Voice.Tier, Settings.GetRule(Voice.Event));
	}
	for (const FScheduledVoice& Voice : ScheduledVoices)
	{
		if (const UASMassMonsterAudioProfile* Profile = Voice.Profile.Get())
		{
			CountActiveVoice(Budget, Voice.Plan.Event, Profile->Tier, Settings.GetRule(Voice.Plan.Event));
		}
	}
}

USoundBase* UASMonsterAudioDirector::GetPlaybackSound(const UASMassMonsterAudioProfile& Profile,
	const EASMassMonsterAudioEvent Event)
{
	USoundBase* Sound = Profile.GetSound(Event);
	USoundWave* Wave = Cast<USoundWave>(Sound);
	if (!Wave || !Profile.Submix || Sound->GetSoundSubmix() == Profile.Submix)
	{
		return Sound;
	}
	for (USoundCue* Cue : RoutedCues)
	{
		if (Cue->GetSoundSubmix() == Profile.Submix && CastChecked<USoundNodeWavePlayer>(Cue->FirstNode)->GetSoundWave() == Wave)
		{
			return Cue;
		}
	}

	// A cue's base submix overrides its wave's route without changing the shared source asset.
	USoundCue* Cue = NewObject<USoundCue>(this);
	USoundNodeWavePlayer* Player = NewObject<USoundNodeWavePlayer>(Cue);
	Player->SetSoundWave(Wave);
	Player->bLooping = Wave->bLooping;
	Cue->FirstNode = Player;
	Cue->Duration = Wave->bLooping ? INDEFINITELY_LOOPING_DURATION : Wave->GetDuration();
	Cue->VolumeMultiplier = 1.0f;
	Cue->SoundSubmixObject = Profile.Submix;
	RoutedCues.Add(Cue);
	return Cue;
}

bool UASMonsterAudioDirector::StartVoice(UWorld& World, const FASMonsterAudioPlan& Plan, const float Volume,
	const float Pitch)
{
	UGameInstance* GameInstance = World.GetGameInstance();
	UASSoundSubsystem* Audio = GameInstance ? GameInstance->GetSubsystem<UASSoundSubsystem>() : nullptr;
	if (!Audio || !Plan.Profile)
	{
		return false;
	}
	USoundConcurrency* Concurrency = GetEventConcurrency(Plan.Event);
	if (!Concurrency)
	{
		Concurrency = Plan.Profile->GetConcurrency(Plan.Event);
	}
	const FASMonsterAudioEventRule& Rule = GetDefault<UASMonsterAudioSettings>()->GetRule(Plan.Event);
	USoundAttenuation* Attenuation = Rule.bUseCombatAttenuation && CombatAttenuation
		? CombatAttenuation.Get() : Plan.Profile->GetAttenuation(Plan.Event);
	UAudioComponent* Component = Audio->PlayWorldSound(GetPlaybackSound(*Plan.Profile, Plan.Event), Plan.Location, Volume,
		Pitch, Attenuation, Concurrency, FRotator::ZeroRotator, Plan.StartTime);
	if (Component)
	{
		ActiveVoices.Add({Component, Plan.Event, Plan.Profile->Tier});
		if (GMonsterAudioDebug > 1)
		{
			UE_LOG(LogASMonsterAudio, Display, TEXT("%s net %d started %s (%s) at clip offset %.3f"), *World.GetName(),
				static_cast<int32>(World.GetNetMode()), *UEnum::GetValueAsString(Plan.Event),
				*GetNameSafe(Plan.Profile->GetSound(Plan.Event)), Plan.StartTime);
		}
	}
	return Component != nullptr;
}

void UASMonsterAudioDirector::Flush(UWorld* World, ELevelTick, const float DeltaSeconds)
{
	if (World != GetWorld() || World->GetNetMode() == NM_DedicatedServer)
	{
		return;
	}
	const UGameInstance* GameInstance = World->GetGameInstance();
	if (World->bIsTearingDown || !World->bAllowAudioPlayback || !GameInstance || GameInstance->GetWorld() != World)
	{
		PendingRequests.Reset();
		DelayedRequests.Reset();
		ScheduledVoices.Reset();
		StopSwarmBed();
		StopActorLoops();
		return;
	}

	const UASMonsterAudioSettings& Settings = *GetDefault<UASMonsterAudioSettings>();
	UpdateCombatAttenuation(*World, Settings);
	UpdateSwarmBed(*World, DeltaSeconds, Settings);
	UpdateActorLoops(*World, DeltaSeconds, Settings);
	const double Now = World->GetTimeSeconds();
	int32 Started = 0;

	// Start delayed voices whose time has come before counting the budget for new requests.
	for (int32 Index = ScheduledVoices.Num() - 1; Index >= 0; --Index)
	{
		FScheduledVoice& Voice = ScheduledVoices[Index];
		if (Voice.PlayTime > Now)
		{
			continue;
		}
		Voice.Plan.Profile = Voice.Profile.Get();
		if (Voice.Plan.Profile && StartVoice(*World, Voice.Plan, Voice.Volume, Voice.Pitch))
		{
			++Started;
		}
		ScheduledVoices.RemoveAtSwap(Index, EAllowShrinking::No);
	}

	RefreshBudget(Settings);
	UpdateTrackedActors();

	for (int32 Index = DelayedRequests.Num() - 1; Index >= 0; --Index)
	{
		if (DelayedRequests[Index].Key <= Now)
		{
			const FASMonsterAudioRequest& Delayed = DelayedRequests[Index].Value;
			if (const UASMassMonsterAudioProfile* Profile = Delayed.Profile.Get())
			{
				RequestSound(*Profile, Delayed.Event, Delayed.Location, Delayed.StartTime);
			}
			DelayedRequests.RemoveAtSwap(Index, EAllowShrinking::No);
		}
	}

	FASMonsterAudioFrameStats Stats;
	if (!PendingRequests.IsEmpty())
	{
		TArray<FVector, TInlineAllocator<4>> Listeners;
		GatherListenerPositions(*World, Listeners);
		const TArray<FASMonsterAudioPlan> Plans = ASMonsterAudio::SelectPlans(PendingRequests, Listeners, Settings,
			Budget, Now, &Stats);
		PendingRequests.Reset();

		for (const FASMonsterAudioPlan& Plan : Plans)
		{
			const FASMonsterAudioEventRule& Rule = Settings.GetRule(Plan.Event);
			bool bUnusedMuted = false;
			const float VolumeDb = Plan.Profile->GetVolumeDb(Plan.Event) + Rule.VolumeDb + Plan.MergeGainDb + Plan.StackGainDb
				+ Settings.GetProfileEventTrimDb(Plan.Profile, Plan.Event, bUnusedMuted)
				+ FMath::FRandRange(-Settings.VolumeRandomDb, Settings.VolumeRandomDb);
			const float Volume = FMath::Pow(10.0f, VolumeDb / 20.0f);
			const float Pitch = Rule.bAllowPitchVariation
				? 1.0f + FMath::FRandRange(-Settings.PitchRandomRange, Settings.PitchRandomRange) : 1.0f;
			const float Delay = Rule.bAllowStartJitter ? FMath::FRandRange(0.0f, Settings.StartJitterMax) : 0.0f;
			if (Delay <= UE_KINDA_SMALL_NUMBER)
			{
				if (StartVoice(*World, Plan, Volume, Pitch))
				{
					++Started;
				}
				continue;
			}
			FScheduledVoice& Scheduled = ScheduledVoices.AddDefaulted_GetRef();
			Scheduled.Plan = Plan;
			Scheduled.Profile = Plan.Profile;
			Scheduled.Volume = Volume;
			Scheduled.Pitch = Pitch;
			Scheduled.PlayTime = Now + Delay;
		}
	}

	if (GMonsterAudioDebug && GEngine)
	{
		const bool bBedPlaying = IsValid(BedComponent) && BedComponent->IsPlaying();
		const FString Message = FString::Printf(
			TEXT("MonsterAudio  req %d  culled %d  merged %d  rejected %d  played %d  active %d (+%d scheduled)  bed density %.3f  bed playing %d"),
			Stats.Requests, Stats.Culled, Stats.Merged, Stats.Rejected, Started, ActiveVoices.Num(), ScheduledVoices.Num(),
			BedDensity, bBedPlaying);
		GEngine->AddOnScreenDebugMessage(static_cast<uint64>(GetUniqueID()), 0.5f, FColor::Cyan, Message);
		if (Stats.Requests || Started || ActiveVoices.Num() != LastDebugActive || ScheduledVoices.Num() != LastDebugScheduled
			|| !FMath::IsNearlyEqual(BedDensity, LastDebugBedDensity) || bBedPlaying != bLastDebugBedPlaying)
		{
			UE_LOG(LogASMonsterAudio, Display, TEXT("%s net %d %s"), *World->GetName(), static_cast<int32>(World->GetNetMode()), *Message);
			LastDebugActive = ActiveVoices.Num();
			LastDebugScheduled = ScheduledVoices.Num();
			LastDebugBedDensity = BedDensity;
			bLastDebugBedPlaying = bBedPlaying;
		}
	}
}
