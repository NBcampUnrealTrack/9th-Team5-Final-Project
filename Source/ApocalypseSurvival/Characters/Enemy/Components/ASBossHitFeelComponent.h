#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "ASBossHitFeelComponent.generated.h"

class UAnimMontage;
class UASBossHitFeelSettings;
class UAnimInstance;
struct FStreamableHandle;

/** Local-only hit stop and additive hit montage presentation for boss monsters. */
UCLASS(ClassGroup = (AS))
class APOCALYPSESURVIVAL_API UASBossHitFeelComponent : public UActorComponent
{
	GENERATED_BODY()

public:
	UASBossHitFeelComponent();

	/** Presents one health loss locally. Dedicated servers do not run presentation. */
	void OnBossDamaged(float Damage);

	/** Clears timers, restores our time dilation, and stops our hit montage. Safe to call repeatedly. */
	void ShutdownHitFeel();

protected:
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;

private:
	bool StartOrExtendHitStop(float Duration, const UASBossHitFeelSettings& Settings);
	void RestoreHitStop();
	bool PlayFlicker(float PlayRate, const UASBossHitFeelSettings& Settings);
	void HandleFlickerLoadComplete();

	UPROPERTY(Transient)
	TArray<TObjectPtr<UAnimMontage>> SourceMontages;

	UPROPERTY(Transient)
	TArray<TObjectPtr<UAnimMontage>> RuntimeMontageCopies;

	FTimerHandle HitStopTimerHandle;
	TSharedPtr<FStreamableHandle> PendingFlickerLoad;
	/** Keeps loaded flicker montages referenced so they are not garbage collected. */
	TArray<TSharedPtr<FStreamableHandle>> LoadedFlickerHandles;
	TWeakObjectPtr<UAnimInstance> ActiveAnimInstance;
	TArray<TWeakObjectPtr<UAnimMontage>> ActiveMontages;
	double LastTriggerTime = -TNumericLimits<double>::Max();
	double LastHitStopTime = -TNumericLimits<double>::Max();
	double LastFlickerTime = -TNumericLimits<double>::Max();
	double HitStopStartTime = 0.0;
	double HitStopEndTime = 0.0;
	float OriginalTimeDilation = 1.0f;
	float AppliedTimeDilation = 1.0f;
	bool bHitStopActive = false;
	bool bShutdown = false;
};
