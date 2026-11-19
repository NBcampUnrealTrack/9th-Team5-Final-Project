#include "Core/UI/ASPrivateLobbyPanelWidget.h"
#include "Core/Settings/ASFrontendSettings.h"
#include "Core/Settings/ASLocalSettingsSubsystem.h"
#include "Engine/LocalPlayer.h"
#include "GameFramework/WorldSettings.h"
#include "Core/UI/ASLobbyCharacterEntryWidget.h"
#include "Core/Framework/ASPrivateLobbyGameMode.h"
#include "Core/Framework/ASCharacterSelectSubsystem.h"
#include "Characters/Player/Data/ASCharacterRoster.h"
#include "Characters/Player/Data/ASCharacterDefinition.h"
#include "Characters/Player/ASPlayerCharacter.h"
#include "Components/Button.h"
#include "Components/TextBlock.h"
#include "Components/VerticalBox.h"
#include "Components/VerticalBoxSlot.h"
#include "Engine/GameInstance.h"
#include "Engine/World.h"
#include "InputCoreTypes.h"
#include "Core/Framework/ASLobbyPlayerController.h"
#include "Core/Framework/ASLobbyGameState.h"
#include "UObject/ConstructorHelpers.h"
#include "GAS/ASAbilitySet.h"
#include "Skills/ASSkillAbility.h"
#include "Skills/Data/ASSkillData.h"
#include "Core/Input/ASInputTags.h"

UASPrivateLobbyPanelWidget::UASPrivateLobbyPanelWidget(const FObjectInitializer& Initializer) : Super(Initializer)
{
	CharacterEntryClass = FSoftObjectPath(TEXT("/Game/ApocalypseSurvival/Core/UI/PrivateLobby/WBP_LobbyCharacterEntry.WBP_LobbyCharacterEntry_C"));
}

void UASPrivateLobbyPanelWidget::NativeConstruct()
{
	Super::NativeConstruct();
	SetIsFocusable(true);
	if (CloseButton) CloseButton->OnClicked.AddUniqueDynamic(this, &ThisClass::ClosePanel);
	if (NextButton) NextButton->OnClicked.AddUniqueDynamic(this, &ThisClass::NextCharacter);
	if (PreviousButton) PreviousButton->OnClicked.AddUniqueDynamic(this, &ThisClass::PreviousCharacter);
	if (ApplyButton) ApplyButton->OnClicked.AddUniqueDynamic(this, &ThisClass::ApplyCharacter);
	if (auto* Player = GetOwningPlayer<AASLobbyPlayerController>())
		Player->OnPrivateCharacterApplied.AddUObject(this, &ThisClass::HandleCharacterApplied);
	if (const auto* Local = GetOwningLocalPlayer())
		Local->GetSubsystem<UASLocalSettingsSubsystem>()->OnKeyMappingsChanged.AddUObject(this, &ThisClass::RefreshCharacter);
	const AASPrivateLobbyGameMode* Mode = GetWorld()->GetAuthGameMode<AASPrivateLobbyGameMode>();
	if (!Mode && GetWorld()->GetWorldSettings()->DefaultGameMode)
		Mode = Cast<AASPrivateLobbyGameMode>(GetWorld()->GetWorldSettings()->DefaultGameMode->GetDefaultObject());
	Roster = GetDefault<UASFrontendSettings>()->CharacterRoster.LoadSynchronous();
	if (Mode && Mode->GetCharacterRoster()) Roster = Mode->GetCharacterRoster();
	if (Roster)
	{
		const auto* Current = GetGameInstance()->GetSubsystem<UASCharacterSelectSubsystem>()->GetSelectedCharacter();
		SelectedIndex = Roster->Characters.IndexOfByKey(Current);
		if (SelectedIndex == INDEX_NONE) CycleCharacter(1);
	}
	BuildCharacterList();
	RefreshCharacter();
}

void UASPrivateLobbyPanelWidget::NativeDestruct()
{
	if (auto* Player = GetOwningPlayer<AASLobbyPlayerController>()) Player->OnPrivateCharacterApplied.RemoveAll(this);
	if (const auto* Local = GetOwningLocalPlayer()) Local->GetSubsystem<UASLocalSettingsSubsystem>()->OnKeyMappingsChanged.RemoveAll(this);
	Super::NativeDestruct();
}

