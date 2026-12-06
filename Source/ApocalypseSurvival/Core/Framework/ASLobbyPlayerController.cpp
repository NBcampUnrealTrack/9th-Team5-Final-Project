#include "Core/Framework/ASLobbyPlayerController.h"
#include "Core/Settings/ASFrontendSettings.h"
#include "Core/Settings/ASLocalSettingsSubsystem.h"
#include "Core/Framework/ASPrivateLobbyGameMode.h"
#include "Core/Framework/ASPlayerState.h"
#include "Core/Framework/ASCharacterSelectSubsystem.h"
#include "GameFramework/WorldSettings.h"
#include "Characters/Player/Data/ASCharacterRoster.h"
#include "Core/Framework/ASSessionSubsystem.h"
#include "Modules/UI/ASModuleMenuSubsystem.h"

#include "Blueprint/UserWidget.h"
#include "Blueprint/WidgetBlueprintLibrary.h"
#include "Core/Framework/ASLobbyGameMode.h"
#include "Core/Framework/ASLobbyGameState.h"
#include "Core/UI/ASUIManagerSubsystem.h"
#include "Core/UI/ASMatchmakingWindowWidget.h"
#include "Core/UI/ASLobbyPartyHUDWidget.h"
#include "Engine/LocalPlayer.h"
#include "Engine/World.h"
#include "Characters/Player/Data/ASCharacterDefinition.h"
#include "Characters/Player/ASPlayerCharacter.h"
#include "Characters/Player/UI/ASCharacterSelectWidget.h"
#include "Core/Cheats/ASCheatManager.h"
#include "Core/Cheats/ASDeveloperAccess.h"
#include "Modules/Persistence/ASPlayerProfileComponent.h"
#include "GameFramework/PlayerState.h"

AASLobbyPlayerController::AASLobbyPlayerController()
{
	CheatClass = UASCheatManager::StaticClass();
}

void AASLobbyPlayerController::BeginPlay()
{
	Super::BeginPlay();
	InitializeLobbyUI();
}

void AASLobbyPlayerController::ReceivedPlayer()
{
	Super::ReceivedPlayer();
	ASDeveloperAccess::InitializeShippingCheats(*this);
	if (IsLocalController() && !bSentPreferredCharacter && !AASPrivateLobbyGameMode::IsPrivateLobby(GetWorld()))
	{
		const ULocalPlayer* Local = GetLocalPlayer();
		const UASLocalSettingsSubsystem* Settings = Local ? Local->GetSubsystem<UASLocalSettingsSubsystem>() : nullptr;
		const FSoftObjectPath Path = Settings ? Settings->GetLastSelectedCharacter() : FSoftObjectPath();
		if (!Path.IsNull())
		{
			ServerSetPreferredCharacter(Path);
			bSentPreferredCharacter = true;
		}
	}
	if (HasActorBegunPlay()) InitializeLobbyUI();
}

void AASLobbyPlayerController::InitializeLobbyUI()
{
	if (!IsLocalController())
	{
		return;
	}

	GetWorld()->GameStateSetEvent.RemoveAll(this);
	GetWorld()->GameStateSetEvent.AddUObject(this, &ThisClass::HandleGameStateSet);
	ULocalPlayer* Local = GetLocalPlayer();
	UASUIManagerSubsystem* UI = Local ? Local->GetSubsystem<UASUIManagerSubsystem>() : nullptr;
	const bool bPrivateLobby = AASPrivateLobbyGameMode::IsPrivateLobby(GetWorld());
	if (bPrivateLobby && UI)
	{
		if (const auto Class = GetDefault<UASFrontendSettings>()->PartyHUDWidgetClass.LoadSynchronous())
			UI->OpenHUD(TEXT("LobbyParty"), Class, 10);
	}
	if (!bPrivateLobby && LobbyWidgetClass && UI && !CharacterSelectWidget)
	{
		// Reuse the screen if an existing BP BeginPlay already created it.
		TArray<UUserWidget*> ExistingWidgets;
		UWidgetBlueprintLibrary::GetAllWidgetsOfClass(this, ExistingWidgets, LobbyWidgetClass, true);
		for (UUserWidget* ExistingWidget : ExistingWidgets)
		{
			if (ExistingWidget->GetOwningPlayer() != this) continue;
			if (!LobbyWidget) LobbyWidget = ExistingWidget;
			else ExistingWidget->RemoveFromParent();
		}
		LobbyWidget = LobbyWidget
			? UI->ShowScreen(TEXT("Lobby"), LobbyWidget)
			: UI->OpenScreen(TEXT("Lobby"), LobbyWidgetClass, 0);
	}
	HandleGameStateSet(GetWorld()->GetGameState());
	if (bPrivateLobby && GetNetMode() == NM_Client) OpenMatchmaking();
}

