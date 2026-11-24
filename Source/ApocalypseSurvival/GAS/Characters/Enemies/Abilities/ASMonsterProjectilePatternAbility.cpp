#include "GAS/Characters/Enemies/Abilities/ASMonsterProjectilePatternAbility.h"

#include "AbilitySystemComponent.h"
#include "AbilitySystemInterface.h"
#include "Animation/AnimMontage.h"
#include "Characters/Enemy/ASMonsterAttackIndicatorActor.h"
#include "Characters/Enemy/ASMonsterCharacter.h"
#include "Characters/Enemy/ASMonsterPoisonProjectile.h"
#include "Characters/Enemy/ASMonsterPoisonChargeActor.h"
#include "Characters/Enemy/Components/ASMonsterTargetingComponent.h"
#include "Characters/Enemy/Data/ASMonsterDefinition.h"
#include "Components/CapsuleComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "GAS/Attributes/ASCombatAttributeSet.h"
#include "GameFramework/Character.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "GameplayAbilitySpec.h"
#include "GameplayEffect.h"
#include "Materials/MaterialInterface.h"
#include "Skills/ASSkillTags.h"
#include "Skills/Projectile/ASSkillProjectileActor.h"
#include "TimerManager.h"

namespace
{
	float GetProjectilePatternCapsuleRadius(const AActor& Actor)
	{
		const ACharacter* Character = Cast<ACharacter>(&Actor);
		const UCapsuleComponent* Capsule = Character ? Character->GetCapsuleComponent() : nullptr;
		return Capsule ? Capsule->GetScaledCapsuleRadius() : 0.0f;
	}
}

void UASMonsterProjectilePatternAbility::ActivateAbility(const FGameplayAbilitySpecHandle Handle,
	const FGameplayAbilityActorInfo* ActorInfo, const FGameplayAbilityActivationInfo ActivationInfo,
	const FGameplayEventData* TriggerEventData)
{
	UGameplayAbility::ActivateAbility(Handle, ActorInfo, ActivationInfo, TriggerEventData);

	AASMonsterCharacter* Monster = Cast<AASMonsterCharacter>(GetOwnerCharacter());
	const UASMonsterTargetingComponent* Targeting = Monster ? Monster->GetTargetingComponent() : nullptr;
	AActor* Target = Targeting ? Targeting->GetTargetActor() : nullptr;
	FASMonsterProjectilePatternConfig ConfigSnapshot;
	FASMonsterPatternEntry PatternSnapshot;
	if (!HasSkillAuthority() || !IsValid(Monster) || !IsValid(Target)
		|| !ResolveProjectileConfig(ConfigSnapshot, PatternSnapshot)
		|| !IsTargetInActivationRange(*Monster, *Target, PatternSnapshot)
		|| !CommitAbility(Handle, ActorInfo, ActivationInfo))
	{
		FinishPattern(true);
		return;
	}

	ActiveConfig = ConfigSnapshot;
	bHasActiveConfig = true;

	if (!ActiveConfig.SpawnSocketName.IsNone()
		&& (!Monster->GetMesh() || !Monster->GetMesh()->DoesSocketExist(ActiveConfig.SpawnSocketName)))
	{
		UE_LOG(LogTemp, Error, TEXT("[MonsterProjectile] %s has no configured spawn socket %s."),
			*GetNameSafe(Monster), *ActiveConfig.SpawnSocketName.ToString());
		FinishPattern(true);
		return;
	}

	Monster->GetCharacterMovement()->StopMovementImmediately();
	const FVector TargetLocation = Target->GetActorLocation();
	const FVector Facing = (TargetLocation - Monster->GetActorLocation()).GetSafeNormal2D();
	if (!Facing.IsNearlyZero())
	{
		Monster->SetActorRotation(Facing.Rotation());
	}
	LockedSpawnLocation = ResolveSpawnLocation(*Monster, Monster->GetActorForwardVector());
	LockedDirection = (TargetLocation - LockedSpawnLocation).GetSafeNormal2D();
	if (LockedDirection.IsNearlyZero())
	{
		LockedDirection = Monster->GetActorForwardVector().GetSafeNormal2D();
	}
	SpawnWindupIndicator(*Monster);

	PlayPresentationMontage(ActiveConfig.Montage);
	SpawnPoisonCharge(*Monster);
	if (ActiveConfig.WindupTime <= 0.0f)
	{
		FireProjectile();
		return;
	}

	Monster->GetWorldTimerManager().SetTimer(WindupTimerHandle, this,
		&ThisClass::FireProjectile, ActiveConfig.WindupTime, false);
}

