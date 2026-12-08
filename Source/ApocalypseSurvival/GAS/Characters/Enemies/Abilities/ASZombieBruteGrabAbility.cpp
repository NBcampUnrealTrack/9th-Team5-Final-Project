#include "GAS/Characters/Enemies/Abilities/ASZombieBruteGrabAbility.h"

#include "AbilitySystemComponent.h"
#include "AIController.h"
#include "Animation/AnimInstance.h"
#include "Animation/AnimMontage.h"
#include "Characters/ASCharacterMovementComponent.h"
#include "Characters/Enemy/Components/ASMonsterCombatComponent.h"
#include "Characters/Enemy/Data/ASMonsterTags.h"
#include "Characters/Enemy/ZombieElite/ASZombieBruteCharacter.h"
#include "Characters/Player/ASPlayerCharacter.h"
#include "Components/CapsuleComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Core/Combat/ASCombatTargetSubsystem.h"
#include "Engine/World.h"
#include "GAS/ASAbilityTags.h"
#include "GAS/Attributes/ASHealthAttributeSet.h"
#include "GameplayEffectExtension.h"
#include "Mass/Monster/Data/ASMassMonsterAudioProfile.h"
#include "Mass/Monster/Subsystems/ASMassMonsterSubsystem.h"
#include "NativeGameplayTags.h"
#include "Skills/ASSkillTags.h"
#include "TimerManager.h"

namespace
{
	UE_DEFINE_GAMEPLAY_TAG_STATIC(BruteChargeAudioTag, "MonsterAudio.Zombie.Brute.Charge");
	UE_DEFINE_GAMEPLAY_TAG_STATIC(BruteGrabAudioTag, "MonsterAudio.Zombie.Brute.Grab");
	UE_DEFINE_GAMEPLAY_TAG_STATIC(BruteHoldAudioTag, "MonsterAudio.Zombie.Brute.Hold");
	UE_DEFINE_GAMEPLAY_TAG_STATIC(BruteRescueAudioTag, "MonsterAudio.Zombie.Brute.Rescue");

	/**
	 * 잡힌 플레이어는 브루트 앞(FeetOffset)에 들려 있다가 그 자리 바로 아래로 내려진다(내려찍기, 놓침, 구출 모두).
	 * 브루트는 내비메시 끝에 서 있어도 손은 그 밖으로 나갈 수 있다. 들릴 자리가 플레이어의 내비메시(걸을 수 있는 땅)
	 * 제한 거리 밖이면, 그 자리가 제한 안에 들어오는 만큼 브루트가 물러선 자리를 돌려준다.
	 */
	FVector ResolveBruteGrabOriginOnNavigation(const AASZombieBruteCharacter& Monster, const AASPlayerCharacter& Player,
		const FVector& GrabOrigin, const FVector& FeetOffset)
	{
		const FRotator MonsterYaw(0.0, Monster.GetActorRotation().Yaw, 0.0);
		const FVector PlayerLocation = Player.GetActorLocation();
		// AASPlayerCharacter::BeginZombieGrab 과 같은 수평 위치. 높이는 지금 플레이어 높이로 본다.
		FVector HeldLocation = GrabOrigin + MonsterYaw.RotateVector(FVector(FeetOffset.X, FeetOffset.Y, 0.0));
		HeldLocation.Z = PlayerLocation.Z;
		bool bLimited = false;
		const FVector AllowedLocation = UASCharacterMovementComponent::LimitMoveToNavigation(Player, PlayerLocation, HeldLocation,
			&bLimited);
		if (!bLimited)
		{
			return GrabOrigin;
		}
		FVector Shift = AllowedLocation - HeldLocation;
		Shift.Z = 0.0;
		// 물러서는 이동도 브루트의 내비메시 안에서만 한다.
		const FVector ResolvedOrigin = UASCharacterMovementComponent::LimitMoveToNavigation(Monster, GrabOrigin, GrabOrigin + Shift);
		return ResolvedOrigin;
	}
}

UASZombieBruteGrabAbility::UASZombieBruteGrabAbility()
{
	NetExecutionPolicy = EGameplayAbilityNetExecutionPolicy::ServerOnly;
}

void UASZombieBruteGrabAbility::ActivateAbility(const FGameplayAbilitySpecHandle Handle,
	const FGameplayAbilityActorInfo* ActorInfo, const FGameplayAbilityActivationInfo ActivationInfo,
	const FGameplayEventData* TriggerEventData)
{
	SetCurrentActorInfo(Handle, ActorInfo);
	Brute = Cast<AASZombieBruteCharacter>(GetOwnerCharacter());
	AASZombieBruteCharacter* Monster = Brute.Get();
	AActor* Target = Monster ? Monster->GetCombatComponent()->GetRequestedPatternTarget() : nullptr;
	if (!HasSkillAuthority() || !IsValid(Target) || !ResolveConfig())
	{
		EndAbility(Handle, ActorInfo, ActivationInfo, true, true);
		return;
	}

	LockedDirection = (Target->GetActorLocation() - Monster->GetActorLocation()).GetSafeNormal2D();
	WindupDuration = ActiveConfig.WindupTime;
	AttackIndicatorClass = ActiveConfig.IndicatorClass;
	Super::ActivateAbility(Handle, ActorInfo, ActivationInfo, TriggerEventData);
}

