#pragma once

#include "CoreMinimal.h"
#include "Subsystems/GameInstanceSubsystem.h"
#include "ASPlayerAvatarSubsystem.generated.h"

class APlayerState;
class UTexture2D;

/** Local cached Steam profile pictures. Steam's online subsystem owns initialization and callbacks. */
UCLASS()
class APOCALYPSESURVIVAL_API UASPlayerAvatarSubsystem : public UGameInstanceSubsystem
{
	GENERATED_BODY()
public:
	UTexture2D* GetProfilePicture(const APlayerState* Player);
private:
	UPROPERTY(Transient) TMap<FString, TObjectPtr<UTexture2D>> Pictures;
	TMap<FString, double> RetryAfter;
};
