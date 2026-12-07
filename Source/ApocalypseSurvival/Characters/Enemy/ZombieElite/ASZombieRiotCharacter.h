#pragma once

#include "Characters/Enemy/ZombieElite/ASZombieEliteCharacter.h"
#include "GameplayTagContainer.h"
#include "ASZombieRiotCharacter.generated.h"

class AASMonsterAIController;
class UNiagaraSystem;
class USceneComponent;
class UStaticMesh;
class UStaticMeshComponent;

USTRUCT(BlueprintType)
struct APOCALYPSESURVIVAL_API FASZombieRiotGuardConfig
{
	GENERATED_BODY()

	UPROPERTY(EditDefaultsOnly, Category = "Guard", meta = (ClampMin = "0", ClampMax = "180", Units = "deg"))
	float GuardHalfAngleDegrees = 60.0f;

	UPROPERTY(EditDefaultsOnly, Category = "Guard", meta = (ClampMin = "0", ClampMax = "1"))
	float BlockedDamageMultiplier = 0.2f;

	UPROPERTY(EditDefaultsOnly, Category = "Guard", meta = (ClampMin = "1"))
	float MaxDurability = 150.0f;

	UPROPERTY(EditDefaultsOnly, Category = "Guard", meta = (ClampMin = "1"))
	float EnhancedDurabilityDamageMultiplier = 2.0f;

	UPROPERTY(EditDefaultsOnly, Category = "Guard")
	FGameplayTagContainer EnhancedGuardDamageTags;

	UPROPERTY(EditDefaultsOnly, Category = "Guard", meta = (ClampMin = "1"))
	float BrokenDamageMultiplier = 1.5f;

	UPROPERTY(EditDefaultsOnly, Category = "Guard", meta = (ClampMin = "0.01", Units = "s"))
	float BreakDuration = 3.0f;

	UPROPERTY(EditDefaultsOnly, Category = "Guard", meta = (ClampMin = "0", Units = "s"))
	float RecoveryDelay = 5.0f;

	UPROPERTY(EditDefaultsOnly, Category = "Guard", meta = (ClampMin = "0"))
	float DurabilityRecoveryPerSecond = 30.0f;

	UPROPERTY(EditDefaultsOnly, Category = "Movement", meta = (ClampMin = "0"))
	float TurnRateDegreesPerSecond = 90.0f;

	UPROPERTY(EditDefaultsOnly, Category = "Movement", meta = (ClampMin = "0", ClampMax = "89", Units = "deg"))
	float MoveFacingToleranceDegrees = 15.0f;

	UPROPERTY(EditDefaultsOnly, Category = "Movement", meta = (ClampMin = "0.01"))
	float GaitPlaybackScale = 1.069f;

	UPROPERTY(EditDefaultsOnly, Category = "Presentation")
	TObjectPtr<UStaticMesh> ShieldAsset;

	UPROPERTY(EditDefaultsOnly, Category = "Presentation")
	FName ShieldSocketName = TEXT("hand_l");

	UPROPERTY(EditDefaultsOnly, Category = "Presentation")
	FTransform ShieldRelativeTransform = FTransform::Identity;

	UPROPERTY(EditDefaultsOnly, Category = "Presentation|Shield")
	FName ShieldMontageSlot = TEXT("DefaultSlot");

	UPROPERTY(EditDefaultsOnly, Category = "Presentation|Shield")
	TArray<FName> ShieldCoverageBones = {
		TEXT("head"), TEXT("hand_l"), TEXT("hand_r"),
		TEXT("middle_03_l"), TEXT("middle_03_r"), TEXT("thumb_03_l"), TEXT("thumb_03_r")
	};

	UPROPERTY(EditDefaultsOnly, Category = "Presentation|Shield", meta = (ClampMin = "1"))
	float ShieldWidthToCapsuleRatio = 1.6f;

	UPROPERTY(EditDefaultsOnly, Category = "Presentation|Shield", meta = (ClampMin = "0", Units = "cm"))
	float ShieldCoverageMargin = 8.0f;