bool UASZombieBruteGrabAbility::ResolveConfig()
{
	const UASMonsterDefinition* Definition = Brute.IsValid() ? Brute->GetMonsterDefinition() : nullptr;
	const FGameplayAbilitySpec* Spec = GetCurrentAbilitySpec();
	if (!Definition || !Definition->PatternSet || !Spec)
	{
		return false;
	}

	for (const FGameplayTag& Tag : Spec->GetDynamicSpecSourceTags())
	{
		FASMonsterPatternEntry Entry;
		if (Definition->PatternSet->ResolvePatternConfig(Tag, Entry) && Entry.bEnabled)
		{
			if (const auto* Config = Entry.RuntimeConfig.GetPtr<FASZombieBruteGrabConfig>())
			{
				ActiveConfig = *Config;
				const bool bValidFinish = Config->FinishMode == EASZombieBruteGrabFinishMode::Slam
					? Config->SlamHoldDuration > 0.0f && Config->SlamWindupTime > 0.0f
						&& Config->SlamDescentDuration > 0.0f && Config->SlamKnockdownDuration > 0.0f
					: Config->HoldDuration > 0.0f && Config->ThrowFlightDuration > 0.0f;
				return Config->DamageEffectClass && Config->ChargeSpeed > 0.0f && Config->ChargeDistance > 0.0f
					&& FMath::IsFinite(Config->ChargeGrabWidthScale) && Config->ChargeStepInterval > 0.0f
					&& Config->HoldDamageInterval > 0.0f && bValidFinish;
			}
		}
	}
	return false;
}

bool UASZombieBruteGrabAbility::GetWindupTelegraph(FASHumanoidBossTelegraph& OutTelegraph) const
{
	const FVector Start = Brute->GetActorLocation();
	const FVector End = Start + LockedDirection * ActiveConfig.ChargeDistance;
	FHitResult Wall;
	const bool bWallAhead = FindBlockingWall(Start, End, Wall);
	float TravelDistance = bWallAhead ? ActiveConfig.ChargeDistance * Wall.Time : ActiveConfig.ChargeDistance;
	// 돌진은 내비메시(걸을 수 있는 땅)가 끝나는 곳에서 멈춘다(TickCharge). 예고 길이도 거기에 맞춘다.
	// 내비메시는 벽에서 조금 물러나 있으므로, 벽 바로 앞에서 끊기는 경우는 벽까지 가는 길이 그대로 둔다.
	// 바닥 높이를 따라가지 않는 수평선으로 재므로 수직 범위는 거리만큼 넓게 준다.
	bool bLeavesNavigation = false;
	const FVector NavigationEnd = UASCharacterMovementComponent::LimitMoveToNavigation(*Brute, Start,
		Start + LockedDirection * TravelDistance, &bLeavesNavigation, TravelDistance);
	const float NavigationDistance = static_cast<float>(FVector::Dist2D(Start, NavigationEnd));
	if (bLeavesNavigation && (!bWallAhead
		|| TravelDistance - NavigationDistance > UASCharacterMovementComponent::NavLimitWallLookAhead))
	{
		TravelDistance = NavigationDistance;
	}
	const FVector GrabHalfExtent = GetChargeGrabHalfExtent();

	OutTelegraph.Shape = EASMonsterAttackIndicatorShape::Rectangle;
	OutTelegraph.Origin = Start + LockedDirection * (TravelDistance * 0.5f);
	OutTelegraph.Direction = LockedDirection;
	OutTelegraph.Length = TravelDistance + static_cast<float>(GrabHalfExtent.X * 2.0);
	OutTelegraph.Width = static_cast<float>(GrabHalfExtent.Y * 2.0);
	return true;
}

void UASZombieBruteGrabAbility::StartWindupPresentation()
{
	if (AController* Controller = Brute->GetController())
	{
		Controller->StopMovement();
	}
	UCharacterMovementComponent* Move = Brute->GetCharacterMovement();
	SavedMovementMode = Move->MovementMode.GetValue();
	SavedCustomMovementMode = Move->CustomMovementMode;
	Move->StopMovementImmediately();
	Move->DisableMovement();

	Brute->SetActorRotation(LockedDirection.Rotation());
	PlayTimedMontage(ActiveConfig.ChargeStartMontage, WindupDuration);
	ExecutePresentationCue(ActiveConfig.CueTag, FGameplayCueParameters());
	UE_LOG(LogTemp, Display, TEXT("[ZombieBrute] ChargeWindup Duration=%.2f Direction=%s Speed=%.0f MaxDistance=%.0f"),
		WindupDuration, *LockedDirection.ToCompactString(), ActiveConfig.ChargeSpeed, ActiveConfig.ChargeDistance);
}

bool UASZombieBruteGrabAbility::ExecuteTelegraphedPattern()
{
	DistanceTraveled = 0.0f;
	LastChargeStepTime = Brute->GetWorld()->GetTimeSeconds();
	PlayTimedMontage(ActiveConfig.ChargeLoopMontage, ActiveConfig.ChargeDistance / ActiveConfig.ChargeSpeed);
	StartPresentationAudioLoop(BruteChargeAudioTag);
	Brute->GetWorldTimerManager().SetTimer(ChargeTimer, this, &ThisClass::TickCharge, ActiveConfig.ChargeStepInterval, true);
	return false;
}

void UASZombieBruteGrabAbility::PlayTimedMontage(UAnimMontage* Montage, const float Duration)
{
	if (Montage && Duration > 0.0f)
	{
		PlayPresentationMontage(Montage, Montage->GetPlayLength() / (Duration * FMath::Max(Montage->RateScale, UE_SMALL_NUMBER)));
	}
}

FVector UASZombieBruteGrabAbility::GetChargeGrabHalfExtent() const
{
	const UCapsuleComponent* Capsule = Brute->GetCapsuleComponent();
	const float Radius = Capsule->GetScaledCapsuleRadius();
	return FVector(Radius, Radius * FMath::Max(1.0f, ActiveConfig.ChargeGrabWidthScale), Capsule->GetScaledCapsuleHalfHeight());
}