void AASLobbyPlayerController::OpenMatchmaking()
{
	if (!IsLocalController() || !PrepareForModuleMenu()) return;
	ULocalPlayer* Local = GetLocalPlayer();
	auto* UI = Local ? Local->GetSubsystem<UASUIManagerSubsystem>() : nullptr;
	if (!UI) return;
	const auto* Sessions = GetGameInstance()->GetSubsystem<UASSessionSubsystem>();
	const bool bInRoom = Sessions && Sessions->HasActiveRoom();
	const auto* Settings = GetDefault<UASFrontendSettings>();
	ShowMatchmakingWindow((bInRoom ? Settings->RoomLobbyWidgetClass : Settings->RoomBrowserWidgetClass).LoadSynchronous());
}

void AASLobbyPlayerController::ShowMatchmakingWindow(TSubclassOf<UUserWidget> ContentClass)
{
	ULocalPlayer* Local = GetLocalPlayer();
	auto* UI = Local ? Local->GetSubsystem<UASUIManagerSubsystem>() : nullptr;
	if (!UI || !ContentClass) return;
	const auto* Settings = GetDefault<UASFrontendSettings>();
	const auto Class = Settings->MatchmakingWindowClass.LoadSynchronous();
	if (!Class) return;
	auto* Window = Cast<UASMatchmakingWindowWidget>(UI->OpenScreen(TEXT("Matchmaking"), Class, Settings->LobbyWindowZOrder));
	if (Window && Window->SetContentClass(ContentClass))
	{
		if (auto* Party = Cast<UASLobbyPartyHUDWidget>(UI->GetHUD(TEXT("LobbyParty")))) Party->SetMatchmakingMinimized(false);
	}
	else if (Window) UI->CloseScreen(TEXT("Matchmaking"));
}

void AASLobbyPlayerController::CloseMatchmaking()
{
	if (ULocalPlayer* Local = GetLocalPlayer())
		if (auto* UI = Local->GetSubsystem<UASUIManagerSubsystem>())
		{
			const bool bWasOpen = UI->GetScreen(TEXT("Matchmaking")) != nullptr;
			const auto* Sessions = GetGameInstance()->GetSubsystem<UASSessionSubsystem>();
			UI->CloseScreen(TEXT("Matchmaking"));
			if (bWasOpen)
				if (auto* Party = Cast<UASLobbyPartyHUDWidget>(UI->GetHUD(TEXT("LobbyParty"))))
					Party->SetMatchmakingMinimized(Sessions && Sessions->HasActiveRoom() && !Sessions->IsLeavingRoom());
		}
}

void AASLobbyPlayerController::ClientOpenLobbyService_Implementation(const EASLobbyService Service, TSubclassOf<UUserWidget> WindowClass)
{
	if (!IsLocalController()) return;
	ULocalPlayer* Local = GetLocalPlayer();
	auto* UI = Local ? Local->GetSubsystem<UASUIManagerSubsystem>() : nullptr;
	if (!UI) return;
	if (Service == EASLobbyService::Matchmaking)
	{
		const auto* Sessions = GetGameInstance()->GetSubsystem<UASSessionSubsystem>();
		if (WindowClass && Sessions && !Sessions->HasActiveRoom() && PrepareForModuleMenu())
			ShowMatchmakingWindow(WindowClass);
		else OpenMatchmaking();
		return;
	}
	if (Service == EASLobbyService::Modules)
	{
		if (!UI->GetScreen(TEXT("ModuleMenu"))) Local->GetSubsystem<UASModuleMenuSubsystem>()->ToggleModuleMenu();
		return;
	}
	if (WindowClass && PrepareForModuleMenu()) UI->OpenScreen(TEXT("PrivateCharacterSelection"), WindowClass, GetDefault<UASFrontendSettings>()->LobbyWindowZOrder);
}

bool AASLobbyPlayerController::RequestPrivateCharacterChange(const int32 Index)
{
	if (!IsLocalController() || IsPrivateCharacterChangePending()
		|| !AASPrivateLobbyGameMode::IsPrivateLobby(GetWorld())) return false;
	LastPrivateCharacterRequestId = LastPrivateCharacterRequestId == MAX_int32 ? 1 : LastPrivateCharacterRequestId + 1;
	PendingPrivateCharacterRequestId = LastPrivateCharacterRequestId;
	PendingPrivateCharacterIndex = Index;
	ServerChangePrivateCharacter(Index, PendingPrivateCharacterRequestId);
	return true;
}

