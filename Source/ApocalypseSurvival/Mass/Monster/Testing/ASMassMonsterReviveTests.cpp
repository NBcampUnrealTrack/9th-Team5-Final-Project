#if WITH_DEV_AUTOMATION_TESTS

#include "Characters/Player/Components/ASProgressionComponent.h"
#include "Characters/Player/Data/ASCharacterDefinition.h"
#include "Characters/Player/Data/ASProgressionData.h"
#include "Core/Framework/ASGameMode.h"
#include "Core/Framework/ASGameState.h"
#include "Core/Framework/ASPlayerState.h"
#include "Engine/DataTable.h"
#include "Engine/Engine.h"
#include "Engine/EngineBaseTypes.h"
#include "Engine/GameInstance.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/PlayerController.h"
#include "Items/Data/ASItemDefinition.h"
#include "Items/Loot/ASDroppedItem.h"
#include "Items/Loot/ASMonsterDropDefinition.h"
#include "Mass/Monster/Data/ASMassMonsterFragments.h"
#include "Mass/Monster/Data/ASMassMonsterTags.h"
#include "Mass/Monster/Data/Combat/ASMassMonsterAttackTiming.h"
#include "Mass/Monster/Data/Combat/ASMassMonsterReviveSupportTypes.h"
#include "Mass/Monster/Data/Combat/ASMassMonsterReviveTypes.h"
#include "Mass/Monster/Presentation/ASMassMonsterPresentationTypes.h"
#include "Mass/Monster/Processors/ASMassMonsterDeathProcessor.h"
#include "Mass/Monster/Processors/ASMassMonsterReviveSupportProcessor.h"
#include "Mass/Monster/Subsystems/ASMonsterTargetSubsystem.h"
#include "Mass/Monster/Targeting/ASMonsterTargetableComponent.h"
#include "MassCommonFragments.h"
#include "MassEntitySubsystem.h"
#include "MassExecutor.h"
#include "MassProcessingContext.h"
#include "MassSimulationSubsystem.h"
#include "Misc/AutomationTest.h"
#include "TimerManager.h"

namespace
{
	constexpr EAutomationTestFlags ReviveTestFlags = EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter;

	class FReviveTestWorld
	{
	public:
		explicit FReviveTestWorld(const FName Name, const bool bCreateGameMode = false)
		{
			GameInstance = NewObject<UGameInstance>(GEngine);
			GameInstance->InitializeStandalone(Name);
			World = GameInstance->GetWorld();
			FURL Url;
			if (bCreateGameMode)
			{
				const FString GameModeOption = TEXT("game=") + AASGameMode::StaticClass()->GetPathName();
				Url.AddOption(*GameModeOption);
				World->SetGameMode(Url);
			}
			World->InitializeActorsForPlay(Url);
			World->GetSubsystem<UMassSimulationSubsystem>()->PauseSimulation();
		}

		~FReviveTestWorld()
		{
			GameInstance->Shutdown();
			GEngine->DestroyWorldContext(World);
			World->DestroyWorld(false);
		}

		FMassEntityManager& GetManager() const
		{
			return World->GetSubsystem<UMassEntitySubsystem>()->GetMutableEntityManager();
		}

		template <typename ProcessorType>
		ProcessorType& CreateProcessor() const
		{
			ProcessorType* Processor = NewObject<ProcessorType>(World);
			Processor->CallInitialize(World, GetManager().AsShared());
			return *Processor;
		}

		void Run(UMassProcessor& Processor) const
		{
			UE::Mass::FProcessingContext Context(GetManager());
			UE::Mass::Executor::Run(Processor, Context);
		}

		void FlushNextTickTimers() const
		{
			++GFrameCounter;
			World->GetTimerManager().Tick(UE_SMALL_NUMBER);
			++GFrameCounter;
			World->GetTimerManager().Tick(UE_SMALL_NUMBER);
		}

		UWorld* World = nullptr;

	private:
		UGameInstance* GameInstance = nullptr;
	};

	FMassArchetypeHandle CreateArchetype(FMassEntityManager& Manager, TConstArrayView<const UScriptStruct*> Types)
	{
		FMassArchetypeCompositionDescriptor Composition;
		for (const UScriptStruct* Type : Types)
		{
			Composition.Add(Type);
		}
		return Manager.CreateArchetype(Composition);
	}