bool UASZombieBruteGrabAbility::IsChargeBlockingSurface(const FHitResult& Hit) const
{
	const UPrimitiveComponent* Component = Hit.GetComponent();
	const UCharacterMovementComponent* Move = Brute->GetCharacterMovement();
	const UCapsuleComponent* Capsule = Brute->GetCapsuleComponent();
	return Component && !Cast<APawn>(Hit.GetActor()) && !Move->IsWalkable(Hit)
		&& Hit.ImpactNormal.Z < Move->GetWalkableFloorZ()
		&& Component->GetCollisionResponseToChannel(Capsule->GetCollisionObjectType()) == ECR_Block
		&& Capsule->GetCollisionResponseToChannel(Component->GetCollisionObjectType()) == ECR_Block;
}

bool UASZombieBruteGrabAbility::FindBlockingWall(const FVector& Start, const FVector& End, FHitResult& OutHit) const
{
	const UCapsuleComponent* Capsule = Brute->GetCapsuleComponent();
	const UCharacterMovementComponent* Move = Brute->GetCharacterMovement();
	const float Radius = Capsule->GetScaledCapsuleRadius();
	const float HalfHeight = Capsule->GetScaledCapsuleHalfHeight();
	// Walkable bumps may touch the feet without stopping the charge.
	const float WallHalfHeight = FMath::Max(Radius, HalfHeight - Move->MaxStepHeight * 0.5f);
	const FVector Lift = FVector::UpVector * (HalfHeight - WallHalfHeight);
	const FCollisionQueryParams Params(SCENE_QUERY_STAT(ZombieBruteChargeWall), false, Brute.Get());
	const UWorld* World = Brute->GetWorld();
	const bool bChannelBlocker = ActiveConfig.BlockerTraceChannel != ECC_MAX
		&& World->SweepSingleByChannel(OutHit, Start, End, FQuat::Identity,
			ActiveConfig.BlockerTraceChannel, FCollisionShape::MakeCapsule(Radius, HalfHeight), Params);
	FCollisionObjectQueryParams ObjectTypes(ECC_WorldStatic);
	ObjectTypes.AddObjectTypesToQuery(ECC_WorldDynamic);
	TArray<FHitResult> Walls;
	World->SweepMultiByObjectType(Walls, Start + Lift, End + Lift, FQuat::Identity,
		ObjectTypes, FCollisionShape::MakeCapsule(Radius, WallHalfHeight), Params);

	float ContactTime = bChannelBlocker ? OutHit.Time : 1.0f;
	const FHitResult* FirstWall = nullptr;
	for (const FHitResult& Wall : Walls)
	{
		if (Wall.Time <= ContactTime && IsChargeBlockingSurface(Wall))
		{
			FirstWall = &Wall;
			ContactTime = Wall.Time;
		}
	}
	if (!FirstWall)
	{
		return bChannelBlocker;
	}
	OutHit = *FirstWall;
	return true;
}

bool UASZombieBruteGrabAbility::IsChargeGrabObstructed(const FVector& GrabOrigin, const AASPlayerCharacter& Player) const
{
	FCollisionQueryParams Params(SCENE_QUERY_STAT(ZombieBruteChargeGrabObstruction), false, Brute.Get());
	Params.AddIgnoredActor(&Player);
	const FVector Target = Player.GetCapsuleComponent()->GetComponentLocation();
	const UWorld* World = Brute->GetWorld();
	if (ActiveConfig.BlockerTraceChannel != ECC_MAX
		&& World->LineTraceTestByChannel(GrabOrigin, Target, ActiveConfig.BlockerTraceChannel, Params))
	{
		return true;
	}

	FCollisionObjectQueryParams ObjectTypes(ECC_WorldStatic);
	ObjectTypes.AddObjectTypesToQuery(ECC_WorldDynamic);
	TArray<FHitResult> Obstructions;
	World->LineTraceMultiByObjectType(Obstructions, GrabOrigin, Target, ObjectTypes, Params);
	return Obstructions.ContainsByPredicate([this](const FHitResult& Hit) { return IsChargeBlockingSurface(Hit); });
}

FVector UASZombieBruteGrabAbility::FollowChargeFloor(const FVector& End) const
{
	const UCharacterMovementComponent* Move = Brute->GetCharacterMovement();
	const float Step = Move->MaxStepHeight + UCharacterMovementComponent::MAX_FLOOR_DIST;
	const FVector Probe = End + FVector::UpVector * Step;
	const float Radius = Brute->GetCapsuleComponent()->GetScaledCapsuleRadius();
	FFindFloorResult Floor;
	Move->ComputeFloorDist(Probe, Step * 2.0f, Step * 2.0f, Floor, Radius);
	if (Floor.IsWalkableFloor() && !Cast<APawn>(Floor.HitResult.GetActor()))
	{
		return FVector(End.X, End.Y, Probe.Z - Floor.GetDistanceToFloor() + UCharacterMovementComponent::MIN_FLOOR_DIST);
	}
	return End;
}

