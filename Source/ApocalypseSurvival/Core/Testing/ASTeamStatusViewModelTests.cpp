#if WITH_DEV_AUTOMATION_TESTS

#include "Misc/AutomationTest.h"
#include "AbilitySystemComponent.h"
#include "Core/Framework/ASGameState.h"
#include "Core/Framework/ASPlayerState.h"
#include "Core/UI/ViewModels/ASTeamStatusViewModel.h"
#include "Engine/World.h"
#include "GameFramework/Pawn.h"
#include "GAS/ASAbilityTags.h"
#include "GAS/Attributes/ASHealthAttributeSet.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FASTeamStatusViewModelTest,
	"ApocalypseSurvival.UI.TeamStatus.RosterHealthAndLifecycle",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FASTeamStatusViewModelTest::RunTest(const FString& Parameters)
{
	UWorld* World = UWorld::CreateWorld(EWorldType::Game, false);
	if (!TestNotNull(TEXT("World"), World)) return false;
	AASGameState* State = World->SpawnActor<AASGameState>();
	AASPlayerState* Local = World->SpawnActor<AASPlayerState>();
	AASPlayerState* Remote = World->SpawnActor<AASPlayerState>();
	AASPlayerState* Spectator = World->SpawnActor<AASPlayerState>();
	if (!State || !Local || !Remote || !Spectator)
	{
		World->DestroyWorld(false);
		return false;
	}
	State->PlayerArray = { Local, Remote, Spectator };
	Remote->SetPlayerName(TEXT("테스트 팀원"));
	Spectator->SetIsOnlyASpectator(true);
	UASTeamStatusViewModel* Model = NewObject<UASTeamStatusViewModel>();
	Model->Refresh(State, Local);
	if (!TestEqual(TEXT("Exclude local player and spectator"), Model->GetMembers().Num(), 1))
	{
		World->DestroyWorld(false);
		return false;
	}
	UASTeamMemberViewModel* Member = Model->GetMembers()[0];
	TestEqual(TEXT("Name"), Member->GetPlayerNameText().ToString(), FString(TEXT("테스트 팀원")));
	TestEqual(TEXT("Wait for replicated attributes"), Member->GetStatusText().ToString(), FString(TEXT("준비 중")));
	APawn* Pawn = World->SpawnActor<APawn>();
	Pawn->SetPlayerState(Remote);
	UAbilitySystemComponent* ASC = Remote->GetAbilitySystemComponent();
	ASC->InitAbilityActorInfo(Remote, Pawn);
	ASC->AddAttributeSetSubobject(NewObject<UASHealthAttributeSet>(Remote));
	ASC->SetNumericAttributeBase(UASHealthAttributeSet::GetMaxHealthAttribute(), 200.0f);
	ASC->SetNumericAttributeBase(UASHealthAttributeSet::GetHealthAttribute(), 80.0f);
	Model->Refresh(State, Local);
	TestEqual(TEXT("Keep existing member model"), Model->GetMembers()[0].Get(), Member);
	TestEqual(TEXT("Health percent"), Member->GetHealthPercent(), 0.4f);
	TestEqual(TEXT("Health text"), Member->GetHealthText().ToString(), FString(TEXT("80 / 200")));
	TestEqual(TEXT("Alive"), Member->GetStatusText().ToString(), FString(TEXT("생존")));
	Pawn->SetPlayerState(nullptr);
	Model->Refresh(State, Local);
	TestEqual(TEXT("Distant teammate stays alive without a replicated pawn"), Member->GetStatusText().ToString(), FString(TEXT("생존")));
	TestEqual(TEXT("Distant teammate keeps health"), Member->GetHealthPercent(), 0.4f);
	ASC->AddLooseGameplayTag(ASGameplayTags::State_Downed);
	Model->Refresh(State, Local);
	TestEqual(TEXT("Downed"), Member->GetStatusText().ToString(), FString(TEXT("다운")));
	Remote->SetTeamBeingRevived(true);
	Model->Refresh(State, Local);
	TestEqual(TEXT("Reviving is visible without a replicated pawn"), Member->GetStatusText().ToString(), FString(TEXT("부활 중")));
	Remote->SetTeamBeingRevived(false);
	Model->Refresh(State, Local);
	TestEqual(TEXT("Cancelled revive returns to downed"), Member->GetStatusText().ToString(), FString(TEXT("다운")));
	ASC->AddLooseGameplayTag(ASGameplayTags::State_Dead);
	Pawn->SetPlayerState(nullptr);
	Model->Refresh(State, Local);
	TestEqual(TEXT("Death takes precedence and survives pawn removal"), Member->GetStatusText().ToString(), FString(TEXT("사망")));
	ASC->RemoveLooseGameplayTag(ASGameplayTags::State_Downed);
	ASC->RemoveLooseGameplayTag(ASGameplayTags::State_Dead);
	Pawn->SetPlayerState(Remote);
	Model->Refresh(State, Local);
	TestEqual(TEXT("Revived"), Member->GetStatusText().ToString(), FString(TEXT("생존")));
	Remote->SetIsInactive(true);
	Model->Refresh(State, Local);
	TestTrue(TEXT("Disconnected teammate removed"), Model->GetMembers().IsEmpty());
	Remote->SetIsInactive(false);
	Model->Refresh(State, Local);
	TestEqual(TEXT("Rejoined teammate appears"), Model->GetMembers().Num(), 1);
	State->PlayerArray.Remove(Remote);
	Model->Refresh(State, Local);
	TestTrue(TEXT("Solo roster hidden"), Model->GetMembers().IsEmpty());
	State->PlayerArray.Add(Remote);
	Model->Refresh(State, nullptr);
	TestTrue(TEXT("Do not display owner before local state arrives"), Model->GetMembers().IsEmpty());
	Model->Refresh(State, Local);
	Model->Refresh(nullptr, Local);
	TestTrue(TEXT("World transition clears roster"), Model->GetMembers().IsEmpty());
	World->DestroyWorld(false);
	return true;
}

#endif
