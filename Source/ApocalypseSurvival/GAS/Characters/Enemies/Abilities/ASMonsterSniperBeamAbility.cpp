#include "GAS/Characters/Enemies/Abilities/ASMonsterSniperBeamAbility.h"

#include "AbilitySystemComponent.h"
#include "AIController.h"
#include "Animation/AnimMontage.h"
#include "Characters/Enemy/ASMonsterBeamTelegraphActor.h"
#include "Characters/Enemy/ASMonsterPoisonChargeActor.h"
#include "Characters/Enemy/ASMonsterCharacter.h"
#include "Characters/Enemy/Components/ASMonsterTargetingComponent.h"
#include "Characters/Enemy/Data/ASMonsterTags.h"
#include "Characters/Enemy/Data/ASMonsterDefinition.h"
#include "Components/SkeletalMeshComponent.h"
#include "CollisionQueryParams.h"
#include "Core/Combat/ASCombatTargetSubsystem.h"
#include "Engine/World.h"
#include "GAS/Attributes/ASCombatAttributeSet.h"
#include "GAS/Effects/ASMonsterDamageGameplayEffect.h"
#include "GameFramework/Character.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "GameplayAbilitySpec.h"
#include "Skills/ASSkillTags.h"
#include "TimerManager.h"

UASMonsterSniperBeamAbility::UASMonsterSniperBeamAbility()
{
	bCanHitPlayers = true;
	bAimAtCursor = false;
	bFaceAimDirection = false;
	bStopMovementWhileCasting = true;
	ImpactPreset = EASImpactPreset::Standard;
	BaseDamage = 0.0f;
	AttackPowerScale = 2.25f;
	AttackPowerAttribute = UASCombatAttributeSet::GetAttackPowerAttribute();
	// BP에서 DamageEffectClass를 따로 지정하지 않아도 빔이 항상 유효한 피해 Spec을 만든다.
	DamageEffectClass = UASMonsterDamageGameplayEffect::StaticClass();
	TelegraphClass = AASMonsterBeamTelegraphActor::StaticClass();

	FGameplayTagContainer AssetTagsToSet = GetAssetTags();
	AssetTagsToSet.AddTag(ASGameplayTags::Ability_Monster_Attack_SniperBeam);
	AssetTagsToSet.AddTag(ASGameplayTags::Ability_Monster_Attack);
	SetAssetTags(AssetTagsToSet);
	ActivationOwnedTags.AddTag(ASGameplayTags::State_Monster_Attacking);
	ActivationOwnedTags.AddTag(ASGameplayTags::State_Monster_Aiming);
	ActivationBlockedTags.AddTag(ASGameplayTags::State_Monster_Dead);
	ActivationBlockedTags.AddTag(ASGameplayTags::State_Monster_HitReact);
}