void UASZombieBruteGrabAbility::TickCharge()
{
	AASZombieBruteCharacter* Monster = Brute.Get();
	if (!Monster || Monster->IsDead() || Monster->IsHitReacting())
	{
		FinishPattern(true);
		return;
	}

	const double Now = Monster->GetWorld()->GetTimeSeconds();
	const float StepDistance = FMath::Min(
		static_cast<float>(Now - LastChargeStepTime) * ActiveConfig.ChargeSpeed, ActiveConfig.ChargeDistance - DistanceTraveled);
	LastChargeStepTime = Now;
	const FVector Start = Monster->GetActorLocation();
	FVector End = FollowChargeFloor(Start + LockedDirection * StepDistance);
	FHitResult Wall;
	// 돌진은 경로를 따르지 않는 직선 이동이라 내비메시(걸을 수 있는 땅) 밖까지 나갈 수 있고, 거기서는 길찾기가 시작되지 않는다.
	// 내비메시가 끝나는 곳에서 멈춘다. 내비메시는 벽에서 조금 물러나 있어서 벽에 닿기 전에 먼저 멈추므로, 멈춘 곳 바로 앞에
	// 벽이 있으면 벽에 부딪힌 것으로 끝내고(벽 경직), 없으면 빗나간 돌진처럼 끝낸다.
	bool bLeavesNavigation = false;
	const FVector NavigationEnd = UASCharacterMovementComponent::LimitMoveToNavigation(*Monster, Start, End, &bLeavesNavigation);
	FHitResult WallAhead;
	bool bWallAhead = false;
	if (bLeavesNavigation)
	{
		End = NavigationEnd;
		bWallAhead = FindBlockingWall(End, End + LockedDirection * UASCharacterMovementComponent::NavLimitWallLookAhead, WallAhead);
		if (!bWallAhead && End.Equals(Start, 1.0))
		{
			// 이미 내비메시 끝에 서 있다.
			Monster->GetWorldTimerManager().ClearTimer(ChargeTimer);
			StartMissRecovery();
			return;
		}
	}
	const bool bBlocked = FindBlockingWall(Start, End, Wall);
	const FCollisionShape Shape = FCollisionShape::MakeBox(GetChargeGrabHalfExtent());
	const FCollisionQueryParams Params(SCENE_QUERY_STAT(ZombieBruteChargePlayer), false, Monster);
	TArray<FHitResult> Contacts;
	Monster->GetWorld()->SweepMultiByObjectType(Contacts, Start, End, LockedDirection.Rotation().Quaternion(),
		FCollisionObjectQueryParams(ECC_Pawn), Shape, Params);
	Contacts.Sort([](const FHitResult& First, const FHitResult& Second) { return First.Time < Second.Time; });
	for (const FHitResult& Contact : Contacts)
	{
		if (bBlocked && Contact.Time >= Wall.Time)
		{
			break;
		}
		AASPlayerCharacter* Player = Cast<AASPlayerCharacter>(Contact.GetActor());
		const FVector GrabOrigin = FMath::Lerp(Start, End, Contact.Time);
		if (Player && Contact.GetComponent() == Player->GetCapsuleComponent() && Player->CanBeZombieGrabbed()
			&& !IsChargeGrabObstructed(GrabOrigin, *Player))
		{
			Monster->SetActorLocation(ResolveBruteGrabOriginOnNavigation(*Monster, *Player, GrabOrigin, ActiveConfig.GrabFeetOffset),
				false, nullptr, ETeleportType::TeleportPhysics);
			if (BeginHold(*Player))
			{
				Monster->GetWorldTimerManager().ClearTimer(ChargeTimer);
				return;
			}
		}
	}

	if (bBlocked || bWallAhead)
	{
		// 벽에 닿았거나, 내비메시 끝에서 멈췄는데 바로 앞이 벽이다.
		const FHitResult& Blocker = bBlocked ? Wall : WallAhead;
		Monster->SetActorLocation(bBlocked ? FMath::Lerp(Start, End, Wall.Time) : End, false, nullptr, ETeleportType::TeleportPhysics);
		const float Duration = ActiveConfig.WallStunDuration;
		const float DamageMultiplier = ActiveConfig.WallDamageMultiplier;
		UAnimMontage* Montage = ActiveConfig.WallStunMontage;
		UE_LOG(LogTemp, Display, TEXT("[ZombieBrute] WallStun Duration=%.2f IncomingMultiplier=%.2f Blocker=%s"),
			Duration, DamageMultiplier, *GetNameSafe(Blocker.GetComponent()));
		FinishPattern(false);
		Monster->ApplyChargeStun(Duration, DamageMultiplier, Montage);
		Monster->PlayWallCrashShake(Blocker.ImpactPoint);
		return;
	}

	Monster->SetActorLocation(End, false, nullptr, ETeleportType::TeleportPhysics);
	DistanceTraveled += bLeavesNavigation ? static_cast<float>(FVector::Dist2D(Start, End)) : StepDistance;
	if (bLeavesNavigation || DistanceTraveled >= ActiveConfig.ChargeDistance - UE_KINDA_SMALL_NUMBER)
	{
		Monster->GetWorldTimerManager().ClearTimer(ChargeTimer);
		StartMissRecovery();
	}
}

void UASZombieBruteGrabAbility::StartMissRecovery()
{
	StopPresentationAudioLoop(BruteChargeAudioTag);
	UE_LOG(LogTemp, Display, TEXT("[ZombieBrute] MissRecovery Duration=%.2f Distance=%.1f"),
		ActiveConfig.MissRecoveryTime, DistanceTraveled);
	if (ActiveConfig.MissRecoveryTime <= 0.0f)
	{
		FinishPattern(false);
		return;
	}
	PlayTimedMontage(ActiveConfig.MissRecoveryMontage, ActiveConfig.MissRecoveryTime);
	Brute->GetWorldTimerManager().SetTimer(RecoveryTimer, this, &ThisClass::FinishRecovery, ActiveConfig.MissRecoveryTime, false);
}