	FMassEntityHandle CreateMonster(FMassEntityManager& Manager, const FVector& Location,
		const FASMassMonsterConfigFragment& MonsterConfig, const FASMassMonsterReviveConfigFragment* ReviveConfig = nullptr,
		const bool bCorpse = false)
	{
		TArray<const UScriptStruct*> Types = {
			FTransformFragment::StaticStruct(), FASMassMonsterHealthFragment::StaticStruct(),
			FASMassMonsterBehaviorFragment::StaticStruct(), FASMassMonsterTargetFragment::StaticStruct(),
			FASMassMonsterCombatFragment::StaticStruct(), FASMassMonsterAttackTimingFragment::StaticStruct(),
			FASMassMonsterRuntimeStatsFragment::StaticStruct(), FASMassMonsterConfigFragment::StaticStruct()
		};
		FMassArchetypeSharedFragmentValues SharedValues;
		SharedValues.Add(Manager.GetOrCreateConstSharedFragment(MonsterConfig));
		if (ReviveConfig)
		{
			Types.Add(FASMassMonsterReviveFragment::StaticStruct());
			Types.Add(FASMassMonsterVisualStateFragment::StaticStruct());
			Types.Add(FASMassMonsterReviveConfigFragment::StaticStruct());
			SharedValues.Add(Manager.GetOrCreateConstSharedFragment(*ReviveConfig));
		}
		if (bCorpse)
		{
			Types.Add(FASMassMonsterDeadTag::StaticStruct());
		}
		SharedValues.Sort();
		const FMassEntityHandle Entity = Manager.CreateEntity(CreateArchetype(Manager, Types), SharedValues);
		Manager.GetFragmentDataChecked<FTransformFragment>(Entity).GetMutableTransform().SetLocation(Location);
		auto& Health = Manager.GetFragmentDataChecked<FASMassMonsterHealthFragment>(Entity);
		Health.CurrentHealth = bCorpse ? 0.0f : MonsterConfig.MaxHealth;
		Health.bDeathTimerStarted = bCorpse;
		if (ReviveConfig)
		{
			auto& Revive = Manager.GetFragmentDataChecked<FASMassMonsterReviveFragment>(Entity);
			Revive.bCanSelfRevive = ReviveConfig->bCanSelfRevive;
			if (bCorpse)
			{
				Health.DeathTimeRemaining = ReviveConfig->CorpseDuration;
				Revive.State = EASMassMonsterReviveState::Dead;
			}
		}
		return Entity;
	}

	FMassEntityHandle CreateDoctor(FMassEntityManager& Manager, const FASMassMonsterReviveSupportConfigFragment& Config)
	{
		const UScriptStruct* Types[] = {
			FTransformFragment::StaticStruct(), FASMassMonsterHealthFragment::StaticStruct(),
			FASMassMonsterBehaviorFragment::StaticStruct(), FASMassMonsterTargetFragment::StaticStruct(),
			FASMassMonsterConfigFragment::StaticStruct(),
			FASMassMonsterReviveSupportFragment::StaticStruct(), FASMassMonsterVisualStateFragment::StaticStruct(),
			FASMassMonsterCombatFragment::StaticStruct(), FASMassMonsterAttackTimingFragment::StaticStruct(),
			FASMassMonsterHitReactionFragment::StaticStruct(), FASMassMonsterReviveSupportConfigFragment::StaticStruct()
		};
		FMassArchetypeSharedFragmentValues SharedValues;
		SharedValues.Add(Manager.GetOrCreateConstSharedFragment(Config));
		SharedValues.Add(Manager.GetOrCreateConstSharedFragment(FASMassMonsterConfigFragment{}));
		SharedValues.Sort();
		return Manager.CreateEntity(CreateArchetype(Manager, Types), SharedValues);
	}

