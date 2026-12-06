#pragma once

#include "Characters/Enemy/ZombieElite/ASZombieEliteCharacter.h"
#include "ASZombieBruteCharacter.generated.h"

class AASPlayerCharacter;
class UAnimMontage;
class UNiagaraSystem;
class USkeletalMeshComponent;

USTRUCT(BlueprintType)
struct FASZombieBruteGripConfig
{
	GENERATED_BODY()

	UPROPERTY(EditDefaultsOnly, Category = "Grab")
	FName ArmUpper = TEXT("upperarm_r");

	UPROPERTY(EditDefaultsOnly, Category = "Grab")
	FName ArmLower = TEXT("lowerarm_r");

	UPROPERTY(EditDefaultsOnly, Category = "Grab")
	FName Wrist = TEXT("hand_r");

	UPROPERTY(EditDefaultsOnly, Category = "Grab")
	FName Palm = TEXT("middle_01_r");

	UPROPERTY(EditDefaultsOnly, Category = "Grab")
	FName IndexFinger = TEXT("index_01_r");

	UPROPERTY(EditDefaultsOnly, Category = "Grab")
	FName Pinky = TEXT("pinky_01_r");

	UPROPERTY(EditDefaultsOnly, Category = "Grab")
	FName VictimVisualTag = TEXT("EquipmentAttach");

	UPROPERTY(EditDefaultsOnly, Category = "Grab")
	FName VictimChest = TEXT("spine_05");

	UPROPERTY(EditDefaultsOnly, Category = "Grab")
	FName VictimNeck = TEXT("neck_01");

	UPROPERTY(EditDefaultsOnly, Category = "Grab", meta = (ClampMin = "0", ClampMax = "1"))
	float ContactHeightAlpha = 0.20f;

	UPROPERTY(EditDefaultsOnly, Category = "Grab", meta = (Units = "cm"))
	float ChestSurfaceDepth = 13.0f;

	UPROPERTY(EditDefaultsOnly, Category = "Grab|Slam")
	FName SlamTorsoLeanPivot = TEXT("spine_01");

	UPROPERTY(EditDefaultsOnly, Category = "Grab|Slam", meta = (ClampMin = "0", ClampMax = "45", Units = "deg"))
	float MaximumSlamTorsoLeanAngle = 25.0f;

	UPROPERTY(EditDefaultsOnly, Category = "Grab|Slam", meta = (ClampMin = "1.0"))
	float MaximumSlamArmStretchScale = 1.12f;

	/** Use a longer hand release when the montage's blend out is too short for the contact pose. */
	UPROPERTY(EditDefaultsOnly, Category = "Grab", meta = (ClampMin = "0", Units = "s"))
	float MinimumSlamReleaseBlendTime = 0.15f;
};

UCLASS(Blueprintable)
class APOCALYPSESURVIVAL_API AASZombieBruteCharacter : public AASZombieEliteCharacter
{
	GENERATED_BODY()

public:
	virtual float ModifyIncomingDamage(float Damage, const FGameplayEffectSpec& Spec) override;
	virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;

	void ApplyChargeStun(float Duration, float DamageMultiplier, UAnimMontage* Montage);
	void SetGrabContactTarget(AASPlayerCharacter* Victim);
	void BeginGrabSlamHandRelease(AASPlayerCharacter& Victim, const UAnimMontage* Montage);
	float GetGrabSlamTorsoDepth() const { return GrabGripConfig.ChestSurfaceDepth; }
	void PlayGrabSlamImpact(const FVector& Location);
	void PlaySlamShake(const FVector& Location);
	void PlayWallCrashShake(const FVector& Location);

protected:
	virtual void EndPlay(const EEndPlayReason::Type Reason) override;
	virtual void ApplyPostEvaluatePose(USkeletalMeshComponent& SkeletalComponent) override;
	virtual void MulticastPlayMonsterAudioCue_Implementation(FGameplayTag Tag, EASMonsterAudioCueKind Kind,
		FVector_NetQuantize Location, float Magnitude, int32 Index) override;

	UPROPERTY(EditDefaultsOnly, Category = "Enemy|Presentation")
	FASZombieBruteGripConfig GrabGripConfig;

	UPROPERTY(EditDefaultsOnly, Category = "Enemy|Presentation")
	TObjectPtr<UNiagaraSystem> GrabSlamDust;

	UPROPERTY(EditDefaultsOnly, Category = "Enemy|Presentation", meta = (ClampMin = "0"))
	float GrabSlamDustScale = 1.0f;

private:
	struct FGrabArmPose
	{
		FQuat TorsoLean;
		FTransform UpperInParent;
		FTransform LowerInUpper;
		FTransform WristInLower;
	};

	struct FGrabSlamHandRelease
	{
		double ServerStartTime;
		float Duration;
	};

	UFUNCTION()
	void OnRep_GrabContactTarget();

	UFUNCTION(NetMulticast, Reliable)
	void MulticastBeginGrabSlamHandRelease(AASPlayerCharacter* Victim, double ServerStartTime, float Duration);

	void SetGrabPoseTickPrerequisite(USkeletalMeshComponent* VictimMesh);

	UPROPERTY(ReplicatedUsing = OnRep_GrabContactTarget)
	TObjectPtr<AASPlayerCharacter> GrabContactTarget;

	TWeakObjectPtr<USkeletalMeshComponent> GrabPoseTickPrerequisite;
	TWeakObjectPtr<const AASPlayerCharacter> LastGrabPoseVictim;
	TOptional<FGrabArmPose> LastGrabArmPose;
	TOptional<FGrabSlamHandRelease> GrabSlamHandRelease;

	double VulnerableUntil = 0.0;
	float VulnerabilityDamageMultiplier = 1.0f;
};
