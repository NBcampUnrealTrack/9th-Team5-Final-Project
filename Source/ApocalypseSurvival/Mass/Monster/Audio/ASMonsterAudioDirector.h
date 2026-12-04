#pragma once

#include "CoreMinimal.h"
#include "Engine/EngineBaseTypes.h"
#include "Mass/EntityHandle.h"
#include "UObject/ObjectKey.h"
#include "Mass/Monster/Data/ASMassMonsterAudioProfile.h"
#include "Subsystems/WorldSubsystem.h"
#include "ASMonsterAudioDirector.generated.h"

class ACharacter;
class AActor;
class UAnimMontage;
class UAudioComponent;
class UASMonsterAudioSettings;
class USoundAttenuation;
class USoundConcurrency;
class USoundCue;

USTRUCT()
struct FASMonsterSwarmBedState
{
	GENERATED_BODY()

	UPROPERTY(Transient)
	TObjectPtr<UAudioComponent> Component;

	UPROPERTY(Transient)
	TObjectPtr<USoundBase> LoadedSound;

	FVector Centroid = FVector::ZeroVector;
	float TargetDensity = 0.0f;
	float Density = 0.0f;
	float BelowThresholdTime = 0.0f;
	float LastDebugDensity = 0.0f;
	FName LastDebugSound;
	bool bSoundLoaded = false;
};

struct FASMonsterAudioRequest
{
	TWeakObjectPtr<const UASMassMonsterAudioProfile> Profile;
	EASMassMonsterAudioEvent Event = EASMassMonsterAudioEvent::Hit;
	FVector Location = FVector::ZeroVector;
	float StartTime = 0.0f;
	/** Pattern events: the profile's TagSounds entry to play. */
	FGameplayTag Tag;
	/** Pattern events: cue index (shockwave number) for the tag sound's pitch step. */
	int32 Index = 0;
	/** Actor tag sounds: the actor that sent the cue, so its MinInterval is counted from real starts. */
	FObjectKey Source;
	/** Tag sounds: which take plays (0 = Sound, 1.. = Variants). */
	int32 Take = 0;
	FMassEntityHandle MassCastOwner;
	double MassCastEndTime = 0.0;
};

/** One voice chosen to play this frame, possibly standing for several merged requests. */
struct FASMonsterAudioPlan
{
	const UASMassMonsterAudioProfile* Profile = nullptr;
	EASMassMonsterAudioEvent Event = EASMassMonsterAudioEvent::Hit;
	FVector Location = FVector::ZeroVector;
	float StartTime = 0.0f;
	FGameplayTag Tag;
	int32 Index = 0;
	FObjectKey Source;
	int32 Take = 0;
	int32 MergedCount = 1;
	float MergeGainDb = 0.0f;
	/** Negative trim from voices of the same event already playing (StackAttenuationDb). */
	float StackGainDb = 0.0f;
	double Score = 0.0;
	FMassEntityHandle MassCastOwner;
	double MassCastEndTime = 0.0;
};

/** Voices currently playing plus when each event last started, per tier. */
struct FASMonsterAudioBudgetState
{
	int32 ActivePerEvent[ASMassMonsterAudioEventCount] = {};
	// Only voices subject to the shared budget count toward tier limits.
	int32 ActivePerTier[ASMonsterAudioTierCount] = {};
	double LastStartTime[ASMonsterAudioTierCount][ASMassMonsterAudioEventCount];
	/** Pattern events: MinInterval is counted per tag, so different tags on one layer can start in the same frame. */
	TMap<FGameplayTag, double> LastTagStartTime[ASMonsterAudioTierCount];

	FASMonsterAudioBudgetState();
	void ResetActive();
};

/** How far an actor looks for a bound audio profile. */
enum class EASMonsterProfileLookup : uint8
{
	/** Only the actor's own class (body sounds). */
	Self,
	/** The actor and its Owner chain (event sounds, unchanged from before Task12c). */
	Owners,
	/** Owner chain plus Instigator and controlled pawn at each step (spawned pattern actors such as eggs). */
	OwnersAndInstigator,
};