void UASMonsterSniperBeamAbility::ActivateAbility(const FGameplayAbilitySpecHandle Handle,
	const FGameplayAbilityActorInfo* ActorInfo, const FGameplayAbilityActivationInfo ActivationInfo,
	const FGameplayEventData* TriggerEventData)
{
	UGameplayAbility::ActivateAbility(Handle, ActorInfo, ActivationInfo, TriggerEventData);
	bBeamFired = false;
	if (!HasSkillAuthority() || !ResolveBeamConfig() || !LockTarget()
		|| !CommitAbility(Handle, ActorInfo, ActivationInfo))
	{
		EndAbility(Handle, ActorInfo, ActivationInfo, true, true);
		return;
	}

	ACharacter* Character = GetOwnerCharacter();
	UWorld* World = Character ? Character->GetWorld() : nullptr;
	if (!Character || !World)
	{
		FinishBeam(true);
		return;
	}

	UCharacterMovementComponent* Movement = Character->GetCharacterMovement();
	Movement->StopMovementImmediately();
	if (AAIController* Controller = Cast<AAIController>(Character->GetController()))
	{
		Controller->StopMovement();
	}
	// 조준은 Ability만 소유한다. Controller Focus가 고정 단계의 방향을 덮어쓰지 못하게 한다.
	bSavedOrientToMovement = Movement->bOrientRotationToMovement;
	bSavedControllerDesiredRotation = Movement->bUseControllerDesiredRotation;
	bSavedControllerYaw = Character->bUseControllerRotationYaw;
	bSavedRotation = true;
	Movement->bOrientRotationToMovement = false;
	Movement->bUseControllerDesiredRotation = false;
	Character->bUseControllerRotationYaw = false;

	if (const AASMonsterCharacter* Monster = Cast<AASMonsterCharacter>(Character);
		bUsePatternConfig && Monster && Monster->IsEliteSpider())
	{
		if (USkeletalMeshComponent* Mesh = Character->GetMesh(); Mesh && Mesh->IsRegistered())
		{
			// 공격 태그가 방금 활성화됐다. 첫 조준 원점이 휴식 중의 본 위치를 쓰지 않게 한다.
			Mesh->RefreshBoneTransforms();
		}
	}
	LastTrackingUpdateTime = World->GetTimeSeconds();
	UpdateTrackingAim();
	if (!IsActive()) return;
	if (ActiveConfig.TelegraphClass)
	{
		const FTransform SpawnTransform(LockedDirection.Rotation(), LockedStartLocation);
		AASMonsterBeamTelegraphActor* NewTelegraph = World->SpawnActorDeferred<AASMonsterBeamTelegraphActor>(
			ActiveConfig.TelegraphClass, SpawnTransform, Character, nullptr, ESpawnActorCollisionHandlingMethod::AlwaysSpawn);
		if (NewTelegraph)
		{
			NewTelegraph->InitializeBeam(LockedStartLocation, LockedDirection, LockedLength, ActiveConfig.BeamWidth,
				ActiveConfig.TrackingDuration + ActiveConfig.LockDuration, ActiveConfig.TrackingDuration);
			NewTelegraph->FinishSpawning(SpawnTransform);
			Telegraph = NewTelegraph;
		}
	}
	if (!Telegraph.IsValid())
	{
		FinishBeam(true);
		return;
	}
	if (bUsePatternConfig)
	{
		// 추적 중에는 Montage를 재생하지 않아 기존 Locomotion TurnL/TurnR가 다리를 움직인다.
		// 입의 축적 이펙트는 계속 진행하고, 고정 자세는 LockAim에서만 시작한다.
		if (ActiveConfig.ChargeVFX)
		{
			const FTransform Transform(Character->GetActorRotation(), GetMuzzleLocation());
			AASMonsterPoisonChargeActor* Charge = World->SpawnActorDeferred<AASMonsterPoisonChargeActor>(
				AASMonsterPoisonChargeActor::StaticClass(), Transform, Character, Character,
				ESpawnActorCollisionHandlingMethod::AlwaysSpawn);
			if (Charge)
			{
				Charge->FinishSpawning(Transform);
				Charge->InitializeCharge(*Character->GetMesh(), ActiveConfig.MuzzleSocketName,
					ActiveConfig.ChargeVFX, ActiveConfig.TrackingDuration + ActiveConfig.LockDuration,
					ActiveConfig.MuzzleForwardClearance);
				PoisonCharge = Charge;
			}
		}
	}

	if (!bUsePatternConfig)
	{
		// 레거시 엘리트 B의 기존 갱신 정책은 유지한다.
		World->GetTimerManager().SetTimer(TrackingTimerHandle, this,
			&UASMonsterSniperBeamAbility::UpdateTrackingAim, TrackingUpdateInterval, true);
	}
	World->GetTimerManager().SetTimer(LockTimerHandle, this,
		&UASMonsterSniperBeamAbility::LockAim, ActiveConfig.TrackingDuration, false);
	World->GetTimerManager().SetTimer(FireTimerHandle, this,
		&UASMonsterSniperBeamAbility::FireBeam, ActiveConfig.TrackingDuration + ActiveConfig.LockDuration, false);
}

