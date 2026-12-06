#include "Characters/Player/ASPlayerCharacter.h"

#include "Animation/AnimInstance.h"
#include "Animation/AnimMontage.h"
#include "Characters/Enemy/ZombieElite/ASZombieBruteCharacter.h"
#include "Components/CapsuleComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Core/Combat/ASCombatTargetSubsystem.h"
#include "Engine/World.h"
#include "GAS/ASAbilitySystemComponent.h"
#include "GAS/ASAbilityTags.h"
#include "GAS/Attributes/ASHealthAttributeSet.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "GameplayEffect.h"
#include "TimerManager.h"

namespace
{
	const FName ZombieThrowSourceName(TEXT("ZombieBruteThrow"));
	const FName SlamSupportBone(TEXT("pelvis"));
	const FName PlayerVisualTag(TEXT("EquipmentAttach"));
}

bool AASPlayerCharacter::CanBeZombieGrabbed() const
{
	const UAbilitySystemComponent* ASC = GetAbilitySystemComponent();
	return HasAuthority() && ASC && !IsDead() && !IsDowned() && !IsWebBound()
		&& GetKnockdownPhase() == EASKnockdownPhase::None
		&& !IsZombieGrabControlLocked()
		&& !ASC->HasMatchingGameplayTag(ASGameplayTags::State_GrabRecovery)
		&& !ASC->HasMatchingGameplayTag(ASGameplayTags::State_GrabImmunity);
}

bool AASPlayerCharacter::IsZombieGrabControlLocked() const
{
	const UAbilitySystemComponent* ASC = GetAbilitySystemComponent();
	return ASC && (ASC->HasMatchingGameplayTag(ASGameplayTags::State_Grabbed)
		|| ASC->HasMatchingGameplayTag(ASGameplayTags::State_GrabThrown));
}

bool AASPlayerCharacter::ShouldBlockZombieGrabDamage(const AActor* MonsterSource) const
{
	const UAbilitySystemComponent* ASC = GetAbilitySystemComponent();
	return ASC && (ASC->HasMatchingGameplayTag(ASGameplayTags::State_GrabRecovery)
		|| (ASC->HasMatchingGameplayTag(ASGameplayTags::State_Grabbed)
			&& (!MonsterSource || MonsterSource != ZombieGrabSource.Get())));
}

bool AASPlayerCharacter::BeginZombieGrab(AASZombieBruteCharacter& Grabber, const FVector& FeetOffset)
{
	const UCapsuleComponent* GrabberCapsule = Grabber.GetCapsuleComponent();
	if (!CanBeZombieGrabbed() || GetAttachParentActor() || !GrabberCapsule)
	{
		return false;
	}

	const FRotator GrabberYaw(0.0, Grabber.GetActorRotation().Yaw, 0.0);
	FVector Ground = Grabber.GetActorLocation() + GrabberYaw.RotateVector(FVector(FeetOffset.X, FeetOffset.Y, 0.0));
	Ground.Z -= GrabberCapsule->GetScaledCapsuleHalfHeight();
	const UCharacterMovementComponent* GrabberMovement = Grabber.GetCharacterMovement();
	const FVector Step = FVector::UpVector * GrabberMovement->MaxStepHeight;
	FCollisionQueryParams FloorQuery(SCENE_QUERY_STAT(ZombieGrabFloor), false, &Grabber);
	FloorQuery.AddIgnoredActor(this);
	FHitResult Floor;
	if (GetWorld()->LineTraceSingleByChannel(Floor, Ground + Step, Ground - Step,
		GrabberCapsule->GetCollisionObjectType(), FloorQuery) && GrabberMovement->IsWalkable(Floor))
	{
		Ground.Z = Floor.ImpactPoint.Z;
	}

	if (!AttachToComponent(Grabber.GetCapsuleComponent(), FAttachmentTransformRules::KeepWorldTransform))
	{
		return false;
	}

	ZombieGrabSource = &Grabber;
	const FVector HeldLocation = Ground + FVector::UpVector * (GetCapsuleComponent()->GetScaledCapsuleHalfHeight() + FeetOffset.Z);
	const FRotator HeldRotation(0.0, GrabberYaw.Yaw + 180.0, 0.0);
	SetActorLocationAndRotation(HeldLocation, HeldRotation, false, nullptr, ETeleportType::TeleportPhysics);

	UAbilitySystemComponent* ASC = GetAbilitySystemComponent();
	FGameplayTagContainer SurvivingTags(ASGameplayTags::Ability_Behavior_SurvivesDeath);
	ASC->CancelAbilities(nullptr, &SurvivingTags);
	ASC->AddLooseGameplayTag(ASGameplayTags::State_Grabbed, 1, EGameplayTagReplicationState::TagAndCountToAll);
	ForceNetUpdate();
	UE_LOG(LogTemp, Display, TEXT("[ZombieFix01] Attach Frame=%llu Player=%s Offset=%s Pitch=%.2f Roll=%.2f"),
		GFrameCounter, *GetName(), *FeetOffset.ToCompactString(), HeldRotation.Pitch, HeldRotation.Roll);
	return true;
}

