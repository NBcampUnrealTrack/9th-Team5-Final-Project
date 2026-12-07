#include "Mass/Monster/Traits/ASMassMonsterTrait.h"

#include "Characters/Enemy/Data/ASMonsterDefinition.h"
#include "GAS/Characters/Enemies/Abilities/ASMonsterProjectilePatternAbility.h"
#include "MassCommonFragments.h"
#include "MassEntityTemplateRegistry.h"
#include "MassEntityUtils.h"
#include "Mass/Monster/Crowd/ASMassCrowdFragments.h"
#include "Mass/Monster/Data/ASMassMonsterAudioProfile.h"
#include "Mass/Monster/Data/Combat/ASMassMonsterAttackTiming.h"
#include "Mass/Monster/Data/Combat/ASMassMonsterChargeFragments.h"
#include "Mass/Monster/Data/Combat/ASMassMonsterRangedFragments.h"
#include "Mass/Monster/Data/Combat/ASMassMonsterSummonFragments.h"
#include "Mass/Monster/Data/ASMassMonsterTags.h"
#include "Mass/Monster/Element/ASMassElementStatusFragment.h"
#include "Mass/Monster/Presentation/ASMassMonsterPresentationTypes.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(ASMassMonsterTrait)

namespace
{
	const FASMonsterProjectilePatternConfig* FindSingleProjectilePattern(const FASResolvedMonsterPatternSet& Patterns)
	{
		const FASMonsterProjectilePatternConfig* Match = nullptr;
		for (const FASMonsterPatternEntry& Entry : Patterns.PatternEntries)
		{
			if (!Entry.bEnabled)
			{
				continue;
			}
			if (const auto* Projectile = Entry.RuntimeConfig.GetPtr<FASMonsterProjectilePatternConfig>())
			{
				if (Match)
				{
					return nullptr;
				}
				Match = Projectile;
			}
		}
		return Match;
	}
}