void UASMonsterSniperBeamAbility::EndAbility(const FGameplayAbilitySpecHandle Handle,
	const FGameplayAbilityActorInfo* ActorInfo, const FGameplayAbilityActivationInfo ActivationInfo,
	const bool bReplicatedEndAbility, const bool bWasCancelled)
{
	if (ACharacter* Character = GetOwnerCharacter())
	{
		Character->GetWorldTimerManager().ClearTimer(TrackingTimerHandle);
		Character->GetWorldTimerManager().ClearTimer(LockTimerHandle);
		Character->GetWorldTimerManager().ClearTimer(FireTimerHandle);
		Character->GetWorldTimerManager().ClearTimer(RecoveryTimerHandle);
		if (bSavedRotation)
		{
			Character->GetCharacterMovement()->bOrientRotationToMovement = bSavedOrientToMovement;
			Character->GetCharacterMovement()->bUseControllerDesiredRotation = bSavedControllerDesiredRotation;
			Character->bUseControllerRotationYaw = bSavedControllerYaw;
		}
	}

	if (UAbilitySystemComponent* ASC = GetAbilitySystemComponentFromActorInfo())
	{
		ASC->RemoveLooseGameplayTag(ASGameplayTags::State_Monster_AimLocked);
	}

	DestroyTelegraph();
	ClearPoisonCharge();
	LockedTarget.Reset();
	bAimLocked = false;
	bSavedRotation = false;
	Super::EndAbility(Handle, ActorInfo, ActivationInfo, bReplicatedEndAbility, bWasCancelled);
}

bool UASMonsterSniperBeamAbility::ResolveBeamConfig()
{
	// 레거시 엘리트 B Blueprint는 기존 프로퍼티 값을 그대로 사용한다.
	ActiveConfig = FASMonsterSniperBeamPatternConfig();
	ActiveConfig.TrackingDuration = TrackingDuration;
	ActiveConfig.LockDuration = LockDuration;
	ActiveConfig.BeamLength = BeamLength;
	ActiveConfig.BeamWidth = BeamWidth;
	ActiveConfig.TelegraphClass = TelegraphClass;
	ActiveConfig.ActionDuration = 0.0f;
	ActiveConfig.RecoveryTime = 0.0f;
	ActiveConfig.MuzzleSocketName = NAME_None;
	bUsePatternConfig = false;
	const AASMonsterCharacter* Monster = Cast<AASMonsterCharacter>(GetOwnerCharacter());
	const UASMonsterDefinition* Definition = Monster ? Monster->GetMonsterDefinition() : nullptr;
	const FGameplayAbilitySpec* Spec = GetCurrentAbilitySpec();
	if (Definition && Definition->PatternSet && Spec)
	{
		for (const FGameplayTag& Id : Spec->GetDynamicSpecSourceTags())
		{
			FASMonsterPatternEntry Pattern;
			if (!Definition->PatternSet->ResolvePatternConfig(Id, Pattern)) continue;
			if (const FASMonsterSniperBeamPatternConfig* Config =
				Pattern.RuntimeConfig.GetPtr<FASMonsterSniperBeamPatternConfig>())
			{
				ActiveConfig = *Config;
				bUsePatternConfig = true;
				break;
			}
		}
	}
	if (bUsePatternConfig)
	{
		const USkeletalMeshComponent* Mesh = Monster ? Monster->GetMesh() : nullptr;
		if (!Mesh || ActiveConfig.MuzzleSocketName.IsNone()
			|| !Mesh->DoesSocketExist(ActiveConfig.MuzzleSocketName) || !ActiveConfig.Montage
			|| !ActiveConfig.TelegraphClass)
		{
			UE_LOG(LogTemp, Error, TEXT("[SniperBeam] Missing mouth socket, montage or telegraph in PatternSet for %s."), *GetNameSafe(Monster));
			return false;
		}
		for (const FName Section : {ActiveConfig.WindupSection, ActiveConfig.ActionSection, ActiveConfig.RecoverySection})
		{
			if (ActiveConfig.Montage->GetSectionIndex(Section) == INDEX_NONE)
			{
				UE_LOG(LogTemp, Error, TEXT("[SniperBeam] Missing montage section %s."), *Section.ToString());
				return false;
			}
		}
	}
	ActiveConfig.TrackingDuration = FMath::Max(0.05f, ActiveConfig.TrackingDuration);
	ActiveConfig.LockDuration = FMath::Max(0.05f, ActiveConfig.LockDuration);
	ActiveConfig.BeamLength = FMath::Max(1.0f, ActiveConfig.BeamLength);
	ActiveConfig.BeamWidth = FMath::Max(1.0f, ActiveConfig.BeamWidth);
	return true;
}

