#include "Items/Combat/ASBoomerangProjectile.h"

#include "Components/SceneComponent.h"
#include "GameFramework/ProjectileMovementComponent.h"
#include "TimerManager.h"
#include "Characters/Player/ASPlayerCharacter.h"
#include "Characters/Player/Components/ASEquipmentComponent.h"
#include "EngineUtils.h"

AASBoomerangProjectile::AASBoomerangProjectile()
{
	SpinPivot = CreateDefaultSubobject<USceneComponent>(TEXT("SpinPivot"));
	SpinPivot->SetupAttachment(RootComponent);
}

void AASBoomerangProjectile::SetOutDistance(const float InOutDistance)
{
	OutDistance = FMath::Max(0.0f, InOutDistance);
}

void AASBoomerangProjectile::BeginPlay()
{
	Super::BeginPlay();

	// 회전 연출은 모든 화면에서 한다. 클라이언트는 기본으로 Tick이 꺼져 있어서 켠다.
	SetActorTickEnabled(true);
	HideThrowerWeapon();

	if (HasAuthority())
	{
		const float Speed = ProjectileMovement ? FMath::Max(1.0f, ProjectileMovement->MaxSpeed) : 1.0f;
		GetWorldTimerManager().SetTimer(ReturnTimerHandle, this, &AASBoomerangProjectile::StartReturn,
			FMath::Max(0.05f, OutDistance / Speed), false);
	}
}

void AASBoomerangProjectile::Tick(const float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	if (IsActorBeingDestroyed())
	{
		return;
	}

	if (SpinPivot)
	{
		SpinPivot->AddLocalRotation(FRotator(0.0f, SpinDegreesPerSecond * DeltaSeconds, 0.0f));
	}

	if (!HasAuthority() || !bReturning)
	{
		return;
	}

	// 돌아오는 중: 던진 사람의 현재 위치로 방향을 계속 바꾼다. 높이는 유지한다.
	const AActor* Thrower = InstigatorAvatar.Get();
	if (!Thrower)
	{
		EndProjectile();
		return;
	}
	FVector ToThrower = Thrower->GetActorLocation() - GetActorLocation();
	ToThrower.Z = 0.0f;
	if (ToThrower.Size() <= CatchDistance)
	{
		EndProjectile();
		return;
	}
	if (ProjectileMovement)
	{
		ProjectileMovement->Velocity = ToThrower.GetSafeNormal() * ProjectileMovement->MaxSpeed;
	}
}

void AASBoomerangProjectile::StartReturn()
{
	if (bReturning)
	{
		return;
	}
	bReturning = true;
	// 갈 때 맞힌 적도 올 때 한 번 더 맞힐 수 있게 기록을 비운다.
	HitTargets.Reset();
}

void AASBoomerangProjectile::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	RestoreThrowerWeapon();
	Super::EndPlay(EndPlayReason);
}

void AASBoomerangProjectile::HideThrowerWeapon()
{
	// 모든 화면에서 던진 사람의 손 도끼를 숨긴다. Instigator와 장착 무기는 복제돼서 클라이언트에서도 찾을 수 있다.
	const AASPlayerCharacter* Thrower = Cast<AASPlayerCharacter>(GetInstigator());
	const UASEquipmentComponent* Equipment = Thrower ? Thrower->GetEquipmentComponent() : nullptr;
	AActor* Weapon = Equipment ? Equipment->GetEquippedActor() : nullptr;
	if (!Weapon)
	{
		return;
	}
	Weapon->SetActorHiddenInGame(true);
	HiddenWeaponActor = Weapon;
}

void AASBoomerangProjectile::RestoreThrowerWeapon()
{
	AActor* Weapon = HiddenWeaponActor.Get();
	if (!Weapon || !GetWorld())
	{
		return;
	}
	// 같은 사람이 던진 부메랑이 아직 날고 있으면 그대로 숨겨 둔다. 마지막 부메랑이 사라질 때 보이게 한다.
	for (TActorIterator<AASBoomerangProjectile> It(GetWorld()); It; ++It)
	{
		if (*It != this && !It->IsActorBeingDestroyed() && It->GetInstigator() == GetInstigator())
		{
			return;
		}
	}
	Weapon->SetActorHiddenInGame(false);
}