void UASMassMonsterTrait::BuildTemplate(FMassEntityTemplateBuildContext& BuildContext, const UWorld& World) const
{
	FASMassMonsterConfigFragment Config = Parameters;
	Config.SourceMonsterDefinition = MonsterDefinition;
	Config.StatDefinition = StatDefinition;
	if (MonsterDefinition)
	{
		Config.MaxHealth = MonsterDefinition->InitialAttributes.MaxHealth;
		Config.MoveSpeed = MonsterDefinition->InitialAttributes.MoveSpeed;
		Config.AttackPower = MonsterDefinition->InitialAttributes.AttackPower;
		// Actor Definition에 지정한 StatDefinition은 Mass에서도 최우선으로 공유한다.
		if (MonsterDefinition->StatDefinition)
		{
			Config.StatDefinition = MonsterDefinition->StatDefinition;
		}
		Config.ExperienceReward = MonsterDefinition->ExperienceReward;
		// Definition에 드랍 그룹이 설정된 경우에만 우선한다. 비어 있으면 Mass 전용 Parameters 값을 보존한다.
		if (MonsterDefinition->DropGroup.DataTable && !MonsterDefinition->DropGroup.RowName.IsNone())
		{
			Config.DropGroup = MonsterDefinition->DropGroup;
		}
		Config.AttackRange = MonsterDefinition->AttackRange;
		Config.StaggerResistance = MonsterDefinition->StaggerResistance;
		Config.Element = MonsterDefinition->Element;
		Config.DetectionRadius = MonsterDefinition->DetectionRadius;
		Config.LoseTargetRadius = MonsterDefinition->LoseTargetRadius;
		Config.AssistAggroRadius = MonsterDefinition->AssistAggroRadius;
		Config.DirectHitAggro = MonsterDefinition->DirectHitAggro;
		Config.AggroDecayPerSecond = MonsterDefinition->AggroDecayPerSecond;
		Config.ProximityScoreMax = MonsterDefinition->ProximityScoreMax;
		Config.ProximityHalfScoreDistance = MonsterDefinition->ProximityHalfScoreDistance;
		Config.TargetSwitchScoreMargin = MonsterDefinition->TargetSwitchScoreMargin;
		Config.MinTargetLockSeconds = MonsterDefinition->MinTargetLockSeconds;
		Config.BlockingTargetSearchRadius = MonsterDefinition->BlockingTargetSearchRadius;
		Config.BlockingTargetMinForwardDot = MonsterDefinition->BlockingTargetMinForwardDot;
		Config.BlockingTargetStuckSeconds = MonsterDefinition->BlockingTargetStuckSeconds;
		Config.BlockingTargetMinProgressDistance = MonsterDefinition->BlockingTargetMinProgressDistance;
		Config.DeathDespawnDelay = MonsterDefinition->DeathDespawnDelay;
	}
	FASMassMonsterRangedConfigFragment RangedConfig;
	RangedConfig.MuzzleOffset.Z = FMath::Max(0.0f, Config.RangedProjectileSpawnHeight);
	RangedConfig.AimRotationRateDegrees = FMath::Max(1.0f, RangedAimRotationRateDegrees);
	if (Config.AttackPattern == EASMassMonsterAttackPattern::RangedProjectile && RangedProjectilePatternSet)
	{
		FASResolvedMonsterPatternSet Patterns;
		const FASMonsterProjectilePatternConfig* Pattern = RangedProjectilePatternSet->ResolvePatternSet(Patterns)
			? FindSingleProjectilePattern(Patterns) : nullptr;
		if (Pattern)
		{
			Config.RangedProjectileSpeed = Pattern->ProjectileSpeed;
			Config.RangedProjectileMaxRange = Pattern->ProjectileRange;
			Config.AttackImpactPreset = Pattern->ImpactPreset;
			RangedConfig.ProjectileVFX = Pattern->ProjectileVFX;
			RangedConfig.OnHitStatusEffect = Pattern->OnHitStatusEffectClass;
			RangedConfig.ImpactVFX = Pattern->ImpactVFX;
			RangedConfig.ImpactVFXScale = FMath::Max(0.01f, Pattern->ImpactVFXScale);
			RangedConfig.Windup = FMath::Max(0.0f, Pattern->WindupTime);
			RangedConfig.Recovery = FMath::Max(0.0f, Pattern->RecoveryTime);
			RangedConfig.ProjectileScale = FMath::Max(0.05f, RangedPatternProjectileScale);
			RangedConfig.CollisionRadius = FMath::Max(1.0f, Pattern->CollisionRadius * RangedConfig.ProjectileScale);
			RangedConfig.AttackPowerScale = FMath::Max(0.0f, Pattern->AttackPowerScale);
			RangedConfig.BaseDamage = FMath::Max(0.0f, Pattern->BaseDamage);
			RangedConfig.bStopOnWorldStatic = true;
			RangedConfig.MuzzleOffset = RangedPatternMuzzleOffset;
		}
		else
		{
			UE_LOG(LogTemp, Warning, TEXT("Mass ranged pattern set %s must resolve to one enabled projectile pattern."),
				*GetPathNameSafe(RangedProjectilePatternSet));
		}
	}
	Config.Validate();

	FMassEntityManager& EntityManager = UE::Mass::Utils::GetEntityManagerChecked(World);
	const FConstSharedStruct ConfigFragment = EntityManager.GetOrCreateConstSharedFragment(Config);
	BuildContext.AddConstSharedFragment(ConfigFragment);
	BuildContext.AddTag<FASMassMonsterTag>();

	// 위치는 모든 Mass 몬스터의 기본 데이터다. 이동·표현 Trait는 이 Fragment를 요구해서 사용한다.
	BuildContext.AddFragment<FTransformFragment>();

	FASMassMonsterHealthFragment& Health = BuildContext.AddFragment_GetRef<FASMassMonsterHealthFragment>();
	Health.CurrentHealth = Config.MaxHealth;

	BuildContext.AddFragment<FASMassMonsterBehaviorFragment>();
	if (Config.AudioProfile && Config.AudioProfile->MovementSound)
	{
		BuildContext.AddFragment<FASMassMonsterMovementAudioFragment>();
	}
	BuildContext.AddFragment<FASMassMonsterTargetFragment>();
	BuildContext.AddFragment<FASMassMonsterThreatFragment>();
	BuildContext.AddFragment<FASMassMonsterCombatFragment>();
	const bool bUseReviveSupport = Config.AttackPattern == EASMassMonsterAttackPattern::RangedProjectile
		&& ReviveSupportParameters.bCanRaiseWalkers;
	const bool bUsesRevive = ReviveParameters.CanBeRaisedByOther();
	if (bUseVisualState || bUsesRevive || bUseReviveSupport)
	{
		BuildContext.AddFragment<FASMassMonsterVisualStateFragment>();
	}
	if (bUsesRevive)
	{
		BuildContext.AddConstSharedFragment(EntityManager.GetOrCreateConstSharedFragment(ReviveParameters));
		BuildContext.AddFragment_GetRef<FASMassMonsterReviveFragment>().bCanSelfRevive = ReviveParameters.bCanSelfRevive;
	}
	if (FlankParameters.bUseFlankMovement)
	{
		BuildContext.AddConstSharedFragment(EntityManager.GetOrCreateConstSharedFragment(FlankParameters));
		BuildContext.AddFragment<FASMassMonsterFlankFragment>();
	}
	if (bUseReviveSupport)
	{
		BuildContext.AddConstSharedFragment(EntityManager.GetOrCreateConstSharedFragment(ReviveSupportParameters));
		BuildContext.AddFragment<FASMassMonsterReviveSupportFragment>();
	}
	if (ASMassMonsterUsesPrimaryMelee(Config.AttackPattern)
		|| Config.AttackPattern == EASMassMonsterAttackPattern::RangedProjectile)
	{
		BuildContext.AddFragment<FASMassMonsterAttackTimingFragment>();
	}
	if (Config.AttackPattern == EASMassMonsterAttackPattern::RangedProjectile)
	{
		BuildContext.AddConstSharedFragment(EntityManager.GetOrCreateConstSharedFragment(RangedConfig));
		BuildContext.AddFragment<FASMassMonsterRangedRuntimeFragment>();
	}
	if (ASMassMonsterUsesPrimaryMelee(Config.AttackPattern)
		|| Config.AttackPattern == EASMassMonsterAttackPattern::Summon)
	{
		FASMassMonsterMeleeConfigFragment MeleeConfig = MeleeParameters;
		MeleeConfig.Validate();
		const FConstSharedStruct MeleeConfigFragment =
			EntityManager.GetOrCreateConstSharedFragment(MeleeConfig);
		BuildContext.AddConstSharedFragment(MeleeConfigFragment);
		BuildContext.AddFragment<FASMassMonsterMeleeRuntimeFragment>();
	}
	if (Config.AttackPattern == EASMassMonsterAttackPattern::Suicide)
	{
		FASMassMonsterDeathExplosionConfigFragment Explosion = DeathExplosionParameters;
		Explosion.Delay = FMath::Max(0.01f, Config.SuicideWindupDuration);
		Explosion.Radius = Config.SuicideRadius;
		Explosion.IndicatorClass = Config.SuicideIndicatorClass;
		Explosion.Damage = FMath::Max(0.0f, Explosion.Damage);
		Explosion.ImpactVFXScale = FMath::Max(0.01f, Explosion.ImpactVFXScale);
		BuildContext.AddConstSharedFragment(EntityManager.GetOrCreateConstSharedFragment(Explosion));
		BuildContext.AddFragment<FASMassMonsterDeathExplosionRuntimeFragment>();
	}
	if (Config.AttackPattern == EASMassMonsterAttackPattern::Charge)
	{
		BuildContext.AddFragment<FASMassMonsterChargeRuntimeFragment>();
	}
	if (Config.AttackPattern == EASMassMonsterAttackPattern::Summon)
	{
		BuildContext.AddFragment<FASMassMonsterSummonRuntimeFragment>();
	}
	BuildContext.AddFragment<FASMassMonsterHitReactionFragment>();
	BuildContext.AddFragment<FASMassMonsterModifierFragment>();
	BuildContext.AddFragment<FASMassMonsterRuntimeStatsFragment>();
	BuildContext.AddFragment<FASMassMonsterNavigationFragment>();
	BuildContext.AddFragment<FASMassMonsterCrowdFragment>();
	// 로컬 전장의 안개 표현 상태이며 Mass Replication 대상에 포함하지 않는다.
	BuildContext.AddFragment<FASMassMonsterFogVisibilityFragment>();
	BuildContext.AddFragment<FASMassElementStatusFragment>();

	FASMassMonsterHomeFragment& Home = BuildContext.AddFragment_GetRef<FASMassMonsterHomeFragment>();
	Home.LeashRadius = FMath::Max(0.0f, DefaultLeashRadius);
	Home.ReturnAcceptanceRadius = FMath::Max(1.0f, DefaultReturnAcceptanceRadius);
	Home.DetectionRadius = Config.DetectionRadius;
	Home.LoseTargetRadius = Config.LoseTargetRadius;
}

