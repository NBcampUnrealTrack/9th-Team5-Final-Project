#pragma once

#include "NativeGameplayTags.h"

/** 캐릭터 어빌리티가 쓰는 상태·쿨타임 태그. */
namespace ASGameplayTags
{
	/** 회피 중. 어빌리티가 실행되는 동안 ASC 에 붙는다. */
	UE_DECLARE_GAMEPLAY_TAG_EXTERN(State_Dodging);

	/** 회피 쿨타임. 쿨타임 효과(GE_Dodge_Cooldown)가 이 태그를 붙이고, 있는 동안 회피가 막힌다. */
	UE_DECLARE_GAMEPLAY_TAG_EXTERN(Cooldown_Dodge);

	/**
	 * 사망. 서버가 체력 0 을 확인하면 붙이고 리스폰 때 뗀다.
	 * 모든 머신에 복제되므로 입력 차단과 사망 연출은 이 태그만 보고 각자 처리한다.
	 */
	UE_DECLARE_GAMEPLAY_TAG_EXTERN(State_Dead);
	
	/**
	 * 쓰러짐 (멀티 전용). 체력이 0이 되면 사망 대신 붙고, 파티원이 부활시키거나 시간이 다 되면 뗀다.
	 * 모든 머신에 복제되므로 이동 정지와 쓰러진연출은 이 태그만 보고 각자 처리한다.
	 */
	UE_DECLARE_GAMEPLAY_TAG_EXTERN(State_Downed);

	/** 피해 무적. 지속형 GE가 부여하며, 피해 GE는 이 태그가 있으면 적용되지 않는다. */
	UE_DECLARE_GAMEPLAY_TAG_EXTERN(State_Invulnerable);

	/** 테스트 치트의 무적. 회피·리스폰 보호와 별개로 추가/제거하며 부모 무적 판정에 포함된다. */
	UE_DECLARE_GAMEPLAY_TAG_EXTERN(State_Invulnerable_Debug);

	/** 테스트 맵에서 DebugNoDamage 경로를 사용해 체력 감소만 막는다. */
	UE_DECLARE_GAMEPLAY_TAG_EXTERN(State_Debug_NoDamage);
	
	/** 회피 중 무적. 회피 어빌리티가 실행되는 동안만 붙고, 부모 무적 판정에 포함된다. */
	UE_DECLARE_GAMEPLAY_TAG_EXTERN(State_Invulnerable_Dodge);
	
	/** 평타 몽타주가 재생 중. 본인 화면에서만 로컬로 붙고, 이동 입력 잠금에 쓴다. */
	UE_DECLARE_GAMEPLAY_TAG_EXTERN(State_Attacking);
	
	/** 평타 타격(발사)이 끝나 이동 입력으로 공격을 끊을 수 있는 구간. 본인 화면에서만 로컬로 붙는다. */
	UE_DECLARE_GAMEPLAY_TAG_EXTERN(State_AttackCancelable);
	
	/** 평타 몽타주의 평캔 시작 시점 이벤트. 이 노티파이가 있으면 타격 시점 대신 여기서 평캔을 연다. */
	UE_DECLARE_GAMEPLAY_TAG_EXTERN(Event_Attack_CancelWindow);

	/** 플레이어가 피격 경직 또는 넉다운으로 조작을 잠시 잃은 상태. */
	UE_DECLARE_GAMEPLAY_TAG_EXTERN(State_Staggered);

	/** 거미줄 등 특수 기믹에 완전히 속박된 상태. 이동·일반 전투 입력을 막고 탈출 전용 입력만 허용한다. */
	UE_DECLARE_GAMEPLAY_TAG_EXTERN(State_WebBound);

	UE_DECLARE_GAMEPLAY_TAG_EXTERN(State_Grabbed);
	UE_DECLARE_GAMEPLAY_TAG_EXTERN(State_GrabRecovery);
	UE_DECLARE_GAMEPLAY_TAG_EXTERN(State_GrabThrown);
	UE_DECLARE_GAMEPLAY_TAG_EXTERN(State_GrabImmunity);

	/** 보스 스파이더가 CaptureCharge로 연계할 수 있는 완전 구속 대상을 하나 보유 중이다. */
	UE_DECLARE_GAMEPLAY_TAG_EXTERN(State_BossSpider_Capture_Active);

	/** 살아 있는 보스 스파이더 Egg 수를 Boss ASC의 태그 Count로 표현한다. */
	UE_DECLARE_GAMEPLAY_TAG_EXTERN(State_BossSpider_Egg_Active);

