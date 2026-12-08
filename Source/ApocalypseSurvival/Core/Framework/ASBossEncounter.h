#pragma once

#include "CoreMinimal.h"
#include "Core/Combat/ASStatusEffectStack.h"
#include "Core/Settings/ASBossIntroSettings.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "GameFramework/Actor.h"
#include "ASBossEncounter.generated.h"

class AASMonsterCharacter;
class AASPlayerController;
class APlayerState;
class UAnimInstance;
class UAnimMontage;
class UCharacterMovementComponent;
class UParticleSystemComponent;
class USoundBase;
class USkeletalMeshComponent;
class SWidget;
class UASBossHealthBarViewModel;
class UASBossHealthBarWidget;
class UASFogDisplayComponent;
class UASStatusEffectListViewModel;
class UASUIManagerSubsystem;

/** Replicates the boss introduction before pausing, then advances it using real time. */
UCLASS()
class APOCALYPSESURVIVAL_API AASBossEncounter : public AActor
{
	GENERATED_BODY()

public:
	AASBossEncounter();
	void InitializeBoss(AASMonsterCharacter* InBoss);
	void AcknowledgePlayer(AASPlayerController* Player);
	virtual void Tick(float DeltaSeconds) override;
	virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;

	/** Time at which the landing montage must resume playing so that its impact frame lands exactly at touchdown (never negative). */
	static float GetLandingMontageStartTime(float FlightDuration, float ImpactTime, float StartPosition, float PlayRate);
	/** True only while the intro is running: a finished intro (combat, boss death) must never move the boss back to the landing point. */
	static bool ShouldSnapBossToLanding(bool bInIntroStarted, bool bInIntroFinished);
	static float GetHealthFill(float Elapsed);
	static float GetHealthFill(float Elapsed, float IntroDuration);
	static float GetCameraBlend(float Elapsed);
	static float GetCameraBlend(float Elapsed, float IntroDuration);
	static FVector ComputeFlightLocation(const FVector& Landing, const FVector& StartOffset, float Elapsed, float FlightDuration, float ArcHeight);
	static FVector ComputeBossIntroShake(float TimeSinceLanding, float Amplitude, float Frequency, float Duration);

protected:
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;

private:
	friend class FASBossIntroPauseTest;
	friend class FASBossIntroRenderingTest;
	friend class FASBossIntroReplicationRecoveryTest;
	UFUNCTION()
	void OnRep_Boss();
	UFUNCTION()
	void OnRep_IntroState();
	UFUNCTION()
	void OnRep_StatusEffectStacks();
	UFUNCTION(NetMulticast, Reliable)
	void MulticastBeginIntro(const FVector& LandingLocation);
	UFUNCTION(NetMulticast, Reliable)
	void MulticastEndIntro();

	void TryStartLocalIntro();
	void InitializeBossIntroMotion();
	void ResolveHealthBarClass();
	void InitializeHealthBarViewModel();
	void InitializeStatusEffectViewModel();
	void RefreshReplicatedStatusEffectStacks();
	bool EnsureHealthBar();
	void CaptureHealthBarInput();
	void FinishLocalIntro();
	void RemoveHealthBar();
	void BuildLegacyHealthBar();
	void UpdateLocalIntro(float Elapsed);
	void RestoreBossIntroState();
	bool ArePlayersReady() const;

	UPROPERTY(ReplicatedUsing = OnRep_Boss)
	TObjectPtr<AASMonsterCharacter> Boss;
	// Persistent state recovers presentation when the one-shot RPC arrives before local setup.
	UPROPERTY(ReplicatedUsing = OnRep_IntroState)
	uint8 IntroState = 0;
	// The boss ASC uses minimal replication, so observers need a snapshot for the stack counts.
	UPROPERTY(ReplicatedUsing = OnRep_StatusEffectStacks)
	TArray<FASStatusEffectStack> ReplicatedStatusEffectStacks;
	TSet<TWeakObjectPtr<AASPlayerController>> ReadyPlayers;
	TWeakObjectPtr<AASPlayerController> LocalPlayer;
	TWeakObjectPtr<APlayerState> PreviousPauser;
	TWeakObjectPtr<APlayerState> IntroPauser;
	TArray<TWeakObjectPtr<UASFogDisplayComponent>> FogDisplays;
	UPROPERTY(Transient)
	TObjectPtr<UASBossHealthBarViewModel> HealthBarViewModel;
	UPROPERTY(Transient)
	TObjectPtr<UASStatusEffectListViewModel> StatusEffectViewModel;
	UPROPERTY(Transient)
	TSubclassOf<UASBossHealthBarWidget> HealthBarWidgetClass;
	UPROPERTY(Transient)
	TObjectPtr<UASBossHealthBarWidget> HealthBarWidget;
	UPROPERTY(Transient)
	TObjectPtr<USoundBase> IntroRoarSound;
	UPROPERTY(Transient)
	TObjectPtr<USoundBase> IntroLandingSound;
	UPROPERTY(Transient)
	TObjectPtr<UAnimMontage> IntroRoarMontage;
	UPROPERTY(Transient)
	TObjectPtr<UAnimMontage> IntroFlightMontage;
	UPROPERTY(Transient)
	TObjectPtr<UAnimMontage> IntroLandingMontage;
	UPROPERTY(Transient)
	TObjectPtr<UAnimMontage> IntroSheatheMontage;
	TWeakObjectPtr<UASUIManagerSubsystem> HealthBarUI;
	TSharedPtr<SWidget> LegacyHealthBar;
	TWeakPtr<SWidget> PreviousKeyboardFocus;
	double PreparationStartTime = 0.0;
	double IntroStartTime = 0.0;
	double LastIntroTickTime = 0.0;
	UPROPERTY(Replicated)
	FVector IntroLandingLocation = FVector::ZeroVector;
	FVector IntroStartOffset = FVector::ZeroVector;
	FASBossIntroProfile ActiveProfile;
	TWeakObjectPtr<UCharacterMovementComponent> IntroMovement;
	TWeakObjectPtr<USkeletalMeshComponent> IntroMesh;
	TWeakObjectPtr<UAnimInstance> IntroAnimInstance;
	TEnumAsByte<EMovementMode> PreviousMovementMode = MOVE_Walking;
	uint8 PreviousCustomMovementMode = 0;
	FVector PreviousBossVelocity = FVector::ZeroVector;
	bool bMovementStateSaved = false;
	bool bMeshTickPausedSaved = false;
	bool bPreviousMeshTickEvenWhenPaused = false;
	bool bLandingTriggered = false;
	/** Landing effects spawned during the introduction; ticked by hand while the world is paused. */
	TArray<TWeakObjectPtr<UParticleSystemComponent>> IntroEffects;
	bool bBossIntroMotionInitialized = false;
	bool bLandingMontageStarted = false;
	bool bLandingMontagePaused = false;
	bool bLandingMontageSlowed = false;
	bool bSheatheStarted = false;
	bool bRoarStarted = false;
	bool bIntroAnimActive = false;
	bool bRoarSoundPlayed = false;
	bool bIntroStarted = false;
	bool bIntroFinished = false;
	bool bLocalIntroActive = false;
	bool bResolvedHealthBarClass = false;
	bool bHealthBarInputCaptured = false;
	bool bAcknowledged = false;
	bool bDeathReported = false;
	bool bBossWasAlwaysRelevant = false;
	bool bPreviousCameraMoveableWhenPaused = false;
	bool bCameraPauseStateSaved = false;
};