struct FASMonsterAudioFrameStats
{
	int32 Requests = 0;
	int32 Culled = 0;
	int32 Merged = 0;
	int32 Rejected = 0;
	int32 Played = 0;
};

namespace ASMonsterAudio
{
	enum class ESwarmBedAction : uint8 { None, Start, Stop };

	float NormalizeSwarmDensity(float WeightedCount, float FullDensityCount);
	float SmoothSwarmDensity(float Current, float Target, float DeltaSeconds, const UASMonsterAudioSettings& Settings);
	ESwarmBedAction UpdateSwarmBedPlayback(float Density, float DeltaSeconds, bool bPlaying,
		const UASMonsterAudioSettings& Settings, float& BelowThresholdTime);

	/** Distance origin for one local player: the pawn when enabled and present, otherwise the audio listener. */
	FVector SelectListenerPosition(bool bUsePawnAsListener, const FVector* PawnLocation, const FVector& AudioListenerLocation);

	struct FCombatAttenuationShape
	{
		float InnerRadius = 0.0f;
		float FalloffDistance = 0.0f;
	};

	/** Combat attenuation size for a camera zoom (0 = full zoom-in, 1 = full zoom-out). */
	APOCALYPSESURVIVAL_API FCombatAttenuationShape ComputeCombatAttenuationShape(const UASMonsterAudioSettings& Settings,
		float ZoomAlpha);

	/**
	 * True when long-lived voices should take the attenuation for ZoomAlpha: the zoom moved Threshold or more
	 * since AppliedZoomAlpha, or it stopped moving (same as PreviousFrameZoomAlpha) away from the applied value.
	 */
	APOCALYPSESURVIVAL_API bool ShouldRefreshLongVoiceAttenuation(float ZoomAlpha, float PreviousFrameZoomAlpha,
		float AppliedZoomAlpha, float Threshold);

	/** Adds Travel to Accumulated and returns true once per Stride crossed, keeping the remainder. */
	APOCALYPSESURVIVAL_API bool AdvanceStride(float& Accumulated, float Travel, float Stride);

	/** Accumulated stride while not walking: primed so the next step comes after FirstStepFraction of a stride. */
	APOCALYPSESURVIVAL_API float PrimeFirstStride(float Accumulated, float Stride, float FirstStepFraction);

	/** Sound a request plays: the tag sound for pattern events, otherwise the profile's event sound. */
	APOCALYPSESURVIVAL_API USoundBase* GetRequestSound(const UASMassMonsterAudioProfile& Profile,
		EASMassMonsterAudioEvent Event, const FGameplayTag& Tag, int32 Take = 0);

	/**
	 * Random take out of TakeCount that is not LastTake (any take when LastTake is out of range).
	 * Random01 is in [0, 1).
	 */
	APOCALYPSESURVIVAL_API int32 PickTake(int32 TakeCount, int32 LastTake, float Random01);

	/**
	 * Timing that makes a clip of Duration end SecondsUntilEnd from now.
	 * Longer remaining time delays the start; shorter starts the clip partway.
	 */
	APOCALYPSESURVIVAL_API void ResolveEndAlignedTiming(float Duration, float SecondsUntilEnd, float& OutDelay,
		float& OutStartTime);

	/** Pitch multiplier for a cue index: 1 - Step x Index, kept in a playable range. */
	APOCALYPSESURVIVAL_API float GetIndexPitch(float PitchStepPerIndex, int32 Index);

	/** True when a cue last played at LastTime may play again at Now (always true for MinInterval <= 0). */
	APOCALYPSESURVIVAL_API bool IsCueIntervalElapsed(double LastTime, double Now, float MinInterval);

	/**
	 * Actor whose class is bound to an audio profile, walking Owner first and then Instigator and the controlled pawn
	 * at each step (spawned pattern actors such as eggs may be owned by an AI controller; Instigator replicates).
	 */
	APOCALYPSESURVIVAL_API const AActor* FindProfileActor(const AActor* Actor, TFunctionRef<bool(const AActor*)> IsBound,
		EASMonsterProfileLookup Lookup = EASMonsterProfileLookup::OwnersAndInstigator);

