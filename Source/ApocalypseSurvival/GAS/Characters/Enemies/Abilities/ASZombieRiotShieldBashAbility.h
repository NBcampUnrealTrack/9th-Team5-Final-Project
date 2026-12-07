#pragma once

#include "Characters/Enemy/Data/ASZombieRiotPatternSet.h"
#include "GAS/Characters/Enemies/Abilities/ASMonsterPatternAbility.h"
#include "ASZombieRiotShieldBashAbility.generated.h"

class AASZombieRiotCharacter;
struct FASCombatTargetQuery;

UCLASS(Blueprintable)
class APOCALYPSESURVIVAL_API UASZombieRiotShieldBashAbility : public UASMonsterPatternAbility
{
	GENERATED_BODY()

public:
	UASZombieRiotShieldBashAbility();

protected:
	virtual void BeginPatternWindup() override;
	virtual bool ExecutePatternEffect() override;
	virtual void EndPattern(bool bWasCancelled) override;

private:
	bool ResolveConfig();
	void TickWindup();
	FASCombatTargetQuery AdvanceWindup(AASZombieRiotCharacter& Monster, double Elapsed);
	void AdvanceDash(AASZombieRiotCharacter& Monster, double FromTime, double ToTime);
	FVector GetShieldFrontAt(const FVector& Location) const;
	FASCombatTargetQuery MakeStrikeQuery(const AASZombieRiotCharacter& Monster) const;
	void UpdatePreview(AASZombieRiotCharacter& Monster, const FASCombatTargetQuery& Query);
	void DestroyIndicator();
	void FinishRecovery();

	UPROPERTY(Transient)
	FASZombieRiotShieldBashConfig ActiveConfig;

	TWeakObjectPtr<AActor> TrackedTarget;
	TWeakObjectPtr<AASMonsterAttackIndicatorActor> BashIndicator;
	FVector LockedFacing = FVector::ForwardVector;
	FVector ShieldFrontOffset = FVector::ZeroVector;
	FVector DashStartLocation = FVector::ZeroVector;
	double WindupStartTime = 0.0;
	double LastWindupTime = 0.0;
	double FacingLockTime = 0.0;
	double DashBeginTime = 0.0;
	double DashSpeed = 0.0;
	double DashTravel = 0.0;
	float ShieldHalfWidth = 0.0f;
	bool bFacingLocked = false;
	bool bDashStarted = false;
	bool bDashStopped = false;
	FTimerHandle WindupStepTimer;
	FTimerHandle RecoveryTimer;
};
