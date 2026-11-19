#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "ASHumanoidBossPhaseComponent.generated.h"

class UAnimMontage;
struct FGameplayTag;
struct FASMonsterPatternEntry;
struct FASCombatTargetQuery;

UENUM(BlueprintType)
enum class EASHumanoidBossStage : uint8
{
	OneHand,
	OneHandEnraged,
	Transition,
	TwoHand,
	Dead
};

USTRUCT()
struct FASHumanoidBossPhaseState
{
	GENERATED_BODY()
	UPROPERTY() EASHumanoidBossStage Stage = EASHumanoidBossStage::OneHand;
	UPROPERTY() float StartServerTime = 0.0f;
};

/** Server-owned progression; attached only to the humanoid boss Blueprint. */
UCLASS(ClassGroup=(Enemy), meta=(BlueprintSpawnableComponent))
class APOCALYPSESURVIVAL_API UASHumanoidBossPhaseComponent : public UActorComponent
{
	GENERATED_BODY()
public:
	UASHumanoidBossPhaseComponent();
	virtual void TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction) override;
	virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;
	static bool IsBasicMelee(FGameplayTag PatternId);
	void OnPatternStarted(FGameplayTag PatternId);
	float GetSelectionWeight(const FASMonsterPatternEntry& Pattern) const;
	void ReportHit(AActor* Player, bool bInvulnerable);
	bool AllowsPattern(const FASMonsterPatternEntry& Pattern) const;
	UFUNCTION(BlueprintPure) bool IsTwoHanded() const { return State.Stage == EASHumanoidBossStage::TwoHand; }
	UFUNCTION(BlueprintPure) EASHumanoidBossStage GetStage() const { return State.Stage; }
	static EASHumanoidBossStage DesiredStage(float HealthPercent);
	void SetGuarding(bool bValue);
	void FaceTarget(AActor* Target);
	void StopForAttackWindup();
	float GetAttackWindupScale() const { return State.Stage == EASHumanoidBossStage::OneHandEnraged ? 0.8f : 1.0f; }
	UPROPERTY(EditAnywhere, Category="Phase|Turn") TObjectPtr<UAnimMontage> TurnOneHandLeft;
	UPROPERTY(EditAnywhere, Category="Phase|Turn") TObjectPtr<UAnimMontage> TurnOneHandRight;
	UPROPERTY(EditAnywhere, Category="Phase|Turn") TObjectPtr<UAnimMontage> TurnTwoHandLeft;
	UPROPERTY(EditAnywhere, Category="Phase|Turn") TObjectPtr<UAnimMontage> TurnTwoHandRight;
	bool IsGuarding() const { return bGuarding; }
	UPROPERTY(EditAnywhere, Category="Phase|Dodge", meta=(ClampMin="0", ClampMax="1")) float DodgeChance = 0.2f;
	UPROPERTY(EditAnywhere, Category="Phase", meta=(ClampMin="1")) float WalkSpeed = 360.0f;
	UPROPERTY(EditAnywhere, Category="Phase", meta=(ClampMin="1")) float RunSpeed = 648.0f;
	UPROPERTY(EditAnywhere, Category="Phase") TObjectPtr<UAnimMontage> TransitionMontage;
protected:
	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type Reason) override;
private:
	friend class FASHumanoidBossPhaseTest;
	friend class FASHumanoidBossComboTest;
	friend class FASHumanoidBossChargeTest;
	friend class FASHumanoidBossLeapTest;
	friend class FASHumanoidBossBasicTempoTest;
	UFUNCTION(NetMulticast, Unreliable) void MulticastDebugMessage(const FString& Message, bool bHit);
	UFUNCTION(NetMulticast, Reliable) void MulticastRecoveryTurn(UAnimMontage* Montage, float PlayRate);
	void BeginRecoveryTurn(AActor* Target);
	void StopRecoveryTurn();
	UPROPERTY(Transient) TObjectPtr<UAnimMontage> PlayingTurn;
	bool bWasAttacking = false, bRecoveryTurning = false;
	float TurnStartYaw = 0, TurnEndYaw = 0, TurnElapsed = 0, TurnDuration = 0;
	uint8 TurnSavedMode = 0, TurnSavedCustomMode = 0;
	int32 ConsecutiveBasicAttacks = 0;
	void SetStage(EASHumanoidBossStage Stage);
	UFUNCTION() void OnRep_State();
	float ServerTime() const;
	UPROPERTY(ReplicatedUsing=OnRep_State) FASHumanoidBossPhaseState State;
	UPROPERTY(Replicated) bool bGuarding = false;
	FDelegateHandle ThreatDelegate;
	TWeakObjectPtr<AActor> FacingTarget;
	void OnSkillThreat(const FASCombatTargetQuery& Threat);
	bool bAppliedInitialSpeed = false;
};
