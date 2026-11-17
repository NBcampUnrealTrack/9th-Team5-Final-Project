#include "Characters/Enemy/Data/ASArmoredSpiderPatternSet.h"

#include "Animation/AnimMontage.h"
#include "Characters/Enemy/ASMonsterAttackIndicatorActor.h"
#include "Characters/Enemy/Data/ASBossSpiderPatternSet.h"
#include "GameplayEffect.h"
#include "NativeGameplayTags.h"
#include "UObject/ConstructorHelpers.h"

UE_DEFINE_GAMEPLAY_TAG_STATIC(TAG_ArmoredSpiderMelee, "Ability.Monster.Attack.Spider.ArmoredSpider.Melee");
UE_DEFINE_GAMEPLAY_TAG_STATIC(TAG_ArmoredSpiderCharge, "Ability.Monster.Attack.Spider.ArmoredSpider.Charge");
UE_DEFINE_GAMEPLAY_TAG_STATIC(TAG_ArmoredSpiderRetreatCounter, "Ability.Monster.Attack.Spider.ArmoredSpider.RetreatCounter");

UASArmoredSpiderPatternSet::UASArmoredSpiderPatternSet()
{
	static const ConstructorHelpers::FClassFinder<UGameplayAbility> MeleeAbility(
		TEXT("/Game/ApocalypseSurvival/GAS/Characters/Enemy/Abilities/BossSpider/GA_Spider_BasicMelee1_Native"));
	static const ConstructorHelpers::FClassFinder<UGameplayAbility> ChargeAbility(
		TEXT("/Game/ApocalypseSurvival/GAS/Characters/Enemy/Abilities/BossSpider/GA_Spider_Charge_Native"));
	static const ConstructorHelpers::FClassFinder<UGameplayAbility> RetreatAbility(
		TEXT("/Game/ApocalypseSurvival/GAS/Characters/Enemy/Abilities/BossSpider/GA_Spider_CloseEscape_Native"));
	static const ConstructorHelpers::FClassFinder<UGameplayEffect> DamageEffect(
		TEXT("/Game/ApocalypseSurvival/Skills/Effect/GE_Damage"));
	static const ConstructorHelpers::FObjectFinder<UAnimMontage> MeleeMontage(
		TEXT("/Game/ApocalypseSurvival/Characters/Enemy/BossSpider/Animations/AM_BossSpider_BasicMelee1.AM_BossSpider_BasicMelee1"));
	static const ConstructorHelpers::FObjectFinder<UAnimMontage> CounterMontage(
		TEXT("/Game/ApocalypseSurvival/Characters/Enemy/BossSpider/Animations/AM_BossSpider_BasicMelee2.AM_BossSpider_BasicMelee2"));

	bOverrideInterPatternDelay = true;
	InterPatternDelay = 0.4f;
	bOverrideSelectionPolicy = true;
	SelectionPolicy = EASMonsterPatternSelectionPolicy::StateTreeDriven;
	PatternEntries.Reserve(3);

	FASMonsterPatternEntry& Melee = PatternEntries.AddDefaulted_GetRef();
	Melee.PatternId = TAG_ArmoredSpiderMelee;
	Melee.EliteSelectionPriority = 100;
	Melee.AbilityClass = MeleeAbility.Class;
	Melee.MaxRange = 145.0f;
	Melee.Cooldown = 1.2f;
	FASBossSpiderMeleeConfig& MeleeConfig = Melee.RuntimeConfig.InitializeAs<FASBossSpiderMeleeConfig>();
	MeleeConfig.MontageOverride = MeleeMontage.Object;
	MeleeConfig.DamageEffectClass = DamageEffect.Class;
	MeleeConfig.FacingTrackingDuration = 0.10f;
	MeleeConfig.MinimumFacingLockLeadTime = 0.10f;
	MeleeConfig.AttackOriginForwardOffset = 35.0f;
	MeleeConfig.HitRadius = 240.0f;
	MeleeConfig.HitAngleDegrees = 75.0f;
	MeleeConfig.RecoveryTime = 0.5f;

	FASMonsterPatternEntry& Charge = PatternEntries.AddDefaulted_GetRef();
	Charge.PatternId = TAG_ArmoredSpiderCharge;
	Charge.EliteSelectionPriority = 200;
	Charge.AbilityClass = ChargeAbility.Class;
	Charge.MinRange = 165.0f;
	Charge.MaxRange = 425.0f;
	Charge.Cooldown = 7.0f;
	Charge.bUseForAutonomousApproach = false;
	FASBossSpiderChargeConfig& ChargeConfig = Charge.RuntimeConfig.InitializeAs<FASBossSpiderChargeConfig>();
	ChargeConfig.DamageEffectClass = DamageEffect.Class;
	ChargeConfig.IndicatorClass = AASMonsterAttackIndicatorActor::StaticClass();
	ChargeConfig.WindupTime = 0.95f;
	ChargeConfig.MinTravelDistance = 400.0f;
	ChargeConfig.MaxTravelDistance = 525.0f;
	ChargeConfig.TargetOvershootDistance = 95.0f;
	ChargeConfig.MoveSpeed = 2000.0f;
	ChargeConfig.HitPadding = 18.0f;
	ChargeConfig.AttackPowerScale = 1.45f;
	ChargeConfig.PlayerKnockbackDistance = 180.0f;
	ChargeConfig.PlayerKnockbackHeight = 0.0f;
	ChargeConfig.WallImpactRecoveryTime = 2.25f;

	FASMonsterPatternEntry& Retreat = PatternEntries.AddDefaulted_GetRef();
	Retreat.PatternId = TAG_ArmoredSpiderRetreatCounter;
	Retreat.EliteSelectionPriority = 300;
	Retreat.AbilityClass = RetreatAbility.Class;
	Retreat.MaxRange = 165.0f;
	Retreat.Cooldown = 8.0f;
	Retreat.bUseForAutonomousApproach = false;
	FASBossSpiderCloseEscapeConfig& RetreatConfig = Retreat.RuntimeConfig.InitializeAs<FASBossSpiderCloseEscapeConfig>();
	RetreatConfig.PressureEnterDistance = 100.0f;
	RetreatConfig.PressureExitDistance = 165.0f;
	RetreatConfig.RequiredPressureDuration = 1.25f;
	RetreatConfig.EscapeCooldown = Retreat.Cooldown;
	RetreatConfig.TravelDistance = 150.0f;
	RetreatConfig.MinimumTravelDistance = 75.0f;
	RetreatConfig.ArcHeight = 55.0f;
	RetreatConfig.CounterMontage = CounterMontage.Object;
	RetreatConfig.CounterDamageEffectClass = DamageEffect.Class;
}
