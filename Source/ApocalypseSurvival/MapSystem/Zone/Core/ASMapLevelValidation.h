#pragma once

#include "CoreMinimal.h"

class AASMapZone;

/**
 * 레벨에 배치된 구역 액터 집합을 검사하는 순수 함수.
 * 매니저 액터 없이 자동화 테스트에서 바로 호출할 수 있다.
 */
namespace ASMapLevelValidation
{
	/**
	 * 구역별 검사(ZoneId, 초기 위험도, 영역, 스폰 지점)와 구역 간 검사(ZoneId 중복, 인접 대상)를 수행한다.
	 * 맵 초기화를 막는 문제는 OutErrors에, 막지 않는 문제는 OutWarnings에 추가한다. 오류가 없으면 true.
	 */
	APOCALYPSESURVIVAL_API bool ValidateZones(const TArray<AASMapZone*>& Zones, TArray<FString>& OutErrors, TArray<FString>& OutWarnings);

	/** 양의 면적으로 겹치는 구역 쌍을 순서대로 모은다. ZoneId가 없는 구역은 제외한다. */
	APOCALYPSESURVIVAL_API void FindOverlappingZones(const TArray<AASMapZone*>& Zones, TArray<TPair<const AASMapZone*, const AASMapZone*>>& OutPairs);
}