bool UASZombieBruteGrabAbility::BeginHold(AASPlayerCharacter& Player)
{
	USkeletalMeshComponent* Mesh = Brute->GetMesh();
	if (!Player.BeginZombieGrab(*Brute.Get(), ActiveConfig.GrabFeetOffset))
	{
		return false;
	}
	StopPresentationAudioLoop(BruteChargeAudioTag);
	PlayPresentationAudio(BruteGrabAudioTag, Player.GetActorLocation());

	SavedMeshTickOption = Mesh->VisibilityBasedAnimTickOption;
	Mesh->VisibilityBasedAnimTickOption = EVisibilityBasedAnimTickOption::AlwaysTickPoseAndRefreshBones;
	HeldPlayer = &Player;
	Brute->SetGrabContactTarget(&Player);
	RescueDamage = 0.0f;
	HoldStartTime = Brute->GetWorld()->GetTimeSeconds();
	HoldDeadline = HoldStartTime + ActiveConfig.HoldDuration;
	NextHoldDamageTime = HoldStartTime + ActiveConfig.HoldDamageInterval;
	const bool bSlam = ActiveConfig.FinishMode == EASZombieBruteGrabFinishMode::Slam;

	UAbilitySystemComponent* SourceASC = Brute->GetAbilitySystemComponent();
	UAbilitySystemComponent* TargetASC = Player.GetAbilitySystemComponent();
	BruteHealthHandle = SourceASC->GetGameplayAttributeValueChangeDelegate(UASHealthAttributeSet::GetHealthAttribute())
		.AddUObject(this, &ThisClass::OnBruteHealthChanged);
	BruteStunHandle = SourceASC->RegisterGameplayTagEvent(ASGameplayTags::State_Monster_HitReact)
		.AddUObject(this, &ThisClass::OnHoldInterrupted);
	PlayerDeathHandle = TargetASC->RegisterGameplayTagEvent(ASGameplayTags::State_Dead)
		.AddUObject(this, &ThisClass::OnHoldInterrupted);
	PlayerDownedHandle = TargetASC->RegisterGameplayTagEvent(ASGameplayTags::State_Downed)
		.AddUObject(this, &ThisClass::OnHoldInterrupted);

	const float Transition = bSlam ? FMath::Max(ActiveConfig.GrabTransitionTime, 0.0f)
		: FMath::Clamp(ActiveConfig.GrabTransitionTime, 0.0f, ActiveConfig.HoldDuration);
	const float HeldPoseDuration = bSlam ? Transition + ActiveConfig.GrabLiftDuration + ActiveConfig.SlamHoldDuration
		+ ActiveConfig.SlamWindupTime + ActiveConfig.SlamDescentDuration : ActiveConfig.HoldDuration;
	Player.PlayZombieGrabHeldPose(ActiveConfig.PlayerHeldMontage, HeldPoseDuration);
	if (Transition > 0.0f && ActiveConfig.GrabMontage)
	{
		PlayTimedMontage(ActiveConfig.GrabMontage, Transition);
		Brute->GetWorldTimerManager().SetTimer(GrabMontageTimer, this, &ThisClass::StartLift, Transition, false);
	}
	else
	{
		StartLift();
	}
	if (Brute->GetNetMode() != NM_DedicatedServer)
	{
		// Contact can occur after the mesh tick, while the last charge pose is still on screen.
		Mesh->TickAnimation(0.0f, false);
		Mesh->RefreshBoneTransforms();
	}
	UE_LOG(LogTemp, Display, TEXT("[ZombieBrute] GrabStart Player=%s Hold=%.2f Tick=%.2f Damage=%.0f"),
		*Player.GetName(), bSlam ? ActiveConfig.SlamHoldDuration : ActiveConfig.HoldDuration,
		ActiveConfig.HoldDamageInterval, ActiveConfig.HoldTickDamage);
	if (!bSlam)
	{
		ScheduleHoldTick();
	}
	return true;
}

void UASZombieBruteGrabAbility::StartLift()
{
	AASPlayerCharacter* Player = HeldPlayer.Get();
	AASZombieBruteCharacter* Monster = Brute.Get();
	if (!Player || !Monster)
	{
		return;
	}

	const bool bSlam = ActiveConfig.FinishMode == EASZombieBruteGrabFinishMode::Slam;
	const float Remaining = static_cast<float>(HoldDeadline - Monster->GetWorld()->GetTimeSeconds());
	const float Duration = bSlam ? ActiveConfig.GrabLiftDuration
		: FMath::Clamp(ActiveConfig.GrabLiftDuration, 0.0f, FMath::Max(0.0f, Remaining));
	if (Duration > UE_KINDA_SMALL_NUMBER)
	{
		Player->BeginZombieGrabLift(*Monster, ActiveConfig.GrabLiftHeight - ActiveConfig.GrabFeetOffset.Z, Duration);
		if (bSlam || ActiveConfig.LiftMontage)
		{
			PlayTimedMontage(ActiveConfig.LiftMontage, Duration);
			Monster->GetWorldTimerManager().SetTimer(GrabMontageTimer, this, &ThisClass::PlayHoldMontage, Duration, false);
			return;
		}
	}
	PlayHoldMontage();
}

void UASZombieBruteGrabAbility::PlayHoldMontage()
{
	if (const AASZombieBruteCharacter* Monster = Brute.Get(); HeldPlayer.IsValid() && Monster)
	{
		const double Now = Monster->GetWorld()->GetTimeSeconds();
		if (ActiveConfig.FinishMode == EASZombieBruteGrabFinishMode::Slam)
		{
			HoldDeadline = Now + ActiveConfig.SlamHoldDuration;
			NextHoldDamageTime = Now + ActiveConfig.HoldDamageInterval;
			UE_LOG(LogTemp, Display, TEXT("[ZombieFix02] SlamHoldStart Frame=%llu Hold=%.3f"), GFrameCounter, ActiveConfig.SlamHoldDuration);
			ScheduleHoldTick();
		}
		const float HoldDuration = static_cast<float>(HoldDeadline - Now);
		PlayTimedMontage(ActiveConfig.HoldMontage, HoldDuration);
		if (HoldDuration > 0.0f)
		{
			StartPresentationAudioLoop(BruteHoldAudioTag);
		}
	}
}

void UASZombieBruteGrabAbility::ScheduleHoldTick()
{
	const double NextEventTime = FMath::Min(HoldDeadline, NextHoldDamageTime);
	Brute->GetWorldTimerManager().SetTimer(HoldTimer, this, &ThisClass::TickHold,
		FMath::Max(static_cast<float>(NextEventTime - Brute->GetWorld()->GetTimeSeconds()), UE_KINDA_SMALL_NUMBER), false);
}