void UASMonsterProjectilePatternAbility::EndAbility(const FGameplayAbilitySpecHandle Handle,
	const FGameplayAbilityActorInfo* ActorInfo, const FGameplayAbilityActivationInfo ActivationInfo,
	const bool bReplicatedEndAbility, const bool bWasCancelled)
{
	if (ACharacter* Character = GetOwnerCharacter())
	{
		Character->GetWorldTimerManager().ClearTimer(WindupTimerHandle);
		Character->GetWorldTimerManager().ClearTimer(RecoveryTimerHandle);
	}

	ClearWindupIndicator();
	ClearPoisonCharge();
	bHasActiveConfig = false;
	ActiveConfig = FASMonsterProjectilePatternConfig();
	Super::EndAbility(Handle, ActorInfo, ActivationInfo, bReplicatedEndAbility, bWasCancelled);
}

bool UASMonsterProjectilePatternAbility::ResolveProjectileConfig(
	FASMonsterProjectilePatternConfig& OutConfig, FASMonsterPatternEntry& OutPattern) const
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
		if (!Definition->PatternSet->ResolvePatternConfig(PatternId, Pattern))
		{
			continue;
		}

		if (const FASMonsterProjectilePatternConfig* Config =
			Pattern.RuntimeConfig.GetPtr<FASMonsterProjectilePatternConfig>())
		{
			OutConfig = *Config;
			OutPattern = Pattern;
			return true;
		}
	}

	return false;
}

bool UASMonsterProjectilePatternAbility::IsTargetInActivationRange(const AActor& Monster,
	const AActor& Target, const FASMonsterPatternEntry& Pattern) const
{
	const float SurfaceDistance = FVector::Dist2D(Monster.GetActorLocation(), Target.GetActorLocation())
		- GetProjectilePatternCapsuleRadius(Monster) - GetProjectilePatternCapsuleRadius(Target);
	const float MinRange = FMath::Max(0.0f, Pattern.MinRange);
	float MaxRange = FMath::Max(MinRange, Pattern.MaxRange);
	if (Pattern.MaxGuaranteedTargetSurfaceDistance > 0.0f)
	{
		MaxRange = FMath::Min(MaxRange, Pattern.MaxGuaranteedTargetSurfaceDistance);
	}
	return SurfaceDistance >= MinRange && SurfaceDistance <= MaxRange;
}

