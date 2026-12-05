#pragma once

#include "Core/Framework/ASGameMode.h"
#include "ASMassZombieNetworkTestGameMode.generated.h"

/** Functional-test game mode that accepts direct test clients on the configured test map. */
UCLASS(NotBlueprintable)
class AASMassZombieNetworkTestGameMode : public AASGameMode
{
	GENERATED_BODY()

public:
	virtual void InitGame(const FString& MapName, const FString& Options, FString& ErrorMessage) override;
	virtual void StartPlay() override;
	virtual void RestartPlayer(AController* NewPlayer) override;
	virtual void PreLogin(const FString& Options, const FString& Address, const FUniqueNetIdRepl& UniqueId,
		FString& ErrorMessage) override;

private:
	bool bAcceptTestClients = false;
};
