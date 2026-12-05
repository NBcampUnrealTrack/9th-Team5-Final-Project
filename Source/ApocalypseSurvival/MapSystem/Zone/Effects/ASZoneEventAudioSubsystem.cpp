#include "MapSystem/Zone/Effects/ASZoneEventAudioSubsystem.h"

#include "AudioDevice.h"
#include "Components/AudioComponent.h"
#include "Core/Audio/ASAmbientAudioSettings.h"
#include "Core/Audio/ASSoundSubsystem.h"
#include "Sound/SoundClass.h"
#include "Core/Framework/ASGameState.h"
#include "Engine/AssetManager.h"
#include "Engine/GameInstance.h"
#include "Engine/StreamableManager.h"
#include "Engine/World.h"
#include "GameFramework/Pawn.h"
#include "MapSystem/Zone/ASMapDefinition.h"
#include "MapSystem/Zone/ASMapFunctionLibrary.h"
#include "MapSystem/Zone/ASMapStateComponent.h"
#include "MapSystem/Zone/Effects/ASZoneEffectDefinition.h"
#include "MapSystem/Zone/Effects/ASZoneEventWind.h"
#include "Misc/PackageName.h"
#include "Sound/SoundAttenuation.h"
#include "Sound/SoundBase.h"
#include "Sound/SoundConcurrency.h"

namespace ASZoneEventAudioSubsystemPrivate
{
	constexpr float RefreshInterval = 0.2f;

	bool HasAudibleVolume(float Volume)
	{
		return FMath::IsFinite(Volume) && Volume > 0.0f && Volume <= 1.0f;
	}

	void StopAudio(const TWeakObjectPtr<UAudioComponent>& Component)
	{
		if (UAudioComponent* Playing = Component.Get())
		{
			Playing->Stop();
		}
	}

	// 구역 이벤트 소리는 환경음 슬라이더를 따른다. SoundClass는 재생 전에 정해야 적용된다.
	UAudioComponent* PlayAmbientSound(UWorld* World, USoundBase* Sound, float Volume,
		USoundAttenuation* Attenuation, USoundConcurrency* Concurrency)
	{
		if (!World || !Sound || World->GetNetMode() == NM_DedicatedServer)
		{
			return nullptr;
		}
		FAudioDevice::FCreateComponentParams Params(World);
		Params.AttenuationSettings = Attenuation;
		Params.bPlay = false;
		Params.bAutoDestroy = true;
		Params.bStopWhenOwnerDestroyed = false;
		if (Concurrency)
		{
			Params.ConcurrencySet.Add(Concurrency);
		}
		UAudioComponent* Component = FAudioDevice::CreateComponent(Sound, Params);
		if (!Component)
		{
			return nullptr;
		}
		Component->bAutoDestroy = true;
		USoundClass* SoundClass = GetDefault<UASAmbientAudioSettings>()->AmbientSoundClass.LoadSynchronous();
		if (!SoundClass)
		{
			// 환경음 클래스가 비어 있으면 설정 설명대로 기존 효과음 클래스로 낸다.
			const UGameInstance* GameInstance = World->GetGameInstance();
			const UASSoundSubsystem* Audio = GameInstance ? GameInstance->GetSubsystem<UASSoundSubsystem>() : nullptr;
			SoundClass = Audio ? Audio->GetEffectsSoundClass() : nullptr;
		}
		Component->SoundClassOverride = SoundClass;
		Component->SetVolumeMultiplier(FMath::Max(0.0f, Volume));
		Component->Play();
		if (!Component->IsPlaying())
		{
			Component->DestroyComponent();
			return nullptr;
		}
		return Component;
	}
}

