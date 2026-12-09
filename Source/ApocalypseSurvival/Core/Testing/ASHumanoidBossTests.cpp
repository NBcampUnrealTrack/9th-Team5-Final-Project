#if WITH_DEV_AUTOMATION_TESTS

#include "Misc/AutomationTest.h"
#include "AbilitySystemComponent.h"
#include "Characters/Enemy/ASMonsterCharacter.h"
#include "Characters/Enemy/AI/ASMonsterAIController.h"
#include "Characters/Enemy/Components/ASMonsterTargetingComponent.h"
#include "GameFramework/PlayerController.h"
#include "Characters/Enemy/ASMonsterAttackIndicatorActor.h"
#include "Characters/Enemy/ASMonsterIndicatorGroundProjection.h"
#include "Characters/Enemy/ASMonsterTelegraphMeshComponent.h"
#include "Characters/Enemy/Components/ASMonsterCombatComponent.h"
#include "Characters/Enemy/Data/ASHumanoidBossPatternSet.h"
#include "Characters/Enemy/Data/ASMonsterAttackIndicatorSettings.h"
#include "Characters/Enemy/Data/ASMonsterTags.h"
#include "Characters/Enemy/Data/ASBossSpiderPatternSet.h"
#include "Characters/Enemy/Data/ASMonsterDefinition.h"
#include "Characters/Player/ASPlayerCharacter.h"
#include "Characters/Enemy/Animation/ASHumanoidBossAnimInstance.h"
#include "Components/CapsuleComponent.h"
#include "Components/DecalComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Core/Framework/ASGameMode.h"
#include "Core/Framework/ASPlayerState.h"
#include "Engine/Engine.h"
#include "Engine/GameInstance.h"
#include "Engine/World.h"
#include "Engine/StaticMeshActor.h"
#include "Engine/StaticMesh.h"
#include "Engine/SkeletalMesh.h"
#include "Animation/Skeleton.h"
#include "Materials/MaterialInterface.h"
#include "Materials/Material.h"
#include "Animation/AnimBlueprintGeneratedClass.h"
#include "EngineUtils.h"
#include "GameFramework/WorldSettings.h"
#include "GAS/Attributes/ASHealthAttributeSet.h"
#include "GAS/ASAbilityTags.h"
#include "GameplayEffect.h"
#include "GAS/Characters/Enemies/Abilities/ASHumanoidBossMeleeAbility.h"
#include "TimerManager.h"
#include "Animation/AnimMontage.h"
#include "Animation/AnimSequence.h"
#include "Curves/CurveVector.h"
#include "GAS/Characters/Enemies/Abilities/ASHumanoidBossLeapAbility.h"
#include "Characters/Enemy/Components/ASHumanoidBossPhaseComponent.h"
#include "GAS/Attributes/ASCombatAttributeSet.h"
#include "GAS/Characters/Enemies/Abilities/ASHumanoidBossComboAbility.h"
#include "Core/Combat/ASCombatTargetSubsystem.h"
#include "Skills/ASSkillTags.h"
#include "Characters/Enemy/AI/ASMonsterAIController.h"
#include "BrainComponent.h"
#include "GAS/Characters/Enemies/Abilities/ASHumanoidBossChargeAbility.h"
#include "GAS/Characters/Enemies/Abilities/ASBossSpiderPresentationTags.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "UObject/UnrealType.h"

