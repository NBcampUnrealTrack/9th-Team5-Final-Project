#pragma once

#include "CoreMinimal.h"
#include "Engine/NetSerialization.h"
#include "GameFramework/Actor.h"
#include "MapSystem/Ping/ASPingTypes.h"
#include "ASPingRelay.generated.h"

/** 소유 플레이어의 핑 요청을 서버에 전달하는 액터. */
UCLASS()
class APOCALYPSESURVIVAL_API AASPingRelay : public AActor
{
	GENERATED_BODY()

public:
	AASPingRelay();

	UFUNCTION(Server, Unreliable)
	void ServerRequestPing(EASPingType Type, FVector_NetQuantize Location);
};
