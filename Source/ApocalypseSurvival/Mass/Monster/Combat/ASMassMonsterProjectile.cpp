#include "Mass/Monster/Combat/ASMassMonsterProjectile.h"

#include "AbilitySystemBlueprintLibrary.h"
#include "AbilitySystemComponent.h"
#include "AbilitySystemGlobals.h"
#include "Components/SphereComponent.h"
#include "Engine/Engine.h"
#include "Engine/ReplicatedState.h"
#include "Engine/World.h"
#include "GameFramework/PlayerController.h"
#include "GameFramework/ProjectileMovementComponent.h"
#include "GameplayEffect.h"
#include "HAL/IConsoleManager.h"
#include "MapSystem/Vision/ASVisionFunctionLibrary.h"
#include "Mass/Monster/Combat/ASMassMonsterDamageBridge.h"
#include "Mass/Monster/Combat/ASMassMonsterProjectileMovement.h"
#include "Mass/Monster/Data/Combat/ASMassMonsterRangedFragments.h"
#include "Mass/Monster/Presentation/ASMassMonsterChargePresentationSubsystem.h"
#include "Mass/Monster/Subsystems/ASMonsterTargetSubsystem.h"
#include "Net/UnrealNetwork.h"
#include "NiagaraComponent.h"
#include "NiagaraFunctionLibrary.h"
#include "NiagaraSystem.h"
#include "TimerManager.h"
#include "UObject/ConstructorHelpers.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(ASMassMonsterProjectile)

namespace ASMassMonsterProjectileCVars
{
	static int32 ImpactVFX = 1;
	static FAutoConsoleVariableRef CVarImpactVFX(
		TEXT("as.Mass.VenomImpactVFX"),
		ImpactVFX,
		TEXT("1: a small venom splash where a Mass ranged venom ball ends (only if the ball was on screen). 0: none (old)."),
		ECVF_Default);

	static int32 ImpactMaxPerFrame = 4;
	static FAutoConsoleVariableRef CVarImpactMaxPerFrame(
		TEXT("as.Mass.VenomImpactVFX.MaxPerFrame"),
		ImpactMaxPerFrame,
		TEXT("At most this many venom splashes start in one frame; the rest are skipped."),
		ECVF_Default);

	static int32 ImpactMaxAlive = 3;
	static FAutoConsoleVariableRef CVarImpactMaxAlive(
		TEXT("as.Mass.VenomImpactVFX.MaxAlive"),
		ImpactMaxAlive,
		TEXT("At most this many venom splashes play at the same time; new ones are skipped until one finishes (GPU cost cap)."),
		ECVF_Default);

	static FString ImpactOffEmitters = TEXT("water");
	static FAutoConsoleVariableRef CVarImpactOffEmitters(
		TEXT("as.Mass.VenomImpactVFX.OffEmitters"),
		ImpactOffEmitters,
		TEXT("Emitters of the splash effect switched off for venom balls (comma list, empty = all on). Default 'water': the refracting water mesh, which adds a full-screen distortion pass whenever one is on screen."),
		ECVF_Default);
}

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

	// 땅 높이를 따라가는 직선 이동(as.Mass.VenomGroundFollow). 이름은 그대로 두어 BP 템플릿을 이어 쓴다.
	ProjectileMovement = CreateDefaultSubobject<UASMassMonsterProjectileMovement>(TEXT("ProjectileMovement"));
	ProjectileMovement->UpdatedComponent = CollisionComponent;
	ProjectileMovement->InitialSpeed = 1200.0f;
	ProjectileMovement->MaxSpeed = 1200.0f;
	ProjectileMovement->ProjectileGravityScale = 0.0f;
	ProjectileMovement->bRotationFollowsVelocity = true;
	ProjectileMovement->bInitialVelocityInLocalSpace = false;
	ProjectileMovement->OnProjectileStop.AddDynamic(this, &AASMassMonsterProjectile::HandleStop);

	static ConstructorHelpers::FObjectFinder<UNiagaraSystem> DefaultImpactFinder(
		TEXT("/Game/ApocalypseSurvival/Characters/Enemy/Spider/VFX/Poison/NS_BossSpider_PoisonImpact.NS_BossSpider_PoisonImpact"));
	if (DefaultImpactFinder.Succeeded())
	{
		DefaultImpactVFX = DefaultImpactFinder.Object;
	}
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
	if (UASMassMonsterProjectileMovement* GroundMovement = Cast<UASMassMonsterProjectileMovement>(ProjectileMovement))
	{
		GroundMovement->RequestGroundFollow();
	}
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
			// 땅 따라가기는 서버에서 높이만 바꾸므로, 클라이언트도 같은 계산으로 예측하게 알린다.
			const UASMassMonsterProjectileMovement* GroundMovement = Cast<UASMassMonsterProjectileMovement>(ProjectileMovement);
			Flight.bFollowGround = GroundMovement && GroundMovement->WillFollowGround();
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
		bClientFollowGround = false;
		if (Flight.bFollowGround)
		{
			if (UASMassMonsterProjectileMovement* GroundMovement = Cast<UASMassMonsterProjectileMovement>(ProjectileMovement))
			{
				// 발밑 땅을 못 찾으면 서버도 직선으로 날았으므로 직선 예측으로 둔다.
				bClientFollowGround = GroundMovement->BeginPredictedGroundFollow(Origin, Flight.Velocity);
			}
		}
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
	UASMassMonsterProjectileMovement* GroundMovement = bClientFollowGround
		? Cast<UASMassMonsterProjectileMovement>(ProjectileMovement) : nullptr;
	SetActorLocation(GroundMovement ? GroundMovement->PredictGroundFollowLocation(Age) : Origin + Flight.Velocity * Age);
	if (Age >= Duration)
	{
		ProjectileMovement->StopMovementImmediately();
		SetActorTickEnabled(false);
	}
}