namespace
{
void EndHumanoidFixtureActors(UWorld* World)
{
	// End components while their world and game instance still exist, before later test ticks can collect them.
	World->BeginTearingDown();
	for (TActorIterator<AActor> Actor(World); Actor; ++Actor) Actor->RouteEndPlay(EEndPlayReason::Quit);
}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FASHumanoidBossFoundationTest,
	"ApocalypseSurvival.Boss.Humanoid.ScheduleAndConfig",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FASHumanoidBossFoundationTest::RunTest(const FString& Parameters)
{
	UWorld* World = UWorld::CreateWorld(EWorldType::Game, false);
	AASGameMode* Mode = World->SpawnActor<AASGameMode>();
	if (!TestNotNull(TEXT("Game mode"), Mode)) { World->DestroyWorld(false); return false; }
	Mode->BossDays = {3, 5};
	const auto Legacy = Mode->BossClass.ToSoftObjectPath();
	const TSoftClassPtr<AASMonsterCharacter> Human(FSoftObjectPath(TEXT("/Game/ApocalypseSurvival/Characters/Enemy/HumanoidBoss/BP_HumanoidBoss.BP_HumanoidBoss_C")));
	TestEqual(TEXT("Legacy boss remains configured"), Mode->GetBossClassForDay(3).ToSoftObjectPath(), Legacy);
	TestEqual(TEXT("Day five defaults to humanoid"), Mode->GetBossClassForDay(5).ToSoftObjectPath(), Human.ToSoftObjectPath());
	if (auto* GameModeClass = LoadClass<AASGameMode>(nullptr, TEXT("/Game/ApocalypseSurvival/Core/Framework/BP_GameMode.BP_GameMode_C")))
		TestEqual(TEXT("Saved game mode selects humanoid on day five"), GameModeClass->GetDefaultObject<AASGameMode>()->GetBossClassForDay(5).ToSoftObjectPath(), Human.ToSoftObjectPath());
	else AddError(TEXT("Saved game mode is missing"));
	Mode->BossClassOverrides.Add(5, Human);
	TestEqual(TEXT("Day five selects humanoid"), Mode->GetBossClassForDay(5).ToSoftObjectPath(), Human.ToSoftObjectPath());
	TestEqual(TEXT("Other boss day is unchanged"), Mode->GetBossClassForDay(3).ToSoftObjectPath(), Legacy);
	Mode->BossClassOverrides.Add(7, Human);
	TestTrue(TEXT("Override cannot add an unscheduled boss night"), Mode->GetBossClassForDay(7).IsNull());
	TestTrue(TEXT("Last boss day remains final"), Mode->IsFinalBossDay(5));
	Mode->BossClassOverrides.Add(5, TSoftClassPtr<AASMonsterCharacter>());
	TestEqual(TEXT("Empty override uses shared boss"), Mode->GetBossClassForDay(5).ToSoftObjectPath(), Legacy);
	FASHumanoidBossMeleeConfig Config;
	TestFalse(TEXT("Missing damage effect is rejected"), Config.IsValid());
	Config.DamageEffectClass = UGameplayEffect::StaticClass();
	TestTrue(TEXT("Default timings and hit geometry are valid"), Config.IsValid());
	Config.RecoveryTime = -1.0f;
	TestFalse(TEXT("Negative recovery is rejected"), Config.IsValid());
	Config.RecoveryTime = 0.55f;
	Config.WindupTime = 0.0f;
	TestFalse(TEXT("Instant attacks cannot bypass danger area windup"), Config.IsValid());
	World->DestroyWorld(false);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FASHumanoidBossCombatTest,
	"ApocalypseSurvival.Boss.Humanoid.SingleHitAndCancellation",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FASHumanoidBossCombatTest::RunTest(const FString& Parameters)
{
	UGameInstance* Instance = NewObject<UGameInstance>(GEngine);
	Instance->InitializeStandalone(FName(TEXT("HumanoidBossTest")));
	UWorld* World = Instance->GetWorld();
	World->InitializeActorsForPlay(FURL());
	World->GetWorldSettings()->NotifyBeginPlay();
	AStaticMeshActor* Floor = World->SpawnActor<AStaticMeshActor>(FVector(0.0f, 0.0f, -50.0f), FRotator::ZeroRotator);
	Floor->GetStaticMeshComponent()->SetMobility(EComponentMobility::Movable);
	Floor->GetStaticMeshComponent()->SetStaticMesh(LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Cube.Cube")));
	Floor->GetStaticMeshComponent()->SetCollisionProfileName(TEXT("BlockAll"));
	Floor->GetStaticMeshComponent()->SetCollisionResponseToChannel(FASMonsterIndicatorGroundProjection::GroundTraceChannel, ECR_Block);
	Floor->SetActorScale3D(FVector(20.0f, 20.0f, 1.0f));
	UClass* BossClass = LoadClass<AASMonsterCharacter>(nullptr, TEXT("/Game/ApocalypseSurvival/Characters/Enemy/HumanoidBoss/BP_HumanoidBoss.BP_HumanoidBoss_C"));
	UClass* PlayerClass = LoadClass<AASPlayerCharacter>(nullptr, TEXT("/Game/ApocalypseSurvival/Characters/Player/BluePrints/BP_PlayerCharacter_Jaei.BP_PlayerCharacter_Jaei_C"));
	if (!TestNotNull(TEXT("Authored boss class"), BossClass) || !TestNotNull(TEXT("Player class"), PlayerClass))
	{
		EndHumanoidFixtureActors(World); Instance->Shutdown(); GEngine->DestroyWorldContext(World); World->DestroyWorld(false); return false;
	}
	FActorSpawnParameters Spawn;
	Spawn.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	AASPlayerState* State = World->SpawnActor<AASPlayerState>();
	AASPlayerCharacter* Player = World->SpawnActor<AASPlayerCharacter>(PlayerClass, FVector(180.0f, 0.0f, 100.0f), FRotator::ZeroRotator, Spawn);
	Player->SetPlayerState(State);
	Player->OnRep_PlayerState();
	UAbilitySystemComponent* PlayerASC = State->GetAbilitySystemComponent();
	PlayerASC->SetNumericAttributeBase(UASHealthAttributeSet::GetMaxHealthAttribute(), 100.0f);
	PlayerASC->SetNumericAttributeBase(UASHealthAttributeSet::GetHealthAttribute(), 100.0f);
	uint64 FrameNumber = GFrameCounter;
	const auto Advance = [&](float Delta)
	{
		TGuardValue<uint64> Frame(GFrameCounter, ++FrameNumber);
		World->GetTimerManager().Tick(Delta);
	};
	// Use a transient fixture so designer balance/presentation edits do not change this timing test.
	UASMonsterDefinition* Fixture = DuplicateObject<UASMonsterDefinition>(BossClass->GetDefaultObject<AASMonsterCharacter>()->GetMonsterDefinition(), World);
	Fixture->InitialAttributes.AttackPower = 15.0f;
	Fixture->PatternSet = DuplicateObject<UASMonsterPatternSet>(Fixture->PatternSet, Fixture);
	Fixture->PatternSet->PatternEntries.Reset();
	FASMonsterPatternEntry& Entry = Fixture->PatternSet->PatternEntries.AddDefaulted_GetRef();
	Entry.PatternId = ASHumanoidBossTags::GetBasicMeleeTag();
	Entry.AbilityClass = UASHumanoidBossMeleeAbility::StaticClass();
	Entry.MaxRange = 500.0f;
	Entry.RuntimeConfig.InitializeAs<FASHumanoidBossMeleeConfig>();
	Entry.Cooldown = 0; Entry.RuntimeConfig.GetMutable<FASHumanoidBossMeleeConfig>().RecoveryTime = 0.3f;
	Entry.RuntimeConfig.GetMutable<FASHumanoidBossMeleeConfig>().DamageEffectClass = LoadClass<UGameplayEffect>(nullptr, TEXT("/Game/ApocalypseSurvival/Skills/Effect/GE_Damage.GE_Damage_C"));
	const auto SpawnBoss = [&]()
	{
		const FTransform Transform(FVector(0.0f, 0.0f, 410.0f));
		auto* NewBoss = World->SpawnActorDeferred<AASMonsterCharacter>(BossClass, Transform, nullptr, nullptr, ESpawnActorCollisionHandlingMethod::AlwaysSpawn);
		FindFProperty<FObjectProperty>(AASMonsterCharacter::StaticClass(), TEXT("MonsterDefinition"))->SetObjectPropertyValue_InContainer(NewBoss, Fixture);
		NewBoss->FinishSpawning(Transform);
		return NewBoss;
	};
	AASMonsterCharacter* Boss = SpawnBoss();
	TestTrue(TEXT("Boss initializes from authored definition"), Boss->IsMonsterInitialized());
	for (const float Distance : {499.0f, 500.0f, 501.0f})
	{
		Player->SetActorLocation(Boss->GetActorLocation() + FVector(Distance, 0, 0));
		TestEqual(TEXT("Basic selection uses center distance at the 5m boundary"), Boss->GetCombatComponent()->IsTargetInPatternRangeById(Entry.PatternId, Player), Distance <= 500);
	}
	Player->SetActorLocation(Boss->GetActorLocation() + FVector(501, 0, 0));
	const float OldRadius = Boss->GetCapsuleComponent()->GetUnscaledCapsuleRadius();
	Boss->GetCapsuleComponent()->SetCapsuleRadius(200);
	TestFalse(TEXT("Larger boss capsule does not extend the 5m casting range"), Boss->GetCombatComponent()->IsTargetInPatternRangeById(Entry.PatternId, Player));
	Boss->GetCapsuleComponent()->SetCapsuleRadius(OldRadius);
	float Acceptance = 0;
	TestTrue(TEXT("AI approach range is available"), Boss->GetCombatComponent()->TryGetAutonomousPatternApproachRange(Acceptance, Player));
	TestTrue(TEXT("AI stops 1m inside the center-based cast boundary"), FMath::IsNearlyEqual(Acceptance + Boss->GetCapsuleComponent()->GetScaledCapsuleRadius() + Player->GetCapsuleComponent()->GetScaledCapsuleRadius(), 400));
	const float PlannedDistance = Acceptance + Boss->GetCapsuleComponent()->GetScaledCapsuleRadius() + Player->GetCapsuleComponent()->GetScaledCapsuleRadius();
	Player->SetActorLocation(Boss->GetActorLocation() + FVector(PlannedDistance + 50, 0, 0));
	TestTrue(TEXT("Early path completion by 50cm still leaves a castable target"), Boss->GetCombatComponent()->IsTargetInPatternRangeById(Entry.PatternId, Player));
	Entry.MaxRange = 1500;
	auto* RangedBoss = SpawnBoss();
	TestTrue(TEXT("Long-range approach is available"), RangedBoss->GetCombatComponent()->TryGetAutonomousPatternApproachRange(Acceptance, Player));
	const float RangedDistance = Acceptance + RangedBoss->GetCapsuleComponent()->GetScaledCapsuleRadius() + Player->GetCapsuleComponent()->GetScaledCapsuleRadius();
	TestTrue(TEXT("15m skill approaches to 14m"), FMath::IsNearlyEqual(RangedDistance, 1400));
	Player->SetActorLocation(RangedBoss->GetActorLocation() + FVector(RangedDistance + 50, 0, 0));
	TestTrue(TEXT("Long-range skill remains usable with path tolerance"), RangedBoss->GetCombatComponent()->IsTargetInPatternRangeById(Entry.PatternId, Player));
	RangedBoss->Destroy(); Entry.MaxRange = 500;
	Player->SetActorLocation(FVector(180, 0, 100));
	TestTrue(TEXT("Basic attack starts"), Boss->GetCombatComponent()->TryRequestAttack(Player));
	const auto FindIndicator = [World]() -> AASMonsterAttackIndicatorActor*
	{
		for (TActorIterator<AASMonsterAttackIndicatorActor> It(World); It; ++It)
			if (!It->IsActorBeingDestroyed()) return *It;
		return nullptr;
	};
	AASMonsterAttackIndicatorActor* Indicator = FindIndicator();
	if (TestNotNull(TEXT("Windup creates replicated danger area"), Indicator))
	{
		TestTrue(TEXT("Other clients receive indicator"), Indicator->GetIsReplicated());
		TestEqual(TEXT("Indicator shape matches cone hit"), Indicator->GetShape(), EASMonsterAttackIndicatorShape::Sector);
		TestEqual(TEXT("Indicator radius matches damage radius"), Indicator->GetRadius(), 250.0f);
		TestEqual(TEXT("Indicator angle matches damage angle"), Indicator->GetAngleDegrees(), 100.0f);
		TestEqual(TEXT("Indicator duration matches hit timing"), Indicator->GetDuration(), 0.65f);
		const UDecalComponent* Decal = Indicator->FindComponentByClass<UDecalComponent>();
		TestTrue(TEXT("The source decal is hidden"), Decal && !Decal->IsVisible());
		const auto* TelegraphMesh = Indicator->FindComponentByClass<UASMonsterTelegraphMeshComponent>();
		const UMaterialInterface* Material = TelegraphMesh ? TelegraphMesh->GetMaterial(0) : nullptr;
		const UMaterial* BaseMaterial = Material ? Material->GetMaterial() : nullptr;
		TestTrue(TEXT("The danger area uses the final translucency pass"),
			BaseMaterial && BaseMaterial->TranslucencyPass == MTP_AfterMotionBlur);
		TestTrue(TEXT("The danger area bypasses the shared VFX depth buffer"),
			BaseMaterial && BaseMaterial->bDisableDepthTest);
		const int32 SortPriority = GetDefault<UASMonsterAttackIndicatorSettings>()->OverlaySortPriority;
		TestTrue(TEXT("The danger area uses the configured translucency sort priority"),
			TelegraphMesh && TelegraphMesh->TranslucencySortPriority == SortPriority);
	}
	const FRotator BasicFacing = Boss->GetActorRotation();
	const FTransform BasicArea = Indicator->GetActorTransform();
	Boss->GetCharacterMovement()->Velocity = FVector(10, 0, 0);
	for (const float Side : {-150.0f, 150.0f})
	{
		Player->SetActorLocation(FVector(180, Side, 100));
		Boss->FindComponentByClass<UASHumanoidBossPhaseComponent>()->TickComponent(0.1f, LEVELTICK_All, nullptr);
		TestTrue(TEXT("Basic swing does not turn toward a strafing player"), Boss->GetActorRotation().Equals(BasicFacing, 0.1f));
		TestTrue(TEXT("Basic attack area remains at the announced transform"), Indicator->GetActorTransform().Equals(BasicArea, 0.1f));
	}
	Boss->GetCharacterMovement()->Velocity = FVector::ZeroVector;
	Player->SetActorLocation(FVector(180, 0, 100));
	// Newly scheduled timers become active on the next TimerManager tick.
	Advance(0.0f);
	Advance(0.3f);
	TestEqual(TEXT("No damage during windup"), PlayerASC->GetNumericAttribute(UASHealthAttributeSet::GetHealthAttribute()), 100.0f);
	TestNotNull(TEXT("Danger area remains during windup"), FindIndicator());
	Advance(0.5f);
	TestEqual(TEXT("Attack applies configured damage once"), PlayerASC->GetNumericAttribute(UASHealthAttributeSet::GetHealthAttribute()), 65.0f);
	TestNull(TEXT("Danger area disappears at hit"), FindIndicator());
	Advance(0.0f); Advance(0.29f);
	TestTrue(TEXT("Basic recovery still holds before 0.3 seconds"), Boss->GetCombatComponent()->IsPatternAttackActive());
	Advance(0.02f);
	TestTrue(TEXT("Basic can repeat after 0.3 seconds without a common delay"), Boss->GetCombatComponent()->CanRequestPatternById(Entry.PatternId, Player));
	Advance(1.0f);
	TestEqual(TEXT("Recovery does not repeat damage"), PlayerASC->GetNumericAttribute(UASHealthAttributeSet::GetHealthAttribute()), 65.0f);
	Boss->Destroy();
	Boss = SpawnBoss();
	TestTrue(TEXT("Second boss attack starts"), Boss->GetCombatComponent()->TryRequestAttack(Player));
	TestNotNull(TEXT("Second attack announces its area"), FindIndicator());
	Boss->GetAbilitySystemComponent()->CancelAllAbilities();
	TestNull(TEXT("Cancelled attack removes danger area immediately"), FindIndicator());
	Advance(1.5f);
	TestEqual(TEXT("Cancelled windup never deals damage"), PlayerASC->GetNumericAttribute(UASHealthAttributeSet::GetHealthAttribute()), 65.0f);
	EndHumanoidFixtureActors(World); Instance->Shutdown();
	GEngine->DestroyWorldContext(World);
	World->DestroyWorld(false);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FASHumanoidBossGiantTimingTest,
	"ApocalypseSurvival.Boss.Humanoid.GiantPresetAndTiming",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FASHumanoidBossGiantTimingTest::RunTest(const FString& Parameters)
{
	UClass* Class = LoadClass<AASMonsterCharacter>(nullptr, TEXT("/Game/ApocalypseSurvival/Characters/Enemy/HumanoidBoss/BP_HumanoidBoss.BP_HumanoidBoss_C"));
	if (!TestNotNull(TEXT("Giant blueprint"), Class)) return false;
	UWorld* World = UWorld::CreateWorld(EWorldType::Game, false);
	AASMonsterCharacter* Boss = World->SpawnActor<AASMonsterCharacter>(Class);
	TestEqual(TEXT("Giant collision half height"), Boss->GetCapsuleComponent()->GetUnscaledCapsuleHalfHeight(), 400.0f);
	TestEqual(TEXT("Giant mesh scale"), Boss->GetMesh()->GetRelativeScale3D().Z, 4.4);
	const auto* Appearance = Boss->GetMesh()->GetSkeletalMeshAsset();
	if (TestNotNull(TEXT("Mechatitan appearance loads without import redirects"), Appearance))
	{
		TestEqual(TEXT("Boss uses purchased Mechatitan mesh"), Appearance->GetPathName(), FString(TEXT("/Game/FAB/Mechatitan/Character/SK_Mechatitan.SK_Mechatitan")));
		const auto* Animation = Cast<UAnimBlueprintGeneratedClass>(Boss->GetMesh()->GetAnimClass());
		TestTrue(TEXT("Existing attack and movement animations share the appearance skeleton"), Animation && Animation->GetTargetSkeleton() == Appearance->GetSkeleton());
		TestTrue(TEXT("Mechatitan material loads"), Boss->GetMesh()->GetMaterial(0) != nullptr);
	}
	TestTrue(TEXT("Locomotion uses monster animation instance"), Boss->GetMesh()->GetAnimClass() && Boss->GetMesh()->GetAnimClass()->IsChildOf(UASHumanoidBossAnimInstance::StaticClass()));
	TArray<UStaticMeshComponent*> Components;
	Boss->GetComponents(Components);
	bool bSwordFound = false;
	for (UStaticMeshComponent* Component : Components)
	{
		if (!Component->GetName().Contains(TEXT("Greatsword"))) continue;
		bSwordFound = Component->GetStaticMesh() != nullptr;
		TestEqual(TEXT("Sword attaches to animated mesh"), Component->GetAttachParent(), static_cast<USceneComponent*>(Boss->GetMesh()));
		TestEqual(TEXT("Sword cannot block movement"), Component->GetCollisionEnabled(), ECollisionEnabled::NoCollision);
		if (const UStaticMesh* Sword = Component->GetStaticMesh())
		{
			TestEqual(TEXT("Boss uses the imported saw sword"), Sword->GetPathName(), FString(TEXT("/Game/FAB/Mechatitan/Weapons/SawSword/SM_BossSawSword.SM_BossSawSword")));
			TestEqual(TEXT("Sword uses the palm socket, not the legacy item offset"), Component->GetAttachSocketName(), FName(TEXT("HandGrip_R")));
			const FVector GripWorld = Component->GetComponentTransform().TransformPosition(FVector(7, 0, 15));
			const FVector ConfiguredGrip = Component->GetRelativeTransform().TransformPosition(FVector(7, 0, 15));
			const FVector ExpectedWorld = Boss->GetMesh()->GetSocketTransform(TEXT("HandGrip_R")).TransformPosition(ConfiguredGrip);
			TestTrue(TEXT("Sword follows the palm with its authored alignment offset"), FVector::Dist(GripWorld, ExpectedWorld) < 0.1f);
			TestFalse(TEXT("Authored sword alignment remains finite"), Component->GetRelativeTransform().ContainsNaN());
			TestTrue(TEXT("Authored sword scale remains valid"), Component->GetRelativeScale3D().GetMin() > 0 && !Component->GetRelativeScale3D().ContainsNaN());
			TestTrue(TEXT("Sword has its PBR material"), Component->GetMaterial(0) && Component->GetMaterial(0)->GetPathName().Contains(TEXT("/SawSword/M_SawSword")));
		}
	}
	TestTrue(TEXT("Greatsword mesh is configured"), bSwordFound);
	FASResolvedMonsterPatternSet Patterns;
	TestTrue(TEXT("Preset patterns resolve"), Boss->GetMonsterDefinition()->PatternSet->ResolvePatternSet(Patterns));

	for (FGameplayTag Tag : {ASHumanoidBossTags::GetBasicMeleeTag(), ASHumanoidBossTags::GetPhaseMeleeTag(false, 2)})
	{
		const FASMonsterPatternEntry* Pattern = Patterns.FindPattern(Tag);
		if (!TestNotNull(TEXT("Giant attack pattern exists"), Pattern)) continue;
		const auto* Config = Pattern->RuntimeConfig.GetPtr<FASHumanoidBossMeleeConfig>();
		if (!TestNotNull(TEXT("Giant attack has runtime settings"), Config)) continue;
		auto* Ability = NewObject<UASHumanoidBossMeleeAbility>(GetTransientPackage(), Pattern->AbilityClass);
		TestEqual(TEXT("Basic casting range is 6m"), Pattern->MaxRange, 600.0f);
		TestEqual(TEXT("Authored basics have no cooldown"), Pattern->Cooldown, 0.0f);
		TestEqual(TEXT("Authored basic damage radius is 6.5m"), Config->HitRadius, 650.0f);
		Ability->ActiveConfig = *Config;
		float Delay = 0.0f;
		TestTrue(TEXT("Authored hit notify determines hit time"), Ability->ResolveHitDelay(Delay));
		TestTrue(TEXT("Windup leaves time to dodge"), Delay > 0.0f);
		TestTrue(TEXT("Authored one-hand recovery plays the rest of the montage at its own speed"), !Config->bFitRecoveryMontageToTime
			&& FMath::IsNearlyEqual(Config->RecoveryTime, (Ability->AnimMontage->GetPlayLength() - Delay * Config->MontagePlayRate) / Config->MontagePlayRate, 0.001f));
		Ability->ActiveConfig.MontagePlayRate *= 2.0f;
		float FasterDelay = 0.0f;
		TestTrue(TEXT("Faster montage timing resolves"), Ability->ResolveHitDelay(FasterDelay));
		TestTrue(TEXT("Hit time follows playback rate"), FMath::IsNearlyEqual(FasterDelay, Delay * 0.5f));
		Ability->AnimMontage = nullptr;
		TestFalse(TEXT("Missing montage cannot silently cause timed damage"), Ability->ResolveHitDelay(FasterDelay));
	}
	World->DestroyWorld(false);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FASHumanoidBossPhaseTest,
	"ApocalypseSurvival.Boss.Humanoid.PhaseBoundariesAndGrip",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FASHumanoidBossPhaseTest::RunTest(const FString& Parameters)
{
	TestTrue(TEXT("Above 70 remains walking"), UASHumanoidBossPhaseComponent::DesiredStage(0.7001f) == EASHumanoidBossStage::OneHand);
	TestTrue(TEXT("Exactly 70 enables aggressive movement"), UASHumanoidBossPhaseComponent::DesiredStage(0.7f) == EASHumanoidBossStage::OneHandEnraged);
	TestTrue(TEXT("Above 50 retains one hand"), UASHumanoidBossPhaseComponent::DesiredStage(0.5001f) == EASHumanoidBossStage::OneHandEnraged);
	TestTrue(TEXT("Exactly 50 requests two hands"), UASHumanoidBossPhaseComponent::DesiredStage(0.5f) == EASHumanoidBossStage::TwoHand);
	TestTrue(TEXT("Configured threshold changes the two-hand boundary"), UASHumanoidBossPhaseComponent::DesiredStage(0.55f, 0.6f) == EASHumanoidBossStage::TwoHand);
	TestTrue(TEXT("Health above configured threshold remains one-handed"), UASHumanoidBossPhaseComponent::DesiredStage(0.6001f, 0.6f) == EASHumanoidBossStage::OneHandEnraged);
	TestTrue(TEXT("A lethal hit does not request transition"), UASHumanoidBossPhaseComponent::DesiredStage(0) == EASHumanoidBossStage::Dead);
	using FPhaseGate = UASHumanoidBossPhaseComponent;
	TestEqual(TEXT("A hit crossing 50 percent only takes health down to 3000 of 6000"), FPhaseGate::ClampDamageForPhaseGate(1000.0f, 3500.0f, 6000.0f, 0.5f, 3.0f, EASHumanoidBossStage::OneHandEnraged), 500.0f);
	TestEqual(TEXT("A one-shot hit is capped at the same floor"), FPhaseGate::ClampDamageForPhaseGate(9000.0f, 5000.0f, 6000.0f, 0.5f, 3.0f, EASHumanoidBossStage::OneHand), 2000.0f);
	TestEqual(TEXT("Damage above the floor is untouched"), FPhaseGate::ClampDamageForPhaseGate(100.0f, 5000.0f, 6000.0f, 0.5f, 3.0f, EASHumanoidBossStage::OneHand), 100.0f);
	TestEqual(TEXT("At the threshold before the transition starts a hit deals at most the chip damage"), FPhaseGate::ClampDamageForPhaseGate(500.0f, 3000.0f, 6000.0f, 0.5f, 3.0f, EASHumanoidBossStage::OneHandEnraged), 3.0f);
	TestEqual(TEXT("During the transition montage a hit deals at most the chip damage"), FPhaseGate::ClampDamageForPhaseGate(500.0f, 3000.0f, 6000.0f, 0.5f, 3.0f, EASHumanoidBossStage::Transition), 3.0f);
	TestEqual(TEXT("A hit smaller than the chip cap lands fully during the transition"), FPhaseGate::ClampDamageForPhaseGate(2.0f, 3000.0f, 6000.0f, 0.5f, 3.0f, EASHumanoidBossStage::Transition), 2.0f);
	TestEqual(TEXT("Damage lands normally once two-handed"), FPhaseGate::ClampDamageForPhaseGate(50.0f, 2997.0f, 6000.0f, 0.5f, 3.0f, EASHumanoidBossStage::TwoHand), 50.0f);
	auto* Instance = NewObject<UGameInstance>(GEngine);
	Instance->InitializeStandalone(FName(TEXT("HumanoidPhaseTest")));
	UWorld* World = Instance->GetWorld();
	World->InitializeActorsForPlay(FURL());
	World->GetWorldSettings()->NotifyBeginPlay();
	UClass* Class = LoadClass<AASMonsterCharacter>(nullptr, TEXT("/Game/ApocalypseSurvival/Characters/Enemy/HumanoidBoss/BP_HumanoidBoss.BP_HumanoidBoss_C"));
	AASMonsterCharacter* Boss = Class ? World->SpawnActor<AASMonsterCharacter>(Class) : nullptr;
	auto* Phase = Boss ? Boss->FindComponentByClass<UASHumanoidBossPhaseComponent>() : nullptr;
	if (!TestNotNull(TEXT("Authored boss has phase component"), Phase))
	{
		EndHumanoidFixtureActors(World); Instance->Shutdown(); GEngine->DestroyWorldContext(World); World->DestroyWorld(false); return false;
	}
	auto* ASC = Boss->GetAbilitySystemComponent();
	const float MaxHealth = ASC->GetNumericAttribute(UASHealthAttributeSet::GetMaxHealthAttribute());
	const auto Advance = [&]() { Phase->TickComponent(0.1f, LEVELTICK_All, nullptr); };
	Advance();
	TestTrue(TEXT("Combat component receives the humanoid behavior"), Boss->GetCombatComponent()->GetPatternBehavior().bMeasureRangeFromCenter);
	TestTrue(TEXT("Combat component finds the phase component as its pattern policy"),
		Boss->GetCombatComponent()->GetPatternPolicy() == static_cast<IASMonsterPatternPolicy*>(Phase));
	const float DefinitionMoveSpeed = Boss->GetMonsterDefinition()->InitialAttributes.MoveSpeed;
	const auto MoveSpeed = [&]() { return ASC->GetNumericAttribute(UASCombatAttributeSet::GetMoveSpeedAttribute()); };
	TestTrue(TEXT("Run multiplier is 1.8 times walk multiplier"), FMath::IsNearlyEqual(Phase->RunSpeedMultiplier, Phase->WalkSpeedMultiplier * 1.8f));
	TestEqual(TEXT("Stage speed leaves the definition Move Speed as the attribute base"),
		ASC->GetNumericAttributeBase(UASCombatAttributeSet::GetMoveSpeedAttribute()), DefinitionMoveSpeed);
	TestTrue(TEXT("Walking speed is the definition speed times the walk multiplier"), FMath::IsNearlyEqual(MoveSpeed(), DefinitionMoveSpeed * Phase->WalkSpeedMultiplier));
	TestTrue(TEXT("Authored walking speed stays 360"), FMath::IsNearlyEqual(MoveSpeed(), 360.0f));
	TestTrue(TEXT("Movement component follows the walking speed"), FMath::IsNearlyEqual(Boss->GetCharacterMovement()->MaxWalkSpeed, MoveSpeed()));
	auto* RangeTarget = World->SpawnActor<AStaticMeshActor>();
	RangeTarget->GetStaticMeshComponent()->SetMobility(EComponentMobility::Movable);
	FASResolvedMonsterPatternSet Patterns; Boss->GetMonsterDefinition()->PatternSet->ResolvePatternSet(Patterns);
	for (const auto& Entry : Patterns.PatternEntries)
	{
		if (!Entry.bEnabled) continue;
		RangeTarget->SetActorLocation(Boss->GetActorLocation() + FVector(Entry.MaxRange, 0, 0));
		TestTrue(TEXT("Each giant skill accepts its exact center-range maximum"), Boss->GetCombatComponent()->IsTargetInPatternRangeById(Entry.PatternId, RangeTarget));
		RangeTarget->SetActorLocation(Boss->GetActorLocation() + FVector(Entry.MaxRange + 1, 0, 0));
		TestFalse(TEXT("Capsule radius cannot extend any giant skill range"), Boss->GetCombatComponent()->IsTargetInPatternRangeById(Entry.PatternId, RangeTarget));
	}
	RangeTarget->Destroy();

	FASMonsterPatternEntry One, Two;
	One.RuntimeConfig.InitializeAs<FASHumanoidBossMeleeConfig>();
	Two.RuntimeConfig.InitializeAs<FASHumanoidBossMeleeConfig>();
	One.RuntimeConfig.GetMutable<FASHumanoidBossMeleeConfig>().RequiredPhase = 1;
	Two.RuntimeConfig.GetMutable<FASHumanoidBossMeleeConfig>().RequiredPhase = 2;
	FASMonsterPatternEntry Approach; Approach.PatternId = ASHumanoidBossTags::GetSpecialPatternTag(TEXT("Approach1H")); Approach.SelectionWeight = 1;
	Phase->OnPatternStarted(ASHumanoidBossTags::GetPhaseMeleeTag(false, 1));
	TestEqual(TEXT("One basic does not boost approach"), Phase->GetSelectionWeight(Approach), 1.0f);
	Phase->OnPatternStarted(ASHumanoidBossTags::GetPhaseMeleeTag(false, 2));
	TestEqual(TEXT("Two consecutive basics triple approach weight"), Phase->GetSelectionWeight(Approach), 3.0f);
	Phase->OnPatternStarted(Approach.PatternId);
	TestEqual(TEXT("A different skill resets the basic streak"), Phase->GetSelectionWeight(Approach), 1.0f);
	TestNotNull(TEXT("One-hand turn-left montage is configured"), Phase->TurnOneHandLeft.Get());
	TestNotNull(TEXT("Two-hand turn-right montage is configured"), Phase->TurnTwoHandRight.Get());
	auto* TurnTarget = World->SpawnActor<AStaticMeshActor>(); TurnTarget->GetStaticMeshComponent()->SetMobility(EComponentMobility::Movable); TurnTarget->SetActorLocation(Boss->GetActorLocation() + FVector(0, 500, 0));
	const FRotator BeforeTurn = Boss->GetActorRotation();
	Phase->BeginRecoveryTurn(TurnTarget);
	TestTrue(TEXT("Attack recovery starts an animated turn"), Phase->bRecoveryTurning);
	TestTrue(TEXT("Turn start does not snap the capsule"), Boss->GetActorRotation().Equals(BeforeTurn, 0.1f));
	Phase->TickComponent(0.05f, LEVELTICK_All, nullptr);
	TestTrue(TEXT("Turn moves through an intermediate angle"), Boss->GetActorRotation().Yaw > 0 && Boss->GetActorRotation().Yaw < 90);
	Phase->StopRecoveryTurn(); Boss->SetActorRotation(BeforeTurn); TurnTarget->Destroy();
	TestTrue(TEXT("One-hand patterns allowed initially"), Phase->AllowsPattern(One));
	float ApproachRange = 0;
	TestTrue(TEXT("An executable one-hand approach range exists"), Boss->GetCombatComponent()->TryGetAutonomousPatternApproachRange(ApproachRange));
	TestTrue(TEXT("Two-hand guard cannot make phase one stop beyond its charge range"), ApproachRange <= 3500);
	TestFalse(TEXT("Two-hand patterns blocked initially"), Phase->AllowsPattern(Two));
	ASC->SetNumericAttributeBase(UASHealthAttributeSet::GetHealthAttribute(), MaxHealth * 0.7f);
	Advance();
	TestTrue(TEXT("70 percent enters aggressive one-hand stage"), Phase->GetStage() == EASHumanoidBossStage::OneHandEnraged);
	TestTrue(TEXT("Running speed at 70 percent uses the run multiplier"), FMath::IsNearlyEqual(MoveSpeed(), DefinitionMoveSpeed * Phase->RunSpeedMultiplier));
	TestTrue(TEXT("Authored running speed stays 648"), FMath::IsNearlyEqual(MoveSpeed(), 648.0f));
	TestEqual(TEXT("Enraged preparation is 20 percent shorter"), Phase->GetAttackWindupScale(), 0.8f);
	ASC->SetNumericAttributeBase(UASHealthAttributeSet::GetHealthAttribute(), MaxHealth * 0.5f);
	TestFalse(TEXT("No extra one-hand attack before phase tick at 50"), Phase->AllowsPattern(One));
	Advance();
	TestTrue(TEXT("50 percent starts transition"), Phase->GetStage() == EASHumanoidBossStage::Transition);
	TestEqual(TEXT("Transition holds the boss in place"), MoveSpeed(), 0.0f);
	TestFalse(TEXT("Transition blocks one-hand attack"), Phase->AllowsPattern(One));
	TestFalse(TEXT("Transition blocks two-hand attack"), Phase->AllowsPattern(Two));
	if (!TestNotNull(TEXT("Authored boss has a transition montage"), Phase->TransitionMontage.Get()))
	{
		EndHumanoidFixtureActors(World); Instance->Shutdown(); GEngine->DestroyWorldContext(World); World->DestroyWorld(false); return false;
	}
	// FaceTarget interpolates with the world delta, which a manually driven test world leaves at zero.
	World->DeltaTimeSeconds = 0.1f;
	auto* SideTarget = World->SpawnActor<AStaticMeshActor>(); SideTarget->GetStaticMeshComponent()->SetMobility(EComponentMobility::Movable);
	SideTarget->SetActorLocation(Boss->GetActorLocation() + Boss->GetActorRightVector() * 500);
	Phase->FacingTarget = SideTarget;
	const FRotator TransitionRotation = Boss->GetActorRotation();
	Advance();
	TestTrue(TEXT("Transition stays in progress while the world clock is unchanged"), Phase->GetStage() == EASHumanoidBossStage::Transition);
	TestTrue(TEXT("Transition presentation does not rotate toward the target"), Boss->GetActorRotation().Equals(TransitionRotation, 0.1f));
	Phase->State.StartServerTime -= Phase->TransitionMontage->GetPlayLength() + 0.1f;
	Advance();
	TestTrue(TEXT("Transition finishes in two-hand stage"), Phase->IsTwoHanded());
	Advance();
	TestFalse(TEXT("Facing resumes after the transition"), Boss->GetActorRotation().Equals(TransitionRotation, 0.1f));
	SideTarget->Destroy();
	TestFalse(TEXT("One-hand patterns excluded after transition"), Phase->AllowsPattern(One));
	TestTrue(TEXT("Two-hand patterns enabled after transition"), Phase->AllowsPattern(Two));
	ASC->SetNumericAttributeBase(UASHealthAttributeSet::GetHealthAttribute(), MaxHealth);
	Advance();
	TestTrue(TEXT("Healing cannot replay grip transition"), Phase->IsTwoHanded());
	TestTrue(TEXT("Two-hand stage runs"), FMath::IsNearlyEqual(MoveSpeed(), DefinitionMoveSpeed * Phase->RunSpeedMultiplier));
	// A day/difficulty-scaled definition speed must flow through the stage multiplier instead of being overwritten.
	ASC->SetNumericAttributeBase(UASCombatAttributeSet::GetMoveSpeedAttribute(), DefinitionMoveSpeed * 1.5f);
	TestTrue(TEXT("Scaled definition speed keeps the stage multiplier"), FMath::IsNearlyEqual(MoveSpeed(), DefinitionMoveSpeed * 1.5f * Phase->RunSpeedMultiplier));
	{
		// Guard/slow factors use the summed Multiplicitive channel; they must multiply with the stage speed.
		auto* Slow = NewObject<UGameplayEffect>(GetTransientPackage(), TEXT("HumanoidPhaseTestSlow"));
		Slow->DurationPolicy = EGameplayEffectDurationType::Infinite;
		auto& Modifier = Slow->Modifiers.AddDefaulted_GetRef();
		Modifier.Attribute = UASCombatAttributeSet::GetMoveSpeedAttribute();
		Modifier.ModifierOp = EGameplayModOp::Multiplicitive;
		Modifier.ModifierMagnitude = FGameplayEffectModifierMagnitude(FScalableFloat(0.5f));
		const FActiveGameplayEffectHandle SlowHandle = ASC->ApplyGameplayEffectToSelf(Slow, 1.0f, ASC->MakeEffectContext());
		TestTrue(TEXT("Half-speed effect halves the stage speed"), FMath::IsNearlyEqual(MoveSpeed(), DefinitionMoveSpeed * 1.5f * Phase->RunSpeedMultiplier * 0.5f));
		ASC->RemoveActiveGameplayEffect(SlowHandle);
	}
	ASC->SetNumericAttributeBase(UASCombatAttributeSet::GetMoveSpeedAttribute(), DefinitionMoveSpeed);

	FActorSpawnParameters SpawnParams; SpawnParams.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	auto* Unauthored = World->SpawnActor<AASMonsterCharacter>(Class, Boss->GetActorLocation() + FVector(3000, 0, 0), FRotator::ZeroRotator, SpawnParams);
	auto* UnauthoredPhase = Unauthored ? Unauthored->FindComponentByClass<UASHumanoidBossPhaseComponent>() : nullptr;
	if (TestNotNull(TEXT("Second boss for missing transition montage"), UnauthoredPhase))
	{
		UnauthoredPhase->TransitionMontage = nullptr;
		UnauthoredPhase->TickComponent(0.1f, LEVELTICK_All, nullptr);
		auto* UnauthoredASC = Unauthored->GetAbilitySystemComponent();
		UnauthoredASC->SetNumericAttributeBase(UASHealthAttributeSet::GetHealthAttribute(),
			UnauthoredASC->GetNumericAttribute(UASHealthAttributeSet::GetMaxHealthAttribute()) * 0.5f);
		AddExpectedMessagePlain(TEXT("TransitionMontage is not set"), ELogVerbosity::Warning);
		UnauthoredPhase->TickComponent(0.1f, LEVELTICK_All, nullptr);
		TestTrue(TEXT("Missing transition montage switches directly to two hands"), UnauthoredPhase->IsTwoHanded());
		TestFalse(TEXT("Missing transition montage still excludes one-hand attacks"), UnauthoredPhase->AllowsPattern(One));
		TestTrue(TEXT("Missing transition montage keeps two-hand attacks available"), UnauthoredPhase->AllowsPattern(Two));
	}

	auto* DeathTurnTarget = World->SpawnActor<AStaticMeshActor>(); DeathTurnTarget->GetStaticMeshComponent()->SetMobility(EComponentMobility::Movable);
	DeathTurnTarget->SetActorLocation(Boss->GetActorLocation() + Boss->GetActorRightVector() * 500);
	Phase->BeginRecoveryTurn(DeathTurnTarget);
	TestTrue(TEXT("Two-hand recovery turn starts before death"), Phase->bRecoveryTurning);
	// Mirrors HandleDeath: the dead tag is added before movement is disabled.
	ASC->AddLooseGameplayTag(ASGameplayTags::State_Monster_Dead);
	Boss->GetCharacterMovement()->DisableMovement();
	Advance();
	TestFalse(TEXT("Death stops the recovery turn"), Phase->bRecoveryTurning);
	TestEqual(TEXT("Death keeps movement disabled after the turn stops"), static_cast<int32>(Boss->GetCharacterMovement()->MovementMode.GetValue()), static_cast<int32>(MOVE_None));
	TestTrue(TEXT("Death enters the dead stage"), Phase->GetStage() == EASHumanoidBossStage::Dead);
	DeathTurnTarget->Destroy();
	EndHumanoidFixtureActors(World); Instance->Shutdown(); GEngine->DestroyWorldContext(World); World->DestroyWorld(false);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FASHumanoidBossComboTest,
	"ApocalypseSurvival.Boss.Humanoid.CombosGuardAndDodge",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FASHumanoidBossComboTest::RunTest(const FString& Parameters)
{
	const FASHumanoidBossComboStep DefaultStep;
	TestEqual(TEXT("Unconfigured combo steps keep hit knockback disabled"), DefaultStep.HitKnockbackDistance, 0.0f);
	TestEqual(TEXT("Unconfigured combo steps keep hit groggy disabled"), DefaultStep.HitGroggyDuration, 0.0f);
	TestFalse(TEXT("Unconfigured combo steps do not release groggy"), DefaultStep.bReleaseGroggyOnHit);
	TestFalse(TEXT("Unconfigured combo steps keep the original transition timing"), DefaultStep.bChainWithoutIdle);
	auto* Instance = NewObject<UGameInstance>(GEngine);
	Instance->InitializeStandalone(FName(TEXT("HumanoidComboTest")));
	UWorld* World = Instance->GetWorld();
	World->InitializeActorsForPlay(FURL()); World->GetWorldSettings()->NotifyBeginPlay();
	auto* Floor = World->SpawnActor<AStaticMeshActor>(FVector(0, 0, -50), FRotator::ZeroRotator);
	Floor->GetStaticMeshComponent()->SetMobility(EComponentMobility::Movable);
	Floor->GetStaticMeshComponent()->SetStaticMesh(LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Cube.Cube")));
	Floor->GetStaticMeshComponent()->SetCollisionProfileName(TEXT("BlockAll")); Floor->SetActorScale3D(FVector(100, 100, 1));
	UClass* BossClass = LoadClass<AASMonsterCharacter>(nullptr, TEXT("/Game/ApocalypseSurvival/Characters/Enemy/HumanoidBoss/BP_HumanoidBoss.BP_HumanoidBoss_C"));
	UClass* PlayerClass = LoadClass<AASPlayerCharacter>(nullptr, TEXT("/Game/ApocalypseSurvival/Characters/Player/BluePrints/BP_PlayerCharacter_Jaei.BP_PlayerCharacter_Jaei_C"));
	if (!BossClass || !PlayerClass) { AddError(TEXT("Missing fixture classes")); return false; }
	FActorSpawnParameters Params; Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	auto* State = World->SpawnActor<AASPlayerState>();
	auto* Player = World->SpawnActor<AASPlayerCharacter>(PlayerClass, FVector(180, 0, 100), FRotator::ZeroRotator, Params);
	Player->SetPlayerState(State); Player->OnRep_PlayerState();
	auto* PlayerASC = State->GetAbilitySystemComponent();
	PlayerASC->SetNumericAttributeBase(UASHealthAttributeSet::GetMaxHealthAttribute(), 10000);
	PlayerASC->SetNumericAttributeBase(UASHealthAttributeSet::GetHealthAttribute(), 10000);
	const auto* Original = BossClass->GetDefaultObject<AASMonsterCharacter>()->GetMonsterDefinition();
	FASResolvedMonsterPatternSet Resolved; Original->PatternSet->ResolvePatternSet(Resolved);
	TestEqual(TEXT("Seven basics plus ten special patterns"), Resolved.PatternEntries.Num(), 17);
	auto Start = [&](FName Name, bool bWithController = false) -> UASHumanoidBossComboAbility*
	{
		const auto* Entry = Resolved.FindPattern(ASHumanoidBossTags::GetSpecialPatternTag(Name));
		if (!Entry || !Entry->RuntimeConfig.GetPtr<FASHumanoidBossComboConfig>()) { AddError(TEXT("Missing authored combo")); return nullptr; }
		auto* Fixture = DuplicateObject<UASMonsterDefinition>(Original, World);
		Fixture->InitialAttributes.AttackPower = 15;
		Fixture->PatternSet = DuplicateObject<UASMonsterPatternSet>(Original->PatternSet, Fixture);
		Fixture->PatternSet->PatternEntries = {*Entry}; Fixture->PatternSet->ParentPatternSet = nullptr;
		auto& Config = Fixture->PatternSet->PatternEntries[0].RuntimeConfig.GetMutable<FASHumanoidBossComboConfig>();
		if (Name == TEXT("Kick2H") && Config.Steps.Num() >= 2)
		{
			Config.Steps[0].BoxLength = 250.0f; Config.Steps[0].BoxWidth = 150.0f;
			Config.Steps[0].HitKnockbackDistance = 250.0f; Config.Steps[0].HitGroggyDuration = 1.0f;
			Config.Steps[0].bChainWithoutIdle = true;
			Config.Steps[1].BoxLength = 600.0f; Config.Steps[1].BoxWidth = 150.0f;
			Config.Steps[1].bReleaseGroggyOnHit = true;
		}
		if (!(bWithController && Name == TEXT("Approach1H")))
		for (auto& Step : Config.Steps) { Step.Duration = 0.4f; Step.Windup = 0.1f; if (Step.EnragedMontage) { Step.EnragedDuration = 0.4f; Step.EnragedWindup = 0.1f; } if (Step.SecondHitDelay > 0) Step.SecondHitDelay = 0.15f; }
		Fixture->PatternSet->PatternEntries[0].AbilityClass = UASHumanoidBossComboAbility::StaticClass();
		Fixture->PatternSet->PatternEntries[0].MaxRange = 2000;
		Fixture->PatternSet->PatternEntries[0].MinRange = 0;
		const FTransform Transform(FVector(0, 0, 410));
		auto* Boss = World->SpawnActorDeferred<AASMonsterCharacter>(BossClass, Transform, nullptr, nullptr, ESpawnActorCollisionHandlingMethod::AlwaysSpawn);
		FindFProperty<FObjectProperty>(AASMonsterCharacter::StaticClass(), TEXT("MonsterDefinition"))->SetObjectPropertyValue_InContainer(Boss, Fixture);
		Boss->FinishSpawning(Transform);
		Boss->SetDayBehavior(EASMonsterDayBehavior::ProximityAggro);
		if (bWithController)
		{
			Boss->SpawnDefaultController();
			if (auto* AI = Cast<AAIController>(Boss->GetController()))
				if (auto* Brain = AI->GetBrainComponent()) Brain->StopLogic(TEXT("Movement regression test"));
		}
		auto* Phase = Boss->FindComponentByClass<UASHumanoidBossPhaseComponent>();
		Phase->State.Stage = Config.RequiredPhase == 2 ? EASHumanoidBossStage::TwoHand : EASHumanoidBossStage::OneHandEnraged;
		Boss->GetCharacterMovement()->Velocity = FVector(100, 0, 0);
		if (!Boss->GetCombatComponent()->TryRequestPatternAttackById(Entry->PatternId, Player)) { AddError(TEXT("Could not start test combo")); Boss->Destroy(); return nullptr; }
		auto* Spec = Boss->GetAbilitySystemComponent()->FindAbilitySpecFromClass(UASHumanoidBossComboAbility::StaticClass());
		auto* Ability = Spec ? Cast<UASHumanoidBossComboAbility>(Spec->GetPrimaryInstance()) : nullptr;
		if (!Ability || !Ability->IsActive()) { AddError(TEXT("Authored montage did not start an active combo")); Boss->Destroy(); return nullptr; }
		TestTrue(TEXT("All combo windups stop residual movement"), Boss->GetCharacterMovement()->Velocity.IsNearlyZero());
		if (Config.Mode == EASHumanoidBossComboMode::Attacks)
		{
			const float Scale = Phase->GetAttackWindupScale();
			// The step montage's hit notify sets the windup; the stage multiplier then scales it.
			const TArray<float> HitTimes = UASHumanoidBossPatternAbility::GetMontageHitTimes(Ability->Step.Montage);
			const float BaseWindup = HitTimes.Num() > 0 ? HitTimes[0] * Ability->OriginalStepDuration / Ability->Step.Montage->GetPlayLength() : Config.Steps[0].Windup;
			TestTrue(TEXT("Each swing windup uses the stage multiplier"), FMath::IsNearlyEqual(Ability->Step.Windup, BaseWindup * Scale, 0.001f));
		}
		return Ability;
	};
	auto Cleanup = [](UASHumanoidBossComboAbility* Ability)
	{
		if (!Ability) return;
		auto* Owner = CastChecked<AASMonsterCharacter>(Ability->GetOwnerCharacter());
		Owner->GetAbilitySystemComponent()->CancelAllAbilities(); Owner->Destroy();
	};
	Player->SetActorLocation(FVector(800, 0, 100));
	if (auto* Kick = Start(TEXT("Kick2H")))
	{
		const float Before = PlayerASC->GetNumericAttribute(UASHealthAttributeSet::GetHealthAttribute());
		Kick->ExecuteTelegraphedPattern(); Kick->StartTime -= 0.5f; Kick->TickExecution();
		TestFalse(TEXT("Missed kick cannot start stab"), Kick->IsActive());
		TestEqual(TEXT("Missed combo deals no damage"), PlayerASC->GetNumericAttribute(UASHealthAttributeSet::GetHealthAttribute()), Before);
		Cleanup(Kick);
	}
	Player->SetActorLocation(FVector(180, 0, 100));
	if (auto* Kick = Start(TEXT("Kick2H")))
	{
		TestEqual(TEXT("Kick uses a short rectangular hit length"), Kick->Config.Steps[0].BoxLength, 250.0f);
		TestEqual(TEXT("Kick and stab share the rectangle width"), Kick->Config.Steps[0].BoxWidth, Kick->Config.Steps[1].BoxWidth);
		TestEqual(TEXT("Stab uses the longer rectangular hit length"), Kick->Config.Steps[1].BoxLength, 600.0f);
		TestEqual(TEXT("Kick applies one second of groggy"), Kick->Config.Steps[0].HitGroggyDuration, 1.0f);
		TestEqual(TEXT("Kick uses the configured knockback distance"), Kick->Config.Steps[0].HitKnockbackDistance, 250.0f);
		TestTrue(TEXT("Kick chains without idle and stab requires the kick hit"), Kick->Config.Steps[0].bChainWithoutIdle && Kick->Config.Steps[1].bRequirePreviousHit);
		TestTrue(TEXT("Stab releases groggy on hit"), Kick->Config.Steps[1].bReleaseGroggyOnHit);
		auto* CombatTargets = World->GetSubsystem<UASCombatTargetSubsystem>();
		auto IsInsideBox = [&](float Length, float Width, const FVector& Location)
		{
			FASCombatTargetQuery Query;
			Query.Instigator = Kick->GetOwnerCharacter(); Query.bCanHitPlayers = true; Query.Domain = EASCombatTargetDomain::ActorOnly;
			Query.bBroadphaseFromInstigatorFeet = true;
			Query.Shape = EASCombatTargetShape::Box; Query.Direction = Kick->Facing;
			Query.SearchOrigin = Kick->LockedStepOrigin + Kick->Facing * (Length * 0.5f);
			Query.SearchOrigin.Z = Kick->LockedStepOrigin.Z; // 실제 공격처럼 보스 위치 높이를 기준으로 한다(광역 탐색이 보스 캡슐 반높이만큼 내려간다).
			Query.BoxHalfExtent = FVector(Length * 0.5f, Width * 0.5f, 200.0f);
			const float GroundedZ = Kick->LockedStepOrigin.Z - Kick->GetOwnerCharacter()->GetCapsuleComponent()->GetScaledCapsuleHalfHeight() + Player->GetCapsuleComponent()->GetScaledCapsuleHalfHeight(); // 보스 발밑 높이에 서 있는 플레이어. 광역 탐색이 보스 캡슐 반높이만큼 내려가기 때문이다.
				Player->SetActorLocation(FVector(Location.X, Location.Y, GroundedZ));
			return CombatTargets->FindActorTargets(Query).Contains(Player);
		};
		const FVector Right = FVector::CrossProduct(FVector::UpVector, Kick->Facing);
		const float HitRadius = Player->GetCapsuleComponent()->GetScaledCapsuleRadius();
		const FVector KickCenter = Kick->LockedStepOrigin + Kick->Facing * (Kick->Config.Steps[0].BoxLength * 0.5f);
		TestTrue(TEXT("Kick box includes a target within its width"), IsInsideBox(250.0f, 150.0f, KickCenter + Right * 50.0f));
		TestFalse(TEXT("Kick box excludes a target outside its width"), IsInsideBox(250.0f, 150.0f, KickCenter + Right * (75.0f + HitRadius + 30.0f)));
		TestTrue(TEXT("Kick box includes a target within its length"), IsInsideBox(250.0f, 150.0f, KickCenter + Kick->Facing * 100.0f));
		TestFalse(TEXT("Kick box excludes a target outside its length"), IsInsideBox(250.0f, 150.0f, KickCenter + Kick->Facing * (125.0f + HitRadius + 30.0f)));
		const FVector StabCenter = Kick->LockedStepOrigin + Kick->Facing * 300.0f;
		TestTrue(TEXT("Stab box reaches targets in its longer length"), IsInsideBox(600.0f, 150.0f, StabCenter + Kick->Facing * 250.0f));
		TestFalse(TEXT("Stab box excludes targets beyond its longer length"), IsInsideBox(600.0f, 150.0f, StabCenter + Kick->Facing * (300.0f + HitRadius + 30.0f)));
		Player->SetActorLocation(FVector(180, 0, 100));
		const float Before = PlayerASC->GetNumericAttribute(UASHealthAttributeSet::GetHealthAttribute());
		Kick->ExecuteTelegraphedPattern(); Kick->StartTime -= Kick->Step.Windup + 0.01f; Kick->TickExecution();
		TestTrue(TEXT("Kick hit applies the replicated groggy phase"), Player->GetKnockdownPhase() == EASKnockdownPhase::Groggy);
		TestTrue(TEXT("Kick knockback remains active while groggy"), Player->GetCharacterMovement()->GetRootMotionSource(FName(TEXT("ChargeKnockback"))).IsValid());
		const float Overlap = FMath::Max(Kick->Step.Montage->BlendOut.GetBlendTime(), Kick->Config.Steps[1].Montage->BlendIn.GetBlendTime());
		Kick->StartTime = World->GetTimeSeconds() - (Kick->Step.Duration - Overlap + 0.01f);
		Kick->TickExecution();
		TestTrue(TEXT("Confirmed kick starts stab during the montage overlap"), Kick->IsActive() && Kick->StepIndex == 1);
		Kick->StartTime -= Kick->Step.Windup + 0.01f; Kick->TickExecution();
		TestTrue(TEXT("Stab hit releases groggy immediately"), Player->GetKnockdownPhase() == EASKnockdownPhase::None);
		TestEqual(TEXT("Kick and stab each deal their own damage"), Before - PlayerASC->GetNumericAttribute(UASHealthAttributeSet::GetHealthAttribute()), 80.0f);
		Cleanup(Kick);
	}
	PlayerASC->AddLooseGameplayTag(ASGameplayTags::State_Invulnerable_Debug);
	if (auto* Kick = Start(TEXT("Kick2H")))
	{
		const float Before = PlayerASC->GetNumericAttribute(UASHealthAttributeSet::GetHealthAttribute());
		Kick->ExecuteTelegraphedPattern(); Kick->StartTime -= 0.5f; Kick->TickExecution();
		TestTrue(TEXT("Immune kick contact still selects the follow-up stab"), Kick->IsActive() && Kick->StepIndex == 1);
		Kick->StartTime -= Kick->Step.Windup + 0.01f; Kick->TickExecution();
		TestEqual(TEXT("Immunity still blocks damage from both combo hits"), PlayerASC->GetNumericAttribute(UASHealthAttributeSet::GetHealthAttribute()), Before);
		Cleanup(Kick);
	}
	PlayerASC->RemoveLooseGameplayTag(ASGameplayTags::State_Invulnerable_Debug);
	if (auto* Spin = Start(TEXT("Spin1H")))
	{
		const float Before = PlayerASC->GetNumericAttribute(UASHealthAttributeSet::GetHealthAttribute());
		Spin->ExecuteTelegraphedPattern();
		for (int32 Index = 0; Index < 5; ++Index) Spin->TickExecution();
		TestEqual(TEXT("Moving spin hits a player only once"), Before - PlayerASC->GetNumericAttribute(UASHealthAttributeSet::GetHealthAttribute()), 50.0f);
		const float AfterFirst = PlayerASC->GetNumericAttribute(UASHealthAttributeSet::GetHealthAttribute());
		uint64 Frame = GFrameCounter;
		for (int32 Index = 0; Index < 12 && Spin->IsActive(); ++Index)
		{
			TGuardValue<uint64> Counter(GFrameCounter, ++Frame); World->Tick(LEVELTICK_All, 0.02f);
		}
		TestEqual(TEXT("Second spin pulse can hit the same player again"), Before - PlayerASC->GetNumericAttribute(UASHealthAttributeSet::GetHealthAttribute()), 100.0f);

		Cleanup(Spin);
	}
	for (const bool bAfterHit : {false, true})
		if (auto* Slam = Start(TEXT("Slam1H")))
		{
			auto* Boss = CastChecked<AASMonsterCharacter>(Slam->GetOwnerCharacter());
			auto* BossPhase = Boss->FindComponentByClass<UASHumanoidBossPhaseComponent>();
			auto* BossASC = Boss->GetAbilitySystemComponent();
			uint64 Frame = GFrameCounter;
			for (int32 Index = 0; bAfterHit && Index < 20 && Slam->IsInPatternWindup(); ++Index)
			{
				TGuardValue<uint64> Counter(GFrameCounter, ++Frame); World->Tick(LEVELTICK_All, 0.02f);
			}
			TestEqual(TEXT("Grip test starts in the intended attack state"), Slam->IsInPatternWindup(), !bAfterHit);
			BossASC->SetNumericAttributeBase(UASHealthAttributeSet::GetHealthAttribute(), BossASC->GetNumericAttribute(UASHealthAttributeSet::GetMaxHealthAttribute()) * 0.5f);
			BossPhase->TickComponent(0.1f, LEVELTICK_All, nullptr);
			if (bAfterHit)
			{
				TestTrue(TEXT("An attack past its windup finishes before the grip change"), Slam->IsActive() && BossPhase->GetStage() == EASHumanoidBossStage::OneHandEnraged);
				BossASC->CancelAllAbilities(); BossPhase->TickComponent(0.1f, LEVELTICK_All, nullptr);
				TestTrue(TEXT("After that attack the boss waits for another hit instead of changing grips"), BossPhase->GetStage() == EASHumanoidBossStage::OneHandEnraged);
				TestTrue(TEXT("The waiting boss cannot start one-hand patterns"), !BossPhase->AllowsPattern(FASMonsterPatternEntry()));
				const float MaxHealth = BossASC->GetNumericAttribute(UASHealthAttributeSet::GetMaxHealthAttribute());
				BossASC->SetNumericAttributeBase(UASHealthAttributeSet::GetHealthAttribute(), MaxHealth * 0.45f);
				BossPhase->TickComponent(0.1f, LEVELTICK_All, nullptr);
				TestTrue(TEXT("A hit inside the window starts the full grip change"), BossPhase->GetStage() == EASHumanoidBossStage::Transition && BossPhase->State.StartOffset == 0.0f);

				// Timeout path: no hit within the window changes grips without the hurt clip.
				BossPhase->State.Stage = EASHumanoidBossStage::OneHandEnraged;
				BossPhase->bDeferredGrip = true; BossPhase->bDeferredGripWaiting = false;
				BossPhase->TickComponent(0.1f, LEVELTICK_All, nullptr);
				TestTrue(TEXT("No hit keeps the boss waiting"), BossPhase->GetStage() == EASHumanoidBossStage::OneHandEnraged);
				BossPhase->DeferredGripStart -= BossPhase->DeferredGripWindow + 0.1f;
				BossPhase->TickComponent(0.1f, LEVELTICK_All, nullptr);
				const float SkipOffset = BossPhase->GetTransitionHurtSkipOffset();
				TestTrue(TEXT("Transition montage has a hurt clip to skip"), SkipOffset > 0.0f);
				TestTrue(TEXT("Window timeout changes grips without the hurt clip"), BossPhase->GetStage() == EASHumanoidBossStage::Transition && FMath::IsNearlyEqual(BossPhase->State.StartOffset, SkipOffset));
				BossPhase->State.StartServerTime -= BossPhase->TransitionMontage->GetPlayLength() - SkipOffset + 0.05f;
				BossPhase->TickComponent(0.1f, LEVELTICK_All, nullptr);
				TestTrue(TEXT("The shortened transition ends in two hands"), BossPhase->IsTwoHanded());
			}
			else TestTrue(TEXT("Dropping to 50 percent during a windup cancels it into the grip change"), !Slam->IsActive() && BossPhase->GetStage() == EASHumanoidBossStage::Transition);
			BossASC->CancelAllAbilities(); Boss->Destroy();
		}
	if (auto* Guard = Start(TEXT("Guard2H")))
	{
		auto* Boss = CastChecked<AASMonsterCharacter>(Guard->GetOwnerCharacter()); auto* ASC = Boss->GetAbilitySystemComponent();
		ASC->SetNumericAttributeBase(UASHealthAttributeSet::GetDamageReductionAttribute(), 0.2f);
		Guard->ExecuteTelegraphedPattern();
		const FVector PreviousPlayerLocation = Player->GetActorLocation();
		Player->SetActorLocation(Boss->GetActorLocation() + FVector(0, 1000, 0));
		Guard->ResumePursuit = Guard->Now() - 1;
		Guard->TickExecution();
		TestTrue(TEXT("Guard tracking rotates smoothly instead of snapping"), FMath::Abs(Boss->GetActorRotation().Yaw) > 0 && FMath::Abs(Boss->GetActorRotation().Yaw) < 90);
		for (int32 Index = 0; Index < 15; ++Index) Guard->TickExecution();
		TestTrue(TEXT("Guard pursuit faces the moving target"), FVector::DotProduct(Boss->GetActorForwardVector(), FVector::RightVector) > 0.99f);
		{
			const FVector At = FVector::ZeroVector;
			const float Keep = (Guard->Config.GuardKeepMinDistance + Guard->Config.GuardKeepMaxDistance) * 0.5f;
			const FVector Back = Guard->GetGuardDestination(At, FVector(300, 0, 0), 1);
			TestTrue(TEXT("Guard backs off from a close target to the keep distance"), Back.X < 0 && FMath::IsNearlyEqual(FVector::Dist2D(Back, FVector(300, 0, 0)), Keep, 1.0f));
			const FVector Close = Guard->GetGuardDestination(At, FVector(2000, 0, 0), 1);
			TestTrue(TEXT("Guard approaches a far target only to the keep distance"), Close.X > 0 && FMath::IsNearlyEqual(FVector::Dist2D(Close, FVector(2000, 0, 0)), Keep, 1.0f));
			const FVector Left = Guard->GetGuardDestination(At, FVector(700, 0, 0), -1), Right = Guard->GetGuardDestination(At, FVector(700, 0, 0), 1);
			TestTrue(TEXT("Guard circles inside the band at the same distance"), FMath::IsNearlyEqual(FVector::Dist2D(Left, FVector(700, 0, 0)), 700.0f, 1.0f)
				&& FMath::Abs(Left.Y) > 100 && FMath::Sign(Left.Y) != FMath::Sign(Right.Y));
		}
		const FRotator LockedGuardFacing = Boss->GetActorRotation();
		Guard->Execution = UASHumanoidBossComboAbility::EExecution::GuardRelease;
		Player->SetActorLocation(Boss->GetActorLocation() + FVector(-1000, 0, 0));
		Guard->StartTime = Guard->Now(); Guard->TickExecution();
		TestTrue(TEXT("Guard release locks facing before its jump attack"), Boss->GetActorRotation().Equals(LockedGuardFacing, 0.01f));
		Guard->Execution = UASHumanoidBossComboAbility::EExecution::Guard;
		Player->SetActorLocation(PreviousPlayerLocation);
		TestTrue(TEXT("Guard adds reduction without replacing existing defense"), FMath::IsNearlyEqual(ASC->GetNumericAttribute(UASHealthAttributeSet::GetDamageReductionAttribute()), 0.8f));
		auto ApplyDamage = [&](float Value)
		{
			auto Spec = ASC->MakeOutgoingSpec(Guard->Config.DamageEffectClass, 1, ASC->MakeEffectContext());
			Spec.Data->SetSetByCallerMagnitude(ASGameplayTags::Data_Damage, -Value); ASC->ApplyGameplayEffectSpecToSelf(*Spec.Data);
		};
		const float Before = ASC->GetNumericAttribute(UASHealthAttributeSet::GetHealthAttribute());
		ApplyDamage(100);
		TestTrue(TEXT("Guard actually reduces incoming effect damage"), FMath::IsNearlyEqual(Before - ASC->GetNumericAttribute(UASHealthAttributeSet::GetHealthAttribute()), 20.0f, 0.01f));
		ApplyDamage(2000);
		TestTrue(TEXT("Accumulated actual damage breaks guard"), Guard->Execution == UASHumanoidBossComboAbility::EExecution::Break);
		TestTrue(TEXT("Guard break restores prior defense"), FMath::IsNearlyEqual(ASC->GetNumericAttribute(UASHealthAttributeSet::GetDamageReductionAttribute()), 0.2f));
		Guard->StartTime -= Guard->Config.GuardBreak->GetPlayLength() + 0.1f; Guard->TickExecution();
		TestTrue(TEXT("Guard break enters stun rather than jump"), Guard->Execution == UASHumanoidBossComboAbility::EExecution::Stun);
		Cleanup(Guard);
	}
	if (auto* Guard = Start(TEXT("Guard2H")))
	{
		auto* Boss = CastChecked<AASMonsterCharacter>(Guard->GetOwnerCharacter()); auto* ASC = Boss->GetAbilitySystemComponent();
		Guard->ExecuteTelegraphedPattern(); Guard->StartTime -= Guard->Config.GuardDuration + 0.1f; Guard->TickExecution();
		TestTrue(TEXT("Unbroken guard releases before jump"), Guard->Execution == UASHumanoidBossComboAbility::EExecution::GuardRelease);
		Guard->StartTime -= Guard->Config.GuardEnd->GetPlayLength() + 0.1f; Guard->TickExecution();
		TestTrue(TEXT("Guard timeout starts tracked jump"), Guard->Execution == UASHumanoidBossComboAbility::EExecution::Jump && Guard->MotionId.IsSet());
		ASC->CancelAllAbilities();
		TestFalse(TEXT("Cancellation removes committed root motion"), Guard->MotionId.IsSet());
		TestTrue(TEXT("Cancellation removes guard defense"), FMath::IsNearlyZero(ASC->GetNumericAttribute(UASHealthAttributeSet::GetDamageReductionAttribute())));
		Boss->Destroy();
	}
	if (auto* Dodge = Start(TEXT("Dodge1H")))
	{
		auto* Owner = CastChecked<AASMonsterCharacter>(Dodge->GetOwnerCharacter());
		auto* Phase = Owner->FindComponentByClass<UASHumanoidBossPhaseComponent>();
		const auto* Entry = Resolved.FindPattern(ASHumanoidBossTags::GetSpecialPatternTag(TEXT("Dodge1H")));
		Phase->State.Stage = EASHumanoidBossStage::OneHand;
		TestTrue(TEXT("Dodge is allowed throughout phase one, enraged or not"), Phase->AllowsPattern(*Entry));
		Phase->State.Stage = EASHumanoidBossStage::TwoHand;
		TestFalse(TEXT("Dodge remains phase-one only"), Phase->AllowsPattern(*Entry));
		Phase->State.Stage = EASHumanoidBossStage::OneHandEnraged;
		const float Before = PlayerASC->GetNumericAttribute(UASHealthAttributeSet::GetHealthAttribute());
		Dodge->ExecuteTelegraphedPattern();
		TestTrue(TEXT("Dodge commits a safe movement source"), Dodge->IsActive() && Dodge->MotionId.IsSet());
		TestEqual(TEXT("Dodge itself deals no damage"), PlayerASC->GetNumericAttribute(UASHealthAttributeSet::GetHealthAttribute()), Before);
		Cleanup(Dodge);
	}
	if (auto* Guard = Start(TEXT("Guard2H")))
	{
		Guard->Config.GuardDuration = 0.3f;
		const float Before = PlayerASC->GetNumericAttribute(UASHealthAttributeSet::GetHealthAttribute());
		uint64 Frame = GFrameCounter;
		// Exercise the real movement and timer loop, including the initial ability windup.
		for (int32 Index = 0; Index < 250 && Guard->IsActive(); ++Index)
		{
			TGuardValue<uint64> Counter(GFrameCounter, ++Frame);
			World->Tick(LEVELTICK_All, 0.02f);
		}
		TestFalse(TEXT("Tracked jump and landing complete under real world ticks"), Guard->IsActive());
		TestTrue(TEXT("Tracked landing applies its announced damage"), FMath::IsNearlyEqual(Before - PlayerASC->GetNumericAttribute(UASHealthAttributeSet::GetHealthAttribute()), 75.0f, 0.01f));
		Cleanup(Guard);
	}
	Player->SetActorLocation(FVector(400, 0, 100));
	if (auto* Slam = Start(TEXT("Slam1H")))
	{
		FASHumanoidBossTelegraph Area; Slam->GetWindupTelegraph(Area);
		TestEqual(TEXT("Slam preview is a rectangle"), Area.Shape, EASMonsterAttackIndicatorShape::Rectangle);
		TestEqual(TEXT("Enraged slam length expands to 13m"), Area.Length, 1300.0f);
		TestEqual(TEXT("Enraged slam width expands to 5.2m"), Area.Width, 520.0f);
		const float Before = PlayerASC->GetNumericAttribute(UASHealthAttributeSet::GetHealthAttribute());
		Slam->ExecuteTelegraphedPattern();
		TestTrue(TEXT("Rectangle slam increases total damage by 30 percent"), FMath::IsNearlyEqual(Before - PlayerASC->GetNumericAttribute(UASHealthAttributeSet::GetHealthAttribute()), (Slam->Step.Damage + 15) * 1.3f, 0.01f));
		Cleanup(Slam);
	}
	Player->SetActorLocation(FVector(900, 0, 100));
	if (auto* Approach = Start(TEXT("Approach1H"), true))
	{
		auto* Owner = Approach->GetOwnerCharacter(); const FVector Origin = Owner->GetActorLocation();
		bool bSawSecondHit = false; FVector StopLocation = FVector::ZeroVector; uint64 Frame = GFrameCounter;
		float FirstHitTime = -1;
		const auto& First = Approach->Config.Steps[0]; const auto& Second = Approach->Config.Steps[1];
		const float ExpectedGap = (First.Duration - First.Windup) * First.RecoveryTimeScale + Second.Windup * Approach->WindupScale * Second.WindupTimeScale;
		for (int32 Index = 0; Index < 300 && Approach->IsActive(); ++Index)
		{
			TGuardValue<uint64> Counter(GFrameCounter, ++Frame); World->Tick(LEVELTICK_All, 0.02f);
			if (Approach->StepIndex == 0 && Approach->bStepHit && FirstHitTime < 0) FirstHitTime = World->GetTimeSeconds();
			if (Approach->StepIndex == 1 && Approach->bStepHit)
			{
				if (!bSawSecondHit) { StopLocation = Owner->GetActorLocation(); bSawSecondHit = true;
					TestTrue(TEXT("Actual hit interval matches restored second windup"), FirstHitTime >= 0 && FMath::IsNearlyEqual(World->GetTimeSeconds() - FirstHitTime, ExpectedGap, 0.07f)); }
				TestTrue(TEXT("Approach is stationary after its second hit"), FVector::Dist2D(StopLocation, Owner->GetActorLocation()) < 1);
			}
		}
		TestTrue(TEXT("Approach reaches second hit"), bSawSecondHit);
		TestEqual(TEXT("Approach completes the same 3.6m before second hit"), static_cast<float>(FVector::Dist2D(Origin, StopLocation)), 360.0f, 5.0f);
		Cleanup(Approach);
	}
	Player->SetActorLocation(FVector(500, 0, 100));
	Player->GetCharacterMovement()->StopMovementImmediately();
	if (auto* Dodge = Start(TEXT("Dodge1H"), true))
	{
		auto* Owner = Dodge->GetOwnerCharacter();
		const FVector Origin = Owner->GetActorLocation();
		const FRotator InitialFacing = Owner->GetActorRotation();
		float Travel = 0;
		uint64 Frame = GFrameCounter;
		for (int32 Index = 0; Index < 60 && Dodge->IsActive(); ++Index)
		{
			if (Index == 10) Player->SetActorLocation(FVector(500, 200, 100));
			TGuardValue<uint64> Counter(GFrameCounter, ++Frame); World->Tick(LEVELTICK_All, 0.02f);
			Travel = FMath::Max(Travel, static_cast<float>(FVector::Dist2D(Origin, Owner->GetActorLocation())));
			if (Dodge->IsActive())
				TestTrue(TEXT("Dodge keeps its initial capsule facing"), Owner->GetActorRotation().Equals(InitialFacing, 0.1f));
		}
		TestTrue(TEXT("Dodge actually moves while facing target"), Travel > 100);
		Cleanup(Dodge);
	}
	EndHumanoidFixtureActors(World); Instance->Shutdown(); GEngine->DestroyWorldContext(World); World->DestroyWorld(false);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FASHumanoidBossChargeTest, "ApocalypseSurvival.Boss.Humanoid.SpiderChargeReuse", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FASHumanoidBossChargeTest::RunTest(const FString& Parameters)
{
	auto* Instance = NewObject<UGameInstance>(GEngine);
	Instance->InitializeStandalone(FName(TEXT("HumanoidChargeTest")));
	UWorld* World = Instance->GetWorld();
	World->InitializeActorsForPlay(FURL()); World->GetWorldSettings()->NotifyBeginPlay();
	auto* Floor = World->SpawnActor<AStaticMeshActor>(FVector(0, 0, -50), FRotator::ZeroRotator);
	Floor->GetStaticMeshComponent()->SetMobility(EComponentMobility::Movable);
	Floor->GetStaticMeshComponent()->SetStaticMesh(LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Cube.Cube")));
	Floor->GetStaticMeshComponent()->SetCollisionProfileName(TEXT("BlockAll")); Floor->SetActorScale3D(FVector(100, 100, 1));
	UClass* BossClass = LoadClass<AASMonsterCharacter>(nullptr, TEXT("/Game/ApocalypseSurvival/Characters/Enemy/HumanoidBoss/BP_HumanoidBoss.BP_HumanoidBoss_C"));
	UClass* PlayerClass = LoadClass<AASPlayerCharacter>(nullptr, TEXT("/Game/ApocalypseSurvival/Characters/Player/BluePrints/BP_PlayerCharacter_Jaei.BP_PlayerCharacter_Jaei_C"));
	if (!BossClass || !PlayerClass) { AddError(TEXT("Missing fixture classes")); return false; }
	FActorSpawnParameters Params; Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	auto* State = World->SpawnActor<AASPlayerState>();
	auto* Player = World->SpawnActor<AASPlayerCharacter>(PlayerClass, FVector(180, 0, 100), FRotator::ZeroRotator, Params);
	Player->SetPlayerState(State); Player->OnRep_PlayerState();
	auto* PlayerASC = State->GetAbilitySystemComponent();
	PlayerASC->SetNumericAttributeBase(UASHealthAttributeSet::GetMaxHealthAttribute(), 10000);
	PlayerASC->SetNumericAttributeBase(UASHealthAttributeSet::GetHealthAttribute(), 10000);
	const auto* Original = BossClass->GetDefaultObject<AASMonsterCharacter>()->GetMonsterDefinition();
	FASResolvedMonsterPatternSet Resolved; Original->PatternSet->ResolvePatternSet(Resolved);
	TestEqual(TEXT("Seven basics plus ten special patterns"), Resolved.PatternEntries.Num(), 17);
	auto Start = [&](FName Name, bool bWithController = false, bool bAuthoredDistance = false, bool bEnraged = false) -> UASHumanoidBossChargeAbility*
	{
		const auto* Entry = Resolved.FindPattern(ASHumanoidBossTags::GetSpecialPatternTag(Name));
		if (!Entry || !Entry->RuntimeConfig.GetPtr<FASHumanoidBossChargeConfig>()) { AddError(TEXT("Missing authored combo")); return nullptr; }
		auto* Fixture = DuplicateObject<UASMonsterDefinition>(Original, World);
		Fixture->InitialAttributes.AttackPower = 15;
		Fixture->PatternSet = DuplicateObject<UASMonsterPatternSet>(Original->PatternSet, Fixture);
		Fixture->PatternSet->PatternEntries = {*Entry}; Fixture->PatternSet->ParentPatternSet = nullptr;
		auto& Config = Fixture->PatternSet->PatternEntries[0].RuntimeConfig.GetMutable<FASHumanoidBossChargeConfig>();
		Config.WindupTime = 0.15f; Config.MovementStartDelay = 0; if (!bAuthoredDistance) { Config.MinTravelDistance = 800; Config.MaxTravelDistance = 800; } Config.PlayerKnockbackDistance = 0; Config.UppercutPlayRate = 8;
		Fixture->PatternSet->PatternEntries[0].AbilityClass = UASHumanoidBossChargeAbility::StaticClass();
		Fixture->PatternSet->PatternEntries[0].MaxRange = FMath::Max(2000.0f, Entry->MaxRange);
		Fixture->PatternSet->PatternEntries[0].MinRange = 0;
		const FTransform Transform(FVector(0, 0, 410));
		auto* Boss = World->SpawnActorDeferred<AASMonsterCharacter>(BossClass, Transform, nullptr, nullptr, ESpawnActorCollisionHandlingMethod::AlwaysSpawn);
		FindFProperty<FObjectProperty>(AASMonsterCharacter::StaticClass(), TEXT("MonsterDefinition"))->SetObjectPropertyValue_InContainer(Boss, Fixture);
		Boss->FinishSpawning(Transform);
		Boss->SetDayBehavior(EASMonsterDayBehavior::ProximityAggro);
		if (bWithController)
		{
			Boss->SpawnDefaultController();
			if (auto* AI = Cast<AAIController>(Boss->GetController()))
				if (auto* Brain = AI->GetBrainComponent()) Brain->StopLogic(TEXT("Movement regression test"));
		}
		auto* Phase = Boss->FindComponentByClass<UASHumanoidBossPhaseComponent>();
		Phase->State.Stage = Config.RequiredPhase == 2 ? EASHumanoidBossStage::TwoHand : bEnraged ? EASHumanoidBossStage::OneHandEnraged : EASHumanoidBossStage::OneHand;
		Boss->GetCharacterMovement()->Velocity = FVector(100, 0, 0);
		if (!Boss->GetCombatComponent()->TryRequestPatternAttackById(Entry->PatternId, Player)) { AddError(TEXT("Could not start test combo")); Boss->Destroy(); return nullptr; }
		auto* Spec = Boss->GetAbilitySystemComponent()->FindAbilitySpecFromClass(UASHumanoidBossChargeAbility::StaticClass());
		auto* Ability = Spec ? Cast<UASHumanoidBossChargeAbility>(Spec->GetPrimaryInstance()) : nullptr;
		if (!Ability || !Ability->IsActive()) { AddError(TEXT("Authored montage did not start an active combo")); Boss->Destroy(); return nullptr; }
		return Ability;
	};
	auto Cleanup = [](UASHumanoidBossChargeAbility* Ability)
	{
		if (!Ability) return;
		auto* Owner = CastChecked<AASMonsterCharacter>(Ability->GetOwnerCharacter());
		Owner->GetAbilitySystemComponent()->CancelAllAbilities(); Owner->Destroy();
	};

	auto* SideState = World->SpawnActor<AASPlayerState>();
	auto* SidePlayer = World->SpawnActor<AASPlayerCharacter>(PlayerClass, FVector(250, 190, 100), FRotator::ZeroRotator, Params);
	SidePlayer->SetPlayerState(SideState); SidePlayer->OnRep_PlayerState();
	auto* SideASC = SideState->GetAbilitySystemComponent();
	SideASC->SetNumericAttributeBase(UASHealthAttributeSet::GetMaxHealthAttribute(), 10000);
	SideASC->SetNumericAttributeBase(UASHealthAttributeSet::GetHealthAttribute(), 10000);
	for (const FName Name : {FName(TEXT("Charge1H")), FName(TEXT("Charge2H"))})
	{
		for (bool bContact : {false, true})
		{
			Player->SetActorLocation(FVector(bContact ? 400 : 1200, 0, 100));
			Player->GetCharacterMovement()->StopMovementImmediately();
			const float BodyRadius = BossClass->GetDefaultObject<AASMonsterCharacter>()->GetCapsuleComponent()->GetScaledCapsuleRadius();
			SidePlayer->SetActorLocation(FVector(400 - BodyRadius - Player->GetCapsuleComponent()->GetScaledCapsuleRadius() - 8, BodyRadius + SidePlayer->GetCapsuleComponent()->GetScaledCapsuleRadius() + 40, 100));
			SidePlayer->GetCharacterMovement()->StopMovementImmediately();
			if (auto* Charge = Start(Name, true))
			{
				auto* Owner = Charge->GetOwnerCharacter();
				if (bContact)
				{
					// The previous run may still hold reaction tags or the re-stagger protection; start from a clean player.
					const FGameplayTag ReactionTags[] = { ASGameplayTags::State_KnockedDown, ASGameplayTags::State_Staggered,
						ASGameplayTags::State_StaggerProtected, ASGameplayTags::State_KnockdownPhase_Falling,
						ASGameplayTags::State_KnockdownPhase_Lying, ASGameplayTags::State_KnockdownPhase_GettingUp,
						ASGameplayTags::State_KnockdownPhase_Groggy };
					for (const FGameplayTag& Tag : ReactionTags) PlayerASC->SetLooseGameplayTagCount(Tag, 0, EGameplayTagReplicationState::TagAndCountToAll);
					// A freshly spawned test player can sit in MOVE_None, which never lands; start it walking like a real player.
					Player->GetCharacterMovement()->SetMovementMode(MOVE_Walking);
				}
				bool bUppercutLanded = false;
				bool bSawGettingUpAfterLanding = false;
				bool bSawGroggy = false;
				bool bRectangle = false;
				for (TActorIterator<AASMonsterAttackIndicatorActor> It(World); It; ++It)
					if (It->GetOwner() == Owner && !It->IsActorBeingDestroyed()) bRectangle |= It->GetShape() == EASMonsterAttackIndicatorShape::Rectangle;
				TestTrue(TEXT("Native Spider lane is a rectangle"), bRectangle);
				const float SideBefore = SideASC->GetNumericAttribute(UASHealthAttributeSet::GetHealthAttribute());
				const float Before = PlayerASC->GetNumericAttribute(UASHealthAttributeSet::GetHealthAttribute());
				float BeforeUppercut = -1;
				int32 ContactReports = 0;
				auto* ContactSource = World->GetSubsystem<UASCombatTargetSubsystem>();
				const FDelegateHandle ContactHandle = ContactSource->OnPlayerDamageContact.AddLambda([&](AActor* Instigator, AActor* Target, bool)
				{
					if (Instigator == Owner && Target == Player) ++ContactReports;
				});
				bool bRecovery = false; bool bUppercut = false; float Furthest = 0; FVector FollowupOrigin = FVector::ZeroVector; uint64 Frame = GFrameCounter;
				for (int32 Index = 0; Index < (bContact ? 400 : 150) && Charge->IsActive(); ++Index)
				{
					TGuardValue<uint64> Counter(GFrameCounter, ++Frame); World->Tick(LEVELTICK_All, 0.02f);
					if (bContact && BeforeUppercut >= 0 && !bUppercutLanded
						&& PlayerASC->GetNumericAttribute(UASHealthAttributeSet::GetHealthAttribute()) < BeforeUppercut)
					{
						bUppercutLanded = true;
						const EASKnockdownPhase Phase = Player->GetKnockdownPhase();
						TestTrue(TEXT("The uppercut knocks the groggy player down"), Phase == EASKnockdownPhase::Falling || Phase == EASKnockdownPhase::Lying);
					}
					if (bContact && Player->GetKnockdownPhase() == EASKnockdownPhase::Groggy)
					{
						bSawGroggy = true;
						TestFalse(TEXT("The uppercut has not landed while groggy"), bUppercutLanded);
					}
					if (bContact && Player->GetKnockdownPhase() == EASKnockdownPhase::GettingUp)
					{
						// The player may already be up before the boss finishes its recovery, so watch for it here too.
						bSawGettingUpAfterLanding = true;
					}
					Furthest = FMath::Max(Furthest, static_cast<float>(Owner->GetActorLocation().X));
					if (Charge->Config.MissRecoveryMontage) bRecovery |= Owner->GetMesh()->GetAnimInstance()->Montage_IsPlaying(Charge->Config.MissRecoveryMontage);
					if (Charge->bUppercutStarted)
					{
						if (!bUppercut)
						{
							FollowupOrigin = Owner->GetActorLocation();
							BeforeUppercut = PlayerASC->GetNumericAttribute(UASHealthAttributeSet::GetHealthAttribute());
							if (auto* Area = Charge->UppercutIndicator.Get())
							{
								TestEqual(TEXT("Uppercut announces a circle"), Area->GetShape(), EASMonsterAttackIndicatorShape::Circle);
								TestEqual(TEXT("Uppercut circle radius is 5m"), Area->GetRadius(), 500.0f);
								TestTrue(TEXT("Uppercut circle is centered on the first player hit"), FVector::Dist2D(Area->GetActorLocation(), Player->GetActorLocation()) < 1);
							}
						}
						else TestTrue(TEXT("Charge stays stopped during uppercut"), FVector::Dist2D(FollowupOrigin, Owner->GetActorLocation()) < 1);
						bUppercut = true;
					}
					else if (Charge->IsActive() && Owner->GetActorLocation().X > 0 && Owner->GetActorLocation().X < Charge->GetResolvedChargeDistance() - 1)
					{
						TestTrue(TEXT("Charge montage remains active throughout travel"), Owner->GetMesh()->GetAnimInstance()->Montage_IsActive(Charge->Config.ActionMontage));
					}
				}
				ContactSource->OnPlayerDamageContact.Remove(ContactHandle);
				TestEqual(TEXT("Shared contact event reports the body hit and the uppercut, and nothing on a miss"), ContactReports, bContact ? 2 : 0);
				TestTrue(TEXT("Charge actually moves"), Furthest > 100);
				if (bContact) TestTrue(TEXT("Contact stops charge before passing the player"), Furthest < 400);
				else TestTrue(TEXT("Miss travels to the end"), Furthest > 750);
				TestFalse(TEXT("Charge finishes"), Charge->IsActive());
				if (bContact)
				{
					TestTrue(TEXT("The uppercut landing was observed"), bUppercutLanded);
					for (int32 Index = 0; Index < 300 && Player->GetKnockdownPhase() != EASKnockdownPhase::None; ++Index)
					{
						TGuardValue<uint64> Counter(GFrameCounter, ++Frame); World->Tick(LEVELTICK_All, 0.02f);
						if (Player->GetKnockdownPhase() == EASKnockdownPhase::GettingUp)
						{
							bSawGettingUpAfterLanding = true;
						}
					}
					TestEqual(TEXT("The player gets up after the uppercut"), Player->GetKnockdownPhase(), EASKnockdownPhase::None);
					TestTrue(TEXT("The charge contact made the player groggy first"), bSawGroggy);
					TestTrue(TEXT("The player gets up after the knockdown"), bSawGettingUpAfterLanding);
				}
				TestEqual(TEXT("Only contact enables uppercut"), bUppercut, bContact);
				TestEqual(TEXT("Recovery animation is used only on a missed charge"), bRecovery, !bContact);
				if (bContact) TestTrue(TEXT("Uppercut hits the contact target"), BeforeUppercut > PlayerASC->GetNumericAttribute(UASHealthAttributeSet::GetHealthAttribute()));
				if (bContact) TestTrue(TEXT("Charge applies contact damage"), PlayerASC->GetNumericAttribute(UASHealthAttributeSet::GetHealthAttribute()) < Before);
				else TestEqual(TEXT("Miss applies no damage"), PlayerASC->GetNumericAttribute(UASHealthAttributeSet::GetHealthAttribute()), Before);
				if (bContact) TestTrue(TEXT("Uppercut area also hits a nearby side player"), SideASC->GetNumericAttribute(UASHealthAttributeSet::GetHealthAttribute()) < SideBefore);
				else TestEqual(TEXT("Missed charge cannot damage the side player"), SideASC->GetNumericAttribute(UASHealthAttributeSet::GetHealthAttribute()), SideBefore);
				Cleanup(Charge);
			}
		}
	}
	SidePlayer->SetActorEnableCollision(false);
	for (const FName Name : {FName(TEXT("Charge1H")), FName(TEXT("Charge2H"))})
	{
		const auto* Entry = Resolved.FindPattern(ASHumanoidBossTags::GetSpecialPatternTag(Name));
		TestEqual(TEXT("Charge starts from 6m"), Entry->MinRange, 600.0f);
		const auto& Authored = Entry->RuntimeConfig.Get<FASHumanoidBossChargeConfig>();
		{
			// Both grips start the run from frame zero so the windup pose flows into the first step.
			const auto& RunSegment = Authored.ActionMontage->SlotAnimTracks[0].AnimTrack.AnimSegments[0];
			TestEqual(TEXT("Charge run begins at source frame zero"), RunSegment.AnimStartTime, 0.0f);
			TestNotNull(TEXT("Missed charge has a return animation"), Authored.MissRecoveryMontage.Get());
		}
		if (Name == FName(TEXT("Charge1H")))
		{
			auto* Source13 = LoadObject<UAnimSequence>(nullptr, TEXT("/Game/ApocalypseSurvival/Characters/Enemy/HumanoidBoss/Asset170/Animations/Giant170_1H_Attack_13_Seq"));
			auto* Source6 = LoadObject<UAnimSequence>(nullptr, TEXT("/Game/ApocalypseSurvival/Characters/Enemy/HumanoidBoss/Asset170/Animations/Giant170_1H_Attack_06_Seq"));
			const auto& Segment = Authored.ActionMontage->SlotAnimTracks[0].AnimTrack.AnimSegments[0];
			TestEqual(TEXT("One-hand charge begins at frame zero"), Segment.AnimStartTime, 0.0f);
			TestTrue(TEXT("One-hand charge ends at source frame 40"), FMath::IsNearlyEqual(Segment.AnimEndTime, Source13->GetTimeAtFrame(40)));
			TestTrue(TEXT("Uppercut hit maps exactly to source frame 35"), FMath::IsNearlyEqual(Authored.UppercutHitFraction * Authored.UppercutMontage->GetPlayLength(), Source6->GetTimeAtFrame(35)));
			TestNotNull(TEXT("Miss has a separate return animation"), Authored.MissRecoveryMontage.Get());
		}
		TestEqual(TEXT("Both grips charge at twice the old speed"), Authored.MoveSpeed, 3600.0f);
		TestEqual(TEXT("No extra launch delay consumes the action montage"), Authored.MovementStartDelay, 0.0f);
		TestFalse(TEXT("Action cannot auto blend to idle"), Authored.ActionMontage->bEnableAutoBlendOut);
		TestEqual(*FString::Printf(TEXT("%s charge can start up to 35m"), *Name.ToString()), Entry->MaxRange, 3500.0f);
		for (const float Distance : {700.0f, 1400.0f, 3500.0f})
		{
			Player->SetActorLocation(FVector(Distance, 0, 100));
			Player->GetCharacterMovement()->StopMovementImmediately();
			if (auto* Charge = Start(Name, true, true))
			{
				TestEqual(TEXT("Travel is initial target distance plus exactly 7m"), Charge->GetResolvedChargeDistance(), Distance + 700.0f, 0.01f);
				Player->SetActorLocation(FVector(Distance, 600, 100));
				const FRotator InitialFacing = Charge->GetOwnerCharacter()->GetActorRotation();
				auto* Owner = Charge->GetOwnerCharacter(); uint64 Frame = GFrameCounter;
				for (int32 Index = 0; Index < 180 && Charge->IsActive(); ++Index)
				{
					TGuardValue<uint64> Counter(GFrameCounter, ++Frame); World->Tick(LEVELTICK_All, 0.02f);
				}
				TestTrue(TEXT("Charge capsule does not turn toward the dodging target"), Owner->GetActorRotation().Equals(InitialFacing, 0.1f));
				TestTrue(TEXT("Dodged charge reaches snapshot endpoint"), FMath::IsNearlyEqual(static_cast<float>(Owner->GetActorLocation().X), Distance + 700, 2));
				TestFalse(TEXT("Dodged charge has no uppercut"), Charge->bUppercutStarted);
				Cleanup(Charge);
			}
		}
	}
	Player->SetActorLocation(FVector(1200, 0, 100));
	if (auto* Charge = Start(TEXT("Charge1H"), true, false, true))
	{
		TestTrue(TEXT("Enraged charge preparation is 20 percent shorter"), FMath::IsNearlyEqual(Charge->Config.WindupTime, 0.12f));
		TestEqual(TEXT("Preparation buff does not double charge travel speed"), Charge->Config.MoveSpeed, 3600.0f);
		TestFalse(TEXT("Giant charge does not inherit the Spider dust Cue"), Charge->GetChargeMoveCueTag() == ASBossSpiderPresentationTags::Charge_Move);
		TestFalse(TEXT("Giant charge does not inherit the Spider stop Cue"), Charge->GetChargeStopCueTag() == ASBossSpiderPresentationTags::Charge_Stop);
		TestEqual(TEXT("Giant charge Cues come from its pattern config"), Charge->GetChargeMoveCueTag(), Charge->Config.MoveCueTag);
		TestTrue(TEXT("Charge preparation uses Attack Charge Begin"), Charge->Config.WindupMontage->GetName().Contains(TEXT("Attack_Charge_Begin")));
		Cleanup(Charge);
	}
	const ECollisionChannel OriginalObjectType = Player->GetCapsuleComponent()->GetCollisionObjectType();
	Player->GetCapsuleComponent()->SetCollisionObjectType(ECC_WorldDynamic);
	Player->SetActorLocation(FVector(400, 0, 100));
	Player->GetCharacterMovement()->StopMovementImmediately();
	if (auto* Charge = Start(TEXT("Charge1H"), true))
	{
		const float Before = PlayerASC->GetNumericAttribute(UASHealthAttributeSet::GetHealthAttribute());
		uint64 Frame = GFrameCounter;
		for (int32 Index = 0; Index < 120 && Charge->IsActive() && !Charge->bUppercutStarted; ++Index)
		{
			TGuardValue<uint64> Counter(GFrameCounter, ++Frame); World->Tick(LEVELTICK_All, 0.02f);
		}
		TestTrue(TEXT("Custom collision channel player still triggers uppercut"), Charge->bUppercutStarted);
		TestTrue(TEXT("Contact is damaged before the uppercut"), Before > PlayerASC->GetNumericAttribute(UASHealthAttributeSet::GetHealthAttribute()));
		TestTrue(TEXT("Pre-move contact does not push player forward"), FMath::Abs(Player->GetActorLocation().X - 400) < 2);
		Cleanup(Charge);
	}
	Player->GetCapsuleComponent()->SetCollisionObjectType(OriginalObjectType);
	const auto SpawnChargeWall = [&]()
	{
		auto* Wall = World->SpawnActor<AStaticMeshActor>(FVector(500, 0, 200), FRotator::ZeroRotator);
		if (!TestNotNull(TEXT("Charge wall fixture"), Wall)) return Wall;
		Wall->GetStaticMeshComponent()->SetMobility(EComponentMobility::Movable);
		Wall->GetStaticMeshComponent()->SetStaticMesh(LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Cube.Cube")));
		Wall->GetStaticMeshComponent()->SetCollisionProfileName(TEXT("BlockAll"));
		Wall->GetStaticMeshComponent()->SetCollisionResponseToChannel(ECC_GameTraceChannel2, ECR_Ignore);
		Wall->SetActorScale3D(FVector(1, 5, 5));
		return Wall;
	};
	for (const bool bWallBeforeWindup : {true, false})
	{
		Player->SetActorLocation(FVector(650, 0, 100));
		Player->GetCharacterMovement()->StopMovementImmediately();
		const float Before = PlayerASC->GetNumericAttribute(UASHealthAttributeSet::GetHealthAttribute());
		AStaticMeshActor* Wall = bWallBeforeWindup ? SpawnChargeWall() : nullptr;
		if (auto* Charge = Start(TEXT("Charge1H"), true))
		{
			auto* Owner = Charge->GetOwnerCharacter();
			const double StartX = Owner->GetActorLocation().X;
			double LaneEndX = StartX;
			for (TActorIterator<AASMonsterAttackIndicatorActor> It(World); It; ++It)
			{
				if (It->GetOwner() == Owner && !It->IsActorBeingDestroyed()
					&& It->GetShape() == EASMonsterAttackIndicatorShape::Rectangle)
				{
					LaneEndX = It->GetActorLocation().X + It->GetLength() * 0.5;
					TestEqual(TEXT("The charge lane uses the resolved travel distance"),
						It->GetLength(), Charge->GetResolvedChargeDistance());
					break;
				}
			}

			if (bWallBeforeWindup)
			{
				TestTrue(TEXT("A wall present at windup shortens the lane"), LaneEndX > 100.0 && LaneEndX < 450.0);
			}
			else
			{
				TestTrue(TEXT("The initial lane covers the full clear path"), FMath::IsNearlyEqual(LaneEndX - StartX, 800.0));
				Wall = SpawnChargeWall();
			}
			uint64 Frame = GFrameCounter;
			for (int32 Index = 0; Index < 120 && Charge->IsActive(); ++Index)
			{
				TGuardValue<uint64> Counter(GFrameCounter, ++Frame); World->Tick(LEVELTICK_All, 0.02f);
			}
			const double StopX = Owner->GetActorLocation().X;
			TestTrue(TEXT("Ordinary wall stops charge before penetration"), StopX > 100.0 && StopX < 400.0);
			TestFalse(TEXT("Wall contact cannot trigger uppercut"), Charge->bUppercutStarted);
			TestEqual(TEXT("Charge cannot damage a player behind the wall"),
				PlayerASC->GetNumericAttribute(UASHealthAttributeSet::GetHealthAttribute()), Before);
			if (bWallBeforeWindup)
			{
				TestTrue(TEXT("The charge stops where its wall-clipped warning ended"), FMath::IsNearlyEqual(StopX, LaneEndX, 3.0));
			}
			Cleanup(Charge);
		}
		if (Wall) Wall->Destroy();
	}
	Player->SetActorLocation(FVector(400, 0, 100));
	Player->GetCharacterMovement()->StopMovementImmediately();
	PlayerASC->AddLooseGameplayTag(ASGameplayTags::State_Invulnerable_Debug);
	if (auto* Charge = Start(TEXT("Charge1H"), true))
	{
		const float Before = PlayerASC->GetNumericAttribute(UASHealthAttributeSet::GetHealthAttribute());
		bool bUppercut = false; uint64 Frame = GFrameCounter;
		for (int32 Index = 0; Index < 150 && Charge->IsActive(); ++Index)
		{
			TGuardValue<uint64> Counter(GFrameCounter, ++Frame); World->Tick(LEVELTICK_All, 0.02f);
			bUppercut |= Charge->bUppercutStarted;
		}
		TestEqual(TEXT("Fully blocked contact deals no health damage"), PlayerASC->GetNumericAttribute(UASHealthAttributeSet::GetHealthAttribute()), Before);
		TestTrue(TEXT("Invulnerable contact still triggers uppercut"), bUppercut);
		Cleanup(Charge);
	}
	PlayerASC->RemoveLooseGameplayTag(ASGameplayTags::State_Invulnerable_Debug);
	Player->SetActorLocation(FVector(400, 0, 100));
	if (auto* Charge = Start(TEXT("Charge1H"), true))
	{
		Cleanup(Charge);
		TestFalse(TEXT("Cancellation ends native charge"), Charge->IsActive());
		TestFalse(TEXT("Cancellation clears uppercut timer"), World->GetTimerManager().TimerExists(Charge->UppercutTimer));
		TestFalse(TEXT("Cancellation removes uppercut indicator"), Charge->UppercutIndicator.IsValid());
	}
	EndHumanoidFixtureActors(World); Instance->Shutdown(); GEngine->DestroyWorldContext(World); World->DestroyWorld(false);
	return true;
}


IMPLEMENT_SIMPLE_AUTOMATION_TEST(FASHumanoidBossLeapTest, "ApocalypseSurvival.Boss.Humanoid.ChargedLeap", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FASHumanoidBossLeapTest::RunTest(const FString& Parameters)
{
	auto* Instance = NewObject<UGameInstance>(GEngine);
	Instance->InitializeStandalone(FName(TEXT("HumanoidLeapTest")));
	UWorld* World = Instance->GetWorld();
	World->InitializeActorsForPlay(FURL()); World->GetWorldSettings()->NotifyBeginPlay();
	auto* Floor = World->SpawnActor<AStaticMeshActor>(FVector(0, 0, -50), FRotator::ZeroRotator);
	Floor->GetStaticMeshComponent()->SetMobility(EComponentMobility::Movable);
	Floor->GetStaticMeshComponent()->SetStaticMesh(LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Cube.Cube")));
	Floor->GetStaticMeshComponent()->SetCollisionProfileName(TEXT("BlockAll")); Floor->SetActorScale3D(FVector(100, 100, 1));
	UClass* BossClass = LoadClass<AASMonsterCharacter>(nullptr, TEXT("/Game/ApocalypseSurvival/Characters/Enemy/HumanoidBoss/BP_HumanoidBoss.BP_HumanoidBoss_C"));
	UClass* PlayerClass = LoadClass<AASPlayerCharacter>(nullptr, TEXT("/Game/ApocalypseSurvival/Characters/Player/BluePrints/BP_PlayerCharacter_Jaei.BP_PlayerCharacter_Jaei_C"));
	if (!BossClass || !PlayerClass) { AddError(TEXT("Missing fixture classes")); return false; }
	FActorSpawnParameters Params; Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	auto* State = World->SpawnActor<AASPlayerState>();
	auto* Player = World->SpawnActor<AASPlayerCharacter>(PlayerClass, FVector(180, 0, 100), FRotator::ZeroRotator, Params);
	Player->SetPlayerState(State); Player->OnRep_PlayerState();
	auto* PlayerASC = State->GetAbilitySystemComponent();
	PlayerASC->SetNumericAttributeBase(UASHealthAttributeSet::GetMaxHealthAttribute(), 10000);
	PlayerASC->SetNumericAttributeBase(UASHealthAttributeSet::GetHealthAttribute(), 10000);
	const auto* Original = BossClass->GetDefaultObject<AASMonsterCharacter>()->GetMonsterDefinition();
	FASResolvedMonsterPatternSet Resolved; Original->PatternSet->ResolvePatternSet(Resolved);
	TestEqual(TEXT("Seven basics plus ten special patterns"), Resolved.PatternEntries.Num(), 17);

	for (const bool bTwo : {false, true})
	{
		const auto* Entry = Resolved.FindPattern(ASHumanoidBossTags::GetPhaseSweepTag(bTwo));
		if (bTwo) { TestTrue(TEXT("Charged leap is disabled in phase two"), !Entry || !Entry->bEnabled); continue; }
		if (!TestNotNull(TEXT("Replaced sweep is present"), Entry)) continue;
		const auto* Authored = Entry->RuntimeConfig.GetPtr<FASHumanoidBossLeapConfig>();
		if (!TestNotNull(TEXT("Sweep now uses charged leap settings"), Authored)) continue;
		TestTrue(TEXT("Authored leap is valid"), Authored->IsValid());
		TestEqual(TEXT("Minimum leap radius is 6.5m"), Authored->GetRadiusForHealth(1), 650.0f);
		TestEqual(TEXT("Maximum leap radius is 15m at 60 percent health"), Authored->GetRadiusForHealth(0.6f), 1500.0f);
		TestEqual(TEXT("Radius caps at 15m below 60 percent health"), Authored->GetRadiusForHealth(0.51f), 1500.0f);
		TestEqual(TEXT("Midpoint radius is 10.75m at 80 percent health"), Authored->GetRadiusForHealth(0.8f), 1075.0f);
		TestEqual(TEXT("Dedicated leap arc rises 1m"), Authored->JumpPath->GetVectorValue(0.4f).Z, 100.0);
		const auto* Guard = Resolved.FindPattern(ASHumanoidBossTags::GetSpecialPatternTag(TEXT("Guard2H")));
		TestEqual(TEXT("Guard jump arc remains independent"), Guard->RuntimeConfig.Get<FASHumanoidBossComboConfig>().JumpPathCurve->GetVectorValue(0.4f).Z, 500.0);
		for (float Distance : {799.0f, 800.0f, 801.0f, 1500.0f, 1501.0f})
		{
			const FTransform ProbeTransform(FVector(0, 0, 410));
			auto* Probe = World->SpawnActor<AASMonsterCharacter>(BossClass, ProbeTransform, Params);
			Player->SetActorLocation(Probe->GetActorLocation() + FVector(Distance, 0, 0));
			TestEqual(TEXT("Leap includes 8m through 15m by center distance"), Probe->GetCombatComponent()->IsTargetInPatternRangeById(Entry->PatternId, Player), Distance >= 800 && Distance <= 1500);
			Probe->Destroy();
		}

		TestEqual(TEXT("Full health charges for 2 seconds"), Authored->GetChargeTime(1), 2.0f);
		TestEqual(TEXT("80 percent health charges for 2.75 seconds"), Authored->GetChargeTime(0.8f), 2.75f);
		TestEqual(TEXT("Maximum charge reached at 60 percent health"), Authored->GetChargeTime(0.6f), 3.5f);
		TestEqual(TEXT("Leap minimum is 8m inclusive"), Entry->MinRange, 800.0f);
		TestEqual(TEXT("Leap reaches 15m"), Entry->MaxRange, 1500.0f);
		TestEqual(TEXT("Charge is capped at 3.5 seconds"), Authored->GetChargeTime(0), 3.5f);
		auto* Source = LoadObject<UAnimSequence>(nullptr, TEXT("/Game/ApocalypseSurvival/Characters/Enemy/HumanoidBoss/Asset170/Animations/Giant170_1H_Attack_Charge_03_Seq"));
		TestTrue(TEXT("Flight ends on the frame-50 impact at the attack's play rate"), FMath::IsNearlyEqual(Authored->FlightDuration, Source->GetTimeAtFrame(50) / Authored->AttackPlayRate, 0.001f));
		TestEqual(TEXT("Leap attack plays at original speed"), Authored->AttackPlayRate, 1.0f);
		for (bool bCancel : {false, true})
		{
			Player->SetActorLocation(FVector(1100, 0, 100)); Player->GetCharacterMovement()->StopMovementImmediately();
			auto* Fixture = DuplicateObject<UASMonsterDefinition>(Original, World);
			Fixture->PatternSet = DuplicateObject<UASMonsterPatternSet>(Original->PatternSet, Fixture);
			Fixture->PatternSet->ParentPatternSet = nullptr; Fixture->PatternSet->PatternEntries = {*Entry};
			auto& TestEntry = Fixture->PatternSet->PatternEntries[0];
			TestEntry.AbilityClass = UASHumanoidBossLeapAbility::StaticClass(); TestEntry.MinRange = 0; TestEntry.MaxRange = 2000;
			auto& Config = TestEntry.RuntimeConfig.GetMutable<FASHumanoidBossLeapConfig>(); Config.AttackPlayRate = Authored->AttackPlayRate;
			const FTransform Transform(FVector(0, 0, 410));
			auto* Boss = World->SpawnActorDeferred<AASMonsterCharacter>(BossClass, Transform, nullptr, nullptr, ESpawnActorCollisionHandlingMethod::AlwaysSpawn);
			FindFProperty<FObjectProperty>(AASMonsterCharacter::StaticClass(), TEXT("MonsterDefinition"))->SetObjectPropertyValue_InContainer(Boss, Fixture);
			Boss->FinishSpawning(Transform); Boss->SetDayBehavior(EASMonsterDayBehavior::ProximityAggro);
			auto* Phase = Boss->FindComponentByClass<UASHumanoidBossPhaseComponent>(); Phase->State.Stage = bTwo ? EASHumanoidBossStage::TwoHand : EASHumanoidBossStage::OneHand;
			const float HealthFraction = bCancel ? 0.6f : 1.0f;
			Phase->State.Stage = bCancel ? EASHumanoidBossStage::OneHandEnraged : EASHumanoidBossStage::OneHand;
			Boss->GetAbilitySystemComponent()->SetNumericAttributeBase(UASHealthAttributeSet::GetHealthAttribute(), Boss->GetAbilitySystemComponent()->GetNumericAttribute(UASHealthAttributeSet::GetMaxHealthAttribute()) * HealthFraction);
			const float Before = PlayerASC->GetNumericAttribute(UASHealthAttributeSet::GetHealthAttribute());
			if (!TestTrue(TEXT("Charged leap starts"), Boss->GetCombatComponent()->TryRequestPatternAttackById(Entry->PatternId, Player))) { Boss->Destroy(); continue; }
			auto* Spec = Boss->GetAbilitySystemComponent()->FindAbilitySpecFromClass(UASHumanoidBossLeapAbility::StaticClass());
			auto* Ability = Spec ? Cast<UASHumanoidBossLeapAbility>(Spec->GetPrimaryInstance()) : nullptr;
			if (!TestNotNull(TEXT("Leap instance"), Ability)) { Boss->Destroy(); continue; }
			TestTrue(TEXT("Cast snapshots the health-based charge time"), FMath::IsNearlyEqual(Ability->WindupDuration, Authored->GetChargeTime(HealthFraction) * Phase->GetAttackWindupScale() - Config.FlightDuration));
			TestTrue(TEXT("Damage radius snapshots health independently of charge duration"), FMath::IsNearlyEqual(Ability->ChargedRadius, Config.GetRadiusForHealth(HealthFraction)));
			const FRotator InitialFacing = Boss->GetActorRotation();
			bool bBegin = false, bLoop = false, bAttack = false, bCancelledInAir = false, bCheckedRecoveryRate = false, bSawFlight = false;
			float FlightStartZ = 0, PeakRise = 0;
			uint64 Frame = GFrameCounter;
			for (int32 Index = 0; Index < 600 && Ability->IsActive(); ++Index)
			{
				auto* Anim = Boss->GetMesh()->GetAnimInstance();
				bBegin |= Anim->Montage_IsPlaying(Config.ChargeBegin); bLoop |= Anim->Montage_IsPlaying(Config.ChargeLoop); bAttack |= Anim->Montage_IsPlaying(Config.Attack);
				if (!Ability->MotionId.IsSet() && !bAttack) TestEqual(TEXT("Charging deals no early damage"), PlayerASC->GetNumericAttribute(UASHealthAttributeSet::GetHealthAttribute()), Before);
				if (Ability->MotionId.IsSet() && World->GetTimerManager().GetTimerRemaining(Ability->LandingTimer) > 0.03f)
					TestEqual(TEXT("Leap deals no damage before frame 50"), PlayerASC->GetNumericAttribute(UASHealthAttributeSet::GetHealthAttribute()), Before);
				if (Ability->MotionId.IsSet() && !bSawFlight) { bSawFlight = true; FlightStartZ = Boss->GetActorLocation().Z; }
				if (bCancel && Ability->MotionId.IsSet()) { bCancelledInAir = true; Boss->GetAbilitySystemComponent()->CancelAllAbilities(); break; }
				TGuardValue<uint64> Counter(GFrameCounter, ++Frame); World->Tick(LEVELTICK_All, 0.02f);
				if (bSawFlight) PeakRise = FMath::Max(PeakRise, static_cast<float>(Boss->GetActorLocation().Z - FlightStartZ));
				if (Ability->IsActive()) TestTrue(TEXT("Leap capsule facing stays fixed"), Boss->GetActorRotation().Equals(InitialFacing, 0.1f));
				// Montage_GetPlayRate returns zero once the montage enters its final blend-out.
				if (bAttack && !Ability->MotionId.IsSet() && Ability->IsActive() && World->GetTimerManager().GetTimerRemaining(Ability->RecoveryTimer) > 0.3f)
				{
					bCheckedRecoveryRate = true;
					TestEqual(TEXT("Leap recovery returns to 1x playback"), Anim->Montage_GetPlayRate(Config.Attack), 1.0f);
				}
			}
			TestTrue(TEXT("Begin and loop both play before the attack"), bBegin && bLoop && bAttack);
			TestFalse(TEXT("Leap finishes or cancels"), Ability->IsActive());
			TestFalse(TEXT("Leap motion is cleaned up"), Ability->MotionId.IsSet());
			if (bCancel)
			{
				TestTrue(TEXT("Test cancels during actual jump"), bCancelledInAir);
				TestEqual(TEXT("Cancelled leap never deals damage"), PlayerASC->GetNumericAttribute(UASHealthAttributeSet::GetHealthAttribute()), Before);
			}
			else
			{
				TestTrue(TEXT("Recovery playback rate was actually checked"), bCheckedRecoveryRate);
				TestTrue(TEXT("Actual leap stays near a 1m rise"), PeakRise >= 70 && PeakRise <= 105);
				TestTrue(TEXT("Completed leap damages player at the announced landing"), PlayerASC->GetNumericAttribute(UASHealthAttributeSet::GetHealthAttribute()) < Before);
			}
			Boss->Destroy();
		}
	}
	EndHumanoidFixtureActors(World); Instance->Shutdown(); GEngine->DestroyWorldContext(World); World->DestroyWorld(false);
	return true;
}


IMPLEMENT_SIMPLE_AUTOMATION_TEST(FASHumanoidBossFrameScheduleTest, "ApocalypseSurvival.Boss.Humanoid.FrameSchedule", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FASHumanoidBossFrameScheduleTest::RunTest(const FString& Parameters)
{
	const FString Base = TEXT("/Game/ApocalypseSurvival/Characters/Enemy/HumanoidBoss/");
	auto* Patterns = LoadObject<UASHumanoidBossPatternSet>(nullptr, TEXT("/Game/ApocalypseSurvival/Data/Enemy/PatternSets/DA_PatternSet_HumanoidBoss"));
	if (!TestNotNull(TEXT("Authored frame preset"), Patterns)) return false;
	FASResolvedMonsterPatternSet Resolved; Patterns->ResolvePatternSet(Resolved);
	auto Time = [&](const FString& Name, int32 Frame)
	{
		auto* Source = LoadObject<UAnimSequence>(nullptr, *(Base + TEXT("Asset170/Animations/Giant170_") + Name));
		return Source ? Source->GetTimeAtFrame(Frame) : -1.0f;
	};
	for (int32 Variant = 1; Variant <= 3; ++Variant)
	{
		const auto* Entry = Resolved.FindPattern(ASHumanoidBossTags::GetPhaseMeleeTag(false, Variant));
		if (!TestNotNull(TEXT("Basic frame entry"), Entry)) continue;
		auto* CDO = Entry->AbilityClass->GetDefaultObject();
		auto* Property = FindFProperty<FObjectProperty>(UASHumanoidBossMeleeAbility::StaticClass(), TEXT("AnimMontage"));
		auto* Montage = Cast<UAnimMontage>(Property->GetObjectPropertyValue_InContainer(CDO));
		if (!TestNotNull(TEXT("Basic hit montage"), Montage)) continue;
		const float Expected = Time(FString::Printf(TEXT("1H_Attack_%02d_Seq"), Variant), Variant == 1 ? 50 : Variant == 2 ? 30 : 45);
		TestTrue(TEXT("Basic notify is placed on the requested source frame"), Montage->Notifies.Num() == 1 && FMath::IsNearlyEqual(Montage->Notifies[0].GetTriggerTime(), Expected));
	}
	const auto* Approach = Resolved.FindPattern(ASHumanoidBossTags::GetSpecialPatternTag(TEXT("Approach1H")));
	const auto* Slam = Resolved.FindPattern(ASHumanoidBossTags::GetSpecialPatternTag(TEXT("Slam1H")));
	const auto* Spin = Resolved.FindPattern(ASHumanoidBossTags::GetSpecialPatternTag(TEXT("Spin1H")));
	if (!Approach || !Slam || !Spin) { AddError(TEXT("Missing frame-tuned combos")); return false; }
	const auto& ApproachConfig = Approach->RuntimeConfig.Get<FASHumanoidBossComboConfig>();
	TestTrue(TEXT("Second approach travels until its hit frame"), ApproachConfig.Steps[1].bMoveUntilHit);
	TestEqual(TEXT("Configured approach distance stays 3.6m"), ApproachConfig.Steps[0].TravelDistance + ApproachConfig.Steps[1].TravelDistance, 360.0f);
	TestEqual(TEXT("First approach radius matches basic attack"), ApproachConfig.Steps[0].Radius, 650.0f);
	TestEqual(TEXT("Second approach radius matches first"), ApproachConfig.Steps[1].Radius, 650.0f);
	TestEqual(TEXT("Second approach covers 200 degrees"), ApproachConfig.Steps[1].Angle, 200.0f);
	TestEqual(TEXT("First recovery plays at original speed"), ApproachConfig.Steps[0].RecoveryTimeScale, 1.0f);
	TestEqual(TEXT("Second windup keeps original timing"), ApproachConfig.Steps[1].WindupTimeScale, 1.0f);
	// Montage seconds reached at a windup = windup * (montage length / step duration).
	auto MontageTime = [](const UAnimMontage* Montage, float Seconds, float Duration) { return Montage ? Seconds * Montage->GetPlayLength() / Duration : -1.0f; };
	auto NotifyAt = [&](const UAnimMontage* Montage, int32 Index, float Expected)
	{
		const TArray<float> Hits = UASHumanoidBossPatternAbility::GetMontageHitTimes(Montage);
		return Hits.IsValidIndex(Index) && FMath::IsNearlyEqual(Hits[Index], Expected, 0.001f);
	};
	const auto& First = ApproachConfig.Steps[0]; const auto& Second = ApproachConfig.Steps[1];
	TestTrue(TEXT("Approach first swing hits frame 50"), FMath::IsNearlyEqual(MontageTime(First.Montage, First.Windup, First.Duration), Time(TEXT("1H_Attack_01_Seq"), 50), 0.001f));
	TestTrue(TEXT("Approach second swing hits frame 45"), FMath::IsNearlyEqual(MontageTime(Second.Montage, Second.Windup, Second.Duration), Time(TEXT("1H_Attack_03_Seq"), 45), 0.001f));
	TestTrue(TEXT("Approach hit notifies sit on frames 50 and 45"), NotifyAt(First.Montage, 0, Time(TEXT("1H_Attack_01_Seq"), 50)) && NotifyAt(Second.Montage, 0, Time(TEXT("1H_Attack_03_Seq"), 45)));
	const auto& SlamStep = Slam->RuntimeConfig.Get<FASHumanoidBossComboConfig>().Steps[0];
	TestTrue(TEXT("Normal slam hits frame 50"), FMath::IsNearlyEqual(MontageTime(SlamStep.Montage, SlamStep.Windup, SlamStep.Duration), Time(TEXT("1H_Attack_08_Seq"), 50), 0.001f));
	TestTrue(TEXT("Enraged slam hits frame 60 of its own montage"), FMath::IsNearlyEqual(MontageTime(SlamStep.EnragedMontage, SlamStep.EnragedWindup, SlamStep.EnragedDuration), Time(TEXT("1H_Attack_09_Seq"), 60), 0.001f));
	TestTrue(TEXT("Slam hit notifies sit on frames 50 and 60"), NotifyAt(SlamStep.Montage, 0, Time(TEXT("1H_Attack_08_Seq"), 50)) && NotifyAt(SlamStep.EnragedMontage, 0, Time(TEXT("1H_Attack_09_Seq"), 60)));
	const auto& SpinStep = Spin->RuntimeConfig.Get<FASHumanoidBossComboConfig>().Steps[0];
	TestTrue(TEXT("Spin first pulse hits frame 40"), FMath::IsNearlyEqual(MontageTime(SpinStep.Montage, SpinStep.Windup, SpinStep.Duration), Time(TEXT("1H_Attack_04_Seq"), 40), 0.001f));
	TestTrue(TEXT("Spin second pulse hits frame 60"), FMath::IsNearlyEqual(MontageTime(SpinStep.Montage, SpinStep.Windup + SpinStep.SecondHitDelay, SpinStep.Duration), Time(TEXT("1H_Attack_04_Seq"), 60), 0.001f));
	TestTrue(TEXT("Spin hit notifies sit on frames 40 and 60"), NotifyAt(SpinStep.Montage, 0, Time(TEXT("1H_Attack_04_Seq"), 40)) && NotifyAt(SpinStep.Montage, 1, Time(TEXT("1H_Attack_04_Seq"), 60)));
	return true;
}


IMPLEMENT_SIMPLE_AUTOMATION_TEST(FASHumanoidBossBasicTempoTest, "ApocalypseSurvival.Boss.Humanoid.BasicTempo", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FASHumanoidBossBasicTempoTest::RunTest(const FString& Parameters)
{
	auto* Instance = NewObject<UGameInstance>(GEngine);
	Instance->InitializeStandalone(FName(TEXT("HumanoidBasicTempoTest")));
	UWorld* World = Instance->GetWorld();
	World->InitializeActorsForPlay(FURL()); World->GetWorldSettings()->NotifyBeginPlay();
	auto* Floor = World->SpawnActor<AStaticMeshActor>(FVector(0, 0, -50), FRotator::ZeroRotator);
	Floor->GetStaticMeshComponent()->SetMobility(EComponentMobility::Movable);
	Floor->GetStaticMeshComponent()->SetStaticMesh(LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Cube.Cube")));
	Floor->GetStaticMeshComponent()->SetCollisionProfileName(TEXT("BlockAll")); Floor->SetActorScale3D(FVector(100, 100, 1));
	UClass* BossClass = LoadClass<AASMonsterCharacter>(nullptr, TEXT("/Game/ApocalypseSurvival/Characters/Enemy/HumanoidBoss/BP_HumanoidBoss.BP_HumanoidBoss_C"));
	UClass* PlayerClass = LoadClass<AASPlayerCharacter>(nullptr, TEXT("/Game/ApocalypseSurvival/Characters/Player/BluePrints/BP_PlayerCharacter_Jaei.BP_PlayerCharacter_Jaei_C"));
	if (!BossClass || !PlayerClass) { AddError(TEXT("Missing fixture classes")); return false; }
	FActorSpawnParameters Params; Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	auto* State = World->SpawnActor<AASPlayerState>();
	auto* Player = World->SpawnActor<AASPlayerCharacter>(PlayerClass, FVector(180, 0, 100), FRotator::ZeroRotator, Params);
	Player->SetPlayerState(State); Player->OnRep_PlayerState();
	auto* PlayerASC = State->GetAbilitySystemComponent();
	PlayerASC->SetNumericAttributeBase(UASHealthAttributeSet::GetMaxHealthAttribute(), 10000);
	PlayerASC->SetNumericAttributeBase(UASHealthAttributeSet::GetHealthAttribute(), 10000);
	const auto* Original = BossClass->GetDefaultObject<AASMonsterCharacter>()->GetMonsterDefinition();
	FASResolvedMonsterPatternSet Resolved; Original->PatternSet->ResolvePatternSet(Resolved);
	TestEqual(TEXT("Seven basics plus ten special patterns"), Resolved.PatternEntries.Num(), 17);


	for (int32 Variant = 1; Variant <= 3; ++Variant)
	for (bool bEnraged : {false, true})
	{
		Player->SetActorLocation(FVector(450, 0, 100)); Player->GetCharacterMovement()->StopMovementImmediately();
		const auto* Entry = Resolved.FindPattern(ASHumanoidBossTags::GetPhaseMeleeTag(false, Variant));
		if (!TestNotNull(TEXT("Tempo entry"), Entry)) continue;
		const auto& Config = Entry->RuntimeConfig.Get<FASHumanoidBossMeleeConfig>();
		auto* Fixture = DuplicateObject<UASMonsterDefinition>(Original, World);
		Fixture->PatternSet = DuplicateObject<UASMonsterPatternSet>(Original->PatternSet, Fixture);
		Fixture->PatternSet->ParentPatternSet = nullptr; Fixture->PatternSet->PatternEntries = {*Entry};
		const FTransform Transform(FVector(0, 0, 410));
		auto* Boss = World->SpawnActorDeferred<AASMonsterCharacter>(BossClass, Transform, nullptr, nullptr, ESpawnActorCollisionHandlingMethod::AlwaysSpawn);
		FindFProperty<FObjectProperty>(AASMonsterCharacter::StaticClass(), TEXT("MonsterDefinition"))->SetObjectPropertyValue_InContainer(Boss, Fixture);
		Boss->FinishSpawning(Transform); Boss->SetDayBehavior(EASMonsterDayBehavior::ProximityAggro);
		auto* Phase = Boss->FindComponentByClass<UASHumanoidBossPhaseComponent>(); Phase->State.Stage = bEnraged ? EASHumanoidBossStage::OneHandEnraged : EASHumanoidBossStage::OneHand;
		const float Before = PlayerASC->GetNumericAttribute(UASHealthAttributeSet::GetHealthAttribute());
		const float CastTime = World->GetTimeSeconds();
		if (!TestTrue(TEXT("Tempo attack starts"), Boss->GetCombatComponent()->TryRequestPatternAttackById(Entry->PatternId, Player))) { Boss->Destroy(); continue; }
		auto* Spec = Boss->GetAbilitySystemComponent()->FindAbilitySpecFromClass(Entry->AbilityClass);
		auto* Ability = Spec ? Cast<UASHumanoidBossMeleeAbility>(Spec->GetPrimaryInstance()) : nullptr;
		if (!TestNotNull(TEXT("Tempo ability instance"), Ability)) { Boss->Destroy(); continue; }
		float NormalDelay = 0; Ability->ResolveHitDelay(NormalDelay);
		const auto& ApproachConfig = Resolved.FindPattern(ASHumanoidBossTags::GetSpecialPatternTag(TEXT("Approach1H")))->RuntimeConfig.Get<FASHumanoidBossComboConfig>();
		TestTrue(TEXT("Basic attacks play at original speed"), FMath::IsNearlyEqual(Config.MontagePlayRate, 1.0f));
		if (Variant == 1) TestTrue(TEXT("First basic attack matches first approach hit timing"), FMath::IsNearlyEqual(NormalDelay, ApproachConfig.Steps[0].Windup, 0.001f));
		TestTrue(TEXT("Basic startup keeps phase windup modifier"), FMath::IsNearlyEqual(Ability->WindupDuration, NormalDelay * Phase->GetAttackWindupScale()));
		TestTrue(TEXT("Startup montage matches configured phase speed"), FMath::IsNearlyEqual(Boss->GetMesh()->GetAnimInstance()->Montage_GetPlayRate(Ability->AnimMontage), Config.MontagePlayRate / Phase->GetAttackWindupScale()));
		float HitTime = -1; uint64 Frame = GFrameCounter;
		for (int32 Index = 0; Index < 600 && Ability->IsActive(); ++Index)
		{
			TGuardValue<uint64> Counter(GFrameCounter, ++Frame); World->Tick(LEVELTICK_All, 0.005f);
			if (HitTime < 0 && PlayerASC->GetNumericAttribute(UASHealthAttributeSet::GetHealthAttribute()) < Before)
			{
				HitTime = World->GetTimeSeconds();
				TestTrue(TEXT("Damage occurs at the accelerated frame time"), FMath::IsNearlyEqual(HitTime - CastTime, NormalDelay * Phase->GetAttackWindupScale(), 0.015f));
				TInlineComponentArray<UStaticMeshComponent*> Weapons(Boss);
				for (const auto* Weapon : Weapons)
				{
					if (!Weapon->GetName().Contains(TEXT("Greatsword"))) continue;
					const FVector GripWorld = Weapon->GetComponentTransform().TransformPosition(FVector(7, 0, 15));
					const FVector ConfiguredGrip = Weapon->GetRelativeTransform().TransformPosition(FVector(7, 0, 15));
					const FVector ExpectedWorld = Boss->GetMesh()->GetSocketTransform(TEXT("HandGrip_R")).TransformPosition(ConfiguredGrip);
					TestTrue(TEXT("Animated attack keeps the authored sword alignment attached to the palm"), FVector::Dist(GripWorld, ExpectedWorld) < 1.0f);
				}
				TestTrue(TEXT("Recovery keeps the configured montage speed"), FMath::IsNearlyEqual(Boss->GetMesh()->GetAnimInstance()->Montage_GetPlayRate(Ability->AnimMontage), Config.MontagePlayRate, 0.01f));
			}
			if (HitTime >= 0 && World->GetTimeSeconds() - HitTime < Config.RecoveryTime - 0.01f)
				TestFalse(TEXT("No next pattern during recovery"), Boss->GetCombatComponent()->CanRequestPatternById(Entry->PatternId, Player));
		}
		TestTrue(TEXT("Attack actually hits"), HitTime >= 0);
		TestTrue(TEXT("Recovery lasts the configured time"), FMath::IsNearlyEqual(World->GetTimeSeconds() - HitTime, Config.RecoveryTime, 0.015f));
		TestFalse(TEXT("Recovery stops montage and returns to locomotion idle"), Boss->GetMesh()->GetAnimInstance()->Montage_IsActive(Ability->AnimMontage));
		Boss->Destroy();
	}
	auto* PlayerController = World->SpawnActor<APlayerController>();
	PlayerController->Possess(Player);
	Player->SetPlayerState(State); Player->OnRep_PlayerState();
	Player->SetActorLocation(FVector(10000, 0, 100));
	auto* TrackingBoss = World->SpawnActor<AASMonsterCharacter>(BossClass, FVector(0, 0, 410), FRotator::ZeroRotator, Params);
	auto* AI = World->SpawnActor<AASMonsterAIController>(); AI->Possess(TrackingBoss);
	AI->StopAggroLoop();
	TrackingBoss->GetTargetingComponent()->ForceAggro(Player, 1);
	TrackingBoss->ConfigureSpawnHome(FVector::ZeroVector, 100, 50, 0, 100, 200, 1);
	AI->bNightAggressive = false; AI->bContinueTrackingNightTarget = false;
	Player->SetActorLocation(FVector(10000, 0, 100));
	TrackingBoss->SetActorLocation(FVector(1000, 0, 410));
	AI->UpdateAggroAndMovement();
	TestTrue(TEXT("Engaged giant retains its target 90m away in daytime"), TrackingBoss->GetTargetingComponent()->GetTargetActor() == Player);
	TestTrue(TEXT("Engaged giant requests pursuit beyond all cast ranges"), AI->MoveTarget.Get() == Player);
	TestFalse(TEXT("Engaged giant cannot return home due to distance"), AI->bReturningToSpawn);
	TestTrue(TEXT("Engaged giant keeps persistent pursuit"), AI->bContinueTrackingNightTarget);

	EndHumanoidFixtureActors(World); Instance->Shutdown(); GEngine->DestroyWorldContext(World); World->DestroyWorld(false);
	return true;
}


IMPLEMENT_SIMPLE_AUTOMATION_TEST(FASHumanoidMechatitanFingersTest,
	"ApocalypseSurvival.Boss.Humanoid.MechatitanFingers", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FASHumanoidMechatitanFingersTest::RunTest(const FString& Parameters)
{
	auto* Mesh = LoadObject<USkeletalMesh>(nullptr, TEXT("/Game/FAB/Mechatitan/Character/SK_Mechatitan.SK_Mechatitan"));
	auto* Skeleton = LoadObject<USkeleton>(nullptr, TEXT("/Game/FAB/Mechatitan/Character/SKEL_Mechatitan.SKEL_Mechatitan"));
	if (!TestNotNull(TEXT("Mechatitan mesh"), Mesh) || !TestNotNull(TEXT("Original Mechatitan skeleton"), Skeleton)) return false;
	TestTrue(TEXT("Appearance retains its original skeleton instead of sharing Manny"), Mesh->GetSkeleton() == Skeleton);
	const auto& Ref = Mesh->GetRefSkeleton(); const auto& SkeletonRef = Skeleton->GetReferenceSkeleton();
	for (const TCHAR* Clip : {TEXT("MT_Giant170_1H-B_Idle_Seq"), TEXT("MT_AM_Giant_1H_Attack_01_Clip0"), TEXT("MT_Giant170_2H-B_Idle_Seq")})
	{
		const FString Path = FString(TEXT("/Game/FAB/Mechatitan/BossRetarget/Final/Animations/")) + Clip;
		auto* Animation = LoadObject<UAnimSequence>(nullptr, *Path);
		if (!TestNotNull(TEXT("Dedicated retargeted finger animation"), Animation)) continue;
		TestTrue(TEXT("Retargeted animation uses the original Mechatitan skeleton"), Animation->GetSkeleton() == Skeleton);
		int32 Checked = 0, AnimatedFingerSamples = 0;
		for (int32 Index = 0; Index < Ref.GetNum(); ++Index)
		{
			const auto Name = Ref.GetBoneName(Index); const auto Bone = Name.ToString();
			if (!(Bone.StartsWith(TEXT("thumb")) || Bone.StartsWith(TEXT("index")) || Bone.StartsWith(TEXT("middle")) || Bone.StartsWith(TEXT("ring")) || Bone.StartsWith(TEXT("pinky")))) continue;
			const int32 SkeletonIndex = SkeletonRef.FindBoneIndex(Name);
			if (!TestTrue(TEXT("Finger exists on the original skeleton"), SkeletonIndex != INDEX_NONE)) continue;
			TestTrue(TEXT("Mesh and animation skeleton keep the same finger bind rotation"), Ref.GetRefBonePose()[Index].GetRotation().AngularDistance(SkeletonRef.GetRefBonePose()[SkeletonIndex].GetRotation()) < 0.001f);
			for (const double Fraction : {0.0, 0.5})
			{
				FTransform Pose;
				Animation->GetBoneTransform(Pose, FSkeletonPoseBoneIndex(SkeletonIndex), FAnimExtractContext(Animation->GetPlayLength() * Fraction, false), true);
				TestFalse(TEXT("Retargeted finger pose remains finite"), Pose.ContainsNaN());
				if (Pose.GetRotation().AngularDistance(Ref.GetRefBonePose()[Index].GetRotation()) > 0.05f) ++AnimatedFingerSamples;
				TestTrue(TEXT("Retarget preserves the model finger length"), FMath::IsNearlyEqual(Pose.GetTranslation().Size(), Ref.GetRefBonePose()[Index].GetTranslation().Size(), 0.15));
			}
			++Checked;
		}
		TestTrue(TEXT("Both hands are covered by the finger checks"), Checked >= 30);
		TestTrue(TEXT("Original finger animation is not replaced by the open reference pose"), AnimatedFingerSamples > 0);
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FASBossSharedBehaviorFlagsTest, "ApocalypseSurvival.Boss.Humanoid.SharedBehaviorFlags", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FASBossSharedBehaviorFlagsTest::RunTest(const FString& Parameters)
{
	// Shared AI/combat code reads these flags; they must reproduce the former hard-coded boss checks.
	const FASMonsterPatternBehavior& Generic = GetDefault<UASMonsterPatternSet>()->Behavior;
	TestFalse(TEXT("Generic monsters keep distance-limited targeting"), Generic.bIgnoreTargetingDistance);
	TestFalse(TEXT("Generic monsters do not retain pursuit"), Generic.bRetainPursuitOnceEngaged);
	TestFalse(TEXT("Generic monsters stop path following on commit"), Generic.bAbilityOwnsPatternMovement);
	TestFalse(TEXT("Generic monsters measure surface range"), Generic.bMeasureRangeFromCenter);
	TestFalse(TEXT("Generic monsters approach with every pattern"), Generic.bApproachUsingReadyPatternsOnly);
	TestEqual(TEXT("Generic monsters keep their speed"), Generic.MoveSpeedMultiplier, 1.0f);

	const FASMonsterPatternBehavior& Spider = GetDefault<UASBossSpiderPatternSet>()->Behavior;
	TestTrue(TEXT("Boss Spider ignores targeting distance"), Spider.bIgnoreTargetingDistance);
	TestFalse(TEXT("Boss Spider keeps its pursuit rules"), Spider.bRetainPursuitOnceEngaged);
	TestFalse(TEXT("Boss Spider AI still stops path following"), Spider.bAbilityOwnsPatternMovement);
	TestFalse(TEXT("Boss Spider keeps surface range"), Spider.bMeasureRangeFromCenter);
	TestEqual(TEXT("Boss Spider keeps its 1.3x move speed"), Spider.MoveSpeedMultiplier, 1.3f);

	for (const TCHAR* Path : {TEXT("/Game/ApocalypseSurvival/Data/Enemy/PatternSets/DA_PatternSet_HumanoidBoss.DA_PatternSet_HumanoidBoss")})
	{
		const auto* Asset = LoadObject<UASMonsterPatternSet>(nullptr, Path);
		if (!TestNotNull(TEXT("Humanoid pattern set asset"), Asset)) continue;
		const FASMonsterPatternBehavior& Humanoid = Asset->Behavior;
		TestTrue(TEXT("Humanoid ignores targeting distance"), Humanoid.bIgnoreTargetingDistance);
		TestTrue(TEXT("Humanoid retains pursuit"), Humanoid.bRetainPursuitOnceEngaged);
		TestTrue(TEXT("Humanoid abilities own movement"), Humanoid.bAbilityOwnsPatternMovement);
		TestTrue(TEXT("Humanoid measures center range"), Humanoid.bMeasureRangeFromCenter);
		TestTrue(TEXT("Humanoid approaches with ready patterns only"), Humanoid.bApproachUsingReadyPatternsOnly);
		TestEqual(TEXT("Humanoid speed comes from its phase multipliers"), Humanoid.MoveSpeedMultiplier, 1.0f);
	}
	if (const auto* SpiderAsset = LoadObject<UASMonsterPatternSet>(nullptr, TEXT("/Game/ApocalypseSurvival/Data/Enemy/PatternSets/DA_PatternSet_BossSpider.DA_PatternSet_BossSpider")))
	{
		TestTrue(TEXT("Boss Spider asset ignores targeting distance"), SpiderAsset->Behavior.bIgnoreTargetingDistance);
		TestEqual(TEXT("Boss Spider asset keeps 1.3x move speed"), SpiderAsset->Behavior.MoveSpeedMultiplier, 1.3f);
	}
	else AddError(TEXT("Boss Spider pattern set asset is missing"));
	return true;
}

#endif