	/**
	 * Body tags (hit, hurt voice, death, footstep) belong to the actor itself. Eggs and other monsters spawned by a
	 * boss must not borrow the boss's body sounds through Owner or Instigator.
	 */
	APOCALYPSESURVIVAL_API bool IsOwnBodyTag(const FGameplayTag& Tag);
	APOCALYPSESURVIVAL_API EASMonsterProfileLookup GetTagLookup(const FGameplayTag& Tag);

	/** Pure selection step: culls, merges, ranks, and applies the budget. Updates State for accepted plans. */
	APOCALYPSESURVIVAL_API TArray<FASMonsterAudioPlan> SelectPlans(TConstArrayView<FASMonsterAudioRequest> Requests,
		TConstArrayView<FVector> ListenerPositions, const UASMonsterAudioSettings& Settings,
		FASMonsterAudioBudgetState& State, double Now, FASMonsterAudioFrameStats* OutStats = nullptr);
}

/**
 * Single entry point for monster combat sounds on the local machine.
 * Collects requests during the frame and decides at frame end which ones are heard.
 */
UCLASS()
class APOCALYPSESURVIVAL_API UASMonsterAudioDirector : public UWorldSubsystem
{
	GENERATED_BODY()

public:
	virtual void Initialize(FSubsystemCollectionBase& Collection) override;
	virtual void Deinitialize() override;
	virtual void OnWorldBeginPlay(UWorld& InWorld) override;

	void RequestSound(const UASMassMonsterAudioProfile& Profile, EASMassMonsterAudioEvent Event,
		const FVector& Location, float StartTime = 0.0f);
	/** Submits the request to selection after DelaySeconds, so timed events land on their frame. */
	void RequestSoundAfter(const UASMassMonsterAudioProfile& Profile, EASMassMonsterAudioEvent Event,
		const FVector& Location, float DelaySeconds);

	void StartMassCastLoop(const UASMassMonsterAudioProfile& Profile, FMassEntityHandle Owner,
		const FVector& Location, double RemainingSeconds);
	void StopMassCastLoop(FMassEntityHandle Owner, bool bCancelled);
	void GatherListenerPositions(UWorld& World, TArray<FVector, TInlineAllocator<4>>& OutPositions) const;
	void SetSwarmDensity(float WeightedCount, FVector Centroid);
	void SetSwarmDensity(EASMonsterSwarmBed Bed, float WeightedCount, FVector Centroid);

	/** Profile bound to this actor's class in settings, or to the nearest owner that is bound. */
	const UASMassMonsterAudioProfile* FindActorProfile(const AActor* Actor,
		EASMonsterProfileLookup Lookup = EASMonsterProfileLookup::OwnersAndInstigator) const;

	/** One-shot for an actor monster or an actor it owns. Call on every machine that should hear it. */
	static void PlayActorEvent(const AActor* Actor, EASMassMonsterAudioEvent Event, const FVector& Location,
		float StartTime = 0.0f);

	/** Times the clip so it ends SecondsUntilEnd from now: delayed if longer remains, started partway if less. */
	static void PlayActorEventEndingIn(const AActor* Actor, EASMassMonsterAudioEvent Event, const FVector& Location,
		float SecondsUntilEnd);

	/**
	 * Adds the actor as a source of the event's looping sound. All sources sharing a profile and event play as
	 * one voice at the source nearest a local player, slightly louder per extra source. Fades out with the last one.
	 */
	static void RegisterActorLoop(AActor* Actor, EASMassMonsterAudioEvent Event);
	static void UnregisterActorLoop(AActor* Actor);

	/**
	 * Tag sound of the actor's profile (or its owner's). Call on every machine that should hear it.
	 * Magnitude is seconds for end-aligned sounds; Index steps the pitch. Sustain-layer tags are ignored here.
	 */
	static void PlayActorCue(const AActor* Actor, const FGameplayTag& Tag, const FVector& Location,
		float Magnitude = 0.0f, int32 Index = 0);

	/** Sustain tag loop on the actor; all actors sharing a profile and tag play as one voice. */
	static void StartActorCueLoop(AActor* Actor, const FGameplayTag& Tag);
	static void StopActorCueLoop(AActor* Actor, const FGameplayTag& Tag);

