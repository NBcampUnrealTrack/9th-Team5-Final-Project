#include "Characters/Enemy/ASMonsterPoisonChargeActor.h"

#include "Components/SceneComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "CollisionQueryParams.h"
#include "Engine/World.h"
#include "GameFramework/Character.h"
#include "GameFramework/GameStateBase.h"
#include "Net/UnrealNetwork.h"
#include "NiagaraComponent.h"
#include "NiagaraSystem.h"

AASMonsterPoisonChargeActor::AASMonsterPoisonChargeActor()
{
	bReplicates = true;
	SetReplicateMovement(true);
	PrimaryActorTick.bCanEverTick = true;
	PrimaryActorTick.TickGroup = TG_PostUpdateWork;
	SetActorEnableCollision(false);

	SceneRoot = CreateDefaultSubobject<USceneComponent>(TEXT("Root"));
	RootComponent = SceneRoot;
	Poison = CreateDefaultSubobject<UNiagaraComponent>(TEXT("Poison"));
	Poison->SetupAttachment(SceneRoot);
	Poison->SetAbsolute(false, false, true);
	Poison->SetAutoActivate(false);
}

void AASMonsterPoisonChargeActor::InitializeCharge(USkeletalMeshComponent& Mesh,
	const FName SocketName, UNiagaraSystem* System, const float Duration, const float ForwardClearance)
{
	Presentation.System = System;
	Presentation.StartServerTime = GetWorld()->GetTimeSeconds();
	Presentation.Duration = FMath::Max(0.01f, Duration);
	Presentation.SocketName = SocketName;
	Presentation.ForwardClearance = FMath::Max(0.0f, ForwardClearance);
	AttachToComponent(&Mesh, FAttachmentTransformRules::SnapToTargetNotIncludingScale, SocketName);
	AddTickPrerequisiteComponent(&Mesh);
	MouthMesh = &Mesh;
	UpdateSourceTransform();
	SetLifeSpan(Presentation.Duration + 0.25f);
	OnRep_Presentation();
	ForceNetUpdate();
}

FVector AASMonsterPoisonChargeActor::ResolveMouthLocation(const USkeletalMeshComponent& Mesh,
	const FName SocketName, const float ForwardClearance)
{
	const FVector Mouth = Mesh.GetSocketLocation(SocketName);
	const AActor* Owner = Mesh.GetOwner();
	if (!Owner || ForwardClearance <= 0.0f) return Mouth;
	const FVector Forward = Owner->GetActorForwardVector().GetSafeNormal2D();
	const FVector Desired = Mouth + Forward * ForwardClearance;
	if (const UWorld* World = Mesh.GetWorld())
	{
		FHitResult Hit;
		FCollisionQueryParams Query(SCENE_QUERY_STAT(PoisonMouthClearance), false, Owner);
		FCollisionObjectQueryParams Objects;
		Objects.AddObjectTypesToQuery(ECC_WorldStatic);
		if (World->LineTraceSingleByObjectType(Hit, Mouth, Desired, Objects, Query))
		{
			return Mouth + Forward * FMath::Max(0.0f, Hit.Distance - 2.0f);
		}
	}
	return Desired;
}

void AASMonsterPoisonChargeActor::ReleaseAsBeamSource(const FVector& SourceLocation,
	const FVector& Direction, const float Duration)
{
	if (!HasAuthority()) return;
	Presentation.bReleased = true;
	Presentation.bBeamSource = true;
	Presentation.BeamSourceLocation = SourceLocation;
	Presentation.BeamSourceDirection = Direction.GetSafeNormal2D();
	Presentation.BeamSourceStartServerTime = GetWorld()->GetTimeSeconds();
	Presentation.BeamSourceDuration = FMath::Max(0.02f, Duration);
	if (USkeletalMeshComponent* Mesh = MouthMesh.Get()) RemoveTickPrerequisiteComponent(Mesh);
	MouthMesh.Reset();
	DetachFromActor(FDetachmentTransformRules::KeepWorldTransform);
	SetActorLocation(SourceLocation);
	// 수집한 Niagara를 재생성하지 않으므로 발사 때 구체가 사라졌다 나타나지 않는다.
	SetLifeSpan(Presentation.BeamSourceDuration);
	OnRep_Presentation();
	ForceNetUpdate();
}

void AASMonsterPoisonChargeActor::UpdateSourceTransform()
{
	if (Presentation.bReleased)
	{
		if (Presentation.bBeamSource)
		{
			// 클라이언트에서 Detach 복제보다 Presentation이 먼저 도착해도 원점을 고정한다.
			if (GetAttachParentActor()) DetachFromActor(FDetachmentTransformRules::KeepWorldTransform);
			SetActorLocation(Presentation.BeamSourceLocation);
		}
		return;
	}
	USkeletalMeshComponent* Mesh = MouthMesh.Get();
	if (!Mesh)
	{
		if (const ACharacter* Character = Cast<ACharacter>(GetOwner())) Mesh = Character->GetMesh();
	}
	if (Mesh && !Presentation.SocketName.IsNone())
	{
		SetActorLocation(ResolveMouthLocation(*Mesh, Presentation.SocketName, Presentation.ForwardClearance));
	}
}

