#pragma once

#include "CoreMinimal.h"
#include "NavigationSystemTypes.h"

class ACharacter;
class AController;

DECLARE_LOG_CATEGORY_EXTERN(LogASClickMove, Log, All);

/**
 * 클릭 이동의 "어디로 갈지"를 정한다. (롤·스타크래프트 방식)
 *
 *  1. 클릭 지점이 내비메시 위면 그 지점으로 간다.
 *  2. 걸을 수 없는 곳(벽, 바위, 건물 안쪽)이면 클릭 지점에서 가장 가까운 내비메시 지점으로 바꾼다.
 *  3. 그 지점까지 길이 없으면(벽 너머, 막힌 구역) 갈 수 있는 곳 중 클릭에 가장 가까운 지점까지 간다.
 *     3번은 Recast 의 부분 경로가 그대로 해 준다. 경로의 끝이 곧 목적지다.
 *
 * 경로는 고정 지형(내비메시)만 본다. 몬스터는 여기서 보지 않는다.
 * 몬스터는 이동 중에 UASClickMovePathFollowingComponent 가 피한다.
 *
 * 우리 게임은 층이 하나뿐(모든 이동은 같은 높이의 바닥)이라, 투영의 수직 범위를 좁게 둔다.
 */
namespace ASClickMove
{
	struct FGoal
	{
		/** 실제로 걸어갈 최종 지점(내비메시 위). */
		FVector Location = FVector::ZeroVector;
		/** 현재 발 위치에서 Location 까지의 경로. */
		FNavPathSharedPtr Path;
		/** 클릭 지점을 그대로 쓰지 못하고 보정했으면 true (2·3번). */
		bool bAdjusted = false;
	};

	/**
	 * Click 을 실제 목적지와 경로로 바꾼다.
	 * 내비게이션이 없거나 근처에 걸을 수 있는 곳이 전혀 없으면 false.
	 */
	bool ResolveGoal(const ACharacter& Character, const AController& Querier, const FVector& Click, FGoal& OutGoal);
}