USoundBase* UASZoneEventAudioSubsystem::FSoundLoad::GetOrRequest(
	const TSoftObjectPtr<USoundBase>& Sound, float Volume)
{
	if (!ASZoneEventAudioSubsystemPrivate::HasAudibleVolume(Volume) || Sound.IsNull())
	{
		return nullptr;
	}

	USoundBase* LoadedSound = Sound.Get();
	if (!LoadedSound && !bRequested)
	{
		bRequested = true;
		const FSoftObjectPath Path = Sound.ToSoftObjectPath();
		// 로컬에 FAB 팩이 없어도 같은 경로를 계속 요청하지 않는다.
		if (FPackageName::DoesPackageExist(Path.GetLongPackageName()))
		{
			Handle = UAssetManager::GetStreamableManager().RequestAsyncLoad(Path);
		}
	}
	return LoadedSound;
}

void UASZoneEventAudioSubsystem::FSoundLoad::Reset()
{
	if (Handle)
	{
		Handle->CancelHandle();
		Handle.Reset();
	}
	bRequested = false;
}

void UASZoneEventAudioSubsystem::FLoopPlayback::FadeOut(float Seconds)
{
	Load.Reset();
	if (UAudioComponent* Component = Active.Get())
	{
		if (FMath::IsFinite(Seconds) && Seconds > 0.0f)
		{
			ASZoneEventAudioSubsystemPrivate::StopAudio(Fading);
			Component->FadeOut(Seconds, 0.0f);
			Fading = Active;
		}
		else
		{
			Component->Stop();
		}
	}
	Active.Reset();
}

void UASZoneEventAudioSubsystem::FLoopPlayback::Stop()
{
	ASZoneEventAudioSubsystemPrivate::StopAudio(Active);
	Active.Reset();
	ASZoneEventAudioSubsystemPrivate::StopAudio(Fading);
	Fading.Reset();
	Load.Reset();
}

bool UASZoneEventAudioSubsystem::ShouldCreateSubsystem(UObject* Outer) const
{
	const UWorld* World = Cast<UWorld>(Outer);
	return Super::ShouldCreateSubsystem(Outer) && World && World->IsGameWorld()
		&& World->GetNetMode() != NM_DedicatedServer;
}

void UASZoneEventAudioSubsystem::OnWorldBeginPlay(UWorld& InWorld)
{
	Super::OnWorldBeginPlay(InWorld);
	if (InWorld.GetNetMode() == NM_DedicatedServer)
	{
		return;
	}

	// 설정한 사운드에 감쇠 값이 있어도 구역 이벤트 사운드는 위치 없이 재생한다.
	LocalAttenuation = NewObject<USoundAttenuation>(this);
	LocalAttenuation->Attenuation.bAttenuate = false;
	LocalAttenuation->Attenuation.bSpatialize = false;

	// 전투 효과음이 공용 동시 재생 한도를 채워도 구역 이벤트 반복음이 끊기지 않도록 별도 그룹을 사용한다.
	ZoneEventConcurrency = NewObject<USoundConcurrency>(this);
	ZoneEventConcurrency->Concurrency.MaxCount = 8;
	ZoneEventConcurrency->Concurrency.ResolutionRule = EMaxConcurrentResolutionRule::StopQuietest;
	InWorld.GetTimerManager().SetTimer(RefreshTimer, this, &UASZoneEventAudioSubsystem::Refresh,
		ASZoneEventAudioSubsystemPrivate::RefreshInterval, true);
}

void UASZoneEventAudioSubsystem::OnWorldEndPlay(UWorld& InWorld)
{
	InWorld.GetTimerManager().ClearTimer(RefreshTimer);
	ResetPlayback();
	Super::OnWorldEndPlay(InWorld);
}

void UASZoneEventAudioSubsystem::Deinitialize()
{
	GetWorld()->GetTimerManager().ClearTimer(RefreshTimer);
	ResetPlayback();
	Super::Deinitialize();
}

