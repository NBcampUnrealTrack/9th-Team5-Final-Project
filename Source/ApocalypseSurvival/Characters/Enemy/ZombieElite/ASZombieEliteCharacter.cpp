#include "Characters/Enemy/ZombieElite/ASZombieEliteCharacter.h"

#include "AbilitySystemComponent.h"
#include "Animation/AnimInstance.h"
#include "Animation/AnimMontage.h"
#include "Characters/Enemy/AI/ASMonsterAIController.h"
#include "Characters/Enemy/Components/ASMonsterCombatComponent.h"
#include "Characters/Enemy/Components/ASMonsterTargetingComponent.h"
#include "Characters/Enemy/Data/ASMonsterTags.h"
#include "Components/SkeletalMeshComponent.h"
#include "Engine/World.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "Navigation/PathFollowingComponent.h"

AASZombieEliteCharacter::AASZombieEliteCharacter()
{
	PrimaryActorTick.bCanEverTick = true;
}

void AASZombieEliteCharacter::BeginPlay()
{
	Super::BeginPlay();
	SetActorTickEnabled(HasAuthority());
	if (HasAuthority() && (!GetController() || BoundLocomotionPath.IsValid()))
	{
		SetManagedCombatFacingEnabled(true);
	}
}

void AASZombieEliteCharacter::PossessedBy(AController* NewController)
{
	Super::PossessedBy(NewController);
	if (const AASMonsterAIController* AI = Cast<AASMonsterAIController>(NewController))
	{
		if (UPathFollowingComponent* Path = AI->GetPathFollowingComponent(); Path && !Path->PostProcessMove.IsBound())
		{
			Path->PostProcessMove.BindUObject(this, &ThisClass::AlignPathMovement);
			BoundLocomotionPath = Path;
			SetManagedCombatFacingEnabled(true);
			// The path request is constrained below. RVO could replace it with a transverse velocity afterward.
			GetCharacterMovement()->SetAvoidanceEnabled(false);
			return;
		}
	}
	SetManagedCombatFacingEnabled(false);
}

void AASZombieEliteCharacter::UnPossessed()
{
	UnbindPathFacing();
	Super::UnPossessed();
}

void AASZombieEliteCharacter::TeleportSucceeded(const bool bIsATest)
{
	Super::TeleportSucceeded(bIsATest);
	if (!bIsATest)
	{
		if (UASZombieEliteAnimInstance* Anim = Cast<UASZombieEliteAnimInstance>(GetMesh()->GetAnimInstance()))
		{
			Anim->ResetWalkPlants();
		}
	}
}

void AASZombieEliteCharacter::UnbindPathFacing()
{
	if (UPathFollowingComponent* Path = BoundLocomotionPath.Get(); Path && Path->PostProcessMove.IsBoundToObject(this))
	{
		Path->PostProcessMove.Unbind();
	}
	BoundLocomotionPath.Reset();
}

void AASZombieEliteCharacter::Tick(const float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	if (!HasAuthority() || IsLocomotionFacingLocked() || IsFollowingLocomotionPath()
		|| (GetController() && !BoundLocomotionPath.IsValid()))
	{
		return;
	}
	const AActor* Target = GetTargetingComponent()->GetTargetActor();
	const FVector Facing = IsValid(Target) ? Target->GetActorLocation() - GetActorLocation() : GetVelocity();
	ApplyLocomotionFacing(Facing, GetLocomotionTurnRateDegreesPerSecond());
}

float AASZombieEliteCharacter::GetLocomotionTurnRateDegreesPerSecond() const
{
	return LocomotionConfig.TurnRateDegreesPerSecond;
}

float AASZombieEliteCharacter::GetMoveFacingToleranceDegrees() const
{
	return LocomotionConfig.MoveFacingToleranceDegrees;
}

bool AASZombieEliteCharacter::IsFollowingLocomotionPath() const
{
	const UPathFollowingComponent* Path = BoundLocomotionPath.Get();
	return Path && Path->GetStatus() == EPathFollowingStatus::Moving;
}

bool AASZombieEliteCharacter::IsLocomotionFacingLocked() const
{
	const UAbilitySystemComponent* ASC = GetAbilitySystemComponent();
	return !ASC || IsDead() || IsHitReacting() || ASC->HasMatchingGameplayTag(ASGameplayTags::State_Monster_Attacking);
}

const AActor* AASZombieEliteCharacter::FindReadyAttackTarget(const AASMonsterAIController& AI) const
{
	const AActor* Target = GetTargetingComponent()->GetTargetActor();
	return IsValid(Target) && GetCombatComponent()->CanRequestAttack(Target) && AI.LineOfSightTo(Target)
		? Target : nullptr;
}

