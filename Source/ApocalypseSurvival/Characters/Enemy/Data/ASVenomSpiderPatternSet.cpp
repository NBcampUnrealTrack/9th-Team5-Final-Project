#include "Characters/Enemy/Data/ASVenomSpiderPatternSet.h"

#include "ASBossSpiderPatternSet.h"
#include "GAS/Characters/Enemies/Abilities/ASMonsterSniperBeamAbility.h"
#include "GAS/Characters/Enemies/Abilities/ASMonsterSlowFieldAbility.h"
#include "GAS/Characters/Enemies/Abilities/ASVenomSpiderSlowFieldAbility.h"
#include "NativeGameplayTags.h"

UE_DEFINE_GAMEPLAY_TAG_STATIC(TAG_VenomSpiderMelee,
	"Ability.Monster.Attack.Spider.VenomSpider.Melee");
UE_DEFINE_GAMEPLAY_TAG_STATIC(TAG_VenomSpiderSlowField,
	"Ability.Monster.Attack.Spider.VenomSpider.SlowField");
UE_DEFINE_GAMEPLAY_TAG_STATIC(TAG_VenomSpiderPoisonSpray,
	"Ability.Monster.Attack.Spider.VenomSpider.PoisonSpray");
UE_DEFINE_GAMEPLAY_TAG_STATIC(TAG_VenomSpiderHighPressurePoison,
	"Ability.Monster.Attack.Spider.VenomSpider.HighPressurePoison");

UASVenomSpiderPatternSet::UASVenomSpiderPatternSet()
{
	bOverrideInterPatternDelay = true;
	InterPatternDelay = 0.5f;
	bOverrideSelectionPolicy = true;
	SelectionPolicy = EASMonsterPatternSelectionPolicy::StateTreeDriven;
	PatternEntries.Reserve(3);

	FASMonsterPatternEntry& Melee = PatternEntries.AddDefaulted_GetRef();
	Melee.PatternId = TAG_VenomSpiderMelee;
	Melee.EliteSelectionPriority = 100;
	Melee.MaxRange = 145.0f;
	Melee.Cooldown = 1.4f;
	FASBossSpiderMeleeConfig& MeleeConfig = Melee.RuntimeConfig.InitializeAs<FASBossSpiderMeleeConfig>();
	MeleeConfig.FacingTrackingDuration = 0.12f;
	MeleeConfig.MinimumFacingLockLeadTime = 0.12f;
	MeleeConfig.AttackOriginForwardOffset = 30.0f;
	MeleeConfig.HitRadius = 210.0f;
	MeleeConfig.HitAngleDegrees = 80.0f;
	MeleeConfig.AttackPowerScale = 1.0f;
	MeleeConfig.RecoveryTime = 0.55f;

	FASMonsterPatternEntry& SlowField = PatternEntries.AddDefaulted_GetRef();
	SlowField.PatternId = TAG_VenomSpiderSlowField;
	SlowField.EliteSelectionPriority = 300;
	SlowField.AbilityClass = UASVenomSpiderSlowFieldAbility::StaticClass();
	SlowField.MinRange = 220.0f;
	SlowField.MaxRange = 800.0f;
	SlowField.Cooldown = 9.0f;
	SlowField.bUseForAutonomousApproach = false;
	FASMonsterSlowFieldPatternConfig& SlowFieldConfig =
		SlowField.RuntimeConfig.InitializeAs<FASMonsterSlowFieldPatternConfig>();
	SlowFieldConfig.WindupTime = 0.6f;
	SlowFieldConfig.RecoveryTime = 0.45f;
	SlowFieldConfig.PredictionLeadTime = 0.45f;
	SlowFieldConfig.MaxThrowDistance = 900.0f;
	SlowFieldConfig.ProjectileTravelDuration = 0.65f;
	SlowFieldConfig.ProjectileArcHeight = 240.0f;
	SlowFieldConfig.FieldRadius = 240.0f;
	SlowFieldConfig.FieldDuration = 4.0f;

	FASMonsterPatternEntry& PoisonBeam = PatternEntries.AddDefaulted_GetRef();
	PoisonBeam.PatternId = TAG_VenomSpiderHighPressurePoison;
	PoisonBeam.EliteSelectionPriority = 200;
	PoisonBeam.AbilityClass = UASMonsterSniperBeamAbility::StaticClass();
	PoisonBeam.MinRange = 160.0f;
	PoisonBeam.MaxRange = 650.0f;
	PoisonBeam.Cooldown = 6.0f;
	PoisonBeam.bUseForAutonomousApproach = true;
	PoisonBeam.FacingPolicy = EASMonsterPatternFacingPolicy::LockAtCommit;
	PoisonBeam.RuntimeConfig.InitializeAs<FASMonsterSniperBeamPatternConfig>();
}
