#pragma once

#include "CoreMinimal.h"
#include "Characters/Enemy/ASMonsterAttackIndicatorActor.h"
#include "GAS/Characters/Enemies/Abilities/ASMonsterPatternAbility.h"
#include "GameplayTagContainer.h"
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

USTRUCT(BlueprintType)
struct APOCALYPSESURVIVAL_API FASHumanoidBossVfxCue
{
	GENERATED_BODY()

	/** GameplayCue to play. An empty tag is ignored. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, meta = (Categories = "GameplayCue")) FGameplayTag CueTag;
	/** Offset from the boss-local origin, in centimeters. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, meta = (Units = "cm")) FVector LocalOffset = FVector::ZeroVector;
	/** RawMagnitude in centimeters. Zero uses the attack's default radius. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, meta = (Units = "cm", ClampMin = "0.0")) float Magnitude = 0.0f;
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
	UPROPERTY(EditDefaultsOnly, Category = "AS|HumanoidBoss|VFX", meta = (ToolTip = "GameplayCues played once when this attack begins its windup."))
	TArray<FASHumanoidBossVfxCue> WindupCues;
	UPROPERTY(EditDefaultsOnly, Category = "AS|HumanoidBoss|VFX", meta = (ToolTip = "GameplayCues played immediately before this attack applies damage."))
	TArray<FASHumanoidBossVfxCue> HitCues;
	UPROPERTY(EditDefaultsOnly, Category = "AS|HumanoidBoss|VFX", meta = (ToolTip = "GameplayCues played when this attack action starts."))
	TArray<FASHumanoidBossVfxCue> ActionStartCues;
	UPROPERTY(EditDefaultsOnly, Category = "AS|HumanoidBoss|VFX", meta = (Categories = "GameplayCue", ToolTip = "Sustained GameplayCue for the weapon swing trail. Empty disables the trail."))
	FGameplayTag SwingTrailCueTag;
	UPROPERTY(EditDefaultsOnly, Category = "AS|HumanoidBoss|VFX", meta = (ClampMin = "0.0", Units = "s", ToolTip = "How long before the hit the sword trail starts."))
	float SwingTrailLeadTime = 0.0f;
	UPROPERTY(EditDefaultsOnly, Category = "AS|HumanoidBoss|VFX", meta = (ClampMin = "0.0", Units = "s", ToolTip = "How long the sword trail remains active. Zero disables it."))
	float SwingTrailDuration = 0.0f;
	void PlayVfxCues(const TArray<FASHumanoidBossVfxCue>& Cues, const FVector& BaseLocation, const FVector& Direction, float DefaultMagnitude);
	void PlaySwingTrail(float TimeUntilHit);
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
	void StartSwingTrail();
	void EndSwingTrail();
	TWeakObjectPtr<AASMonsterAttackIndicatorActor> WindupIndicator;
	FTimerHandle SwingTrailStartTimer;
	FTimerHandle SwingTrailEndTimer;
};
