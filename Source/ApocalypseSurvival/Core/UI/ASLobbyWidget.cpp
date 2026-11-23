#include "Core/UI/ASLobbyWidget.h"
#include "Core/Framework/ASPrivateLobbyGameMode.h"
#include "InputCoreTypes.h"
#include "Components/Border.h"
#include "Components/Button.h"
#include "Components/TextBlock.h"
#include "Components/CanvasPanel.h"
#include "Components/CanvasPanelSlot.h"
#include "Components/HorizontalBox.h"
#include "Components/HorizontalBoxSlot.h"
#include "Components/ScrollBox.h"
#include "Components/ScrollBoxSlot.h"
#include "Components/Spacer.h"
#include "Components/VerticalBox.h"
#include "Components/VerticalBoxSlot.h"
#include "Blueprint/WidgetTree.h"
#include "Core/Framework/ASLobbyPlayerController.h"
#include "Engine/World.h"
#include "GameFramework/PlayerState.h"
#include "Core/Framework/ASSessionSubsystem.h"
#include "Engine/GameInstance.h"
#include "Core/UI/ASLeaveRoomConfirmationWidget.h"
#include "Core/UI/ASLobbyPartyHUDWidget.h"
#include "Core/UI/ASMatchmakingStyle.h"
#include "Core/UI/ASUIManagerSubsystem.h"
#include "Core/UI/ViewModels/ASLobbyViewModel.h"
#include "Engine/LocalPlayer.h"
#include "Items/UI/ASMenuStyle.h"
#include "Modules/Persistence/ASPlayerProfileComponent.h"
#include "TimerManager.h"

void UASLobbyWidget::NativeOnInitialized()
{
	Super::NativeOnInitialized();
	if (WidgetTree->RootWidget) return;

	using namespace ASMatchmakingStyle;
	auto MakeText = [this](const FText& Text, int32 Size, FLinearColor Color, bool bBold, FName Name = NAME_None)
	{
		UTextBlock* Label = WidgetTree->ConstructWidget<UTextBlock>(UTextBlock::StaticClass(), Name);
		Label->SetText(Text);
		ASMenuStyle::StyleText(Label, Size, Color, bBold);
		return Label;
	};
	auto MakeButton = [this, &MakeText](FName Name, const FText& Label, bool bPrimary)
	{
		UButton* Button = WidgetTree->ConstructWidget<UButton>(UButton::StaticClass(), Name);
		StyleButton(Button, bPrimary);
		Button->SetContent(MakeText(Label, 26, bPrimary ? AccentText : BodyText, true));
		return Button;
	};

	const FSlateChildSize Fill(ESlateSizeRule::Fill);
	UBorder* Background = WidgetTree->ConstructWidget<UBorder>();
	Background->SetBrushColor(WindowBackground);
	Background->SetPadding(FMargin(32.f));
	WidgetTree->RootWidget = Background;
	UVerticalBox* Layout = WidgetTree->ConstructWidget<UVerticalBox>();
	Background->SetContent(Layout);

	UHorizontalBox* Header = WidgetTree->ConstructWidget<UHorizontalBox>();
	Layout->AddChildToVerticalBox(Header)->SetPadding(FMargin(0.f, 0.f, 0.f, 22.f));
	UHorizontalBoxSlot* TitleSlot = Header->AddChildToHorizontalBox(
		MakeText(NSLOCTEXT("Matchmaking", "LobbyTitle", "대기실"), 34, BodyText, true));
	TitleSlot->SetSize(Fill);
	TitleSlot->SetVerticalAlignment(VAlign_Center);
	RoomCodeText = MakeText(FText::GetEmpty(), 26, Accent, true, TEXT("RoomCodeText"));
	Header->AddChildToHorizontalBox(RoomCodeText)->SetVerticalAlignment(VAlign_Center);

	UHorizontalBox* Body = WidgetTree->ConstructWidget<UHorizontalBox>();
	Layout->AddChildToVerticalBox(Body)->SetSize(Fill);
	UBorder* PlayersPanel = WidgetTree->ConstructWidget<UBorder>();
	PlayersPanel->SetBrushColor(PanelBackground);
	PlayersPanel->SetPadding(FMargin(30.f));
	UHorizontalBoxSlot* PlayersSlot = Body->AddChildToHorizontalBox(PlayersPanel);
	FSlateChildSize PlayersSize = Fill;
	PlayersSize.Value = 1.65f;
	PlayersSlot->SetSize(PlayersSize);
	PlayersSlot->SetPadding(FMargin(0.f, 0.f, 24.f, 0.f));
	UVerticalBox* Players = WidgetTree->ConstructWidget<UVerticalBox>();
	PlayersPanel->SetContent(Players);
	Players->AddChildToVerticalBox(MakeText(NSLOCTEXT("Matchmaking", "LobbyPlayers", "참가자"), 32, BodyText, true))
		->SetPadding(FMargin(0.f, 0.f, 0.f, 22.f));
	PlayerList = WidgetTree->ConstructWidget<UScrollBox>(UScrollBox::StaticClass(), TEXT("PlayerList"));
	PlayerList->SetClipping(EWidgetClipping::ClipToBounds);
	Players->AddChildToVerticalBox(PlayerList)->SetSize(Fill);

	UBorder* ActionsPanel = WidgetTree->ConstructWidget<UBorder>();
	ActionsPanel->SetBrushColor(PanelBackground);
	ActionsPanel->SetPadding(FMargin(30.f));
	Body->AddChildToHorizontalBox(ActionsPanel)->SetSize(Fill);
	UVerticalBox* Actions = WidgetTree->ConstructWidget<UVerticalBox>();
	ActionsPanel->SetContent(Actions);
	Actions->AddChildToVerticalBox(MakeText(NSLOCTEXT("Matchmaking", "LobbyStatus", "준비 상태"), 32, BodyText, true))
		->SetPadding(FMargin(0.f, 0.f, 0.f, 16.f));
	LobbyStatusText = MakeText(FText::GetEmpty(), 24, SecondaryText, false, TEXT("LobbyStatusText"));
	LobbyStatusText->SetAutoWrapText(true);
	Actions->AddChildToVerticalBox(LobbyStatusText)->SetPadding(FMargin(0.f, 0.f, 0.f, 22.f));

	ReadyButton = MakeButton(TEXT("ReadyButton"), FText::GetEmpty(), false);
	ReadyButtonLabel = CastChecked<UTextBlock>(ReadyButton->GetContent());
	Actions->AddChildToVerticalBox(ReadyButton)->SetPadding(FMargin(0.f, 0.f, 0.f, 12.f));
	StartGameButton = MakeButton(TEXT("StartGameButton"), NSLOCTEXT("Matchmaking", "LobbyStart", "게임 시작"), true);
	Actions->AddChildToVerticalBox(StartGameButton)->SetPadding(FMargin(0.f, 0.f, 0.f, 12.f));
	InviteFriendsButton = MakeButton(TEXT("InviteFriendsButton"), NSLOCTEXT("Matchmaking", "LobbyInvite", "Steam 친구 초대"), false);
	Actions->AddChildToVerticalBox(InviteFriendsButton);

	Actions->AddChildToVerticalBox(WidgetTree->ConstructWidget<USpacer>())->SetSize(Fill);
	LeaveRoomButton = MakeButton(TEXT("LeaveRoomButton"), NSLOCTEXT("Matchmaking", "LobbyLeave", "방 나가기"), false);
	Actions->AddChildToVerticalBox(LeaveRoomButton)->SetPadding(FMargin(0.f, 22.f, 0.f, 0.f));
}