void UASZoneEventAudioSubsystem::Refresh()
{
	UWorld* World = GetWorld();
	const AASGameState* GameState = World->GetGameState<AASGameState>();
	const UASMapStateComponent* State = UASMapFunctionLibrary::GetMapStateComponent(this);
	const UASMapDefinition* Definition = State ? State->GetMapDefinition() : nullptr;
	const UASZoneEffectDefinition* Effects = Definition ? Definition->ZoneEffectDefinition.Get() : nullptr;
	if (!GameState || !Effects || !State->GetSnapshot().bMapReady || !State->GetSnapshot().bMapRunning
		|| GameState->GetCurrentPhase() == EGamePhase::Ready)
	{
		ResetPlayback();
		return;
	}

	if (MapState.Get() != State || MatchId != State->GetSnapshot().MatchId)
	{
		ResetPlayback();
		MapState = State;
		MatchId = State->GetSnapshot().MatchId;
	}

	UGameInstance* GameInstance = World->GetGameInstance();
	UASSoundSubsystem* Audio = GameInstance ? GameInstance->GetSubsystem<UASSoundSubsystem>() : nullptr;
	const APawn* Pawn = UASMapFunctionLibrary::GetLocalViewPawn(this);

	const FASZoneHudInfo Info = Pawn
		? UASMapFunctionLibrary::GetZoneHudInfoAtLocation(this, Pawn->GetActorLocation()) : FASZoneHudInfo();
	const FName ZoneId = Info.bInZone ? Info.ZoneId : NAME_None;
	const double ServerTime = GameState->GetServerWorldTimeSeconds();
	const FName LastZoneId = PreviousZoneId;
	const double LastServerTime = PreviousServerTime;
	PreviousZoneId = ZoneId;
	PreviousServerTime = ServerTime;

	OneShots.RemoveAllSwap([](const TWeakObjectPtr<UAudioComponent>& Component) { return !Component.IsValid(); });
	TArray<FASZoneEventStatus> Statuses;
	if (Audio && !ZoneId.IsNone())
	{
		State->GetZoneEventStates(ZoneId, ServerTime, Statuses);
	}
	// 서버는 구역마다 경고 또는 진행 중 이벤트를 하나만 유지한다.
	const FASZoneEventStatus* Status = Statuses.IsEmpty() ? nullptr : &Statuses[0];
	const FASZoneEventSettings* Event = Status ? Effects->FindEvent(Status->EventId) : nullptr;
	if (!Event)
	{
		LeaveEvent();
		return;
	}

	const bool bSameEvent = ViewedEvent.ZoneId == ZoneId && ViewedEvent.EventId == Status->EventId
		&& ViewedEvent.StartServerTime == Status->StartServerTime;
	const bool bWasWarning = bSameEvent && ViewedEvent.bWarning;
	if (!bSameEvent)
	{
		LeaveEvent();
	}
	ViewedEvent = *Status;

	FPlayedCues& Cues = PlayedByZone.FindOrAdd(ZoneId);
	if (Cues.EventId != Status->EventId || Cues.StartServerTime != Status->StartServerTime)
	{
		Cues = {Status->EventId, Status->StartServerTime};
	}

	const FASZoneEventAudioSettings& Settings = Event->Audio;
	USoundBase* Loop = Ambient.Load.GetOrRequest(Settings.AmbientLoop, Settings.AmbientVolume);
	USoundBase* ExtraLoop = ExtraAmbient.Load.GetOrRequest(Settings.ExtraAmbientLoop, Settings.ExtraAmbientVolume);
	if (Status->bWarning)
	{
		PlayCue(WarningLoad, Settings.WarningSound, Settings.WarningVolume, Cues.bWarningPlayed);
		if (!Settings.StartSound.IsNull() && !Cues.bStartPlayed)
		{
			StartLoad.GetOrRequest(Settings.StartSound, Settings.StartVolume);
		}
		return;
	}

	WarningLoad.Reset();
	// 시작 시점에 구역에 있었을 때만 시작음을 예약한다. 진행 중에 들어오면 배경음부터 듣는다.
	if (!Settings.StartSound.IsNull())
	{
		bStartPending |= bWasWarning || (LastZoneId == ZoneId && LastServerTime <= Status->StartServerTime);
		if (bStartPending)
		{
			PlayCue(StartLoad, Settings.StartSound, Settings.StartVolume, Cues.bStartPlayed);
		}
	}
	FadeOutSeconds = Settings.FadeOutSeconds;
	const float WindVolumeScale = Event->Wind.bEnabled
		? ASZoneEventWind::Sample(Event->Wind, *Status, ServerTime).AmbientVolumeScale : 1.0f;
	PlayLoop(Ambient, Loop, Settings.AmbientVolume * WindVolumeScale, Settings.FadeInSeconds);
	PlayLoop(ExtraAmbient, ExtraLoop, Settings.ExtraAmbientVolume, Settings.FadeInSeconds);
}

