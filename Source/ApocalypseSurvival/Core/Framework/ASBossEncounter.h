#pragma once

#include "CoreMinimal.h"
#include "Core/Combat/ASStatusEffectStack.h"
#include "GameFramework/Actor.h"
#include "ASBossEncounter.generated.h"

class AASMonsterCharacter;
class AASPlayerController;
class APlayerState;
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

	static float GetHealthFill(float Elapsed);
	static float GetCameraBlend(float Elapsed);
	static constexpr float IntroDuration = 4.5f;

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
	void MulticastBeginIntro();
	UFUNCTION(NetMulticast, Reliable)
	void MulticastEndIntro();

	void TryStartLocalIntro();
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
	TWeakObjectPtr<UASUIManagerSubsystem> HealthBarUI;
	TSharedPtr<SWidget> LegacyHealthBar;
	TWeakPtr<SWidget> PreviousKeyboardFocus;
	double PreparationStartTime = 0.0;
	double IntroStartTime = 0.0;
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