void UASMonsterProjectilePatternAbility::FireProjectile()
{
	AASMonsterCharacter* Monster = Cast<AASMonsterCharacter>(GetOwnerCharacter());
	UWorld* World = Monster ? Monster->GetWorld() : nullptr;
	if (!IsActive() || !bHasActiveConfig || !IsValid(Monster) || !World)
	{
		FinishPattern(true);
		return;
	}

	ClearWindupIndicator();
	// 현재 보이는 독액 위치에서 탄을 시작해 소켓과 렌더링 사이의 프레임 차이를 없앤다.
	AASMonsterPoisonChargeActor* Charge = PoisonCharge.Get();
	const FVector SpawnLocation = Charge
		? Charge->GetActorLocation()
		: ResolveSpawnLocation(*Monster, LockedDirection);
	const FVector Direction = LockedDirection;

	UClass* ProjectileClass = ActiveConfig.ProjectileClass
		? ActiveConfig.ProjectileClass.Get()
		: AASMonsterPoisonProjectile::StaticClass();
	const FTransform SpawnTransform(Direction.Rotation(), SpawnLocation);
	AASSkillProjectileActor* Projectile = World->SpawnActorDeferred<AASSkillProjectileActor>(
		ProjectileClass, SpawnTransform, Monster, Monster, ESpawnActorCollisionHandlingMethod::AlwaysSpawn);
	if (!Projectile)
	{
		FinishPattern(true);
		return;
	}
	if (AASMonsterPoisonProjectile* PoisonProjectile = Cast<AASMonsterPoisonProjectile>(Projectile))
	{
		PoisonProjectile->InitializePoisonPresentation(ActiveConfig.ProjectileVFX,
			ActiveConfig.ImpactVFX, ActiveConfig.CollisionRadius, ActiveConfig.ImpactVFXScale,
			ActiveConfig.ProjectileMesh, ActiveConfig.ProjectileMaterial, Charge != nullptr);
	}

	FASCombatImpactContext ImpactContext;
	ImpactContext.Preset = ActiveConfig.ImpactPreset;
	ImpactContext.HitLocation = SpawnLocation;
	ImpactContext.HitDirection = Direction;
	Projectile->InitProjectile(MakeProjectileEffectSpecs(), Monster, Direction,
		ActiveConfig.ProjectileSpeed, ActiveConfig.ProjectileRange, ActiveConfig.PierceCount,
		true, ImpactContext);
	Projectile->FinishSpawning(SpawnTransform);
	if (!IsValid(Projectile))
	{
		ClearPoisonCharge();
		FinishPattern(false);
		return;
	}
	if (AASMonsterPoisonProjectile* PoisonProjectile = Cast<AASMonsterPoisonProjectile>(Projectile);
		PoisonProjectile && Charge)
	{
		PoisonProjectile->AdoptChargePresentation(*Charge);
		PoisonCharge.Reset();
	}
	else
	{
		ClearPoisonCharge();
	}

	if (ActiveConfig.RecoveryTime <= 0.0f)
	{
		FinishPattern(false);
		return;
	}

	World->GetTimerManager().SetTimer(RecoveryTimerHandle, this,
		&ThisClass::FinishRecovery, ActiveConfig.RecoveryTime, false);
}

void UASMonsterProjectilePatternAbility::FinishRecovery()
{
	FinishPattern(false);
}

void UASMonsterProjectilePatternAbility::SpawnWindupIndicator(AActor& Monster)
{
	UWorld* World = Monster.GetWorld();
	if (!World || !ActiveConfig.WindupIndicatorClass || ActiveConfig.WindupTime <= 0.0f)
	{
		return;
	}

	const float Range = ActiveConfig.ProjectileRange;
	const FVector Center = LockedSpawnLocation + LockedDirection * (Range * 0.5f);
	const FTransform Transform(LockedDirection.Rotation(), Center);
	AASMonsterAttackIndicatorActor* Indicator = World->SpawnActorDeferred<AASMonsterAttackIndicatorActor>(
		ActiveConfig.WindupIndicatorClass, Transform, &Monster, nullptr,
		ESpawnActorCollisionHandlingMethod::AlwaysSpawn);
	if (Indicator)
	{
		Indicator->InitializeIndicator(EASMonsterAttackIndicatorShape::Rectangle, 0.0f, Range,
			2.0f * FMath::Max(1.0f, ActiveConfig.CollisionRadius), ActiveConfig.WindupTime);
		Indicator->FinishSpawning(Transform);
		WindupIndicator = Indicator;
	}
}

void UASMonsterProjectilePatternAbility::ClearWindupIndicator()
{
	if (AASMonsterAttackIndicatorActor* Indicator = WindupIndicator.Get())
	{
		Indicator->Destroy();
	}
	WindupIndicator.Reset();
}

