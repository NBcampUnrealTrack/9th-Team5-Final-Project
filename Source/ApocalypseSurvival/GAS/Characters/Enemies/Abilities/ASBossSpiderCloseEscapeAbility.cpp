#include "GAS/Characters/Enemies/Abilities/ASBossSpiderCloseEscapeAbility.h"

#include "AIController.h"
#include "Abilities/Tasks/AbilityTask_WaitGameplayEvent.h"
#include "AbilitySystemComponent.h"
#include "Animation/AnimMontage.h"
#include "Characters/ASCharacterMovementComponent.h"
#include "Characters/Enemy/ASMonsterAttackIndicatorActor.h"
#include "Characters/Enemy/ASMonsterCharacter.h"
#include "Characters/Enemy/Components/ASMonsterCombatComponent.h"
#include "Characters/Enemy/Components/ASMonsterTargetingComponent.h"
#include "Characters/Enemy/Data/ASMonsterDefinition.h"
#include "Components/CapsuleComponent.h"
#include "Core/Combat/ASCombatTargetSubsystem.h"
#include "Engine/World.h"
#include "GAS/Attributes/ASCombatAttributeSet.h"
#include "GameFramework/RootMotionSource.h"
#include "GameplayAbilitySpec.h"
#include "GameplayEffect.h"
#include "Skills/ASSkillTags.h"
#include "TimerManager.h"

UASBossSpiderCloseEscapeAbility::UASBossSpiderCloseEscapeAbility()
{
}

void UASBossSpiderCloseEscapeAbility::ActivateAbility(const FGameplayAbilitySpecHandle Handle,
	const FGameplayAbilityActorInfo* ActorInfo, const FGameplayAbilityActivationInfo ActivationInfo,
	const FGameplayEventData* TriggerEventData)
{
	UGameplayAbility::ActivateAbility(Handle, ActorInfo, ActivationInfo, TriggerEventData);
	if (!HasSkillAuthority())
	{
		FinishComboStep(true);
		return;
	}

	AASMonsterCharacter* Monster = Cast<AASMonsterCharacter>(GetOwnerCharacter());
	AActor* Target = ResolveEscapeTarget();
	FASBossSpiderCloseEscapeConfig ConfigSnapshot;
	if (!IsValid(Monster) || !IsValid(Target)
		|| !ResolveCloseEscapeConfig(ConfigSnapshot))
	{
		FinishComboStep(true);
		return;
	}

	if (ConfigSnapshot.CounterMontage)
	{
		const UCharacterMovementComponent* Movement = Monster->GetCharacterMovement();
		float HitDelay = 0.0f;
		if (!Movement || !Movement->IsMovingOnGround() || !ConfigSnapshot.CounterDamageEffectClass
			|| !ResolvePresentationHitDelay(ConfigSnapshot.CounterMontage.Get(), NAME_None, 1.0f, HitDelay))
		{
			FinishComboStep(true);
			return;
		}
	}

	ActiveConfig = ConfigSnapshot;
	EscapeTarget = Target;
	if (!ResolveSafeTravel(*Monster, *Target)
		|| !CommitAbility(Handle, ActorInfo, ActivationInfo))
	{
		FinishComboStep(true);
		return;
	}
	bHasActiveConfig = true;
	bCleanupComplete = false;

	StopAIMovement();
	ApplyLockedFacing();
	if (!PlayPresentationMontage() || !StartCommittedMovement(*Monster))
	{
		CancelEscape();
		return;
	}

	if (ActiveConfig.CounterMontage)
	{
		if (UASMonsterCombatComponent* Combat = Monster->GetCombatComponent())
		{
			Combat->ConsumeCloseEscapePressure(ActiveConfig.EscapeCooldown);
		}
	}

	Monster->GetWorldTimerManager().SetTimer(FacingTimerHandle, this,
		&ThisClass::ApplyLockedFacing, 0.02f, true);
	Monster->GetWorldTimerManager().SetTimer(MovementTimerHandle, this,
		&ThisClass::BeginRecovery, FMath::Max(0.05f, ActiveConfig.TravelDuration), false);
	OnCloseEscapeStarted();
	OnCloseEscapeMovementStarted();
}

