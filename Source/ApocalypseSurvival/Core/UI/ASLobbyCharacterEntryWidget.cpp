#include "Core/UI/ASLobbyCharacterEntryWidget.h"
#include "Characters/Player/Data/ASCharacterDefinition.h"
#include "Components/Button.h"
#include "Components/Border.h"
#include "Components/TextBlock.h"

void UASLobbyCharacterEntryWidget::NativeConstruct()
{
	Super::NativeConstruct();
	SelectButton->OnClicked.AddUniqueDynamic(this, &ThisClass::Choose);
}

void UASLobbyCharacterEntryWidget::SetCharacter(const UASCharacterDefinition* Character, const int32 Index)
{
	CharacterIndex = Index;
	NameText->SetText(Character->DisplayName);
	RoleText->SetText(Character->CombatStyle.IsEmpty() ? Character->Role : Character->CombatStyle);
}

void UASLobbyCharacterEntryWidget::UpdateSelection(const bool bSelected, const bool bEquipped)
{
	SelectionMarker->SetRenderOpacity(bSelected ? 1.f : 0.f);
	EquippedText->SetVisibility(bEquipped ? ESlateVisibility::HitTestInvisible : ESlateVisibility::Collapsed);
}

void UASLobbyCharacterEntryWidget::Choose() { OnChosen.Broadcast(CharacterIndex); }