bool UASMonsterSniperBeamAbility::LockTarget()
{
	const AASMonsterCharacter* Monster = Cast<AASMonsterCharacter>(GetAvatarActorFromActorInfo());
	const UASMonsterTargetingComponent* Targeting = Monster ? Monster->GetTargetingComponent() : nullptr;
	AActor* Target = Targeting ? Targeting->GetTargetActor() : nullptr;
	if (!IsValid(Target))
	{
		return false;
	}

	LockedTarget = Target;
	bAimLocked = false;
	return true;
}

void UASMonsterSniperBeamAbility::UpdateTrackingAim()
{
	if (!IsActive() || bAimLocked)
	{
		return;
	}

	AActor* Avatar = GetAvatarActorFromActorInfo();
	AActor* Target = LockedTarget.Get();
	if (!IsValid(Avatar) || !IsValid(Target))
	{
		FinishBeam(true);
		return;
	}

	FVector DesiredDirection = (Target->GetActorLocation() - Avatar->GetActorLocation()).GetSafeNormal2D();
	if (DesiredDirection.IsNearlyZero())
	{
		DesiredDirection = Avatar->GetActorForwardVector().GetSafeNormal2D();
	}
	if (bUsePatternConfig)
	{
		UWorld* World = Avatar->GetWorld();
		if (!World) return;
		const double Now = World->GetTimeSeconds();
		const float DeltaSeconds = static_cast<float>(FMath::Max(0.0, Now - LastTrackingUpdateTime));
		LastTrackingUpdateTime = Now;
		const FRotator CurrentRotation(0.0f, Avatar->GetActorRotation().Yaw, 0.0f);
		const FRotator SmoothedRotation = FMath::RInterpTo(CurrentRotation, DesiredDirection.Rotation(),
			DeltaSeconds, FMath::Max(0.01f, TrackingInterpSpeed));
		const FRotator Rotation = FMath::RInterpConstantTo(CurrentRotation, SmoothedRotation,
			DeltaSeconds, FMath::Max(1.0f, TrackingYawRate));
		Avatar->SetActorRotation(Rotation);
		// 목표 방향 대신 실제 몸 방향을 사용해야 입, 예고선, 발사 경로가 일치한다.
		LockedDirection = Avatar->GetActorForwardVector().GetSafeNormal2D();
		// LockAim의 마지막 수동 갱신에서도 기존 다음 프레임 예약이 남지 않게 한다.
		World->GetTimerManager().ClearTimer(TrackingTimerHandle);
		TrackingTimerHandle = World->GetTimerManager().SetTimerForNextTick(
			this, &UASMonsterSniperBeamAbility::UpdateTrackingAim);
	}
	else
	{
		LockedDirection = DesiredDirection;
		Avatar->SetActorRotation(LockedDirection.Rotation());
	}
	RefreshBeamPath();
}