void UASZombieBruteGrabAbility::TickHold()
{
	AASPlayerCharacter* Player = HeldPlayer.Get();
	if (!Player || Player->IsDead() || Player->IsDowned())
	{
		FinishPattern(true);
		return;
	}

	const double Now = Brute->GetWorld()->GetTimeSeconds();
	while (NextHoldDamageTime <= FMath::Min(Now, HoldDeadline) + UE_KINDA_SMALL_NUMBER)
	{
		UE_LOG(LogTemp, Display, TEXT("[ZombieFix01] HoldDamage Frame=%llu Player=%s Elapsed=%.4f"),
			GFrameCounter, *Player->GetName(), Now - HoldStartTime);
		NextHoldDamageTime += ActiveConfig.HoldDamageInterval;
		if (!ActiveConfig.PlayerHeldMontage)
		{
			Player->PlayZombieGrabStruggle(ActiveConfig.PlayerStruggleMontage);
		}
		UASCombatTargetSubsystem::ApplyEffectSpecToActor(MakeDamageSpec(ActiveConfig.HoldTickDamage), Player);
		if (!HeldPlayer.IsValid())
		{
			return;
		}
	}
	if (Now >= HoldDeadline)
	{
		StopPresentationAudioLoop(BruteHoldAudioTag);
		if (ActiveConfig.FinishMode == EASZombieBruteGrabFinishMode::Slam)
		{
			BeginSlamWindup();
		}
		else
		{
			ThrowHeldPlayer();
		}
		return;
	}
	ScheduleHoldTick();
}

void UASZombieBruteGrabAbility::UnbindHoldEvents(AASPlayerCharacter* Player)
{
	if (AASZombieBruteCharacter* Monster = Brute.Get(true))
	{
		UAbilitySystemComponent* ASC = Monster->GetAbilitySystemComponent();
		if (BruteHealthHandle.IsValid())
		{
			ASC->GetGameplayAttributeValueChangeDelegate(UASHealthAttributeSet::GetHealthAttribute()).Remove(BruteHealthHandle);
		}
		if (BruteStunHandle.IsValid())
		{
			ASC->UnregisterGameplayTagEvent(BruteStunHandle, ASGameplayTags::State_Monster_HitReact);
		}
	}
	if (UAbilitySystemComponent* ASC = Player ? Player->GetAbilitySystemComponent() : nullptr)
	{
		ASC->UnregisterGameplayTagEvent(PlayerDeathHandle, ASGameplayTags::State_Dead);
		ASC->UnregisterGameplayTagEvent(PlayerDownedHandle, ASGameplayTags::State_Downed);
	}
	BruteHealthHandle.Reset();
	BruteStunHandle.Reset();
	PlayerDeathHandle.Reset();
	PlayerDownedHandle.Reset();
}

AASPlayerCharacter* UASZombieBruteGrabAbility::ClearHold(const TCHAR* Reason)
{
	StopPresentationAudioLoop(BruteHoldAudioTag);
	AASPlayerCharacter* Player = HeldPlayer.Get();
	HeldPlayer.Reset();
	UnbindHoldEvents(Player);
	if (AASZombieBruteCharacter* Monster = Brute.Get(true))
	{
		Monster->SetGrabContactTarget(nullptr);
		Monster->GetWorldTimerManager().ClearTimer(HoldTimer);
		Monster->GetWorldTimerManager().ClearTimer(GrabMontageTimer);
		if (Player)
		{
			UE_LOG(LogTemp, Display, TEXT("[ZombieBrute] GrabEnd Player=%s Reason=%s Hold=%.3f Immunity=%.2f"),
				*Player->GetName(), Reason, Monster->GetWorld()->GetTimeSeconds() - HoldStartTime,
				ActiveConfig.GrabImmunityDuration);
		}
		if (SavedMeshTickOption.IsSet())
		{
			Monster->GetMesh()->VisibilityBasedAnimTickOption = SavedMeshTickOption.GetValue();
		}
	}
	SavedMeshTickOption.Reset();
	return Player;
}

void UASZombieBruteGrabAbility::ReleaseHeldPlayer(const TCHAR* Reason)
{
	AASPlayerCharacter* Player = ClearHold(Reason);
	if (AASZombieBruteCharacter* Monster = Brute.Get(true); Player && Monster)
	{
		Player->EndZombieGrab(*Monster, ActiveConfig.GrabImmunityDuration);
	}
}

void UASZombieBruteGrabAbility::OnBruteHealthChanged(const FOnAttributeChangeData& Data)
{
	AASPlayerCharacter* Player = HeldPlayer.Get();
	AASZombieBruteCharacter* Monster = Brute.Get();
	if (!Player || !Monster || Data.NewValue >= Data.OldValue)
	{
		return;
	}
	if (Data.NewValue <= 0.0f)
	{
		ReleaseHeldPlayer(TEXT("BruteDeath"));
		FinishPattern(true);
		return;
	}

	const UAbilitySystemComponent* Source = Data.GEModData
		? Data.GEModData->EffectSpec.GetContext().GetOriginalInstigatorAbilitySystemComponent()
		: nullptr;
	const AASPlayerCharacter* Rescuer = Cast<AASPlayerCharacter>(Source ? Source->GetAvatarActor() : nullptr);
	if (!Rescuer || Rescuer == Player)
	{
		return;
	}

	RescueDamage += Data.OldValue - Data.NewValue;
	UE_LOG(LogTemp, Display, TEXT("[ZombieBrute] RescueDamage Player=%s Total=%.1f Threshold=%.1f"),
		*Rescuer->GetName(), RescueDamage, ActiveConfig.RescueDamageThreshold);
	if (RescueDamage >= ActiveConfig.RescueDamageThreshold)
	{
		const float StunDuration = ActiveConfig.RescueStunDuration;
		UAnimMontage* Montage = ActiveConfig.RescueStunMontage;
		ReleaseHeldPlayer(TEXT("Rescue"));
		PlayPresentationAudio(BruteRescueAudioTag);
		Player->ApplyZombieGrabKnockdown(ActiveConfig.RescueKnockdownDuration, ActiveConfig.GrabRecoveryTail);
		FinishPattern(false);
		Monster->ApplyChargeStun(StunDuration, 1.0f, Montage);
		UE_LOG(LogTemp, Display, TEXT("[ZombieBrute] RescueStun Duration=%.2f"), StunDuration);
	}
}

