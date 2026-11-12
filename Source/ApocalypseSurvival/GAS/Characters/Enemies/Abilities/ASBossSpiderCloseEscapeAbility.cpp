#include "GAS/Characters/Enemies/Abilities/ASBossSpiderCloseEscapeAbility.h"

#include "AIController.h"
#include "Characters/Enemy/ASMonsterCharacter.h"
#include "Characters/Enemy/Components/ASMonsterCombatComponent.h"
#include "Characters/Enemy/Components/ASMonsterTargetingComponent.h"
#include "Characters/Enemy/Data/ASMonsterDefinition.h"
#include "Components/CapsuleComponent.h"
#include "Engine/World.h"
#include "GameFramework/RootMotionSource.h"
#include "GameplayAbilitySpec.h"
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

	for (const FGameplayTag& PatternId : CurrentSpec->DynamicAbilityTags)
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
	RestoreCharacterMovement();
	if (ActiveConfig.RecoveryTime <= 0.0f)
	{
		FinishEscape();
		return;
	}

	Monster->GetWorldTimerManager().SetTimer(RecoveryTimerHandle, this,
		&ThisClass::FinishEscape, ActiveConfig.RecoveryTime, false);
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

	Movement->SetMovementMode(PreviousMovementMode, PreviousCustomMovementMode);
	bMovementModeChanged = false;
}
