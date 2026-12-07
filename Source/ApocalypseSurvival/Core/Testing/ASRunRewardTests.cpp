#if WITH_DEV_AUTOMATION_TESTS

#include "Core/Framework/ASGameState.h"
#include "Core/Framework/ASPlayerState.h"
#include "Core/Persistence/ASPlayerProfileStorage.h"
#include "Core/Rewards/ASRunResultComponent.h"
#include "Core/Rewards/ASRunRewardComponent.h"
#include "Core/Rewards/ASRunRewardSettings.h"
#include "Engine/World.h"
#include "GameFramework/Actor.h"
#include "GameFramework/PlayerController.h"
#include "Kismet/GameplayStatics.h"
#include "Misc/AutomationTest.h"
#include "Misc/ScopeExit.h"
#include "Modules/ASModuleOptionValues.h"
#include "Modules/Data/ASModuleSettings.h"
#include "Modules/Persistence/ASModuleSaveGame.h"
#include "Modules/UI/ASModulePresentation.h"
#include "Quests/ASQuestComponent.h"
#include "Quests/Data/ASQuestCatalog.h"
#include "Quests/Data/ASQuestDefinition.h"
#include "Quests/Data/ASQuestSettings.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FASRunRewardBracketsTest,
	"ApocalypseSurvival.RunRewards.ScoreBrackets",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FASRunRewardBracketsTest::RunTest(const FString& Parameters)
{
	auto* Settings = NewObject<UASRunRewardSettings>();
	TestEqual(TEXT("Normal monster score"), Settings->GetKillScore(EASMonsterRewardTier::Normal), 5);
	const int64 MinimumScores[] = {0, 600, 1400, 2400, 4200, 6800, 10300};
	for (int32 Count = 0; Count < UE_ARRAY_COUNT(MinimumScores); ++Count)
	{
		const int64 Score = MinimumScores[Count];
		TestEqual(FString::Printf(TEXT("Score %lld reaches its bracket"), Score), Settings->GetRewardCount(Score), Count);
		if (Count > 0)
			TestEqual(FString::Printf(TEXT("Score %lld stays in the previous bracket"), Score - 1),
				Settings->GetRewardCount(Score - 1), Count - 1);
	}
	TestEqual(TEXT("Score above the final bracket caps at six modules"), Settings->GetRewardCount(16000), 6);

	Settings->bUnlockedModulesOnly = true;
	FRandomStream Random(725);
	TArray<FASModuleInstanceData> Modules;
	FString Error;
	TestTrue(TEXT("A zero-module result succeeds with an empty reward pool"),
		Settings->RollModules(MinimumScores[1] - 1, nullptr, {}, Random, Modules, Error));
	TestTrue(TEXT("A zero-module result has no modules or reward error"), Modules.IsEmpty() && Error.IsEmpty());
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FASRunDefeatRewardTest,
	"ApocalypseSurvival.RunRewards.DefeatUsesHalfScore",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FASRunDefeatRewardTest::RunTest(const FString& Parameters)
{
	UWorld* World = UWorld::CreateWorld(EWorldType::Game, false);
	if (!TestNotNull(TEXT("World"), World)) return false;
	ON_SCOPE_EXIT { World->DestroyWorld(false); };

	auto* GameState = World->SpawnActor<AASGameState>();
	auto* Player = World->SpawnActor<APlayerController>();
	auto* PlayerState = World->SpawnActor<AASPlayerState>();
	if (!TestNotNull(TEXT("Game state"), GameState) || !TestNotNull(TEXT("Player controller"), Player)
		|| !TestNotNull(TEXT("Player state"), PlayerState)) return false;
	World->SetGameState(GameState);
	World->AddController(Player);
	Player->SetPlayerState(PlayerState);

	auto* Rewards = GameState->FindComponentByClass<UASRunRewardComponent>();
	const auto* Result = PlayerState->FindComponentByClass<UASRunResultComponent>();
	if (!TestNotNull(TEXT("Run reward component"), Rewards) || !TestNotNull(TEXT("Run result component"), Result)) return false;

	const auto* Settings = GetDefault<UASRunRewardSettings>();
	constexpr int32 BossKills = 5;
	const int64 TeamScore = static_cast<int64>(Settings->GetKillScore(EASMonsterRewardTier::Boss)) * BossKills;
	Rewards->StartRun();
	for (int32 Kill = 0; Kill < BossKills; ++Kill)
		UASRunRewardComponent::ReportMonsterDefeated(World, nullptr, true);
	Rewards->FinishRun(false);

	const FASRunResult Snapshot = Result->GetResult();
	TestTrue(TEXT("Defeat publishes a result"), Snapshot.RunId.IsValid());
	TestFalse(TEXT("Result is a defeat"), Snapshot.bVictory);
	TestEqual(TEXT("Result retains the full team score"), Snapshot.TeamScore, TeamScore);
	TestEqual(TEXT("Defeat rolls modules for the half-score bracket"), Snapshot.Modules.Num(), Settings->GetRewardCount(TeamScore / 2));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FASRunRewardStoryTierTest,
	"ApocalypseSurvival.RunRewards.PersonalStoryTiers",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FASRunRewardStoryTierTest::RunTest(const FString& Parameters)
{
	UDataTable* Table = NewObject<UDataTable>();
	Table->RowStruct = FASModuleBalanceRow::StaticStruct();
	TArray<FName> ModuleIds;
	for (int32 Tier = 1; Tier <= 4; ++Tier)
	{
		FASModuleBalanceRow Row;
		Row.CoreStat = EASModuleStat::AttackPower;
		Row.CoreValue = 0.05f;
		Row.ValueMode = EASModuleValueMode::PercentOfBase;
		Row.PerformanceTier = Tier;
		const FName Id(*FString::Printf(TEXT("StoryTierTest%d"), Tier));
		ModuleIds.Add(Id);
		Table->AddRow(Id, Row);
	}
	UASModuleSettings* ModuleSettings = GetMutableDefault<UASModuleSettings>();
	const TGuardValue<TSoftObjectPtr<UDataTable>> ModuleTable(ModuleSettings->ModuleBalanceTable, Table);
	const TGuardValue<TArray<float>> Weights(ModuleSettings->OptionCountWeights, {1.f, 0.f, 0.f, 0.f});
	UASRunRewardSettings* Rewards = NewObject<UASRunRewardSettings>();
	Rewards->bUnlockedModulesOnly = false;

	const UASQuestCatalog* Catalog = GetDefault<UASQuestSettings>()->Catalog.LoadSynchronous();
	if (!TestNotNull(TEXT("Main story quest catalog"), Catalog)) return false;

	UWorld* World = UWorld::CreateWorld(EWorldType::Game, false);
	ON_SCOPE_EXIT { World->DestroyWorld(false); };
	World->InitializeActorsForPlay(FURL());
	AActor* Owner = World->SpawnActor<AActor>();
	UASQuestComponent* Quests = NewObject<UASQuestComponent>(Owner);
	Quests->RegisterComponent();

	const auto CheckPool = [&](const TCHAR* Context, const UASQuestComponent* Progress, int32 MaxTier, const TArray<FName>& PersonalUnlocked)
	{
		constexpr int64 ScoreForTwoModules = 1400;
		FRandomStream Random(725);
		TSet<FName> Seen;
		for (int32 Roll = 0; Roll < 16; ++Roll)
		{
			TArray<FASModuleInstanceData> Modules;
			FString Error;
			if (!Rewards->RollModules(ScoreForTwoModules, Progress, PersonalUnlocked, Random, Modules, Error))
			{
				AddError(FString::Printf(TEXT("%s: %s"), Context, *Error));
				return;
			}
			TestEqual(TEXT("The two-module bracket grants two modules"), Modules.Num(), 2);
			for (const FASModuleInstanceData& Module : Modules) Seen.Add(Module.ModuleId);
		}
		TestEqual(Context, Seen.Num(), MaxTier);
		for (int32 Index = 0; Index < ModuleIds.Num(); ++Index)
		{
			TestEqual(FString::Printf(TEXT("%s, tier %d"), Context, Index + 1),
				Seen.Contains(ModuleIds[Index]), Index < MaxTier);
		}
	};

	CheckPool(TEXT("Profile not restored"), Quests, 1, {});
	CheckPool(TEXT("No quest component"), nullptr, 1, {});
	const int32 TiersBeforeReport[] = {1, 2, 2, 3, 4};
	const int32 TiersAfterReport[] = {2, 2, 3, 4, 4};
	FASQuestSaveData Save;
	for (int32 Chapter = 1; Chapter <= 5; ++Chapter)
	{
		const FName QuestId(*FString::Printf(TEXT("Main.Chapter%02d"), Chapter));
		const auto* Definition = Catalog->Quests.FindByPredicate([QuestId](const UASQuestDefinition* Quest)
		{
			return Quest && Quest->QuestId == QuestId;
		});
		if (!TestNotNull(FString::Printf(TEXT("Quest %s"), *QuestId.ToString()), Definition)) return false;

		FASQuestSaveRecord& Record = Save.Quests.AddDefaulted_GetRef();
		Record.QuestId = QuestId;
		Record.Status = EASQuestStatus::ReadyToTurnIn;
		for (const FASQuestObjectiveDefinition& Objective : (*Definition)->Objectives)
		{
			FASQuestObjectiveProgress& Saved = Record.Objectives.AddDefaulted_GetRef();
			Saved.ObjectiveId = Objective.ObjectiveId;
			Saved.CurrentCount = Objective.RequiredCount;
		}
		FString Error;
		if (!Quests->RestoreSaveData(Save, Error)) { AddError(Error); return false; }
		FASQuestProgress Progress;
		TestTrue(TEXT("The restored chapter is ready to report"),
			Quests->GetQuestProgress(QuestId, Progress) && Progress.Status == EASQuestStatus::ReadyToTurnIn);
		CheckPool(*FString::Printf(TEXT("Before reporting chapter %d"), Chapter), Quests, TiersBeforeReport[Chapter - 1], {});
		Record.Status = EASQuestStatus::RewardClaimed;
		if (!Quests->RestoreSaveData(Save, Error)) { AddError(Error); return false; }
		CheckPool(*FString::Printf(TEXT("After reporting chapter %d"), Chapter), Quests, TiersAfterReport[Chapter - 1], {});
	}

	Rewards->bUnlockedModulesOnly = true;
	CheckPool(TEXT("Owned-only rewards still observe the story gate"), nullptr, 1, {ModuleIds[0], ModuleIds[3]});
	CheckPool(TEXT("Owned-only rewards still observe the personal list"), Quests, 1, {ModuleIds[0]});
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FASModuleCatalogBalanceTest,
	"ApocalypseSurvival.RunRewards.ModuleCatalogBalance",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FASModuleCatalogBalanceTest::RunTest(const FString& Parameters)
{
	const UASModuleSettings* Settings = GetDefault<UASModuleSettings>();
	FString Error;
	if (!Settings->ValidateConfiguration(Error)) { AddError(Error); return false; }
	const UDataTable* Table = Settings->ModuleBalanceTable.LoadSynchronous();
	Table->ForeachRow<FASModuleBalanceRow>(TEXT("Module catalog balance"), [&](const FName& Id, const FASModuleBalanceRow& Row)
	{
		const FASModuleReaction& Rule = Row.Reaction;
		const EASModuleAction Action = Rule.Action;
		const auto IsLowResource = [](EASModuleCondition Condition)
		{
			return Condition == EASModuleCondition::LowHealth || Condition == EASModuleCondition::LowMana
				|| Condition == EASModuleCondition::LowStamina;
		};
		TestFalse(FString::Printf(TEXT("%s has no low-resource trigger"), *Id.ToString()),
			Rule.Trigger == EASModuleTrigger::LowHealth || Rule.Trigger == EASModuleTrigger::LowMana
			|| Rule.Trigger == EASModuleTrigger::LowStamina || IsLowResource(Rule.Condition) || IsLowResource(Rule.SecondaryCondition));
		const EASModuleStat Stat = Rule.IsEnabled() ? Rule.Stat : Row.CoreStat;
		const bool bContinuous = Rule.Trigger == EASModuleTrigger::WhileCondition;
		const bool bRegenerates = (Action >= EASModuleAction::RegenerateHealth && Action <= EASModuleAction::RegenerateStamina)
			|| (Action >= EASModuleAction::RegenerateAllyHealth && Action <= EASModuleAction::RegenerateAllyStamina);
		const float PeakScale = bRegenerates ? (bContinuous ? 10.0f : Rule.Duration)
			: static_cast<float>(Rule.MaxStacks * (Rule.ScaleWithAllies ? 3 : 1));
		const bool bFlatRatio = Stat == EASModuleStat::DamageReduction || Stat == EASModuleStat::BasicSkillCooldownReduction
			|| Stat == EASModuleStat::ReviveTimeReduction;
		const bool bReduction = bFlatRatio || Action == EASModuleAction::ReduceEnemyDamage
			|| Action == EASModuleAction::RefundMana || Action == EASModuleAction::RefundStamina;
		const float Cap = bReduction ? 1.0f / 11.0f : 0.10f;
		const float Peak = PeakScale * Row.CoreValue;
		TestTrue(FString::Printf(TEXT("%s is within its core effect budget (%.4f <= %.4f)"), *Id.ToString(), Peak, Cap),
			Peak <= Cap + UE_SMALL_NUMBER);
		TestTrue(FString::Printf(TEXT("%s uses ratio-based balance"), *Id.ToString()), Row.AbilitySet.IsNull()
			&& Row.ValueMode == (bFlatRatio ? EASModuleValueMode::Flat : EASModuleValueMode::PercentOfBase));
	});
	TestEqual(TEXT("Old follow-up armor resolves to disengagement armor"),
		Settings->ResolveModuleId(FName(TEXT("DamageTaken_Always_Guard"))), FName(TEXT("EmergencyRepair")));
	TestEqual(TEXT("Old dodge counter resolves to the new counter coil"),
		Settings->ResolveModuleId(FName(TEXT("Dodge_Always_Attack"))), FName(TEXT("LowHealth_Always_Attack")));

	FASModuleInstanceData Base;
	Base.InstanceId = FGuid::NewGuid();
	Base.ModuleId = FName(TEXT("OutputAmplifier"));
	FASModuleInstanceData Variant;
	Variant.InstanceId = FGuid::NewGuid();
	Variant.ModuleId = FName(TEXT("OutputAmplifier_Tier4"));
	const auto* BaseRow = Settings->FindModule(Base.ModuleId, Error);
	const auto* VariantRow = Settings->FindModule(Variant.ModuleId, Error);
	if (!TestNotNull(TEXT("Base output amplifier"), BaseRow) || !TestNotNull(TEXT("Tier 4 output amplifier"), VariantRow)) return false;
	TestTrue(TEXT("The tier 4 variant has a stronger effect"), VariantRow->CoreValue > BaseRow->CoreValue);
	TestTrue(TEXT("The tier 4 variant can be equipped by itself"), Settings->ResolveInstanceLoadout({Variant}, Error));
	TestFalse(TEXT("Two tiers of the same effect cannot be equipped together"), Settings->ResolveInstanceLoadout({Base, Variant}, Error));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FASModuleRandomOptionsTest,
	"ApocalypseSurvival.RunRewards.RandomModuleOptions",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FASModuleRandomOptionsTest::RunTest(const FString& Parameters)
{
	const UASModuleSettings* Settings = GetDefault<UASModuleSettings>();
	const FName ModuleId(TEXT("OutputAmplifier"));
	FString Error;
	TArray<FASResolvedModuleOption> Pool;
	if (!Settings->ResolveOptionPool(ModuleId, Pool, Error)) { AddError(Error); return false; }
	TestEqual(TEXT("The explicit option table contains only the six active types"),
		Settings->OptionBalanceTable.LoadSynchronous()->GetRowMap().Num(), 6);
	TestEqual(TEXT("The module can roll six option types"), Pool.Num(), 6);
	for (const FASResolvedModuleOption& Option : Pool)
	{
		const bool bCombat = Option.Data.Stat == EASModuleStat::AttackPower || Option.Data.Stat == EASModuleStat::DamageReduction;
		const float Minimum = bCombat ? 0.001f : 0.005f;
		const float Step = bCombat ? 0.0005f : 0.005f;
		FRandomStream Random(17);
		TArray<int32> Occurrences;
		Occurrences.SetNumZeroed(bCombat ? 14 : 4);
		constexpr int32 SampleCount = 20000;
		for (int32 Sample = 0; Sample < SampleCount; ++Sample)
		{
			const float Value = Option.Data.RollValue(Random);
			const int32 StepIndex = FMath::RoundToInt((Value - Minimum) / Step);
			if (!Occurrences.IsValidIndex(StepIndex) || !FMath::IsNearlyEqual(Value, Minimum + StepIndex * Step))
			{
				AddError(FString::Printf(TEXT("%s rolled an invalid step at %f."), *Option.OptionId.ToString(), Value));
				return false;
			}
			++Occurrences[StepIndex];
		}
		for (int32 Index = 0; Index < Occurrences.Num(); ++Index)
		{
			const float ExpectedChance = bCombat ? (Index < 9 ? 0.80f / 9.0f : 0.20f / 5.0f) : 0.25f;
			const float ActualChance = static_cast<float>(Occurrences[Index]) / SampleCount;
			TestTrue(FString::Printf(TEXT("%s step %d uses the authored probability"), *Option.OptionId.ToString(), Index),
				FMath::IsNearlyEqual(ActualChance, ExpectedChance, 0.01f));
		}
	}

	FASModuleOptionRoll LegacyRoll;
	LegacyRoll.OptionId = FName(TEXT("Starter_MaxMana"));
	LegacyRoll.Value = 5.0f;
	EASModuleStat LegacyStat = EASModuleStat::None;
	TestTrue(TEXT("Options saved with removed IDs still resolve"), Settings->ResolveOptionStat(LegacyRoll, LegacyStat, Error));
	TestEqual(TEXT("The old ID resolves to its original stat"), LegacyStat, EASModuleStat::MaxMana);

	FASModuleInstanceData SavedModule;
	SavedModule.InstanceId = FGuid::NewGuid();
	SavedModule.ModuleId = ModuleId;
	SavedModule.Options.Add(LegacyRoll);
	FASModuleOptionRoll& SavedAttack = SavedModule.Options.AddDefaulted_GetRef();
	SavedAttack.OptionId = FName(TEXT("Balanced_AttackPower"));
	SavedAttack.Stat = EASModuleStat::AttackPower;
	SavedAttack.Value = 0.00975f;
	SavedAttack.ValueMode = EASModuleValueMode::PercentOfBase;
	TArray<FASModuleEffectiveOption> SavedEffective;
	if (!Settings->ResolveInstanceLoadout({SavedModule}, Error)
		|| !ASModuleOptionValues::Resolve(SavedModule, *Settings, nullptr, SavedEffective, Error))
	{
		AddError(Error);
		return false;
	}
	if (!TestEqual(TEXT("All saved options are loaded"), SavedEffective.Num(), 2)) return false;
	TestEqual(TEXT("Existing attack rolls retain their saved value outside the new range"), SavedEffective[1].Ratio, SavedAttack.Value);

	SavedAttack.OptionId = FName(TEXT("RemovedAttackOption"));
	TestTrue(TEXT("A complete saved roll can equip after its table row is removed"), Settings->ResolveInstanceLoadout({SavedModule}, Error));
	const auto RemovedPresentation = ASModulePresentation::Build(SavedModule);
	SavedAttack.OptionId = FName(TEXT("Balanced_MoveSpeed"));
	const auto RepurposedPresentation = ASModulePresentation::Build(SavedModule);
	if (!TestEqual(TEXT("The missing-row tooltip shows both options"), RemovedPresentation.Options.Num(), 2)
		|| !TestEqual(TEXT("The repurposed-row tooltip shows both options"), RepurposedPresentation.Options.Num(), 2)) return false;
	TestTrue(TEXT("The missing option row uses the saved stat label"), RemovedPresentation.Options[1].ToString().StartsWith(
		NSLOCTEXT("Modules", "StatAttackPower", "공격력").ToString()));
	TestEqual(TEXT("A repurposed option ID cannot change the old label"),
		RepurposedPresentation.Options[1].ToString(), RemovedPresentation.Options[1].ToString());

	SavedAttack.OptionId = NAME_None;
	TestFalse(TEXT("Equipment rejects an incomplete saved option"), Settings->ResolveInstanceLoadout({SavedModule}, Error));
	TestFalse(TEXT("Effect and tooltip calculation reject the same incomplete option"),
		ASModuleOptionValues::Resolve(SavedModule, *Settings, nullptr, SavedEffective, Error));

	UASModuleSettings* EditedSettings = NewObject<UASModuleSettings>();
	UDataTable* EditedTable = NewObject<UDataTable>();
	EditedTable->RowStruct = FASModuleOptionBalanceRow::StaticStruct();
	EditedSettings->OptionBalanceTable = EditedTable;
	const FName CurrentManaId(TEXT("Balanced_MaxMana"));
	EditedSettings->OptionIdRedirects.Add(LegacyRoll.OptionId, CurrentManaId);
	FASModuleOptionBalanceRow InvalidDrop;
	InvalidDrop.Stat = EASModuleStat::MaxMana;
	InvalidDrop.UpperBandChance = 2.0f;
	EditedTable->AddRow(CurrentManaId, InvalidDrop);
	TestNull(TEXT("An invalid drop rule is rejected"), EditedSettings->FindOption(CurrentManaId, Error));
	TestTrue(TEXT("The old save can still read the stat from that row"), EditedSettings->ResolveOptionStat(LegacyRoll, LegacyStat, Error));
	TestEqual(TEXT("Drop rule validation cannot change a legacy stat"), LegacyStat, EASModuleStat::MaxMana);

	TSet<EASModuleStat> SeenStats;
	TSet<int32> SeenCounts;
	bool bSawRepeatedOption = false;
	for (int32 Seed = 0; Seed < 128; ++Seed)
	{
		const float Draw = FRandomStream(Seed).FRand();
		const int32 ExpectedCount = Draw < 0.70f ? 1 : Draw < 0.90f ? 2 : 3;
		FRandomStream Random(Seed);
		FASModuleInstanceData Instance;
		TArray<FASModuleEffectiveOption> Effective;
		if (!Settings->GenerateInstanceFromConfiguredWeights(ModuleId, Random, Instance, Error)
			|| !Settings->ResolveInstanceLoadout({Instance}, Error)
			|| !ASModuleOptionValues::Resolve(Instance, *Settings, nullptr, Effective, Error))
		{
			AddError(Error);
			return false;
		}
		TestEqual(TEXT("The count uses the 70/20/10 thresholds"), Effective.Num(), ExpectedCount);
		SeenCounts.Add(Effective.Num());
		TSet<EASModuleStat> InstanceStats;
		for (const FASModuleEffectiveOption& Option : Effective)
		{
			InstanceStats.Add(Option.Stat);
			SeenStats.Add(Option.Stat);
			TestEqual(TEXT("Each roll applies its full bonus"), Option.Ratio, Instance.Options[Option.RollIndex].Value);
		}
		bSawRepeatedOption |= InstanceStats.Num() < Effective.Num();
	}
	TestEqual(TEXT("All six option types can roll"), SeenStats.Num(), 6);
	TestEqual(TEXT("All three option counts can roll"), SeenCounts.Num(), 3);
	TestTrue(TEXT("The same option can roll twice on one equippable module"), bSawRepeatedOption);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FASModuleOptionMigrationTest,
	"ApocalypseSurvival.RunRewards.ModuleOptionMigration",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FASModuleOptionMigrationTest::RunTest(const FString& Parameters)
{
	const auto* Settings = GetDefault<UASModuleSettings>();
	const FString Slot = TEXT("ModuleOptionMigrationTest_") + FGuid::NewGuid().ToString(EGuidFormats::Digits);
	ON_SCOPE_EXIT { UGameplayStatics::DeleteGameInSlot(Slot, 0); };
	UASModuleSaveGame* Original = NewObject<UASModuleSaveGame>();
	FASModuleInstanceData& Module = Original->OwnedModules.AddDefaulted_GetRef();
	Module.ModuleId = FName(TEXT("OutputAmplifier"));
	Module.InstanceId = FGuid::NewGuid();
	Original->UnlockedModuleIds.Add(Module.ModuleId);
	Original->EquippedModuleInstanceIds.Add(Module.InstanceId);
	Original->QuestProgress.Quests.AddDefaulted_GetRef().QuestId = FName(TEXT("Main.Chapter01"));

	FASModuleOptionRoll& Attack = Module.Options.AddDefaulted_GetRef();
	Attack.OptionId = FName(TEXT("Balanced_AttackPower"));
	Attack.Stat = EASModuleStat::AttackPower;
	Attack.ValueMode = EASModuleValueMode::PercentOfBase;
	Attack.Value = 0.00975f;
	FASModuleOptionRoll& Stamina = Module.Options.AddDefaulted_GetRef();
	Stamina.OptionId = FName(TEXT("RemovedStaminaOption"));
	Stamina.Stat = EASModuleStat::MaxStamina;
	Stamina.ValueMode = EASModuleValueMode::PercentOfBase;
	Stamina.Value = 0.0074724f;
	FASModuleOptionRoll& Legacy = Module.Options.AddDefaulted_GetRef();
	Legacy.OptionId = FName(TEXT("Starter_MaxMana"));
	Legacy.Value = 5.0f;
	if (!TestTrue(TEXT("Write an unversioned profile fixture"), UGameplayStatics::SaveGameToSlot(Original, Slot, 0))) return false;

	FString Error;
	UASModuleSaveGame* Upgraded = nullptr;
	if (!ASPlayerProfileStorage::Load(Slot, Upgraded, Error)) { AddError(Error); return false; }
	if (!TestNotNull(TEXT("The upgraded profile loads"), Upgraded)
		|| !TestEqual(TEXT("The owned module remains"), Upgraded->OwnedModules.Num(), 1)
		|| !TestEqual(TEXT("Option count is preserved"), Upgraded->OwnedModules[0].Options.Num(), 3)) return false;
	const auto& Saved = Upgraded->OwnedModules[0];
	TestEqual(TEXT("The balance version is upgraded"), Upgraded->OptionBalanceVersion, Settings->OptionBalanceVersion);
	TestEqual(TEXT("Above-range attack is capped"), Saved.Options[0].Value, 0.0075f);
	TestEqual(TEXT("Off-step stamina snaps to the nearest allowed value"), Saved.Options[1].Value, 0.005f);
	TestEqual(TEXT("A removed ID resolves by saved stat"), Saved.Options[1].OptionId, FName(TEXT("Balanced_MaxStamina")));
	TestEqual(TEXT("A legacy flat option is converted before clamping"), Saved.Options[2].Value, 0.02f);
	TestEqual(TEXT("The old mana stat is preserved"), Saved.Options[2].Stat, EASModuleStat::MaxMana);
	TestEqual(TEXT("The old flat unit is modernized"), Saved.Options[2].ValueMode, EASModuleValueMode::PercentOfBase);
	TestEqual(TEXT("Both option types and the module GUID survive"), Saved.InstanceId, Module.InstanceId);
	TestTrue(TEXT("Unlocks, equipment and quests survive"), Upgraded->UnlockedModuleIds == Original->UnlockedModuleIds
		&& Upgraded->EquippedModuleInstanceIds == Original->EquippedModuleInstanceIds
		&& Upgraded->QuestProgress.IsEquivalentTo(Original->QuestProgress));

	TArray<uint8> CommittedBytes;
	if (!UGameplayStatics::LoadDataFromSlot(CommittedBytes, Slot, 0)) return false;
	UASModuleSaveGame* Reloaded = nullptr;
	if (!ASPlayerProfileStorage::Load(Slot, Reloaded, Error)) { AddError(Error); return false; }
	TArray<uint8> ReloadedBytes;
	TestTrue(TEXT("Reloading the upgraded slot preserves the same saved bytes"),
		UGameplayStatics::LoadDataFromSlot(ReloadedBytes, Slot, 0) && ReloadedBytes == CommittedBytes
		&& Reloaded && Reloaded->OptionBalanceVersion == Upgraded->OptionBalanceVersion && Reloaded->OwnedModules == Upgraded->OwnedModules);

	Module.Options[2].OptionId = NAME_None;
	if (!UGameplayStatics::SaveGameToSlot(Original, Slot, 0) || !UGameplayStatics::LoadDataFromSlot(CommittedBytes, Slot, 0)) return false;
	TestFalse(TEXT("An unresolvable old option aborts the upgrade"), ASPlayerProfileStorage::Load(Slot, Reloaded, Error));
	TestNull(TEXT("An unsuccessful upgrade does not return a partial profile"), Reloaded);
	TestTrue(TEXT("A failed upgrade preserves the original bytes"),
		UGameplayStatics::LoadDataFromSlot(ReloadedBytes, Slot, 0) && ReloadedBytes == CommittedBytes);
	return true;
}

#endif
