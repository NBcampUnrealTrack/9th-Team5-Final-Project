#include "Mass/Monster/Combat/ASMassMonsterProjectile.h"

#include "AbilitySystemBlueprintLibrary.h"
#include "AbilitySystemComponent.h"
#include "AbilitySystemGlobals.h"
#include "Components/SphereComponent.h"
#include "Engine/ReplicatedState.h"
#include "Engine/World.h"
#include "GameFramework/ProjectileMovementComponent.h"
#include "GameplayEffect.h"
#include "MapSystem/Vision/ASVisionFunctionLibrary.h"
#include "Mass/Monster/Combat/ASMassMonsterDamageBridge.h"
#include "Mass/Monster/Data/Combat/ASMassMonsterRangedFragments.h"
#include "Mass/Monster/Presentation/ASMassMonsterChargePresentationSubsystem.h"
#include "Mass/Monster/Subsystems/ASMonsterTargetSubsystem.h"
#include "Net/UnrealNetwork.h"
#include "NiagaraComponent.h"
#include "NiagaraFunctionLibrary.h"
#include "NiagaraSystem.h"
#include "TimerManager.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(ASMassMonsterProjectile)

AASMassMonsterProjectile::AASMassMonsterProjectile()
{
	PrimaryActorTick.bCanEverTick = false;
	bReplicates = true;
	SetReplicateMovement(true);

	CollisionComponent = CreateDefaultSubobject<USphereComponent>(TEXT("Collision"));
	CollisionComponent->InitSphereRadius(20.0f);
	CollisionComponent->SetCollisionEnabled(ECollisionEnabled::QueryOnly);
	CollisionComponent->SetCollisionObjectType(ECC_WorldDynamic);
	CollisionComponent->SetCollisionResponseToAllChannels(ECR_Ignore);
	CollisionComponent->SetCollisionResponseToChannel(ECC_Pawn, ECR_Overlap);
	CollisionComponent->SetCollisionResponseToChannel(ECC_WorldDynamic, ECR_Overlap);
	CollisionComponent->SetCollisionResponseToChannel(ECC_WorldStatic, ECR_Overlap);
	CollisionComponent->SetGenerateOverlapEvents(true);
	CollisionComponent->SetCanEverAffectNavigation(false);
	CollisionComponent->OnComponentBeginOverlap.AddDynamic(this, &AASMassMonsterProjectile::HandleOverlap);
	RootComponent = CollisionComponent;

	ProjectileMovement = CreateDefaultSubobject<UProjectileMovementComponent>(TEXT("ProjectileMovement"));
	ProjectileMovement->UpdatedComponent = CollisionComponent;
	ProjectileMovement->InitialSpeed = 1200.0f;
	ProjectileMovement->MaxSpeed = 1200.0f;
	ProjectileMovement->ProjectileGravityScale = 0.0f;
	ProjectileMovement->bRotationFollowsVelocity = true;
	ProjectileMovement->bInitialVelocityInLocalSpace = false;
	ProjectileMovement->OnProjectileStop.AddDynamic(this, &AASMassMonsterProjectile::HandleStop);
}

void AASMassMonsterProjectile::InitializeProjectile(
	const float InDamage,
	const FVector& InSourceLocation,
	const FVector& Direction,
	float Speed,
	const float MaxRange,
	const FASCombatImpactContext& InImpactContext)
{
	Damage = FMath::Max(0.0f, InDamage);
	SourceLocation = InSourceLocation;
	ImpactContext = InImpactContext;
	Speed = FMath::Max(1.0f, Speed);
	FlightTime = FMath::Max(0.05f, FMath::Max(0.0f, MaxRange) / Speed);
	ProjectileMovement->InitialSpeed = Speed;
	ProjectileMovement->MaxSpeed = Speed;
	ProjectileMovement->Velocity = Direction.GetSafeNormal() * Speed;
	bProjectileInitialized = true;
}

