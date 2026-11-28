#pragma once

#include "CoreMinimal.h"
#include "MVVMViewModelBase.h"
#include "ASBossHealthBarViewModel.generated.h"

class AASMonsterCharacter;
class UAbilitySystemComponent;
class UASHumanoidBossPhaseComponent;
struct FOnAttributeChangeData;

/** Presentation state for one local boss encounter. */
UCLASS(BlueprintType)
class APOCALYPSESURVIVAL_API UASBossHealthBarViewModel : public UMVVMViewModelBase
{
	GENERATED_BODY()

public:
	void BindBoss(AASMonsterCharacter* InBoss);
	void UnbindBoss();
	bool IsBoundTo(const AASMonsterCharacter* InBoss) const;
	void SetIntroFill(float InFill);
	/** Starts combat presentation from the current snapshot, including when the HUD is reopened. */
	void BeginCombat();
	void Advance(double DeltaSeconds);
	void SetDamageTrailTiming(float HoldSeconds, float CatchUpSeconds);
	virtual void BeginDestroy() override;

	const FText& GetBossName() const { return BossName; }
	float GetHealthFill() const { return HealthFill; }
	float GetDamageTrailFill() const { return DamageTrailFill; }
	float GetPhaseMarkerFill() const { return PhaseMarkerFill; }
	bool GetShowPhaseMarker() const { return bShowPhaseMarker; }
	float GetGuardBandStart() const { return GuardBandStart; }
	float GetGuardBandEnd() const { return GuardBandEnd; }
	bool GetShowGuardBand() const { return bShowGuardBand; }
	static bool ComputeGuardBand(bool bGuarding, float BreakFill, float HealthFill, float& OutStart, float& OutEnd);

private:
	UPROPERTY(BlueprintReadOnly, FieldNotify, Category = "HUD|Boss", meta = (AllowPrivateAccess = "true"))
	FText BossName;

	UPROPERTY(BlueprintReadOnly, FieldNotify, Category = "HUD|Boss", meta = (AllowPrivateAccess = "true"))
	float HealthFill = 0.0f;

	UPROPERTY(BlueprintReadOnly, FieldNotify, Category = "HUD|Boss", meta = (AllowPrivateAccess = "true"))
	float DamageTrailFill = 0.0f;

	UPROPERTY(BlueprintReadOnly, FieldNotify, Category = "HUD|Boss", meta = (AllowPrivateAccess = "true"))
	float PhaseMarkerFill = 0.0f;

	UPROPERTY(BlueprintReadOnly, FieldNotify, Category = "HUD|Boss", meta = (AllowPrivateAccess = "true"))
	bool bShowPhaseMarker = false;

	UPROPERTY(BlueprintReadOnly, FieldNotify, Category = "HUD|Boss", meta = (AllowPrivateAccess = "true"))
	float GuardBandStart = 0.0f;

	UPROPERTY(BlueprintReadOnly, FieldNotify, Category = "HUD|Boss", meta = (AllowPrivateAccess = "true"))
	float GuardBandEnd = 0.0f;

	UPROPERTY(BlueprintReadOnly, FieldNotify, Category = "HUD|Boss", meta = (AllowPrivateAccess = "true"))
	bool bShowGuardBand = false;

	UFUNCTION()
	void HandleDisplayNameChanged(FText NewDisplayName);

	void DisconnectSources();
	void HandleHealthChanged(const FOnAttributeChangeData& ChangeData);
	void RefreshCombatHealth(bool bAnimateDamage);
	void SnapHealthFill(float InFill);
	void RefreshGuardBand();

	TWeakObjectPtr<AASMonsterCharacter> Boss;
	TWeakObjectPtr<UASHumanoidBossPhaseComponent> HumanoidBossPhase;
	TWeakObjectPtr<UAbilitySystemComponent> AbilitySystemComponent;
	FDelegateHandle HealthChangedHandle;
	FDelegateHandle MaxHealthChangedHandle;

	float SampledHealth = 0.0f;
	float SampledMaxHealth = 0.0f;
	float TrailHoldSeconds = 0.18f;
	float TrailCatchUpSeconds = 0.30f;
	float TrailStartFill = 0.0f;
	double TrailElapsedSeconds = 0.0;
	bool bCombatActive = false;
	bool bHealthDirty = false;
	bool bTrailActive = false;
};
