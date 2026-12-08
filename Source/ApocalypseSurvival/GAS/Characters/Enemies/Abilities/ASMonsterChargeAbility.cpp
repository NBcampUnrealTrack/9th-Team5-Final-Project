#include "GAS/Characters/Enemies/Abilities/ASMonsterChargeAbility.h"

#include "Characters/ASCharacterMovementComponent.h"
#include "Characters/Enemy/ASMonsterAttackIndicatorActor.h"
#include "Characters/Enemy/ASMonsterCharacter.h"
#include "Characters/Enemy/Components/ASMonsterTargetingComponent.h"
#include "Characters/Enemy/Data/ASMonsterTags.h"
#include "Characters/Player/ASPlayerCharacter.h"
#include "CollisionQueryParams.h"
#include "Components/CapsuleComponent.h"
#include "Engine/World.h"
#include "GAS/Attributes/ASCombatAttributeSet.h"
#include "GameFramework/Character.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "TimerManager.h"

namespace
{
	FVector GetChargeStepDestination(const ACharacter& Character, const FVector& Start, const FVector& Delta)
	{
		FVector Destination = Start + Delta;
		const UCharacterMovementComponent* Movement = Character.GetCharacterMovement();
		const UCapsuleComponent* Capsule = Character.GetCapsuleComponent();
		if (Movement && Capsule && Movement->IsMovingOnGround() && Movement->CurrentFloor.IsWalkableFloor())
		{
			// Sample only within walking step height of the current path, so a floor above a wall cannot lift the charge.
			const float ProbeHeight = Movement->MaxStepHeight + UCharacterMovementComponent::MAX_FLOOR_DIST;
			const FVector Probe = Destination + FVector::UpVector * ProbeHeight;
			FFindFloorResult Floor;
			Movement->ComputeFloorDist(Probe, ProbeHeight * 2.0f, ProbeHeight * 2.0f,
				Floor, Capsule->GetScaledCapsuleRadius());
			if (Floor.IsWalkableFloor() && !Cast<APawn>(Floor.HitResult.GetActor()))
			{
				Destination.Z = Probe.Z - Floor.GetDistanceToFloor() + UCharacterMovementComponent::MIN_FLOOR_DIST;
			}
		}
		return Destination;
	}

