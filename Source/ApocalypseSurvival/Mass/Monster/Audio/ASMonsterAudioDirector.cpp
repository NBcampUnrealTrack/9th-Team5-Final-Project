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
#include "GameFramework/Controller.h"
#include "GameFramework/CharacterMovementComponent.h"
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

USoundBase* ASMonsterAudio::GetRequestSound(const UASMassMonsterAudioProfile& Profile,
	const EASMassMonsterAudioEvent Event, const FGameplayTag& Tag, const int32 Take)
{
	if (IsPatternEvent(Event))
	{
		const FASMonsterTagSound* Entry = Profile.FindTagSound(Tag);
		return Entry ? Entry->GetTake(Take) : nullptr;
	}
	return Profile.GetSound(Event);
}

int32 ASMonsterAudio::PickTake(const int32 TakeCount, const int32 LastTake, const float Random01)
{
	if (TakeCount <= 1)
	{
		return 0;
	}
	const float Random = FMath::Clamp(Random01, 0.0f, 0.9999f);
	if (LastTake < 0 || LastTake >= TakeCount)
	{
		return FMath::Min(FMath::FloorToInt(Random * TakeCount), TakeCount - 1);
	}
	// Choose among the others, then step over the last take.
	const int32 Other = FMath::Min(FMath::FloorToInt(Random * (TakeCount - 1)), TakeCount - 2);
	return Other >= LastTake ? Other + 1 : Other;
}

void ASMonsterAudio::ResolveEndAlignedTiming(const float Duration, const float SecondsUntilEnd, float& OutDelay,
	float& OutStartTime)
{
	const float Remaining = FMath::Max(0.0f, SecondsUntilEnd);
	OutDelay = FMath::Max(0.0f, Remaining - Duration);
	OutStartTime = FMath::Max(0.0f, Duration - Remaining);
}

float ASMonsterAudio::GetIndexPitch(const float PitchStepPerIndex, const int32 Index)
{
	return FMath::Clamp(1.0f - PitchStepPerIndex * static_cast<float>(FMath::Max(0, Index)), 0.5f, 2.0f);
}

bool ASMonsterAudio::IsCueIntervalElapsed(const double LastTime, const double Now, const float MinInterval)
{
	return MinInterval <= 0.0f || Now - LastTime >= MinInterval;
}

float ASMonsterAudio::PrimeFirstStride(const float Accumulated, const float Stride, const float FirstStepFraction)
{
	return FMath::Max(Accumulated, Stride * (1.0f - FMath::Clamp(FirstStepFraction, 0.0f, 1.0f)));
}

