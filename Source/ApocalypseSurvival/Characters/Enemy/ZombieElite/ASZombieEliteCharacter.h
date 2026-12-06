#pragma once

#include "Animation/AnimInstance.h"
#include "Characters/Enemy/ASMonsterCharacter.h"
#include "ASZombieEliteCharacter.generated.h"

class UAnimMontage;
class UPathFollowingComponent;
class USkeletalMesh;
class USkeletalMeshComponent;
class AASMonsterAIController;
class AASZombieEliteCharacter;

USTRUCT(BlueprintType)
struct FASZombieEliteLocomotionConfig
{
	GENERATED_BODY()

	UPROPERTY(EditDefaultsOnly, Category = "Facing", meta = (ClampMin = "1", Units = "deg/s"))
	float TurnRateDegreesPerSecond = 180.0f;

	UPROPERTY(EditDefaultsOnly, Category = "Facing", meta = (ClampMin = "0", ClampMax = "89", Units = "deg"))
	float MoveFacingToleranceDegrees = 15.0f;

	UPROPERTY(EditDefaultsOnly, Category = "Turn Step", meta = (ClampMin = "0.1", Units = "cm/s"))
	float TurnStepSpeedLimit = 20.0f;

	UPROPERTY(EditDefaultsOnly, Category = "Turn Step", meta = (ClampMin = "1", ClampMax = "90", Units = "deg"))
	float TurnStepAngleDegrees = 32.0f;

	UPROPERTY(EditDefaultsOnly, Category = "Turn Step", meta = (ClampMin = "0", Units = "cm"))
	float TurnStepHeight = 13.0f;

	UPROPERTY(EditDefaultsOnly, Category = "Turn Step", meta = (ClampMin = "0.01", Units = "s"))
	float TurnStepSettleTime = 0.18f;

	UPROPERTY(EditDefaultsOnly, Category = "Turn Step", meta = (ClampMin = "0.01", Units = "s"))
	float TurnStepMoveBlendTime = 0.12f;

	UPROPERTY(EditDefaultsOnly, Category = "Turn Step", meta = (ClampMin = "0", Units = "cm"))
	float TurnPelvisDropLimit = 12.0f;

	UPROPERTY(EditDefaultsOnly, Category = "Turn Step", meta = (ClampMin = "0", ClampMax = "0.2"))
	float TurnLegReachReserve = 0.015f;

	UPROPERTY(EditDefaultsOnly, Category = "Turn Step")
	FName LeftFoot = TEXT("foot_l");

	UPROPERTY(EditDefaultsOnly, Category = "Turn Step")
	FName RightFoot = TEXT("foot_r");

	UPROPERTY(EditDefaultsOnly, Category = "Turn Step")
	FName LeftPlantBone = TEXT("ball_l");

	UPROPERTY(EditDefaultsOnly, Category = "Turn Step")
	FName RightPlantBone = TEXT("ball_r");

	UPROPERTY(EditDefaultsOnly, Category = "Walk Plant", meta = (ClampMin = "0", Units = "cm"))
	float WalkPlantMaxHeight = 4.0f;

	UPROPERTY(EditDefaultsOnly, Category = "Walk Plant", meta = (ClampMin = "0", Units = "cm/s"))
	float WalkPlantMaxVerticalSpeed = 45.0f;

	UPROPERTY(EditDefaultsOnly, Category = "Walk Plant", meta = (ClampMin = "0", Units = "cm/s"))
	float WalkPlantMinBackwardSpeed = 20.0f;

	UPROPERTY(EditDefaultsOnly, Category = "Walk Plant", meta = (ClampMin = "0.01", Units = "s"))
	float WalkPlantBlendInTime = 0.045f;

	UPROPERTY(EditDefaultsOnly, Category = "Walk Plant", meta = (ClampMin = "0.01", Units = "s"))
	float WalkPlantBlendOutTime = 0.065f;

	UPROPERTY(EditDefaultsOnly, Category = "Walk Plant", meta = (ClampMin = "0", Units = "cm"))
	float WalkPlantMaxCorrection = 16.0f;
};

UCLASS(Transient, Blueprintable)
class APOCALYPSESURVIVAL_API UASZombieEliteAnimInstance : public UAnimInstance
{
	GENERATED_BODY()

public:
	virtual void NativeInitializeAnimation() override;
	virtual void NativeUpdateAnimation(float DeltaSeconds) override;
	virtual void NativePostEvaluateAnimation() override;

	UPROPERTY(BlueprintReadOnly, Category = "Movement")
	float GroundSpeed = 0.0f;

	UPROPERTY(BlueprintReadOnly, Transient, Category = "Movement")
	FName TurnPlantedFoot = NAME_None;

	UPROPERTY(BlueprintReadOnly, Transient, Category = "Movement")
	float TurnPlantedFootTargetZ = 0.0f;

	UFUNCTION(BlueprintPure, Category = "Movement")
	float GetWalkPlantWeight(bool bLeftFoot) const;

private:
	friend class AASZombieEliteCharacter;

