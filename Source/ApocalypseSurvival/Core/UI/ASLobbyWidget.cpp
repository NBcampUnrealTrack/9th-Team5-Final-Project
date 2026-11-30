#include "Core/UI/ASLobbyWidget.h"
#include "Core/Framework/ASPrivateLobbyGameMode.h"
#include "InputCoreTypes.h"
#include "Components/Button.h"
#include "Components/TextBlock.h"
#include "Components/CanvasPanel.h"
#include "Components/CanvasPanelSlot.h"
#include "Components/ScrollBox.h"
#include "Components/ScrollBoxSlot.h"
#include "Blueprint/WidgetTree.h"
#include "Core/Framework/ASLobbyPlayerController.h"
#include "Engine/World.h"
#include "GameFramework/PlayerState.h"
#include "Core/Framework/ASSessionSubsystem.h"
#include "Engine/GameInstance.h"
#include "Core/UI/ASLeaveRoomConfirmationWidget.h"
#include "Core/UI/ASLobbyPartyHUDWidget.h"
#include "Core/UI/ASUIManagerSubsystem.h"
#include "Core/UI/ViewModels/ASLobbyViewModel.h"
#include "Core/UI/ViewModels/ASLobbyPartyViewModel.h"
#include "Core/Settings/ASFrontendSettings.h"
#include "Engine/LocalPlayer.h"
#include "Modules/Persistence/ASPlayerProfileComponent.h"
#include "TimerManager.h"

void UASLobbyWidget::NativeConstruct()
{
	if (!PlayerList && !LobbyViewModel) LobbyViewModel = NewObject<UASLobbyViewModel>(this);
	Super::NativeConstruct();
	if (PlayerList)
	{
		if (!PartyViewModel) PartyViewModel = NewObject<UASLobbyPartyViewModel>(this);
		PartyViewModel->AddFieldValueChangedDelegate(UASLobbyPartyViewModel::FFieldNotificationClassDescriptor::Presentation,
			INotifyFieldValueChanged::FFieldValueChangedDelegate::CreateWeakLambda(this,
				[this](UObject*, UE::FieldNotification::FFieldId) { ApplyPartyPresentation(); }));
	}
	if (AASPrivateLobbyGameMode::IsPrivateLobby(GetWorld())) SetIsFocusable(true);
	if (!PlayerList && !RoomCodeText)
	{
		if (UCanvasPanel* Canvas = Cast<UCanvasPanel>(GetRootWidget()))
		{
			RoomCodeText = WidgetTree->ConstructWidget<UTextBlock>(UTextBlock::StaticClass(), TEXT("RoomCodeText"));
			RoomCodeText->SetJustification(ETextJustify::Right);
			RoomCodeText->SetVisibility(ESlateVisibility::HitTestInvisible);
			UCanvasPanelSlot* CodeSlot = Canvas->AddChildToCanvas(RoomCodeText);
			CodeSlot->SetAnchors(FAnchors(1, 0));
			CodeSlot->SetAlignment(FVector2D(1, 0));
			CodeSlot->SetPosition(FVector2D(-24, 88));
			CodeSlot->SetSize(FVector2D(320, 48));
			CodeSlot->SetZOrder(10);
		}
	}
	if (!PlayerList && !InviteFriendsButton)
	{
		if (UCanvasPanel* Canvas = Cast<UCanvasPanel>(GetRootWidget()))
		{
			InviteFriendsButton = WidgetTree->ConstructWidget<UButton>(UButton::StaticClass(), TEXT("InviteFriendsButton"));
			UTextBlock* Label = WidgetTree->ConstructWidget<UTextBlock>();
			Label->SetText(FText::FromString(TEXT("Steam 친구 초대")));
			Label->SetColorAndOpacity(FSlateColor(FLinearColor::Black));
			InviteFriendsButton->SetContent(Label);
			UCanvasPanelSlot* InviteSlot = Canvas->AddChildToCanvas(InviteFriendsButton);
			InviteSlot->SetAnchors(FAnchors(1, 0));
			InviteSlot->SetAlignment(FVector2D(1, 0));
			InviteSlot->SetPosition(FVector2D(-24, 24));
			InviteSlot->SetSize(FVector2D(220, 48));
			InviteSlot->SetZOrder(10);
		}
	}
	if (InviteFriendsButton) InviteFriendsButton->OnClicked.AddUniqueDynamic(this, &ThisClass::InviteFriends);
	if (CopyRoomCodeButton) CopyRoomCodeButton->OnClicked.AddUniqueDynamic(this, &ThisClass::CopyRoomCode);
	if (UWorld* World = GetWorld())
	{
		World->GameStateSetEvent.AddUObject(this, &ThisClass::HandleGameStateSet);
		// The Steam portrait or its replicated player ID can arrive after the room snapshot.
		if (PartyViewModel) World->GetTimerManager().SetTimer(PlayerListRefreshTimer, this, &ThisClass::RefreshPlayerList, .25f, true);
	}
	HandleGameStateSet(GetLobbyState());
	if (ReadyButton) ReadyButton->OnClicked.AddUniqueDynamic(this, &ThisClass::ToggleReady);
	if (StartGameButton) StartGameButton->OnClicked.AddUniqueDynamic(this, &ThisClass::RequestStartGame);
	if (LeaveRoomButton) LeaveRoomButton->OnClicked.AddUniqueDynamic(this, &ThisClass::LeaveRoom);
	BindLocalProfile();
	HandleLobbyUpdated();
	if (PartyViewModel) ApplyPartyPresentation();
}

