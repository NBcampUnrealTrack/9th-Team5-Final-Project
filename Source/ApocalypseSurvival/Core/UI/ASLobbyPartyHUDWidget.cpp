#include "Core/UI/ASLobbyPartyHUDWidget.h"
#include "Core/Settings/ASFrontendSettings.h"

#include "Components/Border.h"
#include "Components/Button.h"
#include "Components/Image.h"
#include "Components/PanelWidget.h"
#include "Components/TextBlock.h"
#include "Core/Framework/ASLobbyGameState.h"
#include "Core/Framework/ASLobbyPlayerController.h"
#include "Core/Framework/ASPrivateLobbyGameMode.h"
#include "Core/Framework/ASSessionSubsystem.h"
#include "Core/UI/ASUIManagerSubsystem.h"
#include "Engine/GameInstance.h"
#include "Engine/LocalPlayer.h"
#include "Engine/World.h"
#include "GameFramework/PlayerState.h"
#include "Modules/Persistence/ASPlayerProfileComponent.h"
#include "TimerManager.h"

void UASLobbyPartyMemberWidget::SetMember(const FASLobbyPartyMember& Member)
{
	if (ProfileImage)
	{
		ProfileImage->SetBrushFromTexture(Member.Picture);
		ProfileImage->SetVisibility(Member.Picture ? ESlateVisibility::HitTestInvisible : ESlateVisibility::Collapsed);
	}
	if (ProfileFallback)
	{
		ProfileFallback->SetText(FText::FromString(Member.Name.ToString().Left(1).ToUpper()));
		ProfileFallback->SetVisibility(Member.Picture ? ESlateVisibility::Collapsed : ESlateVisibility::HitTestInvisible);
	}
	if (PlayerNameText)
	{
		const FString Suffix = (Member.bHost ? TEXT("  · 방장") : TEXT("")) + FString(Member.bLocal ? TEXT("  (나)") : TEXT(""));
		PlayerNameText->SetText(FText::FromString(Member.Name.ToString() + Suffix));
		PlayerNameText->SetToolTipText(Member.Name);
		PlayerNameText->SetColorAndOpacity(Member.bLocal ? LocalNameColor : OtherNameColor);
	}
	if (ReadyStateText)
	{
		ReadyStateText->SetText(Member.bReady ? NSLOCTEXT("PartyHUD", "MemberReady", "준비 완료") : NSLOCTEXT("PartyHUD", "MemberWaiting", "준비 전"));
		ReadyStateText->SetColorAndOpacity(Member.bReady ? ReadyTextColor : WaitingTextColor);
	}
	if (ReadyBadge)
		ReadyBadge->SetBrushColor(Member.bReady ? ReadyBadgeColor : WaitingBadgeColor);
	// Shade only the portrait (including its fallback), keeping the check above it at full brightness.
	if (ReadyShade) ReadyShade->SetVisibility(Member.bReady ? ESlateVisibility::HitTestInvisible : ESlateVisibility::Collapsed);
	if (ReadyCheck) ReadyCheck->SetVisibility(Member.bReady ? ESlateVisibility::HitTestInvisible : ESlateVisibility::Collapsed);
}

UASLobbyPartyHUDWidget::UASLobbyPartyHUDWidget(const FObjectInitializer& Initializer) : Super(Initializer)
{
}

