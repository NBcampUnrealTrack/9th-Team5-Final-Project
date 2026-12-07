#include "Characters/Enemy/ASMonsterSlowFieldProjectile.h"

#include "Characters/Enemy/ASMonsterSlowFieldActor.h"
#include "Components/SceneComponent.h"
#include "Engine/ReplicatedState.h"
#include "Engine/World.h"
#include "GameFramework/Pawn.h"
#include "MapSystem/Vision/ASVisionFunctionLibrary.h"
#include "Mass/Monster/Audio/ASMonsterAudioDirector.h"
#include "Net/UnrealNetwork.h"

AASMonsterSlowFieldProjectile::AASMonsterSlowFieldProjectile()
{
	bReplicates = true;
	SetReplicateMovement(true);
	PrimaryActorTick.bCanEverTick = true;
	PrimaryActorTick.bStartWithTickEnabled = false;

	SceneRoot = CreateDefaultSubobject<USceneComponent>(TEXT("SceneRoot"));
	RootComponent = SceneRoot;
}

void AASMonsterSlowFieldProjectile::BeginPlay()
{
	Super::BeginPlay();
	if (PendingImpactLocation.IsSet())
	{
		MulticastProjectileImpact_Implementation(PendingImpactLocation.GetValue());
		PendingImpactLocation.Reset();
		return;
	}
	if (Flight.Duration <= 0.0f || bImpactFeedbackPlayed || IsHidden())
	{
		return;
	}

	LocalStartTime = Flight.StartServerTime;
	if (!HasAuthority())
	{
		const FVector LaunchLocation = FRepMovement::RebaseOntoLocalOrigin(Flight.LaunchLocation, this);
		const FVector Travel = Flight.LandingLocation - Flight.LaunchLocation;
		const FVector SnapshotTravel = GetActorLocation() - LaunchLocation;
		const double TravelDistanceSquared = Travel.SizeSquared2D();
		const double SnapshotAge = TravelDistanceSquared > UE_SMALL_NUMBER
			? (SnapshotTravel.X * Travel.X + SnapshotTravel.Y * Travel.Y) / TravelDistanceSquared * Flight.Duration
			: 0.0;
		const double ServerAge = UASVisionFunctionLibrary::GetServerTimeSeconds(this) - Flight.StartServerTime;
		// The spawn snapshot bounds catch-up when the synchronized clock lags behind the flight.
		const double InitialAge = FMath::Clamp(FMath::Max(ServerAge, SnapshotAge), 0.0, static_cast<double>(Flight.Duration));
		if (InitialAge >= Flight.Duration)
		{
			// Late relevance should not replay the landing of a flight the client never saw.
			SetActorHiddenInGame(true);
			return;
		}
		LocalStartTime = GetWorld()->GetTimeSeconds() - InitialAge;
	}

	SetActorTickEnabled(true);
	UpdateFlight();
	if (IsActorTickEnabled())
	{
		UASMonsterAudioDirector::PlayActorEvent(this, EASMassMonsterAudioEvent::FieldThrow, GetActorLocation());
	}
}

void AASMonsterSlowFieldProjectile::Tick(const float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	if (Flight.Duration > 0.0f && !bImpactFeedbackPlayed && !IsHidden())
	{
		UpdateFlight();
	}
}

void AASMonsterSlowFieldProjectile::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);
	DOREPLIFETIME_CONDITION(AASMonsterSlowFieldProjectile, Flight, COND_InitialOnly);
}

void AASMonsterSlowFieldProjectile::UpdateFlight()
{
	const double Alpha = FMath::Clamp((GetWorld()->GetTimeSeconds() - LocalStartTime) / Flight.Duration, 0.0, 1.0);
	const FVector Travel = Flight.LandingLocation - Flight.LaunchLocation;
	const FVector LaunchLocation = FRepMovement::RebaseOntoLocalOrigin(Flight.LaunchLocation, this);
	FVector Location = LaunchLocation + Travel * Alpha;
	Location.Z += 4.0 * Flight.ArcHeight * Alpha * (1.0 - Alpha);
	const FVector Tangent = Travel + FVector::UpVector * (4.0 * Flight.ArcHeight * (1.0 - 2.0 * Alpha));
	SetActorLocationAndRotation(Location, Tangent.IsNearlyZero() ? GetActorRotation() : Tangent.Rotation());

	if (Alpha >= 1.0)
	{
		SetActorTickEnabled(false);
		ArriveAtImpact();
	}
}

