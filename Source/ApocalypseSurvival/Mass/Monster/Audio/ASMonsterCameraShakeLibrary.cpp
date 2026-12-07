#include "Mass/Monster/Audio/ASMonsterCameraShakeLibrary.h"

#include "Camera/CameraShakeBase.h"
#include "Camera/PlayerCameraManager.h"
#include "Core/Framework/ASPlayerCameraManager.h"
#include "Engine/World.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/PlayerController.h"
#include "GAS/Characters/Enemies/Abilities/ASBossSpiderPresentationTags.h"
#include "Mass/Monster/Audio/ASMonsterAudioDirector.h"
#include "Mass/Monster/Audio/ASMonsterCameraShakeSettings.h"
#include "Mass/Monster/Data/ASMassMonsterAudioProfile.h"
#include "TimerManager.h"

DEFINE_LOG_CATEGORY_STATIC(LogASMonsterCameraShake, Log, All);

namespace
{
	struct FActiveShake
	{
		TWeakObjectPtr<UCameraShakeBase> Instance;
		double StartedAt;
		float Scale;
		float Duration;
	};

	TMap<TWeakObjectPtr<APlayerController>, FActiveShake> ActiveShakes;
	TMap<TWeakObjectPtr<const AActor>, TMap<FGameplayTag, double>> LastPlayedTimes;
	TMap<TWeakObjectPtr<UWorld>, TMap<FGameplayTag, double>> LastSharedTimes;

	const FASMonsterCameraShakeEntry* FindCameraShake(const AActor* Source, const FGameplayTag Tag)
	{
		const UWorld* World = Source ? Source->GetWorld() : nullptr;
		const UASMonsterAudioDirector* Director = World ? World->GetSubsystem<UASMonsterAudioDirector>() : nullptr;
		const UASMassMonsterAudioProfile* Profile = Director
			? Director->FindActorProfile(Source, ASMonsterAudio::GetTagLookup(Tag)) : nullptr;
		return Profile ? Profile->CameraShakes.Find(Tag) : nullptr;
	}

	void LogShake(const FGameplayTag Tag, const int32 Index, const double Distance, const float Falloff,
		const float Scale, const TCHAR* Result)
	{
		UE_LOG(LogASMonsterCameraShake, Verbose,
			TEXT("[MonsterShake] tag=%s index=%d dist2D=%.2f falloff=%.3f final=%.3f result=%s"),
			*Tag.ToString(), Index, Distance, Falloff, Scale, Result);
	}

	void PruneStaleState()
	{
		for (auto It = ActiveShakes.CreateIterator(); It; ++It)
		{
			const UCameraShakeBase* Instance = It.Value().Instance.Get();
			if (!It.Key().IsValid() || !Instance || !Instance->IsActive() || Instance->IsFinished())
			{
				It.RemoveCurrent();
			}
		}
		for (auto It = LastPlayedTimes.CreateIterator(); It; ++It)
		{
			if (!It.Key().IsValid())
			{
				It.RemoveCurrent();
			}
		}
		for (auto It = LastSharedTimes.CreateIterator(); It; ++It)
		{
			if (!It.Key().IsValid())
			{
				It.RemoveCurrent();
			}
		}
	}

