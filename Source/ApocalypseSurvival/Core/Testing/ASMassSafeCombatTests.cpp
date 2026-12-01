#if WITH_DEV_AUTOMATION_TESTS

#include "Misc/AutomationTest.h"
#include "AbilitySystemComponent.h"
#include "Core/Combat/ASCombatImpactSettings.h"
#include "Core/Combat/ASCombatTargetSubsystem.h"
#include "Core/Combat/ASElementStatusLibrary.h"
#include "Core/Combat/ASElementTags.h"
#include "Engine/Engine.h"
#include "Engine/GameInstance.h"
#include "Engine/World.h"
#include "GAS/Attributes/ASHealthAttributeSet.h"
#include "GameFramework/WorldSettings.h"
#include "GameFramework/ProjectileMovementComponent.h"
#include "Items/Combat/ASWeaponProjectile.h"
#include "Items/Combat/ASWeaponAttackExecution.h"
#include "Items/Data/ASItemDefinition.h"
#include "GameplayEffect.h"
#include "MassEntityConfigAsset.h"
#include "MassEntitySubsystem.h"
#include "MassSimulationSubsystem.h"
#include "Mass/Monster/Data/ASMassMonsterFragments.h"
#include "Mass/Monster/Element/ASMassElementStatusFragment.h"
#include "Mass/Monster/Element/ASMassElementStatusSubsystem.h"
#include "Mass/Monster/Subsystems/ASMassMonsterSubsystem.h"
#include "Mass/Monster/Traits/ASMassMonsterTrait.h"
#include "Skills/ASSkillTags.h"
#include "Skills/Projectile/ASSkillProjectileActor.h"
#include "Misc/ScopeExit.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FASMassSafeCombatTest,
	"ApocalypseSurvival.Combat.MassBusyHitsAreDeferred",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FASMassSafeCombatTest::RunTest(const FString& Parameters)
{
	UGameInstance* Instance = NewObject<UGameInstance>(GEngine);
	Instance->InitializeStandalone(FName(TEXT("MassSafeCombatTest")));
	UWorld* World = Instance->GetWorld();
	World->InitializeActorsForPlay(FURL());
	World->GetWorldSettings()->NotifyBeginPlay();
	World->GetSubsystem<UMassSimulationSubsystem>()->PauseSimulation();
	UASCombatTargetSubsystem* Combat = World->GetSubsystem<UASCombatTargetSubsystem>();
	UASMassMonsterSubsystem* Monsters = World->GetSubsystem<UASMassMonsterSubsystem>();
	FMassEntityManager& Manager = World->GetSubsystem<UMassEntitySubsystem>()->GetMutableEntityManager();
	UMassEntityConfigAsset* Config = NewObject<UMassEntityConfigAsset>(Instance);
	Config->GetMutableConfig().AddTrait(*NewObject<UASMassMonsterTrait>(Config));
	TArray<FMassEntityHandle> Entities;
	const FTransform SpawnTransform(FVector(100.0f, 0.0f, 200.0f));
	Monsters->SpawnMonsters(*Config, MakeArrayView(&SpawnTransform, 1), EASMassMonsterWorldBehavior::NightAssault, Entities);
	if (!TestEqual(TEXT("One real Mass monster is spawned"), Entities.Num(), 1))
	{
		Instance->Shutdown();
		GEngine->DestroyWorldContext(World);
		World->DestroyWorld(false);
		return false;
	}
	const FMassEntityHandle Target = Entities[0];
	UGameplayEffect* Effect = NewObject<UGameplayEffect>();
	FGameplayEffectSpecHandle Spec(new FGameplayEffectSpec(Effect, FGameplayEffectContextHandle(), 1.0f));
	Spec.Data->SetSetByCallerMagnitude(ASGameplayTags::Data_Damage, -20.0f);
	const TArray<FGameplayEffectSpecHandle> Specs = { Spec };
	auto AdvanceTimers = [World]()
	{
		++GFrameCounter;
		World->Tick(LEVELTICK_All, 0.05f);
		++GFrameCounter;
		World->Tick(LEVELTICK_All, 0.05f);
	};

	for (EASCombatTargetShape Shape : { EASCombatTargetShape::Radius, EASCombatTargetShape::Cone, EASCombatTargetShape::Segment })
	{
		Manager.GetFragmentDataChecked<FASMassMonsterHealthFragment>(Target).CurrentHealth = 100.0f;
		FASCombatTargetQuery Query;
		Query.Shape = Shape;
		Query.Domain = EASCombatTargetDomain::MassOnly;
		Query.SearchOrigin = FVector(0.0f, 0.0f, 200.0f);
		Query.EndLocation = FVector(200.0f, 0.0f, 200.0f);
		Query.Direction = FVector::ForwardVector;
		Query.SearchRadius = Shape == EASCombatTargetShape::Segment ? 35.0f : 300.0f;
		Query.AngleDegrees = 60.0f;
		int32 Calls = 0;
		int32 Hits = 0;
		FTimerHandle Pending;
		{
			auto Scope = Manager.NewProcessingScope();
			TestEqual(TEXT("The unsafe direct mutation remains blocked"), Combat->ResolveAndApply(Query, Specs).NonActorHitCount, 0);
			FTimerDelegate Callback = FTimerDelegate::CreateLambda([&]()
			{
				TestFalse(TEXT("Deferred hit runs outside Mass processing"), Manager.IsProcessing());
				++Calls;
				Hits += Combat->ResolveAndApply(Query, Specs).NonActorHitCount;
			});
			TestTrue(TEXT("A busy Mass phase defers the hit"), Combat->DeferUntilMassIdle(Pending, Callback));
			Combat->DeferUntilMassIdle(Pending, Callback);
			TestEqual(TEXT("No callback executes inside the processing scope"), Calls, 0);
		}
		AdvanceTimers();
		TestEqual(TEXT("Repeated requests share one pending callback"), Calls, 1);
		TestEqual(TEXT("Deferred attack hits the monster once"), Hits, 1);
		TestEqual(TEXT("Deferred attack removes exactly 20 health"), Manager.GetFragmentDataChecked<FASMassMonsterHealthFragment>(Target).CurrentHealth, 80.0f);
	}

	int32 CancelledCalls = 0;
	FTimerHandle CancelledTimer;
	{
		auto Scope = Manager.NewProcessingScope();
		Combat->DeferUntilMassIdle(CancelledTimer, FTimerDelegate::CreateLambda([&]() { ++CancelledCalls; }));
		World->GetTimerManager().ClearTimer(CancelledTimer);
	}
	AdvanceTimers();
	TestEqual(TEXT("Cancelled attacks cannot execute a stale callback"), CancelledCalls, 0);

	Manager.GetFragmentDataChecked<FASMassMonsterHealthFragment>(Target).CurrentHealth = 100.0f;
	AASSkillProjectileActor* Projectile = World->SpawnActorDeferred<AASSkillProjectileActor>(
		AASSkillProjectileActor::StaticClass(), FTransform(FVector(0.0f, 0.0f, 200.0f)));
	Projectile->InitProjectile(Spec, nullptr, FVector::ForwardVector, 1000.0f, 5000.0f, 0, false);
	Projectile->FinishSpawning(FTransform(FVector(0.0f, 0.0f, 200.0f)));
	TestTrue(TEXT("Projectile ticks depend on all Mass phases"), Projectile->PrimaryActorTick.GetPrerequisites().Num() >= static_cast<int32>(EMassProcessingPhase::MAX));
	{
		auto Scope = Manager.NewProcessingScope();
		Projectile->SetActorLocation(FVector(200.0f, 0.0f, 200.0f));
		Projectile->Tick(0.05f);
		TestEqual(TEXT("The projectile does not mutate a busy entity"), Manager.GetFragmentDataChecked<FASMassMonsterHealthFragment>(Target).CurrentHealth, 100.0f);
		++GFrameCounter;
		World->GetTimerManager().Tick(0.05f);
		++GFrameCounter;
		World->GetTimerManager().Tick(0.05f);
		TestEqual(TEXT("A retry stays pending if Mass is still busy"), Manager.GetFragmentDataChecked<FASMassMonsterHealthFragment>(Target).CurrentHealth, 100.0f);
	}
	AdvanceTimers();
	TestEqual(TEXT("The projectile retains its swept segment until damage can be applied"), Manager.GetFragmentDataChecked<FASMassMonsterHealthFragment>(Target).CurrentHealth, 80.0f);
	AdvanceTimers();
	TestEqual(TEXT("The same projectile does not apply damage twice"), Manager.GetFragmentDataChecked<FASMassMonsterHealthFragment>(Target).CurrentHealth, 80.0f);

	Manager.GetFragmentDataChecked<FASMassMonsterHealthFragment>(Target).CurrentHealth = 100.0f;
	Projectile = World->SpawnActorDeferred<AASSkillProjectileActor>(AASSkillProjectileActor::StaticClass(), FTransform(FVector(0.0f, 0.0f, 200.0f)));
	Projectile->InitProjectile(Spec, nullptr, FVector::ForwardVector, 1000.0f, 5000.0f, 0, false);
	Projectile->FinishSpawning(FTransform(FVector(0.0f, 0.0f, 200.0f)));
	{
		auto Scope = Manager.NewProcessingScope();
		Projectile->SetActorLocation(FVector(200.0f, 0.0f, 200.0f));
		FHitResult Stop;
		Stop.ImpactPoint = Projectile->GetActorLocation();
		Projectile->FindComponentByClass<UProjectileMovementComponent>()->StopSimulating(Stop);
		TestFalse(TEXT("A stopped projectile waits for its pending hit before destruction"), Projectile->IsActorBeingDestroyed());
	}
	AdvanceTimers();
	TestEqual(TEXT("Stopping against a wall does not discard the final hit segment"), Manager.GetFragmentDataChecked<FASMassMonsterHealthFragment>(Target).CurrentHealth, 80.0f);

	Manager.GetFragmentDataChecked<FASMassMonsterHealthFragment>(Target).CurrentHealth = 100.0f;
	FASCombatTargetQuery TargetQuery;
	TargetQuery.SearchRadius = 1000.0f;
	TargetQuery.Domain = EASCombatTargetDomain::MassOnly;
	FASCombatTargetRef TargetRef;
	TestTrue(TEXT("The homing projectile resolves its Mass target"), Combat->FindBestTarget(TargetQuery, TargetRef));
	AASWeaponProjectile* Homing = World->SpawnActorDeferred<AASWeaponProjectile>(AASWeaponProjectile::StaticClass(), FTransform(FVector(0.0f, 0.0f, 200.0f)));
	Homing->InitHoming(Specs, nullptr, TargetRef, 1000.0f);
	Homing->FinishSpawning(FTransform(FVector(0.0f, 0.0f, 200.0f)));
	TestTrue(TEXT("Homing refresh and impact wait for Mass phases"), Homing->PrimaryActorTick.GetPrerequisites().Num() >= static_cast<int32>(EMassProcessingPhase::MAX));
	AdvanceTimers();
	TestEqual(TEXT("The homing projectile applies damage to its target"), Manager.GetFragmentDataChecked<FASMassMonsterHealthFragment>(Target).CurrentHealth, 80.0f);
	Instance->Shutdown();
	GEngine->DestroyWorldContext(World);
	World->DestroyWorld(false);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FASMunitionsTest, "ApocalypseSurvival.Combat.AmmoImpactEffects",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FASMunitionsTest::RunTest(const FString& Parameters)
{
	UGameInstance* Instance = NewObject<UGameInstance>(GEngine);
	Instance->InitializeStandalone(FName(TEXT("AmmoImpactTest")));
	UWorld* World = Instance->GetWorld();
	ON_SCOPE_EXIT
	{
		Instance->Shutdown();
		GEngine->DestroyWorldContext(World);
		World->DestroyWorld(false);
	};
	World->InitializeActorsForPlay(FURL());
	World->GetWorldSettings()->NotifyBeginPlay();
	World->GetSubsystem<UMassSimulationSubsystem>()->PauseSimulation();
	auto* Combat = World->GetSubsystem<UASCombatTargetSubsystem>();
	auto* Monsters = World->GetSubsystem<UASMassMonsterSubsystem>();
	FMassEntityManager& Manager = World->GetSubsystem<UMassEntitySubsystem>()->GetMutableEntityManager();
	auto* Config = NewObject<UMassEntityConfigAsset>(Instance);
	Config->GetMutableConfig().AddTrait(*NewObject<UASMassMonsterTrait>(Config));
	const FTransform SpawnTransforms[] = {FTransform(FVector(100, 0, 200)),
		FTransform(FVector(100, 150, 200)), FTransform(FVector(100, 600, 200))};
	TArray<FMassEntityHandle> Entities;
	Monsters->SpawnMonsters(*Config, MakeArrayView(SpawnTransforms), EASMassMonsterWorldBehavior::NightAssault, Entities);
	if (!TestEqual(TEXT("The direct, nearby, and distant monsters are available"), Entities.Num(), 3)) return false;
	for (const FMassEntityHandle Entity : Entities)
	{
		Manager.GetFragmentDataChecked<FASMassMonsterHealthFragment>(Entity).CurrentHealth = 100.f;
	}
	auto& DirectHealth = Manager.GetFragmentDataChecked<FASMassMonsterHealthFragment>(Entities[0]);
	auto& NearbyHealth = Manager.GetFragmentDataChecked<FASMassMonsterHealthFragment>(Entities[1]);
	auto& DistantHealth = Manager.GetFragmentDataChecked<FASMassMonsterHealthFragment>(Entities[2]);
	auto& DirectStatus = Manager.GetFragmentDataChecked<FASMassElementStatusFragment>(Entities[0]);
	const auto& NearbyStatus = Manager.GetFragmentDataChecked<FASMassElementStatusFragment>(Entities[1]);

	FASCombatTargetQuery Query;
	Query.Shape = EASCombatTargetShape::Segment;
	Query.Domain = EASCombatTargetDomain::MassOnly;
	Query.SearchOrigin = FVector(0, 0, 200);
	Query.EndLocation = FVector(200, 0, 200);
	Query.SearchRadius = 20.f;
	Query.MaxTargets = 1;
	Query.Instigator = World->SpawnActor<AActor>();
	UGameplayEffect* Effect = NewObject<UGameplayEffect>();
	FGameplayModifierInfo& HealthModifier = Effect->Modifiers.AddDefaulted_GetRef();
	HealthModifier.Attribute = UASHealthAttributeSet::GetHealthAttribute();
	HealthModifier.ModifierOp = EGameplayModOp::Additive;
	FSetByCallerFloat DamageMagnitude;
	DamageMagnitude.DataTag = ASGameplayTags::Data_Damage;
	HealthModifier.ModifierMagnitude = FGameplayEffectModifierMagnitude(DamageMagnitude);
	FGameplayEffectSpecHandle Spec(new FGameplayEffectSpec(Effect, FGameplayEffectContextHandle(), 1.f));
	Spec.Data->SetSetByCallerMagnitude(ASGameplayTags::Data_Damage, -20.f);
	const FGameplayEffectSpecHandle Specs[] = {Spec};

	const FString Prefix(TEXT("/Game/ApocalypseSurvival/Items/Definitions/PDA_Item_Ammo_"));
	const auto ImpactFor = [this, &Prefix](const TCHAR* Suffix, EASElement Expected)
	{
		FASWeaponAttackExecutionContext Attack;
		Attack.Ammo = LoadObject<UASItemDefinition>(nullptr, *(Prefix + Suffix));
		TestNotNull(TEXT("The authored ammo asset loads"), Attack.Ammo.Get());
		const FASCombatImpactContext Impact = Attack.MakeBaseImpactContext();
		TestTrue(TEXT("The asset supplies the intended attack element"), Impact.Element == Expected);
		return Impact;
	};

	const FASCombatImpactContext Explosive = ImpactFor(TEXT("Explosive"), EASElement::Fire);
	TestTrue(TEXT("An explosive round requests the visual for its blast"), Explosive.RequestsAmmoVisual());
	FASCombatImpactContext PelletAfterBlast = Explosive;
	PelletAfterBlast.AmmoSplashRadius = 0.f;
	TestFalse(TEXT("A later pellet does not replay the blast"), PelletAfterBlast.RequestsAmmoVisual());
	FASCombatImpactContext SkillImpact;
	SkillImpact.Element = EASElement::Fire;
	TestFalse(TEXT("Matching skill elements do not request ammunition visuals"), SkillImpact.RequestsAmmoVisual());
	FASCombatTargetHitSet HitTargets;
	TestEqual(TEXT("Splash only records the direct projectile hit"),
		Combat->ResolveAndApply(Query, Specs, Explosive, &HitTargets).GetTotalHitCount(), 1);
	TestEqual(TEXT("The direct target does not take its own explosion"), DirectHealth.CurrentHealth, 80.f);
	TestTrue(TEXT("The nearby victim takes the authored splash damage"),
		FMath::IsNearlyEqual(NearbyHealth.CurrentHealth, 100.f - 20.f * Explosive.AmmoSplashDamageMultiplier));
	TestTrue(TEXT("The explosive ammo supplies splash settings"), Explosive.HasAmmoSplash());
	TestEqual(TEXT("The distant victim is unaffected"), DistantHealth.CurrentHealth, 100.f);
	TestTrue(TEXT("The direct target burns"), DirectStatus.BurnEndTimeSeconds > 0.0);
	TestEqual(TEXT("The splash victim does not burn"), NearbyStatus.BurnEndTimeSeconds, 0.0);
	TestEqual(TEXT("An already-hit projectile cannot explode again"),
		Combat->ResolveAndApply(Query, Specs, Explosive, &HitTargets).GetTotalHitCount(), 0);

	DirectHealth.CurrentHealth = 100.f;
	Combat->ResolveAndApply(Query, Specs, ImpactFor(TEXT("Shock"), EASElement::Light));
	TestEqual(TEXT("Shock marks after the triggering damage"), DirectHealth.CurrentHealth, 80.f);
	TestTrue(TEXT("Shock marks the target"), DirectStatus.MarkedEndTimeSeconds > 0.0);
	Combat->ResolveAndApply(Query, Specs);
	const auto* Settings = GetDefault<UASCombatImpactSettings>();
	TestTrue(TEXT("Marked targets take more follow-up damage"),
		FMath::IsNearlyEqual(DirectHealth.CurrentHealth, 80.f - 20.f * Settings->MarkedDamageTakenMultiplier));

	DirectHealth.CurrentHealth = 100.f;
	DirectStatus.MarkedEndTimeSeconds = 0.0;
	const TGuardValue<float> ForceLegacyFreeze(GetMutableDefault<UASCombatImpactSettings>()->HardCCChance, 1.f);
	const FASCombatImpactContext Cryo = ImpactFor(TEXT("Cryo"), EASElement::Ice);
	const double Now = World->GetTimeSeconds();
	Combat->ResolveAndApply(Query, Specs, Cryo);
	const auto& Reaction = Manager.GetFragmentDataChecked<FASMassMonsterHitReactionFragment>(Entities[0]);
	TestTrue(TEXT("Cryo slows a normal monster immediately"), DirectStatus.GetMoveSpeedMultiplier(Now) < 1.0f);
	TestEqual(TEXT("Cryo's slow expires"), DirectStatus.GetMoveSpeedMultiplier(DirectStatus.AmmoSlowEndTimeSeconds), 1.0f);
	TestEqual(TEXT("Cryogenic ammunition does not apply the legacy freeze"), DirectStatus.FrozenEndTimeSeconds, 0.0);
	TestFalse(TEXT("The slow does not stop normal monster control"), Reaction.IsControlActive(Now));

	auto* CorrosiveAmmo = LoadObject<UASItemDefinition>(nullptr, *(Prefix + TEXT("Corrosive")));
	if (!TestNotNull(TEXT("The corrosive item loads"), CorrosiveAmmo)) return false;
	TestTrue(TEXT("Corrosive has a configured stun chance"), CorrosiveAmmo->AmmoControl.StunChance > 0.0f);
	FASCombatImpactContext Corrosive = ImpactFor(TEXT("Corrosive"), EASElement::Dark);
	Corrosive.AmmoControl.StunChance = 0.0f;
	Combat->ResolveAndApply(Query, Specs, Corrosive);
	TestFalse(TEXT("A failed stun roll preserves control"), Reaction.IsControlActive(Now));
	Corrosive.AmmoControl.StunChance = 1.0f;
	Combat->ResolveAndApply(Query, Specs, Corrosive);
	TestTrue(TEXT("A successful corrosive roll stops control immediately"), Reaction.IsControlActive(Now));
	TestTrue(TEXT("A corrosive stun interrupts with the strong hit reaction"),
		Reaction.Reaction == EASResolvedHitReaction::StrongStagger);
	const double StunEnd = Reaction.ReactionEndTimeSeconds;
	TestTrue(TEXT("The stun uses the round's authored duration"),
		FMath::IsNearlyEqual(StunEnd - Now, static_cast<double>(Corrosive.AmmoControl.Duration)));
	TestTrue(TEXT("After the stun there is a reapply cooldown"), DirectStatus.NextAmmoStunTimeSeconds > StunEnd);
	const uint8 StunSequence = Reaction.ReactionSequence;
	Combat->ResolveAndApply(Query, Specs, Corrosive);
	TestEqual(TEXT("Another shot cannot replay the stun during the cooldown"), Reaction.ReactionSequence, StunSequence);
	TestEqual(TEXT("Corrosive keeps the same normal hit damage"), DirectHealth.CurrentHealth, 20.f);
	TestEqual(TEXT("Corrosive does not weaken the target"), DirectStatus.WeakenedEndTimeSeconds, 0.0);

	AActor* ActorTarget = World->SpawnActor<AActor>();
	auto* ActorASC = NewObject<UAbilitySystemComponent>(ActorTarget);
	ActorTarget->AddInstanceComponent(ActorASC);
	ActorASC->RegisterComponent();
	ActorASC->InitAbilityActorInfo(ActorTarget, ActorTarget);
	auto* ActorHealth = NewObject<UASHealthAttributeSet>(ActorTarget);
	ActorASC->AddAttributeSetSubobject(ActorHealth);
	Combat->ApplyEffectSpecsToActor(Specs, ActorTarget, Corrosive);
	TestEqual(TEXT("An Actor target takes the normal hit damage"), ActorHealth->GetHealth(), 80.f);
	TestFalse(TEXT("An Actor target does not receive the weakened tag from the round"),
		ActorASC->HasMatchingGameplayTag(ASGameplayTags::Debuff_Element_Weakened));

	UASElementStatusLibrary::ApplyElementStatusToMass(Manager, Entities[0], EASElement::Dark,
		EASStaggerResistance::Normal, World->GetTimeSeconds());
	TestTrue(TEXT("The default dark effect can still weaken"), DirectStatus.WeakenedEndTimeSeconds > 0.0);

	const FASTargetHandle BurnSource{123, 1};
	DirectHealth.LastDamageInstigator = BurnSource;
	UASElementStatusLibrary::ApplyElementStatusToMass(Manager, Entities[0], Explosive.Element,
		EASStaggerResistance::Normal, World->GetTimeSeconds());
	DirectHealth.LastDamageInstigator = FASTargetHandle();
	DirectHealth.CurrentHealth = 1.f;
	DirectStatus.NextBurnTickTimeSeconds = World->GetTimeSeconds();
	World->GetSubsystem<UASMassElementStatusSubsystem>()->Tick(0.0f);
	TestEqual(TEXT("A fire tick can kill the burned monster"), DirectHealth.CurrentHealth, 0.f);
	TestTrue(TEXT("A fatal fire tick keeps credit for the source of the burn"), DirectHealth.LastDamageInstigator == BurnSource);

	return true;
}

#endif