void UASPrivateLobbyPanelWidget::BuildCharacterList()
{
	if (!CharacterList || !Roster) return;
	CharacterList->ClearChildren(); Entries.Reset(); EntryIndices.Reset();
	const auto Class = CharacterEntryClass.LoadSynchronous();
	if (!Class) return;
	for (int32 Index = 0; Index < Roster->Characters.Num(); ++Index)
	{
		const auto* Character = Roster->GetCharacterAt(Index);
		if (!Character || !Character->CharacterClass) continue;
		auto* Entry = CreateWidget<UASLobbyCharacterEntryWidget>(GetOwningPlayer(), Class);
		CharacterList->AddChildToVerticalBox(Entry)->SetPadding(CharacterEntryPadding);
		Entry->SetCharacter(Character, Index);
		Entry->OnChosen.AddUObject(this, &ThisClass::SelectCharacter);
		Entries.Add(Entry);
		EntryIndices.Add(Index);
	}
}

void UASPrivateLobbyPanelWidget::SelectCharacter(const int32 Index)
{
	const auto* Player = GetOwningPlayer<AASLobbyPlayerController>();
	const auto* Character = Roster ? Roster->GetCharacterAt(Index) : nullptr;
	if ((Player && Player->IsPrivateCharacterChangePending()) || !Character || !Character->CharacterClass) return;
	SelectedIndex = Index;
	if (StatusText) StatusText->SetText(FText::GetEmpty());
	RefreshCharacter();
}

void UASPrivateLobbyPanelWidget::ClosePanel() { RemoveFromParent(); }
void UASPrivateLobbyPanelWidget::NextCharacter() { CycleCharacter(1); }
void UASPrivateLobbyPanelWidget::PreviousCharacter() { CycleCharacter(-1); }

void UASPrivateLobbyPanelWidget::CycleCharacter(const int32 Direction)
{
	const auto* Player = GetOwningPlayer<AASLobbyPlayerController>();
	if ((Player && Player->IsPrivateCharacterChangePending()) || !Roster || Roster->Characters.IsEmpty()) return;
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
	const auto* Player = GetOwningPlayer<AASLobbyPlayerController>();
	const bool bApplying = Player && Player->IsPrivateCharacterChangePending();
	if (bApplying && StatusText) StatusText->SetText(NSLOCTEXT("PrivateLobby", "CharacterRequested", "적용 중…"));
	const auto* Character = Roster ? Roster->GetCharacterAt(SelectedIndex) : nullptr;
	const auto* Current = GetGameInstance()->GetSubsystem<UASCharacterSelectSubsystem>()->GetSelectedCharacter();
	if (CharacterNameText) CharacterNameText->SetText(Character ? Character->DisplayName : FText::GetEmpty());
	if (CurrentCharacterText) CurrentCharacterText->SetText(Current
		? FText::Format(NSLOCTEXT("PrivateLobby", "CurrentCharacter", "사용 중  {0}"), Current->DisplayName) : FText::GetEmpty());
	if (CharacterTitleText) CharacterTitleText->SetText(Character ? Character->Title : FText::GetEmpty());
	TArray<FString> Metadata;
	if (Character) for (const FText& Value : {Character->Role, Character->CombatStyle, Character->RepresentativeWeapons})
		if (!Value.IsEmpty()) Metadata.Add(Value.ToString());
	if (CharacterMetaText) CharacterMetaText->SetText(FText::FromString(FString::Join(Metadata, TEXT("  /  "))));
	if (DescriptionText)
	{
		DescriptionText->SetText(Character ? Character->Description : FText::GetEmpty());
		DescriptionText->SetVisibility(Character && !Character->Description.IsEmpty() ? ESlateVisibility::HitTestInvisible : ESlateVisibility::Collapsed);
	}
	if (AbilityNameText) AbilityNameText->SetText(Character ? Character->AbilityName : FText::GetEmpty());
	FString Skills;
	const auto* InputPlayer = GetOwningPlayer<AASPlayerController>();
	const auto KeyLabel = [InputPlayer](FGameplayTag Tag, const FText& LegacyLabel)
	{
		if (!Tag.IsValid() || !InputPlayer) return LegacyLabel.ToString();
		const FKey Key = InputPlayer->GetAbilityInputKey(Tag);
		return Key.IsValid() ? Key.GetDisplayName().ToString() : NSLOCTEXT("MenuInput", "Unbound", "미지정").ToString();
	};
	if (Character) for (const auto& Skill : Character->SkillDisplays)
	{
		if (!Skills.IsEmpty()) Skills += TEXT("\n\n");
		// Old entries store Q/W/E/R as text. Resolve registered tags without changing existing assets.
		const FGameplayTag Tag = Skill.InputTag.IsValid() ? Skill.InputTag
			: FGameplayTag::RequestGameplayTag(FName(*(TEXT("InputTag.Skill.") + Skill.Key.ToString())), false);
		const FString Key = KeyLabel(Tag, Skill.Key);
		Skills += Key.IsEmpty() ? Skill.Name.ToString() : Key + TEXT("  ·  ") + Skill.Name.ToString();
		if (!Skill.Description.IsEmpty()) Skills += TEXT("\n") + Skill.Description.ToString();
	}
	if (Character && Skills.IsEmpty() && Character->CharacterAbilitySet)
		for (const auto& Entry : Character->CharacterAbilitySet->GetGrantedAbilities())
		{
			const auto* Ability = Entry.Ability ? Cast<UASSkillAbility>(Entry.Ability->GetDefaultObject()) : nullptr;
			const auto* Data = Ability ? Ability->GetSkillData() : nullptr;
			if (!Data || Data->DisplayName.IsEmpty()) continue;
			const FString Key = KeyLabel(Entry.InputTag, FText::GetEmpty());
			if (!Skills.IsEmpty()) Skills += TEXT("\n\n");
			Skills += Key.IsEmpty() ? Data->DisplayName.ToString() : Key + TEXT("  ·  ") + Data->DisplayName.ToString();
			if (!Data->Description.IsEmpty()) Skills += TEXT("\n") + Data->Description.ToString();
		}
	if (SkillDetailsText) SkillDetailsText->SetText(FText::FromString(Skills));
	if (ApplyButton) ApplyButton->SetIsEnabled(!bApplying && Character && Character->CharacterClass && Character != Current);
	if (ApplyLabel) ApplyLabel->SetText(Character == Current ? NSLOCTEXT("PrivateLobby", "InUse", "사용 중")
		: FText::Format(NSLOCTEXT("PrivateLobby", "ApplyShortcut", "[{0}] 선택 적용"), ApplyCharacterKey.GetDisplayName()));
	for (int32 EntryIndex = 0; EntryIndex < Entries.Num(); ++EntryIndex)
	{
		const int32 Index = EntryIndices[EntryIndex];
		Entries[EntryIndex]->UpdateSelection(Index == SelectedIndex, Roster->GetCharacterAt(Index) == Current);
	}
}

