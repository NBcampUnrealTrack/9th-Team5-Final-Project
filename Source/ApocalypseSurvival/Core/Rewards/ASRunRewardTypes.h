#pragma once
#include "CoreMinimal.h"
#include "Core/Framework/ASGameTypes.h"
#include "Modules/Data/ASModuleTypes.h"
#include "ASRunRewardTypes.generated.h"

UENUM(BlueprintType)
enum class EASMonsterRewardTier : uint8 { Normal, Elite, Boss };

USTRUCT(BlueprintType)
struct FASRunRewardThreshold
{
	GENERATED_BODY()
	UPROPERTY(EditAnywhere, BlueprintReadWrite, meta=(ClampMin="0")) int64 MinimumScore = 0;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, meta=(ClampMin="0", ClampMax="6")) int32 ModuleCount = 0;
};

/** Sent only after a run ends. Mid-run score is never replicated to the HUD. */
USTRUCT(BlueprintType)
struct FASRunResult
{
	GENERATED_BODY()
	UPROPERTY(BlueprintReadOnly) FGuid RunId;
	UPROPERTY(BlueprintReadOnly) bool bVictory = false;
	UPROPERTY(BlueprintReadOnly) EASRunFailureReason FailureReason = EASRunFailureReason::None;
	UPROPERTY(BlueprintReadOnly) int64 TeamScore = 0;
	UPROPERTY(BlueprintReadOnly) float PlayTimeSeconds = 0.f;
	UPROPERTY(BlueprintReadOnly) TArray<FASModuleInstanceData> Modules;
	UPROPERTY(BlueprintReadOnly) FString RewardError;
};
