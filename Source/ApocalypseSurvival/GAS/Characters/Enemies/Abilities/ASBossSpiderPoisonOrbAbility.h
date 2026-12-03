#pragma once

#include "CoreMinimal.h"
#include "Characters/Enemy/Data/ASBossSpiderPatternSet.h"
#include "Characters/Enemy/BossSpider/ASBossSpiderPoisonBeamTrace.h"
#include "Core/Combat/ASCombatImpactTypes.h"
#include "GAS/Characters/Enemies/Abilities/ASMonsterComboStepAbility.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "TimerManager.h"
#include "ASBossSpiderPoisonOrbAbility.generated.h"

class AASBossSpiderPoisonOrbRig;
class AASMonsterSlowFieldActor;
class AASMonsterCharacter;
class UASCombatTargetSubsystem;

UCLASS(Abstract, Blueprintable)
class APOCALYPSESURVIVAL_API UASBossSpiderPoisonOrbAbility : public UASMonsterComboStepAbility
{
	GENERATED_BODY()

public:
	virtual void ActivateAbility(const FGameplayAbilitySpecHandle Handle,
		const FGameplayAbilityActorInfo* ActorInfo, const FGameplayAbilityActivationInfo ActivationInfo,
		const FGameplayEventData* TriggerEventData) override;
	virtual void EndAbility(const FGameplayAbilitySpecHandle Handle,
		const FGameplayAbilityActorInfo* ActorInfo, const FGameplayAbilityActivationInfo ActivationInfo,
		bool bReplicatedEndAbility, bool bWasCancelled) override;

private:
	enum class EPhase : uint8 { Windup, Ignite, Firing, Ending };
	using FPhaseCallback = void (UASBossSpiderPoisonOrbAbility::*)();

	bool ResolvePoisonOrbConfig(const AASMonsterCharacter& Monster, FASBossSpiderPoisonOrbConfig& OutConfig,
		FASMonsterPatternEntry& OutPattern) const;
	bool ValidateMontage(const FASBossSpiderPoisonOrbConfig& Config) const;
	bool IsTargetInActivationRange(const AASMonsterCharacter& Monster, const AActor& Target,
		const FASMonsterPatternEntry& Pattern) const;
	void StopAIMovement(AASMonsterCharacter& Monster);
	void RestoreMovementAndFacing(AASMonsterCharacter& Monster);
	bool SpawnRig(AASMonsterCharacter& Monster);
	bool SpawnIndicators(AASMonsterCharacter& Monster);
	bool SpawnPuddleField(AASMonsterCharacter& Monster);
	bool ReadPuddleContour(const UMaterialInterface& Material);
	double GetPuddleRadiusAtAngle(double Angle) const;
	void DrawPuddleBoundary(UWorld& World) const;
	FTransform GetIndicatorTransform(int32 OrbIndex) const;
	void DestroyIndicators();
	FGameplayCueParameters MakeCueParameters(float Duration) const;
	void SetAbilityTimer(FTimerHandle& Handle, float Delay, FPhaseCallback Callback, bool bLoop = false);
	void BeginIgnite();
	void BeginFire();
	void JumpToFireLoop();
	void BeginEnd();
	void FinishRecovery();
	void SimTick();
	void SimulateFire(AASMonsterCharacter& Monster, AASBossSpiderPoisonOrbRig& ActiveRig, float DeltaSeconds, double Now);
	void CollectTargets(const UASCombatTargetSubsystem& CombatTargets, const AASMonsterCharacter& Monster,
		const FVector& Start, const FVector& Direction, float Length, bool bWallClipped,
		TMap<TWeakObjectPtr<AActor>, FASCombatImpactContext>& OutTargets) const;
	void CollectPuddleTargets(const UASCombatTargetSubsystem& CombatTargets, const AASMonsterCharacter& Monster,
		TMap<TWeakObjectPtr<AActor>, FASCombatImpactContext>& OutTargets) const;
	void ApplyDamage(const AASMonsterCharacter& Monster,
		const TMap<TWeakObjectPtr<AActor>, FASCombatImpactContext>& Targets, double Now);
	void LogPhase(const TCHAR* PhaseName, double ServerTime) const;

	UPROPERTY(Transient)
	FASBossSpiderPoisonOrbConfig ActiveConfig;

	TWeakObjectPtr<AASMonsterCharacter> ActiveMonster;
	TWeakObjectPtr<UWorld> ActiveWorld;
	TWeakObjectPtr<AASBossSpiderPoisonOrbRig> Rig;
	TArray<TWeakObjectPtr<AASMonsterAttackIndicatorActor>> Indicators;
	TMap<FIntPoint, FASPoisonCellCorrosion> CellCorrosion;
	TWeakObjectPtr<AASMonsterSlowFieldActor> PuddleField;
	TSet<FIntPoint> PiercedCells;
	TMap<TWeakObjectPtr<AActor>, double> LastHitTime;
	FTimerHandle PhaseTimer;
	FTimerHandle FireLoopTimer;
	FTimerHandle SimulationTimer;
	FVector Center = FVector::ZeroVector;
	float FeetZ = 0.0f;
	float BeamZ = 0.0f;
	float CapsuleRadius = 0.0f;
	float OrbitRadius = 0.0f;
	float WalkableFloorZ = 0.0f;
	FLinearColor PuddleContourBounds;
	FLinearColor PuddleContourWaves[3];
	float AngleDegrees = 0.0f;
	float AngularVelocity = 0.0f;
	float SpinSign = 1.0f;
	double StartTime = 0.0;
	double LastSimTime = 0.0;
	double FireStartTime = 0.0;
	double EndStartTime = 0.0;
	EPhase Phase = EPhase::Windup;
	EMovementMode PreviousMovementMode = MOVE_None;
	uint8 PreviousCustomMovementMode = 0;
	bool bMovementModeChanged = false;
};