	UPROPERTY(EditDefaultsOnly, Category = "Presentation|Shield", meta = (ClampMin = "0", Units = "cm"))
	float ShieldFloorClearance = 3.0f;

	UPROPERTY(EditDefaultsOnly, Category = "Presentation|Shield", meta = (ClampMin = "0", Units = "cm"))
	float ShieldGripClearance = 4.0f;

	UPROPERTY(EditDefaultsOnly, Category = "Presentation|Shield")
	FName ShieldGripPalmBone = TEXT("middle_01_l");

	UPROPERTY(EditDefaultsOnly, Category = "Presentation|Shield", meta = (ClampMin = "1", Units = "cm"))
	float ShieldHandleThickness = 3.5f;

	UPROPERTY(EditDefaultsOnly, Category = "Presentation|Shield", meta = (ClampMin = "1", Units = "cm"))
	float ShieldHandleHeight = 20.0f;

	UPROPERTY(EditDefaultsOnly, Category = "Presentation|Shield")
	FName ShieldUpperArmBone = TEXT("upperarm_l");

	UPROPERTY(EditDefaultsOnly, Category = "Presentation|Shield")
	FName ShieldForearmBone = TEXT("lowerarm_l");

	UPROPERTY(EditDefaultsOnly, Category = "Presentation|Shield")
	FName ShieldPushSpineBone = TEXT("spine_01");

	UPROPERTY(EditDefaultsOnly, Category = "Presentation|Shield", meta = (ClampMin = "0", ClampMax = "20", Units = "deg"))
	float ShieldPushLeanDegrees = 8.0f;

	/** Upper-body follow-through in actor space at full shield thrust. */
	UPROPERTY(EditDefaultsOnly, Category = "Presentation|Shield", meta = (ClampMin = "0", Units = "cm"))
	float ShieldPushTorsoReach = 15.0f;

	UPROPERTY(EditDefaultsOnly, Category = "Presentation|Shield", meta = (ClampMin = "0", ClampMax = "20", Units = "deg"))
	float ShieldPushDrawbackDegrees = 15.0f;

	UPROPERTY(EditDefaultsOnly, Category = "Presentation")
	TObjectPtr<UAnimMontage> GuardStartMontage;

	UPROPERTY(EditDefaultsOnly, Category = "Presentation")
	TObjectPtr<UAnimMontage> GuardImpactMontage;

	UPROPERTY(EditDefaultsOnly, Category = "Presentation")
	TObjectPtr<UAnimMontage> GuardBreakMontage;

	UPROPERTY(EditDefaultsOnly, Category = "Presentation")
	TObjectPtr<UAnimMontage> GuardRecoveryMontage;

	UPROPERTY(EditDefaultsOnly, Category = "Presentation|Shield", meta = (ClampMin = "0", ClampMax = "1"))
	float ShieldDropTimeFraction = 0.35f;

	UPROPERTY(EditDefaultsOnly, Category = "Presentation|Shield", meta = (ClampMin = "0", ClampMax = "1"))
	float ShieldPickupTimeFraction = 0.5f;

	UPROPERTY(EditDefaultsOnly, Category = "Presentation|Shield", meta = (ClampMin = "0", Units = "s"))
	float ShieldPickupContactLeadTime = 0.04f;

	UPROPERTY(EditDefaultsOnly, Category = "Presentation|Shield", meta = (ClampMin = "0", Units = "cm"))
	float ShieldPickupTorsoReach = 24.0f;

	UPROPERTY(EditDefaultsOnly, Category = "Presentation|Shield", meta = (ClampMin = "0", Units = "s"))
	float ShieldFallDuration = 0.28f;

	// Ground projection of the left-hand IK goal relative to the capsule. Zero uses the release position.
	UPROPERTY(EditDefaultsOnly, Category = "Presentation|Shield", meta = (Units = "cm"))
	FVector2D ShieldPickupGripOffset = FVector2D::ZeroVector;