void UASBossSpiderCloseEscapeAbility::EndAbility(const FGameplayAbilitySpecHandle Handle,
	const FGameplayAbilityActorInfo* ActorInfo, const FGameplayAbilityActivationInfo ActivationInfo,
	const bool bReplicatedEndAbility, const bool bWasCancelled)
{
	CleanupEscape(bWasCancelled);
	Super::EndAbility(Handle, ActorInfo, ActivationInfo, bReplicatedEndAbility, bWasCancelled);
}

bool UASBossSpiderCloseEscapeAbility::ResolveCloseEscapeConfig(
	FASBossSpiderCloseEscapeConfig& OutConfig) const
{
	const AASMonsterCharacter* Monster = Cast<AASMonsterCharacter>(GetOwnerCharacter());
	const UASMonsterDefinition* Definition = Monster ? Monster->GetMonsterDefinition() : nullptr;
	const FGameplayAbilitySpec* CurrentSpec = GetCurrentAbilitySpec();
	if (!Definition || !Definition->PatternSet || !CurrentSpec)
	{
		return false;
	}

	for (const FGameplayTag& PatternId : CurrentSpec->GetDynamicSpecSourceTags())
	{
		FASMonsterPatternEntry Pattern;
		if (Definition->PatternSet->ResolvePatternConfig(PatternId, Pattern))
		{
			if (const FASBossSpiderCloseEscapeConfig* Config =
				Pattern.RuntimeConfig.GetPtr<FASBossSpiderCloseEscapeConfig>())
			{
				OutConfig = *Config;
				return true;
			}
		}
	}

	return false;
}

AActor* UASBossSpiderCloseEscapeAbility::ResolveEscapeTarget() const
{
	const AASMonsterCharacter* Monster = Cast<AASMonsterCharacter>(GetOwnerCharacter());
	const UASMonsterCombatComponent* Combat = Monster ? Monster->GetCombatComponent() : nullptr;
	if (AActor* RequestedTarget = Combat ? Combat->GetRequestedPatternTarget() : nullptr)
	{
		return RequestedTarget;
	}

	const UASMonsterTargetingComponent* Targeting = Monster ? Monster->GetTargetingComponent() : nullptr;
	return Targeting ? Targeting->GetTargetActor() : nullptr;
}

bool UASBossSpiderCloseEscapeAbility::ResolveSafeTravel(AASMonsterCharacter& Monster,
	const AActor& Target)
{
	LockedFacing = (Target.GetActorLocation() - Monster.GetActorLocation()).GetSafeNormal2D();
	if (LockedFacing.IsNearlyZero())
	{
		LockedFacing = Monster.GetActorForwardVector().GetSafeNormal2D();
	}
	if (LockedFacing.IsNearlyZero())
	{
		return false;
	}

	EscapeDirection = -LockedFacing;
	ResolvedTravelDistance = FMath::Max(1.0f, ActiveConfig.TravelDistance);
	UWorld* World = Monster.GetWorld();
	const UCapsuleComponent* Capsule = Monster.GetCapsuleComponent();
	if (!World || !Capsule)
	{
		return false;
	}

	const FVector Start = Monster.GetActorLocation();
	const FVector End = Start + EscapeDirection * ResolvedTravelDistance;
	FCollisionQueryParams QueryParams(SCENE_QUERY_STAT(BossSpiderCloseEscapeBlocker), false, &Monster);
	QueryParams.AddIgnoredActor(&Target);
	FHitResult Hit;
	if (World->SweepSingleByChannel(Hit, Start, End, FQuat::Identity,
		ActiveConfig.BlockerTraceChannel,
		FCollisionShape::MakeCapsule(Capsule->GetScaledCapsuleRadius(),
			Capsule->GetScaledCapsuleHalfHeight()), QueryParams))
	{
		ResolvedTravelDistance = FMath::Max(0.0f,
			ResolvedTravelDistance * Hit.Time - FMath::Max(0.0f, ActiveConfig.BlockerSafetyPadding));
	}

	if (ResolvedTravelDistance > 0.0f)
	{
		// 뒤로 뛰는 이동은 공중을 지나서 이동 컴포넌트의 내비메시 이탈 제한을 받지 않는다. 내려앉는 자리가 내비메시(걸을 수 있는 땅)
		// 밖이면 거기서는 길찾기가 시작되지 않으므로, 내비메시가 끝나는 곳까지만 뛴다(너무 짧아지면 아래 최소 거리 검사로 쓰지 않는다).
		// 바닥 높이를 따라가지 않는 수평선으로 재므로 수직 범위는 거리만큼 넓게 준다.
		bool bLeavesNavigation = false;
		const FVector NavigationEnd = UASCharacterMovementComponent::LimitMoveToNavigation(Monster, Start,
			Start + EscapeDirection * ResolvedTravelDistance, &bLeavesNavigation, ResolvedTravelDistance);
		if (bLeavesNavigation)
		{
			ResolvedTravelDistance = static_cast<float>(FVector::Dist2D(Start, NavigationEnd));
		}
	}

	return ResolvedTravelDistance + KINDA_SMALL_NUMBER
		>= FMath::Max(0.0f, ActiveConfig.MinimumTravelDistance);
}