void UASZombieBruteGrabAbility::OnHoldInterrupted(const FGameplayTag Tag, const int32 TagCount)
{
	if (TagCount > 0 && HeldPlayer.IsValid())
	{
		ReleaseHeldPlayer(*Tag.ToString());
		FinishPattern(true);
	}
}

FVector UASZombieBruteGrabAbility::ChooseThrowDirection() const
{
	const FVector Forward = Brute->GetActorForwardVector().GetSafeNormal2D();
	const UASMassMonsterSubsystem* Mass = Brute->GetWorld()->GetSubsystem<UASMassMonsterSubsystem>();
	if (!Mass)
	{
		return Forward;
	}
	const FVector Origin = Brute->GetActorLocation();
	TArray<FASMassMonsterTargetSnapshot> Neighbors;
	Mass->FindAliveMonsterTargetsAlongSegment(Origin, Origin, ActiveConfig.ThrowSearchRadius, Neighbors);
	TArray<double> Headings;
	for (const FASMassMonsterTargetSnapshot& Neighbor : Neighbors)
	{
		const FVector Offset = Neighbor.Location - Origin;
		if (Neighbor.AudioProfile && Neighbor.AudioProfile->SwarmBed == EASMonsterSwarmBed::Zombie
			&& !Offset.IsNearlyZero() && Offset.SizeSquared2D() <= FMath::Square(ActiveConfig.ThrowSearchRadius))
		{
			Headings.Add(FMath::Atan2(Offset.Y, Offset.X));
		}
	}
	if (Headings.IsEmpty())
	{
		return Forward;
	}

	Headings.Sort();
	const int32 ZombieCount = Headings.Num();
	Headings.Reserve(ZombieCount * 2);
	for (int32 Index = 0; Index < ZombieCount; ++Index)
	{
		Headings.Add(Headings[Index] + UE_TWO_PI);
	}
	const double SectionAngle = FMath::DegreesToRadians(ActiveConfig.ThrowCrowdAngle);
	int32 End = 0;
	int32 BestCount = 0;
	FVector Best = Forward;
	for (int32 Start = 0; Start < ZombieCount; ++Start)
	{
		while (End < Start + ZombieCount && Headings[End] - Headings[Start] <= SectionAngle)
		{
			++End;
		}
		const int32 Count = End - Start;
		const double Yaw = (Headings[Start] + Headings[End - 1]) * 0.5;
		const FVector Candidate(FMath::Cos(Yaw), FMath::Sin(Yaw), 0.0);
		if (Count > BestCount || (Count == BestCount
			&& FVector::DotProduct(Candidate, Forward) > FVector::DotProduct(Best, Forward)))
		{
			Best = Candidate;
			BestCount = Count;
		}
	}
	UE_LOG(LogTemp, Display, TEXT("[ZombieBrute] ThrowCrowd Zombies=%d Sector=%d Radius=%.0f Direction=%s"),
		ZombieCount, BestCount, ActiveConfig.ThrowSearchRadius, *Best.ToCompactString());
	return Best;
}

void UASZombieBruteGrabAbility::BeginSlamWindup()
{
	if (UAnimMontage* Montage = ActiveConfig.GrabSlamMontage)
	{
		const float ContactFraction = FMath::Clamp(ActiveConfig.SlamImpactMontageFraction, 0.01f, 0.99f);
		const float TimeToContact = ActiveConfig.SlamWindupTime + ActiveConfig.SlamDescentDuration;
		const float Rate = Montage->GetPlayLength() * ContactFraction
			/ (TimeToContact * FMath::Max(Montage->RateScale, UE_SMALL_NUMBER));
		PlayPresentationMontage(Montage, Rate);
	}
	Brute->GetWorldTimerManager().SetTimer(HoldTimer, this, &ThisClass::BeginSlamDescent, ActiveConfig.SlamWindupTime, false);
	UE_LOG(LogTemp, Display, TEXT("[ZombieFix02] GrabSlamWindup Frame=%llu Windup=%.3f"), GFrameCounter, ActiveConfig.SlamWindupTime);
}

void UASZombieBruteGrabAbility::BeginSlamDescent()
{
	AASZombieBruteCharacter* Monster = Brute.Get();
	AASPlayerCharacter* Player = HeldPlayer.Get();
	if (!Monster || !Player || !Player->BeginZombieGrabSlamDescent(*Monster, ActiveConfig.SlamDescentDuration))
	{
		FinishPattern(true);
		return;
	}
	SlamDescentStart = Monster->GetWorld()->GetTimeSeconds();
	HoldTimer = Monster->GetWorldTimerManager().SetTimerForNextTick(this, &ThisClass::TickSlamDescent);
	UE_LOG(LogTemp, Display, TEXT("[ZombieFix02] GrabSlamDescent Frame=%llu Duration=%.3f"),
		GFrameCounter, ActiveConfig.SlamDescentDuration);
}