void UASZoneEventAudioSubsystem::PlayLoop(FLoopPlayback& Playback,
	USoundBase* Sound, float Volume, float FadeInSeconds)
{
	if (!Sound)
	{
		return;
	}
	if (UAudioComponent* Component = Playback.Active.Get(); Component && Component->IsPlaying())
	{
		// 컴포넌트 볼륨만 바꾸면 진입·이탈 페이드와 별도로 적용된다.
		if (!FMath::IsNearlyEqual(Component->VolumeMultiplier, Volume))
		{
			Component->SetVolumeMultiplier(Volume);
		}
		return;
	}
	if (Volume <= 0.0f)
	{
		return;
	}

	ASZoneEventAudioSubsystemPrivate::StopAudio(Playback.Fading);
	Playback.Fading.Reset();

	// 볼륨 0으로 시작하면 무음 사운드로 걸러질 수 있어 설정 볼륨으로 시작하고 같은 프레임에 페이드로 낮춘다.
	if (UAudioComponent* Component = ASZoneEventAudioSubsystemPrivate::PlayAmbientSound(GetWorld(), Sound, Volume,
		LocalAttenuation, ZoneEventConcurrency))
	{
		Playback.Active = Component;
		if (FMath::IsFinite(FadeInSeconds) && FadeInSeconds > 0.0f)
		{
			// 매니저가 이미 재생을 시작했으므로, 다시 재생하지 않고 거의 무음에서 볼륨을 올린다.
			Component->AdjustVolume(0.0f, 0.01f);
			Component->AdjustVolume(FadeInSeconds, 1.0f);
		}
	}
}

void UASZoneEventAudioSubsystem::PlayCue(FSoundLoad& Load,
	const TSoftObjectPtr<USoundBase>& Sound, float Volume, bool& bPlayed)
{
	if (!bPlayed)
	{
		if (USoundBase* LoadedSound = Load.GetOrRequest(Sound, Volume))
		{
			bPlayed = true;
			if (UAudioComponent* Component = ASZoneEventAudioSubsystemPrivate::PlayAmbientSound(GetWorld(), LoadedSound,
				Volume, LocalAttenuation, ZoneEventConcurrency))
			{
				OneShots.Add(Component);
			}
			Load.Reset();
		}
	}
}

void UASZoneEventAudioSubsystem::LeaveEvent()
{
	Ambient.FadeOut(FadeOutSeconds);
	ExtraAmbient.FadeOut(FadeOutSeconds);
	for (const TWeakObjectPtr<UAudioComponent>& OneShot : OneShots)
	{
		ASZoneEventAudioSubsystemPrivate::StopAudio(OneShot);
	}
	OneShots.Reset();
	StartLoad.Reset();
	WarningLoad.Reset();
	ViewedEvent = {};
	bStartPending = false;
	FadeOutSeconds = 0.0f;
}

void UASZoneEventAudioSubsystem::ResetPlayback()
{
	Ambient.Stop();
	ExtraAmbient.Stop();
	LeaveEvent();
	PlayedByZone.Reset();
	PreviousZoneId = NAME_None;
	PreviousServerTime = 0.0;
	MapState.Reset();
	MatchId = INDEX_NONE;
}