void UASMonsterSniperBeamAbility::RefreshBeamPath()
{
	if (!IsActive())
	{
		return;
	}

	LockedStartLocation = bAimLocked && PoisonCharge.IsValid()
		? PoisonCharge->GetActorLocation() : GetMuzzleLocation();
	LockedLength = GetBlockedBeamLength(LockedStartLocation, LockedDirection);

	if (AASMonsterBeamTelegraphActor* ActiveTelegraph = Telegraph.Get())
	{
		ActiveTelegraph->UpdateBeamTransform(LockedStartLocation, LockedDirection, LockedLength);
	}
}

void UASMonsterSniperBeamAbility::LockAim()
{
	if (!IsActive())
	{
		return;
	}

	UpdateTrackingAim();
	if (!IsActive()) return;
	bAimLocked = true;
	if (ACharacter* Character = GetOwnerCharacter())
	{
		Character->GetWorldTimerManager().SetTimer(TrackingTimerHandle,
			this, &ThisClass::RefreshBeamPath, FMath::Max(0.01f, TrackingUpdateInterval), true);
	}

	if (UAbilitySystemComponent* ASC = GetAbilitySystemComponentFromActorInfo())
	{
		ASC->AddLooseGameplayTag(ASGameplayTags::State_Monster_AimLocked);
	}

	if (AASMonsterBeamTelegraphActor* ActiveTelegraph = Telegraph.Get())
	{
		ActiveTelegraph->SetPhase(EASMonsterBeamTelegraphPhase::Locked);
	}
	if (bUsePatternConfig)
	{
		// WindupStart만 고정 구간에 맞춰 재생한다. Action/Recovery의 속도는 FireBeam에서 복구한다.
		const int32 SectionIndex = ActiveConfig.Montage->GetSectionIndex(ActiveConfig.WindupSection);
		const float WindupLength = ActiveConfig.Montage->GetSectionLength(SectionIndex);
		const float RateScale = FMath::Max(0.01f, FMath::Abs(ActiveConfig.Montage->RateScale));
		const float PlayRate = WindupLength / (ActiveConfig.LockDuration * RateScale);
		if (!PlayPresentationMontage(ActiveConfig.Montage, PlayRate, ActiveConfig.WindupSection))
		{
			FinishBeam(true);
		}
	}
}

