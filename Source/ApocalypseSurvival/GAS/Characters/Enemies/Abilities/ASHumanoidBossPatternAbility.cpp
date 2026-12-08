#include "GAS/Characters/Enemies/Abilities/ASHumanoidBossPatternAbility.h"

#include "Animation/AnimMontage.h"
#include "Engine/World.h"
#include "GameFramework/Character.h"
#include "TimerManager.h"
#include "GameplayEffectTypes.h"
#include "Skills/ASSkillEventNotify.h"
#include "Skills/ASSkillTags.h"

TArray<float> UASHumanoidBossPatternAbility::GetMontageHitTimes(const UAnimMontage* Montage)
{
	TArray<float> Times;
	if (!Montage) return Times;
	for (const FAnimNotifyEvent& Event : Montage->Notifies)
	{
		const auto* Notify = Cast<UASSkillEventNotify>(Event.Notify);
		if (Notify && Notify->GetEventTag().MatchesTagExact(ASGameplayTags::Event_Skill_Hit)) Times.Add(Event.GetTriggerTime());
	}
	Times.Sort();
	return Times;
}

bool FASHumanoidBossTelegraph::IsValid() const
{
	if (Origin.ContainsNaN() || Direction.ContainsNaN() || Direction.GetSafeNormal2D().IsNearlyZero()) return false;
	if (!FMath::IsFinite(Radius) || !FMath::IsFinite(Length) || !FMath::IsFinite(Width)
		|| !FMath::IsFinite(AngleDegrees) || !FMath::IsFinite(InnerRadius)) return false;
	switch (Shape)
	{
	case EASMonsterAttackIndicatorShape::Circle: return Radius > 0.0f;
	case EASMonsterAttackIndicatorShape::Rectangle: return Length > 0.0f && Width > 0.0f;
	case EASMonsterAttackIndicatorShape::Sector: return Radius > 0.0f && AngleDegrees > 0.0f && AngleDegrees <= 360.0f;
	case EASMonsterAttackIndicatorShape::Ring: return Radius > 0.0f && InnerRadius >= 0.0f && InnerRadius < Radius;
	default: return false;
	}
}

UASHumanoidBossPatternAbility::UASHumanoidBossPatternAbility()
{
	AttackIndicatorClass = AASMonsterAttackIndicatorActor::StaticClass();
}

void UASHumanoidBossPatternAbility::BeginPatternWindup()
{
	DestroyWindupIndicator();
	ACharacter* Owner = GetOwnerCharacter();
	UWorld* World = Owner ? Owner->GetWorld() : nullptr;
	FASHumanoidBossTelegraph Telegraph;
	if (!NeedsInitialDamageTelegraph())
	{
		StartWindupPresentation();
		return;
	}
	if (!World || !AttackIndicatorClass || !FMath::IsFinite(WindupDuration) || WindupDuration <= 0.0f
		|| !GetWindupTelegraph(Telegraph) || !Telegraph.IsValid())
	{
		UE_LOG(LogTemp, Warning, TEXT("[HumanoidBoss] Pattern needs a valid attack telegraph: %s"), *GetNameSafe(GetClass()));
		FinishPattern(true);
		return;
	}
	if (!ShowTelegraph(Telegraph, WindupDuration))
	{
		FinishPattern(true);
		return;
	}
	StartWindupPresentation();
}

bool UASHumanoidBossPatternAbility::ShowTelegraph(const FASHumanoidBossTelegraph& Telegraph, float Duration)
{
	DestroyWindupIndicator();
	ACharacter* Owner = GetOwnerCharacter();
	UWorld* World = Owner ? Owner->GetWorld() : nullptr;
	if (!World || !AttackIndicatorClass || !Telegraph.IsValid() || Duration <= 0) return false;
	const FTransform Transform(Telegraph.Direction.Rotation(), Telegraph.Origin);
	auto* Indicator = World->SpawnActorDeferred<AASMonsterAttackIndicatorActor>(AttackIndicatorClass,
		Transform, Owner, nullptr, ESpawnActorCollisionHandlingMethod::AlwaysSpawn);
	if (!Indicator)
	{
		return false;
	}
	Indicator->InitializeIndicator(Telegraph.Shape, Telegraph.Radius, Telegraph.Length, Telegraph.Width,
		Duration, Telegraph.AngleDegrees, Telegraph.InnerRadius);
	Indicator->FinishSpawning(Transform);
	Indicator->SetReplicateMovement(true);
	WindupIndicator = Indicator;
	return true;
}