	struct FTurnLeg
	{
		int32 Thigh = INDEX_NONE;
		int32 Calf = INDEX_NONE;
		int32 Foot = INDEX_NONE;
		int32 Plant = INDEX_NONE;
		double SoleOffset = 0.0;
		FQuat ReferencePlantRotation = FQuat::Identity;
		TArray<TPair<int32, int32>> Descendants;
	};

	struct FWalkFootPlant
	{
		FVector2D Anchor = FVector2D::ZeroVector;
		double PreviousRawForward = 0.0;
		double PreviousRawHeight = 0.0;
		float Weight = 0.0f;
		bool bHasRawSample = false;
		bool bPlanted = false;
	};

	void CacheTurnLegs(USkeletalMeshComponent& Mesh, const FASZombieEliteLocomotionConfig& Config);
	void UpdateLocomotionPose(USkeletalMeshComponent& Mesh, const AASZombieEliteCharacter& Zombie);
	void UpdateWalkPlants(TArray<FTransform>& Pose, const FTransform& MeshToWorld, const AASZombieEliteCharacter& Zombie,
		const FTransform (&AnimatedFeet)[2], const FVector& FloorPoint, const FVector& FloorNormal, float DeltaTime);
	void ResetWalkPlants();
	FVector2D ClampWalkCorrection(const TArray<FTransform>& Pose, const FTurnLeg& Leg,
		const FTransform& MeshToWorld, const FVector2D& Correction) const;
	void GroundTurnFoot(FTransform& Foot, const FTurnLeg& Leg, const FTransform& MeshToWorld,
		const FVector& FloorPoint, const FVector& FloorNormal) const;
	void UpdateTurnPelvis(TArray<FTransform>& Pose, const FTransform& MeshToWorld,
		const FTransform (&PlantGoals)[2], const FASZombieEliteLocomotionConfig& Config, float DeltaTime);
	void ApplyTurnLegPose(TArray<FTransform>& Pose, const FTurnLeg& Leg, const FTransform& MeshToWorld,
		const FTransform& PlantGoal) const;
	void ResetTurnSteps();

	TWeakObjectPtr<USkeletalMesh> TurnLegMesh;
	FTurnLeg TurnLegs[2];
	FWalkFootPlant WalkFeet[2];
	TArray<int32> TurnPelvisBones;
	FTransform FootAnchors[2];
	FTransform PreviousFeet[2];
	FTransform SwingStart;
	FVector PreviousMeshLocation = FVector::ZeroVector;
	float PreviousYaw = 0.0f;
	double PreviousPoseTime = 0.0;
	float SwingProgress = 0.0f;
	float MoveBlendWeight = 1.0f;
	double TurnPelvisDrop = 0.0;
	int32 SwingLeg = INDEX_NONE;
	int32 SettledFeet = 0;
	bool bHasPreviousPose = false;
	bool bTurnLegsValid = false;
	bool bTurnPoseSettled = false;
};

UCLASS(Abstract)
class APOCALYPSESURVIVAL_API AASZombieEliteCharacter : public AASMonsterCharacter
{
	GENERATED_BODY()

public:
	AASZombieEliteCharacter();
	virtual void RotateTowardFacing(const FVector& DesiredFacing, float DegreesPerSecond) override;

protected:
	virtual void BeginPlay() override;
	virtual void PossessedBy(AController* NewController) override;
	virtual void UnPossessed() override;
	virtual void TeleportSucceeded(bool bIsATest) override;
	virtual void Tick(float DeltaSeconds) override;
	virtual void OnAbilitySystemInitialized() override;
	virtual void EndPlay(const EEndPlayReason::Type Reason) override;
	virtual void HandleDeath() override;
	virtual float GetLocomotionTurnRateDegreesPerSecond() const;
	virtual float GetMoveFacingToleranceDegrees() const;
	virtual float GetLocomotionPlaybackScale() const { return 1.0f; }
	virtual bool UsesLocomotionFootPlant() const { return false; }
	virtual void ApplyPostEvaluatePose(USkeletalMeshComponent&) {}

	UPROPERTY(EditDefaultsOnly, Category = "Enemy|Locomotion")
	FASZombieEliteLocomotionConfig LocomotionConfig;

	UPROPERTY(EditDefaultsOnly, Category = "Enemy|Presentation")
	TObjectPtr<UAnimMontage> HitMontage;

	UPROPERTY(EditDefaultsOnly, Category = "Enemy|Presentation")
	TObjectPtr<UAnimMontage> DeathMontage;

private:
	friend class UASZombieEliteAnimInstance;

	bool IsFollowingLocomotionPath() const;
	const AActor* FindReadyAttackTarget(const AASMonsterAIController& AI) const;
	bool IsLocomotionFacingLocked() const;
	void AlignPathMovement(UPathFollowingComponent* PathFollowing, FVector& DesiredMove);
	void ApplyLocomotionFacing(const FVector& DesiredFacing, float DegreesPerSecond);
	void UnbindPathFacing();
	void OnHitReactChanged(FGameplayTag Tag, int32 Count);

	UFUNCTION(NetMulticast, Reliable)
	void MulticastPlayDeathMontage();

	FDelegateHandle HitReactHandle;
	TWeakObjectPtr<UPathFollowingComponent> BoundLocomotionPath;
	uint64 LastFacingFrame = MAX_uint64;
};