void UASLobbyWidget::CloseMatchmaking()
{
	if (auto* Player = GetOwningPlayer<AASLobbyPlayerController>()) Player->CloseMatchmaking();
}

FReply UASLobbyWidget::NativeOnKeyDown(const FGeometry& Geometry, const FKeyEvent& Event)
{
	if (Event.GetKey() == EKeys::Escape && AASPrivateLobbyGameMode::IsPrivateLobby(GetWorld()))
	{
		CloseMatchmaking(); return FReply::Handled();
	}
	return Super::NativeOnKeyDown(Geometry, Event);
}

void UASLobbyWidget::NativeDestruct()
{
	if (LeaveConfirmation) LeaveConfirmation->RemoveFromParent();
	if (UWorld* World = GetWorld())
	{
		World->GetTimerManager().ClearTimer(PlayerListRefreshTimer);
		World->GetTimerManager().ClearTimer(RoomCodeCopyFeedbackTimer);
		World->GameStateSetEvent.RemoveAll(this);
	}
	if (BoundState) BoundState->OnLobbyStateChanged.RemoveDynamic(this, &ThisClass::HandleLobbyUpdated);
	if (BoundProfile) BoundProfile->OnProfileChanged.RemoveDynamic(this, &ThisClass::HandleLobbyUpdated);
	BoundProfile = nullptr;
	if (PartyViewModel) PartyViewModel->RemoveAllFieldValueChangedDelegates(this);
	if (ReadyButton) ReadyButton->OnClicked.RemoveDynamic(this, &ThisClass::ToggleReady);
	if (StartGameButton) StartGameButton->OnClicked.RemoveDynamic(this, &ThisClass::RequestStartGame);
	if (LeaveRoomButton) LeaveRoomButton->OnClicked.RemoveDynamic(this, &ThisClass::LeaveRoom);
	if (InviteFriendsButton) InviteFriendsButton->OnClicked.RemoveDynamic(this, &ThisClass::InviteFriends);
	if (CopyRoomCodeButton) CopyRoomCodeButton->OnClicked.RemoveDynamic(this, &ThisClass::CopyRoomCode);
	Super::NativeDestruct();
}

void UASLobbyWidget::NativeTick(const FGeometry& MyGeometry, const float InDeltaTime)
{
	Super::NativeTick(MyGeometry, InDeltaTime);
	BindLocalProfile();
	if (PartyViewModel || !InviteFriendsButton) return;
	const UASSessionSubsystem* Sessions = GetGameInstance()->GetSubsystem<UASSessionSubsystem>();
	const AASLobbyGameState* State = GetLobbyState();
	InviteFriendsButton->SetIsEnabled(Sessions && Sessions->CanInviteFriends() && State && !State->bGameStarting);
	InviteFriendsButton->SetToolTipText(FText::FromString(Sessions && Sessions->IsSteamSession()
		? TEXT("Steam 오버레이에서 친구를 방으로 초대합니다. 방이 가득 찼거나 게임 시작 중에는 초대할 수 없습니다.")
		: TEXT("Steam 로그인 상태로 실행해야 친구를 초대할 수 있습니다.")));
}

void UASLobbyWidget::InviteFriends()
{
	UASSessionSubsystem* Sessions = GetGameInstance()->GetSubsystem<UASSessionSubsystem>();
	if (PartyViewModel)
	{
		PartyViewModel->InviteFriends(Sessions);
		return;
	}
	if ((!Sessions || !Sessions->ShowInviteFriendsUI()) && LobbyStatusText)
	{
		LobbyStatusText->SetText(FText::FromString(TEXT("초대 창을 열지 못했습니다. Steam 로그인 및 게임 내 오버레이 설정을 확인해 주세요.")));
	}
}