void AASPlayerCharacter::BeginZombieGrabLift(const AActor& Grabber, const float HeightDelta, const float Duration)
{
	const USceneComponent* Parent = GetRootComponent()->GetAttachParent();
	if (!HasAuthority() || ZombieGrabSource.Get() != &Grabber || !Parent || Parent->GetOwner() != &Grabber
		|| HeightDelta <= UE_KINDA_SMALL_NUMBER || Duration <= UE_KINDA_SMALL_NUMBER)
	{
		return;
	}

	GetWorldTimerManager().ClearTimer(ZombieGrabLiftTimer);
	ZombieGrabLiftStart = GetRootComponent()->GetRelativeLocation();
	ZombieGrabLiftOffset = Parent->GetComponentTransform().InverseTransformVector(FVector::UpVector * HeightDelta);
	ZombieGrabLiftStartTime = GetWorld()->GetTimeSeconds();
	ZombieGrabLiftDuration = Duration;
	ZombieGrabLiftTimer = GetWorldTimerManager().SetTimerForNextTick(this, &ThisClass::TickZombieGrabLift);
	UE_LOG(LogTemp, Display, TEXT("[ZombieBrute] LiftStart Player=%s Frame=%llu HeightDelta=%.2f Duration=%.3f"),
		*GetName(), GFrameCounter, HeightDelta, Duration);
}

void AASPlayerCharacter::TickZombieGrabLift()
{
	const AActor* Grabber = ZombieGrabSource.Get();
	if (!Grabber || GetAttachParentActor() != Grabber)
	{
		return;
	}

	const double Elapsed = GetWorld()->GetTimeSeconds() - ZombieGrabLiftStartTime;
	const double Progress = FMath::Clamp(Elapsed / ZombieGrabLiftDuration, 0.0, 1.0);
	const double Alpha = FMath::SmoothStep(0.0, 1.0, Progress);
	GetRootComponent()->SetRelativeLocation(ZombieGrabLiftStart + ZombieGrabLiftOffset * Alpha,
		false, nullptr, ETeleportType::TeleportPhysics);
	ForceNetUpdate();
	if (Progress < 1.0)
	{
		ZombieGrabLiftTimer = GetWorldTimerManager().SetTimerForNextTick(this, &ThisClass::TickZombieGrabLift);
	}
	else
	{
		UE_LOG(LogTemp, Display, TEXT("[ZombieBrute] LiftEnd Player=%s Frame=%llu Elapsed=%.3f"),
			*GetName(), GFrameCounter, Elapsed);
	}
}

void AASPlayerCharacter::PlayZombieGrabHeldPose(UAnimMontage* Montage, const float Duration)
{
	if (HasAuthority() && ZombieGrabSource.IsValid() && Montage && Duration > 0.0f)
	{
		const float Rate = Montage->GetPlayLength() / (Duration * FMath::Max(Montage->RateScale, UE_SMALL_NUMBER));
		MulticastPlayZombieGrabHeldPose(Montage, Rate, GetServerTimeSeconds());
	}
}

void AASPlayerCharacter::PlayZombieGrabStruggle(UAnimMontage* Montage)
{
	if (HasAuthority() && ZombieGrabSource.IsValid() && Montage)
	{
		MulticastPlayZombieGrabStruggle(Montage, GetServerTimeSeconds());
	}
}

void AASPlayerCharacter::EndZombieGrab(const AActor& Grabber, const float ImmunityDuration)
{
	UAbilitySystemComponent* ASC = GetAbilitySystemComponent();
	if (!HasAuthority() || !ASC || ZombieGrabSource.Get(true) != &Grabber)
	{
		return;
	}

	MulticastReleaseZombieGrab(false, nullptr, 1.0f, GetServerTimeSeconds(), GetActorRotation().Yaw, 0.0f,
		false);
	FinishZombieGrab(ImmunityDuration);
}

void AASPlayerCharacter::FinishZombieGrab(const float ImmunityDuration)
{
	UAbilitySystemComponent* ASC = GetAbilitySystemComponent();
	GetWorldTimerManager().ClearTimer(ZombieGrabLiftTimer);
	ZombieGrabSource.Reset();
	if (ImmunityDuration > 0.0f)
	{
		ASC->AddLooseGameplayTag(ASGameplayTags::State_GrabImmunity, 1, EGameplayTagReplicationState::TagAndCountToAll);
		bZombieGrabImmunityActive = true;
		GetWorldTimerManager().SetTimer(ZombieGrabImmunityTimer, this, &ThisClass::ClearZombieGrabImmunity, ImmunityDuration, false);
	}
	ASC->RemoveLooseGameplayTag(ASGameplayTags::State_Grabbed, 1, EGameplayTagReplicationState::TagAndCountToAll);
	ForceNetUpdate();
}