void UASMonsterSniperBeamAbility::FireBeam()
{
	if (!IsActive() || !HasSkillAuthority() || bBeamFired)
	{
		return;
	}

	if (!bAimLocked)
	{
		LockAim();
	}
	if (!IsActive()) return;
	bBeamFired = true;
	if (UWorld* World = GetWorld())
	{
		World->GetTimerManager().ClearTimer(TrackingTimerHandle);
	}
	// Use the final muzzle position and blocker length for both damage and firing feedback.
	RefreshBeamPath();
	if (bUsePatternConfig)
	{
		if (UAbilitySystemComponent* ASC = GetAbilitySystemComponentFromActorInfo();
			ASC && ASC->IsAnimatingAbility(this) && ASC->GetCurrentMontage() == ActiveConfig.Montage)
		{
			ASC->CurrentMontageSetPlayRate(1.0f);
		}
		JumpPresentationMontageSection(ActiveConfig.ActionSection);
	}
	if (AASMonsterPoisonChargeActor* Charge = PoisonCharge.Get())
	{
		Charge->ReleaseAsBeamSource(LockedStartLocation, LockedDirection, ActiveConfig.BeamDisplayDuration);
		PoisonCharge.Reset();
	}

	AActor* Avatar = GetAvatarActorFromActorInfo();
	UWorld* World = Avatar ? Avatar->GetWorld() : nullptr;
	if (IsValid(Avatar) && World && !LockedDirection.IsNearlyZero())
	{
		if (UASCombatTargetSubsystem* CombatTargets = World->GetSubsystem<UASCombatTargetSubsystem>())
		{
			FASCombatTargetQuery Query;
			Query.Shape = EASCombatTargetShape::Box;
			Query.SearchOrigin = LockedStartLocation + LockedDirection * (LockedLength * 0.5f);
			Query.Direction = LockedDirection;
			Query.BoxHalfExtent = FVector(LockedLength * 0.5f, ActiveConfig.BeamWidth * 0.5f, 100.0f);
			Query.Instigator = Avatar;
			Query.Domain = EASCombatTargetDomain::ActorOnly;
			Query.bCanHitPlayers = true;

			FASCombatImpactContext ImpactContext;
			ImpactContext.Preset = ImpactPreset;
			ImpactContext.HitLocation = LockedStartLocation;
			ImpactContext.HitDirection = LockedDirection;
			FGameplayEffectSpecHandle DamageSpec = MakeDamageSpec();
			if (bUsePatternConfig)
			{
				DamageSpec = MakeOutgoingGameplayEffectSpec(ActiveConfig.DamageEffectClass
					? ActiveConfig.DamageEffectClass : TSubclassOf<UGameplayEffect>(UASMonsterDamageGameplayEffect::StaticClass()), GetAbilityLevel());
				if (DamageSpec.IsValid())
				{
					const UAbilitySystemComponent* ASC = GetAbilitySystemComponentFromActorInfo();
					const float Power = ASC ? ASC->GetNumericAttribute(UASCombatAttributeSet::GetAttackPowerAttribute()) : 0.0f;
					DamageSpec.Data->SetSetByCallerMagnitude(ASGameplayTags::Data_Damage,
						-FMath::Max(0.0f, ActiveConfig.BaseDamage + Power * ActiveConfig.AttackPowerScale));
				}
			}
			// 이미 생성된 Blueprint가 과거의 null 기본값을 직렬화한 경우에도 피해가 빠지지 않게 한다.
			if (!DamageSpec.IsValid() && !bUsePatternConfig)
			{
				DamageSpec = MakeOutgoingGameplayEffectSpec(UASMonsterDamageGameplayEffect::StaticClass(), GetAbilityLevel());
				if (DamageSpec.IsValid())
				{
					DamageSpec.Data->SetSetByCallerMagnitude(ASGameplayTags::Data_Damage, -CalculateDamage());
				}
			}

			if (DamageSpec.IsValid())
			{
				TArray<FGameplayEffectSpecHandle> Effects;
				Effects.Add(DamageSpec);
				if (bUsePatternConfig && ActiveConfig.OnHitStatusEffectClass)
				{
					FGameplayEffectSpecHandle Status = MakeOutgoingGameplayEffectSpec(ActiveConfig.OnHitStatusEffectClass, GetAbilityLevel());
					if (Status.IsValid()) Effects.Add(Status);
				}
				if (LockedLength < ActiveConfig.BeamLength)
				{
					for (AActor* Target : CombatTargets->FindActorTargets(Query))
					{
						// Target capsules can overlap the box from beyond its wall-clipped end.
						if (FVector::DotProduct(Target->GetActorLocation() - LockedStartLocation, LockedDirection) <= LockedLength)
						{
							UASCombatTargetSubsystem::ApplyEffectSpecsToActor(MakeArrayView(Effects), Target, ImpactContext);
						}
					}
				}
				else
				{
					CombatTargets->ResolveAndApply(Query, MakeArrayView(Effects), ImpactContext);
				}
			}
		}
	}

	if (AASMonsterBeamTelegraphActor* ActiveTelegraph = Telegraph.Get())
	{
		ActiveTelegraph->NotifyBeamFired(ActiveConfig.BeamVFX, ActiveConfig.BeamDisplayDuration);
	}

	DestroyTelegraph();
	if (ActiveConfig.ActionDuration > 0.0f && World)
	{
		World->GetTimerManager().SetTimer(RecoveryTimerHandle, this,
			&ThisClass::BeginRecovery, ActiveConfig.ActionDuration, false);
	}
	else BeginRecovery();
}

