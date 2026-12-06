#pragma once

#include "Subsystems/WorldSubsystem.h"
#include "ASMonsterAssetPreloadSubsystem.generated.h"

class FASMonsterPreloadRequest;
class UASMapDefinition;

/** Owns the zone-monster asset references for the lifetime of a playable world. */
UCLASS()
class APOCALYPSESURVIVAL_API UASMonsterAssetPreloadSubsystem : public UWorldSubsystem
{
	GENERATED_BODY()

public:
	bool StartForDefinition(const UASMapDefinition& Definition);
	void FinishInitialPreload();

protected:
	virtual bool ShouldCreateSubsystem(UObject* Outer) const override;
	virtual void OnWorldBeginPlay(UWorld& World) override;
	virtual void Deinitialize() override;

private:
	void TryStartFromWorld();

	TSharedPtr<FASMonsterPreloadRequest> Request;
	bool bFinishedInitialPreload = false;
};