void AASPlayerCharacter::ClearZombieGrabImmunity()
{
	if (bZombieGrabImmunityActive)
	{
		if (UAbilitySystemComponent* ASC = GetAbilitySystemComponent())
		{
			ASC->RemoveLooseGameplayTag(ASGameplayTags::State_GrabImmunity, 1, EGameplayTagReplicationState::TagAndCountToAll);
		}
		bZombieGrabImmunityActive = false;
	}
}

void AASPlayerCharacter::StartZombieGrabRecovery(const float RecoveryTail)
{
	UAbilitySystemComponent* ASC = GetAbilitySystemComponent();
	if (!HasAuthority() || !ASC || IsDead() || IsDowned() || GetKnockdownPhase() == EASKnockdownPhase::None)
	{
		return;
	}
	GetWorldTimerManager().ClearTimer(ZombieGrabRecoveryTimer);
	ZombieGrabRecoveryTail = FMath::Max(RecoveryTail, 0.0f);
	if (!bZombieGrabRecoveryActive)
	{
		bZombieGrabRecoveryActive = true;
		ASC->AddLooseGameplayTag(ASGameplayTags::State_GrabRecovery, 1, EGameplayTagReplicationState::TagAndCountToAll);
		UE_LOG(LogTemp, Display, TEXT("[ZombieFix02] GrabRecoveryStart Frame=%llu Player=%s"), GFrameCounter, *GetName());
	}
}

void AASPlayerCharacter::FinishZombieGrabRecovery()
{
	if (!HasAuthority() || !bZombieGrabRecoveryActive || GetWorldTimerManager().IsTimerActive(ZombieGrabRecoveryTimer))
	{
		return;
	}
	if (IsDead() || IsDowned() || ZombieGrabRecoveryTail <= 0.0f)
	{
		ClearZombieGrabRecovery();
		return;
	}
	GetWorldTimerManager().SetTimer(ZombieGrabRecoveryTimer, this, &ThisClass::ClearZombieGrabRecovery,
		ZombieGrabRecoveryTail, false);
}

void AASPlayerCharacter::ClearZombieGrabRecovery()
{
	GetWorldTimerManager().ClearTimer(ZombieGrabRecoveryTimer);
	if (!bZombieGrabRecoveryActive)
	{
		return;
	}
	bZombieGrabRecoveryActive = false;
	if (UAbilitySystemComponent* ASC = GetAbilitySystemComponent())
	{
		ASC->RemoveLooseGameplayTag(ASGameplayTags::State_GrabRecovery, 1, EGameplayTagReplicationState::TagAndCountToAll);
	}
	UE_LOG(LogTemp, Display, TEXT("[ZombieFix02] GrabRecoveryEnd Frame=%llu Player=%s"), GFrameCounter, *GetName());
}

void AASPlayerCharacter::BindZombieGrabEvents(UAbilitySystemComponent& ASC)
{
	ZombieGrabbedChangedHandle = ASC.RegisterGameplayTagEvent(ASGameplayTags::State_Grabbed)
		.AddUObject(this, &ThisClass::HandleZombieGrabbedChanged);
	ZombieThrownChangedHandle = ASC.RegisterGameplayTagEvent(ASGameplayTags::State_GrabThrown)
		.AddUObject(this, &ThisClass::HandleZombieThrownChanged);
	if (ASC.HasMatchingGameplayTag(ASGameplayTags::State_Grabbed))
	{
		HandleZombieGrabbedChanged(ASGameplayTags::State_Grabbed, 1);
	}
	if (ASC.HasMatchingGameplayTag(ASGameplayTags::State_GrabThrown))
	{
		HandleZombieThrownChanged(ASGameplayTags::State_GrabThrown, 1);
	}
}

void AASPlayerCharacter::UnbindZombieGrabEvents(UAbilitySystemComponent& ASC)
{
	if (ZombieGrabbedChangedHandle.IsValid())
	{
		ASC.UnregisterGameplayTagEvent(ZombieGrabbedChangedHandle, ASGameplayTags::State_Grabbed);
	}
	if (ZombieThrownChangedHandle.IsValid())
	{
		ASC.UnregisterGameplayTagEvent(ZombieThrownChangedHandle, ASGameplayTags::State_GrabThrown);
	}
	ZombieGrabbedChangedHandle.Reset();
	ZombieThrownChangedHandle.Reset();
}

