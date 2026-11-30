#pragma once

#include "CoreMinimal.h"
#include "Engine/EngineBaseTypes.h"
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

struct FASMonsterAudioRequest
{
	TWeakObjectPtr<const UASMassMonsterAudioProfile> Profile;
	EASMassMonsterAudioEvent Event = EASMassMonsterAudioEvent::Hit;
	FVector Location = FVector::ZeroVector;
	float StartTime = 0.0f;
};

/** One voice chosen to play this frame, possibly standing for several merged requests. */
struct FASMonsterAudioPlan
{
	const UASMassMonsterAudioProfile* Profile = nullptr;
	EASMassMonsterAudioEvent Event = EASMassMonsterAudioEvent::Hit;
	FVector Location = FVector::ZeroVector;
	float StartTime = 0.0f;
	int32 MergedCount = 1;
	float MergeGainDb = 0.0f;
	/** Negative trim from voices of the same event already playing (StackAttenuationDb). */
	float StackGainDb = 0.0f;
	double Score = 0.0;
};

/** Voices currently playing plus when each event last started, per tier. */
struct FASMonsterAudioBudgetState
{
	int32 ActivePerEvent[ASMassMonsterAudioEventCount] = {};
	// Only voices subject to the shared budget count toward tier limits.
	int32 ActivePerTier[ASMonsterAudioTierCount] = {};
	double LastStartTime[ASMonsterAudioTierCount][ASMassMonsterAudioEventCount];

	FASMonsterAudioBudgetState();
	void ResetActive();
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
	void GatherListenerPositions(UWorld& World, TArray<FVector, TInlineAllocator<4>>& OutPositions) const;
	void SetSwarmDensity(float WeightedCount, FVector Centroid);

	/** Profile bound to this actor's class in settings, or to the nearest owner that is bound. */
	const UASMassMonsterAudioProfile* FindActorProfile(const AActor* Actor) const;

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
		int32 LastMontageInstanceId = INDEX_NONE;
		bool bHasLocation = false;
	};

	struct FActorLoopGroup
	{
		TWeakObjectPtr<const UASMassMonsterAudioProfile> Profile;
		EASMassMonsterAudioEvent Event = EASMassMonsterAudioEvent::FieldLoop;
		TArray<TWeakObjectPtr<AActor>> Sources;
		TWeakObjectPtr<UAudioComponent> Component;
		float BaseVolume = 1.0f;
		FVector Location = FVector::ZeroVector;
	};

	void UpdateActorLoops(UWorld& World, float DeltaSeconds, const UASMonsterAudioSettings& Settings);
	void StopActorLoops();
	UAudioComponent* StartLoopVoice(UWorld& World, const UASMassMonsterAudioProfile& Profile,
		EASMassMonsterAudioEvent Event, const FVector& Location, float& OutBaseVolume);

	void HandleActorSpawned(AActor* Actor);
	void TrackActor(AActor* Actor);
	void UpdateTrackedActors();
	/** Client-side guess at a wall stop: world geometry right in front of the capsule. */
	bool IsBlockedAhead(const ACharacter& Character) const;

	void Flush(UWorld* World, ELevelTick TickType, float DeltaSeconds);
	/** Zoom of the first local player's top-down camera; full zoom-out when there is none. */
	float GetLocalCameraZoomAlpha(UWorld& World) const;
	void ApplyCombatAttenuationShape(const UASMonsterAudioSettings& Settings, float ZoomAlpha);
	/** Follows the camera zoom: resizes the combat attenuation and re-applies it to the bed and actor loops. */
	void UpdateCombatAttenuation(UWorld& World, const UASMonsterAudioSettings& Settings);
	void UpdateSwarmBed(UWorld& World, float DeltaSeconds, const UASMonsterAudioSettings& Settings);
	void StopSwarmBed();
	void RefreshBudget(const UASMonsterAudioSettings& Settings);
	bool StartVoice(UWorld& World, const FASMonsterAudioPlan& Plan, float Volume, float Pitch);
	USoundBase* GetPlaybackSound(const UASMassMonsterAudioProfile& Profile, EASMassMonsterAudioEvent Event);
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
	int32 LastDebugActive = 0;
	int32 LastDebugScheduled = 0;
	float TargetBedDensity = 0.0f;
	float BedDensity = 0.0f;
	float BedBelowThresholdTime = 0.0f;
	FVector BedCentroid = FVector::ZeroVector;
	bool bBedAssetsLoaded = false;
	float LastDebugBedDensity = 0.0f;
	bool bLastDebugBedPlaying = false;
	/** Zoom whose shape CombatAttenuation holds (used by new voices). */
	float CombatAttenuationZoomAlpha = -1.0f;
	/** Zoom last pushed to long-lived voices with AdjustAttenuation. */
	float LongVoiceAttenuationZoomAlpha = -1.0f;
	float PreviousFrameZoomAlpha = -1.0f;

	UPROPERTY(Transient)
	TObjectPtr<UAudioComponent> BedComponent;

	UPROPERTY(Transient)
	TObjectPtr<USoundBase> LoadedBedSound;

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
