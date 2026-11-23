#pragma once

#include "CoreMinimal.h"
#include "Characters/Enemy/ASMonsterAttackIndicatorActor.h"
#include "GAS/Characters/Enemies/Abilities/ASMonsterPatternAbility.h"
#include "ASHumanoidBossPatternAbility.generated.h"

class UAnimMontage;

struct FASHumanoidBossTelegraph
{
	EASMonsterAttackIndicatorShape Shape = EASMonsterAttackIndicatorShape::Sector;
	FVector Origin = FVector::ZeroVector;
	FVector Direction = FVector::ForwardVector;
	float Radius = 0.0f;
	float Length = 0.0f;
	float Width = 0.0f;
	float AngleDegrees = 0.0f;
	float InnerRadius = 0.0f;
	bool IsValid() const;
};

/** All humanoid boss patterns must announce their hit area before executing. */
UCLASS(Abstract, Blueprintable)
class APOCALYPSESURVIVAL_API UASHumanoidBossPatternAbility : public UASMonsterPatternAbility
{
	GENERATED_BODY()

public:
	UASHumanoidBossPatternAbility();
	virtual void EndAbility(FGameplayAbilitySpecHandle Handle, const FGameplayAbilityActorInfo* ActorInfo,
		FGameplayAbilityActivationInfo ActivationInfo, bool bReplicatedEndAbility, bool bWasCancelled) override final;
	/** Ascending trigger times (montage seconds) of Event.Skill.Hit notifies; empty when the montage has none. */
	static TArray<float> GetMontageHitTimes(const UAnimMontage* Montage);

protected:
	virtual bool NeedsInitialDamageTelegraph() const { return true; }
	bool ShowTelegraph(const FASHumanoidBossTelegraph& Telegraph, float Duration);
	void DestroyWindupIndicator();
	void MoveTelegraph(const FVector& Location, const FVector& Direction);
	virtual void BeginPatternWindup() override final;
	virtual bool ExecutePatternEffect() override final;
	virtual bool GetWindupTelegraph(FASHumanoidBossTelegraph& OutTelegraph) const
		PURE_VIRTUAL(UASHumanoidBossPatternAbility::GetWindupTelegraph, return false;);
	virtual bool ExecuteTelegraphedPattern()
		PURE_VIRTUAL(UASHumanoidBossPatternAbility::ExecuteTelegraphedPattern, return true;);
	UPROPERTY(EditDefaultsOnly, Category = "AS|Monster|Indicator")
	TSubclassOf<AASMonsterAttackIndicatorActor> AttackIndicatorClass;

private:
	TWeakObjectPtr<AASMonsterAttackIndicatorActor> WindupIndicator;
};
