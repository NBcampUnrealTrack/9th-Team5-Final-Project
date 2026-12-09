#pragma once

#include "NativeGameplayTags.h"

/** Audio-only moments emitted by the Humanoid Boss abilities. */
namespace ASHumanoidBossAudioTags
{
	UE_DECLARE_GAMEPLAY_TAG_EXTERN(Melee_WindupVoice);
	UE_DECLARE_GAMEPLAY_TAG_EXTERN(Melee_Swing);
	UE_DECLARE_GAMEPLAY_TAG_EXTERN(Melee_Impact);

	UE_DECLARE_GAMEPLAY_TAG_EXTERN(Combo_WindupVoice);
	UE_DECLARE_GAMEPLAY_TAG_EXTERN(Combo_Swing);
	UE_DECLARE_GAMEPLAY_TAG_EXTERN(Combo_Impact);
	UE_DECLARE_GAMEPLAY_TAG_EXTERN(Combo_Move);
	/** Per-hit swoosh for combo patterns that list it in StepHitAudioTags (Spin1H, Kick2H, Combo2H). */
	UE_DECLARE_GAMEPLAY_TAG_EXTERN(Combo_HitSwoosh);
	/** Kick2H kick hit (first step), chosen through StepHitAudioTags. */
	UE_DECLARE_GAMEPLAY_TAG_EXTERN(Kick_Hit);
	/** Slam2H first and second slam hits, chosen through StepHitAudioTags. */
	UE_DECLARE_GAMEPLAY_TAG_EXTERN(Slam_Hit1);
	UE_DECLARE_GAMEPLAY_TAG_EXTERN(Slam_Hit2);
	UE_DECLARE_GAMEPLAY_TAG_EXTERN(Guard_Start);
	UE_DECLARE_GAMEPLAY_TAG_EXTERN(Guard_Hit);
	UE_DECLARE_GAMEPLAY_TAG_EXTERN(Guard_Break);
	UE_DECLARE_GAMEPLAY_TAG_EXTERN(Jump_Launch);
	UE_DECLARE_GAMEPLAY_TAG_EXTERN(Jump_Land);

	UE_DECLARE_GAMEPLAY_TAG_EXTERN(Leap_WindupVoice);
	UE_DECLARE_GAMEPLAY_TAG_EXTERN(Leap_Launch);
	UE_DECLARE_GAMEPLAY_TAG_EXTERN(Leap_LaunchVoice);
	UE_DECLARE_GAMEPLAY_TAG_EXTERN(Charge_StunVoice);
	UE_DECLARE_GAMEPLAY_TAG_EXTERN(Groggy);
	UE_DECLARE_GAMEPLAY_TAG_EXTERN(Leap_Land);

	UE_DECLARE_GAMEPLAY_TAG_EXTERN(Charge_WindupVoice);
	UE_DECLARE_GAMEPLAY_TAG_EXTERN(Charge_Launch);
	UE_DECLARE_GAMEPLAY_TAG_EXTERN(Charge_Stop);
	UE_DECLARE_GAMEPLAY_TAG_EXTERN(Charge_Wall);
	UE_DECLARE_GAMEPLAY_TAG_EXTERN(Charge_Contact);
	UE_DECLARE_GAMEPLAY_TAG_EXTERN(Uppercut_Swing);
	UE_DECLARE_GAMEPLAY_TAG_EXTERN(Uppercut_Impact);
}
