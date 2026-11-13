#include "Core/UI/ASPrivateLobbyPanelWidget.h"
#include "Core/Framework/ASPrivateLobbyGameMode.h"
#include "Core/Framework/ASCharacterSelectSubsystem.h"
#include "Characters/Player/Data/ASCharacterRoster.h"
#include "Characters/Player/Data/ASCharacterDefinition.h"
#include "Characters/Player/ASPlayerCharacter.h"
#include "Components/Button.h"
#include "Components/TextBlock.h"
#include "Engine/GameInstance.h"
#include "Engine/World.h"
#include "InputCoreTypes.h"
#include "Core/Framework/ASLobbyPlayerController.h"
#include "Core/Framework/ASLobbyGameState.h"
#include "UObject/ConstructorHelpers.h"

UASPrivateLobbyPanelWidget::UASPrivateLobbyPanelWidget(const FObjectInitializer& Initializer) : Super(Initializer)
{
	static ConstructorHelpers::FObjectFinder<UASCharacterRoster> Asset(TEXT("/Game/ApocalypseSurvival/Data/Player/Characters/DA_CharacterRoster.DA_CharacterRoster"));
	if (Asset.Succeeded()) Roster = Asset.Object;
}

void UASPrivateLobbyPanelWidget::NativeConstruct()
{
	Super::NativeConstruct();
	SetIsFocusable(true);
	if (CloseButton) CloseButton->OnClicked.AddUniqueDynamic(this, &ThisClass::ClosePanel);
	if (NextButton) NextButton->OnClicked.AddUniqueDynamic(this, &ThisClass::NextCharacter);
	if (PreviousButton) PreviousButton->OnClicked.AddUniqueDynamic(this, &ThisClass::PreviousCharacter);
	if (ApplyButton) ApplyButton->OnClicked.AddUniqueDynamic(this, &ThisClass::ApplyCharacter);
	const AASPrivateLobbyGameMode* Mode = GetWorld()->GetAuthGameMode<AASPrivateLobbyGameMode>();
	if (Mode && Mode->GetCharacterRoster()) Roster = Mode->GetCharacterRoster();
	if (Roster)
	{
		const auto* Current = GetGameInstance()->GetSubsystem<UASCharacterSelectSubsystem>()->GetSelectedCharacter();
		SelectedIndex = Roster->Characters.IndexOfByKey(Current);
		if (SelectedIndex == INDEX_NONE) CycleCharacter(1);
	}
	RefreshCharacter();
}

void UASPrivateLobbyPanelWidget::ClosePanel() { RemoveFromParent(); }
void UASPrivateLobbyPanelWidget::NextCharacter() { CycleCharacter(1); }
void UASPrivateLobbyPanelWidget::PreviousCharacter() { CycleCharacter(-1); }

void UASPrivateLobbyPanelWidget::CycleCharacter(const int32 Direction)
{
	if (!Roster || Roster->Characters.IsEmpty()) return;
	const int32 Count = Roster->Characters.Num();
	for (int32 Step = 0; Step < Count; ++Step)
	{
		SelectedIndex = (SelectedIndex + Direction + Count) % Count;
		const auto* Character = Roster->GetCharacterAt(SelectedIndex);
		if (Character && Character->CharacterClass) break;
	}
	RefreshCharacter();
}

void UASPrivateLobbyPanelWidget::RefreshCharacter()
{
	const auto* Character = Roster ? Roster->GetCharacterAt(SelectedIndex) : nullptr;
	if (CharacterNameText) CharacterNameText->SetText(Character ? Character->DisplayName : FText::GetEmpty());
	if (ApplyButton) ApplyButton->SetIsEnabled(Character && Character->CharacterClass);
}

void UASPrivateLobbyPanelWidget::ApplyCharacter()
{
	auto* Mode = GetWorld()->GetAuthGameMode<AASPrivateLobbyGameMode>();
	if (!Mode)
	{
		const auto* State = GetWorld()->GetGameState<AASLobbyGameState>();
		if (!State || State->bGameStarting) return;
		if (auto* Player = GetOwningPlayer<AASLobbyPlayerController>())
		{
			Player->ServerChangePrivateCharacter(SelectedIndex);
			GetGameInstance()->GetSubsystem<UASCharacterSelectSubsystem>()->SetSelectedCharacter(Roster->GetCharacterAt(SelectedIndex));
			if (StatusText) StatusText->SetText(NSLOCTEXT("PrivateLobby", "CharacterRequested", "캐릭터 변경을 요청했습니다."));
		}
		return;
	}
	const bool bChanged = Mode && Mode->ChangeCharacter(GetOwningPlayer(), SelectedIndex);
	if (StatusText) StatusText->SetText(bChanged
		? NSLOCTEXT("PrivateLobby", "CharacterApplied", "캐릭터를 변경했습니다.")
		: NSLOCTEXT("PrivateLobby", "CharacterFailed", "캐릭터를 변경하지 못했습니다."));
}

FReply UASPrivateLobbyPanelWidget::NativeOnKeyDown(const FGeometry& Geometry, const FKeyEvent& Event)
{
	if (Event.GetKey() == EKeys::Escape) { ClosePanel(); return FReply::Handled(); }
	return Super::NativeOnKeyDown(Geometry, Event);
}