	/** Drops this actor's cues that are waiting to start (end-aligned delays, start jitter). Playing voices continue. */
	static void CancelPendingActorCues(const AActor* Actor);

	/** Runs the cue kind on this machine. Entry point of AASMonsterCharacter::MulticastPlayMonsterAudioCue. */
	static void HandleActorCue(AActor* Actor, const FGameplayTag& Tag, EASMonsterAudioCueKind Kind,
		const FVector& Location, float Magnitude, int32 Index);

	/** True when the actor's profile has a sound for the tag. Works on the server, to skip pointless RPCs. */
	static bool HasActorCue(const AActor* Actor, const FGameplayTag& Tag);

	/** Blueprint entry for actor monsters (elites). Call on every machine that should hear the sound. */
	UFUNCTION(BlueprintCallable, Category = "Audio", meta = (WorldContext = "WorldContextObject"))
	static void RequestMonsterSound(const UObject* WorldContextObject, const UASMassMonsterAudioProfile* Profile,
		EASMassMonsterAudioEvent Event, FVector Location);

protected:
	virtual bool DoesSupportWorldType(EWorldType::Type WorldType) const override;

private:
	struct FActiveVoice
	{
		TWeakObjectPtr<UAudioComponent> Component;
		EASMassMonsterAudioEvent Event;
		EASMonsterAudioTier Tier;
		FMassEntityHandle MassCastOwner;
		double MassCastEndTime = 0.0;
	};

	struct FScheduledVoice
	{
		FASMonsterAudioPlan Plan;
		TWeakObjectPtr<const UASMassMonsterAudioProfile> Profile;
		float Volume = 1.0f;
		float Pitch = 1.0f;
		double PlayTime = 0.0;
	};

	/** Bound actor monster: footsteps from ground travel and sounds for mapped montages. */
	struct FTrackedActor
	{
		TWeakObjectPtr<ACharacter> Character;
		TWeakObjectPtr<const UASMassMonsterAudioProfile> Profile;
		FVector LastLocation = FVector::ZeroVector;
		float DistanceSinceStep = 0.0f;
		float DistanceSinceChargeStep = 0.0f;
		int32 LastMontageInstanceId = INDEX_NONE;
		bool bHasLocation = false;
	};

	struct FActorLoopGroup
	{
		TWeakObjectPtr<const UASMassMonsterAudioProfile> Profile;
		EASMassMonsterAudioEvent Event = EASMassMonsterAudioEvent::FieldLoop;
		/** Set for sustain tag loops; the event is then PatternSustain. */
		FGameplayTag Tag;
		TArray<TWeakObjectPtr<AActor>> Sources;
		TWeakObjectPtr<UAudioComponent> Component;
		float BaseVolume = 1.0f;
		FVector Location = FVector::ZeroVector;
	};

	void UpdateActorLoops(UWorld& World, float DeltaSeconds, const UASMonsterAudioSettings& Settings);
	void StopActorLoops();
	UAudioComponent* StartLoopVoice(UWorld& World, const UASMassMonsterAudioProfile& Profile,
		EASMassMonsterAudioEvent Event, const FGameplayTag& Tag, const FVector& Location, float& OutBaseVolume);
	FActorLoopGroup& FindOrAddLoopGroup(const UASMassMonsterAudioProfile& Profile, EASMassMonsterAudioEvent Event,
		const FGameplayTag& Tag);
	/** Queues a request after the dedicated-server and mute checks. */
	void AddRequest(const FASMonsterAudioRequest& Request);
	/** Level of a plan before random variation: profile, rule, merge, stacking and override trims. */
	float GetPlanVolumeDb(const FASMonsterAudioPlan& Plan) const;

	void HandleActorSpawned(AActor* Actor);
	void TrackActor(AActor* Actor);
	void UpdateTrackedActors();
	/** Client-side guess at a wall stop: world geometry right in front of the capsule. */
	bool IsBlockedAhead(const ACharacter& Character) const;

