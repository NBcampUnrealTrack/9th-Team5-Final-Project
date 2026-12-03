#pragma once

#include "NativeGameplayTags.h"

/** Boss Spider Native Ability가 복제 연출을 요청할 때 사용하는 GameplayCue 태그. */
namespace ASBossSpiderPresentationTags
{
	UE_DECLARE_GAMEPLAY_TAG_EXTERN(Fan_Windup);
	UE_DECLARE_GAMEPLAY_TAG_EXTERN(Fan_Spray);
	UE_DECLARE_GAMEPLAY_TAG_EXTERN(Fan_Impact);

	UE_DECLARE_GAMEPLAY_TAG_EXTERN(PoisonOrb_Windup);
	UE_DECLARE_GAMEPLAY_TAG_EXTERN(PoisonOrb_Fire);
	UE_DECLARE_GAMEPLAY_TAG_EXTERN(PoisonOrb_End);

	UE_DECLARE_GAMEPLAY_TAG_EXTERN(Charge_Move);
	UE_DECLARE_GAMEPLAY_TAG_EXTERN(Charge_Impact);
	UE_DECLARE_GAMEPLAY_TAG_EXTERN(Charge_Stop);

	UE_DECLARE_GAMEPLAY_TAG_EXTERN(CaptureCharge_Impact);
	UE_DECLARE_GAMEPLAY_TAG_EXTERN(CaptureCharge_WebBreak);

	UE_DECLARE_GAMEPLAY_TAG_EXTERN(WebTrap_Cast);
	UE_DECLARE_GAMEPLAY_TAG_EXTERN(WebTrap_Spawn);
	UE_DECLARE_GAMEPLAY_TAG_EXTERN(WebTrap_Capture);
	UE_DECLARE_GAMEPLAY_TAG_EXTERN(WebTrap_Break);
	UE_DECLARE_GAMEPLAY_TAG_EXTERN(WebBound);

	UE_DECLARE_GAMEPLAY_TAG_EXTERN(Egg_Spawn);
	UE_DECLARE_GAMEPLAY_TAG_EXTERN(Egg_Crack);
	UE_DECLARE_GAMEPLAY_TAG_EXTERN(Egg_Hatch);
	UE_DECLARE_GAMEPLAY_TAG_EXTERN(Egg_Destroy);

	UE_DECLARE_GAMEPLAY_TAG_EXTERN(CeilingSlam_Rise);
	UE_DECLARE_GAMEPLAY_TAG_EXTERN(CeilingSlam_Fall);
	UE_DECLARE_GAMEPLAY_TAG_EXTERN(CeilingSlam_Land);
	UE_DECLARE_GAMEPLAY_TAG_EXTERN(CeilingSlam_Shockwave);
}

/**
 * 보스 거미 소리만 내는 순간의 태그 (GameplayCue가 없는 예고 목소리, 알 · 거미줄 상태 등).
 * 오디오 프로필 TagSounds의 키다. GameplayCue 태그로 소리를 내는 순간은 위 태그를 그대로 쓴다.
 */
namespace ASBossSpiderAudioTags
{
	UE_DECLARE_GAMEPLAY_TAG_EXTERN(Charge_WindupVoice);
	UE_DECLARE_GAMEPLAY_TAG_EXTERN(Charge_Launch);
	UE_DECLARE_GAMEPLAY_TAG_EXTERN(Charge_Stop);
	UE_DECLARE_GAMEPLAY_TAG_EXTERN(Charge_Wall);
	UE_DECLARE_GAMEPLAY_TAG_EXTERN(CaptureCharge_WindupVoice);
	UE_DECLARE_GAMEPLAY_TAG_EXTERN(Fan_WindupVoice);
	UE_DECLARE_GAMEPLAY_TAG_EXTERN(PoisonOrb_WindupVoice);
	UE_DECLARE_GAMEPLAY_TAG_EXTERN(PoisonOrb_Ignite);
	UE_DECLARE_GAMEPLAY_TAG_EXTERN(PoisonOrb_WallBurn);
	UE_DECLARE_GAMEPLAY_TAG_EXTERN(PoisonOrb_Pierce);
	UE_DECLARE_GAMEPLAY_TAG_EXTERN(WebTrap_WindupVoice);
	UE_DECLARE_GAMEPLAY_TAG_EXTERN(WebTrap_Struggle);
	UE_DECLARE_GAMEPLAY_TAG_EXTERN(WebTrap_Expire);
	UE_DECLARE_GAMEPLAY_TAG_EXTERN(EggSummon_WindupVoice);
	UE_DECLARE_GAMEPLAY_TAG_EXTERN(Egg_Descend);
	UE_DECLARE_GAMEPLAY_TAG_EXTERN(Egg_Land);
	UE_DECLARE_GAMEPLAY_TAG_EXTERN(Egg_Incubate);
	UE_DECLARE_GAMEPLAY_TAG_EXTERN(CeilingSlam_WindupVoice);
	/** Tail flick that fires the strand to the ceiling (AttachRiseWeb), between the windup voice and the rise. */
	UE_DECLARE_GAMEPLAY_TAG_EXTERN(CeilingSlam_WebShot);
	UE_DECLARE_GAMEPLAY_TAG_EXTERN(CeilingSlam_Track);
	/** Basic melee: swing timed to end on the hit frame (Magnitude = seconds to hit), impact only when it lands. */
	UE_DECLARE_GAMEPLAY_TAG_EXTERN(Melee_Swing);
	UE_DECLARE_GAMEPLAY_TAG_EXTERN(Melee_Impact);
}