void UASLobbyWidget::NativeConstruct()
{
	if (!LobbyViewModel) LobbyViewModel = NewObject<UASLobbyViewModel>(this);
	Super::NativeConstruct();
	if (PlayerList && !PartyViewModel) PartyViewModel = NewObject<UASLobbyPartyViewModel>(this);
	if (AASPrivateLobbyGameMode::IsPrivateLobby(GetWorld())) SetIsFocusable(true);
	if (!RoomCodeText)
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
	if (!InviteFriendsButton)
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
		World->GameStateSetEvent.RemoveAll(this);
	}
	if (BoundState) BoundState->OnLobbyStateChanged.RemoveDynamic(this, &ThisClass::HandleLobbyUpdated);
	if (BoundProfile) BoundProfile->OnProfileChanged.RemoveDynamic(this, &ThisClass::HandleLobbyUpdated);
	if (ReadyButton) ReadyButton->OnClicked.RemoveDynamic(this, &ThisClass::ToggleReady);
	if (StartGameButton) StartGameButton->OnClicked.RemoveDynamic(this, &ThisClass::RequestStartGame);
	if (LeaveRoomButton) LeaveRoomButton->OnClicked.RemoveDynamic(this, &ThisClass::LeaveRoom);
	if (InviteFriendsButton) InviteFriendsButton->OnClicked.RemoveDynamic(this, &ThisClass::InviteFriends);
	Super::NativeDestruct();
}

void UASLobbyWidget::NativeTick(const FGeometry& MyGeometry, const float InDeltaTime)
{
	Super::NativeTick(MyGeometry, InDeltaTime);
	BindLocalProfile();
	if (!InviteFriendsButton) return;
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
	if ((!Sessions || !Sessions->ShowInviteFriendsUI()) && LobbyStatusText)
	{
		LobbyStatusText->SetText(FText::FromString(TEXT("초대 창을 열지 못했습니다. Steam 로그인 및 게임 내 오버레이 설정을 확인해 주세요.")));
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
	LeaveConfirmation = CreateWidget<UASLeaveRoomConfirmationWidget>(GetOwningPlayer());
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
		if (ReadyButtonLabel) ReadyButtonLabel->SetText(LobbyViewModel->GetReadyLabel());
		if (StartGameButton)
		{
			StartGameButton->SetIsEnabled(LobbyViewModel->IsStartEnabled());
			StartGameButton->SetVisibility(LobbyViewModel->GetStartVisibility());
		}
		if (PlayerListText) PlayerListText->SetText(LobbyViewModel->GetPlayerListText());
		if (LobbyStatusText) LobbyStatusText->SetText(LobbyViewModel->GetLobbyStatusText());
	}
	RefreshPlayerList();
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

	const auto& Members = PartyViewModel->Presentation.Members;
	while (PlayerList->GetChildrenCount() > Members.Num())
		PlayerList->RemoveChildAt(PlayerList->GetChildrenCount() - 1);
	for (int32 Index = 0; Index < Members.Num(); ++Index)
	{
		UASLobbyPartyMemberWidget* Row = Cast<UASLobbyPartyMemberWidget>(PlayerList->GetChildAt(Index));
		if (!Row)
		{
			Row = CreateWidget<UASLobbyPartyMemberWidget>(GetOwningPlayer());
			if (!Row) return;
			CastChecked<UScrollBoxSlot>(PlayerList->AddChild(Row))->SetPadding(FMargin(0.f, 0.f, 8.f, 10.f));
		}
		Row->SetMember(Members[Index]);
	}
}
