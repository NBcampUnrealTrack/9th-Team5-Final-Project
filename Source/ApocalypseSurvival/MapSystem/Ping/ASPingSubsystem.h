#pragma once

#include "CoreMinimal.h"
#include "Engine/TimerHandle.h"
#include "MapSystem/Ping/ASPingTypes.h"
#include "Subsystems/WorldSubsystem.h"
#include "UObject/ObjectKey.h"
#include "ASPingSubsystem.generated.h"

class AActor;
class AASPingRelay;
class AController;
class AGameModeBase;
class APlayerController;
class UASMapStateComponent;

DECLARE_MULTICAST_DELEGATE_OneParam(FOnPingAdded, const FASPingState&);

/** 월드별 핑 전송과 표시 API. 공유 핑 목록은 맵 상태 컴포넌트가 보관한다. */
UCLASS(BlueprintType)
class APOCALYPSESURVIVAL_API UASPingSubsystem : public UWorldSubsystem
{
	GENERATED_BODY()

public:
	static UASPingSubsystem* Get(const UObject* WorldContext);

	/** 로컬 플레이어의 요청 전달 여부. 핑 생성 여부는 서버가 결정한다. */
	UFUNCTION(BlueprintCallable, Category = "AS|Ping")
	bool RequestPing(EASPingType Type, const FVector& WorldLocation);

	UFUNCTION(BlueprintPure, Category = "AS|Ping")
	TArray<FASPingState> GetActivePings() const;

	static float GetPingAge(const UObject* WorldContext, const FASPingState& Ping);
	static FLinearColor GetTypeColor(EASPingType Type);
	static FText GetTypeLabel(EASPingType Type);
	static FLinearColor GetPlayerColor(const APlayerState* PlayerState);

	FOnPingAdded OnPingAdded;

protected:
	virtual bool DoesSupportWorldType(const EWorldType::Type WorldType) const override;
	virtual void OnWorldBeginPlay(UWorld& InWorld) override;
	virtual void Deinitialize() override;

private:
	friend class AASPingRelay;
	friend class UASPingInputSubsystem;
	friend class UASMapStateComponent;

	struct FServerPlayer
	{
		TWeakObjectPtr<AASPingRelay> Relay;
		TArray<double> AcceptedTimes;
	};

	void HandlePostLogin(AGameModeBase* GameMode, APlayerController* Controller);
	void HandleLogout(AGameModeBase* GameMode, AController* Controller);

	UFUNCTION()
	void HandleControllerDestroyed(AActor* Actor);

	void RefreshRelays();
	void SpawnRelay(APlayerController* Controller);
	void RemoveRelay(APlayerController* Controller);
	AASPingRelay* FindLocalRelay(const APlayerController* Controller);

	bool RequestPingForPlayer(APlayerController* Controller, EASPingType Type, const FVector& WorldLocation, bool bTeleport = false);
	void HandleServerRequest(APlayerController* Controller, EASPingType Type, const FVector& Location, bool bTeleport = false);
	void RemoveExpiredPings();
	void ResetServerMatch();

	void BroadcastAddedPings(const TArray<FASPingState>& OldPings, const TArray<FASPingState>& NewPings);

	TMap<TObjectKey<APlayerController>, FServerPlayer> ServerPlayers;
	TWeakObjectPtr<AASPingRelay> LocalRelay;
	FTimerHandle RelayRefreshTimer;
	FTimerHandle ExpiryTimer;
	int32 LastPingId = 0;
};