	int32 CountDrops(const UWorld& World)
	{
		int32 Count = 0;
		for (TActorIterator<AASDroppedItem> It(&World); It; ++It)
		{
			++Count;
		}
		return Count;
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FASZombieWalkerSelfReviveTest,
	"ApocalypseSurvival.Mass.Zombie.WalkerSelfRevive", ReviveTestFlags)

bool FASZombieWalkerSelfReviveTest::RunTest(const FString& Parameters)
{
	FReviveTestWorld Fixture(TEXT("ZombieWalkerSelfReviveTest"));
	FASMassMonsterReviveConfigFragment Config;
	Config.bCanSelfRevive = true;
	Config.GetUpDuration = Config.DownedDuration;
	FMassEntityManager& Manager = Fixture.GetManager();
	const FMassEntityHandle Walker = CreateMonster(Manager, FVector::ZeroVector, {}, &Config);
	auto& Health = Manager.GetFragmentDataChecked<FASMassMonsterHealthFragment>(Walker);
	auto& Revive = Manager.GetFragmentDataChecked<FASMassMonsterReviveFragment>(Walker);
	auto& Visual = Manager.GetFragmentDataChecked<FASMassMonsterVisualStateFragment>(Walker);
	auto& Stats = Manager.GetFragmentDataChecked<FASMassMonsterRuntimeStatsFragment>(Walker);
	auto& Combat = Manager.GetFragmentDataChecked<FASMassMonsterCombatFragment>(Walker);
	const FASMassMonsterRuntimeStatsFragment BaseStats = Stats;
	Combat.BeginAttack(EASMassMonsterAttackState::Windup, 0.0, Config.DownedDuration);
	ASMassMonsterRevive::ApplyDamage(Manager, Walker, Health, Health.CurrentHealth, 0.0);
	TestTrue(TEXT("A first lethal hit downs the Walker and cancels its attack"), Revive.IsIncapacitated()
		&& Revive.State == EASMassMonsterReviveState::Downed && Combat.AttackState == EASMassMonsterAttackState::Ready);
	TestEqual(TEXT("Downed health"), Health.CurrentHealth, 1.0f);
	TestTrue(TEXT("Downed begins its timeline without starting death"), Health.bIncapacitated && !Health.bDeathTimerStarted
		&& Visual.State == EASMassMonsterVisualState::Downed);

	ASMassMonsterRevive::Update(Revive, Config, Visual, Stats, Health, Combat, Revive.StateEndTimeSeconds * 0.5);
	TestTrue(TEXT("The Walker cannot get up before the downed interval"), Revive.State == EASMassMonsterReviveState::Downed);
	const double Due = Revive.StateEndTimeSeconds;
	const double DownedStart = Visual.StartTimeSeconds;
	ASMassMonsterRevive::Update(Revive, Config, Visual, Stats, Health, Combat, Due, false);
	TestTrue(TEXT("An occupied get-up footprint keeps the original downed pose and health"),
		Revive.State == EASMassMonsterReviveState::Downed && Visual.State == EASMassMonsterVisualState::Downed
		&& Visual.StartTimeSeconds == DownedStart && Health.bIncapacitated && Health.CurrentHealth == 1.0f);
	ASMassMonsterRevive::Update(Revive, Config, Visual, Stats, Health, Combat, Due + Config.DownedDuration, true);
	TestTrue(TEXT("The Walker starts the getting-up state"), Revive.State == EASMassMonsterReviveState::GettingUp
		&& Visual.State == EASMassMonsterVisualState::GettingUp && Health.bIncapacitated);
	TestEqual(TEXT("Get-up playback rate"), Visual.PlayRate, Config.GetUpPlayRate);
	TestTrue(TEXT("Get-up end includes the playback-rate adjustment"), FMath::IsNearlyEqual(Revive.StateEndTimeSeconds,
		Visual.StartTimeSeconds + static_cast<double>(Config.GetUpDuration / Config.GetUpPlayRate)));

	ASMassMonsterRevive::Update(Revive, Config, Visual, Stats, Health, Combat, Revive.StateEndTimeSeconds);
	TestTrue(TEXT("Self-revival ends incapacitation and enters Enraged once"), Revive.bRevivedOnce && !Health.bIncapacitated
		&& Revive.State == EASMassMonsterReviveState::Enraged && Visual.State == EASMassMonsterVisualState::Enraged);
	TestEqual(TEXT("Enraged recovery health"), Health.CurrentHealth, Stats.MaxHealth * Config.EnragedHealthFraction);
	TestEqual(TEXT("Enraged move speed"), Stats.MoveSpeed, BaseStats.MoveSpeed * Config.EnragedMoveSpeedMultiplier);
	TestEqual(TEXT("Enraged attack power"), Stats.AttackPower, BaseStats.AttackPower * Config.EnragedAttackPowerMultiplier);
	TestEqual(TEXT("Enraged attack cooldown multiplier"), Combat.AttackCooldownMultiplier, Config.EnragedAttackCooldownMultiplier);

	ASMassMonsterRevive::ApplyDamage(Manager, Walker, Health, Health.CurrentHealth, Visual.StartTimeSeconds);
	TestTrue(TEXT("A lethal hit after self-revival is permanent"), Health.CurrentHealth == 0.0f
		&& Revive.State == EASMassMonsterReviveState::Dead && Visual.State == EASMassMonsterVisualState::Automatic);
	Fixture.Run(Fixture.CreateProcessor<UASMassMonsterDeathProcessor>());
	const auto& CorpseHealth = Manager.GetFragmentDataChecked<FASMassMonsterHealthFragment>(Walker);
	TestTrue(TEXT("Permanent death marks the original entity as a corpse"),
		Manager.DoesEntityHaveElement<FASMassMonsterDeadTag>(Walker) && CorpseHealth.bDeathTimerStarted);
	TestEqual(TEXT("Configured corpse lifetime"), CorpseHealth.DeathTimeRemaining, Config.CorpseDuration);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FASZombieWalkerExecutionTest,
	"ApocalypseSurvival.Mass.Zombie.WalkerExecution", ReviveTestFlags)

bool FASZombieWalkerExecutionTest::RunTest(const FString& Parameters)
{
	FReviveTestWorld Fixture(TEXT("ZombieWalkerExecutionTest"));
	FASMassMonsterReviveConfigFragment Config;
	Config.bCanSelfRevive = true;
	Config.GetUpDuration = Config.DownedDuration;
	FMassEntityManager& Manager = Fixture.GetManager();
	for (const bool bGettingUp : { false, true })
	{
		const FMassEntityHandle Walker = CreateMonster(Manager, FVector::ZeroVector, {}, &Config);
		auto& Health = Manager.GetFragmentDataChecked<FASMassMonsterHealthFragment>(Walker);
		auto& Revive = Manager.GetFragmentDataChecked<FASMassMonsterReviveFragment>(Walker);
		auto& Visual = Manager.GetFragmentDataChecked<FASMassMonsterVisualStateFragment>(Walker);
		auto& Stats = Manager.GetFragmentDataChecked<FASMassMonsterRuntimeStatsFragment>(Walker);
		auto& Combat = Manager.GetFragmentDataChecked<FASMassMonsterCombatFragment>(Walker);
		ASMassMonsterRevive::ApplyDamage(Manager, Walker, Health, Health.CurrentHealth, 0.0);
		if (bGettingUp)
		{
			ASMassMonsterRevive::Update(Revive, Config, Visual, Stats, Health, Combat, Revive.StateEndTimeSeconds);
		}
		TestTrue(TEXT("The Walker is still vulnerable throughout incapacitation"), Revive.IsIncapacitated());
		ASMassMonsterRevive::ApplyDamage(Manager, Walker, Health, Health.CurrentHealth * 0.5f, Visual.StartTimeSeconds);
		TestTrue(TEXT("A sublethal hit executes the incapacitated Walker"), Health.CurrentHealth == 0.0f
			&& Revive.State == EASMassMonsterReviveState::Dead && !Health.bIncapacitated);
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FASZombieDoctorReviveLimitsTest,
	"ApocalypseSurvival.Mass.Zombie.DoctorReviveLimits", ReviveTestFlags)

bool FASZombieDoctorReviveLimitsTest::RunTest(const FString& Parameters)
{
	FReviveTestWorld Fixture(TEXT("ZombieDoctorReviveLimitsTest"), true);
	AASGameState* GameState = Fixture.World->GetGameState<AASGameState>();
	AASGameMode* GameMode = Fixture.World->GetAuthGameMode<AASGameMode>();
	if (!TestNotNull(TEXT("Authoritative game state"), GameState) || !TestNotNull(TEXT("Authoritative game mode"), GameMode))
	{
		return false;
	}
	GameState->SetPhase(EGamePhase::Night, 0.0f);
	FASMassMonsterReviveSupportConfigFragment DoctorConfig;
	DoctorConfig.bCanRaiseWalkers = true;
	FASMassMonsterReviveConfigFragment WalkerConfig;
	WalkerConfig.bCanSelfRevive = true;
	WalkerConfig.GetUpDuration = DoctorConfig.WindupDuration;
	FMassEntityManager& Manager = Fixture.GetManager();
	const FMassEntityHandle Doctor = CreateDoctor(Manager, DoctorConfig);
	const FMassEntityHandle IneligibleCorpse = CreateMonster(Manager, FVector::ZeroVector, {}, nullptr, true);
	const FMassEntityHandle ExpiredWalker = CreateMonster(Manager, FVector::ZeroVector, {}, &WalkerConfig, true);
	Manager.GetFragmentDataChecked<FASMassMonsterHealthFragment>(ExpiredWalker).DeathTimeRemaining = 0.0f;
	const int32 EligibleCount = DoctorConfig.MaxCasts * DoctorConfig.MaxCorpsesPerCast + 1;
	TArray<FMassEntityHandle> Walkers;
	for (int32 Index = 0; Index < EligibleCount; ++Index)
	{
		const double Distance = DoctorConfig.SearchRadius * (Index + 1) / (EligibleCount + 1.0);
		Walkers.Add(CreateMonster(Manager, FVector(Distance, 0.0, 0.0), {}, &WalkerConfig, true));
	}
	GameMode->ReportWaveSpawned(Walkers.Num() + 3);
	const int32 OriginalSpawnCount = GameState->GetWaveSpawnedCount();
	auto& Processor = Fixture.CreateProcessor<UASMassMonsterReviveSupportProcessor>();
	auto& Support = Manager.GetFragmentDataChecked<FASMassMonsterReviveSupportFragment>(Doctor);
	const double Now = Fixture.World->GetTimeSeconds();
	for (int32 Cast = 0; Cast < DoctorConfig.MaxCasts; ++Cast)
	{
		Fixture.Run(Processor);
		if (!TestEqual(TEXT("A cast selects only the configured corpse limit"), Support.Targets.Num(), DoctorConfig.MaxCorpsesPerCast))
		{
			return false;
		}
		const TArray<FMassEntityHandle> Selected = Support.Targets;
		for (const FMassEntityHandle Target : Selected)
		{
			TestTrue(TEXT("Cast targets are existing eligible Walkers"), Walkers.Contains(Target)
				&& Manager.DoesEntityHaveElement<FASMassMonsterDeadTag>(Target));
		}
		Fixture.Run(Processor);
		TestEqual(TEXT("The windup does not count a pending revival as a spawn"), GameState->GetWaveSpawnedCount(),
			OriginalSpawnCount + Cast * DoctorConfig.MaxCorpsesPerCast);
		// Move the deadline to the current tick so this fixture does not simulate unrelated world gameplay.
		Support.CastEndTimeSeconds = Now;
		Fixture.Run(Processor);
		for (const FMassEntityHandle Target : Selected)
		{
			if (!TestTrue(TEXT("The same entity survives and drops its dead tag"), Manager.IsEntityValid(Target)
				&& !Manager.DoesEntityHaveElement<FASMassMonsterDeadTag>(Target)))
			{
				return false;
			}
			const auto& Revive = Manager.GetFragmentDataChecked<FASMassMonsterReviveFragment>(Target);
			TestTrue(TEXT("Doctor revives go directly into GettingUp and cannot self-revive again"),
				Revive.State == EASMassMonsterReviveState::GettingUp && Revive.bRaisedByOther && Revive.bRevivedOnce);
		}
		TestEqual(TEXT("Only successful revives increase wave spawns"), GameState->GetWaveSpawnedCount(),
			OriginalSpawnCount + (Cast + 1) * DoctorConfig.MaxCorpsesPerCast);
		Fixture.Run(Processor);
		TestTrue(TEXT("Cooldown blocks another immediate cast"), Support.Targets.IsEmpty());
		Support.ReadyTimeSeconds = Now;
	}
	Fixture.Run(Processor);
	TestEqual(TEXT("The per-Doctor cast limit is enforced"), Support.CastCount, DoctorConfig.MaxCasts);
	TestTrue(TEXT("No fourth cast starts even with another eligible corpse"), Support.Targets.IsEmpty()
		&& Manager.DoesEntityHaveElement<FASMassMonsterDeadTag>(Walkers.Last()));
	TestTrue(TEXT("The ineligible corpse and expired Walker remain dead"),
		Manager.DoesEntityHaveElement<FASMassMonsterDeadTag>(IneligibleCorpse)
		&& Manager.DoesEntityHaveElement<FASMassMonsterDeadTag>(ExpiredWalker));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FASZombieDoctorRaisesDogTest,
	"ApocalypseSurvival.Mass.Zombie.DoctorRaisesDog", ReviveTestFlags)

bool FASZombieDoctorRaisesDogTest::RunTest(const FString& Parameters)
{
	FReviveTestWorld Fixture(TEXT("ZombieDoctorRaisesDogTest"));
	FASMassMonsterReviveSupportConfigFragment DoctorConfig;
	DoctorConfig.bCanRaiseWalkers = true;
	FASMassMonsterReviveConfigFragment DogReviveConfig;
	DogReviveConfig.bCanBeRaisedByOther = true;
	DogReviveConfig.GetUpDuration = DoctorConfig.WindupDuration;

	FMassEntityManager& Manager = Fixture.GetManager();
	const FMassEntityHandle Doctor = CreateDoctor(Manager, DoctorConfig);
	const FMassEntityHandle DoctorCorpse = CreateDoctor(Manager, DoctorConfig);
	const FMassEntityHandle Dog = CreateMonster(Manager, FVector::ZeroVector, {}, &DogReviveConfig);
	const double Now = Fixture.World->GetTimeSeconds();
	auto& DeathProcessor = Fixture.CreateProcessor<UASMassMonsterDeathProcessor>();
	auto& SupportProcessor = Fixture.CreateProcessor<UASMassMonsterReviveSupportProcessor>();

	{
		auto& Health = Manager.GetFragmentDataChecked<FASMassMonsterHealthFragment>(Dog);
		ASMassMonsterRevive::ApplyDamage(Manager, Dog, Health, Health.CurrentHealth, Now);
		const auto& Revive = Manager.GetFragmentDataChecked<FASMassMonsterReviveFragment>(Dog);
		TestTrue(TEXT("A lethal hit kills the Dog without triggering self-revival"),
			Health.CurrentHealth == 0.0f && !Health.bIncapacitated && !Revive.bCanSelfRevive
			&& Revive.State == EASMassMonsterReviveState::Dead);
	}
	Manager.GetFragmentDataChecked<FASMassMonsterHealthFragment>(DoctorCorpse).CurrentHealth = 0.0f;
	Fixture.Run(DeathProcessor);
	TestTrue(TEXT("The Dog and Doctor are both corpses before the cast"),
		Manager.DoesEntityHaveElement<FASMassMonsterDeadTag>(Dog)
		&& Manager.DoesEntityHaveElement<FASMassMonsterDeadTag>(DoctorCorpse));

	Fixture.Run(SupportProcessor);
	auto& Support = Manager.GetFragmentDataChecked<FASMassMonsterReviveSupportFragment>(Doctor);
	if (!TestTrue(TEXT("The cast selects the Dog and excludes the Doctor corpse"),
		Support.Targets.Num() == 1 && Support.Targets[0] == Dog))
	{
		return false;
	}
	Support.CastEndTimeSeconds = Now;
	Fixture.Run(SupportProcessor);
	if (!TestTrue(TEXT("The original Dog entity is revived without its dead tag"),
		Manager.IsEntityValid(Dog) && !Manager.DoesEntityHaveElement<FASMassMonsterDeadTag>(Dog)))
	{
		return false;
	}
	TestTrue(TEXT("The Doctor corpse remains dead"), Manager.DoesEntityHaveElement<FASMassMonsterDeadTag>(DoctorCorpse));
	{
		auto& Health = Manager.GetFragmentDataChecked<FASMassMonsterHealthFragment>(Dog);
		auto& Revive = Manager.GetFragmentDataChecked<FASMassMonsterReviveFragment>(Dog);
		auto& Visual = Manager.GetFragmentDataChecked<FASMassMonsterVisualStateFragment>(Dog);
		auto& Stats = Manager.GetFragmentDataChecked<FASMassMonsterRuntimeStatsFragment>(Dog);
		auto& Combat = Manager.GetFragmentDataChecked<FASMassMonsterCombatFragment>(Dog);
		TestTrue(TEXT("The Doctor-raised Dog starts GettingUp at one health"), Health.CurrentHealth == 1.0f
			&& Revive.State == EASMassMonsterReviveState::GettingUp && Revive.bRaisedByOther && Revive.bRevivedOnce);
		ASMassMonsterRevive::Update(Revive, DogReviveConfig, Visual, Stats, Health, Combat, Revive.StateEndTimeSeconds);
		TestTrue(TEXT("The Dog completes GettingUp at full health in the normal state"),
			Health.CurrentHealth == Stats.MaxHealth && Revive.State == EASMassMonsterReviveState::Alive && !Health.bIncapacitated);
		ASMassMonsterRevive::ApplyDamage(Manager, Dog, Health, Health.CurrentHealth, Now);
	}
	Fixture.Run(DeathProcessor);
	Manager.GetFragmentDataChecked<FASMassMonsterReviveSupportFragment>(Doctor).ReadyTimeSeconds = Now;
	Fixture.Run(SupportProcessor);
	TestTrue(TEXT("Neither the Dog after its second death nor the Doctor can be raised"),
		Manager.GetFragmentDataChecked<FASMassMonsterReviveSupportFragment>(Doctor).Targets.IsEmpty()
		&& Manager.DoesEntityHaveElement<FASMassMonsterDeadTag>(Dog)
		&& Manager.DoesEntityHaveElement<FASMassMonsterDeadTag>(DoctorCorpse));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FASZombieRaisedWalkerDeathAccountingTest,
	"ApocalypseSurvival.Mass.Zombie.RaisedWalkerDeathAccounting", ReviveTestFlags)

bool FASZombieRaisedWalkerDeathAccountingTest::RunTest(const FString& Parameters)
{
	FReviveTestWorld Fixture(TEXT("ZombieRaisedWalkerDeathAccountingTest"), true);
	UWorld& World = *Fixture.World;
	AASGameState* GameState = World.GetGameState<AASGameState>();
	AASGameMode* GameMode = World.GetAuthGameMode<AASGameMode>();
	if (!TestNotNull(TEXT("Authoritative game state"), GameState) || !TestNotNull(TEXT("Authoritative game mode"), GameMode))
	{
		return false;
	}
	GameState->SetCurrentDay(1);
	GameState->SetPhase(EGamePhase::Night, 0.0f);
	APlayerController* Controller = World.SpawnActor<APlayerController>();
	APawn* Pawn = World.SpawnActor<APawn>();
	AASPlayerState* PlayerState = World.SpawnActor<AASPlayerState>();
	if (!TestNotNull(TEXT("Killer's controller"), Controller) || !TestNotNull(TEXT("Killer's pawn"), Pawn)
		|| !TestNotNull(TEXT("Killer's player state"), PlayerState))
	{
		return false;
	}
	Controller->PlayerState = PlayerState;
	Controller->Possess(Pawn);
	UASMonsterTargetableComponent* Targetable = NewObject<UASMonsterTargetableComponent>(Pawn);
	Targetable->RegisterComponent();
	UASMonsterTargetSubsystem* Targets = World.GetSubsystem<UASMonsterTargetSubsystem>();
	if (!TestNotNull(TEXT("Server target registry"), Targets))
	{
		return false;
	}
	const FASTargetHandle Killer = Targets->RegisterTarget(*Targetable);

	FASMassMonsterConfigFragment MonsterConfig;
	MonsterConfig.ExperienceReward = 1;
	UASProgressionData* ProgressionData = NewObject<UASProgressionData>(PlayerState);
	ProgressionData->ExpToNextLevel.Add(MonsterConfig.ExperienceReward * 10);
	UASCharacterDefinition* Definition = NewObject<UASCharacterDefinition>(PlayerState);
	Definition->ProgressionData = ProgressionData;
	PlayerState->SetCharacterDefinition(Definition);
	UASProgressionComponent* Progression = PlayerState->GetProgressionComponent();

	UDataTable* DropTable = NewObject<UDataTable>(&World);
	DropTable->RowStruct = FASMonsterDropGroupRow::StaticStruct();
	UASItemDefinition* DropItem = NewObject<UASItemDefinition>(DropTable);
	DropItem->ItemId = TEXT("ZombieReviveTestDrop");
	DropItem->ItemType = EASItemType::CraftingMaterial;
	FASMonsterDropGroupRow DropRow;
	DropRow.FixedItems.AddDefaulted_GetRef().ItemDefinition = DropItem;
	MonsterConfig.DropGroup.DataTable = DropTable;
	MonsterConfig.DropGroup.RowName = TEXT("ZombieReviveTestDrop");
	DropTable->AddRow(MonsterConfig.DropGroup.RowName, DropRow);

	FASMassMonsterReviveConfigFragment WalkerConfig;
	WalkerConfig.bCanSelfRevive = true;
	FASMassMonsterReviveSupportConfigFragment DoctorConfig;
	DoctorConfig.bCanRaiseWalkers = true;
	WalkerConfig.GetUpDuration = DoctorConfig.WindupDuration;
	FMassEntityManager& Manager = Fixture.GetManager();
	const FMassEntityHandle Walker = CreateMonster(Manager, FVector::ZeroVector, MonsterConfig, &WalkerConfig);
	const FMassEntityHandle Doctor = CreateDoctor(Manager, DoctorConfig);
	GameMode->ReportWaveSpawned(2);
	const int32 InitialDrops = CountDrops(World);
	const int32 InitialExperience = Progression->GetCurrentExp();
	auto& DeathProcessor = Fixture.CreateProcessor<UASMassMonsterDeathProcessor>();
	auto& DoctorProcessor = Fixture.CreateProcessor<UASMassMonsterReviveSupportProcessor>();
	const double Now = World.GetTimeSeconds();
	{
		auto& Health = Manager.GetFragmentDataChecked<FASMassMonsterHealthFragment>(Walker);
		Health.LastDamageInstigator = Killer;
		ASMassMonsterRevive::ApplyDamage(Manager, Walker, Health, Health.CurrentHealth, Now);
	}
	Fixture.Run(DeathProcessor);
	Fixture.FlushNextTickTimers();
	TestEqual(TEXT("Downed does not count as a wave kill"), GameState->GetWaveKilledCount(), 0);
	TestEqual(TEXT("Downed gives no drops"), CountDrops(World), InitialDrops);
	TestEqual(TEXT("Downed leaves experience unchanged"), Progression->GetCurrentExp(), InitialExperience);

	const FASMassMonsterRuntimeStatsFragment BaseStats = Manager.GetFragmentDataChecked<FASMassMonsterRuntimeStatsFragment>(Walker);
	{
		auto& Health = Manager.GetFragmentDataChecked<FASMassMonsterHealthFragment>(Walker);
		auto& Revive = Manager.GetFragmentDataChecked<FASMassMonsterReviveFragment>(Walker);
		auto& Stats = Manager.GetFragmentDataChecked<FASMassMonsterRuntimeStatsFragment>(Walker);
		auto& Combat = Manager.GetFragmentDataChecked<FASMassMonsterCombatFragment>(Walker);
		auto& Visual = Manager.GetFragmentDataChecked<FASMassMonsterVisualStateFragment>(Walker);
		ASMassMonsterRevive::Update(Revive, WalkerConfig, Visual, Stats, Health, Combat, Revive.StateEndTimeSeconds);
		ASMassMonsterRevive::Update(Revive, WalkerConfig, Visual, Stats, Health, Combat, Revive.StateEndTimeSeconds);
		TestTrue(TEXT("The Walker to be raised previously enraged"), Revive.State == EASMassMonsterReviveState::Enraged);
		ASMassMonsterRevive::ApplyDamage(Manager, Walker, Health, Health.CurrentHealth, Now);
	}
	Fixture.Run(DeathProcessor);
	Fixture.FlushNextTickTimers();
	const int32 FirstDeathDrops = CountDrops(World);
	const int32 FirstDeathExperience = Progression->GetCurrentExp();
	TestEqual(TEXT("First permanent death counts once"), GameState->GetWaveKilledCount(), 1);
	TestEqual(TEXT("Positive control: ordinary death creates the configured drop"), FirstDeathDrops, InitialDrops + 1);
	TestTrue(TEXT("Positive control: ordinary death awards experience"), FirstDeathExperience > InitialExperience);

	Fixture.Run(DoctorProcessor);
	Manager.GetFragmentDataChecked<FASMassMonsterReviveSupportFragment>(Doctor).CastEndTimeSeconds = Now;
	Fixture.Run(DoctorProcessor);
	TestEqual(TEXT("Doctor adds only its successful revival to wave spawns"), GameState->GetWaveSpawnedCount(), 3);
	{
		auto& Health = Manager.GetFragmentDataChecked<FASMassMonsterHealthFragment>(Walker);
		auto& Revive = Manager.GetFragmentDataChecked<FASMassMonsterReviveFragment>(Walker);
		auto& Stats = Manager.GetFragmentDataChecked<FASMassMonsterRuntimeStatsFragment>(Walker);
		auto& Combat = Manager.GetFragmentDataChecked<FASMassMonsterCombatFragment>(Walker);
		auto& Visual = Manager.GetFragmentDataChecked<FASMassMonsterVisualStateFragment>(Walker);
		ASMassMonsterRevive::Update(Revive, WalkerConfig, Visual, Stats, Health, Combat, Revive.StateEndTimeSeconds);
		TestTrue(TEXT("The Doctor-raised Walker returns at full health in the normal state"),
			Revive.State == EASMassMonsterReviveState::Alive && Health.CurrentHealth == Stats.MaxHealth);
		TestEqual(TEXT("Doctor-raised speed resets to the pre-enrage value"), Stats.MoveSpeed, BaseStats.MoveSpeed);
		TestEqual(TEXT("Doctor-raised attack power resets to the pre-enrage value"), Stats.AttackPower, BaseStats.AttackPower);
		TestEqual(TEXT("Doctor-raised attack cooldown resets to normal"), Combat.AttackCooldownMultiplier, 1.0f);
		Health.LastDamageInstigator = Killer;
		ASMassMonsterRevive::ApplyDamage(Manager, Walker, Health, Health.CurrentHealth, Now);
	}
	Fixture.Run(DeathProcessor);
	Fixture.FlushNextTickTimers();
	TestEqual(TEXT("A raised Walker still counts in the wave"), GameState->GetWaveKilledCount(), 2);
	TestEqual(TEXT("The raised Walker creates no extra drops"), CountDrops(World), FirstDeathDrops);
	TestEqual(TEXT("The raised Walker gives no extra experience"), Progression->GetCurrentExp(), FirstDeathExperience);
	TestTrue(TEXT("The Doctor still keeps the wave open"), GameState->GetCurrentPhase() == EGamePhase::Night);
	auto& Support = Manager.GetFragmentDataChecked<FASMassMonsterReviveSupportFragment>(Doctor);
	Support.ReadyTimeSeconds = Now;
	Fixture.Run(DoctorProcessor);
	TestTrue(TEXT("The same corpse cannot be raised by a Doctor twice"), Support.Targets.IsEmpty());

	Manager.GetFragmentDataChecked<FASMassMonsterHealthFragment>(Doctor).CurrentHealth = 0.0f;
	Fixture.Run(DeathProcessor);
	Fixture.FlushNextTickTimers();
	TestEqual(TEXT("The final kill balances successful spawns and kills"),
		GameState->GetWaveKilledCount(), GameState->GetWaveSpawnedCount());
	TestTrue(TEXT("The balanced wave ends the night early"), GameState->GetCurrentPhase() == EGamePhase::Day);
	return true;
}

#endif
