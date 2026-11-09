#if WITH_DEV_AUTOMATION_TESTS

#include "Misc/AutomationTest.h"
#include "Core/Combat/ASCombatEvents.h"
#include "Core/Framework/ASPlayerState.h"
#include "Engine/Engine.h"
#include "Engine/World.h"
#include "GameFramework/PlayerController.h"
#include "GAS/ASAbilitySystemComponent.h"
#include "GAS/Attributes/ASCombatAttributeSet.h"
#include "GAS/Attributes/ASHealthAttributeSet.h"
#include "GAS/Attributes/ASPlayerAttributeSet.h"
#include "Modules/ASModuleComponent.h"
#include "Modules/Data/ASModuleSettings.h"
#include "Modules/GAS/ASModuleRecoveryAbilities.h"
#include "TimerManager.h"
#include "UObject/UnrealType.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FASModuleRecoveryTest,
	"ApocalypseSurvival.Modules.StarterCatalogueAndRecovery",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FASModuleRecoveryTest::RunTest(const FString& Parameters)
{
	const UASModuleSettings* Settings = GetDefault<UASModuleSettings>();
	FString Error;
	if (!TestTrue(TEXT("Catalogue is valid"), Settings->ValidateConfiguration(Error)))
	{
		AddError(Error);
		return false;
	}
	FRandomStream Random(37);
	for (const FName Id : { FName("OutputAmplifier"), FName("BioArmor"), FName("AetherCapacitor"),
		FName("AuxiliaryPower"), FName("MobilityAssist"), FName("CombatCycle"), FName("EmergencyRepair") })
	{
		for (int32 Index = 0; Index < 20; ++Index)
		{
			FASModuleInstanceData Rolled;
			if (!TestTrue(TEXT("Configured weighted reward succeeds"), Settings->GenerateInstanceFromConfiguredWeights(Id, Random, Rolled, Error)))
			{
				AddError(Error);
				return false;
			}
			TestTrue(TEXT("Starter reward has zero or one option"), Rolled.Options.Num() <= 1);
		}
	}

	UWorld* World = UWorld::CreateWorld(EWorldType::Game, false);
	GEngine->CreateNewWorldContext(EWorldType::Game).SetCurrentWorld(World);
	AASPlayerState* PlayerState = World->SpawnActor<AASPlayerState>();
	APlayerController* Controller = World->SpawnActor<APlayerController>();
	Controller->SetPlayerState(PlayerState);
	UASAbilitySystemComponent* ASC = PlayerState->GetASAbilitySystemComponent();
	ASC->InitAbilityActorInfo(PlayerState, PlayerState);
	ASC->AddAttributeSetSubobject(NewObject<UASHealthAttributeSet>(PlayerState));
	ASC->AddAttributeSetSubobject(NewObject<UASCombatAttributeSet>(PlayerState));
	ASC->AddAttributeSetSubobject(NewObject<UASPlayerAttributeSet>(PlayerState));
	const auto Health = UASHealthAttributeSet::GetHealthAttribute();
	const auto Mana = UASPlayerAttributeSet::GetManaAttribute();
	ASC->SetNumericAttributeBase(UASHealthAttributeSet::GetMaxHealthAttribute(), 100.0f);
	ASC->SetNumericAttributeBase(UASPlayerAttributeSet::GetMaxManaAttribute(), 100.0f);
	ASC->SetNumericAttributeBase(UASPlayerAttributeSet::GetMaxStaminaAttribute(), 100.0f);
	ASC->SetNumericAttributeBase(UASCombatAttributeSet::GetAttackPowerAttribute(), 10.0f);
	UASModuleComponent* Modules = PlayerState->GetModuleComponent();
	TArray<FASModuleInstanceData> Loadout;
	for (const FName Id : { FName("OutputAmplifier"), FName("CombatCycle"), FName("EmergencyRepair") })
	{
		FASModuleInstanceData Module;
		Settings->GenerateInstance(Id, 0, Random, Module, Error);
		Loadout.Add(Module);
	}
	TestTrue(TEXT("Loadout configured"), Modules->ConfigureLoadout(Loadout, Error));
	Modules->InitializeForAvatar();
	TestTrue(TEXT("Effects applied"), Modules->AreEffectsApplied());
	TestEqual(TEXT("Attack module applied"), ASC->GetNumericAttribute(UASCombatAttributeSet::GetAttackPowerAttribute()), 12.0f);
	const auto Advance = [World](float Seconds)
	{
		// World clamps large frame deltas; advance in normal frames to exercise real cooldown time.
		for (float Remaining = Seconds; Remaining > 0.0f; Remaining -= 0.1f)
		{
			++GFrameCounter;
			World->Tick(LEVELTICK_All, FMath::Min(0.1f, Remaining));
		}
	};
	ASC->SetNumericAttributeBase(Mana, 98.0f);
	ASCombatEvents::ReportEnemyKilled(Controller);
	TestEqual(TEXT("Kill restores mana up to maximum"), ASC->GetNumericAttribute(Mana), 100.0f);
	ASC->SetNumericAttributeBase(Mana, 50.0f);
	ASCombatEvents::ReportEnemyKilled(Controller);
	TestEqual(TEXT("Same-frame multi-kill is rate limited"), ASC->GetNumericAttribute(Mana), 50.0f);
	Advance(1.1f);
	ASCombatEvents::ReportEnemyKilled(Controller);
	TestEqual(TEXT("Recovery resumes after one second"), ASC->GetNumericAttribute(Mana), 53.0f);

	ASC->SetNumericAttributeBase(Health, 30.0f);
	Advance(6.0f);
	TestEqual(TEXT("Emergency repair recovers exactly 15% over five ticks"), ASC->GetNumericAttribute(Health), 45.0f);
	ASC->SetNumericAttributeBase(Health, 20.0f);
	Advance(6.0f);
	TestEqual(TEXT("Another threshold crossing respects cooldown"), ASC->GetNumericAttribute(Health), 20.0f);
	Advance(46.0f);
	ASC->SetNumericAttributeBase(Health, 25.0f);
	Advance(1.0f);
	TestEqual(TEXT("Staying below threshold does not retrigger"), ASC->GetNumericAttribute(Health), 25.0f);
	ASC->SetNumericAttributeBase(Health, 80.0f);
	ASC->SetNumericAttributeBase(Health, 30.0f);
	Advance(1.1f);
	TestEqual(TEXT("Fresh crossing after cooldown triggers recovery"), ASC->GetNumericAttribute(Health), 33.0f);
	ASC->SetNumericAttributeBase(Health, 0.0f);
	Advance(2.0f);
	TestEqual(TEXT("Repair never revives a dead player"), ASC->GetNumericAttribute(Health), 0.0f);
	int32 ReportedKills = 0;
	const float ManaBeforeDeadKill = ASC->GetNumericAttribute(Mana);
	const FDelegateHandle Observer = ASC->GenericGameplayEventCallbacks.FindOrAdd(ASCombatEvents::EnemyKilled)
		.AddLambda([&ReportedKills](const FGameplayEventData*) { ++ReportedKills; });
	ASCombatEvents::ReportEnemyKilled(Controller);
	TestEqual(TEXT("Common combat event reports the kill even when recovery is blocked"), ReportedKills, 1);
	TestEqual(TEXT("The module independently refuses recovery while dead"), ASC->GetNumericAttribute(Mana), ManaBeforeDeadKill);
	ASC->GenericGameplayEventCallbacks.FindChecked(ASCombatEvents::EnemyKilled).Remove(Observer);
	Modules->SuspendForAvatar(PlayerState);
	ASC->SetNumericAttributeBase(Health, 100.0f);
	ASC->SetNumericAttributeBase(Mana, 50.0f);
	ASCombatEvents::ReportEnemyKilled(Controller);
	TestEqual(TEXT("Suspension removes the kill delegate"), ASC->GetNumericAttribute(Mana), 50.0f);
	Modules->InitializeForAvatar();
	ASCombatEvents::ReportEnemyKilled(Controller);
	ASC->SetNumericAttributeBase(Mana, 50.0f);
	Advance(1.1f);
	ASCombatEvents::ReportEnemyKilled(Controller);
	TestEqual(TEXT("Respawn rebinds once without duplicate recovery"), ASC->GetNumericAttribute(Mana), 53.0f);
	ASC->SetNumericAttributeBase(Health, 30.0f);
	Modules->ResetForNextRun();
	Advance(3.0f);
	TestEqual(TEXT("Removing module stops pending repair timer"), ASC->GetNumericAttribute(Health), 30.0f);
	TestEqual(TEXT("Removing module restores attack power"), ASC->GetNumericAttribute(UASCombatAttributeSet::GetAttackPowerAttribute()), 10.0f);
	ASCombatEvents::ReportEnemyKilled(Controller);
	TestEqual(TEXT("Removing module stops mana recovery"), ASC->GetNumericAttribute(Mana), 53.0f);

	// Exercise designer overrides on the same instances used by the module loadout.
	ASC->SetNumericAttributeBase(Health, 100.0f);
	TestTrue(TEXT("Loadout can be configured for the next run"), Modules->ConfigureLoadout(Loadout, Error));
	Modules->InitializeForAvatar();
	UASModuleCombatCycleAbility* Cycle = nullptr;
	UASModuleEmergencyRepairAbility* Repair = nullptr;
	for (FGameplayAbilitySpec& Spec : ASC->GetActivatableAbilities())
	{
		if (auto* Instance = Cast<UASModuleCombatCycleAbility>(Spec.GetPrimaryInstance())) Cycle = Instance;
		if (auto* Instance = Cast<UASModuleEmergencyRepairAbility>(Spec.GetPrimaryInstance())) Repair = Instance;
	}
	if (TestNotNull(TEXT("Cycle instance"), Cycle) && TestNotNull(TEXT("Repair instance"), Repair))
	{
		const auto SetFloat = [](UObject* Object, FName Name, float Value)
		{
			FFloatProperty* Property = FindFProperty<FFloatProperty>(Object->GetClass(), Name);
			check(Property);
			Property->SetPropertyValue_InContainer(Object, Value);
		};
		SetFloat(Cycle, TEXT("RecoveryInterval"), 2.0f);
		SetFloat(Repair, TEXT("TriggerHealthRatio"), 0.5f);
		SetFloat(Repair, TEXT("RecoveryDuration"), 2.0f);
		SetFloat(Repair, TEXT("Cooldown"), 3.0f);
		FIntProperty* TickCountProperty = FindFProperty<FIntProperty>(Repair->GetClass(), TEXT("RecoveryTickCount"));
		check(TickCountProperty);
		TickCountProperty->SetPropertyValue_InContainer(Repair, 4);
		ASC->SetNumericAttributeBase(Mana, 50.0f);
		ASCombatEvents::ReportEnemyKilled(Controller);
		Advance(1.1f);
		ASCombatEvents::ReportEnemyKilled(Controller);
		TestEqual(TEXT("Edited cycle interval blocks recovery before two seconds"), ASC->GetNumericAttribute(Mana), 53.0f);
		Advance(1.0f);
		ASCombatEvents::ReportEnemyKilled(Controller);
		TestEqual(TEXT("Edited cycle interval permits recovery after two seconds"), ASC->GetNumericAttribute(Mana), 56.0f);
		ASC->SetNumericAttributeBase(Health, 50.0f);
		Advance(0.6f);
		TestEqual(TEXT("Edited threshold and tick count restore 3.75 health per tick"), ASC->GetNumericAttribute(Health), 53.75f);
		Advance(1.6f);
		TestEqual(TEXT("Edited duration restores the full amount in two seconds"), ASC->GetNumericAttribute(Health), 65.0f);
		ASC->SetNumericAttributeBase(Health, 100.0f);
		ASC->SetNumericAttributeBase(Health, 50.0f);
		Advance(0.6f);
		TestEqual(TEXT("Edited repair cooldown still blocks early triggers"), ASC->GetNumericAttribute(Health), 50.0f);
		Advance(0.5f);
		ASC->SetNumericAttributeBase(Health, 100.0f);
		ASC->SetNumericAttributeBase(Health, 50.0f);
		Advance(2.2f);
		TestEqual(TEXT("Edited repair cooldown permits a new trigger after three seconds"), ASC->GetNumericAttribute(Health), 65.0f);
	}
	Modules->ResetForNextRun();
	GEngine->DestroyWorldContext(World);
	World->DestroyWorld(false);
	return true;
}

#endif