void AASZombieEliteCharacter::AlignPathMovement(UPathFollowingComponent* PathFollowing, FVector& DesiredMove)
{
	UCharacterMovementComponent* Movement = GetCharacterMovement();
	const FVector PathDirection = DesiredMove.GetSafeNormal2D();
	if (!Movement->IsMovingOnGround() || PathDirection.IsNearlyZero())
	{
		return;
	}

	if (!IsLocomotionFacingLocked())
	{
		const AASMonsterAIController* AI = Cast<AASMonsterAIController>(PathFollowing->GetOwner());
		const AActor* AttackTarget = AI ? FindReadyAttackTarget(*AI) : nullptr;
		const FVector Facing = AttackTarget ? AttackTarget->GetActorLocation() - GetActorLocation() : PathDirection;
		ApplyLocomotionFacing(Facing, GetLocomotionTurnRateDegreesPerSecond());
		const FVector Forward = GetActorForwardVector().GetSafeNormal2D();
		const double Alignment = FVector::DotProduct(Forward, PathDirection);
		const double MinAlignment = FMath::Cos(FMath::DegreesToRadians(GetMoveFacingToleranceDegrees()));
		if (!AttackTarget && Alignment >= MinAlignment)
		{
			// A forward gait cannot support sideways path velocity while the capsule is still turning.
			DesiredMove = Forward * FVector::DotProduct(DesiredMove, Forward);
			return;
		}
	}

	// Stop the old velocity while the body turns without forcing the navigation request to restart.
	TGuardValue<bool> KeepPath(Movement->GetNavMovementProperties()->bStopMovementAbortPaths, false);
	Movement->StopMovementImmediately();
	DesiredMove = FVector::ZeroVector;
}

void AASZombieEliteCharacter::RotateTowardFacing(const FVector& DesiredFacing, const float DegreesPerSecond)
{
	if (const AASMonsterAIController* AI = Cast<AASMonsterAIController>(GetController());
		AI && IsFollowingLocomotionPath() && !FindReadyAttackTarget(*AI))
	{
		return;
	}
	ApplyLocomotionFacing(DesiredFacing, DegreesPerSecond);
}

void AASZombieEliteCharacter::ApplyLocomotionFacing(const FVector& DesiredFacing, const float DegreesPerSecond)
{
	const float TurnRate = FMath::Min(DegreesPerSecond, GetLocomotionTurnRateDegreesPerSecond());
	if (!HasAuthority() || IsLocomotionFacingLocked() || TurnRate <= 0.0f
		|| DesiredFacing.SizeSquared2D() <= UE_SMALL_NUMBER || LastFacingFrame == GFrameCounter)
	{
		return;
	}
	LastFacingFrame = GFrameCounter;
	Super::RotateTowardFacing(DesiredFacing, TurnRate);
}

void AASZombieEliteCharacter::OnAbilitySystemInitialized()
{
	Super::OnAbilitySystemInitialized();
	if (!HitReactHandle.IsValid())
	{
		HitReactHandle = GetAbilitySystemComponent()->RegisterGameplayTagEvent(
			ASGameplayTags::State_Monster_HitReact, EGameplayTagEventType::NewOrRemoved)
			.AddUObject(this, &ThisClass::OnHitReactChanged);
	}
}

void AASZombieEliteCharacter::EndPlay(const EEndPlayReason::Type Reason)
{
	UnbindPathFacing();
	if (HitReactHandle.IsValid() && GetAbilitySystemComponent())
	{
		GetAbilitySystemComponent()->UnregisterGameplayTagEvent(HitReactHandle,
			ASGameplayTags::State_Monster_HitReact, EGameplayTagEventType::NewOrRemoved);
	}
	Super::EndPlay(Reason);
}

void AASZombieEliteCharacter::OnHitReactChanged(FGameplayTag, const int32 Count)
{
	if (Count > 0 && HitMontage && !IsDead())
	{
		if (UAnimInstance* Anim = GetMesh()->GetAnimInstance(); Anim && !Anim->IsAnyMontagePlaying())
		{
			Anim->Montage_Play(HitMontage);
		}
	}
}

void AASZombieEliteCharacter::HandleDeath()
{
	const bool bWasDead = IsDead();
	Super::HandleDeath();
	if (HasAuthority() && !bWasDead && IsDead() && DeathMontage && !IsActorBeingDestroyed())
	{
		MulticastPlayDeathMontage();
	}
}

void AASZombieEliteCharacter::MulticastPlayDeathMontage_Implementation()
{
	UAnimInstance* Anim = GetMesh()->GetAnimInstance();
	if (Anim && Anim->Montage_Play(DeathMontage) > 0.0f)
	{
		if (FAnimMontageInstance* Instance = Anim->GetActiveInstanceForMontage(DeathMontage))
		{
			// Keep the last death pose until the server despawns the corpse.
			Instance->bEnableAutoBlendOut = false;
		}
	}
}
