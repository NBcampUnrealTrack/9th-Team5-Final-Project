#if WITH_DEV_AUTOMATION_TESTS

#include "Core/Rewards/ASRunRewardSettings.h"
#include "Engine/World.h"
#include "GameFramework/Actor.h"
#include "Misc/AutomationTest.h"
#include "Misc/ScopeExit.h"
#include "Modules/Data/ASModuleSettings.h"
#include "Quests/ASQuestComponent.h"
#include "Quests/Data/ASQuestCatalog.h"
#include "Quests/Data/ASQuestDefinition.h"
#include "Quests/Data/ASQuestSettings.h"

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
		FRandomStream Random(725);
		TSet<FName> Seen;
		for (int32 Roll = 0; Roll < 16; ++Roll)
		{
			TArray<FASModuleInstanceData> Modules;
			FString Error;
			if (!Rewards->RollModules(0, Progress, PersonalUnlocked, Random, Modules, Error))
			{
				AddError(FString::Printf(TEXT("%s: %s"), Context, *Error));
				return;
			}
			TestEqual(TEXT("Score zero grants two modules"), Modules.Num(), 2);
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
		const EASModuleStat Stat = Rule.IsEnabled() ? Rule.Stat : Row.CoreStat;
		const bool bResource = Stat == EASModuleStat::MaxMana || Stat == EASModuleStat::MaxStamina
			|| Action == EASModuleAction::RestoreMana || Action == EASModuleAction::RestoreStamina
			|| Action == EASModuleAction::RegenerateMana || Action == EASModuleAction::RegenerateStamina
			|| Action == EASModuleAction::RestoreAllyMana || Action == EASModuleAction::RestoreAllyStamina
			|| Action == EASModuleAction::RegenerateAllyMana || Action == EASModuleAction::RegenerateAllyStamina
			|| Action == EASModuleAction::RefundMana || Action == EASModuleAction::RefundStamina;
		const bool bContinuous = Rule.Trigger == EASModuleTrigger::WhileCondition;
		const bool bPassive = !Rule.IsEnabled() || (bContinuous && Rule.Condition == EASModuleCondition::Always
			&& Rule.SecondaryCondition == EASModuleCondition::Always && !Rule.ScaleWithAllies && Rule.Warmup == 0.0f);
		const bool bRegenerates = (Action >= EASModuleAction::RegenerateHealth && Action <= EASModuleAction::RegenerateStamina)
			|| (Action >= EASModuleAction::RegenerateAllyHealth && Action <= EASModuleAction::RegenerateAllyStamina);
		const float PeakScale = bRegenerates ? (bContinuous ? 10.0f : Rule.Duration)
			: static_cast<float>(Rule.MaxStacks * (Rule.ScaleWithAllies ? 3 : 1));
		const float Cap = bResource ? (bPassive ? 0.10f : 0.20f) : (bPassive ? 0.035f : 0.08f);
		const float Peak = PeakScale * Row.CoreValue + Settings->MaxOptionRatio;
		TestTrue(FString::Printf(TEXT("%s is within its per-module budget (%.4f <= %.4f)"), *Id.ToString(), Peak, Cap),
			Peak <= Cap + UE_SMALL_NUMBER);
		TestTrue(FString::Printf(TEXT("%s uses ratio-based balance"), *Id.ToString()), Row.AbilitySet.IsNull()
			&& Row.ValueMode == (Stat == EASModuleStat::DamageReduction ? EASModuleValueMode::Flat : EASModuleValueMode::PercentOfBase));
	});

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

#endif