	UPROPERTY(EditDefaultsOnly, Category = "Presentation")
	TObjectPtr<UNiagaraSystem> BlockImpactVFX;

	UPROPERTY(EditDefaultsOnly, Category = "Presentation", meta = (ClampMin = "0.01", Units = "s"))
	float BlockImpactVFXLifetime = 0.35f;

	UPROPERTY(EditDefaultsOnly, Category = "Presentation")
	FGameplayTag GuardBlockCue;

	UPROPERTY(EditDefaultsOnly, Category = "Presentation")
	FGameplayTag GuardBreakCue;

	UPROPERTY(EditDefaultsOnly, Category = "Presentation|Audio", meta = (ClampMin = "0", ClampMax = "1"))
	float WeakBlockSoundDurabilityFraction = 0.30f;

	UPROPERTY(EditDefaultsOnly, Category = "Presentation|Audio", meta = (ClampMin = "0", Units = "s"))
	float GuardBlockSoundInterval = 0.10f;
};

USTRUCT()
struct FASZombieRiotShieldPush
{
	GENERATED_BODY()

	UPROPERTY()
	double StartTime = 0.0;

	UPROPERTY()
	float WindupTime = 0.0f;

	UPROPERTY()
	float RecoveryTime = 0.0f;

	UPROPERTY()
	float Reach = 0.0f;

	UPROPERTY()
	float ThrustTime = 0.0f;

	UPROPERTY()
	bool bActive = false;
};

USTRUCT()
struct FASZombieRiotShieldDrop
{
	GENERATED_BODY()

	UPROPERTY()
	FTransform Release = FTransform::Identity;

	UPROPERTY()
	FTransform Ground = FTransform::Identity;

	UPROPERTY()
	FVector PickupTorsoOffset = FVector::ZeroVector;

	UPROPERTY()
	double ReleasedAt = 0.0;

	UPROPERTY()
	double PickupStartedAt = 0.0;

	UPROPERTY()
	double PickupAt = 0.0;

	UPROPERTY()
	double RecoveryEndsAt = 0.0;

	UPROPERTY()
	bool bDropped = false;
};

UCLASS(Blueprintable)
class APOCALYPSESURVIVAL_API AASZombieRiotCharacter : public AASZombieEliteCharacter
{
	GENERATED_BODY()

public:
	AASZombieRiotCharacter();

	virtual float ModifyIncomingDamage(float Damage, const FGameplayEffectSpec& Spec) override;
	virtual bool UsesIncomingImpactTags() const override { return true; }
	virtual UPrimitiveComponent* GetFogPresentationAttachment() const override;
	virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;

	void BeginShieldPush(float WindupTime, float RecoveryTime, float Reach, float ThrustTime);
	void EndShieldPush();
	bool GetShieldFrontGeometry(FVector& OutFrontCenter, float& OutHalfWidth) const;
	float GetShieldBashTurnRate() const { return GetLocomotionTurnRateDegreesPerSecond(); }
	bool CanStartShieldBash(float Separation, float Radius) const;
	void RecordShieldBashStart();
	void LogShieldBashSpacingDeferred(float Separation);

	UFUNCTION(BlueprintPure, Category = "Enemy|Guard")
	float GetGuardDurability() const { return GuardDurability; }

	UFUNCTION(BlueprintPure, Category = "Enemy|Guard")
	bool IsGuardBroken() const;

