#include "GAS/ASAbilityTags.h"

namespace ASGameplayTags
{
	UE_DEFINE_GAMEPLAY_TAG(State_Dodging, "State.Dodging");
	UE_DEFINE_GAMEPLAY_TAG(Cooldown_Dodge, "Cooldown.Dodge");
	UE_DEFINE_GAMEPLAY_TAG(State_Dead, "State.Dead");
	UE_DEFINE_GAMEPLAY_TAG(State_Downed, "State.Downed");
	UE_DEFINE_GAMEPLAY_TAG(State_Invulnerable, "State.Invulnerable");
	UE_DEFINE_GAMEPLAY_TAG(State_Invulnerable_Debug, "State.Invulnerable.Debug");
	UE_DEFINE_GAMEPLAY_TAG(State_Invulnerable_Dodge, "State.Invulnerable.Dodge");
	UE_DEFINE_GAMEPLAY_TAG(State_Attacking, "State.Attacking");
	UE_DEFINE_GAMEPLAY_TAG(State_AttackCancelable, "State.AttackCancelable");
	UE_DEFINE_GAMEPLAY_TAG(Event_Attack_CancelWindow, "Event.Attack.CancelWindow");
	UE_DEFINE_GAMEPLAY_TAG(State_Staggered, "State.Staggered");
	UE_DEFINE_GAMEPLAY_TAG(State_WebBound, "State.WebBound");
	UE_DEFINE_GAMEPLAY_TAG(State_BossSpider_Capture_Active, "State.BossSpider.Capture.Active");
	UE_DEFINE_GAMEPLAY_TAG(State_BossSpider_Egg_Active, "State.BossSpider.Egg.Active");
	UE_DEFINE_GAMEPLAY_TAG(StateTreeEvent_BossSpider_CaptureReady, "StateTreeEvent.BossSpider.CaptureReady");
	UE_DEFINE_GAMEPLAY_TAG(StateTreeEvent_BossSpider_CaptureCancelled, "StateTreeEvent.BossSpider.CaptureCancelled");
	UE_DEFINE_GAMEPLAY_TAG(State_KnockedDown, "State.KnockedDown");
	UE_DEFINE_GAMEPLAY_TAG(State_KnockdownPhase_Falling, "State.KnockdownPhase.Falling");
	UE_DEFINE_GAMEPLAY_TAG(State_KnockdownPhase_Lying, "State.KnockdownPhase.Lying");
	UE_DEFINE_GAMEPLAY_TAG(State_KnockdownPhase_GettingUp, "State.KnockdownPhase.GettingUp");
	UE_DEFINE_GAMEPLAY_TAG(State_KnockdownPhase_Groggy, "State.KnockdownPhase.Groggy");
	UE_DEFINE_GAMEPLAY_TAG(State_SuperArmor, "State.SuperArmor");
	UE_DEFINE_GAMEPLAY_TAG(State_StaggerProtected, "State.StaggerProtected");
	UE_DEFINE_GAMEPLAY_TAG(State_UsingItem, "State.UsingItem");
	UE_DEFINE_GAMEPLAY_TAG(GameplayCue_Player_Pickup, "GameplayCue.Player.Pickup");
	UE_DEFINE_GAMEPLAY_TAG(State_ItemUseLocked, "State.ItemUseLocked");
	UE_DEFINE_GAMEPLAY_TAG(GameplayEvent_Death, "GameplayEvent.Death");
	UE_DEFINE_GAMEPLAY_TAG(Ability_Behavior_SurvivesDeath, "Ability.Behavior.SurvivesDeath");
	UE_DEFINE_GAMEPLAY_TAG(Effect_StaminaRegen_Delay, "Effect.StaminaRegen.Delay");
	UE_DEFINE_GAMEPLAY_TAG(Effect_StaminaRegen_Slow, "Effect.StaminaRegen.Slow");
	UE_DEFINE_GAMEPLAY_TAG(Effect_StaminaRegen_Fast, "Effect.StaminaRegen.Fast");
	UE_DEFINE_GAMEPLAY_TAG(Effect_Damage, "Effect.Damage");
	UE_DEFINE_GAMEPLAY_TAG(Effect_Invulnerable, "Effect.Invulnerable");
}
