#pragma once

#include "CoreMinimal.h"
#include "Engine/GameInstance.h"
#include "GameFramework/OnlineSession.h"
#include "ASGameInstance.generated.h"

class UASLoadingDefinition;

UCLASS()
class APOCALYPSESURVIVAL_API UASGameInstance : public UGameInstance
{
	GENERATED_BODY()
public:
	virtual TSubclassOf<UOnlineSession> GetOnlineSessionClass() override;
	virtual void OnStart() override;

	/** Assign the project's loading definition in the GameInstance Blueprint defaults. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="Loading")
	TObjectPtr<UASLoadingDefinition> LoadingDefinition;
};

UCLASS()
class UASOnlineSession : public UOnlineSession
{
	GENERATED_BODY()

public:
	virtual void HandleDisconnect(UWorld* World, UNetDriver* NetDriver) override;
};
