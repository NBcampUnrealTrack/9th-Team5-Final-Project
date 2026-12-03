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

	// UHT가 처리하는 선언은 유지하고 호출과 구현은 개발 빌드에서만 활성화한다.
	UFUNCTION(Server, Reliable)
	void ServerRequestPingTeleport(EASPingType Type, FVector_NetQuantize Location);
};