void UASLobbyPartyHUDWidget::NativeConstruct()
{
	Super::NativeConstruct();
	ViewModel = NewObject<UASLobbyPartyViewModel>(this);
	ViewModel->AddFieldValueChangedDelegate(UASLobbyPartyViewModel::FFieldNotificationClassDescriptor::Presentation,
		INotifyFieldValueChanged::FFieldValueChangedDelegate::CreateWeakLambda(this,
			[this](UObject*, UE::FieldNotification::FFieldId) { ApplyPartyPresentation(); }));
	if (ReadyButton) ReadyButton->OnClicked.AddUniqueDynamic(this, &ThisClass::ToggleReady);
	if (StartGameButton) StartGameButton->OnClicked.AddUniqueDynamic(this, &ThisClass::StartGame);
	if (ExpandPartyButton) ExpandPartyButton->OnClicked.AddUniqueDynamic(this, &ThisClass::OpenMatchmaking);
	if (auto* Sessions = GetGameInstance()->GetSubsystem<UASSessionSubsystem>())
	{
		Sessions->OnSessionCreated.AddUniqueDynamic(this, &ThisClass::HandleSessionChanged);
		Sessions->OnSessionDestroyed.AddUniqueDynamic(this, &ThisClass::HandleSessionChanged);
		Sessions->OnSessionJoined.AddUniqueDynamic(this, &ThisClass::HandleSessionJoined);
	}
	GetWorld()->GameStateSetEvent.AddUObject(this, &ThisClass::HandleGameStateSet);
	HandleGameStateSet(GetWorld()->GetGameState());
	// Timers keep running while the HUD is collapsed behind a modal matchmaking window.
	GetWorld()->GetTimerManager().SetTimer(RefreshTimer, this, &ThisClass::RefreshParty, 0.25f, true);
}

void UASLobbyPartyHUDWidget::NativeDestruct()
{
	if (GetWorld())
	{
		GetWorld()->GetTimerManager().ClearTimer(RefreshTimer);
		GetWorld()->GameStateSetEvent.RemoveAll(this);
	}
	if (BoundState) BoundState->OnLobbyStateChanged.RemoveDynamic(this, &ThisClass::RefreshParty);
	if (ViewModel) ViewModel->RemoveAllFieldValueChangedDelegates(this);
	if (ReadyButton) ReadyButton->OnClicked.RemoveDynamic(this, &ThisClass::ToggleReady);
	if (StartGameButton) StartGameButton->OnClicked.RemoveDynamic(this, &ThisClass::StartGame);
	if (ExpandPartyButton) ExpandPartyButton->OnClicked.RemoveDynamic(this, &ThisClass::OpenMatchmaking);
	if (auto* Sessions = GetGameInstance()->GetSubsystem<UASSessionSubsystem>())
	{
		Sessions->OnSessionCreated.RemoveDynamic(this, &ThisClass::HandleSessionChanged);
		Sessions->OnSessionDestroyed.RemoveDynamic(this, &ThisClass::HandleSessionChanged);
		Sessions->OnSessionJoined.RemoveDynamic(this, &ThisClass::HandleSessionJoined);
	}
	Super::NativeDestruct();
}

void UASLobbyPartyHUDWidget::HandleGameStateSet(AGameStateBase* State)
{
	if (BoundState) BoundState->OnLobbyStateChanged.RemoveDynamic(this, &ThisClass::RefreshParty);
	BoundState = Cast<AASLobbyGameState>(State);
	if (BoundState) BoundState->OnLobbyStateChanged.AddUniqueDynamic(this, &ThisClass::RefreshParty);
	RefreshParty();
}

void UASLobbyPartyHUDWidget::RefreshParty()
{
	if (!ViewModel || !GetWorld()) return;
	const auto* Player = GetOwningPlayer<AASLobbyPlayerController>();
	const auto* Sessions = GetGameInstance()->GetSubsystem<UASSessionSubsystem>();
	const bool bInRoom = Sessions && Sessions->HasActiveRoom() && !Sessions->IsLeavingRoom();
	if (!bInRoom) bMatchmakingMinimized = false;
	const UASPlayerProfileComponent* Profile = Player && Player->PlayerState
		? Player->PlayerState->FindComponentByClass<UASPlayerProfileComponent>() : nullptr;
	ViewModel->Refresh(BoundState, Player ? Player->PlayerState.Get() : nullptr, bInRoom,
		Profile && Profile->GetModuleSyncState() == EASModuleLoadoutSyncState::Applied);
	const auto* Local = GetOwningLocalPlayer();
	const auto* UI = Local ? Local->GetSubsystem<UASUIManagerSubsystem>() : nullptr;
	const bool bVisible = bInRoom && bMatchmakingMinimized && AASPrivateLobbyGameMode::IsPrivateLobby(GetWorld()) && BoundState
		&& BoundState->LobbyPhase == EASLobbyPhase::Waiting && !BoundState->bGameStarting && !(UI && UI->HasOpenScreens());
	SetVisibility(bVisible ? ESlateVisibility::SelfHitTestInvisible : ESlateVisibility::Collapsed);
	if (ExpandPartyButton) ExpandPartyButton->SetIsEnabled(BoundState && !BoundState->bGameStarting);
}

