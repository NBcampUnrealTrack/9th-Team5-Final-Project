#pragma once

#include "CoreMinimal.h"

class AActor;
class APawn;
class UAbilitySystemComponent;
class UWorld;

/** 시야·구역·스폰·지도가 공유하는 어빌리티 시스템 조회 헬퍼. */
namespace ASMapAbilityUtils
{
	/** 플레이어는 보통 PlayerState에 어빌리티 시스템을 두고, 몬스터는 직접 소유한다. */
	APOCALYPSESURVIVAL_API UAbilitySystemComponent* FindAbilitySystemComponent(const AActor* Actor);

	/** 어빌리티 시스템이 있고 사망 태그가 붙어 있을 때만 true. 아직 초기화 전인 액터는 죽지 않은 것으로 본다. */
	APOCALYPSESURVIVAL_API bool HasDeadTag(const AActor* Actor);

	/**
	 * GameState 플레이어 중 생존한 폰을 모은다.
	 * 어빌리티 시스템이 아직 없는 폰은 생존 여부를 알 수 없으므로 넣지 않는다.
	 */
	APOCALYPSESURVIVAL_API void GetLivingPlayerPawns(const UWorld* World, TArray<const APawn*>& OutPawns);
}