	void PlayAtLocation(UWorld& World, const TWeakObjectPtr<const AActor>& Source, const FGameplayTag Tag,
		const FASMonsterCameraShakeEntry& Entry, const FVector& Location, const int32 Index)
	{
		PruneStaleState();
		const UASMonsterCameraShakeSettings& Settings = *GetDefault<UASMonsterCameraShakeSettings>();
		const double Now = World.GetTimeSeconds();
		const TWeakObjectPtr<UWorld> WorldKey(&World);
		const TMap<FGameplayTag, double>* Times = Entry.bShareIntervalAcrossSources
			? LastSharedTimes.Find(WorldKey) : LastPlayedTimes.Find(Source);
		if (const double* Previous = Times ? Times->Find(Tag) : nullptr;
			Previous && !ASMonsterCameraShake::CanPlayForInterval(Now, *Previous, Entry.MinInterval))
		{
			LogShake(Tag, Index, 0.0, 0.0f, 0.0f, TEXT("Skipped(MinInterval)"));
			return;
		}
		const float IndexScale = ASMonsterCameraShake::CalculateIndexScale(Entry, Index);
		FCameraShakeDuration ShakeDuration;
		UCameraShakeBase::GetCameraShakeDuration(Entry.ShakeClass, ShakeDuration);
		const float Duration = ShakeDuration.IsFixed() ? ShakeDuration.Get() : 0.0f;
		bool bPlayed = false;

		for (FConstPlayerControllerIterator It = World.GetPlayerControllerIterator(); It; ++It)
		{
			APlayerController* Controller = It->Get();
			if (!Controller || !Controller->IsLocalController() || !Controller->PlayerCameraManager)
			{
				continue;
			}

			APlayerCameraManager* CameraManager = Controller->PlayerCameraManager;
			const APawn* Pawn = Controller->GetPawn();
			const AASPlayerCameraManager* PlayerCameraManager = Cast<AASPlayerCameraManager>(CameraManager);
			if (!Pawn && !PlayerCameraManager)
			{
				continue;
			}

			const FVector Reference = Pawn ? Pawn->GetActorLocation() : PlayerCameraManager->GetViewFocusLocation();
			double Distance;
			const float Falloff = ASMonsterCameraShake::CalculateFalloff(Entry, Reference, Location, Distance);
			const float FinalScale = Entry.Scale * IndexScale * Falloff * Settings.GlobalScale;
			if (FinalScale < Settings.MinEffectiveScale)
			{
				LogShake(Tag, Index, Distance, Falloff, FinalScale, TEXT("Skipped(MinEffectiveScale)"));
				continue;
			}

			const TWeakObjectPtr<APlayerController> ControllerKey(Controller);
			if (const FActiveShake* Active = ActiveShakes.Find(ControllerKey))
			{
				if (UCameraShakeBase* Previous = Active->Instance.Get(); Previous && Previous->GetCameraManager() == CameraManager)
				{
					if (!ASMonsterCameraShake::CanReplaceShake(FinalScale, Active->Scale, Now - Active->StartedAt,
						Active->Duration, Settings.ReplaceRatio))
					{
						LogShake(Tag, Index, Distance, Falloff, FinalScale, TEXT("Skipped(Overlap)"));
						continue;
					}
					CameraManager->StopCameraShake(Previous, false);
				}
			}

			UCameraShakeBase* Instance = CameraManager->StartCameraShake(Entry.ShakeClass, FinalScale, ECameraShakePlaySpace::CameraLocal);
			if (Instance)
			{
				ActiveShakes.Add(ControllerKey, {Instance, Now, FinalScale, Duration});
				bPlayed = true;
			}
			else
			{
				ActiveShakes.Remove(ControllerKey);
			}
			LogShake(Tag, Index, Distance, Falloff, FinalScale, Instance ? TEXT("Played") : TEXT("Skipped(StartFailed)"));
		}

		if (bPlayed && Entry.MinInterval > 0.0f)
		{
			if (Entry.bShareIntervalAcrossSources)
			{
				LastSharedTimes.FindOrAdd(WorldKey).Add(Tag, Now);
			}
			else if (Source.IsValid())
			{
				LastPlayedTimes.FindOrAdd(Source).Add(Tag, Now);
			}
		}
	}
}

bool ASMonsterCameraShake::IsStartCue(const FGameplayTag Tag, const EASMonsterAudioCueKind Kind)
{
	return Kind == EASMonsterAudioCueKind::LoopStart
		|| (Kind == EASMonsterAudioCueKind::Play && Tag != ASBossSpiderPresentationTags::PoisonOrb_Fire.GetTag());
}

bool ASMonsterCameraShake::PassesIndexFilter(const FASMonsterCameraShakeEntry& Entry, const int32 Index)
{
	return !Entry.bOnlyFirstIndex || Index == Entry.IndexBase;
}