	bool FindChargeBlocker(const ACharacter& Character, const FVector& Start, const FVector& End,
		FHitResult& OutHit, bool bSweepCapsule, const AActor* Target = nullptr)
	{
		const UWorld* World = Character.GetWorld();
		const UCapsuleComponent* Capsule = Character.GetCapsuleComponent();
		const UCharacterMovementComponent* Movement = Character.GetCharacterMovement();
		if (!World || !Capsule || !Movement || Start.Equals(End))
		{
			return false;
		}

		FCollisionQueryParams Params(SCENE_QUERY_STAT(MonsterChargeWall), false, &Character);
		if (Target)
		{
			Params.AddIgnoredActor(Target);
		}
		FCollisionObjectQueryParams PotentialBlockers(FCollisionObjectQueryParams::AllObjects);
		PotentialBlockers.RemoveObjectTypesToQuery(ECC_Pawn);
		TArray<FHitResult> Hits;
		const float CapsuleRadius = Capsule->GetScaledCapsuleRadius();
		const float CapsuleHalfHeight = Capsule->GetScaledCapsuleHalfHeight();
		if (bSweepCapsule)
		{
			// Lift the probe slightly so a touching floor does not report a penetrating hit.
			const FVector Lift = FVector::UpVector * 2.0;
			const FCollisionShape Shape = FCollisionShape::MakeCapsule(
				CapsuleRadius, FMath::Max(CapsuleRadius, CapsuleHalfHeight - 2.0f));
			World->SweepMultiByObjectType(Hits, Start + Lift, End + Lift, FQuat::Identity, PotentialBlockers, Shape, Params);
		}
		else
		{
			World->LineTraceMultiByObjectType(Hits, Start, End, PotentialBlockers, Params);
		}

		double HighestStep = Start.Z - CapsuleHalfHeight;
		const bool bCanUseSteps = bSweepCapsule && Movement->IsMovingOnGround()
			&& Movement->CurrentFloor.IsWalkableFloor() && Movement->MaxStepHeight > 0.0f;
		if (bCanUseSteps)
		{
			HighestStep += Movement->MaxStepHeight;
		}

		const auto IsWalkableFloorContact = [Movement](FHitResult Hit)
		{
			// A sweep starting in the current floor can report an upward depenetration.
			if (Hit.bStartPenetrating && Hit.GetComponent() == Movement->CurrentFloor.HitResult.GetComponent())
			{
				Hit.bStartPenetrating = false;
			}
			return Movement->IsWalkable(Hit);
		};
		TOptional<TArray<FHitResult>> HitsAboveSteps;
		for (const FHitResult& Hit : Hits)
		{
			const UPrimitiveComponent* Surface = Hit.GetComponent();
			if (!Surface || Surface->GetCollisionResponseToChannel(Capsule->GetCollisionObjectType()) != ECR_Block
				|| Capsule->GetCollisionResponseToChannel(Surface->GetCollisionObjectType()) != ECR_Block
				|| IsWalkableFloorContact(Hit))
			{
				continue;
			}

			if (bCanUseSteps && Hit.ImpactPoint.Z <= HighestStep && Movement->CanStepUp(Hit))
			{
				// A tall wall can give a low first contact. Confirm clearance above step height
				// before letting the walking solver attempt this step.
				if (!HitsAboveSteps.IsSet())
				{
					const float RaisedHalfHeight = FMath::Max(CapsuleRadius,
						CapsuleHalfHeight - Movement->MaxStepHeight * 0.5f);
					const FVector Lift = FVector::UpVector
						* (Movement->MaxStepHeight + RaisedHalfHeight - CapsuleHalfHeight + 2.0f);
					const FCollisionShape Shape = FCollisionShape::MakeCapsule(CapsuleRadius, RaisedHalfHeight);
					World->SweepMultiByObjectType(HitsAboveSteps.Emplace(), Start + Lift, End + Lift,
						FQuat::Identity, PotentialBlockers, Shape, Params);
				}
				const bool bSurfaceContinuesAboveStep = HitsAboveSteps->ContainsByPredicate(
					[Surface, &IsWalkableFloorContact](const FHitResult& UpperHit)
					{
						return UpperHit.GetComponent() == Surface && !IsWalkableFloorContact(UpperHit);
					});
				if (!bSurfaceContinuesAboveStep)
				{
					continue;
				}
			}

			OutHit = Hit;
			return true;
		}
		return false;
	}
}

UASMonsterChargeAbility::UASMonsterChargeAbility()
{
	bCanHitPlayers = true;
	bAimAtCursor = false;
	bFaceAimDirection = true;
	ImpactPreset = EASImpactPreset::Heavy;
	BaseDamage = 0.0f;
	AttackPowerScale = 1.0f;
	AttackPowerAttribute = UASCombatAttributeSet::GetAttackPowerAttribute();
	IndicatorClass = AASMonsterAttackIndicatorActor::StaticClass();
	FGameplayTagContainer AssetTagsToSet = GetAssetTags();
	AssetTagsToSet.AddTag(ASGameplayTags::Ability_Monster_Attack);
	AssetTagsToSet.AddTag(ASGameplayTags::Ability_Monster_Attack_Charge);
	SetAssetTags(AssetTagsToSet);
	CompletionEventTag = ASGameplayTags::Event_Monster_ComboStep_ChargeFinished;
	ActivationOwnedTags.AddTag(ASGameplayTags::State_Monster_Attacking);
	ActivationOwnedTags.AddTag(ASGameplayTags::State_Monster_Charging);
	ActivationBlockedTags.AddTag(ASGameplayTags::State_Monster_Dead);
	ActivationBlockedTags.AddTag(ASGameplayTags::State_Monster_HitReact);
}