void UASMonsterSniperBeamAbility::BeginRecovery()
{
	if (!IsActive()) return;
	if (bUsePatternConfig) JumpPresentationMontageSection(ActiveConfig.RecoverySection);
	if (ActiveConfig.RecoveryTime > 0.0f && GetWorld())
	{
		GetWorld()->GetTimerManager().SetTimer(RecoveryTimerHandle, this,
			&ThisClass::FinishRecovery, ActiveConfig.RecoveryTime, false);
	}
	else FinishRecovery();
}

void UASMonsterSniperBeamAbility::FinishRecovery()
{
	FinishBeam(false);
}

void UASMonsterSniperBeamAbility::ClearPoisonCharge()
{
	if (AASMonsterPoisonChargeActor* Charge = PoisonCharge.Get()) Charge->Destroy();
	PoisonCharge.Reset();
}

void UASMonsterSniperBeamAbility::FinishBeam(const bool bWasCancelled)
{
	if (IsActive())
	{
		EndAbility(CurrentSpecHandle, CurrentActorInfo, CurrentActivationInfo, true, bWasCancelled);
	}
}

void UASMonsterSniperBeamAbility::DestroyTelegraph()
{
	if (AASMonsterBeamTelegraphActor* ActiveTelegraph = Telegraph.Get())
	{
		ActiveTelegraph->ReleaseAfterFeedback();
	}

	Telegraph.Reset();
}

FVector UASMonsterSniperBeamAbility::GetMuzzleLocation() const
{
	const AActor* Avatar = GetAvatarActorFromActorInfo();
	if (!IsValid(Avatar))
	{
		return FVector::ZeroVector;
	}
	if (bUsePatternConfig)
	{
		const ACharacter* Character = Cast<ACharacter>(Avatar);
		if (const USkeletalMeshComponent* Mesh = Character ? Character->GetMesh() : nullptr)
		{
			return AASMonsterPoisonChargeActor::ResolveMouthLocation(*Mesh,
				ActiveConfig.MuzzleSocketName, ActiveConfig.MuzzleForwardClearance);
		}
	}

	return Avatar->GetActorLocation() + Avatar->GetActorForwardVector().GetSafeNormal2D() * MuzzleForwardOffset
		+ FVector(0.0f, 0.0f, MuzzleHeightOffset);
}

float UASMonsterSniperBeamAbility::GetBlockedBeamLength(const FVector& Start, const FVector& Direction) const
{
	const AActor* Avatar = GetAvatarActorFromActorInfo();
	const UWorld* World = Avatar ? Avatar->GetWorld() : nullptr;
	if (!World || Direction.IsNearlyZero())
	{
		return 0.0f;
	}

	const FVector Forward = Direction.GetSafeNormal2D();
	const FVector End = Start + Forward * ActiveConfig.BeamLength;
	const FCollisionQueryParams Query(SCENE_QUERY_STAT(EliteBSniperBeam), false, Avatar);
	const FCollisionObjectQueryParams WorldGeometry(ECC_WorldStatic);
	// Stop the entire damage lane at the first wall across its width.
	const FCollisionShape BeamSlice = FCollisionShape::MakeBox(FVector(1.0, ActiveConfig.BeamWidth * 0.5, 1.0));
	TArray<FHitResult> Hits;
	World->SweepMultiByObjectType(Hits, Start, End, Forward.ToOrientationQuat(), WorldGeometry, BeamSlice, Query);
	const ACharacter* Character = Cast<ACharacter>(Avatar);
	const UCharacterMovementComponent* Movement = Character ? Character->GetCharacterMovement() : nullptr;
	for (const FHitResult& Hit : Hits)
	{
		const bool bWalkable = Movement && (Hit.bStartPenetrating
			? Hit.ImpactNormal.Z >= Movement->GetWalkableFloorZ() : Movement->IsWalkable(Hit));
		if (!bWalkable)
		{
			return FMath::Max(1.0f, ActiveConfig.BeamLength * Hit.Time);
		}
	}

	return ActiveConfig.BeamLength;
}