bool UASBossSpiderCloseEscapeAbility::StartCommittedMovement(AASMonsterCharacter& Monster)
{
	UCharacterMovementComponent* Movement = Monster.GetCharacterMovement();
	if (!Movement || ResolvedTravelDistance <= 0.0f)
	{
		return false;
	}

	PreviousMovementMode = Movement->MovementMode;
	PreviousCustomMovementMode = Movement->CustomMovementMode;
	bMovementModeChanged = true;
	Movement->StopMovementImmediately();

	TSharedPtr<FRootMotionSource_JumpForce> EscapeMotion = MakeShared<FRootMotionSource_JumpForce>();
	EscapeMotion->InstanceName = TEXT("BossSpiderCloseEscape");
	EscapeMotion->AccumulateMode = ERootMotionAccumulateMode::Override;
	EscapeMotion->Priority = 600;
	EscapeMotion->Duration = FMath::Max(0.05f, ActiveConfig.TravelDuration);
	EscapeMotion->Rotation = EscapeDirection.Rotation();
	EscapeMotion->Distance = ResolvedTravelDistance;
	EscapeMotion->Height = FMath::Max(0.0f, ActiveConfig.ArcHeight);
	EscapeMotion->bDisableTimeout = false;
	EscapeMotion->FinishVelocityParams.Mode = ERootMotionFinishVelocityMode::SetVelocity;
	EscapeMotion->FinishVelocityParams.SetVelocity = FVector::ZeroVector;

	if (ActiveConfig.ArcHeight > 0.0f && Movement->IsMovingOnGround())
	{
		Movement->SetMovementMode(MOVE_Falling);
	}
	const uint16 RootMotionSourceId = Movement->ApplyRootMotionSource(EscapeMotion);
	if (RootMotionSourceId == static_cast<uint16>(ERootMotionSourceID::Invalid))
	{
		return false;
	}
	ActiveRootMotionSourceId = RootMotionSourceId;
	return true;
}

void UASBossSpiderCloseEscapeAbility::ApplyLockedFacing()
{
	AASMonsterCharacter* Monster = Cast<AASMonsterCharacter>(GetOwnerCharacter());
	if (IsValid(Monster) && !LockedFacing.IsNearlyZero())
	{
		Monster->SetActorRotation(LockedFacing.Rotation());
	}
}

void UASBossSpiderCloseEscapeAbility::BeginRecovery()
{
	AASMonsterCharacter* Monster = Cast<AASMonsterCharacter>(GetOwnerCharacter());
	if (!IsValid(Monster) || !bHasActiveConfig)
	{
		CancelEscape();
		return;
	}

	if (UCharacterMovementComponent* Movement = Monster->GetCharacterMovement())
	{
		if (ActiveRootMotionSourceId.IsSet())
		{
			Movement->RemoveRootMotionSourceByID(ActiveRootMotionSourceId.GetValue());
			ActiveRootMotionSourceId.Reset();
		}
		Movement->StopMovementImmediately();
	}
	if (ActiveConfig.CounterMontage)
	{
		CounterLandingDeadline = Monster->GetWorld()->GetTimeSeconds() + 1.0;
		TryStartLandingCounter();
		return;
	}

	RestoreCharacterMovement();
	if (ActiveConfig.RecoveryTime <= 0.0f)
	{
		FinishEscape();
		return;
	}

	Monster->GetWorldTimerManager().SetTimer(RecoveryTimerHandle, this,
		&ThisClass::FinishEscape, ActiveConfig.RecoveryTime, false);
}