void UASZombieBruteGrabAbility::TickSlamDescent()
{
	AASZombieBruteCharacter* Monster = Brute.Get();
	AASPlayerCharacter* Player = HeldPlayer.Get();
	if (!Monster || !Player)
	{
		FinishPattern(true);
		return;
	}
	const double Elapsed = Monster->GetWorld()->GetTimeSeconds() - SlamDescentStart;
	const float Progress = static_cast<float>(FMath::Clamp(Elapsed / ActiveConfig.SlamDescentDuration, 0.0, 1.0));
	if (!Player->UpdateZombieGrabSlamDescent(*Monster, Progress))
	{
		FinishPattern(true);
		return;
	}
	if (Progress < 1.0f)
	{
		HoldTimer = Monster->GetWorldTimerManager().SetTimerForNextTick(this, &ThisClass::TickSlamDescent);
		return;
	}

	// Publish the grounded pose with the grip still active before playing the release on the next frame.
	HoldTimer = Monster->GetWorldTimerManager().SetTimerForNextTick(this, &ThisClass::SlamHeldPlayer);
	UE_LOG(LogTemp, Display, TEXT("[ZombieFix02] GrabSlamGrounded Frame=%llu Duration=%.3f"), GFrameCounter, Elapsed);
}

void UASZombieBruteGrabAbility::SlamHeldPlayer()
{
	AASZombieBruteCharacter* Monster = Brute.Get();
	AASPlayerCharacter* Player = HeldPlayer.Get();
	if (!Player || !Monster)
	{
		FinishPattern(true);
		return;
	}

	Monster->BeginGrabSlamHandRelease(*Player, ActiveConfig.GrabSlamMontage);
	ClearHold(TEXT("Slam"));
	FVector ImpactLocation;
	if (!Player->SlamZombieGrab(*Monster, ActiveConfig.GrabImmunityDuration, MakeDamageSpec(ActiveConfig.SlamLandingDamage),
		ActiveConfig.SlamKnockdownDuration, ActiveConfig.GrabRecoveryTail, ImpactLocation))
	{
		StartMissRecovery();
		return;
	}
	Monster->PlayGrabSlamImpact(ImpactLocation);
	if (ActiveConfig.SlamRecoveryTime <= 0.0f)
	{
		FinishPattern(false);
		return;
	}
	if (UAnimMontage* Montage = ActiveConfig.GrabSlamMontage)
	{
		UAbilitySystemComponent* ASC = Monster->GetAbilitySystemComponent();
		const UAnimInstance* Anim = Monster->GetMesh()->GetAnimInstance();
		if (ASC && Anim && ASC->GetCurrentMontage() == Montage)
		{
			const float RemainingLength = Montage->GetPlayLength() - Anim->Montage_GetPosition(Montage);
			const float Rate = RemainingLength / (ActiveConfig.SlamRecoveryTime * FMath::Max(Montage->RateScale, UE_SMALL_NUMBER));
			ASC->CurrentMontageSetPlayRate(FMath::Max(0.01f, Rate));
		}
	}
	Monster->GetWorldTimerManager().SetTimer(RecoveryTimer, this, &ThisClass::FinishRecovery, ActiveConfig.SlamRecoveryTime, false);
}

void UASZombieBruteGrabAbility::ThrowHeldPlayer()
{
	const FVector Direction = ChooseThrowDirection();
	AASPlayerCharacter* Player = ClearHold(TEXT("Throw"));
	if (!Player)
	{
		FinishPattern(true);
		return;
	}

	Player->BeginZombieThrow(*Brute.Get(), ActiveConfig.GrabImmunityDuration, Direction, ActiveConfig.ThrowDistance,
		ActiveConfig.ThrowArcHeight, ActiveConfig.ThrowFlightDuration, MakeDamageSpec(ActiveConfig.ThrowLandingDamage),
		ActiveConfig.ThrowKnockdownDuration, ActiveConfig.PlayerThrownMontage, ActiveConfig.ThrowVisualPitchDegrees,
		ActiveConfig.PlayerGetUpMontage, ActiveConfig.GrabRecoveryTail);
	Brute->SetActorRotation(Direction.Rotation());
	if (ActiveConfig.ThrowRecoveryTime <= 0.0f)
	{
		FinishPattern(false);
		return;
	}
	PlayTimedMontage(ActiveConfig.ThrowMontage, ActiveConfig.ThrowRecoveryTime);
	Brute->GetWorldTimerManager().SetTimer(RecoveryTimer, this, &ThisClass::FinishRecovery,
		ActiveConfig.ThrowRecoveryTime, false);
}

FGameplayEffectSpecHandle UASZombieBruteGrabAbility::MakeDamageSpec(const float Damage) const
{
	FGameplayEffectSpecHandle Spec = MakeOutgoingGameplayEffectSpec(ActiveConfig.DamageEffectClass, GetAbilityLevel());
	if (Spec.IsValid())
	{
		Spec.Data->SetSetByCallerMagnitude(ASGameplayTags::Data_Damage, -Damage);
	}
	return Spec;
}

void UASZombieBruteGrabAbility::EndPattern(const bool bWasCancelled)
{
	StopPresentationAudioLoop(BruteChargeAudioTag);
	ReleaseHeldPlayer(bWasCancelled ? TEXT("Cancelled") : TEXT("Finished"));
	if (AASZombieBruteCharacter* Monster = Brute.Get())
	{
		Monster->GetWorldTimerManager().ClearTimer(ChargeTimer);
		Monster->GetWorldTimerManager().ClearTimer(RecoveryTimer);
		if (UCharacterMovementComponent* Move = Monster->GetCharacterMovement();
			SavedMovementMode.IsSet() && Move->MovementMode == MOVE_None && !Monster->IsDead())
		{
			Move->SetMovementMode(SavedMovementMode.GetValue(), SavedCustomMovementMode);
		}
	}
	SavedMovementMode.Reset();
	Brute.Reset();
}

void UASZombieBruteGrabAbility::FinishRecovery()
{
	FinishPattern(false);
}