void AASPlayerCharacter::HandleZombieGrabbedChanged(FGameplayTag, const int32 Count)
{
	RefreshMonsterTargetingRegistration();
	if (HasAuthority())
	{
		UE_LOG(LogTemp, Display, TEXT("[ZombieFix02] GrabTargetability Frame=%llu Player=%s Targetable=%d"),
			GFrameCounter, *GetName(), IsMonsterTargetable_Implementation());
	}
	UCharacterMovementComponent* Move = GetCharacterMovement();
	UCapsuleComponent* Capsule = GetCapsuleComponent();
	if (Count > 0 && !IsDead() && !IsDowned())
	{
		bTurningToYaw = false;
		StopMovementKeepHeldMove();
		Move->DisableMovement();
		if (!SavedZombieGrabCollision.IsSet())
		{
			SavedZombieGrabCollision = Capsule->GetCollisionEnabled();
			Capsule->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		}
		return;
	}

	if (SavedZombieGrabCollision.IsSet())
	{
		if (!IsDead())
		{
			Capsule->SetCollisionEnabled(SavedZombieGrabCollision.GetValue());
		}
		SavedZombieGrabCollision.Reset();
	}
	if (HasAuthority() && !IsDead() && !IsDowned() && !IsWebBound())
	{
		Move->SetMovementMode(bZombieGrabReleaseGrounded ? MOVE_Walking : MOVE_Falling);
	}
}

void AASPlayerCharacter::HandleZombieThrownChanged(FGameplayTag, const int32 Count)
{
	if (Count > 0)
	{
		bTurningToYaw = false;
		StopMovementKeepHeldMove();
	}
}

void AASPlayerCharacter::StopZombieGrabStruggle()
{
	if (UAnimInstance* Anim = GetMesh()->GetAnimInstance())
	{
		if (UAnimMontage* Montage = LocalZombieGrabMontage.Get())
		{
			Anim->Montage_Stop(0.0f, Montage);
		}
	}
	LocalZombieGrabMontage.Reset();
}

float AASPlayerCharacter::PlaySynchronizedZombieMontage(UAnimMontage* Montage, const float Rate, const float StartServerTime)
{
	UAnimInstance* Anim = GetMesh()->GetAnimInstance();
	if (!Anim || !Montage)
	{
		return 0.0f;
	}

	const float Age = FMath::Max(0.0f, GetServerTimeSeconds() - StartServerTime);
	const float StartPosition = Age * Rate * Montage->RateScale;
	return StartPosition < Montage->GetPlayLength()
		? Anim->Montage_Play(Montage, Rate, EMontagePlayReturnType::MontageLength, StartPosition, false) : 0.0f;
}

void AASPlayerCharacter::MulticastPlayZombieGrabStruggle_Implementation(UAnimMontage* Montage, const float StartServerTime)
{
	if (IsDead() || IsDowned())
	{
		return;
	}

	StopZombieGrabStruggle();
	const bool bPlayed = PlaySynchronizedZombieMontage(Montage, 1.0f, StartServerTime) > 0.0f;
	if (bPlayed)
	{
		LocalZombieGrabMontage = Montage;
	}
	UE_LOG(LogTemp, Display, TEXT("[ZombieFix01] Struggle Frame=%llu Player=%s Time=%.4f Montage=%s Played=%d"),
		GFrameCounter, *GetName(), StartServerTime, *GetNameSafe(Montage), bPlayed);
}

void AASPlayerCharacter::MulticastPlayZombieGrabHeldPose_Implementation(UAnimMontage* Montage, const float Rate,
	const float StartServerTime)
{
	if (IsDead() || IsDowned())
	{
		return;
	}
	StopZombieGrabStruggle();
	if (PlaySynchronizedZombieMontage(Montage, Rate, StartServerTime) > 0.0f)
	{
		LocalZombieGrabMontage = Montage;
		if (GetNetMode() != NM_DedicatedServer)
		{
			GetMesh()->TickAnimation(0.0f, false);
			GetMesh()->RefreshBoneTransforms();
		}
		UE_LOG(LogTemp, Display, TEXT("[ZombieBrute] HeldPose Player=%s Montage=%s Frame=%llu"),
			*GetName(), *GetNameSafe(Montage), GFrameCounter);
	}
}

void AASPlayerCharacter::BeginZombieThrow(const AActor& Grabber, const float ImmunityDuration,
	const FVector& Direction, const float Distance, const float Height, const float FlightDuration,
	const FGameplayEffectSpecHandle& LandingEffect, const float KnockdownDuration, UAnimMontage* ThrownMontage,
	const float VisualPitchDegrees, UAnimMontage* GetUpMontage, const float RecoveryTail)
{
	UAbilitySystemComponent* ASC = GetAbilitySystemComponent();
	if (!HasAuthority() || !ASC || ZombieGrabSource.Get(true) != &Grabber)
	{
		return;
	}

	if (!LandingEffect.IsValid() || IsDead() || IsDowned())
	{
		EndZombieGrab(Grabber, ImmunityDuration);
		return;
	}

	ZombieThrowOrigin = GetActorLocation();
	ZombieThrowDirection = Direction;
	ZombieThrowLandingEffect = LandingEffect;
	ZombieThrowKnockdownDuration = KnockdownDuration;
	PendingZombieThrowGetUpMontage = GetUpMontage;
	PendingZombieThrowRecoveryTail = RecoveryTail;
	ASC->AddLooseGameplayTag(ASGameplayTags::State_GrabThrown, 1, EGameplayTagReplicationState::TagAndCountToAll);
	const float Rate = ThrownMontage && FlightDuration > 0.0f
		? ThrownMontage->GetPlayLength() / (FlightDuration * FMath::Max(ThrownMontage->RateScale, UE_SMALL_NUMBER)) : 1.0f;
	MulticastReleaseZombieGrab(true, ThrownMontage, Rate, GetServerTimeSeconds(), (-Direction).Rotation().Yaw,
		FMath::Clamp(VisualPitchDegrees, 0.0f, 20.0f), false);
	FinishZombieGrab(ImmunityDuration);
	if (!StartKnockback(Direction, Distance, Height, FlightDuration, 0.0f, true, ZombieThrowSourceName))
	{
		ResolveZombieThrowLanding();
		return;
	}
	UE_LOG(LogTemp, Display, TEXT("[ZombieBrute] ThrowStart Player=%s Distance=%.0f Origin=%s Direction=%s"),
		*GetName(), Distance, *ZombieThrowOrigin.ToCompactString(), *Direction.ToCompactString());
}

