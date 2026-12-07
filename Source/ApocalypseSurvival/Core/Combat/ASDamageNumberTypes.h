#pragma once

#include "CoreMinimal.h"
#include "Engine/NetSerialization.h"
#include "ASDamageNumberTypes.generated.h"

UENUM(BlueprintType)
enum class EASDamageNumberMode : uint8
{
	OwnOnly,
	AllPlayers,
	Off
};

constexpr bool IsValidDamageNumberMode(const EASDamageNumberMode Mode)
{
	return Mode == EASDamageNumberMode::OwnOnly || Mode == EASDamageNumberMode::AllPlayers
		|| Mode == EASDamageNumberMode::Off;
}

// 낙뢰 같은 환경 피해는 누구의 피해도 아니므로 숫자 표시를 끈 경우만 제외한다.
constexpr bool ShouldShowDamageNumber(const EASDamageNumberMode Mode, const bool bOwnDamage, const bool bEnvironmental = false)
{
	return Mode == EASDamageNumberMode::AllPlayers || (Mode == EASDamageNumberMode::OwnOnly && (bOwnDamage || bEnvironmental));
}

/**
 * 화면에 표시할 피해량 정수. 가장 가까운 정수로 반올림하되, 양수 피해가 0으로 보이지 않도록 최소 1을 표시한다.
 * 표시 전용이며 실제 피해 계산 값은 바꾸지 않는다.
 */
inline int32 RoundDamageForDisplay(const float Damage)
{
	const int32 Rounded = FMath::RoundToInt(Damage);
	return Damage > 0.0f ? FMath::Max(1, Rounded) : Rounded;
}

USTRUCT()
struct FASDamageNumberEntry
{
	GENERATED_BODY()

	/** 피격 대상을 구분하는 서버 식별자. Actor와 Mass는 bMassTarget으로 구분한다. */
	UPROPERTY()
	uint64 TargetId = 0;

	UPROPERTY()
	FVector_NetQuantize WorldPosition = FVector::ZeroVector;

	UPROPERTY()
	float Damage = 0.0f;

	UPROPERTY()
	float Height = 0.0f;

	UPROPERTY()
	bool bOwnDamage = false;

	/** 공격자 없는 환경 피해(낙뢰). 모든 플레이어에게 표시한다. */
	UPROPERTY()
	bool bEnvironmental = false;

	UPROPERTY()
	bool bMassTarget = false;

	UPROPERTY()
	bool bMassCombatRevealed = false;
};
