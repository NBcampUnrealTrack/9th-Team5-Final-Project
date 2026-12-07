#include "Mass/Monster/Presentation/ASMassMonsterChargePresentationSubsystem.h"

#include "Engine/World.h"
#include "MapSystem/Vision/ASVisionFunctionLibrary.h"
#include "Mass/Monster/Data/Combat/ASMassMonsterRangedFragments.h"
#include "MassReplicationSubsystem.h"
#include "NiagaraComponent.h"
#include "NiagaraFunctionLibrary.h"
#include "NiagaraSystem.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(ASMassMonsterChargePresentationSubsystem)

void UASMassMonsterChargePresentationSubsystem::Deinitialize()
{
	for (const auto& Entry : Charges)
	{
		ReleaseCharge(Entry.Value.Component.Get());
	}
	Charges.Reset();
	ReplicatedShots.Reset();
	Super::Deinitialize();
}

void UASMassMonsterChargePresentationSubsystem::RefreshCharge(const FMassEntityHandle Entity,
	const FMassNetworkID Shooter, const uint8 AttackSequence, const float AttackStartTime,
	const float Elapsed, const bool bShowCharge, const FTransform& Transform,
	const FASMassMonsterRangedConfigFragment& Config)
{
	const FReplicatedShot* Shot = Shooter.IsValid() ? ReplicatedShots.Find(Shooter) : nullptr;
	if (Shot && Shot->AttackSequence == AttackSequence && Shot->AttackStartTime == AttackStartTime)
	{
		return;
	}

	FCharge* Charge = Charges.Find(Entity);
	if (Charge && (Charge->AttackSequence != AttackSequence || Charge->AttackStartTime != AttackStartTime))
	{
		ReleaseCharge(Charge->Component.Get());
		Charges.Remove(Entity);
		Charge = nullptr;
	}
	UNiagaraComponent* Component = Charge ? Charge->Component.Get() : nullptr;
	if (!bShowCharge)
	{
		// The projectile and Mass phase can arrive in either order on clients.
		if (Component)
		{
			Component->SetVisibility(false);
			Charge->bUpdated = true;
		}
		return;
	}

	const FVector Muzzle = Config.GetMuzzleLocation(Transform);
	const FRotator Rotation = Transform.Rotator();
	if (Component && Component->GetAsset() != Config.ProjectileVFX)
	{
		ReleaseCharge(Component);
		Charge->Component.Reset();
		Component = nullptr;
	}
	if (!Component)
	{
		Component = UNiagaraFunctionLibrary::SpawnSystemAtLocation(this, Config.ProjectileVFX,
			Muzzle, Rotation, FVector::OneVector, false, false, ENCPoolMethod::ManualRelease, false);
		if (!Component)
		{
			return;
		}
		Charge = &Charges.FindOrAdd(Entity);
		Charge->Component = Component;
		Charge->AttackStartTime = AttackStartTime;
		Charge->AttackSequence = AttackSequence;
	}
	Charge->bUpdated = true;
	Component->SetWorldLocationAndRotation(Muzzle, Rotation);
	const float Progress = FMath::Clamp(Elapsed / Config.Windup, 0.0f, 1.0f);
	// Preserve the existing charge growth curve as the effect reaches its configured projectile scale.
	const float Scale = Config.ProjectileScale * FMath::Lerp(0.35f, 1.0f, FMath::SmoothStep(0.0f, 0.75f, Progress));
	Component->SetWorldScale3D(FVector(Scale));
	Component->SetVisibility(true);
	if (!Component->IsActive())
	{
		Component->Activate(true);
	}
}

void UASMassMonsterChargePresentationSubsystem::FinishUpdate(const double ServerTime)
{
	for (auto It = Charges.CreateIterator(); It; ++It)
	{
		FCharge& Charge = It.Value();
		if (!Charge.bUpdated)
		{
			ReleaseCharge(Charge.Component.Get());
			It.RemoveCurrent();
			continue;
		}
		Charge.bUpdated = false;
	}
	for (auto It = ReplicatedShots.CreateIterator(); It; ++It)
	{
		if (ServerTime >= It.Value().ChargeEndTime)
		{
			It.RemoveCurrent();
		}
	}
}

UNiagaraComponent* UASMassMonsterChargePresentationSubsystem::TakeCharge(const FMassEntityHandle Entity,
	const uint8 AttackSequence, const float AttackStartTime)
{
	const FCharge* Charge = Charges.Find(Entity);
	if (!Charge || Charge->AttackSequence != AttackSequence || Charge->AttackStartTime != AttackStartTime)
	{
		return nullptr;
	}
	UNiagaraComponent* Component = Charge->Component.Get();
	Charges.Remove(Entity);
	if (Component && Component->IsActive())
	{
		return Component;
	}
	ReleaseCharge(Component);
	return nullptr;
}

UNiagaraComponent* UASMassMonsterChargePresentationSubsystem::TakeReplicatedCharge(const FMassNetworkID Shooter,
	const uint8 AttackSequence, const float AttackStartTime, const float ChargeEndTime)
{
	if (!Shooter.IsValid())
	{
		return nullptr;
	}
	if (ChargeEndTime > UASVisionFunctionLibrary::GetServerTimeSeconds(this))
	{
		// A late Mass update must not spawn a charge that is already in flight.
		const FReplicatedShot* Previous = ReplicatedShots.Find(Shooter);
		if (!Previous || Previous->AttackStartTime <= AttackStartTime)
		{
			ReplicatedShots.Add(Shooter, FReplicatedShot{AttackStartTime, ChargeEndTime, AttackSequence});
		}
	}
#if UE_REPLICATION_COMPILE_CLIENT_CODE
	if (const UMassReplicationSubsystem* Replication = GetWorld()->GetSubsystem<UMassReplicationSubsystem>())
	{
		return TakeCharge(Replication->FindEntity(Shooter), AttackSequence, AttackStartTime);
	}
#endif
	return nullptr;
}

void UASMassMonsterChargePresentationSubsystem::ReleaseCharge(UNiagaraComponent* Component)
{
	if (IsValid(Component))
	{
		Component->SetVisibility(false);
		Component->DeactivateImmediate();
		Component->ReleaseToPool();
	}
}