void AASLobbyPlayerController::ServerChangePrivateCharacter_Implementation(const int32 Index, const int32 RequestId)
{
	auto* Mode = GetWorld()->GetAuthGameMode<AASPrivateLobbyGameMode>();
	ClientPrivateCharacterApplied(Index, Mode && Mode->ChangeCharacter(this, Index), RequestId);
}

void AASLobbyPlayerController::ClientPrivateCharacterApplied_Implementation(const int32 Index, const bool bSuccess, const int32 RequestId)
{
	if (!IsPrivateCharacterChangePending() || RequestId != PendingPrivateCharacterRequestId
		|| Index != PendingPrivateCharacterIndex) return;
	PendingPrivateCharacterRequestId = 0;
	PendingPrivateCharacterIndex = INDEX_NONE;
	if (bSuccess && AASPrivateLobbyGameMode::IsPrivateLobby(GetWorld()))
	{
		const auto* Defaults = GetWorld()->GetWorldSettings()->DefaultGameMode->GetDefaultObject<AASPrivateLobbyGameMode>();
		const auto* Roster = Defaults->GetCharacterRoster();
		const UASCharacterDefinition* Definition = Roster ? Roster->GetCharacterAt(Index) : nullptr;
		GetGameInstance()->GetSubsystem<UASCharacterSelectSubsystem>()->SetSelectedCharacter(Definition);
		if (ULocalPlayer* Local = GetLocalPlayer())
			if (UASLocalSettingsSubsystem* Settings = Local->GetSubsystem<UASLocalSettingsSubsystem>())
				Settings->SetLastSelectedCharacter(Definition);
	}
	OnPrivateCharacterApplied.Broadcast(Index, bSuccess);
}

void AASLobbyPlayerController::OnRep_Pawn()
{
	Super::OnRep_Pawn();
	if (!GetPawn() || !IsLocalController() || HasAuthority() || bSubmittedPrivateCharacter
		|| !AASPrivateLobbyGameMode::IsPrivateLobby(GetWorld())) return;
	bSubmittedPrivateCharacter = true;
	const auto* Defaults = GetWorld()->GetWorldSettings()->DefaultGameMode->GetDefaultObject<AASPrivateLobbyGameMode>();
	const auto* Roster = Defaults->GetCharacterRoster();
	const UASCharacterDefinition* Selected = GetGameInstance()->GetSubsystem<UASCharacterSelectSubsystem>()->GetSelectedCharacter();
	int32 Index = Roster ? Roster->Characters.IndexOfByKey(Selected) : INDEX_NONE;
	if (!Selected && Roster)
	{
		const ULocalPlayer* Local = GetLocalPlayer();
		const UASLocalSettingsSubsystem* Settings = Local ? Local->GetSubsystem<UASLocalSettingsSubsystem>() : nullptr;
		if (Settings)
			Index = AASLobbyGameMode::FindCharacterIndexByPath(Roster, Settings->GetLastSelectedCharacter());
	}
	if (Roster && Roster->GetSelectableCharacterAt(Index)) RequestPrivateCharacterChange(Index);
}

void AASLobbyPlayerController::HandleGameStateSet(AGameStateBase* State)
{
	if (BoundLobbyState) BoundLobbyState->OnLobbyStateChanged.RemoveDynamic(this, &ThisClass::HandleLobbyPhaseChanged);
	BoundLobbyState = Cast<AASLobbyGameState>(State);
	if (BoundLobbyState) BoundLobbyState->OnLobbyStateChanged.AddUniqueDynamic(this, &ThisClass::HandleLobbyPhaseChanged);
	HandleLobbyPhaseChanged();
}

