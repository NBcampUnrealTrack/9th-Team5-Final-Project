#include "Characters/Enemy/Data/ASZombieRiotPatternSet.h"

#include "Characters/Enemy/ASMonsterAttackIndicatorActor.h"
#include "GAS/Characters/Enemies/Abilities/ASZombieRiotShieldBashAbility.h"
#include "GAS/Effects/ASMonsterDamageGameplayEffect.h"
#include "NativeGameplayTags.h"

namespace
{
	UE_DEFINE_GAMEPLAY_TAG_STATIC(RiotMeleePattern, "Ability.Monster.Attack.Zombie.Riot.BasicMelee");
	UE_DEFINE_GAMEPLAY_TAG_STATIC(RiotBashPattern, "Ability.Monster.Attack.Zombie.Riot.ShieldBash");
	UE_DEFINE_GAMEPLAY_TAG_STATIC(RiotMeleeCue, "GameplayCue.Monster.Zombie.Riot.BasicMelee");
	UE_DEFINE_GAMEPLAY_TAG_STATIC(RiotBashCue, "GameplayCue.Monster.Zombie.Riot.ShieldBash");
}

UASZombieRiotPatternSet::UASZombieRiotPatternSet()
{
	Behavior.bMeasureRangeFromCenter = true;
	AddBasicMelee(RiotMeleePattern);
	PatternEntries.Last().RuntimeConfig.GetMutable<FASZombieEliteMeleeConfig>().CueTag = RiotMeleeCue;

	FASMonsterPatternEntry& Bash = PatternEntries.AddDefaulted_GetRef();
	Bash.PatternId = RiotBashPattern;
	Bash.AbilityClass = UASZombieRiotShieldBashAbility::StaticClass();
	Bash.Cooldown = 6.0f;
	Bash.SelectionWeight = 2.0f;
	Bash.MaxRange = 250.0f;

	FASZombieRiotShieldBashConfig& Config = Bash.RuntimeConfig.InitializeAs<FASZombieRiotShieldBashConfig>();
	Config.DamageEffectClass = UASMonsterDamageGameplayEffect::StaticClass();
	Config.IndicatorClass = AASMonsterAttackIndicatorActor::StaticClass();
	Config.CueTag = RiotBashCue;
}
