#include "Skills/Projectile/ASSkillProjectile.h"

#include "Components/SkeletalMeshComponent.h"
#include "Components/SphereComponent.h"
#include "Engine/World.h"
#include "GameFramework/Character.h"
#include "Skills/Data/ASSkillData.h"
#include "Skills/Projectile/ASSkillProjectileActor.h"
#include "Skills/Jaei/ASSpreadOrbActor.h"

UASSkillProjectile::UASSkillProjectile()
{
	ProjectileClass = AASSkillProjectileActor::StaticClass();
}

void UASSkillProjectile::AddTooltipArguments(FFormatNamedArguments& Args, const FASSkillStatsRow& Stats, const float TotalDamage) const
{
	Super::AddTooltipArguments(Args, Stats, TotalDamage);

	//관통 횟수 (DT PierceCount + 강화, -1 = 무제한)
	Args.Add(TEXT("PierceText"), Stats.PierceCount < 0
		? NSLOCTEXT("ASSkillTooltip", "PierceUnlimited", "무제한")
		: FText::Format(NSLOCTEXT("ASSkillTooltip", "PierceCount", "{0}회"), FText::AsNumber(Stats.PierceCount)));

	//퍼지는 구체: 튕겨 갈 최대 대상 수와 작은 구체 피해
	if (const AASSpreadOrbActor* SpreadOrb = ProjectileClass ? Cast<AASSpreadOrbActor>(ProjectileClass->GetDefaultObject()) : nullptr)
	{
		Args.Add(TEXT("SpreadCount"), FText::AsNumber(SpreadOrb->GetSpreadCount()));
		Args.Add(TEXT("SpreadDamage"), FormatTooltipNumber(TotalDamage * SpreadOrb->GetSpreadDamageScale()));
		Args.Add(TEXT("SpreadDamageScale"), FormatTooltipNumber(SpreadOrb->GetSpreadDamageScale() * 100.0f));
	}
}

void UASSkillProjectile::OnSkillEffect_Implementation()
{
	if (!HasSkillAuthority())
	{
		return;
	}

	AActor* Avatar = GetAvatarActorFromActorInfo();
	UWorld* World = Avatar ? Avatar->GetWorld() : nullptr;
	if (!World)
	{
		return;
	}

	FVector Aim = GetAimDirection().GetSafeNormal2D();
	if (Aim.IsNearlyZero())
	{
		Aim = Avatar->GetActorForwardVector().GetSafeNormal2D();
	}

	FVector Location = Avatar->GetActorLocation() + Aim * SpawnForwardOffset + FVector(0.0f, 0.0f, SpawnHeightOffset);

	if (!SpawnSocketName.IsNone())
	{
		if (const ACharacter* Character = Cast<ACharacter>(Avatar))
		{
			const USkeletalMeshComponent* Mesh = Character->GetMesh();
			if (Mesh && Mesh->DoesSocketExist(SpawnSocketName))
			{
				Location = Mesh->GetSocketLocation(SpawnSocketName);
			}
		}
	}

	const FTransform SpawnTransform(Aim.Rotation(), Location);
	UClass* ClassToSpawn = ProjectileClass ? ProjectileClass.Get() : AASSkillProjectileActor::StaticClass();

	AASSkillProjectileActor* Projectile = World->SpawnActorDeferred<AASSkillProjectileActor>(
		ClassToSpawn, SpawnTransform, Avatar, Cast<APawn>(Avatar), ESpawnActorCollisionHandlingMethod::AlwaysSpawn);

	if (!Projectile)
	{
		return;
	}

	FASCombatImpactContext ImpactContext;
	ImpactContext.Preset = ImpactPreset;
	ImpactContext.HitLocation = Location;
	ImpactContext.HitDirection = Aim;
	Projectile->InitProjectile(MakeDamageSpec(), Avatar, Aim, Speed, MaxRange, PierceCount, bCanHitPlayers, ImpactContext);
	Projectile->FinishSpawning(SpawnTransform);
}

void UASSkillProjectile::ApplySkillStats(const FASSkillStatsRow& Stats)
{
	Super::ApplySkillStats(Stats);

	Speed = Stats.Speed;
	MaxRange = Stats.MaxRange;
	PierceCount = Stats.PierceCount;
}

FASSkillIndicatorSettings UASSkillProjectile::GetIndicatorSettings_Implementation() const
{
	FASSkillIndicatorSettings Settings = Super::GetIndicatorSettings_Implementation();
	Settings.TargetingType = EASSkillTargetingType::Direction;
	Settings.Shape = EASSkillIndicatorShape::Line;
	Settings.Length = MaxRange;
	Settings.RangeRingRadius = MaxRange;

	//폭은 투사체 충돌 구체 지름 (못 찾으면 40)
	Settings.Width = 40.0f;
	if (const AActor* ProjectileCDO = ProjectileClass ? ProjectileClass->GetDefaultObject<AActor>() : nullptr)
	{
		if (const USphereComponent* Sphere = ProjectileCDO->FindComponentByClass<USphereComponent>())
		{
			Settings.Width = Sphere->GetUnscaledSphereRadius() * 2.0f;
		}
	}

	return Settings;
}