void UASLobbyPartyHUDWidget::ApplyPartyPresentation()
{
	const auto& Data = ViewModel->Presentation;
	if (PartyTitleText) PartyTitleText->SetText(Data.Title);
	if (PartyStatusText) PartyStatusText->SetText(Data.Status);
	if (ReadyLabel) ReadyLabel->SetText(Data.ReadyLabel);
	if (ReadyButton) ReadyButton->SetIsEnabled(Data.bReadyEnabled);
	if (StartGameButton)
	{
		StartGameButton->SetVisibility(Data.bShowStart ? ESlateVisibility::Visible : ESlateVisibility::Collapsed);
		StartGameButton->SetIsEnabled(Data.bStartEnabled);
	}
	if (!MembersPanel) return;
	if (Rows.Num() != Data.Members.Num())
	{
		const auto Class = (MemberWidgetClass.IsNull() ? GetDefault<UASFrontendSettings>()->PartyMemberWidgetClass : MemberWidgetClass).LoadSynchronous();
		if (!Class) return;
		MembersPanel->ClearChildren(); Rows.Reset();
		for (int32 Index = 0; Index < Data.Members.Num(); ++Index)
		{
			auto* Row = CreateWidget<UASLobbyPartyMemberWidget>(GetOwningPlayer(), Class);
			if (!Row) return;
			MembersPanel->AddChild(Row); Rows.Add(Row);
		}
	}
	for (int32 Index = 0; Index < Rows.Num(); ++Index) Rows[Index]->SetMember(Data.Members[Index]);
}

void UASLobbyPartyHUDWidget::ToggleReady()
{
	// Re-read the authoritative snapshot instead of toggling stale presentation data.
	const auto* State = GetWorld() ? GetWorld()->GetGameState<AASLobbyGameState>() : nullptr;
	auto* Player = GetOwningPlayer<AASLobbyPlayerController>();
	if (!State || State->bGameStarting || State->LobbyPhase != EASLobbyPhase::Waiting || !Player || !Player->PlayerState) return;
	const int32 Id = Player->PlayerState->GetPlayerId();
	const auto* Info = State->LobbyPlayers.FindByPredicate([Id](const FASLobbyPlayerInfo& Member) { return Member.PlayerId == Id; });
	if (Info) Player->SetReady(!Info->bIsReady);
}
void UASLobbyPartyHUDWidget::StartGame()
{
	auto* Player = GetOwningPlayer<AASLobbyPlayerController>();
	const auto* State = GetWorld() ? GetWorld()->GetGameState<AASLobbyGameState>() : nullptr;
	if (Player && Player->HasAuthority() && Player->IsLocalController() && State && State->bCanStartGame && !State->bGameStarting)
		Player->StartLobbyGame();
}
void UASLobbyPartyHUDWidget::OpenMatchmaking()
{
	if (auto* Player = GetOwningPlayer<AASLobbyPlayerController>()) Player->OpenMatchmaking();
}

void UASLobbyPartyHUDWidget::SetMatchmakingMinimized(bool bMinimized)
{
	bMatchmakingMinimized = bMinimized;
	RefreshParty();
}

void UASLobbyPartyHUDWidget::HandleSessionChanged(bool bSuccess)
{
	if (bSuccess) SetMatchmakingMinimized(false);
}

void UASLobbyPartyHUDWidget::HandleSessionJoined(bool bSuccess, const FString& ErrorMessage)
{
	HandleSessionChanged(bSuccess);
}
