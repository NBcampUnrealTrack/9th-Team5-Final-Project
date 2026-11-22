#include "GAS/Characters/Enemies/Abilities/ASMonsterSlowFieldAbility.h"

#include "Characters/Enemy/ASMonsterAttackIndicatorActor.h"
#include "Characters/Enemy/ASMonsterCharacter.h"
#include "Characters/Enemy/ASMonsterIndicatorGroundProjection.h"
#include "Characters/Enemy/ASMonsterSlowFieldActor.h"
#include "Characters/Enemy/ASMonsterSlowFieldProjectile.h"
#include "Characters/Enemy/Components/ASMonsterTargetingComponent.h"
#include "Characters/Enemy/Data/ASMonsterDefinition.h"
#include "Characters/Enemy/Data/ASMonsterTags.h"
#include "Components/SkeletalMeshComponent.h"
#include "Engine/World.h"
#include "GAS/Attributes/ASCombatAttributeSet.h"
#include "GAS/Effects/ASMonsterSlowGameplayEffect.h"
#include "GameFramework/Character.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "GameFramework/Pawn.h"
#include "GameplayEffect.h"
#include "GameplayAbilitySpec.h"
#include "TimerManager.h"

UASMonsterSlowFieldAbility::UASMonsterSlowFieldAbility()
{
	bCanHitPlayers = true;
	bAimAtCursor = false;
	bFaceAimDirection = false;
	WindupDuration = 0.45f;
	ProjectileClass = AASMonsterSlowFieldProjectile::StaticClass();
	SlowFieldClass = AASMonsterSlowFieldActor::StaticClass();
	LandingIndicatorClass = AASMonsterAttackIndicatorActor::StaticClass();
	SlowEffectClass = UASMonsterSlowGameplayEffect::StaticClass();

	FGameplayTagContainer AssetTagsToSet = GetAssetTags();
	AssetTagsToSet.AddTag(ASGameplayTags::Ability_Monster_Attack_SlowField);
	SetAssetTags(AssetTagsToSet);
}

void UASMonsterSlowFieldAbility::ActivateAbility(const FGameplayAbilitySpecHandle Handle,
	const FGameplayAbilityActorInfo* ActorInfo, const FGameplayAbilityActivationInfo ActivationInfo,
	const FGameplayEventData* TriggerEventData)
{
	LockedTarget.Reset();
	LandingLocation = FVector::ZeroVector;
	bHasLandingLocation = false;
	ActiveRecoveryDuration = 0.0f;
	ActiveProjectileSocketName = ProjectileSocketName;
	bUsesPatternConfig = ApplyPatternConfigFromCurrentSpec();
	Super::ActivateAbility(Handle, ActorInfo, ActivationInfo, TriggerEventData);
}

void UASMonsterSlowFieldAbility::EndAbility(const FGameplayAbilitySpecHandle Handle,
	const FGameplayAbilityActorInfo* ActorInfo, const FGameplayAbilityActivationInfo ActivationInfo,
	const bool bReplicatedEndAbility, const bool bWasCancelled)
{
	if (UWorld* World = GetWorld())
	{
		World->GetTimerManager().ClearTimer(RecoveryTimerHandle);
	}
	ActiveRecoveryDuration = 0.0f;
	bUsesPatternConfig = false;
	Super::EndAbility(Handle, ActorInfo, ActivationInfo, bReplicatedEndAbility, bWasCancelled);
}

bool UASMonsterSlowFieldAbility::ApplyPatternConfigFromCurrentSpec()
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

		const FASMonsterSlowFieldPatternConfig* Config =
			Pattern.RuntimeConfig.GetPtr<FASMonsterSlowFieldPatternConfig>();
		if (!Config)
		{
			continue;
		}

		AnimMontage = Config->Montage;
		if (!Config->ProjectileSocketName.IsNone()) ActiveProjectileSocketName = Config->ProjectileSocketName;
		ProjectileClass = Config->ProjectileClass;
		SlowFieldClass = Config->SlowFieldClass;
		LandingIndicatorClass = Config->LandingIndicatorClass;
		SlowEffectClass = Config->SlowEffectClass;
		WindupDuration = Config->WindupTime;
		ActiveRecoveryDuration = Config->RecoveryTime;
		PredictionLeadTime = Config->PredictionLeadTime;
		MaxThrowDistance = Config->MaxThrowDistance;
		ProjectileTravelDuration = Config->ProjectileTravelDuration;
		ProjectileArcHeight = Config->ProjectileArcHeight;
		FieldRadius = Config->FieldRadius;
		FieldDuration = Config->FieldDuration;
		return true;
	}

	return false;
}

void UASMonsterSlowFieldAbility::BeginPatternWindup()
{
	if (!LockTargetAndPredictLandingLocation())
	{
		FinishPattern(true);
		return;
	}

	if (ACharacter* Character = GetOwnerCharacter())
	{
		Character->GetCharacterMovement()->StopMovementImmediately();
	}

	SpawnLandingIndicator();
	if (bUsesPatternConfig)
	{
		PlayPresentationMontage();
	}
}