	void Flush(UWorld* World, ELevelTick TickType, float DeltaSeconds);
	/** Zoom of the first local player's top-down camera; full zoom-out when there is none. */
	float GetLocalCameraZoomAlpha(UWorld& World) const;
	void ApplyCombatAttenuationShape(const UASMonsterAudioSettings& Settings, float ZoomAlpha);
	/** Follows the camera zoom: resizes the combat attenuation and re-applies it to the beds and actor loops. */
	void UpdateCombatAttenuation(UWorld& World, const UASMonsterAudioSettings& Settings);
	void UpdateSwarmBed(UWorld& World, float DeltaSeconds, const UASMonsterAudioSettings& Settings,
		FASMonsterSwarmBedState& Bed, const TSoftObjectPtr<USoundBase>& Sound);
	void StopSwarmBeds();
	void RefreshBudget(const UASMonsterAudioSettings& Settings);
	void StopMassCastVoice(UWorld& World, FActiveVoice& Voice, bool bCancelled);
	bool StartVoice(UWorld& World, const FASMonsterAudioPlan& Plan, float Volume, float Pitch);
	/** Routes the sound through the profile's submix. */
	USoundBase* GetRoutedSound(const UASMassMonsterAudioProfile& Profile, USoundBase* Sound);
	bool IsVoicePlaying(const UASMassMonsterAudioProfile& Profile) const;
	USoundConcurrency* GetEventConcurrency(EASMassMonsterAudioEvent Event) const;

	TArray<FASMonsterAudioRequest> PendingRequests;
	TArray<TPair<double, FASMonsterAudioRequest>> DelayedRequests;
	TArray<FActiveVoice> ActiveVoices;
	TArray<FScheduledVoice> ScheduledVoices;
	FASMonsterAudioBudgetState Budget;
	FDelegateHandle WorldTickEndHandle;
	FDelegateHandle ActorSpawnedHandle;
	TArray<FTrackedActor> TrackedActors;
	TArray<FActorLoopGroup> ActorLoops;
	/** Last voice tag sound per profile, faded out when the next voice starts. */
	TMap<TObjectKey<UASMassMonsterAudioProfile>, TWeakObjectPtr<UAudioComponent>> LastVoices;
	/** Last start time per actor and tag, for tag sounds with a MinInterval. Set when the voice starts. */
	TMap<TPair<FObjectKey, FGameplayTag>, double> LastActorCueTimes;
	/** Last take started per actor and tag, so the next play picks a different one. */
	TMap<TPair<FObjectKey, FGameplayTag>, int32> LastActorCueTakes;
	int32 LastDebugActive = 0;
	int32 LastDebugScheduled = 0;
	bool bBedAttenuationLoaded = false;
	bool bLoggedInitialAudioDebugState = false;
	/** Zoom whose shape CombatAttenuation holds (used by new voices). */
	float CombatAttenuationZoomAlpha = -1.0f;
	/** Zoom last pushed to long-lived voices with AdjustAttenuation. */
	float LongVoiceAttenuationZoomAlpha = -1.0f;
	float PreviousFrameZoomAlpha = -1.0f;

	UPROPERTY(Transient)
	FASMonsterSwarmBedState DefaultBed;

	UPROPERTY(Transient)
	FASMonsterSwarmBedState ZombieBed;

	UPROPERTY(Transient)
	TObjectPtr<USoundAttenuation> LoadedBedAttenuation;

	/** Runtime attenuation built from settings; null when the override is off. */
	UPROPERTY(Transient)
	TObjectPtr<USoundAttenuation> CombatAttenuation;

	UPROPERTY(Transient)
	TArray<TObjectPtr<USoundConcurrency>> EventConcurrency;

	UPROPERTY(Transient)
	TArray<TObjectPtr<USoundCue>> RoutedCues;

	/** Loaded from ActorAudioProfiles; same index in both arrays. */
	UPROPERTY(Transient)
	TArray<TObjectPtr<UClass>> BoundActorClasses;

	UPROPERTY(Transient)
	TArray<TObjectPtr<UASMassMonsterAudioProfile>> BoundActorProfiles;

	UPROPERTY(Transient)
	TMap<TObjectPtr<UAnimMontage>, EASMassMonsterAudioEvent> MontageEvents;
};