FVector UASMonsterChargeAbility::GetAimDirection_Implementation() const
{
	const AASMonsterCharacter* Monster = Cast<AASMonsterCharacter>(GetAvatarActorFromActorInfo());
	const UASMonsterTargetingComponent* Targeting = Monster ? Monster->GetTargetingComponent() : nullptr;
	const AActor* Target = Targeting ? Targeting->GetTargetActor() : nullptr;
	if (Monster && IsValid(Target))
	{
		const FVector ToTarget = (Target->GetActorLocation() - Monster->GetActorLocation()).GetSafeNormal2D();
		if (!ToTarget.IsNearlyZero())
		{
			return ToTarget;
		}
	}

	return Super::GetAimDirection_Implementation();
}

void UASMonsterChargeAbility::ActivateAbility(const FGameplayAbilitySpecHandle Handle,
	const FGameplayAbilityActorInfo* ActorInfo, const FGameplayAbilityActivationInfo ActivationInfo,
	const FGameplayEventData* TriggerEventData)
{
	UGameplayAbility::ActivateAbility(Handle, ActorInfo, ActivationInfo, TriggerEventData);

	if (!HasSkillAuthority() || !CommitAbility(Handle, ActorInfo, ActivationInfo))
	{
		EndAbility(Handle, ActorInfo, ActivationInfo, true, true);
		return;
	}

	ACharacter* Character = GetOwnerCharacter();
	if (!IsValid(Character) || !Character->GetWorld())
	{
		EndAbility(Handle, ActorInfo, ActivationInfo, true, true);
		return;
	}

	ChargeDirection = GetAimDirection().GetSafeNormal2D();
	if (ChargeDirection.IsNearlyZero())
	{
		FinishCharge(true);
		return;
	}

	Character->SetActorRotation(ChargeDirection.Rotation());
	Character->GetCharacterMovement()->StopMovementImmediately();
	ChargeElapsedTime = 0.0f;
	ChargeStartLocation = Character->GetActorLocation();
	WallDamageLimit.Reset();
	ResolvedChargeDistance = FMath::Max(0.0f, ChargeDistance);
	if (bUseTargetDistance)
	{
		const AASMonsterCharacter* Monster = Cast<AASMonsterCharacter>(Character);
		const UASMonsterTargetingComponent* Targeting = Monster ? Monster->GetTargetingComponent() : nullptr;
		const AActor* Target = Targeting ? Targeting->GetTargetActor() : nullptr;
		if (IsValid(Target))
		{
			const float TargetDistance = FVector::Dist2D(Character->GetActorLocation(), Target->GetActorLocation());
			const float MinimumDistance = FMath::Min(
				FMath::Max(0.0f, MinTargetChargeDistance), ResolvedChargeDistance);
			ResolvedChargeDistance = FMath::Clamp(
				TargetDistance - FMath::Max(0.0f, TargetStopDistance), MinimumDistance, ResolvedChargeDistance);
		}
	}
	ChargeSpeed = ResolvedChargeDistance / FMath::Max(0.01f, ChargeDuration);
	if (bStopOnBlockingHit && ResolvedChargeDistance > 0.0f)
	{
		// Predict along short ground-following steps, matching the path the moving capsule checks.
		const int32 Steps = FMath::Clamp(FMath::CeilToInt(ResolvedChargeDistance / 50.0f), 1, 64);
		const float StepDistance = ResolvedChargeDistance / Steps;
		FVector Start = ChargeStartLocation;
		for (int32 Step = 0; Step < Steps; ++Step)
		{
			const FVector End = GetChargeStepDestination(*Character, Start, ChargeDirection * StepDistance);
			FHitResult WallHit;
			if (FindChargeBlocker(*Character, Start, End, WallHit, true))
			{
				ResolvedChargeDistance = StepDistance * (Step + WallHit.Time);
				SetWallDamageLimit(WallHit, ResolvedChargeDistance);
				break;
			}
			Start = End;
		}
	}
	if (ResolvedChargeDistance > 0.0f)
	{
		// 돌진은 경로를 따르지 않는 직선 이동이라 내비메시(걸을 수 있는 땅) 밖까지 나갈 수 있고, 거기서는 길찾기가 시작되지 않는다.
		// 내비메시가 끝나는 곳까지만 가도록 거리를 미리 줄여서 예고 표시의 길이도 맞춘다(실제 이동은 TickCharge 가 걸음마다 다시 본다).
		// 내비메시는 벽에서 조금 물러나 있으므로, 벽 바로 앞에서 끊기는 경우는 벽까지 가는 거리 그대로 둔다.
		// 바닥 높이를 따라가지 않는 수평선으로 재므로 수직 범위는 거리만큼 넓게 준다.
		bool bLeavesNavigation = false;
		const FVector NavigationEnd = UASCharacterMovementComponent::LimitMoveToNavigation(*Character, ChargeStartLocation,
			ChargeStartLocation + ChargeDirection * ResolvedChargeDistance, &bLeavesNavigation, ResolvedChargeDistance);
		const float NavigationDistance = static_cast<float>(FVector::Dist2D(ChargeStartLocation, NavigationEnd));
		if (bLeavesNavigation && (!WallDamageLimit.IsSet()
			|| ResolvedChargeDistance - NavigationDistance > UASCharacterMovementComponent::NavLimitWallLookAhead))
		{
			ResolvedChargeDistance = NavigationDistance;
			WallDamageLimit.Reset();
		}
	}
	HitTargets.Reset();
	HitMassTargets.Reset();

	if (WindupDuration > 0.0f)
	{
		SpawnChargeIndicator();
		Character->GetWorldTimerManager().SetTimer(WindupTimerHandle, this, &UASMonsterChargeAbility::BeginCharge,
			WindupDuration, false);
		return;
	}

	BeginCharge();
}

