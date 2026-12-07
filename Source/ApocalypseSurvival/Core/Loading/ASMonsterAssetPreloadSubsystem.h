#pragma once

#include "Delegates/Delegate.h"
#include "Subsystems/WorldSubsystem.h"
#include "ASMonsterAssetPreloadSubsystem.generated.h"

class FASMonsterPreloadRequest;

/** Retains monster assets and prepares their presentation for the lifetime of a playable world. */
UCLASS()
class APOCALYPSESURVIVAL_API UASMonsterAssetPreloadSubsystem : public UTickableWorldSubsystem
{
	GENERATED_BODY()

public:
	DECLARE_MULTICAST_DELEGATE(FOnInitialPreloadFinished);
	FOnInitialPreloadFinished OnInitialPreloadFinished;
	bool IsPreparingInitialAssets() const;

protected:
	virtual bool ShouldCreateSubsystem(UObject* Outer) const override;
	virtual void OnWorldBeginPlay(UWorld& World) override;
	virtual void Tick(float DeltaTime) override;
	virtual bool IsTickable() const override { return Super::IsTickable() && IsPreparingInitialAssets(); }
	virtual bool IsTickableWhenPaused() const override { return true; }
	virtual TStatId GetStatId() const override;
	virtual void Deinitialize() override;

private:
	TSharedPtr<FASMonsterPreloadRequest> FindPreparedRequest() const;
	void NotifyInitialPreloadFinished(const FString& FailedAsset);

	TSharedPtr<FASMonsterPreloadRequest> Request;
};