void AASMonsterSlowFieldProjectile::InitializeProjectile(const FVector& InImpactLocation,
	const float InTravelDuration, const float InArcHeight, const FGameplayEffectSpecHandle& InSlowEffectSpec,
	AActor* InInstigatorAvatar, const TSubclassOf<AASMonsterSlowFieldActor> InSlowFieldClass,
	const float InFieldRadius, const float InFieldDuration)
{
	if (!HasAuthority())
	{
		return;
	}

	// Blueprint subclasses can retain the old movement replication setting.
	SetReplicateMovement(false);
	Flight.LaunchLocation = FRepMovement::RebaseOntoZeroOrigin(GetActorLocation(), this);
	Flight.LandingLocation = FRepMovement::RebaseOntoZeroOrigin(InImpactLocation, this);
	Flight.StartServerTime = GetWorld()->GetTimeSeconds();
	Flight.Duration = FMath::Max(0.05f, InTravelDuration);
	Flight.ArcHeight = FMath::Max(0.0f, InArcHeight);
	SlowEffectSpec = InSlowEffectSpec;
	InstigatorAvatar = InInstigatorAvatar;
	SlowFieldClass = InSlowFieldClass;
	FieldRadius = FMath::Max(1.0f, InFieldRadius);
	FieldDuration = FMath::Max(0.05f, InFieldDuration);
	SetLifeSpan(Flight.Duration + 1.0f);
}

void AASMonsterSlowFieldProjectile::ArriveAtImpact()
{
	const FVector ImpactLocation = FRepMovement::RebaseOntoLocalOrigin(Flight.LandingLocation, this);
	if (!HasAuthority())
	{
		// The launch state already determines the landing point and presentation time.
		PlayImpactFeedback(ImpactLocation);
		return;
	}
	if (bArrived)
	{
		return;
	}

	bArrived = true;
	MulticastProjectileImpact(Flight.LandingLocation);

	UWorld* World = GetWorld();
	if (World)
	{
		UClass* ClassToSpawn = SlowFieldClass ? SlowFieldClass.Get() : AASMonsterSlowFieldActor::StaticClass();
		const FTransform SpawnTransform(FRotator::ZeroRotator, ImpactLocation);
		AASMonsterSlowFieldActor* SlowField = World->SpawnActorDeferred<AASMonsterSlowFieldActor>(
			ClassToSpawn, SpawnTransform, InstigatorAvatar.Get(), Cast<APawn>(InstigatorAvatar.Get()),
			ESpawnActorCollisionHandlingMethod::AlwaysSpawn);
		if (SlowField)
		{
			SlowField->InitializeField(SlowEffectSpec, InstigatorAvatar.Get(), FieldRadius, FieldDuration);
			SlowField->FinishSpawning(SpawnTransform);
		}
	}

	// Keep the actor's channel alive briefly so relevant clients receive the impact event.
	ForceNetUpdate();
	SetLifeSpan(0.2f);
}

void AASMonsterSlowFieldProjectile::MulticastProjectileImpact_Implementation(const FVector_NetQuantize ReplicatedLocation)
{
	if (!HasActorBegunPlay())
	{
		PendingImpactLocation = ReplicatedLocation;
		return;
	}

	PlayImpactFeedback(FRepMovement::RebaseOntoLocalOrigin(ReplicatedLocation, this));
}

void AASMonsterSlowFieldProjectile::PlayImpactFeedback(const FVector& Location)
{
	if (bImpactFeedbackPlayed)
	{
		return;
	}
	bImpactFeedbackPlayed = true;
	SetActorLocation(Location);
	SetActorTickEnabled(false);
	if (GetNetMode() != NM_DedicatedServer)
	{
		UASMonsterAudioDirector::PlayActorEvent(this, EASMassMonsterAudioEvent::FieldImpact, Location);
		BP_OnProjectileImpact();
	}
	SetActorHiddenInGame(true);
}