void AASMonsterPoisonChargeActor::ReleaseToProjectile(AActor& Projectile)
{
	Presentation.bReleased = true;
	if (USkeletalMeshComponent* Mesh = MouthMesh.Get())
	{
		RemoveTickPrerequisiteComponent(Mesh);
	}
	MouthMesh.Reset();

	// 같은 Niagara 인스턴스를 유지해 발사 때 입자 재생성과 첫 프레임 공백을 방지한다.
	AttachToComponent(Projectile.GetRootComponent(), FAttachmentTransformRules::KeepWorldTransform);
	AddTickPrerequisiteActor(&Projectile);
	SetLifeSpan(0.0f);
	UpdatePresentation();
	ForceNetUpdate();
}

void AASMonsterPoisonChargeActor::BeginPlay()
{
	Super::BeginPlay();
	if (const ACharacter* Character = Cast<ACharacter>(GetOwner()))
	{
		AddTickPrerequisiteComponent(Character->GetMesh());
	}
	OnRep_Presentation();
}

void AASMonsterPoisonChargeActor::GetLifetimeReplicatedProps(
	TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);
	DOREPLIFETIME(AASMonsterPoisonChargeActor, Presentation);
}

void AASMonsterPoisonChargeActor::OnRep_Presentation()
{
	UpdateSourceTransform();
	if (GetNetMode() == NM_DedicatedServer || !Presentation.System)
	{
		return;
	}
	if (Poison->GetAsset() != Presentation.System)
	{
		Poison->SetAsset(Presentation.System);
	}
	UpdatePresentation();
	if (!Poison->IsActive())
	{
		Poison->Activate(true);
	}
}

void AASMonsterPoisonChargeActor::Tick(const float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	// 전용 서버도 최신 소켓/여유 위치를 계산해야 서버 판정과 시각 원점이 일치한다.
	UpdateSourceTransform();
	if (GetNetMode() != NM_DedicatedServer)
	{
		UpdatePresentation();
	}
}

void AASMonsterPoisonChargeActor::UpdatePresentation()
{
	const UWorld* World = GetWorld();
	if (!World || Presentation.Duration <= 0.0f)
	{
		return;
	}
	if (Presentation.bReleased)
	{
		float Scale = 1.0f;
		if (Presentation.bBeamSource)
		{
			const AGameStateBase* State = World->GetGameState();
			const float Now = State ? State->GetServerWorldTimeSeconds() : World->GetTimeSeconds();
			const float Progress = FMath::Clamp((Now - Presentation.BeamSourceStartServerTime)
				/ FMath::Max(0.02f, Presentation.BeamSourceDuration), 0.0f, 1.0f);
			Scale = 1.0f - FMath::SmoothStep(0.8f, 1.0f, Progress);
			// 구체를 고정된 공으로 남기지 않고 분사 방향으로 늘려 물기둥의 목을 만든다.
			// 물기둥 재질도 마지막 20%에 같은 곡선으로 굵기를 줄인다.
			const float Stretch = FMath::Lerp(1.0f, BeamSourceNeckStretch, FMath::SmoothStep(0.0f, 0.14f, Progress));
			Poison->SetWorldRotation(Presentation.BeamSourceDirection.Rotation());
			Poison->SetWorldScale3D(FVector(Scale * Stretch, Scale, Scale));
			return;
		}
		Poison->SetWorldScale3D(FVector(Scale));
		return;
	}
	const AGameStateBase* GameState = World->GetGameState();
	const float Now = GameState ? GameState->GetServerWorldTimeSeconds() : World->GetTimeSeconds();
	const float Progress = FMath::Clamp(
		(Now - Presentation.StartServerTime) / Presentation.Duration, 0.0f, 1.0f);
	Poison->SetWorldScale3D(ComputeChargeScale3D(Progress));
}

FVector AASMonsterPoisonChargeActor::ComputeChargeScale3D(const float Progress)
{
	// 맺힘 -> 축적 -> 짧게 늘어남. 마지막 프레임에는 비행 탄과 동일한 크기로 잇는다.
	const float ClampedProgress = FMath::Clamp(Progress, 0.0f, 1.0f);
	const float Growth = FMath::SmoothStep(0.0f, 0.75f, ClampedProgress);
	const float Scale = FMath::Lerp(0.35f, 1.0f, Growth);
	const float Stretch = ClampedProgress > 0.82f
		? FMath::Sin((ClampedProgress - 0.82f) / 0.18f * PI) * 0.15f
		: 0.0f;
	return FVector(Scale * (1.0f + Stretch), Scale * (1.0f - Stretch * 0.5f), Scale * (1.0f - Stretch * 0.5f));
}