void AASLobbyPlayerController::HandleLobbyPhaseChanged()
{
	if (!IsLocalController() || !BoundLobbyState
		|| BoundLobbyState->LobbyPhase != EASLobbyPhase::CharacterSelection || !BoundLobbyState->CharacterRoster) return;
	if (CharacterSelectWidget && CharacterSelectWidget->IsInViewport()) return;
	if (!CharacterSelectWidgetClass)
	{
		UE_LOG(LogTemp, Error, TEXT("[CharacterSelect] Set CharacterSelectWidgetClass on the lobby PlayerController."));
		return;
	}
	ULocalPlayer* Local = GetLocalPlayer();
	UASUIManagerSubsystem* UI = Local ? Local->GetSubsystem<UASUIManagerSubsystem>() : nullptr;
	if (!UI) return;
	CharacterSelectWidget = CreateWidget<UASCharacterSelectWidget>(this, CharacterSelectWidgetClass);
	if (!CharacterSelectWidget) return;
	UI->CloseScreen(TEXT("Lobby"), false);
	UI->CloseScreen(TEXT("Matchmaking"), false);
	RemoveOwnedWidgets(LobbyWidgetClass);
	LobbyWidget = nullptr;
	UI->ShowScreen(TEXT("CharacterSelection"), CharacterSelectWidget);
}

void AASLobbyPlayerController::RemoveOwnedWidgets(const TSubclassOf<UUserWidget> WidgetClass)
{
	if (!IsLocalController() || !WidgetClass) return;
	TArray<UUserWidget*> Widgets;
	UWidgetBlueprintLibrary::GetAllWidgetsOfClass(this, Widgets, WidgetClass, true);
	for (UUserWidget* Widget : Widgets)
	{
		if (Widget->GetOwningPlayer() == this) Widget->RemoveFromParent();
	}
}

void AASLobbyPlayerController::ClearLobbyScreens()
{
	if (ULocalPlayer* Local = GetLocalPlayer())
	{
		if (UASUIManagerSubsystem* UI = Local->GetSubsystem<UASUIManagerSubsystem>())
		{
			if (const UUserWidget* Party = UI->GetHUD(TEXT("LobbyParty")); Party && Party->GetOwningPlayer() == this)
				UI->CloseHUD(TEXT("LobbyParty"));
			for (const FName Name : { FName(TEXT("Lobby")), FName(TEXT("Matchmaking")), FName(TEXT("CharacterSelection")), FName(TEXT("PrivateCharacterSelection")) })
			{
				if (UUserWidget* Screen = UI->GetScreen(Name); Screen && Screen->GetOwningPlayer() == this)
				{
					UI->CloseScreen(Name, false);
				}
			}
		}
	}
	RemoveOwnedWidgets(LobbyWidgetClass);
	RemoveOwnedWidgets(CharacterSelectWidgetClass);
	if (LobbyWidget) LobbyWidget->RemoveFromParent();
	if (CharacterSelectWidget) CharacterSelectWidget->RemoveFromParent();
	LobbyWidget = nullptr;
	CharacterSelectWidget = nullptr;
}

void AASLobbyPlayerController::PreClientTravel(const FString& PendingURL, const ETravelType TravelType, const bool bIsSeamlessTravel)
{
	PendingPrivateCharacterRequestId = 0;
	PendingPrivateCharacterIndex = INDEX_NONE;
	ClearLobbyScreens();
	Super::PreClientTravel(PendingURL, TravelType, bIsSeamlessTravel);
}

void AASLobbyPlayerController::SelectLobbyCharacter(const int32 Index)
{
	if (!IsLocalController()) return;
	const UASCharacterDefinition* Definition = BoundLobbyState && BoundLobbyState->CharacterRoster
		? BoundLobbyState->CharacterRoster->GetSelectableCharacterAt(Index) : nullptr;
	if (!Definition) return;
	if (ULocalPlayer* Local = GetLocalPlayer())
		if (UASLocalSettingsSubsystem* Settings = Local->GetSubsystem<UASLocalSettingsSubsystem>())
			Settings->SetLastSelectedCharacter(Definition);
	ServerSelectLobbyCharacter(Index);
}

void AASLobbyPlayerController::SetCharacterReady(const bool bReady)
{
	if (IsLocalController()) ServerSetCharacterReady(bReady);
}

void AASLobbyPlayerController::ServerSelectLobbyCharacter_Implementation(const int32 Index)
{
	bPlayerPickedCharacterOnServer = true;
	if (AASLobbyGameMode* Mode = GetWorld()->GetAuthGameMode<AASLobbyGameMode>()) Mode->SelectCharacter(this, Index);
}

void AASLobbyPlayerController::ServerSetPreferredCharacter_Implementation(const FSoftObjectPath& Path)
{
	PreferredCharacterOnServer = Path;
	AASLobbyGameMode* Mode = GetWorld()->GetAuthGameMode<AASLobbyGameMode>();
	const AASLobbyGameState* State = GetWorld()->GetGameState<AASLobbyGameState>();
	if (!Mode || !State || State->LobbyPhase != EASLobbyPhase::CharacterSelection
		|| IsCharacterReady() || bPlayerPickedCharacterOnServer) return;
	const UASCharacterRoster* Roster = Mode->GetCharacterRoster();
	const int32 PreferredIndex = AASLobbyGameMode::FindCharacterIndexByPath(Roster, Path);
	if (PreferredIndex == INDEX_NONE) return;
	SetCharacterSelectionOnServer(AASLobbyGameMode::ResolveCharacterIndex(Roster, PreferredIndex), false);
	Mode->RefreshLobby();
}