bool AASPlayerCharacter::BeginZombieGrabSlamDescent(const AASZombieBruteCharacter& Grabber, const float Duration)
{
	const USceneComponent* Parent = GetRootComponent()->GetAttachParent();
	if (!HasAuthority() || ZombieGrabSource.Get() != &Grabber || !Parent || Parent->GetOwner() != &Grabber
		|| Duration <= UE_KINDA_SMALL_NUMBER || IsDead() || IsDowned())
	{
		return false;
	}

	const UCapsuleComponent* Capsule = GetCapsuleComponent();
	const FVector Start = GetActorLocation();
	const double GrabberFloor = Grabber.GetActorLocation().Z - Grabber.GetCapsuleComponent()->GetScaledCapsuleHalfHeight();
	const FVector End(Start.X, Start.Y, GrabberFloor + Capsule->GetScaledCapsuleHalfHeight() - GetCharacterMovement()->MaxStepHeight);
	FCollisionQueryParams Params(SCENE_QUERY_STAT(ZombieGrabSlamFloor), false, this);
	Params.AddIgnoredActor(&Grabber);
	FHitResult Floor;
	if (End.Z >= Start.Z || !GetWorld()->SweepSingleByChannel(Floor, Start, End, FQuat::Identity,
		Capsule->GetCollisionObjectType(), Capsule->GetCollisionShape(), Params,
		FCollisionResponseParams(Capsule->GetCollisionResponseToChannels()))
		|| Floor.bStartPenetrating || !GetCharacterMovement()->IsWalkable(Floor))
	{
		return false;
	}

	GetWorldTimerManager().ClearTimer(ZombieGrabLiftTimer);
	const double WalkingFloorDistance = (UCharacterMovementComponent::MIN_FLOOR_DIST
		+ UCharacterMovementComponent::MAX_FLOOR_DIST) * 0.5;
	const FVector LandingCenter = Floor.Location + FVector::UpVector * WalkingFloorDistance;
	ZombieSlamStartOffset = GetRootComponent()->GetRelativeLocation();
	ZombieSlamLandingOffset = Parent->GetComponentTransform().InverseTransformPosition(LandingCenter);
	MulticastPlayZombieGrabSlamDescent(Duration, GetServerTimeSeconds(), Floor.ImpactPoint, Floor.ImpactNormal,
		Grabber.GetGrabSlamTorsoDepth());
	return bLocalZombieSlamDescending;
}

void AASPlayerCharacter::MulticastPlayZombieGrabSlamDescent_Implementation(const float Duration, const float StartServerTime,
	const FVector FloorPoint, const FVector FloorNormal, const float TorsoDepth)
{
	UAnimInstance* Anim = GetMesh()->GetAnimInstance();
	if (!Anim || !KnockdownMontage || IsDead() || IsDowned())
	{
		return;
	}
	const int32 LieSection = KnockdownMontage->GetSectionIndex(KnockdownLieSection);
	if (LieSection == INDEX_NONE)
	{
		return;
	}
	const float LiePosition = KnockdownMontage->GetAnimCompositeSection(LieSection).GetTime();
	const float TransmissionTime = FMath::Max(0.0f, GetServerTimeSeconds() - StartServerTime);
	FAlphaBlendArgs Blend(FMath::Max(0.0f, Duration - TransmissionTime));
	Blend.BlendOption = EAlphaBlendOption::Linear;
	// Crossfade to the grounded pose while attached. The regular fall clip includes airborne kicks and a rebound.
	if (Anim->Montage_PlayWithBlendIn(KnockdownMontage, Blend, 1.0f, EMontagePlayReturnType::MontageLength, LiePosition)
		<= 0.0f)
	{
		return;
	}
	if (UAnimMontage* HeldMontage = LocalZombieGrabMontage.Get(); HeldMontage && HeldMontage->GetGroupName() != KnockdownMontage->GetGroupName())
	{
		Anim->Montage_StopWithBlendOut(Blend, HeldMontage);
	}
	Anim->Montage_SetPlayRate(KnockdownMontage, 0.0f);
	LocalZombieGrabMontage = KnockdownMontage;
	ZombieSlamImpactPoint = FloorPoint;
	ZombieSlamSurfaceNormal = FloorNormal;
	ZombieSlamTorsoDepth = TorsoDepth;
	ZombieSlamStartServerTime = StartServerTime;
	ZombieSlamDescentDuration = Duration;
	const USkeletalMeshComponent* Visual = FindComponentByTag<USkeletalMeshComponent>(PlayerVisualTag);
	const USkeletalMeshComponent* SupportMesh = Visual && Visual->DoesSocketExist(SlamSupportBone) ? Visual : GetMesh();
	ZombieSlamStartPelvisHeight = FVector::DotProduct(SupportMesh->GetSocketLocation(SlamSupportBone) - FloorPoint, FloorNormal);
	bLocalZombieSlamDescending = true;
}