void UASHumanoidBossPatternAbility::MoveTelegraph(const FVector& Location, const FVector& Direction)
{
	if (auto* Indicator = WindupIndicator.Get()) Indicator->SetActorLocationAndRotation(Location, Direction.Rotation());
}

bool UASHumanoidBossPatternAbility::ExecutePatternEffect()
{
	DestroyWindupIndicator();
	return ExecuteTelegraphedPattern();
}

void UASHumanoidBossPatternAbility::DestroyWindupIndicator()
{
	if (auto* Indicator = WindupIndicator.Get()) Indicator->Destroy();
	WindupIndicator.Reset();
}

void UASHumanoidBossPatternAbility::EndAbility(FGameplayAbilitySpecHandle Handle, const FGameplayAbilityActorInfo* ActorInfo,
	FGameplayAbilityActivationInfo ActivationInfo, bool bReplicatedEndAbility, bool bWasCancelled)
{
	DestroyWindupIndicator();
	if (ACharacter* Owner = GetOwnerCharacter())
	{
		Owner->GetWorldTimerManager().ClearTimer(SwingTrailStartTimer);
		Owner->GetWorldTimerManager().ClearTimer(SwingTrailEndTimer);
	}
	Super::EndAbility(Handle, ActorInfo, ActivationInfo, bReplicatedEndAbility, bWasCancelled);
}

void UASHumanoidBossPatternAbility::PlayVfxCues(const TArray<FASHumanoidBossVfxCue>& Cues,
	const FVector& BaseLocation, const FVector& Direction, float DefaultMagnitude)
{
	if (!HasSkillAuthority()) return;
	const AActor* Owner = GetAvatarActorFromActorInfo();
	const FRotator Rotation = Owner ? Owner->GetActorRotation() : FRotator::ZeroRotator;
	for (const FASHumanoidBossVfxCue& Cue : Cues)
	{
		if (!Cue.CueTag.IsValid()) continue;
		FGameplayCueParameters Parameters;
		Parameters.Location = BaseLocation + Rotation.RotateVector(Cue.LocalOffset);
		Parameters.Normal = Direction;
		Parameters.RawMagnitude = Cue.Magnitude > 0.0f ? Cue.Magnitude : DefaultMagnitude;
		ExecutePresentationCue(Cue.CueTag, Parameters);
	}
}

void UASHumanoidBossPatternAbility::PlaySwingTrail(float TimeUntilHit)
{
	if (!HasSkillAuthority() || !SwingTrailCueTag.IsValid() || SwingTrailDuration <= 0.0f) return;
	ACharacter* Owner = GetOwnerCharacter();
	UWorld* World = Owner ? Owner->GetWorld() : nullptr;
	if (!World) return;
	FTimerManager& Timers = World->GetTimerManager();
	Timers.ClearTimer(SwingTrailStartTimer);
	Timers.ClearTimer(SwingTrailEndTimer);
	RemovePresentationCue(SwingTrailCueTag);
	const float StartDelay = FMath::Max(0.0f, TimeUntilHit - SwingTrailLeadTime);
	if (StartDelay <= 0.0f)
	{
		StartSwingTrail();
	}
	else
	{
		Timers.SetTimer(SwingTrailStartTimer, this, &ThisClass::StartSwingTrail, StartDelay, false);
	}
}

void UASHumanoidBossPatternAbility::StartSwingTrail()
{
	if (!IsActive() || !HasSkillAuthority() || !SwingTrailCueTag.IsValid() || SwingTrailDuration <= 0.0f) return;
	FGameplayCueParameters Parameters;
	AddPresentationCue(SwingTrailCueTag, Parameters);
	if (ACharacter* Owner = GetOwnerCharacter())
	{
		Owner->GetWorldTimerManager().SetTimer(SwingTrailEndTimer, this, &ThisClass::EndSwingTrail, SwingTrailDuration, false);
	}
}

void UASHumanoidBossPatternAbility::EndSwingTrail()
{
	RemovePresentationCue(SwingTrailCueTag);
}