void AASMassMonsterProjectile::BeginPlay()
{
	const bool bPredictFlight = !HasAuthority() && Flight.Duration > 0.0f;
	if (bPredictFlight)
	{
		// Super::BeginPlay registers the tick function for this proxy.
		PrimaryActorTick.bCanEverTick = true;
	}
	Super::BeginPlay();
	if (HasAuthority())
	{
		const FVector LaunchVelocity = ProjectileMovement->Velocity;
		// Component settings are final after Blueprint construction and BeginPlay.
		if (bProjectileInitialized && ProjectileMovement->UpdatedComponent.Get() == CollisionComponent.Get()
			&& ProjectileMovement->IsActive() && ProjectileMovement->bSimulationEnabled && !CollisionComponent->IsSimulatingPhysics()
			&& !ProjectileMovement->ShouldApplyGravity() && !ProjectileMovement->bIsHomingProjectile
			&& !ProjectileMovement->bShouldBounce && !ProjectileMovement->bConstrainToPlane
			&& !LaunchVelocity.IsNearlyZero() && LaunchVelocity.Equals(ProjectileMovement->ComputeVelocity(LaunchVelocity, 0.0f)))
		{
			Flight.Origin = FRepMovement::RebaseOntoZeroOrigin(GetActorLocation(), this);
			Flight.Velocity = LaunchVelocity;
			Flight.ServerStartTime = GetWorld()->GetTimeSeconds();
			Flight.Duration = FlightTime;
			SetReplicateMovement(false);
		}
		GetWorldTimerManager().SetTimer(RangeTimerHandle, this,
			&AASMassMonsterProjectile::EndProjectile, FlightTime, false);
	}
	else if (bPredictFlight)
	{
		ProjectileMovement->bSimulationEnabled = false;
		ProjectileMovement->SetComponentTickEnabled(false);
		ProjectileMovement->Velocity = Flight.Velocity;
		ProjectileMovement->UpdateComponentVelocity();
		CollisionComponent->SetCollisionEnabled(ECollisionEnabled::NoCollision);

		const FVector Origin = FRepMovement::RebaseOntoLocalOrigin(Flight.Origin, this);
		const double SpawnAge = FVector::DotProduct(GetActorLocation() - Origin, Flight.Velocity)
			/ Flight.Velocity.SizeSquared();
		const double ServerAge = UASVisionFunctionLibrary::GetServerTimeSeconds(this) - Flight.ServerStartTime;
		// Use the server's spawn snapshot as a minimum, then advance on the local clock.
		const double InitialAge = FMath::Max(0.0, FMath::Max(SpawnAge, ServerAge));
		ClientFlightStartTime = GetWorld()->GetTimeSeconds() - InitialAge;
		if (ProjectileMovement->bRotationFollowsVelocity)
		{
			FRotator Rotation = Flight.Velocity.Rotation();
			if (ProjectileMovement->bRotationRemainsVertical)
			{
				Rotation.Pitch = 0.0;
			}
			SetActorRotation(Rotation);
		}
		SetActorTickEnabled(true);
		UpdateClientFlight();
	}
	OnRep_FlightVisual();
}

void AASMassMonsterProjectile::Tick(const float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	if (!HasAuthority() && Flight.Duration > 0.0f)
	{
		UpdateClientFlight();
	}
}

void AASMassMonsterProjectile::UpdateClientFlight()
{
	const double Duration = Flight.Duration;
	const double Age = FMath::Clamp(GetWorld()->GetTimeSeconds() - ClientFlightStartTime, 0.0, Duration);
	const FVector Origin = FRepMovement::RebaseOntoLocalOrigin(Flight.Origin, this);
	SetActorLocation(Origin + Flight.Velocity * Age);
	if (Age >= Duration)
	{
		ProjectileMovement->StopMovementImmediately();
		SetActorTickEnabled(false);
	}
}

void AASMassMonsterProjectile::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	UASMassMonsterChargePresentationSubsystem::ReleaseCharge(TransferredChargeVFX);
	TransferredChargeVFX = nullptr;
	Super::EndPlay(EndPlayReason);
}

void AASMassMonsterProjectile::InitializeRangedPattern(
	const FASMassMonsterRangedConfigFragment& Pattern, UNiagaraComponent* ChargeVFX,
	const FMassNetworkID Shooter, const uint8 AttackSequence, const float AttackStartTime)
{
	FlightVisual.System = Pattern.ProjectileVFX;
	FlightVisual.Scale = Pattern.ProjectileScale;
	if (Pattern.ProjectileVFX && Shooter.IsValid())
	{
		FlightVisual.Shooter = Shooter;
		FlightVisual.AttackSequence = AttackSequence;
		FlightVisual.AttackStartTime = AttackStartTime;
		FlightVisual.ChargeEndTime = AttackStartTime + Pattern.Windup;
	}
	TransferredChargeVFX = ChargeVFX;
	OnHitStatusEffect = Pattern.OnHitStatusEffect;
	if (Pattern.bStopOnWorldStatic)
	{
		CollisionComponent->SetSphereRadius(Pattern.CollisionRadius, false);
		CollisionComponent->SetCollisionResponseToChannel(ECC_WorldStatic, ECR_Block);
	}
}