	UFUNCTION(BlueprintPure, Category = "Enemy|Guard")
	bool IsShieldDropped() const { return ShieldDrop.bDropped; }

protected:
	virtual void OnConstruction(const FTransform& Transform) override;
	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type Reason) override;
	virtual void Tick(float DeltaSeconds) override;
	virtual void HandleDeath() override;
	virtual void ApplyPostEvaluatePose(USkeletalMeshComponent& SkeletalComponent) override;
	virtual float GetLocomotionTurnRateDegreesPerSecond() const override { return GuardConfig.TurnRateDegreesPerSecond; }
	virtual float GetMoveFacingToleranceDegrees() const override { return GuardConfig.MoveFacingToleranceDegrees; }
	virtual float GetLocomotionPlaybackScale() const override { return GuardConfig.GaitPlaybackScale; }
	virtual bool UsesLocomotionFootPlant() const override { return true; }

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Enemy|Guard")
	TObjectPtr<UStaticMeshComponent> ShieldMesh;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Enemy|Guard")
	TObjectPtr<USceneComponent> ShieldGrip;

	UPROPERTY(EditDefaultsOnly, Category = "Enemy|Guard")
	FASZombieRiotGuardConfig GuardConfig;

private:
	void ApplyShieldConfig();
	void PresentShieldPose();
	void UpdateShieldHandle();
	void ShowShield();
	void ApplyDroppedShieldPose();
	bool FindShieldGroundTransform(const FTransform& Release, FTransform& OutGround) const;
	void DropShield();
	void PickUpShield();
	void BeginGuardRecovery();
	bool PlayGuardMontage(UAnimMontage* Montage, float PlayRate);
	double GetShieldWorldTime() const;
	float GetShieldPushPoseAlpha() const;
	float GetShieldHandWeight(const UAnimInstance& Anim) const;
	void RecoverGuardDurability(double Now);
	void BreakGuard();
	void FinishGuardBreak();
	void SendGuardCue(FGameplayTag Tag, const FVector& Location, bool bSendAudio = true);
	bool IsFrontalHit(const FGameplayEffectSpec& Spec) const;
	bool IsEnhancedGuardHit(const FGameplayEffectSpec& Spec) const;

	UFUNCTION(NetMulticast, Unreliable)
	void MulticastPlayBlockImpact(FVector_NetQuantize Location);

	UFUNCTION()
	void OnRep_ShieldDrop();

	UPROPERTY(Replicated)
	float GuardDurability = 0.0f;

	UPROPERTY(Replicated)
	FASZombieRiotShieldPush ShieldPush;

	UPROPERTY(ReplicatedUsing = OnRep_ShieldDrop)
	FASZombieRiotShieldDrop ShieldDrop;

	UPROPERTY(VisibleAnywhere, Category = "Enemy|Guard")
	TObjectPtr<UStaticMeshComponent> ShieldHandleBar;

	UPROPERTY(VisibleAnywhere, Category = "Enemy|Guard")
	TObjectPtr<UStaticMeshComponent> ShieldHandleUpperMount;

	UPROPERTY(VisibleAnywhere, Category = "Enemy|Guard")
	TObjectPtr<UStaticMeshComponent> ShieldHandleLowerMount;

	FTimerHandle GuardBreakTimer;
	FTimerHandle ShieldActionTimer;
	FDelegateHandle ShieldPoseHandle;
	FTransform PendingShieldToActor = FTransform::Identity;
	FVector GuardGripInShield = FVector::ZeroVector;
	FQuat GuardGripRotationInShield = FQuat::Identity;
	TArray<TPair<int32, FTransform>> GuardFingerGripPose;
	FVector PendingPickupTorsoOffset = FVector::ZeroVector;
	FVector ShieldFitScale = FVector::OneVector;
	FVector HandlePalmOffsetFromGrip = FVector::ZeroVector;
	FVector HandlePlateScale = FVector::ZeroVector;
	double NextGuardRecoveryTime = 0.0;
	double NextGuardBlockSoundTime = 0.0;
	double LastShieldBashStartTime = 0.0;
	double NextShieldBashSpacingLogTime = 0.0;
	float GuardRecoveryDuration = 0.0f;
	uint8 PreBreakMovementMode = 0;
	uint8 PreBreakCustomMovementMode = 0;
	bool bHasGuardGrip = false;
	bool bHasShieldHandle = false;
	bool bShieldPoseReady = false;
	bool bShieldFogRefreshPending = true;
	bool bRevealBodyAfterShieldPose = false;
};
