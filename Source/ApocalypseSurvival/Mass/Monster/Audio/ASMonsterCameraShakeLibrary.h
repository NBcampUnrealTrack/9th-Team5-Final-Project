#pragma once

#include "CoreMinimal.h"
#include "GameplayTagContainer.h"
#include "Kismet/BlueprintFunctionLibrary.h"
#include "ASMonsterCameraShakeLibrary.generated.h"

class AActor;
enum class EASMonsterAudioCueKind : uint8;
struct FASMonsterCameraShakeEntry;

namespace ASMonsterCameraShake
{
	bool IsStartCue(FGameplayTag Tag, EASMonsterAudioCueKind Kind);
	bool PassesIndexFilter(const FASMonsterCameraShakeEntry& Entry, int32 Index);
	float CalculateIndexScale(const FASMonsterCameraShakeEntry& Entry, int32 Index);
	float CalculateFalloff(const FASMonsterCameraShakeEntry& Entry, const FVector& Reference, const FVector& Location,
		double& OutDistance);
	bool CanPlayForInterval(double Now, double LastPlayedAt, float MinInterval);
	bool CanReplaceShake(float NewScale, float OldScale, double Elapsed, float Duration, float ReplaceRatio);
}

UCLASS()
class APOCALYPSESURVIVAL_API UASMonsterCameraShakeLibrary : public UBlueprintFunctionLibrary
{
	GENERATED_BODY()

public:
	static bool HasActorCameraShake(const AActor* Source, FGameplayTag Tag);
	static void TryPlay(const AActor* Source, FGameplayTag Tag, FVector Location, int32 Index, bool bIsStart);
};
