#pragma once

#include "NativeGameplayTags.h"

//스킬 네이티브 태그
namespace ASGameplayTags
{
	//타격 타이밍
	UE_DECLARE_GAMEPLAY_TAG_EXTERN(Event_Skill_Hit);

	//데미지 SetByCaller 키
	UE_DECLARE_GAMEPLAY_TAG_EXTERN(Data_Damage);

	//회복 SetByCaller 키 (UASHealGameplayEffect, 양수로 넣음)
	UE_DECLARE_GAMEPLAY_TAG_EXTERN(Data_Heal);

	//마나 소모 SetByCaller 키 (GE_SkillCost, 음수로 넣음)
	UE_DECLARE_GAMEPLAY_TAG_EXTERN(Data_ManaCost);

	//스태미나 소모 SetByCaller 키 (GE_SkillCost, 음수로 넣음. 일반공격 비용과 같은 태그)
	UE_DECLARE_GAMEPLAY_TAG_EXTERN(Data_StaminaCost);

	//스킬 시전 중
	UE_DECLARE_GAMEPLAY_TAG_EXTERN(State_Casting);

	//스킬이 커밋된 뒤 효과(Event.Skill.Hit)가 나가기 전까지 다른 스킬이 끊지 못하는 구간 (로컬 태그)
	//직접 끝내는 스킬(bEndAbilityManually)은 끝날 때까지 유지. 이 구간에 누른 스킬은 선입력으로 받아 둠
	UE_DECLARE_GAMEPLAY_TAG_EXTERN(State_Skill_CastLock);

	//일반 시전 조준 중 (좌클릭이 기본 공격 대신 조준 확정이 됨, 로컬 전용)
	UE_DECLARE_GAMEPLAY_TAG_EXTERN(State_Targeting);

	//방향 일반 공격 조준 중. State.Targeting의 하위 태그라 좌클릭 확정 흐름은 공통으로 사용한다.
	UE_DECLARE_GAMEPLAY_TAG_EXTERN(State_Targeting_DirectionalAttack);
	
	//치트: 스킬 소모값 없음 / 쿨타임 없음 (DebugSkillNoCost / DebugSkillNoCooldown이 플레이어 ASC에 복제 루즈 태그로 붙임)
	UE_DECLARE_GAMEPLAY_TAG_EXTERN(Cheat_Skill_NoCost);
	UE_DECLARE_GAMEPLAY_TAG_EXTERN(Cheat_Skill_NoCooldown);

	//스킬 쿨타임 태그
	UE_DECLARE_GAMEPLAY_TAG_EXTERN(Cooldown_Skill_Slash);
	UE_DECLARE_GAMEPLAY_TAG_EXTERN(Cooldown_Skill_Throw);
	UE_DECLARE_GAMEPLAY_TAG_EXTERN(Cooldown_Skill_DoT);
	
	//공용 스킬 쿨타임 태크
	UE_DECLARE_GAMEPLAY_TAG_EXTERN(Cooldown_Skill_Shared);

	//강태오 스킬 쿨타임 태그 (DA_Skill_*의 Cooldown Tag에 사용)
	UE_DECLARE_GAMEPLAY_TAG_EXTERN(Cooldown_Skill_BreakRush);
	UE_DECLARE_GAMEPLAY_TAG_EXTERN(Cooldown_Skill_Overclock);
	UE_DECLARE_GAMEPLAY_TAG_EXTERN(Cooldown_Skill_Redline);
	UE_DECLARE_GAMEPLAY_TAG_EXTERN(Cooldown_Skill_ShockTime);

	//재이 스킬 쿨타임 태그
	UE_DECLARE_GAMEPLAY_TAG_EXTERN(Cooldown_Skill_ForceRepulse);
	UE_DECLARE_GAMEPLAY_TAG_EXTERN(Cooldown_Skill_CatchSling);
	UE_DECLARE_GAMEPLAY_TAG_EXTERN(Cooldown_Skill_SpreadOrb);
	UE_DECLARE_GAMEPLAY_TAG_EXTERN(Cooldown_Skill_ZeroGravity);

	//강태오 레드라인 버프 중 (나중에 적중 시 충격파 등 조건에 사용)
	UE_DECLARE_GAMEPLAY_TAG_EXTERN(State_Taeo_Redline);

	//강태오 오버클록 버프 중 (GE_Taeo_Overclock이 붙임)
	UE_DECLARE_GAMEPLAY_TAG_EXTERN(State_Taeo_Overclock);

	//강태오 E 쇼크타임 다음 킥 입력 대기 중 (로컬 태그, 스킬바 표시 등에 사용)
	UE_DECLARE_GAMEPLAY_TAG_EXTERN(State_Taeo_ShockTime);

	//강태오 데드 앵글 발동 중 (GE_Taeo_DeadAngle이 붙임, 표시·조건용 - 감소량은 DamageReduction 어트리뷰트)
	UE_DECLARE_GAMEPLAY_TAG_EXTERN(State_Taeo_DeadAngle);

	//평타 적중 이벤트 (ASCombatTargetSubsystem이 평타 판정 1번당 공격자 ASC로 전송, EventMagnitude = 기본 피해 × 맞힌 수)
	UE_DECLARE_GAMEPLAY_TAG_EXTERN(Event_Hit_Dealt);

	//공격 종류: 기본 공격 (평타 피해 GE의 DynamicAssetTags, 적중 이벤트의 InstigatorTags)
	UE_DECLARE_GAMEPLAY_TAG_EXTERN(Attack_Basic);
	
	//GameplayCue
	UE_DECLARE_GAMEPLAY_TAG_EXTERN(GameplayCue_Taeo_Overclock);
	UE_DECLARE_GAMEPLAY_TAG_EXTERN(GameplayCue_Taeo_Redline);
	UE_DECLARE_GAMEPLAY_TAG_EXTERN(GameplayCue_Taeo_ShockTime);
	UE_DECLARE_GAMEPLAY_TAG_EXTERN(GameplayCue_Taeo_BreakRush);

	//스킬 공용 타격음 (Source Object = 재생할 사운드, Raw Magnitude = 볼륨)
	UE_DECLARE_GAMEPLAY_TAG_EXTERN(GameplayCue_Skill_HitSound);

	//스킬 공용 적중 이펙트 (Source Object = 터뜨릴 이펙트, Raw Magnitude = 크기)
	UE_DECLARE_GAMEPLAY_TAG_EXTERN(GameplayCue_Skill_HitFX);
}