void AASMassMonsterProjectile::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	if (EndPlayReason == EEndPlayReason::Destroyed)
	{
		SpawnImpactVisual();
	}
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
	FlightVisual.ImpactSystem = Pattern.ImpactVFX ? Pattern.ImpactVFX.Get() : DefaultImpactVFX.Get();
	FlightVisual.ImpactScale = (Pattern.ImpactVFX ? Pattern.ImpactVFXScale : DefaultImpactVFXScale) * Pattern.ProjectileScale;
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

void AASMassMonsterProjectile::SpawnImpactVisual() const
{
	if (ASMassMonsterProjectileCVars::ImpactVFX == 0 || !FlightVisual.ImpactSystem || GetNetMode() == NM_DedicatedServer)
	{
		return;
	}

	// 이 화면의 카메라에 보이지 않는 자리에서 끝난 공은 튐을 만들지 않는다.
	// (렌더 시각 확인 WasRecentlyRendered 는 공의 효과에서 거의 항상 false 라 쓰지 않는다: 2026-12-06 측정)
	bool bOnScreen = false;
	if (const APlayerController* PC = GEngine ? GEngine->GetFirstLocalPlayerController(GetWorld()) : nullptr)
	{
		int32 SizeX = 0;
		int32 SizeY = 0;
		PC->GetViewportSize(SizeX, SizeY);
		FVector2D Screen;
		bOnScreen = SizeX > 0 && SizeY > 0
			&& PC->ProjectWorldLocationToScreen(GetActorLocation(), Screen, false)
			&& Screen.X >= -64.0 && Screen.Y >= -64.0 && Screen.X <= SizeX + 64.0 && Screen.Y <= SizeY + 64.0;
	}
	if (!bOnScreen)
	{
		CSV_CUSTOM_STAT(MassMonsterProjectile, ImpactsOffScreen, 1, ECsvCustomStatOp::Accumulate);
		return;
	}

	// 한 프레임에 많이 끝나도 튐은 몇 개까지만 시작한다.
	static uint64 BudgetFrame = 0;
	static int32 SpawnedThisFrame = 0;
	if (BudgetFrame != GFrameCounter)
	{
		BudgetFrame = GFrameCounter;
		SpawnedThisFrame = 0;
	}
	if (SpawnedThisFrame >= ASMassMonsterProjectileCVars::ImpactMaxPerFrame)
	{
		CSV_CUSTOM_STAT(MassMonsterProjectile, ImpactsOverBudget, 1, ECsvCustomStatOp::Accumulate);
		return;
	}

	// 동시에 재생 중인 튐 수를 제한한다(몬스터가 아주 많을 때 그리기 비용 상한).
	static TArray<TWeakObjectPtr<UNiagaraComponent>> AliveImpacts;
	AliveImpacts.RemoveAllSwap([](const TWeakObjectPtr<UNiagaraComponent>& Impact)
	{
		return !Impact.IsValid() || !Impact->IsActive();
	});
	if (AliveImpacts.Num() >= FMath::Max(0, ASMassMonsterProjectileCVars::ImpactMaxAlive))
	{
		CSV_CUSTOM_STAT(MassMonsterProjectile, ImpactsOverBudget, 1, ECsvCustomStatOp::Accumulate);
		return;
	}
	++SpawnedThisFrame;

	CSV_CUSTOM_STAT(MassMonsterProjectile, ImpactsSpawned, 1, ECsvCustomStatOp::Accumulate);
	if (UNiagaraComponent* Impact = UNiagaraFunctionLibrary::SpawnSystemAtLocation(this, FlightVisual.ImpactSystem,
		GetActorLocation(), FRotator::ZeroRotator, FVector(FMath::Max(0.01f, FlightVisual.ImpactScale)), true, true,
		ENCPoolMethod::AutoRelease, true))
	{
		// 굴절하는 물 메시는 하나만 화면에 있어도 화면 전체 왜곡 패스가 돌아 끈다(풀에 돌아가면 엔진이 다시 켠다).
		// 2026-12-06 측정(원거리 거미 100/300마리, 같은 자리에서 튐 켬/끔 10초 교대): 물 메시 켬 +0.8~0.9 ms, 끔 +0.25~0.3 ms (프레임당).
		TArray<FString> OffEmitters;
		ASMassMonsterProjectileCVars::ImpactOffEmitters.ParseIntoArray(OffEmitters, TEXT(","), true);
		for (const FString& EmitterName : OffEmitters)
		{
			Impact->SetEmitterEnable(FName(*EmitterName.TrimStartAndEnd()), false);
		}
		AliveImpacts.Add(Impact);
	}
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
