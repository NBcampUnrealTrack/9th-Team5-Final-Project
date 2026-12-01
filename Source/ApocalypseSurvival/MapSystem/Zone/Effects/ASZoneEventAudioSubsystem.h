#pragma once

#include "CoreMinimal.h"
#include "MapSystem/Zone/ASMapTypes.h"
#include "Subsystems/WorldSubsystem.h"
#include "TimerManager.h"
#include "ASZoneEventAudioSubsystem.generated.h"

class UASSoundSubsystem;
class UASMapStateComponent;
class UAudioComponent;
class USoundAttenuation;
class USoundBase;
class USoundConcurrency;
struct FStreamableHandle;

/** 로컬 시점의 구역 이벤트 사운드를 재생한다. */
UCLASS()
class APOCALYPSESURVIVAL_API UASZoneEventAudioSubsystem : public UWorldSubsystem
{
	GENERATED_BODY()

public:
	virtual bool ShouldCreateSubsystem(UObject* Outer) const override;
	virtual void OnWorldBeginPlay(UWorld& InWorld) override;
	virtual void OnWorldEndPlay(UWorld& InWorld) override;
	virtual void Deinitialize() override;

private:
	struct FSoundLoad
	{
		USoundBase* GetOrRequest(const TSoftObjectPtr<USoundBase>& Sound, float Volume);
		void Reset();

		TSharedPtr<FStreamableHandle> Handle;
		bool bRequested = false;
	};

	struct FLoopPlayback
	{
		void FadeOut(float Seconds);
		void Stop();

		FSoundLoad Load;
		TWeakObjectPtr<UAudioComponent> Active;
		TWeakObjectPtr<UAudioComponent> Fading;
	};

	struct FPlayedCues
	{
		FName EventId;
		double StartServerTime = 0.0;
		bool bWarningPlayed = false;
		bool bStartPlayed = false;
	};

	void Refresh();
	void PlayLoop(UASSoundSubsystem& Audio, FLoopPlayback& Playback, USoundBase* Sound, float Volume, float FadeInSeconds);
	void PlayCue(UASSoundSubsystem& Audio, FSoundLoad& Load, const TSoftObjectPtr<USoundBase>& Sound,
		float Volume, bool& bPlayed);
	void LeaveEvent();
	void ResetPlayback();

	UPROPERTY(Transient)
	TObjectPtr<USoundAttenuation> LocalAttenuation;

	UPROPERTY(Transient)
	TObjectPtr<USoundConcurrency> ZoneEventConcurrency;

	FTimerHandle RefreshTimer;
	TWeakObjectPtr<const UASMapStateComponent> MapState;
	int32 MatchId = INDEX_NONE;

	FName PreviousZoneId;
	double PreviousServerTime = 0.0;
	FASZoneEventStatus ViewedEvent;
	TMap<FName, FPlayedCues> PlayedByZone;
	bool bStartPending = false;

	FLoopPlayback Ambient;
	FLoopPlayback ExtraAmbient;
	FSoundLoad WarningLoad;
	FSoundLoad StartLoad;
	TArray<TWeakObjectPtr<UAudioComponent>> OneShots;
	float FadeOutSeconds = 0.0f;
};