	/** WebTrap이 완전 구속에 성공해 CaptureCharge 연계를 요청한다. */
	UE_DECLARE_GAMEPLAY_TAG_EXTERN(StateTreeEvent_BossSpider_CaptureReady);

	/** 완전 구속이 풀리거나 WebTrap이 종료되어 CaptureCharge 연계를 취소한다. */
	UE_DECLARE_GAMEPLAY_TAG_EXTERN(StateTreeEvent_BossSpider_CaptureCancelled);

	/** State.Staggered 중 넉다운 연출을 구분하는 하위 상태. */
	UE_DECLARE_GAMEPLAY_TAG_EXTERN(State_KnockedDown);
	UE_DECLARE_GAMEPLAY_TAG_EXTERN(State_KnockdownPhase_Falling);
	UE_DECLARE_GAMEPLAY_TAG_EXTERN(State_KnockdownPhase_Lying);
	UE_DECLARE_GAMEPLAY_TAG_EXTERN(State_KnockdownPhase_GettingUp);
	UE_DECLARE_GAMEPLAY_TAG_EXTERN(State_KnockdownPhase_Groggy);

	/** 피격 제어만 무시하는 슈퍼아머. 피해와 피격 표현은 그대로 적용된다. */
	UE_DECLARE_GAMEPLAY_TAG_EXTERN(State_SuperArmor);

	/** 실제 플레이어 경직 직후 연속 경직만 막는 짧은 보호 상태. */
	UE_DECLARE_GAMEPLAY_TAG_EXTERN(State_StaggerProtected);
	
	/** 아이템 사용 연출 중. 평타를 막고 무기를 숨긴다. 머신마다 로컬로 붙는다. */
	UE_DECLARE_GAMEPLAY_TAG_EXTERN(State_UsingItem);
	
	/** 무기 교체 동작 중. 공격·스킬·회피·아이템 사용·교체·줍기를 막는다. 서버가 붙이고 모든 머신에 복제된다. */
	UE_DECLARE_GAMEPLAY_TAG_EXTERN(State_WeaponSwapping);
	
	/** 보스한테 맞은 직후 짧은 입력 제한. 서버가 붙이고 모든 머신에 복제된다. */
	UE_DECLARE_GAMEPLAY_TAG_EXTERN(State_HitLocked);
	
	/** 잡몹한테 맞은 직후 짧은 공격·스킬 제한. 이동·회피는 막지 않는다. 서버가 붙이고 모든 머신에 복제된다. */
	UE_DECLARE_GAMEPLAY_TAG_EXTERN(State_AttackLocked);
	
	/** 바닥 아이템을 주웠을 때 줍기 동작 GameplayCue. */
	UE_DECLARE_GAMEPLAY_TAG_EXTERN(GameplayCue_Player_Pickup);
	
	/** 줍기처럼 제자리 아이템 동작 중. 이동·공격·스킬·퀵슬롯 입력을 막는다. 머신마다 로컬로 붙는다. */
	UE_DECLARE_GAMEPLAY_TAG_EXTERN(State_ItemUseLocked);

	/** 체력이 0 이 되었을 때 ASC 에 보내는 이벤트. 사망 어빌리티가 이 태그로 켜진다. */
	UE_DECLARE_GAMEPLAY_TAG_EXTERN(GameplayEvent_Death);

	/** 이 태그가 붙은 어빌리티는 죽어도 취소되지 않는다. 사망 어빌리티 자신이 대표적이다. */
	UE_DECLARE_GAMEPLAY_TAG_EXTERN(Ability_Behavior_SurvivesDeath);

	/** 스태미나 소비 직후 회복을 잠시 막는 효과의 식별 태그. */
	UE_DECLARE_GAMEPLAY_TAG_EXTERN(Effect_StaminaRegen_Delay);

	/** 스태미나 회복의 첫 번째 느린 단계 식별 태그. */
	UE_DECLARE_GAMEPLAY_TAG_EXTERN(Effect_StaminaRegen_Slow);

	/** 스태미나 회복의 두 번째 빠른 단계 식별 태그. */
	UE_DECLARE_GAMEPLAY_TAG_EXTERN(Effect_StaminaRegen_Fast);

	/** 피해 GameplayEffect 식별용 에셋 태그. ASC에 부여되는 상태 태그가 아니다. */
	UE_DECLARE_GAMEPLAY_TAG_EXTERN(Effect_Damage);

	/** 무적 GameplayEffect 식별용 에셋 태그. 리스폰 때 남은 무적 효과를 정리하는 데 쓴다. */
	UE_DECLARE_GAMEPLAY_TAG_EXTERN(Effect_Invulnerable);
}