float AASPlayerCharacter::GetZombieSlamPresentationOffset() const
{
	if (ZombieSlamTorsoDepth <= 0.0f || ZombieSlamSurfaceNormal.Z <= UE_SMALL_NUMBER
		|| (!bLocalZombieSlamDescending && GetKnockdownPhase() != EASKnockdownPhase::Lying))
	{
		return 0.0f;
	}
	const USkeletalMeshComponent* Visual = FindComponentByTag<USkeletalMeshComponent>(PlayerVisualTag);
	const USkeletalMeshComponent* SupportMesh = Visual && Visual->DoesSocketExist(SlamSupportBone) ? Visual : GetMesh();
	if (!SupportMesh->DoesSocketExist(SlamSupportBone))
	{
		return 0.0f;
	}
	const FVector Pelvis = SupportMesh->GetSocketLocation(SlamSupportBone);
	const double HeightAboveFloor = FVector::DotProduct(Pelvis - ZombieSlamImpactPoint, ZombieSlamSurfaceNormal);
	const double GroundedHeight = ZombieSlamTorsoDepth + UCharacterMovementComponent::MIN_FLOOR_DIST;
	if (bLocalZombieSlamDescending)
	{
		// Keep the visible pelvis on the slam trajectory when ground IK begins changing the evaluated pose.
		const float Progress = FMath::Clamp((GetServerTimeSeconds() - ZombieSlamStartServerTime) / ZombieSlamDescentDuration,
			0.0f, 1.0f);
		const double DesiredHeight = FMath::Lerp(ZombieSlamStartPelvisHeight, GroundedHeight, FMath::Square(Progress));
		return static_cast<float>((DesiredHeight - HeightAboveFloor) / ZombieSlamSurfaceNormal.Z);
	}
	return static_cast<float>(FMath::Max(0.0, GroundedHeight - HeightAboveFloor) / ZombieSlamSurfaceNormal.Z);
}

bool AASPlayerCharacter::UpdateZombieGrabSlamDescent(const AASZombieBruteCharacter& Grabber, const float Progress)
{
	if (!HasAuthority() || !bLocalZombieSlamDescending || ZombieGrabSource.Get() != &Grabber
		|| GetAttachParentActor() != &Grabber || IsDead() || IsDowned())
	{
		return false;
	}
	const float Alpha = FMath::Square(Progress);
	GetRootComponent()->SetRelativeLocation(FMath::Lerp(ZombieSlamStartOffset, ZombieSlamLandingOffset, Alpha));
	ForceNetUpdate();
	return true;
}

bool AASPlayerCharacter::SlamZombieGrab(const AASZombieBruteCharacter& Grabber, const float ImmunityDuration,
	const FGameplayEffectSpecHandle& LandingEffect, const float LyingDuration, const float RecoveryTail, FVector& OutImpactLocation)
{
	UAbilitySystemComponent* ASC = GetAbilitySystemComponent();
	if (!HasAuthority() || !ASC || ZombieGrabSource.Get() != &Grabber)
	{
		return false;
	}
	if (!LandingEffect.IsValid() || !bLocalZombieSlamDescending || IsDead() || IsDowned()
		|| GetAttachParentActor() != &Grabber || !GetRootComponent()->GetRelativeLocation().Equals(ZombieSlamLandingOffset))
	{
		EndZombieGrab(Grabber, ImmunityDuration);
		return false;
	}

	OutImpactLocation = ZombieSlamImpactPoint;
	UE_LOG(LogTemp, Display, TEXT("[ZombieFix02] GrabSlamContact Frame=%llu Player=%s Ground=%s Attached=%d"),
		GFrameCounter, *GetName(), *OutImpactLocation.ToCompactString(), GetAttachParentActor() == &Grabber);
	MulticastReleaseZombieGrab(false, nullptr, 1.0f, GetServerTimeSeconds(), GetActorRotation().Yaw, 0.0f, true);
	{
		TGuardValue<bool> GroundedRelease(bZombieGrabReleaseGrounded, true);
		FinishZombieGrab(ImmunityDuration);
	}

	const FGameplayAttribute Health = UASHealthAttributeSet::GetHealthAttribute();
	const float Before = ASC->GetNumericAttribute(Health);
	{
		// The contact pose already provides the landing reaction. Keep the hit feedback and omit the additive flinch.
		TGuardValue<bool> SuppressHitAnimation(bApplyingZombieSlamDamage, true);
		UASCombatTargetSubsystem::ApplyEffectSpecToActor(LandingEffect, this);
	}
	const float Damage = Before - ASC->GetNumericAttribute(Health);
	FASCombatImpactContext Impact;
	Impact.Preset = EASImpactPreset::Knockdown;
	Impact.PlayerReactionDurationOverride = LyingDuration;
	ApplyImpactReactionInternal(Impact, true, LyingDuration);
	StartZombieGrabRecovery(RecoveryTail);
	UE_LOG(LogTemp, Display, TEXT("[ZombieFix02] GrabSlamLanded Frame=%llu Player=%s Damage=%.2f Ground=%s"),
		GFrameCounter, *GetName(), Damage, *OutImpactLocation.ToCompactString());
	return true;
}