bool ASMonsterAudio::AdvanceStride(float& Accumulated, const float Travel, const float Stride)
{
	if (Stride <= 0.0f)
	{
		return false;
	}
	Accumulated += FMath::Max(0.0f, Travel);
	if (Accumulated < Stride)
	{
		return false;
	}
	// One step per frame at most; a long frame does not burst several steps at once.
	Accumulated = FMath::Fmod(Accumulated, Stride);
	return true;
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

bool ASMonsterAudio::IsOwnBodyTag(const FGameplayTag& Tag)
{
	return Tag == ASMonsterAudioTags::Body_Hit.GetTag() || Tag == ASMonsterAudioTags::Body_HurtVoice.GetTag()
		|| Tag == ASMonsterAudioTags::Body_Death.GetTag() || Tag == ASMonsterAudioTags::Body_Footstep.GetTag();
}

EASMonsterProfileLookup ASMonsterAudio::GetTagLookup(const FGameplayTag& Tag)
{
	return IsOwnBodyTag(Tag) ? EASMonsterProfileLookup::Self : EASMonsterProfileLookup::OwnersAndInstigator;
}

const AActor* ASMonsterAudio::FindProfileActor(const AActor* Actor, const TFunctionRef<bool(const AActor*)> IsBound,
	const EASMonsterProfileLookup Lookup)
{
	constexpr int32 MaxOwnerDepth = 8;
	int32 Depth = 0;
	for (const AActor* Current = Actor; Current && Depth < MaxOwnerDepth; Current = Current->GetOwner(), ++Depth)
	{
		if (IsBound(Current))
		{
			return Current;
		}
		if (Lookup == EASMonsterProfileLookup::Self)
		{
			return nullptr;
		}
		if (Lookup == EASMonsterProfileLookup::Owners)
		{
			continue;
		}
		const APawn* Instigator = Current->GetInstigator();
		if (Instigator && Instigator != Current && IsBound(Instigator))
		{
			return Instigator;
		}
		const AController* Controller = Cast<AController>(Current);
		const APawn* Pawn = Controller ? Controller->GetPawn() : nullptr;
		if (Pawn && IsBound(Pawn))
		{
			return Pawn;
		}
	}
	return nullptr;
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
		if (!Profile || (Request.MassCastOwner.IsSet() && Now >= Request.MassCastEndTime)
			|| !GetRequestSound(*Profile, Request.Event, Request.Tag, Request.Take))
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

		if (Profile->Tier == EASMonsterAudioTier::Swarm && Rule.bAllowMerge && !Request.MassCastOwner.IsSet())
		{
			FGroup* Existing = Groups.FindByPredicate([&](const FGroup& Group)
			{
				return Group.Plan.Profile == Profile && Group.Plan.Event == Request.Event && Group.Plan.Tag == Request.Tag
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
		Group.Plan.Tag = Request.Tag;
		Group.Plan.Index = Request.Index;
		Group.Plan.Source = Request.Source;
		Group.Plan.Take = Request.Take;
		Group.Plan.MassCastOwner = Request.MassCastOwner;
		Group.Plan.MassCastEndTime = Request.MassCastEndTime;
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

		const bool bPerTag = IsPatternEvent(Plan.Event) && Plan.Tag.IsValid();
		const double* LastTagStart = bPerTag ? State.LastTagStartTime[Tier].Find(Plan.Tag) : nullptr;
		const double LastStart = bPerTag
			? (LastTagStart ? *LastTagStart : -TNumericLimits<double>::Max())
			: State.LastStartTime[Tier][Event];
		const bool bTooSoon = Now - LastStart < Rule.MinInterval;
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
		if (bPerTag)
		{
			State.LastTagStartTime[Tier].Add(Plan.Tag, Now);
		}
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

const UASMassMonsterAudioProfile* UASMonsterAudioDirector::FindActorProfile(const AActor* Actor,
	const EASMonsterProfileLookup Lookup) const
{
	auto FindBoundIndex = [this](const AActor* Candidate) -> int32
	{
		for (int32 Index = 0; Index < BoundActorClasses.Num(); ++Index)
		{
			if (Candidate->IsA(BoundActorClasses[Index]))
			{
				return Index;
			}
		}
		return INDEX_NONE;
	};
	const AActor* Bound = ASMonsterAudio::FindProfileActor(Actor,
		[&FindBoundIndex](const AActor* Candidate) { return FindBoundIndex(Candidate) != INDEX_NONE; }, Lookup);
	return Bound ? BoundActorProfiles[FindBoundIndex(Bound)] : nullptr;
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
	const UASMassMonsterAudioProfile* Profile = Director ? Director->FindActorProfile(Actor, EASMonsterProfileLookup::Owners) : nullptr;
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
	const UASMassMonsterAudioProfile* Profile = Director ? Director->FindActorProfile(Actor, EASMonsterProfileLookup::Owners) : nullptr;
	const USoundBase* Sound = Profile ? Profile->GetSound(Event) : nullptr;
	if (!Sound)
	{
		return;
	}
	float Delay = 0.0f;
	float StartTime = 0.0f;
	ASMonsterAudio::ResolveEndAlignedTiming(Sound->GetDuration(), SecondsUntilEnd, Delay, StartTime);
	if (Delay > 0.0f)
	{
		Director->RequestSoundAfter(*Profile, Event, Location, Delay);
	}
	else
	{
		Director->RequestSound(*Profile, Event, Location, StartTime);
	}
}

void UASMonsterAudioDirector::PlayActorCue(const AActor* Actor, const FGameplayTag& Tag, const FVector& Location,
	const float Magnitude, const int32 Index)
{
	UWorld* World = Actor ? Actor->GetWorld() : nullptr;
	if (!World || World->GetNetMode() == NM_DedicatedServer)
	{
		return;
	}
	UASMonsterAudioDirector* Director = World->GetSubsystem<UASMonsterAudioDirector>();
	const UASMassMonsterAudioProfile* Profile = Director
		? Director->FindActorProfile(Actor, ASMonsterAudio::GetTagLookup(Tag)) : nullptr;
	const FASMonsterTagSound* Entry = Profile ? Profile->FindTagSound(Tag) : nullptr;
	if (!Entry || Entry->Layer == EASMonsterAudioLayer::Sustain)
	{
		return;
	}
	if (Entry->bSkipWhileVoicePlaying && Director->IsVoicePlaying(*Profile))
	{
		return;
	}
	// Counted from the last real start, not the last request: a cue sent outside the world tick starts a frame
	// later, and a request the budget rejects should not silence the next one.
	const double* LastStart = Entry->MinInterval > 0.0f
		? Director->LastActorCueTimes.Find(TPair<FObjectKey, FGameplayTag>(FObjectKey(Actor), Tag)) : nullptr;
	if (LastStart && !ASMonsterAudio::IsCueIntervalElapsed(*LastStart, World->GetTimeSeconds(), Entry->MinInterval))
	{
		return;
	}
	FASMonsterAudioRequest Request{Profile, ASMonsterAudio::GetLayerEvent(Entry->Layer), Location, 0.0f};
	Request.Tag = Tag;
	Request.Index = Index;
	Request.Source = FObjectKey(Actor);
	if (Entry->GetTakeCount() > 1)
	{
		const int32* LastTake = Director->LastActorCueTakes.Find(TPair<FObjectKey, FGameplayTag>(Request.Source, Tag));
		Request.Take = ASMonsterAudio::PickTake(Entry->GetTakeCount(), LastTake ? *LastTake : INDEX_NONE, FMath::FRand());
	}
	float Delay = 0.0f;
	if (Entry->bEndAtMagnitude)
	{
		ASMonsterAudio::ResolveEndAlignedTiming(Entry->GetTake(Request.Take)->GetDuration(), Magnitude, Delay,
			Request.StartTime);
	}
	if (Delay > 0.0f)
	{
		Director->DelayedRequests.Emplace(World->GetTimeSeconds() + Delay, Request);
	}
	else
	{
		Director->AddRequest(Request);
	}
}

void UASMonsterAudioDirector::StartActorCueLoop(AActor* Actor, const FGameplayTag& Tag)
{
	UWorld* World = Actor ? Actor->GetWorld() : nullptr;
	if (!World || World->GetNetMode() == NM_DedicatedServer)
	{
		return;
	}
	UASMonsterAudioDirector* Director = World->GetSubsystem<UASMonsterAudioDirector>();
	const UASMassMonsterAudioProfile* Profile = Director ? Director->FindActorProfile(Actor) : nullptr;
	const FASMonsterTagSound* Entry = Profile ? Profile->FindTagSound(Tag) : nullptr;
	if (Entry && Entry->Layer == EASMonsterAudioLayer::Sustain)
	{
		Director->FindOrAddLoopGroup(*Profile, EASMassMonsterAudioEvent::PatternSustain, Tag).Sources.AddUnique(Actor);
	}
}

void UASMonsterAudioDirector::StopActorCueLoop(AActor* Actor, const FGameplayTag& Tag)
{
	UWorld* World = Actor ? Actor->GetWorld() : nullptr;
	UASMonsterAudioDirector* Director = World ? World->GetSubsystem<UASMonsterAudioDirector>() : nullptr;
	if (!Director)
	{
		return;
	}
	for (FActorLoopGroup& Group : Director->ActorLoops)
	{
		if (Group.Tag == Tag)
		{
			Group.Sources.Remove(Actor);
		}
	}
}

void UASMonsterAudioDirector::HandleActorCue(AActor* Actor, const FGameplayTag& Tag, const EASMonsterAudioCueKind Kind,
	const FVector& Location, const float Magnitude, const int32 Index)
{
	switch (Kind)
	{
	case EASMonsterAudioCueKind::Play: PlayActorCue(Actor, Tag, Location, Magnitude, Index); break;
	case EASMonsterAudioCueKind::LoopStart: StartActorCueLoop(Actor, Tag); break;
	case EASMonsterAudioCueKind::LoopStop: StopActorCueLoop(Actor, Tag); break;
	}
}

void UASMonsterAudioDirector::CancelPendingActorCues(const AActor* Actor)
{
	UWorld* World = Actor ? Actor->GetWorld() : nullptr;
	UASMonsterAudioDirector* Director = World ? World->GetSubsystem<UASMonsterAudioDirector>() : nullptr;
	if (!Director)
	{
		return;
	}
	const FObjectKey Source(Actor);
	Director->DelayedRequests.RemoveAllSwap([&Source](const TPair<double, FASMonsterAudioRequest>& Delayed)
	{
		return Delayed.Value.Source == Source;
	});
	Director->ScheduledVoices.RemoveAllSwap([&Source](const FScheduledVoice& Voice)
	{
		return Voice.Plan.Source == Source;
	});
}

bool UASMonsterAudioDirector::HasActorCue(const AActor* Actor, const FGameplayTag& Tag)
{
	const UWorld* World = Actor ? Actor->GetWorld() : nullptr;
	const UASMonsterAudioDirector* Director = World ? World->GetSubsystem<UASMonsterAudioDirector>() : nullptr;
	const UASMassMonsterAudioProfile* Profile = Director
		? Director->FindActorProfile(Actor, ASMonsterAudio::GetTagLookup(Tag)) : nullptr;
	return Profile && Profile->FindTagSound(Tag);
}

UASMonsterAudioDirector::FActorLoopGroup& UASMonsterAudioDirector::FindOrAddLoopGroup(
	const UASMassMonsterAudioProfile& Profile, const EASMassMonsterAudioEvent Event, const FGameplayTag& Tag)
{
	FActorLoopGroup* Group = ActorLoops.FindByPredicate([&Profile, Event, &Tag](const FActorLoopGroup& Candidate)
	{
		return Candidate.Profile == &Profile && Candidate.Event == Event && Candidate.Tag == Tag;
	});
	if (!Group)
	{
		Group = &ActorLoops.AddDefaulted_GetRef();
		Group->Profile = &Profile;
		Group->Event = Event;
		Group->Tag = Tag;
	}
	return *Group;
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
	Director->FindOrAddLoopGroup(*Profile, Event, FGameplayTag()).Sources.AddUnique(Actor);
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
	const EASMassMonsterAudioEvent Event, const FGameplayTag& Tag, const FVector& Location, float& OutBaseVolume)
{
	UGameInstance* GameInstance = World.GetGameInstance();
	UASSoundSubsystem* Audio = GameInstance ? GameInstance->GetSubsystem<UASSoundSubsystem>() : nullptr;
	USoundBase* Sound = ASMonsterAudio::GetRequestSound(Profile, Event, Tag);
	if (!Audio || !Sound)
	{
		return nullptr;
	}
	const UASMonsterAudioSettings& Settings = *GetDefault<UASMonsterAudioSettings>();
	const FASMonsterAudioEventRule& Rule = Settings.GetRule(Event);
	const FASMonsterTagSound* Entry = Profile.FindTagSound(Tag);
	bool bMuted = false;
	const float VolumeDb = Profile.GetVolumeDb(Event) + (Entry ? Entry->VolumeDb : 0.0f) + Rule.VolumeDb
		+ Settings.GetProfileEventTrimDb(&Profile, Event, bMuted);
	if (bMuted)
	{
		return nullptr;
	}
	OutBaseVolume = FMath::Pow(10.0f, VolumeDb / 20.0f);
	USoundAttenuation* Attenuation = Rule.bUseCombatAttenuation && CombatAttenuation
		? CombatAttenuation.Get() : Profile.GetAttenuation(Event);
	return Audio->PlayWorldSound(GetRoutedSound(Profile, Sound), Location, OutBaseVolume, 1.0f, Attenuation,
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
				const FASMonsterTagSound* Entry = Profile ? Profile->FindTagSound(Group.Tag) : nullptr;
				const float DefaultFadeTime = Group.Tag.IsValid() ? Settings.PatternSustainFadeTime : Settings.ActorLoopFadeTime;
				Component->FadeOut(Entry && Entry->LoopFadeTime >= 0.0f ? Entry->LoopFadeTime : DefaultFadeTime, 0.0f);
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
			Component = StartLoopVoice(World, *Profile, Group.Event, Group.Tag, Nearest, Group.BaseVolume);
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

UE_DEFINE_GAMEPLAY_TAG_STATIC(ZombieMovementCueTag, "MonsterAudio.Zombie.Move");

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
			Tracked.NextMovementCueTime = 0.0;
			Tracked.DistanceSinceStep = 0.0f;
			Tracked.DistanceSinceChargeStep = 0.0f;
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
		// Off the ground (hanging from the ceiling, falling) there is nothing to step on.
		const UCharacterMovementComponent* Movement = Character->GetCharacterMovement();
		const bool bOnGround = !Movement || Movement->IsMovingOnGround();
		if (Profile->MovementInterval.X > 0.0 && bOnGround && !MontageInstance
			&& Character->GetVelocity().Size2D() >= Profile->FootstepMinSpeed)
		{
			const double Now = Character->GetWorld()->GetTimeSeconds();
			if (Now >= Tracked.NextMovementCueTime)
			{
				if (Tracked.NextMovementCueTime > 0.0)
				{
					PlayActorCue(Character, ZombieMovementCueTag, Location);
				}
				Tracked.NextMovementCueTime = Now + FMath::FRandRange(Profile->MovementInterval.X,
					FMath::Max(Profile->MovementInterval.X, Profile->MovementInterval.Y));
			}
		}
		if (Profile->FootstepSound && !MontageEvent && bOnGround && Travel < MaxFrameTravel
			&& Character->GetVelocity().Size2D() >= Profile->FootstepMinSpeed)
		{
			if (ASMonsterAudio::AdvanceStride(Tracked.DistanceSinceStep, Travel, Profile->FootstepStrideDistance))
			{
				RequestSound(*Profile, EASMassMonsterAudioEvent::Footstep, GroundLocation);
			}
		}
		else
		{
			// Short repositioning moves are common, so a walk starts with a step instead of a full silent stride.
			Tracked.DistanceSinceStep = ASMonsterAudio::PrimeFirstStride(Tracked.DistanceSinceStep,
				Profile->FootstepStrideDistance, GetDefault<UASMonsterAudioSettings>()->FootstepFirstStepFraction);
		}

		// Long charges: steps follow the real travel, so the run lasts exactly as long as the movement.
		if (Profile->ChargeStepSound && MontageEvent && *MontageEvent == EASMassMonsterAudioEvent::ChargeLaunch
			&& Travel < MaxFrameTravel)
		{
			if (ASMonsterAudio::AdvanceStride(Tracked.DistanceSinceChargeStep, Travel, Profile->ChargeStepDistance))
			{
				RequestSound(*Profile, EASMassMonsterAudioEvent::ChargeStep, GroundLocation);
			}
		}
		else
		{
			Tracked.DistanceSinceChargeStep = 0.0f;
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
	LastVoices.Reset();
	LastActorCueTimes.Reset();
	LastActorCueTakes.Reset();
	StopActorLoops();
	StopSwarmBeds();
	PendingRequests.Reset();
	DelayedRequests.Reset();
	ScheduledVoices.Reset();
	if (UWorld* World = GetWorld())
	{
		for (FActiveVoice& Voice : ActiveVoices)
		{
			if (Voice.MassCastOwner.IsSet())
			{
				StopMassCastVoice(*World, Voice, false);
			}
		}
	}
	ActiveVoices.Reset();
	Super::Deinitialize();
}

void UASMonsterAudioDirector::SetSwarmDensity(const float WeightedCount, const FVector Centroid)
{
	SetSwarmDensity(EASMonsterSwarmBed::Default, WeightedCount, Centroid);
}

void UASMonsterAudioDirector::SetSwarmDensity(const EASMonsterSwarmBed BedType, const float WeightedCount,
	const FVector Centroid)
{
	check(IsInGameThread());
	if (BedType == EASMonsterSwarmBed::None)
	{
		return;
	}
	FASMonsterSwarmBedState& Bed = BedType == EASMonsterSwarmBed::Zombie ? ZombieBed : DefaultBed;
	Bed.TargetDensity = ASMonsterAudio::NormalizeSwarmDensity(WeightedCount, GetDefault<UASMonsterAudioSettings>()->FullDensityCount);
	if (Bed.TargetDensity > 0.0f)
	{
		Bed.Centroid = Centroid;
	}
}

void UASMonsterAudioDirector::StopSwarmBeds()
{
	for (FASMonsterSwarmBedState* Bed : {&DefaultBed, &ZombieBed})
	{
		if (IsValid(Bed->Component))
		{
			Bed->Component->DestroyComponent();
		}
		Bed->Component = nullptr;
		Bed->Density = 0.0f;
		Bed->TargetDensity = 0.0f;
		Bed->BelowThresholdTime = 0.0f;
	}
}

void UASMonsterAudioDirector::UpdateSwarmBed(UWorld& World, const float DeltaSeconds,
	const UASMonsterAudioSettings& Settings, FASMonsterSwarmBedState& Bed, const TSoftObjectPtr<USoundBase>& Sound)
{
	Bed.Density = ASMonsterAudio::SmoothSwarmDensity(Bed.Density, Bed.TargetDensity, DeltaSeconds, Settings);
	const bool bPlaying = IsValid(Bed.Component) && Bed.Component->IsPlaying();
	const ASMonsterAudio::ESwarmBedAction Action = ASMonsterAudio::UpdateSwarmBedPlayback(
		Bed.Density, DeltaSeconds, bPlaying, Settings, Bed.BelowThresholdTime);

	if (!bPlaying)
	{
		if (IsValid(Bed.Component))
		{
			Bed.Component->DestroyComponent();
		}
		Bed.Component = nullptr;
	}
	if (Action == ASMonsterAudio::ESwarmBedAction::Start)
	{
		USoundBase* LoadedSound = Sound.Get();
		if (!LoadedSound)
		{
			return;
		}
		FAudioDevice::FCreateComponentParams Params(&World);
		Params.SetLocation(Bed.Centroid);
		Params.AttenuationSettings = CombatAttenuation ? CombatAttenuation.Get() : Settings.BedAttenuation.Get();
		Params.bPlay = false;
		Bed.Component = FAudioDevice::CreateComponent(LoadedSound, Params);
		if (Bed.Component)
		{
			Bed.Component->bAutoDestroy = true;
			if (const UASSoundSubsystem* Audio = World.GetGameInstance()->GetSubsystem<UASSoundSubsystem>())
			{
				Bed.Component->SoundClassOverride = Audio->GetEffectsSoundClass();
			}
			Bed.Component->SetVolumeMultiplier(FMath::Pow(10.0f, Settings.BedVolumeDb / 20.0f));
			Bed.Component->SetFloatParameter(Settings.BedDensityParameterName, Bed.Density);
			Bed.Component->FadeIn(Settings.BedFadeTime);
		}
		return;
	}
	if (bPlaying)
	{
		Bed.Component->SetWorldLocation(Bed.Centroid);
		Bed.Component->SetFloatParameter(Settings.BedDensityParameterName, Bed.Density);
		if (Action == ASMonsterAudio::ESwarmBedAction::Stop && Bed.Component->GetPlayState() != EAudioComponentPlayState::FadingOut)
		{
			Bed.Component->FadeOut(Settings.BedFadeTime, 0.0f);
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
	AddRequest({&Profile, Event, Location, StartTime});
}

void UASMonsterAudioDirector::AddRequest(const FASMonsterAudioRequest& Request)
{
	check(IsInGameThread());
	const UWorld* World = GetWorld();
	const UASMassMonsterAudioProfile* Profile = Request.Profile.Get();
	if (!World || World->GetNetMode() == NM_DedicatedServer || !Profile)
	{
		return;
	}
	bool bMuted = false;
	GetDefault<UASMonsterAudioSettings>()->GetProfileEventTrimDb(Profile, Request.Event, bMuted);
	if (bMuted)
	{
		return;
	}
	PendingRequests.Add(Request);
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

void UASMonsterAudioDirector::StartMassCastLoop(const UASMassMonsterAudioProfile& Profile,
	const FMassEntityHandle Owner, const FVector& Location, const double RemainingSeconds)
{
	check(IsInGameThread());
	const UWorld* World = GetWorld();
	if (!World || World->GetNetMode() == NM_DedicatedServer || !Owner.IsSet() || RemainingSeconds <= 0.0
		|| !Profile.CastLoopSound)
	{
		return;
	}
	StopMassCastLoop(Owner, false);
	FASMonsterAudioRequest Request{&Profile, EASMassMonsterAudioEvent::CastLoop, Location};
	Request.MassCastOwner = Owner;
	Request.MassCastEndTime = World->GetTimeSeconds() + RemainingSeconds;
	AddRequest(Request);
}

void UASMonsterAudioDirector::StopMassCastLoop(const FMassEntityHandle Owner, const bool bCancelled)
{
	check(IsInGameThread());
	UWorld* World = GetWorld();
	if (!World || !Owner.IsSet())
	{
		return;
	}
	PendingRequests.RemoveAllSwap([Owner](const FASMonsterAudioRequest& Request)
	{
		return Request.MassCastOwner == Owner;
	});
	ScheduledVoices.RemoveAllSwap([Owner](const FScheduledVoice& Voice)
	{
		return Voice.Plan.MassCastOwner == Owner;
	});
	for (FActiveVoice& Voice : ActiveVoices)
	{
		if (Voice.MassCastOwner == Owner)
		{
			StopMassCastVoice(*World, Voice, bCancelled);
		}
	}
}

void UASMonsterAudioDirector::StopMassCastVoice(UWorld& World, FActiveVoice& Voice, const bool bCancelled)
{
	Voice.MassCastOwner.Reset();
	Voice.MassCastEndTime = 0.0;
	if (UAudioComponent* Component = Voice.Component.Get(); Component && Component->IsPlaying())
	{
		const float FadeTime = bCancelled ? GetDefault<UASMonsterAudioSettings>()->CastCancelFadeTime : 0.0f;
		if (FadeTime > 0.0f)
		{
			Component->FadeOut(FadeTime, 0.0f);
		}
		else
		{
			Component->Stop();
		}
		if (GMonsterAudioDebug > 1)
		{
			UE_LOG(LogASMonsterAudio, Display, TEXT("%s net %d cast loop %s fade %.3f game time %.3f"),
				*World.GetName(), static_cast<int32>(World.GetNetMode()), bCancelled ? TEXT("cancelled") : TEXT("stopped"),
				FadeTime, World.GetTimeSeconds());
		}
	}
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
		for (const FASMonsterSwarmBedState* Bed : {&DefaultBed, &ZombieBed})
		{
			if (IsValid(Bed->Component) && Bed->Component->IsPlaying())
			{
				Bed->Component->AdjustAttenuation(Attenuation);
			}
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

USoundBase* UASMonsterAudioDirector::GetRoutedSound(const UASMassMonsterAudioProfile& Profile, USoundBase* Sound)
{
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

bool UASMonsterAudioDirector::IsVoicePlaying(const UASMassMonsterAudioProfile& Profile) const
{
	const TWeakObjectPtr<UAudioComponent>* LastVoice = LastVoices.Find(TObjectKey<UASMassMonsterAudioProfile>(&Profile));
	const UAudioComponent* Voice = LastVoice ? LastVoice->Get() : nullptr;
	return Voice && Voice->IsPlaying();
}

bool UASMonsterAudioDirector::StartVoice(UWorld& World, const FASMonsterAudioPlan& Plan, const float Volume,
	const float Pitch)
{
	UGameInstance* GameInstance = World.GetGameInstance();
	UASSoundSubsystem* Audio = GameInstance ? GameInstance->GetSubsystem<UASSoundSubsystem>() : nullptr;
	if (!Audio || !Plan.Profile || (Plan.MassCastOwner.IsSet() && World.GetTimeSeconds() >= Plan.MassCastEndTime))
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
	USoundBase* Sound = ASMonsterAudio::GetRequestSound(*Plan.Profile, Plan.Event, Plan.Tag, Plan.Take);
	UAudioComponent* Component = Audio->PlayWorldSound(GetRoutedSound(*Plan.Profile, Sound), Plan.Location, Volume,
		Pitch, Attenuation, Concurrency, FRotator::ZeroRotator, Plan.StartTime);
	if (Component)
	{
		ActiveVoices.Add({Component, Plan.Event, Plan.Profile->Tier, Plan.MassCastOwner, Plan.MassCastEndTime});
		// The monster has one voice: a new roar cuts the previous one instead of stacking.
		const FASMonsterTagSound* Entry = Plan.Profile->FindTagSound(Plan.Tag);
		if (Entry && Plan.Source != FObjectKey())
		{
			const TPair<FObjectKey, FGameplayTag> SourceKey(Plan.Source, Plan.Tag);
			if (Entry->MinInterval > 0.0f)
			{
				LastActorCueTimes.Add(SourceKey, World.GetTimeSeconds());
			}
			if (Entry->GetTakeCount() > 1)
			{
				LastActorCueTakes.Add(SourceKey, Plan.Take);
			}
		}
		if (Entry && Entry->bVoice)
		{
			TWeakObjectPtr<UAudioComponent>& LastVoice = LastVoices.FindOrAdd(TObjectKey<UASMassMonsterAudioProfile>(Plan.Profile));
			if (UAudioComponent* Previous = LastVoice.Get(); Previous && Previous != Component && Previous->IsPlaying())
			{
				Previous->FadeOut(GetDefault<UASMonsterAudioSettings>()->VoiceReplaceFadeTime, 0.0f);
			}
			LastVoice = Component;
		}
		if (GMonsterAudioDebug > 1)
		{
			// Game time: log timestamps are stamped when the log thread writes, so they are not exact per frame.
			UE_LOG(LogASMonsterAudio, Display, TEXT("%s net %d started %s (%s) at clip offset %.3f game time %.3f volume %.2f dB"),
				*World.GetName(), static_cast<int32>(World.GetNetMode()), *UEnum::GetValueAsString(Plan.Event),
				*GetNameSafe(Sound), Plan.StartTime, World.GetTimeSeconds(),
				20.0f * FMath::LogX(10.0f, FMath::Max(Volume, UE_SMALL_NUMBER)));
		}
	}
	return Component != nullptr;
}

float UASMonsterAudioDirector::GetPlanVolumeDb(const FASMonsterAudioPlan& Plan) const
{
	const UASMonsterAudioSettings& Settings = *GetDefault<UASMonsterAudioSettings>();
	const FASMonsterTagSound* Entry = Plan.Profile->FindTagSound(Plan.Tag);
	bool bUnusedMuted = false;
	return Plan.Profile->GetVolumeDb(Plan.Event) + (Entry ? Entry->VolumeDb : 0.0f)
		+ Settings.GetRule(Plan.Event).VolumeDb + Plan.MergeGainDb + Plan.StackGainDb
		+ Settings.GetProfileEventTrimDb(Plan.Profile, Plan.Event, bUnusedMuted);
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
		for (FActiveVoice& Voice : ActiveVoices)
		{
			if (Voice.MassCastOwner.IsSet())
			{
				StopMassCastVoice(*World, Voice, false);
			}
		}
		StopSwarmBeds();
		StopActorLoops();
		return;
	}

	const UASMonsterAudioSettings& Settings = *GetDefault<UASMonsterAudioSettings>();
	UpdateCombatAttenuation(*World, Settings);
	UpdateSwarmBed(*World, DeltaSeconds, Settings, DefaultBed, Settings.BedSound);
	UpdateSwarmBed(*World, DeltaSeconds, Settings, ZombieBed, Settings.ZombieBedSound);
	UpdateActorLoops(*World, DeltaSeconds, Settings);
	const double Now = World->GetTimeSeconds();
	int32 Started = 0;
	for (FActiveVoice& Voice : ActiveVoices)
	{
		if (Voice.MassCastOwner.IsSet() && Now >= Voice.MassCastEndTime)
		{
			StopMassCastVoice(*World, Voice, false);
		}
	}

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
			AddRequest(DelayedRequests[Index].Value);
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
			const float VolumeDb = GetPlanVolumeDb(Plan) + FMath::FRandRange(-Settings.VolumeRandomDb, Settings.VolumeRandomDb);
			const float Volume = FMath::Pow(10.0f, VolumeDb / 20.0f);
			const FASMonsterTagSound* Entry = Plan.Profile->FindTagSound(Plan.Tag);
			const float PitchRange = Entry && Entry->PitchRandomRange >= 0.0f
				? Entry->PitchRandomRange : Settings.PitchRandomRange;
			const float Pitch = (Rule.bAllowPitchVariation
				? 1.0f + FMath::FRandRange(-PitchRange, PitchRange) : 1.0f)
				* (Entry ? ASMonsterAudio::GetIndexPitch(Entry->PitchStepPerIndex, Plan.Index) : 1.0f);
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
		const auto GetPlayingBedName = [](const FASMonsterSwarmBedState& Bed)
		{
			return IsValid(Bed.Component) && Bed.Component->IsPlaying() ? GetFNameSafe(Bed.Component->GetSound()) : NAME_None;
		};
		const FName DefaultBedSound = GetPlayingBedName(DefaultBed);
		const FName ZombieBedSound = GetPlayingBedName(ZombieBed);
		const FString Message = FString::Printf(
			TEXT("MonsterAudio  req %d  culled %d  merged %d  rejected %d  played %d  active %d (+%d scheduled)  bed density %.3f  bed playing %d  bed sound %s  zombie bed density %.3f  zombie bed playing %d  zombie bed sound %s"),
			Stats.Requests, Stats.Culled, Stats.Merged, Stats.Rejected, Started, ActiveVoices.Num(), ScheduledVoices.Num(),
			DefaultBed.Density, !DefaultBedSound.IsNone(), *DefaultBedSound.ToString(),
			ZombieBed.Density, !ZombieBedSound.IsNone(), *ZombieBedSound.ToString());
		GEngine->AddOnScreenDebugMessage(static_cast<uint64>(GetUniqueID()), 0.5f, FColor::Cyan, Message);
		if (!bLoggedInitialAudioDebugState || Stats.Requests || Started || ActiveVoices.Num() != LastDebugActive
			|| ScheduledVoices.Num() != LastDebugScheduled || !FMath::IsNearlyEqual(DefaultBed.Density, DefaultBed.LastDebugDensity)
			|| !FMath::IsNearlyEqual(ZombieBed.Density, ZombieBed.LastDebugDensity)
			|| DefaultBedSound != DefaultBed.LastDebugSound || ZombieBedSound != ZombieBed.LastDebugSound)
		{
			UE_LOG(LogASMonsterAudio, Display, TEXT("%s net %d %s"), *World->GetName(), static_cast<int32>(World->GetNetMode()), *Message);
			bLoggedInitialAudioDebugState = true;
			LastDebugActive = ActiveVoices.Num();
			LastDebugScheduled = ScheduledVoices.Num();
			DefaultBed.LastDebugDensity = DefaultBed.Density;
			DefaultBed.LastDebugSound = DefaultBedSound;
			ZombieBed.LastDebugDensity = ZombieBed.Density;
			ZombieBed.LastDebugSound = ZombieBedSound;
		}
	}
	else
	{
		bLoggedInitialAudioDebugState = false;
	}
}