void UASMonsterChargeAbility::EndAbility(const FGameplayAbilitySpecHandle Handle,
	const FGameplayAbilityActorInfo* ActorInfo, const FGameplayAbilityActivationInfo ActivationInfo,
	bool bReplicatedEndAbility, bool bWasCancelled)
{
	if (ACharacter* Character = GetOwnerCharacter())
	{
		Character->GetWorldTimerManager().ClearTimer(WindupTimerHandle);
		Character->GetWorldTimerManager().ClearTimer(ChargeTimerHandle);
	}

	DestroyChargeIndicator();
	EndChargePawnCollisionIgnore();
	HitTargets.Reset();
	HitMassTargets.Reset();
	ChargeElapsedTime = 0.0f;
	ChargeSpeed = 0.0f;
	ResolvedChargeDistance = 0.0f;
	WallDamageLimit.Reset();

	Super::EndAbility(Handle, ActorInfo, ActivationInfo, bReplicatedEndAbility, bWasCancelled);
}

void UASMonsterChargeAbility::BeginCharge()
{
	if (!IsActive())
	{
		return;
	}

	DestroyChargeIndicator();
	BeginChargePawnCollisionIgnore();
	ApplyChargeHitDamage();

	if (ACharacter* Character = GetOwnerCharacter())
	{
		Character->GetWorldTimerManager().SetTimer(ChargeTimerHandle, this, &UASMonsterChargeAbility::TickCharge,
			FMath::Max(0.005f, MovementTickInterval), true);
	}
}