void AASPlayerCharacter::OnRep_AttachmentReplication()
{
	// Grab release is carried by the reliable presentation RPC, including interruptions.
	// Do not render a detach from the attachment snapshot before the release animation arrives.
	const AActor* Parent = GetAttachParentActor();
	if (!GetAttachmentReplication().AttachParent && Parent && Parent->IsA<AASZombieBruteCharacter>())
	{
		return;
	}
	Super::OnRep_AttachmentReplication();
}

void AASPlayerCharacter::MulticastReleaseZombieGrab_Implementation(const bool bThrown, UAnimMontage* Montage,
	const float Rate, const float StartServerTime, const float FacingYaw, const float VisualPitchDegrees,
	const bool bSlammed)
{
	if (bSlammed)
	{
		LocalZombieGrabMontage.Reset();
	}
	else if (bThrown && !IsDead() && !IsDowned())
	{
		StopZombieGrabStruggle();
		const bool bPlayed = PlaySynchronizedZombieMontage(Montage, Rate, StartServerTime) > 0.0f;
		if (bPlayed && GetNetMode() != NM_DedicatedServer)
		{
			LocalZombieGrabMontage = Montage;
			// Hold timers can fire after the mesh tick. Publish the release pose before unlinking the capsule.
			GetMesh()->TickAnimation(0.0f, false);
			GetMesh()->RefreshBoneTransforms();
		}
		UE_LOG(LogTemp, Display, TEXT("[ZombieFix01] ThrowMontage Frame=%llu Player=%s Montage=%s Played=%d Attached=%d"),
			GFrameCounter, *GetName(), *GetNameSafe(Montage), bPlayed, GetAttachParentActor() != nullptr);
	}
	else
	{
		StopZombieGrabStruggle();
	}
	if (!bSlammed)
	{
		ZombieSlamTorsoDepth = 0.0f;
	}
	bLocalZombieSlamDescending = false;

	const AActor* Parent = GetAttachParentActor();
	if (Parent && Parent->IsA<AASZombieBruteCharacter>())
	{
		DetachFromActor(FDetachmentTransformRules::KeepWorldTransform);
	}
	if (bSlammed)
	{
		UE_LOG(LogTemp, Display, TEXT("[ZombieFix02] GrabSlamDetach Frame=%llu Player=%s"), GFrameCounter, *GetName());
	}
	else if (bThrown)
	{
		SetActorRotation(FRotator(0.0, FacingYaw, 0.0), ETeleportType::TeleportPhysics);
		const FQuat MeshRotation = GetBaseRotationOffset();
		SavedZombieThrowMeshRotation = MeshRotation.Rotator();
		SetZombieThrowMeshRotation((FRotator(VisualPitchDegrees, 0.0, 0.0).Quaternion() * MeshRotation).Rotator());
		UE_LOG(LogTemp, Display, TEXT("[ZombieFix01] Detach Frame=%llu Player=%s Lean=%.2f"),
			GFrameCounter, *GetName(), VisualPitchDegrees);
	}
}

void AASPlayerCharacter::SetZombieThrowMeshRotation(const FRotator& Rotation)
{
	// CharacterMovement uses this offset for network smoothing as well as its local mesh update.
	CacheInitialMeshOffset(GetBaseTranslationOffset(), Rotation);
	GetMesh()->SetRelativeRotation(Rotation);
}

void AASPlayerCharacter::MulticastClearZombieThrowPresentation_Implementation()
{
	StopZombieGrabStruggle();
	if (SavedZombieThrowMeshRotation.IsSet())
	{
		SetZombieThrowMeshRotation(SavedZombieThrowMeshRotation.GetValue());
		SavedZombieThrowMeshRotation.Reset();
		UE_LOG(LogTemp, Display, TEXT("[ZombieFix01] RestoreLean Frame=%llu Player=%s Lean=0"),
			GFrameCounter, *GetName());
	}
}