float ASMonsterCameraShake::CalculateIndexScale(const FASMonsterCameraShakeEntry& Entry, const int32 Index)
{
	const int64 Exponent = FMath::Max<int64>(static_cast<int64>(Index) - Entry.IndexBase, 0);
	return FMath::Pow(Entry.ScalePerIndexMultiplier, static_cast<float>(Exponent));
}

float ASMonsterCameraShake::CalculateFalloff(const FASMonsterCameraShakeEntry& Entry, const FVector& Reference,
	const FVector& Location, double& OutDistance)
{
	OutDistance = FVector::Dist2D(Reference, Location);
	if (OutDistance <= Entry.InnerRadius)
	{
		return 1.0f;
	}
	if (OutDistance >= Entry.OuterRadius)
	{
		return 0.0f;
	}
	return static_cast<float>(1.0 - (OutDistance - Entry.InnerRadius) / (Entry.OuterRadius - Entry.InnerRadius));
}

bool ASMonsterCameraShake::CanPlayForInterval(const double Now, const double LastPlayedAt, const float MinInterval)
{
	return ASMonsterAudio::IsCueIntervalElapsed(LastPlayedAt, Now, MinInterval);
}

bool ASMonsterCameraShake::CanReplaceShake(const float NewScale, const float OldScale, const double Elapsed,
	const float Duration, const float ReplaceRatio)
{
	const double Remaining = Duration > 0.0f ? FMath::Clamp(1.0 - Elapsed / Duration, 0.0, 1.0) : 0.0;
	return NewScale >= OldScale * Remaining * ReplaceRatio;
}

bool UASMonsterCameraShakeLibrary::HasActorCameraShake(const AActor* Source, const FGameplayTag Tag)
{
	const FASMonsterCameraShakeEntry* Entry = FindCameraShake(Source, Tag);
	return Entry && Entry->ShakeClass;
}

void UASMonsterCameraShakeLibrary::TryPlay(const AActor* Source, const FGameplayTag Tag, const FVector Location,
	const int32 Index, const bool bIsStart)
{
	UWorld* World = Source ? Source->GetWorld() : nullptr;
	if (!World || World->GetNetMode() == NM_DedicatedServer)
	{
		return;
	}

	const UASMonsterCameraShakeSettings& Settings = *GetDefault<UASMonsterCameraShakeSettings>();
	if (!Settings.bEnableMonsterCameraShake || Settings.GlobalScale <= 0.0f)
	{
		return;
	}

	const FASMonsterCameraShakeEntry* Entry = FindCameraShake(Source, Tag);
	if (!Entry || !Entry->ShakeClass || !bIsStart || !ASMonsterCameraShake::PassesIndexFilter(*Entry, Index))
	{
		return;
	}

	const TWeakObjectPtr<const AActor> WeakSource(Source);
	if (Entry->MinInterval > 0.0f)
	{
		const TMap<FGameplayTag, double>* SourceTimes = LastPlayedTimes.Find(WeakSource);
		const double* LastPlayedAt = SourceTimes ? SourceTimes->Find(Tag) : nullptr;
		if (LastPlayedAt && !ASMonsterCameraShake::CanPlayForInterval(World->GetTimeSeconds(), *LastPlayedAt, Entry->MinInterval))
		{
			return;
		}
	}

	if (Entry->Delay > 0.0f)
	{
		FTimerHandle Timer;
		World->GetTimerManager().SetTimer(Timer,
			[WeakWorld = TWeakObjectPtr<UWorld>(World), WeakSource, Tag, Entry = *Entry, Location, Index]()
			{
				if (UWorld* DelayedWorld = WeakWorld.Get())
				{
					PlayAtLocation(*DelayedWorld, WeakSource, Tag, Entry, Location, Index);
				}
			}, Entry->Delay, false);
		return;
	}

	PlayAtLocation(*World, WeakSource, Tag, *Entry, Location, Index);
}