void UASMonsterChargeAbility::BeginChargePawnCollisionIgnore()
{
	ACharacter* Character = GetOwnerCharacter();
	UCapsuleComponent* Capsule = Character ? Character->GetCapsuleComponent() : nullptr;
	if (!Capsule || bIsIgnoringPawnCollision)
	{
		return;
	}

	PreviousPawnCollisionResponse = Capsule->GetCollisionResponseToChannel(ECC_Pawn);
	Capsule->SetCollisionResponseToChannel(ECC_Pawn, ECR_Ignore);
	bIsIgnoringPawnCollision = true;
}

void UASMonsterChargeAbility::EndChargePawnCollisionIgnore()
{
	ACharacter* Character = GetOwnerCharacter();
	UCapsuleComponent* Capsule = Character ? Character->GetCapsuleComponent() : nullptr;
	if (!Capsule || !bIsIgnoringPawnCollision)
	{
		return;
	}

	Capsule->SetCollisionResponseToChannel(ECC_Pawn, PreviousPawnCollisionResponse);
	bIsIgnoringPawnCollision = false;
}

void UASMonsterChargeAbility::TickCharge()
{
	ACharacter* Character = GetOwnerCharacter();
	UWorld* World = Character ? Character->GetWorld() : nullptr;
	if (!IsValid(Character) || !World)
	{
		FinishCharge(true);
		return;
	}

	const float SafeDuration = FMath::Max(0.01f, ChargeDuration);
	const float TickInterval = FMath::Max(0.005f, MovementTickInterval);
	const float RemainingTime = FMath::Max(0.0f, SafeDuration - ChargeElapsedTime);
	const float StepTime = FMath::Min(TickInterval, RemainingTime);
	const FVector Start = Character->GetActorLocation();
	const float TraveledDistance = FVector::DotProduct(Start - ChargeStartLocation, ChargeDirection);
	const float RemainingDistance = FMath::Max(0.0f, ResolvedChargeDistance - TraveledDistance);
	const float StepDistance = bStopOnBlockingHit
		? FMath::Min(ChargeSpeed * StepTime, RemainingDistance)
		: ChargeSpeed * StepTime;
	FVector NextLocation = Start + ChargeDirection * StepDistance;
	if (bStopOnBlockingHit && StepDistance > UE_KINDA_SMALL_NUMBER)
	{
		NextLocation = GetChargeStepDestination(*Character, Start, ChargeDirection * StepDistance);
	}
	FHitResult WallHit;
	// 내비메시(걸을 수 있는 땅)가 끝나는 곳을 넘지 않는다. 거기서 더 나아가지 못하면 아래 종료 조건(진행 없음)으로 돌진이 끝난다.
	// 내비메시는 벽에서 조금 물러나 있어서 벽에 닿기 전에 여기서 먼저 멈춘다. 멈춘 곳 바로 앞에 벽이 있으면 벽에 부딪힌 것으로 처리한다.
	bool bLeavesNavigation = false;
	const FVector NavigationEnd = UASCharacterMovementComponent::LimitMoveToNavigation(*Character, Start, NextLocation,
		&bLeavesNavigation);
	FHitResult WallAhead;
	bool bWallAhead = false;
	if (bLeavesNavigation)
	{
		NextLocation = NavigationEnd;
		bWallAhead = bStopOnBlockingHit && FindChargeBlocker(*Character, NavigationEnd,
			NavigationEnd + ChargeDirection * UASCharacterMovementComponent::NavLimitWallLookAhead, WallAhead, true);
	}
	bool bReachedWall = bStopOnBlockingHit
		&& FindChargeBlocker(*Character, Start, NextLocation, WallHit, true);
	if (bReachedWall)
	{
		const float StepReach = static_cast<float>(FVector::DotProduct(NextLocation - Start, ChargeDirection));
		NextLocation = FMath::Lerp(Start, NextLocation, WallHit.Time);
		SetWallDamageLimit(WallHit, TraveledDistance + StepReach * WallHit.Time);
	}
	else if (bWallAhead)
	{
		bReachedWall = true;
		SetWallDamageLimit(WallAhead, TraveledDistance + static_cast<float>(FVector::DotProduct(NextLocation - Start, ChargeDirection)));
	}

	FHitResult SweepHit;
	Character->SetActorLocation(NextLocation, true, &SweepHit, ETeleportType::None);
	UCharacterMovementComponent* Movement = Character->GetCharacterMovement();
	if (bStopOnBlockingHit && !bReachedWall && SweepHit.IsValidBlockingHit()
		&& Movement->IsMovingOnGround() && Movement->CanStepUp(SweepHit))
	{
		// The capsule can meet the edge of a small step before its center reaches the raised floor.
		const FVector Remaining = ChargeDirection * StepDistance * (1.0f - SweepHit.Time);
		Movement->StepUp(Movement->GetGravityDirection(), Remaining, SweepHit);
	}
	ChargeElapsedTime += StepTime;

	ApplyChargeHitDamage();

	const float StepProgress = FVector::DotProduct(Character->GetActorLocation() - Start, ChargeDirection);
	if (ChargeElapsedTime >= SafeDuration || (bStopOnBlockingHit
		&& (bReachedWall || StepProgress <= UE_KINDA_SMALL_NUMBER
			|| TraveledDistance + StepProgress >= ResolvedChargeDistance - UE_KINDA_SMALL_NUMBER)))
	{
		EndChargeMovement();
		HandleChargeMovementFinished();
	}
}

