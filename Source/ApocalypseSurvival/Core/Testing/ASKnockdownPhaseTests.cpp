#if WITH_DEV_AUTOMATION_TESTS

#include "Misc/AutomationTest.h"
#include "AbilitySystemComponent.h"
#include "Characters/Player/ASPlayerCharacter.h"
#include "Core/Framework/ASPlayerState.h"
#include "Engine/Engine.h"
#include "Engine/GameInstance.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "GameFramework/WorldSettings.h"
#include "GAS/ASAbilityTags.h"
#include "TimerManager.h"
#include "UObject/UnrealType.h"
#include <limits>

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FASKnockdownTimingTest,
	"ApocalypseSurvival.Combat.KnockdownPhase.Timing",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FASKnockdownTimingTest::RunTest(const FString& Parameters)
{
	const FASKnockdownTiming Standard = AASPlayerCharacter::ComputeKnockdownTiming(1.0f, 0.6f, 0.8f, true);
	TestTrue(TEXT("Lying duration is 0.4 seconds"), FMath::IsNearlyEqual(Standard.LyingDuration, 0.4f, KINDA_SMALL_NUMBER));
	TestTrue(TEXT("Control lock includes get-up"), FMath::IsNearlyEqual(Standard.ControlLockDuration, 1.8f, KINDA_SMALL_NUMBER));

	const FASKnockdownTiming Short = AASPlayerCharacter::ComputeKnockdownTiming(0.45f, 0.6f, 0.8f, true);
	TestEqual(TEXT("Fall is not cut short"), Short.LyingDuration, 0.0f);
	TestTrue(TEXT("Short down time still includes fall and get-up"), FMath::IsNearlyEqual(Short.ControlLockDuration, 1.4f, KINDA_SMALL_NUMBER));

	const FASKnockdownTiming Unlocked = AASPlayerCharacter::ComputeKnockdownTiming(1.0f, 0.6f, 0.8f, false);
	TestTrue(TEXT("Get-up is excluded when control unlocks"), FMath::IsNearlyEqual(Unlocked.ControlLockDuration, 1.0f, KINDA_SMALL_NUMBER));

	const FASKnockdownTiming Invalid = AASPlayerCharacter::ComputeKnockdownTiming(
		std::numeric_limits<float>::quiet_NaN(), -1.0f, std::numeric_limits<float>::quiet_NaN(), true);
	TestEqual(TEXT("Negative and NaN down time become zero"), Invalid.LyingDuration, 0.0f);
	TestEqual(TEXT("Negative fall becomes zero"), Invalid.FallDuration, 0.0f);
	TestEqual(TEXT("NaN get-up becomes zero"), Invalid.GetUpDuration, 0.0f);
	TestEqual(TEXT("Invalid inputs cannot extend lock"), Invalid.ControlLockDuration, 0.0f);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FASKnockdownPhaseProgressionTest,
	"ApocalypseSurvival.Combat.KnockdownPhase.Progression",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FASKnockdownPhaseProgressionTest::RunTest(const FString& Parameters)
{
	UGameInstance* Instance = NewObject<UGameInstance>(GEngine);
	Instance->InitializeStandalone(FName(TEXT("KnockdownPhaseTest")));
	UWorld* World = Instance->GetWorld();
	World->InitializeActorsForPlay(FURL());
	World->GetWorldSettings()->NotifyBeginPlay();
	UClass* PlayerClass = LoadClass<AASPlayerCharacter>(nullptr,
		TEXT("/Game/ApocalypseSurvival/Characters/Player/BluePrints/BP_PlayerCharacter_Jaei.BP_PlayerCharacter_Jaei_C"));
	if (!TestNotNull(TEXT("Player character blueprint"), PlayerClass))
	{
		Instance->Shutdown();
		GEngine->DestroyWorldContext(World);
		World->DestroyWorld(false);
		return false;
	}

	FActorSpawnParameters Spawn;
	Spawn.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	auto* PlayerState = World->SpawnActor<AASPlayerState>();
	auto* Player = World->SpawnActor<AASPlayerCharacter>(PlayerClass, FVector(0, 0, 100), FRotator::ZeroRotator, Spawn);
	Player->SetPlayerState(PlayerState);
	Player->OnRep_PlayerState();
	FindFProperty<FObjectProperty>(AASPlayerCharacter::StaticClass(), TEXT("KnockdownMontage"))
		->SetObjectPropertyValue_InContainer(Player, nullptr);
	UAbilitySystemComponent* ASC = PlayerState->GetAbilitySystemComponent();
	TArray<EASKnockdownPhase> Phases;
	bool bSawMultiplePhases = false;
	const FGameplayTag PhaseTags[] = {
		ASGameplayTags::State_KnockdownPhase_Falling,
		ASGameplayTags::State_KnockdownPhase_Lying,
		ASGameplayTags::State_KnockdownPhase_GettingUp };
	TArray<FDelegateHandle> Handles;
	for (const FGameplayTag& Tag : PhaseTags)
	{
		Handles.Add(ASC->RegisterGameplayTagEvent(Tag, EGameplayTagEventType::NewOrRemoved).AddLambda(
			[ASC, &Phases, &bSawMultiplePhases, Tag](const FGameplayTag, const int32 NewCount)
			{
				int32 ActiveCount = 0;
				const FGameplayTag Candidates[] = { ASGameplayTags::State_KnockdownPhase_Falling,
					ASGameplayTags::State_KnockdownPhase_Lying, ASGameplayTags::State_KnockdownPhase_GettingUp };
				for (const FGameplayTag& Candidate : Candidates)
				{
					ActiveCount += ASC->HasMatchingGameplayTag(Candidate) ? 1 : 0;
				}
				bSawMultiplePhases |= ActiveCount > 1;
				if (NewCount > 0)
				{
					if (Tag == ASGameplayTags::State_KnockdownPhase_Falling) Phases.Add(EASKnockdownPhase::Falling);
					else if (Tag == ASGameplayTags::State_KnockdownPhase_Lying) Phases.Add(EASKnockdownPhase::Lying);
					else Phases.Add(EASKnockdownPhase::GettingUp);
				}
			}));
	}

	FASCombatImpactContext Impact;
	Impact.Preset = EASImpactPreset::Knockdown;
	Impact.PlayerReactionDurationOverride = 0.05f;
	Player->ApplyImpactReaction(Impact);
	TestEqual(TEXT("Knockdown starts in Falling"), Player->GetKnockdownPhase(), EASKnockdownPhase::Falling);
	uint64 Frame = GFrameCounter;
	const auto Advance = [&](const float Delta)
	{
		TGuardValue<uint64> Guard(GFrameCounter, ++Frame);
		World->GetTimerManager().Tick(Delta);
	};
	// A timer set outside a tick is activated by the next tick and fires on the one after, so step until the phase changes.
	constexpr float Step = 0.01f;
	const auto AdvanceUntil = [&](const EASKnockdownPhase Target, int32& OutSteps)
	{
		OutSteps = 0;
		while (OutSteps < 300 && Player->GetKnockdownPhase() != Target)
		{
			Advance(Step);
			++OutSteps;
		}
	};
	int32 FallSteps = 0, LyingSteps = 0, GetUpSteps = 0;
	AdvanceUntil(EASKnockdownPhase::Lying, FallSteps);
	TestEqual(TEXT("Fall enters Lying"), Player->GetKnockdownPhase(), EASKnockdownPhase::Lying);
	AdvanceUntil(EASKnockdownPhase::GettingUp, LyingSteps);
	TestEqual(TEXT("Lying enters GettingUp"), Player->GetKnockdownPhase(), EASKnockdownPhase::GettingUp);
	// The override is 0.05s with no montage, so lying lasts about 5 steps of 0.01s, not the 0.45s default.
	TestTrue(TEXT("Override controls lying duration before GettingUp"), LyingSteps >= 4 && LyingSteps <= 8);
	AdvanceUntil(EASKnockdownPhase::None, GetUpSteps);
	TestEqual(TEXT("All phases finish"), Player->GetKnockdownPhase(), EASKnockdownPhase::None);
	TestFalse(TEXT("KnockedDown is removed after recovery"), ASC->HasMatchingGameplayTag(ASGameplayTags::State_KnockedDown));
	TestFalse(TEXT("Staggered is removed after recovery"), ASC->HasMatchingGameplayTag(ASGameplayTags::State_Staggered));
	TestFalse(TEXT("Phase tags never overlap"), bSawMultiplePhases);
	TestTrue(TEXT("Phases are added in order"), Phases == TArray<EASKnockdownPhase>({ EASKnockdownPhase::Falling,
		EASKnockdownPhase::Lying, EASKnockdownPhase::GettingUp }));
	for (int32 Index = 0; Index < UE_ARRAY_COUNT(PhaseTags); ++Index)
	{
		ASC->RegisterGameplayTagEvent(PhaseTags[Index], EGameplayTagEventType::NewOrRemoved).Remove(Handles[Index]);
	}

	World->BeginTearingDown();
	for (TActorIterator<AActor> It(World); It; ++It) It->RouteEndPlay(EEndPlayReason::Quit);
	Instance->Shutdown();
	GEngine->DestroyWorldContext(World);
	World->DestroyWorld(false);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FASKnockdownInterruptTest,
	"ApocalypseSurvival.Combat.KnockdownPhase.Interrupt",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FASKnockdownInterruptTest::RunTest(const FString& Parameters)
{
	// Going down or dying during a knockdown must clear the phase, the reaction tags and every pending phase timer.
	const FGameplayTag Interrupts[] = { ASGameplayTags::State_Downed, ASGameplayTags::State_Dead };
	for (const FGameplayTag& Interrupt : Interrupts)
	{
		UGameInstance* Instance = NewObject<UGameInstance>(GEngine);
		Instance->InitializeStandalone(FName(TEXT("KnockdownInterruptTest")));
		UWorld* World = Instance->GetWorld();
		World->InitializeActorsForPlay(FURL());
		World->GetWorldSettings()->NotifyBeginPlay();
		UClass* PlayerClass = LoadClass<AASPlayerCharacter>(nullptr,
			TEXT("/Game/ApocalypseSurvival/Characters/Player/BluePrints/BP_PlayerCharacter_Jaei.BP_PlayerCharacter_Jaei_C"));
		if (!TestNotNull(TEXT("Player character blueprint"), PlayerClass))
		{
			Instance->Shutdown();
			GEngine->DestroyWorldContext(World);
			World->DestroyWorld(false);
			return false;
		}
		FActorSpawnParameters Spawn;
		Spawn.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
		auto* PlayerState = World->SpawnActor<AASPlayerState>();
		auto* Player = World->SpawnActor<AASPlayerCharacter>(PlayerClass, FVector(0, 0, 100), FRotator::ZeroRotator, Spawn);
		Player->SetPlayerState(PlayerState);
		Player->OnRep_PlayerState();
		FindFProperty<FObjectProperty>(AASPlayerCharacter::StaticClass(), TEXT("KnockdownMontage"))
			->SetObjectPropertyValue_InContainer(Player, nullptr);
		UAbilitySystemComponent* ASC = PlayerState->GetAbilitySystemComponent();

		uint64 Frame = GFrameCounter;
		const auto Advance = [&](const float Delta)
		{
			TGuardValue<uint64> Guard(GFrameCounter, ++Frame);
			World->GetTimerManager().Tick(Delta);
		};
		FASCombatImpactContext Impact;
		Impact.Preset = EASImpactPreset::Knockdown;
		Impact.PlayerReactionDurationOverride = 2.0f;
		Player->ApplyImpactReaction(Impact);
		for (int32 Step = 0; Step < 50 && Player->GetKnockdownPhase() != EASKnockdownPhase::Lying; ++Step) Advance(0.01f);
		TestEqual(TEXT("Knockdown reaches Lying before the interrupt"), Player->GetKnockdownPhase(), EASKnockdownPhase::Lying);

		ASC->AddLooseGameplayTag(Interrupt, 1, EGameplayTagReplicationState::TagAndCountToAll);
		TestEqual(TEXT("Interrupt clears the phase at once"), Player->GetKnockdownPhase(), EASKnockdownPhase::None);
		TestFalse(TEXT("Interrupt removes KnockedDown"), ASC->HasMatchingGameplayTag(ASGameplayTags::State_KnockedDown));
		TestFalse(TEXT("Interrupt removes Staggered"), ASC->HasMatchingGameplayTag(ASGameplayTags::State_Staggered));
		TestFalse(TEXT("Interrupt removes StaggerProtected"), ASC->HasMatchingGameplayTag(ASGameplayTags::State_StaggerProtected));

		// Run past the whole original knockdown so any stale phase timer would have fired and re-added a tag.
		for (int32 Step = 0; Step < 100; ++Step) Advance(0.05f);
		TestEqual(TEXT("No stale timer restarts a phase"), Player->GetKnockdownPhase(), EASKnockdownPhase::None);
		TestFalse(TEXT("No stale timer re-adds KnockedDown"), ASC->HasMatchingGameplayTag(ASGameplayTags::State_KnockedDown));
		TestFalse(TEXT("No stale timer re-adds Staggered"), ASC->HasMatchingGameplayTag(ASGameplayTags::State_Staggered));
		TestFalse(TEXT("No stale timer re-adds StaggerProtected"), ASC->HasMatchingGameplayTag(ASGameplayTags::State_StaggerProtected));

		World->BeginTearingDown();
		for (TActorIterator<AActor> It(World); It; ++It) It->RouteEndPlay(EEndPlayReason::Quit);
		Instance->Shutdown();
		GEngine->DestroyWorldContext(World);
		World->DestroyWorld(false);
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FASKnockdownGroggyTest,
	"ApocalypseSurvival.Combat.KnockdownPhase.GroggyThenKnockdown",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FASKnockdownGroggyTest::RunTest(const FString& Parameters)
{
	UGameInstance* Instance = NewObject<UGameInstance>(GEngine);
	Instance->InitializeStandalone(FName(TEXT("KnockdownGroggyTest")));
	UWorld* World = Instance->GetWorld();
	World->InitializeActorsForPlay(FURL());
	World->GetWorldSettings()->NotifyBeginPlay();
	UClass* PlayerClass = LoadClass<AASPlayerCharacter>(nullptr,
		TEXT("/Game/ApocalypseSurvival/Characters/Player/BluePrints/BP_PlayerCharacter_Jaei.BP_PlayerCharacter_Jaei_C"));
	if (!TestNotNull(TEXT("Player character blueprint"), PlayerClass))
	{
		Instance->Shutdown();
		GEngine->DestroyWorldContext(World);
		World->DestroyWorld(false);
		return false;
	}
	FActorSpawnParameters Spawn;
	Spawn.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	auto* PlayerState = World->SpawnActor<AASPlayerState>();
	auto* Player = World->SpawnActor<AASPlayerCharacter>(PlayerClass, FVector(0, 0, 100), FRotator(0, 37, 0), Spawn);
	Player->SetPlayerState(PlayerState);
	Player->OnRep_PlayerState();
	FindFProperty<FObjectProperty>(AASPlayerCharacter::StaticClass(), TEXT("KnockdownMontage"))
		->SetObjectPropertyValue_InContainer(Player, nullptr);
	UAbilitySystemComponent* ASC = PlayerState->GetAbilitySystemComponent();
	uint64 Frame = GFrameCounter;
	const auto Advance = [&](const float Delta)
	{
		TGuardValue<uint64> Guard(GFrameCounter, ++Frame);
		World->Tick(LEVELTICK_All, Delta);
	};
	const auto AdvanceUntil = [&](const EASKnockdownPhase Target, const int32 Limit, const float Delta)
	{
		for (int32 Step = 0; Step < Limit && Player->GetKnockdownPhase() != Target; ++Step) Advance(Delta);
	};

	// The charge contact: groggy, not a fall. The player turns toward the boss and cannot act.
	FASCombatImpactContext Groggy;
	Groggy.Preset = EASImpactPreset::Knockdown;
	Groggy.HitDirection = FVector::ForwardVector;
	Groggy.bAlignPlayerFallToHitDirection = true;
	Groggy.PlayerGroggyDuration = 1.0f;
	Player->ApplyImpactReaction(Groggy);
	TestEqual(TEXT("Charge contact starts Groggy"), Player->GetKnockdownPhase(), EASKnockdownPhase::Groggy);
	TestTrue(TEXT("Groggy blocks actions through Staggered"), ASC->HasMatchingGameplayTag(ASGameplayTags::State_Staggered));
	TestFalse(TEXT("Groggy is not a knockdown"), ASC->HasMatchingGameplayTag(ASGameplayTags::State_KnockedDown));
	TestFalse(TEXT("Groggy does not arm the re-stagger protection"), ASC->HasMatchingGameplayTag(ASGameplayTags::State_StaggerProtected));
	TestTrue(TEXT("Groggy faces the boss"), FMath::IsNearlyEqual(FMath::Abs(Player->GetActorRotation().Yaw), 180.0f, 0.1f));
	for (int32 Step = 0; Step < 10; ++Step) Advance(0.05f);
	TestEqual(TEXT("Groggy holds while the duration runs"), Player->GetKnockdownPhase(), EASKnockdownPhase::Groggy);

	// The uppercut: the knockdown replaces the groggy and pushes the player away along the hit direction.
	FASCombatImpactContext Uppercut;
	Uppercut.Preset = EASImpactPreset::Knockdown;
	Uppercut.HitDirection = FVector::ForwardVector;
	Uppercut.PlayerReactionDurationOverride = 0.3f;
	Uppercut.PlayerKnockbackDistance = 400.0f;
	Player->ApplyImpactReaction(Uppercut);
	TestEqual(TEXT("Uppercut replaces the groggy with a fall"), Player->GetKnockdownPhase(), EASKnockdownPhase::Falling);
	TestFalse(TEXT("Groggy tag is gone"), ASC->HasMatchingGameplayTag(ASGameplayTags::State_KnockdownPhase_Groggy));
	TestTrue(TEXT("Uppercut knockdown tags KnockedDown"), ASC->HasMatchingGameplayTag(ASGameplayTags::State_KnockedDown));
	const FVector Pending = Player->GetCharacterMovement()->PendingLaunchVelocity;
	TestTrue(TEXT("Knockback pushes along the hit direction"), Pending.X > 100.0f);
	TestTrue(TEXT("Knockback is a low arc"), Pending.Z > 0.0f && Pending.Z < 600.0f);
	AdvanceUntil(EASKnockdownPhase::GettingUp, 200, 0.02f);
	TestEqual(TEXT("The knockdown still reaches GettingUp"), Player->GetKnockdownPhase(), EASKnockdownPhase::GettingUp);
	AdvanceUntil(EASKnockdownPhase::None, 200, 0.02f);
	TestEqual(TEXT("Recovery ends the sequence"), Player->GetKnockdownPhase(), EASKnockdownPhase::None);
	TestFalse(TEXT("Recovery removes KnockedDown"), ASC->HasMatchingGameplayTag(ASGameplayTags::State_KnockedDown));
	TestFalse(TEXT("Recovery removes Staggered completely"), ASC->HasMatchingGameplayTag(ASGameplayTags::State_Staggered));

	// A groggy that is never followed by an uppercut ends by itself.
	ASC->SetLooseGameplayTagCount(ASGameplayTags::State_StaggerProtected, 0, EGameplayTagReplicationState::TagAndCountToAll);
	Groggy.PlayerGroggyDuration = 0.4f;
	Player->ApplyImpactReaction(Groggy);
	TestEqual(TEXT("Second groggy starts"), Player->GetKnockdownPhase(), EASKnockdownPhase::Groggy);
	AdvanceUntil(EASKnockdownPhase::None, 100, 0.02f);
	TestEqual(TEXT("An unfollowed groggy times out"), Player->GetKnockdownPhase(), EASKnockdownPhase::None);
	TestFalse(TEXT("Timeout removes Staggered"), ASC->HasMatchingGameplayTag(ASGameplayTags::State_Staggered));

	World->BeginTearingDown();
	for (TActorIterator<AActor> It(World); It; ++It) It->RouteEndPlay(EEndPlayReason::Quit);
	Instance->Shutdown();
	GEngine->DestroyWorldContext(World);
	World->DestroyWorld(false);
	return true;
}

#endif