void AASLobbyPlayerController::ServerSetCharacterReady_Implementation(const bool bReady)
{
	if (AASLobbyGameMode* Mode = GetWorld()->GetAuthGameMode<AASLobbyGameMode>()) Mode->SetCharacterReady(this, bReady);
}

void AASLobbyPlayerController::InitializeCharacterSelection(const int32 DefaultIndex)
{
	if (!HasAuthority()) return;
	bPlayerPickedCharacterOnServer = false;
	int32 InitialIndex = DefaultIndex;
	if (const auto* Mode = GetWorld()->GetAuthGameMode<AASPrivateLobbyGameMode>())
	{
		const auto* Roster = Mode->GetCharacterRoster();
		const auto* State = GetPlayerState<AASPlayerState>();
		if (Roster && State)
			InitialIndex = AASLobbyGameMode::ResolveCharacterIndex(Roster, Roster->Characters.IndexOfByKey(State->GetCharacterDefinition()));
	}
	else if (const AASLobbyGameMode* LobbyMode = GetWorld()->GetAuthGameMode<AASLobbyGameMode>())
	{
		const UASCharacterRoster* Roster = LobbyMode->GetCharacterRoster();
		const int32 PreferredIndex = AASLobbyGameMode::FindCharacterIndexByPath(Roster, PreferredCharacterOnServer);
		if (PreferredIndex != INDEX_NONE)
			InitialIndex = AASLobbyGameMode::ResolveCharacterIndex(Roster, PreferredIndex);
	}
	SetCharacterSelectionOnServer(InitialIndex, false);
}

void AASLobbyPlayerController::SetCharacterSelectionOnServer(const int32 Index, const bool bReady)
{
	if (!HasAuthority()) return;
	CharacterIndexOnServer = Index;
	bCharacterReadyOnServer = bReady;
}

void AASLobbyPlayerController::SetReady(const bool bReady)
{
	if (bReady && IsLocalController())
	{
		const UASPlayerProfileComponent* Profile = PlayerState ? PlayerState->FindComponentByClass<UASPlayerProfileComponent>() : nullptr;
		if (!Profile || Profile->GetModuleSyncState() != EASModuleLoadoutSyncState::Applied)
		{
			ClientMessage(TEXT("모듈의 서버 적용이 완료된 뒤 준비해 주세요."));
			return;
		}
	}
	if (IsLocalController()) ServerSetReady(bReady);
}

void AASLobbyPlayerController::InvalidateReadyForModuleChange()
{
	if (!HasAuthority() || !bReadyOnServer) return;
	bReadyOnServer = false;
	if (AASLobbyGameMode* Mode = GetWorld()->GetAuthGameMode<AASLobbyGameMode>()) Mode->RefreshLobby();
}

void AASLobbyPlayerController::StartLobbyGame()
{
	if (IsLocalController()) ServerStartLobbyGame();
}

void AASLobbyPlayerController::ServerSetReady_Implementation(const bool bReady)
{
	AASLobbyGameMode* Mode = GetWorld()->GetAuthGameMode<AASLobbyGameMode>();
	const AASLobbyGameState* State = GetWorld()->GetGameState<AASLobbyGameState>();
	if (!Mode || !State || State->bGameStarting) return;
	bReadyOnServer = bReady;
	UE_LOG(LogTemp, Log, TEXT("[Lobby] Ready=%d: %s"), bReady, *GetName());
	Mode->RefreshLobby();
}

void AASLobbyPlayerController::ServerStartLobbyGame_Implementation()
{
	if (AASLobbyGameMode* Mode = GetWorld()->GetAuthGameMode<AASLobbyGameMode>())
	{
		Mode->TryStartGame(this);
	}
}

void AASLobbyPlayerController::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	GetWorld()->GameStateSetEvent.RemoveAll(this);
	if (BoundLobbyState) BoundLobbyState->OnLobbyStateChanged.RemoveDynamic(this, &ThisClass::HandleLobbyPhaseChanged);
	ClearLobbyScreens();

	Super::EndPlay(EndPlayReason);
}