void UASBossSpiderCloseEscapeAbility::TryStartLandingCounter()
{
	AASMonsterCharacter* Monster = Cast<AASMonsterCharacter>(GetOwnerCharacter());
	UCharacterMovementComponent* Movement = Monster ? Monster->GetCharacterMovement() : nullptr;
	UWorld* World = Monster ? Monster->GetWorld() : nullptr;
	if (!Movement || !World || Monster->IsDead() || !IsActive())
	{
		CancelEscape();
		return;
	}

	if (!Movement->IsMovingOnGround())
	{
		if (World->GetTimeSeconds() >= CounterLandingDeadline)
		{
			CancelEscape();
			return;
		}
		World->GetTimerManager().SetTimer(RecoveryTimerHandle, this,
			&ThisClass::TryStartLandingCounter, 0.02f, false);
		return;
	}

	RestoreCharacterMovement();
	UAnimMontage* Montage = ActiveConfig.CounterMontage.Get();
	float HitDelay = 0.0f;
	if (!ResolvePresentationHitDelay(Montage, NAME_None, 1.0f, HitDelay))
	{
		CancelEscape();
		return;
	}
	const float PlayRate = FMath::Clamp(HitDelay / 0.45f, 0.01f, 1.0f);
	HitDelay /= PlayRate;

	// 도약 중 유지한 정면을 그대로 예고한다. 이후 이동하는 플레이어를 다시 조준하지 않는다.
	ApplyLockedFacing();
	const FTransform IndicatorTransform(LockedFacing.Rotation(), Monster->GetActorLocation());
	AASMonsterAttackIndicatorActor* Indicator = World->SpawnActorDeferred<AASMonsterAttackIndicatorActor>(
		AASMonsterAttackIndicatorActor::StaticClass(), IndicatorTransform, Monster, nullptr,
		ESpawnActorCollisionHandlingMethod::AlwaysSpawn);
	if (!Indicator)
	{
		CancelEscape();
		return;
	}
	CounterIndicator = Indicator;
	Indicator->InitializeIndicator(EASMonsterAttackIndicatorShape::Sector, ActiveConfig.CounterRadius,
		0.0f, 0.0f, HitDelay, ActiveConfig.CounterAngleDegrees);
	Indicator->FinishSpawning(IndicatorTransform);

	CounterHitEventTask = UAbilityTask_WaitGameplayEvent::WaitGameplayEvent(
		this, ASGameplayTags::Event_Skill_Hit, nullptr, true, true);
	if (!CounterHitEventTask)
	{
		CancelEscape();
		return;
	}
	CounterHitEventTask->EventReceived.AddDynamic(this, &ThisClass::HandleCounterHit);
	CounterHitEventTask->ReadyForActivation();

	if (!PlayPresentationMontage(Montage, PlayRate))
	{
		CancelEscape();
		return;
	}

	const float MontageDuration = Montage->GetPlayLength() / FMath::Max(0.01f, FMath::Abs(PlayRate * Montage->RateScale));
	World->GetTimerManager().SetTimer(RecoveryTimerHandle, this, &ThisClass::FinishEscape,
		MontageDuration + FMath::Max(0.0f, ActiveConfig.RecoveryTime), false);
}

void UASBossSpiderCloseEscapeAbility::HandleCounterHit(FGameplayEventData Payload)
{
	(void)Payload;
	AASMonsterCharacter* Monster = Cast<AASMonsterCharacter>(GetOwnerCharacter());
	UAbilitySystemComponent* ASC = GetAbilitySystemComponentFromActorInfo();
	if (!IsActive() || !IsValid(Monster) || Monster->IsDead() || !ASC || !ASC->IsAnimatingAbility(this)
		|| ASC->GetCurrentMontage() != ActiveConfig.CounterMontage.Get())
	{
		return;
	}

	ClearCounterIndicator();
	UASCombatTargetSubsystem* CombatTargets = Monster->GetWorld()->GetSubsystem<UASCombatTargetSubsystem>();
	const FGameplayEffectSpecHandle DamageSpec = MakeOutgoingGameplayEffectSpec(
		ActiveConfig.CounterDamageEffectClass, GetAbilityLevel());
	if (!CombatTargets || !DamageSpec.IsValid())
	{
		return;
	}
	const float AttackPower = ASC->GetNumericAttribute(UASCombatAttributeSet::GetAttackPowerAttribute());
	DamageSpec.Data->SetSetByCallerMagnitude(ASGameplayTags::Data_Damage,
		-FMath::Max(0.0f, AttackPower * ActiveConfig.CounterAttackPowerScale));

	FASCombatTargetQuery Query;
	Query.Shape = EASCombatTargetShape::Cone;
	Query.SearchOrigin = Monster->GetActorLocation();
	Query.Direction = LockedFacing;
	Query.SearchRadius = ActiveConfig.CounterRadius;
	Query.AngleDegrees = ActiveConfig.CounterAngleDegrees;
	Query.Instigator = Monster;
	Query.Domain = EASCombatTargetDomain::ActorOnly;
	Query.bCanHitPlayers = true;

	FASCombatImpactContext ImpactContext;
	ImpactContext.Preset = EASImpactPreset::Standard;
	ImpactContext.HitLocation = Query.SearchOrigin;
	ImpactContext.HitDirection = LockedFacing;
	CombatTargets->ResolveAndApply(Query, MakeArrayView(&DamageSpec, 1), ImpactContext);
}