void AASPlayerCharacter::ResolveZombieThrowLanding()
{
	const FGameplayEffectSpecHandle LandingEffect = ZombieThrowLandingEffect;
	const float KnockdownDuration = ZombieThrowKnockdownDuration;
	const float Distance = FVector::Dist2D(ZombieThrowOrigin, GetActorLocation());
	const float ForwardDistance = FVector::DotProduct(ZombieThrowDirection, GetActorLocation() - ZombieThrowOrigin);
	UAnimMontage* GetUpMontage = PendingZombieThrowGetUpMontage;
	const float RecoveryTail = PendingZombieThrowRecoveryTail;
	ClearZombieThrow();

	UAbilitySystemComponent* ASC = GetAbilitySystemComponent();
	if (!ASC || IsDead() || IsDowned())
	{
		return;
	}
	const FGameplayAttribute Health = UASHealthAttributeSet::GetHealthAttribute();
	const float Before = ASC->GetNumericAttribute(Health);
	UASCombatTargetSubsystem::ApplyEffectSpecToActor(LandingEffect, this);
	const float Damage = Before - ASC->GetNumericAttribute(Health);
	ApplyZombieGrabKnockdown(KnockdownDuration, RecoveryTail);
	if (GetKnockdownPhase() == EASKnockdownPhase::Falling)
	{
		PendingZombieThrowGetUpMontage = GetUpMontage;
	}
	UE_LOG(LogTemp, Display, TEXT("[ZombieBrute] ThrowLanded Player=%s Distance=%.1f Forward=%.1f Damage=%.0f"),
		*GetName(), Distance, ForwardDistance, Damage);
}

void AASPlayerCharacter::PlayZombieThrowGetUp()
{
	UAnimMontage* Montage = PendingZombieThrowGetUpMontage;
	PendingZombieThrowGetUpMontage = nullptr;
	if (Montage && ActiveKnockdownTiming.GetUpDuration > UE_KINDA_SMALL_NUMBER)
	{
		MulticastPlayZombieThrowGetUp(Montage, ActiveKnockdownTiming.GetUpDuration, GetServerTimeSeconds());
	}
}

void AASPlayerCharacter::MulticastPlayZombieThrowGetUp_Implementation(UAnimMontage* Montage, const float Duration,
	const float StartServerTime)
{
	if (!Montage || Duration <= UE_KINDA_SMALL_NUMBER || IsDead() || IsDowned())
	{
		return;
	}
	const float Rate = Montage->GetPlayLength() / (Duration * FMath::Max(Montage->RateScale, UE_SMALL_NUMBER));
	if (PlaySynchronizedZombieMontage(Montage, Rate, StartServerTime) > 0.0f)
	{
		LocalZombieThrowGetUpMontage = Montage;
		if (KnockdownMontage && KnockdownMontage != Montage)
		{
			GetMesh()->GetAnimInstance()->Montage_Stop(0.15f, KnockdownMontage);
		}
		UE_LOG(LogTemp, Display, TEXT("[ZombieBrute] GetUp Player=%s Montage=%s Frame=%llu"),
			*GetName(), *GetNameSafe(Montage), GFrameCounter);
	}
}

void AASPlayerCharacter::ApplyZombieGrabKnockdown(const float Duration, const float RecoveryTail)
{
	FASCombatImpactContext Impact;
	Impact.Preset = EASImpactPreset::Knockdown;
	Impact.PlayerReactionDurationOverride = Duration;
	ApplyImpactReactionInternal(Impact, true);
	StartZombieGrabRecovery(RecoveryTail);
}

void AASPlayerCharacter::ClearZombieThrow()
{
	if (HasAuthority() && ZombieThrowLandingEffect.IsValid())
	{
		ZombieThrowLandingEffect = FGameplayEffectSpecHandle();
		PendingZombieThrowGetUpMontage = nullptr;
		PendingZombieThrowRecoveryTail = 0.0f;
		GetCharacterMovement()->RemoveRootMotionSource(ZombieThrowSourceName);
		MulticastClearZombieThrowPresentation();
		if (UAbilitySystemComponent* ASC = GetAbilitySystemComponent())
		{
			ASC->RemoveLooseGameplayTag(ASGameplayTags::State_GrabThrown, 1, EGameplayTagReplicationState::TagAndCountToAll);
		}
	}
}

void AASPlayerCharacter::ClearZombieGrabState()
{
	if (!HasAuthority())
	{
		return;
	}
	ClearZombieThrow();
	if (AActor* Grabber = ZombieGrabSource.Get(true))
	{
		EndZombieGrab(*Grabber, 0.0f);
	}
	GetWorldTimerManager().ClearTimer(ZombieGrabImmunityTimer);
	ClearZombieGrabImmunity();
	ClearZombieGrabRecovery();
}