void UASMonsterProjectilePatternAbility::SpawnPoisonCharge(ACharacter& Monster)
{
	if (!ActiveConfig.ProjectileVFX || ActiveConfig.WindupTime <= 0.0f
		|| ActiveConfig.SpawnSocketName.IsNone()
		|| !ActiveConfig.ProjectileClass
		|| !ActiveConfig.ProjectileClass->IsChildOf(AASMonsterPoisonProjectile::StaticClass()))
	{
		return;
	}
	const FTransform Transform(Monster.GetActorRotation(), LockedSpawnLocation);
	AASMonsterPoisonChargeActor* Charge = Monster.GetWorld()->SpawnActorDeferred<AASMonsterPoisonChargeActor>(
		AASMonsterPoisonChargeActor::StaticClass(), Transform, &Monster, &Monster,
		ESpawnActorCollisionHandlingMethod::AlwaysSpawn);
	if (Charge)
	{
		Charge->FinishSpawning(Transform);
		Charge->InitializeCharge(*Monster.GetMesh(), ActiveConfig.SpawnSocketName,
			ActiveConfig.ProjectileVFX, ActiveConfig.WindupTime);
		PoisonCharge = Charge;
	}
}

void UASMonsterProjectilePatternAbility::ClearPoisonCharge()
{
	if (AASMonsterPoisonChargeActor* Charge = PoisonCharge.Get())
	{
		Charge->Destroy();
	}
	PoisonCharge.Reset();
}

FVector UASMonsterProjectilePatternAbility::ResolveSpawnLocation(const AActor& Monster,
	const FVector& Facing) const
{
	const ACharacter* Character = Cast<ACharacter>(&Monster);
	const USkeletalMeshComponent* Mesh = Character ? Character->GetMesh() : nullptr;
	if (Mesh && !ActiveConfig.SpawnSocketName.IsNone()
		&& Mesh->DoesSocketExist(ActiveConfig.SpawnSocketName))
	{
		return Mesh->GetSocketLocation(ActiveConfig.SpawnSocketName);
	}

	return Monster.GetActorLocation()
		+ Facing.GetSafeNormal2D() * ActiveConfig.SpawnForwardOffset
		+ FVector(0.0f, 0.0f, ActiveConfig.SpawnHeightOffset);
}

TArray<FGameplayEffectSpecHandle> UASMonsterProjectilePatternAbility::MakeProjectileEffectSpecs() const
{
	TArray<FGameplayEffectSpecHandle> EffectSpecs;
	if (ActiveConfig.DamageEffectClass)
	{
		FGameplayEffectSpecHandle DamageSpec = MakeOutgoingGameplayEffectSpec(
			ActiveConfig.DamageEffectClass, GetAbilityLevel());
		if (DamageSpec.IsValid())
		{
			float AttackPower = 0.0f;
			if (const IAbilitySystemInterface* AbilitySystemOwner =
				Cast<IAbilitySystemInterface>(GetAvatarActorFromActorInfo()))
			{
				if (const UAbilitySystemComponent* ASC = AbilitySystemOwner->GetAbilitySystemComponent())
				{
					AttackPower = ASC->GetNumericAttribute(UASCombatAttributeSet::GetAttackPowerAttribute());
				}
			}

			const float Damage = FMath::Max(0.0f,
				ActiveConfig.BaseDamage + AttackPower * ActiveConfig.AttackPowerScale);
			DamageSpec.Data->SetSetByCallerMagnitude(ASGameplayTags::Data_Damage, -Damage);
			EffectSpecs.Add(MoveTemp(DamageSpec));
		}
	}

	if (ActiveConfig.OnHitStatusEffectClass)
	{
		FGameplayEffectSpecHandle StatusSpec = MakeOutgoingGameplayEffectSpec(
			ActiveConfig.OnHitStatusEffectClass, GetAbilityLevel());
		if (StatusSpec.IsValid())
		{
			EffectSpecs.Add(MoveTemp(StatusSpec));
		}
	}

	return EffectSpecs;
}
