#include "Items/Combat/ASWeaponProjectile.h"

#include "Components/SceneComponent.h"
#include "Engine/World.h"
#include "Net/UnrealNetwork.h"

AASWeaponProjectile::AASWeaponProjectile()
{
	PrimaryActorTick.bCanEverTick = true;
	PrimaryActorTick.bStartWithTickEnabled = false;

	bReplicates = true;
	SetReplicateMovement(true);
	// 빠르게 움직이므로 위치를 자주 보낸다.
	SetNetUpdateFrequency(60.0f);

	SceneRoot = CreateDefaultSubobject<USceneComponent>(TEXT("SceneRoot"));
	SetRootComponent(SceneRoot);
}

void AASWeaponProjectile::InitHoming(const TArray<FGameplayEffectSpecHandle>& InDamageSpecs, AActor* InInstigatorAvatar,
	const FASCombatTargetRef& InTarget, const float InSpeed, const FASCombatImpactContext& InImpactContext)
{
	DamageSpecs = InDamageSpecs;
	InstigatorAvatar = InInstigatorAvatar;
	ImpactContext = InImpactContext;
	Target = InTarget;
	LastTargetLocation = InTarget.GetLocation();
	Speed = FMath::Max(1.0f, InSpeed);
	bInitialized = true;
#if !UE_BUILD_SHIPPING
	const TCHAR* TargetKind = InTarget.IsMass() ? TEXT("Mass")
		: (InTarget.IsActor() ? TEXT("Actor") : TEXT("None"));
	UE_LOG(LogTemp, Log,
		TEXT("[MassRangedTarget][T2Projectile] Projectile=%s Instigator=%s Kind=%s MassEntityId=%llu MassNetworkId=%u Target=(%.1f,%.1f,%.1f)"),
		*GetNameSafe(this), *GetNameSafe(InInstigatorAvatar),
		TargetKind,
		static_cast<unsigned long long>(InTarget.GetMassTargetId()),
		InTarget.GetMassNetworkId(),
		InTarget.GetLocation().X, InTarget.GetLocation().Y, InTarget.GetLocation().Z);
#endif
}

void AASWeaponProjectile::BeginPlay()
{
	Super::BeginPlay();

	// 이동과 판정은 서버만 한다. 클라이언트는 복제된 위치를 받는다.
	if (HasAuthority() && bInitialized)
	{
		if (UASCombatTargetSubsystem* Targets = GetWorld()->GetSubsystem<UASCombatTargetSubsystem>())
		{
			Targets->AddMassTickPrerequisites(PrimaryActorTick);
		}
		SetActorTickEnabled(true);
	}
	else if (!HasAuthority())
	{
		// 클라이언트: 받은 서버 위치를 부드럽게 따라가기 위해 Tick을 켠다.
		ClientTargetLocation = GetActorLocation();
		SetActorTickEnabled(true);
	}
}

void AASWeaponProjectile::Tick(const float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);

	if (!HasAuthority())
	{
		TickClientSmoothing(DeltaSeconds);
		return;
	}
	if (bImpacted)
	{
		return;
	}

	Elapsed += DeltaSeconds;
	if (Elapsed >= MaxLifetime)
	{
		Impact(false);
		return;
	}

	// 대상의 최신 위치로 갱신한다. 대상이 죽으면 Target 이 비워지고 마지막 위치로 날아간다.
	bool bTargetAlive = false;
	if (Target.IsValid())
	{
		if (UASCombatTargetSubsystem* CombatTargets = GetWorld()->GetSubsystem<UASCombatTargetSubsystem>())
		{
			FASCombatTargetQuery Query;
			Query.Instigator = InstigatorAvatar.Get();
			bTargetAlive = CombatTargets->RefreshTarget(Query, Target);
			if (bTargetAlive)
			{
				LastTargetLocation = Target.GetLocation();
			}
		}
	}

	// 높이는 유지하고 평면으로 따라간다 (탑다운).
	const FVector CurrentLocation = GetActorLocation();
	const FVector Goal(LastTargetLocation.X, LastTargetLocation.Y, CurrentLocation.Z);
	const FVector ToGoal = Goal - CurrentLocation;
	const float Distance = ToGoal.Size2D();
	const float Step = Speed * DeltaSeconds;
	const float HitDistance = (bTargetAlive ? Target.GetHitRadius() : 0.0f) + ImpactTolerance;

	if (Distance <= HitDistance + Step)
	{
		ImpactContext.SetAmmoVisualTrace(CurrentLocation, Goal);
		SetActorLocation(Goal);
		Impact(bTargetAlive);
		return;
	}

	const FVector Direction = ToGoal.GetSafeNormal2D();
	SetActorLocationAndRotation(CurrentLocation + Direction * Step, Direction.Rotation());
}