void UASLobbyWidget::CopyRoomCode()
{
	if (!PartyViewModel || !PartyViewModel->CopyRoomCode(BoundState)) return;
	const float FeedbackSeconds = GetDefault<UASFrontendSettings>()->RoomCodeCopyFeedbackSeconds;
	if (UWorld* World = GetWorld())
	{
		World->GetTimerManager().SetTimer(RoomCodeCopyFeedbackTimer,
			FTimerDelegate::CreateWeakLambda(this, [this]()
			{
				if (PartyViewModel) PartyViewModel->ClearCopyFeedback();
			}), FMath::Clamp(FeedbackSeconds, 0.5f, 10.0f), false);
	}
}

void UASLobbyWidget::HandleGameStateSet(AGameStateBase* State)
{
	if (BoundState) BoundState->OnLobbyStateChanged.RemoveDynamic(this, &ThisClass::HandleLobbyUpdated);
	BoundState = Cast<AASLobbyGameState>(State);
	if (BoundState) BoundState->OnLobbyStateChanged.AddUniqueDynamic(this, &ThisClass::HandleLobbyUpdated);
	HandleLobbyUpdated();
}

AASLobbyGameState* UASLobbyWidget::GetLobbyState() const
{
	return GetWorld() ? GetWorld()->GetGameState<AASLobbyGameState>() : nullptr;
}

bool UASLobbyWidget::IsLocalHost() const
{
	const APlayerController* Controller = GetOwningPlayer();
	return Controller && Controller->HasAuthority() && Controller->IsLocalController();
}

void UASLobbyWidget::ToggleReady()
{
	AASLobbyPlayerController* Controller = GetOwningPlayer<AASLobbyPlayerController>();
	const AASLobbyGameState* State = GetLobbyState();
	if (!Controller || !Controller->PlayerState || !State || State->bGameStarting) return;
	const int32 LocalId = Controller->PlayerState->GetPlayerId();
	const FASLobbyPlayerInfo* Info = State->LobbyPlayers.FindByPredicate([LocalId](const FASLobbyPlayerInfo& Player)
		{ return Player.PlayerId == LocalId; });
	if (Info) Controller->SetReady(!Info->bIsReady);
}

void UASLobbyWidget::RequestStartGame()
{
	if (AASLobbyPlayerController* Controller = GetOwningPlayer<AASLobbyPlayerController>())
	{
		Controller->StartLobbyGame();
	}
}

void UASLobbyWidget::LeaveRoom()
{
	if (LeaveConfirmation && LeaveConfirmation->IsInViewport()) return;
	ULocalPlayer* Local = GetOwningLocalPlayer();
	UASUIManagerSubsystem* UI = Local ? Local->GetSubsystem<UASUIManagerSubsystem>() : nullptr;
	if (!UI) return;
	const auto Class = UASLeaveRoomConfirmationWidget::GetConfiguredClass();
	if (!Class) return;
	LeaveConfirmation = CreateWidget<UASLeaveRoomConfirmationWidget>(GetOwningPlayer(), Class);
	if (!LeaveConfirmation) return;
	LeaveConfirmation->SetMessage(NSLOCTEXT("Matchmaking", "ConfirmLeaveRoom", "방을 나가고 방 참가·생성 화면으로 돌아가시겠습니까?"));
	LeaveConfirmation->SetReturnFocusWidget(this);
	LeaveConfirmation->OnConfirmed.BindUObject(this, &ThisClass::ConfirmLeaveRoom);
	UI->ShowScreen(TEXT("LeaveRoomConfirmation"), LeaveConfirmation, 200);
	SetIsEnabled(false);
	LeaveConfirmation->SetKeyboardFocus();
}

void UASLobbyWidget::ConfirmLeaveRoom()
{
	if (UGameInstance* Instance = GetGameInstance())
	{
		if (UASSessionSubsystem* Sessions = Instance->GetSubsystem<UASSessionSubsystem>())
		{
			if (LeaveRoomButton) LeaveRoomButton->SetIsEnabled(false);
			Sessions->LeaveRoomForMatchmaking();
		}
	}
}

