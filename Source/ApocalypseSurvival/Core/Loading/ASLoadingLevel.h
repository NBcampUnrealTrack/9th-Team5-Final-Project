#pragma once

#include "CoreMinimal.h"
#include "Core/Loading/ASLoadingMember.h"
#include "GameFramework/GameModeBase.h"
#include "GameFramework/GameStateBase.h"
#include "GameFramework/PlayerController.h"
#include "ASLoadingLevel.generated.h"

class AASLoadingBoardingScene;
class UASCharacterDefinition;
class UASLoadingFlowSubsystem;

UCLASS()
class APOCALYPSESURVIVAL_API AASLoadingLevelGameState : public AGameStateBase
{
	GENERATED_BODY()
public:
	virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;
	UPROPERTY(Replicated, BlueprintReadOnly, Category="Loading") FString DestinationMap;
	UPROPERTY(Replicated, BlueprintReadOnly, Category="Loading") FGuid TravelId;
	UPROPERTY(Replicated, BlueprintReadOnly, Category="Loading", meta=(DisplayName="Preload Retry Interval"))
	float PreparationTimeout = 120.f;
	UPROPERTY(Replicated) TArray<TObjectPtr<const UASCharacterDefinition>> BoardingParty;
	UPROPERTY(Replicated) TArray<FASLoadingMember> LoadingParty;
	UPROPERTY(Replicated, BlueprintReadOnly, Category="Loading") bool bPreparationFailed = false;
	UPROPERTY(Replicated, BlueprintReadOnly, Category="Loading") FText FailureMessage;
};

/** Replaces the lobby controller during the real loading world; no playable pawn is spawned here. */
UCLASS()
class APOCALYPSESURVIVAL_API AASLoadingLevelPlayerController : public APlayerController
{
	GENERATED_BODY()
public:
	virtual void PlayerTick(float DeltaTime) override;
protected:
	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;
private:
	FGuid LocalTravelId;
	EASLoadingMemberStage ReportedStage = EASLoadingMemberStage::Entering;
	uint8 ReportedProgress = 0;
	double NextProgressReportAt = 0.0;
	bool bReportedFailure = false;
	UPROPERTY(Transient) TObjectPtr<AASLoadingBoardingScene> BoardingScene;
	double BoardingWaitStartedAt = 0.0;
	double BoardingPlaybackStartedAt = 0.0;
	bool bBoardingFinished = false;
	void TickBoardingPresentation(const AASLoadingLevelGameState& State, UASLoadingFlowSubsystem& Flow);
	void StopBoardingPresentation();
	UFUNCTION(Server, Reliable) void ServerReportPreparation(FGuid TravelId, EASLoadingMemberStage Stage, uint8 Progress, bool bFailed);
	UFUNCTION() void HandlePreparationFailed(FText Error);
};

UCLASS()
class APOCALYPSESURVIVAL_API AASLoadingLevelGameMode : public AGameModeBase
{
	GENERATED_BODY()
public:
	AASLoadingLevelGameMode();
	virtual void PreLogin(const FString& Options, const FString& Address, const FUniqueNetIdRepl& UniqueId, FString& ErrorMessage) override;
	virtual void Logout(AController* Exiting) override;
	void RecordPreparation(AASLoadingLevelPlayerController* Player, FGuid TravelId, EASLoadingMemberStage Stage, uint8 Progress, bool bFailed);
protected:
	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;
private:
	FTimerHandle PreparationTimer;
	TSet<TWeakObjectPtr<AASLoadingLevelPlayerController>> PreparedPlayers;
	int32 ExpectedPlayerCount = 1;
	bool bFinished = false;
	void PollPreparation();
	void AbortPreparation(const FText& Message);
};