void AASMassMonsterProjectile::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);
	DOREPLIFETIME_CONDITION(AASMassMonsterProjectile, Flight, COND_InitialOnly);
	DOREPLIFETIME_CONDITION(AASMassMonsterProjectile, FlightVisual, COND_InitialOnly);
}

void AASMassMonsterProjectile::OnRep_FlightVisual()
{
	if (!HasActorBegunPlay() || !FlightVisual.System || GetNetMode() == NM_DedicatedServer
		|| bEnded || bFlightVisualStarted)
	{
		return;
	}
	bFlightVisualStarted = true;

	if (!HasAuthority() && FlightVisual.Shooter.IsValid())
	{
		if (UASMassMonsterChargePresentationSubsystem* Charges = GetWorld()->GetSubsystem<UASMassMonsterChargePresentationSubsystem>())
		{
			TransferredChargeVFX = Charges->TakeReplicatedCharge(FlightVisual.Shooter, FlightVisual.AttackSequence,
				FlightVisual.AttackStartTime, FlightVisual.ChargeEndTime);
		}
	}

	const FVector Scale(FlightVisual.Scale);
	if (IsValid(TransferredChargeVFX))
	{
		// SpawnSystemAtLocation uses absolute transforms. Switch to parent-relative transforms before snapping.
		TransferredChargeVFX->SetAbsolute(false, false, false);
		if (TransferredChargeVFX->AttachToComponent(CollisionComponent, FAttachmentTransformRules::SnapToTargetNotIncludingScale))
		{
			TransferredChargeVFX->SetWorldScale3D(Scale);
			TransferredChargeVFX->SetVisibility(true);
			return;
		}
		UASMassMonsterChargePresentationSubsystem::ReleaseCharge(TransferredChargeVFX);
		TransferredChargeVFX = nullptr;
	}

	UNiagaraFunctionLibrary::SpawnSystemAttached(FlightVisual.System, CollisionComponent, NAME_None,
		FVector::ZeroVector, FRotator::ZeroRotator, Scale, EAttachLocation::KeepRelativeOffset, true, ENCPoolMethod::None);
}

void AASMassMonsterProjectile::HandleOverlap(
	UPrimitiveComponent* OverlappedComponent,
	AActor* OtherActor,
	UPrimitiveComponent* OtherComponent,
	int32 OtherBodyIndex,
	bool bFromSweep,
	const FHitResult& SweepResult)
{
	const FVector HitLocation = bFromSweep
		? static_cast<FVector>(SweepResult.ImpactPoint)
		: GetActorLocation();
	if (TryHitTarget(OtherActor, HitLocation))
	{
		EndProjectile();
	}
}

bool AASMassMonsterProjectile::TryHitTarget(AActor* Target, const FVector& HitLocation)
{
	if (!HasAuthority() || bEnded || !IsValid(Target))
	{
		return false;
	}

	UASMonsterTargetSubsystem* TargetSubsystem = GetWorld()
		? GetWorld()->GetSubsystem<UASMonsterTargetSubsystem>()
		: nullptr;
	if (!TargetSubsystem || !TargetSubsystem->FindTargetForActor(Target).IsValid())
	{
		return false;
	}

	// Reserve this single hit before GameplayEffects can trigger a nested overlap.
	bEnded = true;
	const ASMassMonsterDamage::EApplyResult Result =
		ASMassMonsterDamage::ApplyToActor(Target, Damage, SourceLocation, HitLocation, this, ImpactContext);
	if (Result == ASMassMonsterDamage::EApplyResult::Applied && OnHitStatusEffect && IsValid(Target))
	{
		if (UAbilitySystemComponent* ASC = UAbilitySystemBlueprintLibrary::GetAbilitySystemComponent(Target))
		{
			FGameplayEffectContextHandle EffectContext(UAbilitySystemGlobals::Get().AllocGameplayEffectContext());
			EffectContext.AddOrigin(SourceLocation);
			ASC->ApplyGameplayEffectToSelf(OnHitStatusEffect->GetDefaultObject<UGameplayEffect>(), 1.0f, EffectContext);
		}
	}
	bEnded = false;
	return Result != ASMassMonsterDamage::EApplyResult::InvalidTarget;
}

void AASMassMonsterProjectile::HandleStop(const FHitResult& ImpactResult)
{
	if (HasAuthority())
	{
		TryHitTarget(ImpactResult.GetActor(), ImpactResult.ImpactPoint);
		EndProjectile();
	}
}

void AASMassMonsterProjectile::EndProjectile()
{
	if (bEnded)
	{
		return;
	}

	bEnded = true;
	GetWorldTimerManager().ClearTimer(RangeTimerHandle);
	Destroy();
}
