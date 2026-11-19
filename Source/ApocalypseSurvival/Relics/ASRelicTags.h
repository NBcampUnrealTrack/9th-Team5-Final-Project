#pragma once

#include "NativeGameplayTags.h"

/** 유물 런타임 상태 태그. Config/DefaultGameplayTags.ini 에도 같은 이름이 있지만 네이티브로도 선언해 두면
 *  RequestGameplayTag 실패(오타·ini 누락)로 조용히 동작이 빠지는 일을 막을 수 있다. */
namespace ASRelicTags
{
	APOCALYPSESURVIVAL_API UE_DECLARE_GAMEPLAY_TAG_EXTERN(LowMana);              // 1
	APOCALYPSESURVIVAL_API UE_DECLARE_GAMEPLAY_TAG_EXTERN(Buff_ThirdHit);        // 2 (다음 평타가 3타째일 때 붙음)
	APOCALYPSESURVIVAL_API UE_DECLARE_GAMEPLAY_TAG_EXTERN(Event_Dodge);          // 3 (GameplayEvent 로 발송)
	APOCALYPSESURVIVAL_API UE_DECLARE_GAMEPLAY_TAG_EXTERN(Stack_Moving);         // 4
	APOCALYPSESURVIVAL_API UE_DECLARE_GAMEPLAY_TAG_EXTERN(Buff_MultiKill);       // 5
	APOCALYPSESURVIVAL_API UE_DECLARE_GAMEPLAY_TAG_EXTERN(Buff_NoKill);          // 6
	APOCALYPSESURVIVAL_API UE_DECLARE_GAMEPLAY_TAG_EXTERN(Cooldown_TakeDamage);  // 7
	APOCALYPSESURVIVAL_API UE_DECLARE_GAMEPLAY_TAG_EXTERN(Distance_Far);         // 8
	APOCALYPSESURVIVAL_API UE_DECLARE_GAMEPLAY_TAG_EXTERN(Distance_Close);       // 9
	APOCALYPSESURVIVAL_API UE_DECLARE_GAMEPLAY_TAG_EXTERN(Buff_RandomStat);      // 10
}

/** UASRelicDefinition::RelicId 값. 데이터 에셋의 RelicId 를 반드시 이 이름으로 맞춘다. */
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
