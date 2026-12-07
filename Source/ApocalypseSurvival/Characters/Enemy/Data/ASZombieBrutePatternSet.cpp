#include "Characters/Enemy/Data/ASZombieBrutePatternSet.h"

#include "Characters/Enemy/ASMonsterAttackIndicatorActor.h"
#include "Characters/Enemy/Data/ASBossSpiderPatternSet.h"
#include "GAS/Characters/Enemies/Abilities/ASZombieBruteGrabAbility.h"
#include "GAS/Characters/Enemies/Abilities/ASZombieBruteSlamAbility.h"
#include "GAS/Effects/ASMonsterDamageGameplayEffect.h"
#include "NativeGameplayTags.h"

UE_DEFINE_GAMEPLAY_TAG_STATIC(TAG_BruteBasicMelee, "Ability.Monster.Attack.Zombie.Brute.BasicMelee");
UE_DEFINE_GAMEPLAY_TAG_STATIC(TAG_BruteSlam, "Ability.Monster.Attack.Zombie.Brute.Slam");
UE_DEFINE_GAMEPLAY_TAG_STATIC(TAG_BruteGrabCharge, "Ability.Monster.Attack.Zombie.Brute.GrabCharge");
UE_DEFINE_GAMEPLAY_TAG_STATIC(TAG_BruteBasicMeleeCue, "GameplayCue.Monster.Zombie.Brute.BasicMelee");
UE_DEFINE_GAMEPLAY_TAG_STATIC(TAG_BruteSlamCue, "GameplayCue.Monster.Zombie.Brute.Slam");
UE_DEFINE_GAMEPLAY_TAG_STATIC(TAG_BruteGrabChargeCue, "GameplayCue.Monster.Zombie.Brute.GrabCharge");

UASZombieBrutePatternSet::UASZombieBrutePatternSet()
{
	Behavior.bMeasureRangeFromCenter = true;
	PatternEntries.Reserve(3);

	AddBasicMelee(TAG_BruteBasicMelee);
	PatternEntries.Last().RuntimeConfig.GetMutable<FASZombieEliteMeleeConfig>().CueTag = TAG_BruteBasicMeleeCue;

	FASMonsterPatternEntry& Slam = PatternEntries.AddDefaulted_GetRef();
	Slam.PatternId = TAG_BruteSlam;
	Slam.AbilityClass = UASZombieBruteSlamAbility::StaticClass();
	Slam.Cooldown = 7.0f;
	FASZombieBruteSlamConfig& SlamConfig = Slam.RuntimeConfig.InitializeAs<FASZombieBruteSlamConfig>();
	Slam.MaxRange = SlamConfig.Radius;
	SlamConfig.IndicatorClass = AASMonsterAttackIndicatorActor::StaticClass();
	SlamConfig.DamageEffectClass = UASMonsterDamageGameplayEffect::StaticClass();
	SlamConfig.CueTag = TAG_BruteSlamCue;

	FASMonsterPatternEntry& Grab = PatternEntries.AddDefaulted_GetRef();
	Grab.PatternId = TAG_BruteGrabCharge;
	Grab.AbilityClass = UASZombieBruteGrabAbility::StaticClass();
	Grab.MinRange = 600.0f;
	Grab.Cooldown = 10.0f;
	Grab.SelectionWeight = 4.0f;
	FASZombieBruteGrabConfig& GrabConfig = Grab.RuntimeConfig.InitializeAs<FASZombieBruteGrabConfig>();
	GrabConfig.BlockerTraceChannel = FASBossSpiderChargeConfig().BlockerTraceChannel;
	Grab.MaxRange = GrabConfig.ChargeDistance;
	GrabConfig.IndicatorClass = AASMonsterAttackIndicatorActor::StaticClass();
	GrabConfig.DamageEffectClass = UASMonsterDamageGameplayEffect::StaticClass();
	GrabConfig.CueTag = TAG_BruteGrabChargeCue;
}
