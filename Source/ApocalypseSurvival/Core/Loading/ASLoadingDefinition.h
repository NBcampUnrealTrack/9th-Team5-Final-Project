#pragma once

#include "CoreMinimal.h"
#include "Engine/DataAsset.h"
#include "ASLoadingDefinition.generated.h"

USTRUCT(BlueprintType)
struct FASLoadingBoardingCamera
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Exposure")
	float ExposureBias = 4.5f;
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Exposure")
	float BloomThreshold = 1.25f;
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Exposure")
	float BloomIntensity = 0.4f;
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Framing")
	float VignetteIntensity = 0.46f;
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Color")
	FVector4 Saturation = FVector4(1.0, 1.0, 1.0, 0.86);
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Color")
	FVector4 Contrast = FVector4(1.0, 1.0, 1.0, 1.10);
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Color")
	FVector4 ShadowGain = FVector4(0.86, 0.98, 1.15, 1.0);
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Color")
	FVector4 MidtoneGamma = FVector4(1.05, 1.04, 1.02, 1.0);
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Color")
	FVector4 HighlightGain = FVector4(1.07, 1.025, 0.94, 1.0);
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Motion", meta = (ClampMin = "0"))
	float MotionBlurMax = 1.65f;
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Motion", meta = (ClampMin = "0"))
	int32 MotionBlurTargetFPS = 60;
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Motion", meta = (ClampMin = "0"))
	float IdleBlur = 0.08f;
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Motion", meta = (ClampMin = "0"))
	float MovingBlur = 0.38f;
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Framing", meta = (ClampMin = "5", ClampMax = "170"))
	float BoardingFov = 72.f;
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Framing", meta = (ClampMin = "5", ClampMax = "170"))
	float DepartureFov = 61.f;
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Focus", meta = (ClampMin = "0.1"))
	float SoloFStop = 2.3f;
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Focus", meta = (ClampMin = "0.1"))
	float PartyFStop = 3.2f;
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Focus", meta = (ClampMin = "0.1"))
	float DepartureFStop = 4.f;
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Focus", meta = (ClampMin = "0.1"))
	float SensorWidth = 36.f;
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Focus")
	float PartyFocusLead = 95.f;
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Focus")
	float CastFocusHeight = 130.f;
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Focus")
	float CabinFocusHeight = 100.f;
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Focus", meta = (ClampMin = "0.0"))
	float MinimumFocusDistance = 100.f;
};

/** Map references remain soft; selecting this definition does not load either world. */
UCLASS(BlueprintType)
class APOCALYPSESURVIVAL_API UASLoadingDefinition : public UDataAsset
{
	GENERATED_BODY()
public:
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Maps")
	TSoftObjectPtr<UWorld> LoadingMap;
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Maps")
	TSoftObjectPtr<UWorld> DefaultGameMap;
	/** Seconds after the main menu opens before reading ahead the private lobby map. Negative disables it. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Loading", meta=(Units="s"))
	float FrontendReadAheadDelaySeconds = 1.f;
	/** Maximum time from private lobby arrival to gate the ready and start buttons on skill preload. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Loading", meta=(ClampMin="0.0", Units="s"))
	float LobbyPreparationMaxWaitSeconds = 90.f;
	/** Interval between retries of failed preloads. Retain the serialized property name for existing data assets. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Loading", meta=(DisplayName="Preload Retry Interval", ClampMin="1", Units="s"))
	float TimeoutSeconds = 120.f;
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Loading", meta=(ClampMin="0.0", Units="s"))
	float ReadyQuietSeconds = 0.2f;
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Loading", meta=(ClampMin="0.0", Units="s"))
	float MinimumPreparationSeconds = 0.5f;
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Loading", meta=(ClampMin="0.0", Units="s"))
	float MatchPawnWaitSeconds = 3.f;
	/** Maximum wait for async texture and mesh compilation before closing the match loading screen (editor only). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Loading", meta=(ClampMin="0.0", Units="s"))
	float MatchAssetCompileWaitSeconds = 30.f;
	/** Maximum wait after arriving in the personal lobby for character visuals before closing the loading screen. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Loading", meta=(ClampMin="0.0", Units="s"))
	float PersonalLobbyMaxWaitSeconds = 10.f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Boarding")
	bool bEnableBoardingCutscene = false;
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Boarding")
	FASLoadingBoardingCamera BoardingCamera;
};
