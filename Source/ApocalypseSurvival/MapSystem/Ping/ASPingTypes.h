#pragma once

#include "CoreMinimal.h"
#include "ASPingTypes.generated.h"

class APlayerState;

UENUM(BlueprintType)
enum class EASPingType : uint8
{
	Default,
	Danger,
	OnMyWay,
	Help,
	Enemy
};

namespace ASPing
{
	constexpr float DurationSeconds = 5.0f;
	constexpr float RateWindowSeconds = 3.0f;
	constexpr int32 MaxPerWindow = 3;
	constexpr int32 MaxActivePerPlayer = 2;
}

USTRUCT(BlueprintType)
struct APOCALYPSESURVIVAL_API FASPingState
{
	GENERATED_BODY()

	/** 월드의 서버가 발급하는 순차 ID. */
	UPROPERTY(BlueprintReadOnly, Category = "AS|Ping")
	int32 PingId = 0;

	UPROPERTY(BlueprintReadOnly, Category = "AS|Ping")
	EASPingType Type = EASPingType::Default;

	UPROPERTY(BlueprintReadOnly, Category = "AS|Ping")
	FVector Location = FVector::ZeroVector;

	UPROPERTY(BlueprintReadOnly, Category = "AS|Ping")
	TObjectPtr<APlayerState> Owner = nullptr;

	/** GameState의 서버 월드 시각. */
	UPROPERTY(BlueprintReadOnly, Category = "AS|Ping")
	double StartServerTime = 0.0;

	bool operator==(const FASPingState& Other) const
	{
		return PingId == Other.PingId && Type == Other.Type && Location == Other.Location
			&& Owner == Other.Owner && StartServerTime == Other.StartServerTime;
	}
};