void UASBossSpiderCloseEscapeAbility::ClearCounterIndicator()
{
	if (AASMonsterAttackIndicatorActor* Indicator = CounterIndicator.Get())
	{
		Indicator->Destroy();
	}
	CounterIndicator.Reset();
}

void UASBossSpiderCloseEscapeAbility::FinishEscape()
{
	if (IsActive())
	{
		FinishComboStep(false);
	}
}

void UASBossSpiderCloseEscapeAbility::CancelEscape()
{
	if (IsActive())
	{
		FinishComboStep(true);
	}
}

void UASBossSpiderCloseEscapeAbility::CleanupEscape(const bool bWasCancelled)
{
	if (bCleanupComplete)
	{
		return;
	}
	bCleanupComplete = true;

	ClearCounterIndicator();
	if (CounterHitEventTask)
	{
		CounterHitEventTask->EndTask();
		CounterHitEventTask = nullptr;
	}
	CounterLandingDeadline = 0.0;

	if (AASMonsterCharacter* Monster = Cast<AASMonsterCharacter>(GetOwnerCharacter()))
	{
		Monster->GetWorldTimerManager().ClearTimer(MovementTimerHandle);
		Monster->GetWorldTimerManager().ClearTimer(RecoveryTimerHandle);
		Monster->GetWorldTimerManager().ClearTimer(FacingTimerHandle);
		if (UCharacterMovementComponent* Movement = Monster->GetCharacterMovement())
		{
			if (ActiveRootMotionSourceId.IsSet())
			{
				Movement->RemoveRootMotionSourceByID(ActiveRootMotionSourceId.GetValue());
			}
			Movement->StopMovementImmediately();
		}
	}
	ActiveRootMotionSourceId.Reset();
	RestoreCharacterMovement();
	RestoreAIFacing();
	EscapeTarget.Reset();
	bHasActiveConfig = false;
	OnCloseEscapeFinished(bWasCancelled);
}

void UASBossSpiderCloseEscapeAbility::StopAIMovement()
{
	AASMonsterCharacter* Monster = Cast<AASMonsterCharacter>(GetOwnerCharacter());
	if (AAIController* Controller = Monster ? Cast<AAIController>(Monster->GetController()) : nullptr)
	{
		Controller->StopMovement();
		Controller->ClearFocus(EAIFocusPriority::Gameplay);
	}
}

void UASBossSpiderCloseEscapeAbility::RestoreAIFacing()
{
	AASMonsterCharacter* Monster = Cast<AASMonsterCharacter>(GetOwnerCharacter());
	AAIController* Controller = Monster ? Cast<AAIController>(Monster->GetController()) : nullptr;
	if (!Controller)
	{
		return;
	}

	const UASMonsterTargetingComponent* Targeting = Monster->GetTargetingComponent();
	if (AActor* Target = Targeting ? Targeting->GetTargetActor() : nullptr)
	{
		Controller->SetFocus(Target);
	}
	else
	{
		Controller->ClearFocus(EAIFocusPriority::Gameplay);
	}
}

void UASBossSpiderCloseEscapeAbility::RestoreCharacterMovement()
{
	AASMonsterCharacter* Monster = Cast<AASMonsterCharacter>(GetOwnerCharacter());
	UCharacterMovementComponent* Movement = Monster ? Monster->GetCharacterMovement() : nullptr;
	if (!Movement || !bMovementModeChanged)
	{
		return;
	}

	// 도약 반격이 공중에서 취소되면 중력이 계속 적용되어 자연스럽게 착지한다.
	if (!ActiveConfig.CounterMontage || !Movement->IsFalling())
	{
		Movement->SetMovementMode(PreviousMovementMode, PreviousCustomMovementMode);
	}
	bMovementModeChanged = false;
}