void UASMonsterChargeAbility::HandleChargeMovementFinished()
{
	FinishCharge(false);
}

void UASMonsterChargeAbility::EndChargeMovement()
{
	if (ACharacter* Character = GetOwnerCharacter())
	{
		Character->GetWorldTimerManager().ClearTimer(ChargeTimerHandle);
		Character->GetCharacterMovement()->StopMovementImmediately();
	}

	EndChargePawnCollisionIgnore();
}

void UASMonsterChargeAbility::FinishCharge(bool bWasCancelled)
{
	FinishComboStep(bWasCancelled);
}

void UASMonsterChargeAbility::SetWallDamageLimit(const FHitResult& WallHit, const float DistanceBeforeWall)
{
	const float WallDistance = FMath::Max(0.0,
		FVector::DotProduct(WallHit.ImpactPoint - ChargeStartLocation, ChargeDirection));
	const float ReachableDistance = DistanceBeforeWall + FMath::Max(1.0f, HitRadius);
	const float OriginalLimit = ChargeSpeed * FMath::Max(0.01f, ChargeDuration);
	WallDamageLimit = FMath::Min3(WallDamageLimit.Get(OriginalLimit), WallDistance, ReachableDistance);
}

void UASMonsterChargeAbility::ApplyChargeHitDamage()
{
	ACharacter* Character = GetOwnerCharacter();
	UWorld* World = Character ? Character->GetWorld() : nullptr;
	if (!IsValid(Character) || !World)
	{
		return;
	}

	if (UASCombatTargetSubsystem* CombatTargets = World->GetSubsystem<UASCombatTargetSubsystem>())
	{
		FASCombatTargetQuery Query;
		Query.SearchOrigin = Character->GetActorLocation();
		Query.SearchRadius = FMath::Max(1.0f, HitRadius);
		Query.Instigator = Character;
		Query.bCanHitPlayers = bCanHitPlayers;
		const FGameplayEffectSpecHandle DamageSpec = MakeDamageSpec();
		if (!DamageSpec.IsValid())
		{
			return;
		}
		FASCombatImpactContext ImpactContext;
		ImpactContext.Preset = ImpactPreset;
		ImpactContext.HitLocation = Character->GetActorLocation();
		ImpactContext.HitDirection = ChargeDirection;
		if (!Query.bCanHitPlayers && !bStopOnBlockingHit)
		{
			CombatTargets->ResolveAndApply(Query, MakeArrayView(&DamageSpec, 1), ImpactContext, &HitTargets);
			return;
		}

		const auto IsBlockedByWall = [&](const FVector& TargetLocation, const AActor* Target)
		{
			if (!bStopOnBlockingHit)
			{
				return false;
			}
			const double TargetDistance = FVector::DotProduct(TargetLocation - ChargeStartLocation, ChargeDirection);
			FHitResult Hit;
			return (WallDamageLimit.IsSet() && TargetDistance > WallDamageLimit.GetValue())
				|| FindChargeBlocker(*Character, Query.SearchOrigin, TargetLocation, Hit, false, Target);
		};

		Query.Domain = EASCombatTargetDomain::ActorOnly;
		for (AActor* Target : CombatTargets->FindActorTargets(Query))
		{
			if (!IsValid(Target) || HitTargets.ContainsActor(Target) || IsBlockedByWall(Target->GetActorLocation(), Target))
			{
				continue;
			}
			const bool bEffectsApplied = UASCombatTargetSubsystem::ApplyEffectSpecToActor(DamageSpec, Target, ImpactContext) > 0;
			AASPlayerCharacter* Player = Cast<AASPlayerCharacter>(Target);
			const bool bKnockbackApplied = IsValid(Player) && Player->ApplyChargeKnockback(ChargeDirection, bEffectsApplied);
			if (bEffectsApplied || bKnockbackApplied)
			{
				HitTargets.AddActor(Target);
			}
		}

		if (!Query.bCanHitPlayers)
		{
			Query.Domain = EASCombatTargetDomain::MassOnly;
			Query.Shape = EASCombatTargetShape::Segment;
			Query.EndLocation = Query.SearchOrigin;
			TArray<FASCombatTargetRef> MassTargets;
			CombatTargets->FindTargetsAlongSegment(Query, MassTargets);
			for (const FASCombatTargetRef& Target : MassTargets)
			{
				const uint64 TargetId = Target.GetMassTargetId();
				if (!HitMassTargets.Contains(TargetId) && !IsBlockedByWall(Target.GetLocation(), nullptr)
					&& CombatTargets->ApplyEffectSpecsToTarget(Target, MakeArrayView(&DamageSpec, 1),
						Character, ImpactContext).HasAnyHit())
				{
					HitMassTargets.Add(TargetId);
				}
			}
		}
	}
}

