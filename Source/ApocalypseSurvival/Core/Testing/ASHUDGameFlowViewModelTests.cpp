#if WITH_DEV_AUTOMATION_TESTS

#include "Misc/AutomationTest.h"
#include "Core/UI/ViewModels/ASHUDViewModel.h"
#include "Core/Framework/ASGameState.h"
#include "Engine/World.h"
#include "TimerManager.h"
#include "Core/Framework/ASPlayerState.h"
#include "Core/UI/ViewModels/ASPlayerStatusViewModel.h"
#include "Core/UI/ViewModels/ASSkillBarViewModel.h"
#include "Core/UI/ViewModels/ASSkillSlotViewModel.h"
#include "Characters/Player/Data/ASCharacterDefinition.h"
#include "Engine/Texture2D.h"
#include "GAS/ASAbilitySystemComponent.h"
#include "GAS/ASAbilityTags.h"
#include "Core/Input/ASInputTags.h"
#include "Abilities/GameplayAbility.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FASHUDGameFlowViewModelTest,
	"ApocalypseSurvival.UI.HUDGameFlow.StateAndLifecycle",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FASHUDGameFlowViewModelTest::RunTest(const FString& Parameters)
{
	UWorld* World = UWorld::CreateWorld(EWorldType::Game, false);
	if (!TestNotNull(TEXT("World"), World)) return false;
	AASGameState* State = World->SpawnActor<AASGameState>();
	if (!TestNotNull(TEXT("Game state"), State))
	{
		World->DestroyWorld(false);
		return false;
	}
	World->SetGameState(State);
	uint64 TestFrame = GFrameCounter;
	const auto AdvanceTimers = [World, &TestFrame](float DeltaTime)
	{
		// TimerManager processes at most one tick per engine frame.
		TGuardValue<uint64> Frame(GFrameCounter, ++TestFrame);
		World->GetTimerManager().Tick(DeltaTime);
	};
	UASHUDViewModel* Model = NewObject<UASHUDViewModel>();
	Model->Initialize();
	TestNotNull(TEXT("Existing player status model retained"), Model->GetPlayerStatusViewModel());
	TestNotNull(TEXT("Existing skill bar model retained"), Model->GetSkillBarViewModel());
	int32 Changes = 0;
	const FDelegateHandle Handle = Model->AddFieldValueChangedDelegate(
		UASHUDViewModel::FFieldNotificationClassDescriptor::TimeText,
		INotifyFieldValueChanged::FFieldValueChangedDelegate::CreateLambda(
			[&Changes](UObject*, UE::FieldNotification::FFieldId) { ++Changes; }));
	State->SetCurrentDay(3);
	State->SetPhase(EGamePhase::Night, 75.0f);
	Model->InitializeGameFlow(World);
	TestEqual(TEXT("Day text"), Model->GetDayText().ToString(), FString(TEXT("3일차")));
	TestEqual(TEXT("Night text"), Model->GetPhaseText().ToString(), FString(TEXT("밤")));
	TestEqual(TEXT("Minute and second formatting"), Model->GetTimeText().ToString(), FString(TEXT("01:15")));
	Model->UpdateGameFlow(State);
	TestEqual(TEXT("Unchanged display does not notify"), Changes, 1);
	Model->InitializeGameFlow(World);
	State->SetCurrentDay(4);
	State->SetPhase(EGamePhase::Day, 9.1f);
	AdvanceTimers(0.3f);
	AdvanceTimers(0.3f);
	TestEqual(TEXT("Timer updates day"), Model->GetDayText().ToString(), FString(TEXT("4일차")));
	TestEqual(TEXT("Day phase text"), Model->GetPhaseText().ToString(), FString(TEXT("낮")));
	TestEqual(TEXT("Remaining seconds round up"), Model->GetTimeText().ToString(), FString(TEXT("00:10")));
	Model->DeinitializeGameFlow();
	State->SetCurrentDay(5);
	AdvanceTimers(0.5f);
	TestEqual(TEXT("Closed HUD stops polling"), Model->GetDayText().ToString(), FString(TEXT("4일차")));
	State->SetPhase(EGamePhase::Ready, 0.0f);
	Model->UpdateGameFlow(State);
	TestEqual(TEXT("No deadline shows zero"), Model->GetTimeText().ToString(), FString(TEXT("00:00")));
	TestEqual(TEXT("Ready phase text"), Model->GetPhaseText().ToString(), FString(TEXT("준비 중")));
	Model->UpdateGameFlow(nullptr);
	TestTrue(TEXT("Missing game state clears stale day"), Model->GetDayText().IsEmpty());
	TestTrue(TEXT("Missing game state clears stale time"), Model->GetTimeText().IsEmpty());
	Model->RemoveFieldValueChangedDelegate(UASHUDViewModel::FFieldNotificationClassDescriptor::TimeText, Handle);
	World->DestroyWorld(false);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FASHUDStatusBindingTest,
	"ApocalypseSurvival.UI.HUDGameFlow.PortraitAndSkillAvailability",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FASHUDStatusBindingTest::RunTest(const FString& Parameters)
{
	UWorld* World = UWorld::CreateWorld(EWorldType::Game, false);
	if (!TestNotNull(TEXT("World"), World)) return false;
	AASPlayerState* State = World->SpawnActor<AASPlayerState>();
	if (!TestNotNull(TEXT("Player state"), State))
	{
		World->DestroyWorld(false);
		return false;
	}
	UASPlayerStatusViewModel* Status = NewObject<UASPlayerStatusViewModel>();
	Status->InitializeFromActor(State);
	TestNull(TEXT("No character has no portrait"), Status->GetPortraitTexture());
	UASCharacterDefinition* Definition = NewObject<UASCharacterDefinition>();
	UTexture2D* Portrait = NewObject<UTexture2D>();
	Definition->Icon = Portrait;
	State->SetCharacterDefinition(Definition);
	TestEqual(TEXT("Late character definition supplies portrait"), Status->GetPortraitTexture(), Portrait);
	Status->Deinitialize();
	State->SetCharacterDefinition(Definition);
	TestNull(TEXT("Detached model does not receive portrait updates"), Status->GetPortraitTexture());
	Status->InitializeFromActor(State);
	TestEqual(TEXT("Reopened model restores portrait"), Status->GetPortraitTexture(), Portrait);
	State->SetCharacterDefinition(nullptr);
	TestNull(TEXT("Cleared selection clears old portrait"), Status->GetPortraitTexture());
	Status->Deinitialize();

	UAbilitySystemComponent* ASC = State->GetAbilitySystemComponent();
	ASC->InitAbilityActorInfo(State, State);
	FGameplayAbilitySpec Spec(UGameplayAbility::StaticClass(), 1);
	Spec.GetDynamicSpecSourceTags().AddTag(ASGameplayTags::InputTag_Skill_Q);
	ASC->GiveAbility(Spec);
	UASSkillBarViewModel* Skills = NewObject<UASSkillBarViewModel>();
	Skills->Initialize(ASC);
	TestTrue(TEXT("Granted skill is available"), Skills->GetQSlot()->GetIsEnabled());
	TestFalse(TEXT("Missing skill is unavailable"), Skills->GetWSlot()->GetIsEnabled());
	ASC->AddLooseGameplayTag(ASGameplayTags::State_ItemUseLocked);
	Skills->RefreshAvailability();
	TestFalse(TEXT("Item pickup locks skill display"), Skills->GetQSlot()->GetIsEnabled());
	ASC->RemoveLooseGameplayTag(ASGameplayTags::State_ItemUseLocked);
	Skills->RefreshAvailability();
	TestTrue(TEXT("Pickup completion restores skill display"), Skills->GetQSlot()->GetIsEnabled());
	ASC->AddLooseGameplayTag(ASGameplayTags::State_Downed);
	Skills->RefreshAvailability();
	TestFalse(TEXT("Downed player cannot use skill"), Skills->GetQSlot()->GetIsEnabled());
	ASC->RemoveLooseGameplayTag(ASGameplayTags::State_Downed);
	Skills->RefreshAvailability();
	TestTrue(TEXT("Recovered player can use skill"), Skills->GetQSlot()->GetIsEnabled());
	Skills->Deinitialize();
	Skills->RefreshAvailability();
	TestFalse(TEXT("Detached skill remains disabled"), Skills->GetQSlot()->GetIsEnabled());
	World->DestroyWorld(false);
	return true;
}

#endif
