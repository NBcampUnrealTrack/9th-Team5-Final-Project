#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "ASLoadingBoardingScene.generated.h"

class UAnimSequence;
class UASCharacterDefinition;
class UAudioComponent;
class UCameraComponent;
class USkeletalMeshComponent;
class USoundBase;
class UStaticMeshComponent;
struct FStreamableHandle;
struct FASLoadingBoardingCamera;

/** Local loading-level set. Place one in the loading map to override the helicopter, shot, or boarding path. */
UCLASS(Blueprintable)
class APOCALYPSESURVIVAL_API AASLoadingBoardingScene : public AActor
{
	GENERATED_BODY()

public:
	AASLoadingBoardingScene();
	virtual void OnConstruction(const FTransform& Transform) override;
	bool PrepareParty(const TArray<TObjectPtr<const UASCharacterDefinition>>& Party);
	bool ArePartyAssetsReady() const;
	bool BuildParty();
	bool UpdateBoarding(double Elapsed);

protected:
	virtual void EndPlay(EEndPlayReason::Type EndPlayReason) override;

private:
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category="Boarding", meta=(AllowPrivateAccess="true"))
	TObjectPtr<UCameraComponent> Camera;

	/** Static fallback for a scene without an animated helicopter. */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category="Boarding", meta=(AllowPrivateAccess="true"))
	TObjectPtr<UStaticMeshComponent> Helicopter;

	/** Set a skeletal mesh and its Animation asset on this component to use an animated aircraft. */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category="Boarding", meta=(AllowPrivateAccess="true"))
	TObjectPtr<USkeletalMeshComponent> AnimatedHelicopter;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category="Boarding", meta=(AllowPrivateAccess="true"))
	TObjectPtr<USceneComponent> AircraftRoot;
	UPROPERTY() TObjectPtr<UStaticMeshComponent> MainRotor;
	UPROPERTY() TObjectPtr<UStaticMeshComponent> HangarFloor;
	UPROPERTY() TObjectPtr<UStaticMeshComponent> SkyDome;

	UPROPERTY(EditAnywhere, Category="Boarding|Path", meta=(MakeEditWidget=true))
	FVector FormationCenter = FVector(0, 445, 0);

	UPROPERTY(EditAnywhere, Category="Boarding|Path", meta=(ClampMin="0", Units="cm"))
	float FormationSpacing = 110.f;

	/** Stagger the members along the approach so they stay visible in the shoulder shot. */
	UPROPERTY(EditAnywhere, Category="Boarding|Path", meta=(ClampMin="0", Units="cm"))
	float FormationDepthSpacing = 80.f;

	UPROPERTY(EditAnywhere, Category="Boarding|Path", meta=(MakeEditWidget=true))
	FVector RampStart = FVector(34, 232, 0);

	/** Distance before the ramp where the party disappears during the skyward shot. */
	UPROPERTY(EditAnywhere, Category="Boarding|Path", meta=(ClampMin="0", Units="cm"))
	float GroupStopBeforeRamp = 60.f;

	UPROPERTY(EditAnywhere, Category="Boarding|Path", meta=(MakeEditWidget=true))
	FVector Doorway = FVector(34, 103, 36);

	UPROPERTY(EditAnywhere, Category="Boarding|Path", meta=(MakeEditWidget=true))
	FVector Cabin = FVector(34, 0, 36);

	UPROPERTY(EditAnywhere, Category="Boarding|Camera", meta=(MakeEditWidget=true))
	FVector SkyCameraPosition = FVector(85, 745, 315);

	UPROPERTY(EditAnywhere, Category="Boarding|Camera", meta=(MakeEditWidget=true))
	FVector SkyLookAt = FVector(90, -80, 565);

	UPROPERTY(EditAnywhere, Category="Boarding|Departure", meta=(MakeEditWidget=true))
	FVector DepartureOffset = FVector(1750, -1550, 800);

	UPROPERTY(EditAnywhere, Category="Boarding|Animation")
	TSoftObjectPtr<UAnimSequence> IdleAnimation;

	UPROPERTY(EditAnywhere, Category="Boarding|Animation")
	TSoftObjectPtr<UAnimSequence> WalkAnimation;

	UPROPERTY(EditAnywhere, Category="Boarding|Audio")
	TSoftObjectPtr<USoundBase> RotorLoop;

	UPROPERTY(EditAnywhere, Category="Boarding|Audio", meta=(ClampMin="0", ClampMax="1"))
	float RotorVolume = .18f;

	UPROPERTY() TObjectPtr<UAudioComponent> RotorAudio;
	UPROPERTY() TArray<TObjectPtr<UStaticMeshComponent>> BlockoutParts;
	UPROPERTY() TArray<TObjectPtr<const UASCharacterDefinition>> Characters;
	UPROPERTY() TArray<TObjectPtr<USkeletalMeshComponent>> CastMeshes;
	TArray<bool> CastWalking;
	TSharedPtr<FStreamableHandle> PartyAssetHandle;
	TSharedPtr<FStreamableHandle> RotorAudioHandle;

	void UpdateAircraftVisibility();
	const FASLoadingBoardingCamera& GetCameraTuning() const;
	void ApplyCameraTuning();
	void UpdateRotorAudio(double SecondsRemaining);
	bool UpdateCameraAndAircraft(double Elapsed, const FVector& FollowPosition, double LastWalkStart);
};
