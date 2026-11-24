#pragma once

#include "CoreMinimal.h"
#include "GameFramework/SaveGame.h"
#include "Subsystems/LocalPlayerSubsystem.h"
#include "ASEncyclopediaDiscoverySubsystem.generated.h"

class APawn;

UCLASS()
class UASEncyclopediaSaveGame : public USaveGame
{
	GENERATED_BODY()

public:
	static UASEncyclopediaSaveGame* LoadLegacy(const TArray<uint8>& Data);

	UPROPERTY(SaveGame)
	TSet<FSoftObjectPath> EncounteredMonsters;
};

DECLARE_MULTICAST_DELEGATE(FASEncyclopediaDiscoveriesChanged);

UCLASS()
class UASEncyclopediaDiscoverySubsystem : public ULocalPlayerSubsystem
{
	GENERATED_BODY()

public:
	virtual void Initialize(FSubsystemCollectionBase& Collection) override;
	virtual void Deinitialize() override;

	void UpdateEncounters(const APawn& Pawn, float DeltaSeconds);
	const TSet<FSoftObjectPath>& GetEncounteredMonsters() const { return EncounteredMonsters; }

	FASEncyclopediaDiscoveriesChanged OnDiscoveriesChanged;

private:
	void SaveEncounters();

	FString SaveSlotName;
	TSet<FSoftObjectPath> EncounteredMonsters;
	float TimeUntilScan = 0.0f;
	float TimeUntilSave = 0.0f;
	bool bSaveDirty = false;
	bool bCanSave = true;
};
