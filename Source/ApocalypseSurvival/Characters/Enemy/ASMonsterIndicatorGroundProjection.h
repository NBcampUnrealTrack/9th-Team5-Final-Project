#pragma once

#include "CoreMinimal.h"

class AActor;
class UDecalComponent;
struct FHitResult;

/** 공통 공격 예고선과 빔 예고선이 공유하는 얕은 바닥 데칼 투영. */
struct APOCALYPSESURVIVAL_API FASMonsterIndicatorGroundProjection
{
	/** 실제 바닥만 반환한다. Static/Dynamic 바닥을 포함하고 Pawn/트리거는 제외한다. */
	static bool FindGround(const AActor& Source, const FVector& SampleLocation, FHitResult& OutGround,
		float TraceStartHeight = 500.0f, float TraceDepth = 3000.0f);

	static bool PositionDecal(AActor& Indicator, UDecalComponent& Decal, const FVector& SampleLocation, FHitResult& OutGround,
		float ProjectionDepth = 8.0f, float TraceStartHeight = 500.0f,
		float TraceDepth = 3000.0f, float SurfaceAllowance = 2.0f);
};