void UASPrivateLobbyPanelWidget::ApplyCharacter()
{
	auto* Player = GetOwningPlayer<AASLobbyPlayerController>();
	const auto* State = GetWorld()->GetGameState<AASLobbyGameState>();
	if (!Player || !State || State->bGameStarting || Player->IsPrivateCharacterChangePending()) return;
	const auto* Character = Roster ? Roster->GetCharacterAt(SelectedIndex) : nullptr;
	const auto* Current = GetGameInstance()->GetSubsystem<UASCharacterSelectSubsystem>()->GetSelectedCharacter();
	if (!Character || !Character->CharacterClass || Character == Current) return;
	Player->RequestPrivateCharacterChange(SelectedIndex);
	// A listen host can receive the result and close the panel before the request returns.
	if (IsInViewport()) RefreshCharacter();
}

void UASPrivateLobbyPanelWidget::HandleCharacterApplied(const int32 Index, const bool bSuccess)
{
	if (bSuccess)
	{
		ClosePanel();
		return;
	}
	if (StatusText) StatusText->SetText(NSLOCTEXT("PrivateLobby", "CharacterFailed", "지금은 캐릭터를 변경할 수 없습니다."));
	RefreshCharacter();
}

FReply UASPrivateLobbyPanelWidget::NativeOnPreviewKeyDown(const FGeometry& Geometry, const FKeyEvent& Event)
{
	// Preview also receives the shortcut when a character entry or button has focus.
	if (Event.GetKey() == ApplyCharacterKey && !Event.IsControlDown() && !Event.IsAltDown()
		&& !Event.IsShiftDown() && !Event.IsCommandDown())
	{
		if (!Event.IsRepeat()) ApplyCharacter();
		return FReply::Handled();
	}
	return Super::NativeOnPreviewKeyDown(Geometry, Event);
}

FReply UASPrivateLobbyPanelWidget::NativeOnKeyDown(const FGeometry& Geometry, const FKeyEvent& Event)
{
	if (Event.GetKey() == EKeys::Escape) { ClosePanel(); return FReply::Handled(); }
	if (Event.GetKey() == EKeys::Left) { PreviousCharacter(); return FReply::Handled(); }
	if (Event.GetKey() == EKeys::Right) { NextCharacter(); return FReply::Handled(); }
	return Super::NativeOnKeyDown(Geometry, Event);
}
