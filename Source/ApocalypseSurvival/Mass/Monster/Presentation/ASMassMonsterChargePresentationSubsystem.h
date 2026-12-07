#pragma once

#include "CoreMinimal.h"
#include "Mass/EntityHandle.h"
#include "MassCommonTypes.h"
#include "Subsystems/WorldSubsystem.h"
#include "ASMassMonsterChargePresentationSubsystem.generated.h"

class UNiagaraComponent;
struct FASMassMonsterRangedConfigFragment;

/** Owns each pooled ranged charge until the shot transfers it to the projectile. */
UCLASS()
class APOCALYPSESURVIVAL_API UASMassMonsterChargePresentationSubsystem : public UWorldSubsystem
{
	GENERATED_BODY()

public:
	virtual void Deinitialize() override;

	void RefreshCharge(FMassEntityHandle Entity, FMassNetworkID Shooter, uint8 AttackSequence,
		float AttackStartTime, float Elapsed, bool bShowCharge, const FTransform& Transform,
		const FASMassMonsterRangedConfigFragment& Config);
	void FinishUpdate(double ServerTime);

	UNiagaraComponent* TakeCharge(FMassEntityHandle Entity, uint8 AttackSequence, float AttackStartTime);
	UNiagaraComponent* TakeReplicatedCharge(FMassNetworkID Shooter, uint8 AttackSequence,
		float AttackStartTime, float ChargeEndTime);
	static void ReleaseCharge(UNiagaraComponent* Component);

private:
	struct FCharge
	{
		TWeakObjectPtr<UNiagaraComponent> Component;
		float AttackStartTime = 0.0f;
		uint8 AttackSequence = 0;
		bool bUpdated = false;
	};

	struct FReplicatedShot
	{
		float AttackStartTime = 0.0f;
		float ChargeEndTime = 0.0f;
		uint8 AttackSequence = 0;
	};

	TMap<FMassEntityHandle, FCharge> Charges;
	TMap<FMassNetworkID, FReplicatedShot> ReplicatedShots;
};