void UASMonsterChargeAbility::SpawnChargeIndicator()
{
	ACharacter* Character = GetOwnerCharacter();
	UWorld* World = Character ? Character->GetWorld() : nullptr;
	if (!IsValid(Character) || !World || !IndicatorClass)
	{
		return;
	}

	const float IndicatorDistance = WallDamageLimit.Get(ResolvedChargeDistance);
	if (WallDamageLimit.IsSet() && IndicatorDistance <= UE_KINDA_SMALL_NUMBER)
	{
		return;
	}
	const FVector IndicatorLocation = ChargeStartLocation + ChargeDirection * (IndicatorDistance * 0.5f);
	const FTransform SpawnTransform(ChargeDirection.Rotation(), IndicatorLocation);
	AASMonsterAttackIndicatorActor* Indicator = World->SpawnActorDeferred<AASMonsterAttackIndicatorActor>(
		IndicatorClass, SpawnTransform, Character, nullptr, ESpawnActorCollisionHandlingMethod::AlwaysSpawn);
	if (!Indicator)
	{
		return;
	}

	Indicator->InitializeIndicator(EASMonsterAttackIndicatorShape::Rectangle, 0.0f, IndicatorDistance,
		IndicatorWidth, WindupDuration);
	Indicator->FinishSpawning(SpawnTransform);
	ActiveIndicator = Indicator;
}

void UASMonsterChargeAbility::DestroyChargeIndicator()
{
	if (AASMonsterAttackIndicatorActor* Indicator = ActiveIndicator.Get())
	{
		Indicator->Destroy();
	}

	ActiveIndicator.Reset();
}