void AASWeaponProjectile::PostNetReceiveLocationAndRotation()
{
	// 클라이언트: 받은 서버 위치로 바로 점프하지 않고 목표로만 저장한다. 실제 이동은 TickClientSmoothing에서 한다.
	if (HasAuthority())
	{
		Super::PostNetReceiveLocationAndRotation();
		return;
	}
	ClientTargetLocation = GetReplicatedMovement().Location;
}

void AASWeaponProjectile::TickClientSmoothing(const float DeltaSeconds)
{
	const FVector CurrentLocation = GetActorLocation();
	const FVector ToTarget = ClientTargetLocation - CurrentLocation;
	const float Distance = ToTarget.Size();
	if (Distance <= KINDA_SMALL_NUMBER)
	{
		return;
	}

	// 너무 벌어지면(패킷이 많이 빠짐) 따라가지 않고 바로 맞춘다.
	if (Distance > ClientSnapDistance)
	{
		SetActorLocationAndRotation(ClientTargetLocation, ToTarget.GetSafeNormal2D().Rotation());
		return;
	}

	// 서버 위치를 탄 속도보다 조금 빠르게 따라가서 뒤처지지 않게 한다.
	const FVector NewLocation = FMath::VInterpConstantTo(CurrentLocation, ClientTargetLocation, DeltaSeconds,
		Speed * ClientCatchUpSpeedScale);
	SetActorLocationAndRotation(NewLocation, ToTarget.GetSafeNormal2D().Rotation());
}

void AASWeaponProjectile::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);
	// 클라이언트가 따라가는 속도에 쓴다. 생성 때 한 번만 보내면 된다.
	DOREPLIFETIME_CONDITION(AASWeaponProjectile, Speed, COND_InitialOnly);
}

void AASWeaponProjectile::Impact(const bool bHasTarget)
{
	if (bImpacted)
	{
		return;
	}
	bImpacted = true;
	SetActorTickEnabled(false);

	bool bHit = false;
	UASCombatTargetSubsystem* CombatTargets = GetWorld()->GetSubsystem<UASCombatTargetSubsystem>();
	if (bHasTarget && CombatTargets)
	{
		// 유도 중 유지한 확정 대상에만 피해를 적용한다. 위치 기반 재검색은 하지 않는다.
		const FASCombatImpactContext ResolvedImpactContext = ResolveImpactContextForTarget(Target, ImpactContext);
		bHit = CombatTargets->ApplyEffectSpecsToTarget(
			Target, DamageSpecs, InstigatorAvatar.Get(), ResolvedImpactContext).HasAnyHit();
	}
	OnHomingProjectileFinished(bHit);

#if !UE_BUILD_SHIPPING
	const TCHAR* TargetKind = Target.IsMass() ? TEXT("Mass")
		: (Target.IsActor() ? TEXT("Actor") : TEXT("None"));
	UE_LOG(LogTemp, Log,
		TEXT("[MassRangedTarget][T3Impact] Projectile=%s Hit=%d Kind=%s MassEntityId=%llu MassNetworkId=%u Target=(%.1f,%.1f,%.1f) Impact=(%.1f,%.1f,%.1f)"),
		*GetNameSafe(this), bHit,
		TargetKind,
		static_cast<unsigned long long>(Target.GetMassTargetId()),
		Target.GetMassNetworkId(),
		Target.GetLocation().X, Target.GetLocation().Y, Target.GetLocation().Z,
		GetActorLocation().X, GetActorLocation().Y, GetActorLocation().Z);
#endif

	MulticastImpact(GetActorLocation(), bHit);

	// 명중 알림이 클라이언트에 도착할 시간을 두고 사라진다. 그동안은 숨긴다.
	SetActorHiddenInGame(true);
	SetLifeSpan(0.2f);
}

FASCombatImpactContext AASWeaponProjectile::ResolveImpactContextForTarget(
	const FASCombatTargetRef& InTarget, const FASCombatImpactContext& BaseContext) const
{
	return BaseContext;
}

void AASWeaponProjectile::MulticastImpact_Implementation(const FVector ImpactLocation, const bool bHit)
{
	OnProjectileImpact(ImpactLocation, bHit);
}