void UASLobbyWidget::BindLocalProfile()
{
	const auto* Player = GetOwningPlayer();
	auto* Profile = Player && Player->PlayerState ? Player->PlayerState->FindComponentByClass<UASPlayerProfileComponent>() : nullptr;
	if (Profile == BoundProfile) return;
	if (BoundProfile) BoundProfile->OnProfileChanged.RemoveDynamic(this, &ThisClass::HandleLobbyUpdated);
	BoundProfile = Profile;
	if (BoundProfile) BoundProfile->OnProfileChanged.AddUniqueDynamic(this, &ThisClass::HandleLobbyUpdated);
	HandleLobbyUpdated();
}

void UASLobbyWidget::HandleLobbyUpdated()
{
	if (PartyViewModel)
	{
		PartyViewModel->ClearInviteError();
		RefreshPlayerList();
		OnLobbyUpdated();
		return;
	}
	const AASLobbyGameState* State = GetLobbyState();
	const auto* Player = GetOwningPlayer();
	const auto* Sessions = GetGameInstance()->GetSubsystem<UASSessionSubsystem>();
	if (LobbyViewModel) LobbyViewModel->Refresh(State, Player ? Player->PlayerState.Get() : nullptr,
		Sessions && Sessions->HasActiveRoom() && !Sessions->IsLeavingRoom(),
		BoundProfile && BoundProfile->GetModuleSyncState() == EASModuleLoadoutSyncState::Applied);
	if (RoomCodeText)
	{
		RoomCodeText->SetText(State && !State->RoomCode.IsEmpty()
			? FText::FromString(FString::Printf(TEXT("방 코드: %s"), *State->RoomCode)) : FText::GetEmpty());
	}
	if (LobbyViewModel)
	{
		if (ReadyButton) ReadyButton->SetIsEnabled(LobbyViewModel->IsReadyEnabled());
		if (StartGameButton)
		{
			StartGameButton->SetIsEnabled(LobbyViewModel->IsStartEnabled());
			StartGameButton->SetVisibility(LobbyViewModel->GetStartVisibility());
		}
		if (PlayerListText) PlayerListText->SetText(LobbyViewModel->GetPlayerListText());
		if (LobbyStatusText) LobbyStatusText->SetText(LobbyViewModel->GetLobbyStatusText());
	}
	OnLobbyUpdated();
}

void UASLobbyWidget::RefreshPlayerList()
{
	if (!PartyViewModel) return;
	const APlayerController* Player = GetOwningPlayer();
	const UASSessionSubsystem* Sessions = GetGameInstance()->GetSubsystem<UASSessionSubsystem>();
	PartyViewModel->Refresh(BoundState, Player ? Player->PlayerState.Get() : nullptr,
		Sessions && Sessions->HasActiveRoom() && !Sessions->IsLeavingRoom(),
		BoundProfile && BoundProfile->GetModuleSyncState() == EASModuleLoadoutSyncState::Applied);
}

void UASLobbyWidget::ApplyPartyPresentation()
{
	const FASLobbyPartyPresentation& Data = PartyViewModel->Presentation;
	if (RoomCodeText) RoomCodeText->SetText(Data.RoomCode);
	if (LobbyStatusText) LobbyStatusText->SetText(Data.Status);
	if (ReadyButtonLabel) ReadyButtonLabel->SetText(Data.ReadyLabel);
	if (ReadyButton) ReadyButton->SetIsEnabled(Data.bReadyEnabled);
	if (StartGameButton)
	{
		StartGameButton->SetIsEnabled(Data.bStartEnabled);
		StartGameButton->SetVisibility(Data.bShowStart ? ESlateVisibility::Visible : ESlateVisibility::Collapsed);
	}
	if (InviteFriendsButton)
	{
		InviteFriendsButton->SetIsEnabled(Data.bCanInvite);
		InviteFriendsButton->SetToolTipText(Data.InviteHint);
	}
	if (CopyRoomCodeButton) CopyRoomCodeButton->SetIsEnabled(Data.bCanCopyRoomCode);
	const auto& Members = Data.Members;
	while (PlayerList->GetChildrenCount() > Members.Num())
		PlayerList->RemoveChildAt(PlayerList->GetChildrenCount() - 1);
	for (int32 Index = 0; Index < Members.Num(); ++Index)
	{
		UASLobbyPartyMemberWidget* Row = Cast<UASLobbyPartyMemberWidget>(PlayerList->GetChildAt(Index));
		if (!Row)
		{
			Row = PlayerRowClass ? CreateWidget<UASLobbyPartyMemberWidget>(this, PlayerRowClass) : nullptr;
			if (!Row) return;
			CastChecked<UScrollBoxSlot>(PlayerList->AddChild(Row))->SetPadding(PlayerRowPadding);
		}
		Row->SetMember(Members[Index]);
	}
}
