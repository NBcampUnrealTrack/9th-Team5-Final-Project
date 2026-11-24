#pragma once

#include "NativeGameplayTags.h"

/** 유물 GAS 태그. */
namespace ASRelicTags
{
	// --- 상태 태그 (유물 GA 가 Loose 태그로 붙였다 뗀다. UI/연출 표시용) ---
	APOCALYPSESURVIVAL_API UE_DECLARE_GAMEPLAY_TAG_EXTERN(LowMana);              // 1 저마나 보너스 활성
	APOCALYPSESURVIVAL_API UE_DECLARE_GAMEPLAY_TAG_EXTERN(Buff_ThirdHit);        // 2 이번 평타가 강화타
	APOCALYPSESURVIVAL_API UE_DECLARE_GAMEPLAY_TAG_EXTERN(Stack_Moving);         // 4 태그 카운트 = 이동 스택
	APOCALYPSESURVIVAL_API UE_DECLARE_GAMEPLAY_TAG_EXTERN(Buff_MultiKill);       // 5
	APOCALYPSESURVIVAL_API UE_DECLARE_GAMEPLAY_TAG_EXTERN(Buff_NoKill);          // 6
	APOCALYPSESURVIVAL_API UE_DECLARE_GAMEPLAY_TAG_EXTERN(Cooldown_TakeDamage);  // 7
	APOCALYPSESURVIVAL_API UE_DECLARE_GAMEPLAY_TAG_EXTERN(Distance_Far);         // 8 (장착 중)
	APOCALYPSESURVIVAL_API UE_DECLARE_GAMEPLAY_TAG_EXTERN(Distance_Close);       // 9 (장착 중)
	APOCALYPSESURVIVAL_API UE_DECLARE_GAMEPLAY_TAG_EXTERN(Buff_RandomStat);      // 10

	// --- GameplayEvent (유물 GA 가 WaitGameplayEvent 로 받는다) ---
	APOCALYPSESURVIVAL_API UE_DECLARE_GAMEPLAY_TAG_EXTERN(Event_Dodge);          // 회피 시작 (서버)
	APOCALYPSESURVIVAL_API UE_DECLARE_GAMEPLAY_TAG_EXTERN(Event_TakeDamage);     // 피격 (EventMagnitude = 받은 피해)
	APOCALYPSESURVIVAL_API UE_DECLARE_GAMEPLAY_TAG_EXTERN(Event_BasicAttack);    // 평타 1회 (데미지 스펙 생성 직전)
	// 처치 이벤트는 기존 ASCombatEvents::EnemyKilled(GameplayEvent.EnemyKilled) 를 그대로 쓴다.

	// --- SetByCaller 키 (유물 GE) ---
	APOCALYPSESURVIVAL_API UE_DECLARE_GAMEPLAY_TAG_EXTERN(Data_Magnitude);
	APOCALYPSESURVIVAL_API UE_DECLARE_GAMEPLAY_TAG_EXTERN(Data_Range);

	// --- 어빌리티 식별 ---
	APOCALYPSESURVIVAL_API UE_DECLARE_GAMEPLAY_TAG_EXTERN(Ability_Relic);
}

/** UASRelicDefinition::RelicId 값. */
namespace ASRelicIds
{
	inline const FName LowManaSkillDamage(TEXT("LowManaSkillDamage"));
	inline const FName ThirdHitBonus(TEXT("ThirdHitBonus"));
	inline const FName DodgeRestoreMana(TEXT("DodgeRestoreMana"));
	inline const FName ContinuousMoveDamage(TEXT("ContinuousMoveDamage"));
	inline const FName MultiKillBuff(TEXT("MultiKillBuff"));
	inline const FName NoKillBonusDamage(TEXT("NoKillBonusDamage"));
	inline const FName TakeDamageAoE(TEXT("TakeDamageAoE"));
	inline const FName FarDistanceDamage(TEXT("FarDistanceDamage"));
	inline const FName CloseDistanceDamage(TEXT("CloseDistanceDamage"));
	inline const FName RandomStatOnKill(TEXT("RandomStatOnKill"));
}