bool UASMonsterSlowFieldAbility::ExecutePatternEffect()
{
	AActor* Avatar = GetAvatarActorFromActorInfo();
	UWorld* World = Avatar ? Avatar->GetWorld() : nullptr;
	if (!HasSkillAuthority() || !IsValid(Avatar) || !World || !bHasLandingLocation)
	{
		return true;
	}

	const FVector ToLanding = (LandingLocation - Avatar->GetActorLocation()).GetSafeNormal2D();
	FVector SpawnLocation = Avatar->GetActorLocation() + ToLanding * 75.0f + FVector(0.0f, 0.0f, 70.0f);
	if (!ActiveProjectileSocketName.IsNone())
	{
		const ACharacter* Character = Cast<ACharacter>(Avatar);
		const USkeletalMeshComponent* Mesh = Character ? Character->GetMesh() : nullptr;
		if (!Mesh || !Mesh->DoesSocketExist(ActiveProjectileSocketName))
		{
			UE_LOG(LogTemp, Error, TEXT("[SlowField] Missing launch bone/socket %s on %s."),
				*ActiveProjectileSocketName.ToString(), *GetNameSafe(Avatar));
			return true;
		}
		SpawnLocation = Mesh->GetSocketLocation(ActiveProjectileSocketName);
	}
	const FTransform SpawnTransform(ToLanding.IsNearlyZero() ? Avatar->GetActorRotation() : ToLanding.Rotation(), SpawnLocation);
	UClass* ClassToSpawn = ProjectileClass ? ProjectileClass.Get() : AASMonsterSlowFieldProjectile::StaticClass();

	AASMonsterSlowFieldProjectile* Projectile = World->SpawnActorDeferred<AASMonsterSlowFieldProjectile>(
		ClassToSpawn, SpawnTransform, Avatar, Cast<APawn>(Avatar), ESpawnActorCollisionHandlingMethod::AlwaysSpawn);
	if (Projectile)
	{
		const FGameplayEffectSpecHandle SlowSpec = SlowEffectClass
			? MakeOutgoingGameplayEffectSpec(SlowEffectClass, GetAbilityLevel())
			: FGameplayEffectSpecHandle();
		Projectile->InitializeProjectile(LandingLocation, ProjectileTravelDuration, ProjectileArcHeight,
			SlowSpec, Avatar, SlowFieldClass, FieldRadius, FieldDuration);
		Projectile->FinishSpawning(SpawnTransform);
	}

	if (ActiveRecoveryDuration <= 0.0f)
	{
		return true;
	}

	World->GetTimerManager().SetTimer(RecoveryTimerHandle, this,
		&ThisClass::FinishRecovery, ActiveRecoveryDuration, false);
	return false;
}

void UASMonsterSlowFieldAbility::FinishRecovery()
{
	FinishPattern(false);
}

void UASMonsterSlowFieldAbility::EndPattern(const bool bWasCancelled)
{
	if (bWasCancelled)
	{
		DestroyLandingIndicator();
	}

	LockedTarget.Reset();
	bHasLandingLocation = false;
}

bool UASMonsterSlowFieldAbility::LockTargetAndPredictLandingLocation()
{
	const AASMonsterCharacter* Monster = Cast<AASMonsterCharacter>(GetAvatarActorFromActorInfo());
	const UASMonsterTargetingComponent* Targeting = Monster ? Monster->GetTargetingComponent() : nullptr;
	AActor* Target = Targeting ? Targeting->GetTargetActor() : nullptr;
	if (!IsValid(Target))
	{
		return false;
	}

	LockedTarget = Target;
	FVector CandidateLocation = Target->GetActorLocation();
	const FVector Velocity = Target->GetVelocity();
	if (Velocity.SizeSquared2D() >= FMath::Square(80.0f))
	{
		CandidateLocation += Velocity.GetSafeNormal2D() * Velocity.Size2D() * PredictionLeadTime;
	}

	LandingLocation = ClampLandingLocationToThrowRange(CandidateLocation);
	if (bUsesPatternConfig)
	{
		// 예측 타깃의 캡슐 중심이 아니라 바닥을 착탄/장판의 단일 원점으로 사용한다.
		FHitResult Ground;
		if (!FASMonsterIndicatorGroundProjection::FindGround(*Monster, LandingLocation, Ground))
		{
			return false;
		}
		LandingLocation = Ground.ImpactPoint;
	}
	bHasLandingLocation = true;
	return true;
}

FVector UASMonsterSlowFieldAbility::ClampLandingLocationToThrowRange(const FVector& CandidateLocation) const
{
	const AActor* Avatar = GetAvatarActorFromActorInfo();
	if (!IsValid(Avatar))
	{
		return FVector::ZeroVector;
	}

	const FVector Origin = Avatar->GetActorLocation();
	FVector Offset = CandidateLocation - Origin;
	Offset.Z = 0.0f;
	const float Distance = Offset.Size();
	if (Distance > MaxThrowDistance && Distance > KINDA_SMALL_NUMBER)
	{
		Offset *= MaxThrowDistance / Distance;
	}

	return FVector(Origin.X + Offset.X, Origin.Y + Offset.Y, CandidateLocation.Z);
}

void UASMonsterSlowFieldAbility::SpawnLandingIndicator()
{
	AActor* Avatar = GetAvatarActorFromActorInfo();
	UWorld* World = Avatar ? Avatar->GetWorld() : nullptr;
	if (!HasSkillAuthority() || !World || !LandingIndicatorClass)
	{
		return;
	}

	const FTransform SpawnTransform(FRotator::ZeroRotator, LandingLocation);
	AASMonsterAttackIndicatorActor* Indicator = World->SpawnActorDeferred<AASMonsterAttackIndicatorActor>(
		LandingIndicatorClass, SpawnTransform, Avatar, nullptr, ESpawnActorCollisionHandlingMethod::AlwaysSpawn);
	if (Indicator)
	{
		Indicator->InitializeIndicator(EASMonsterAttackIndicatorShape::Circle, FieldRadius, 0.0f, 0.0f,
			WindupDuration + ProjectileTravelDuration);
		Indicator->FinishSpawning(SpawnTransform);
		LandingIndicator = Indicator;
	}
}

void UASMonsterSlowFieldAbility::DestroyLandingIndicator()
{
	if (AASMonsterAttackIndicatorActor* Indicator = LandingIndicator.Get())
	{
		Indicator->Destroy();
	}

	LandingIndicator.Reset();
}
