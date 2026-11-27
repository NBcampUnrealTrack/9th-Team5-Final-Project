#pragma once

#include "CoreMinimal.h"
#include "Engine/EngineTypes.h"

class AActor;
class UPrimitiveComponent;
struct FHitResult;

/** 공통 공격 예고선과 빔 예고선이 공유하는 바닥 투영. */
struct APOCALYPSESURVIVAL_API FASMonsterIndicatorGroundProjection
{
	static constexpr ECollisionChannel GroundTraceChannel = ECC_GameTraceChannel3;

	/** 예고선 바닥으로 지정한 컴포넌트, Landscape 및 등록된 기존 바닥 메시를 구분한다. */
	static bool IsTelegraphGround(const UPrimitiveComponent& Surface);

	static bool FindTelegraphGround(const AActor& Source, const FVector& SampleLocation, FHitResult& OutGround,
		float TraceStartHeight = 500.0f, float TraceDepth = 3000.0f);

	/** 기존 게임플레이 착지 탐색에 사용하는 Static/Dynamic 바닥 검사. */
	static bool FindGround(const AActor& Source, const FVector& SampleLocation, FHitResult& OutGround,
		float TraceStartHeight = 500.0f, float TraceDepth = 3000.0f);
};
