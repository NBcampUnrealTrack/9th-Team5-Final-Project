#include "Core/UI/ASMatchmakingBrowserWidget.h"

#include "Components/Button.h"
#include "Components/CheckBox.h"
#include "Components/EditableTextBox.h"
#include "Components/HorizontalBox.h"
#include "Components/TextBlock.h"
#include "Components/WidgetSwitcher.h"
#include "Core/Framework/ASSessionSubsystem.h"
#include "Core/UI/ViewModels/ASCreateRoomViewModel.h"

void UASMatchmakingBrowserWidget::NativeOnInitialized()
{
	Super::NativeOnInitialized();
	BackButton->OnClicked.AddUniqueDynamic(this, &ThisClass::ShowHome);
	CreateBackButton->OnClicked.AddUniqueDynamic(this, &ThisClass::ShowHome);
	OpenCreateButton->OnClicked.AddUniqueDynamic(this, &ThisClass::ShowCreate);
	OpenJoinButton->OnClicked.AddUniqueDynamic(this, &ThisClass::ShowJoin);
	CreateButton->OnClicked.AddUniqueDynamic(this, &ThisClass::CreateRoom);
	RequirePassword->OnCheckStateChanged.AddUniqueDynamic(this, &ThisClass::UpdatePasswordInput);
	RoomCapacityText->SetText(FText::Format(NSLOCTEXT("Matchmaking", "LobbyCapacity", "최대 {0}명 (호스트 포함)"), FText::AsNumber(GetRoomCapacity())));
	UpdatePasswordInput(RequirePassword->IsChecked());
	ShowHome();
}

void UASMatchmakingBrowserWidget::ShowHome()
{
	if (bIsHosting) return;
	const UWidget* PreviousPage = ScreenSwitcher->GetActiveWidget();
	PageHeader->SetVisibility(ESlateVisibility::Collapsed);
	BackButton->SetVisibility(ESlateVisibility::Collapsed);
	ScreenSwitcher->SetActiveWidget(HomePage);
	if (APlayerController* Player = GetOwningPlayer())
	{
		if (PreviousPage == CreateRoomPage) OpenCreateButton->SetUserFocus(Player);
		else if (PreviousPage == JoinRoomPage) OpenJoinButton->SetUserFocus(Player);
	}
}

bool UASMatchmakingBrowserWidget::HandleBackRequest()
{
	if (ScreenSwitcher->GetActiveWidget() == HomePage) return false;
	ShowHome();
	return true;
}

void UASMatchmakingBrowserWidget::ShowJoin()
{
	if (bIsHosting) return;
	PageTitle->SetText(NSLOCTEXT("Matchmaking", "JoinAction", "방 참가"));
	BackButton->SetVisibility(ESlateVisibility::Visible);
	PageHeader->SetVisibility(ESlateVisibility::Visible);
	ScreenSwitcher->SetActiveWidget(JoinRoomPage);
	if (APlayerController* Player = GetOwningPlayer()) BackButton->SetUserFocus(Player);
}

void UASMatchmakingBrowserWidget::ShowCreate()
{
	if (bIsHosting) return;
	PageTitle->SetText(NSLOCTEXT("Matchmaking", "CreateLobbyAction", "로비 만들기"));
	BackButton->SetVisibility(ESlateVisibility::Collapsed);
	PageHeader->SetVisibility(ESlateVisibility::Visible);
	ScreenSwitcher->SetActiveWidget(CreateRoomPage);
	if (APlayerController* Player = GetOwningPlayer()) RoomName->SetUserFocus(Player);
}

void UASMatchmakingBrowserWidget::CreateRoom()
{
	HostRoom(RoomName->GetText().ToString(), RequirePassword->IsChecked(), RoomPassword->GetText().ToString());
}

void UASMatchmakingBrowserWidget::UpdatePasswordInput(bool bIsChecked)
{
	RoomPassword->SetVisibility(bIsChecked ? ESlateVisibility::Visible : ESlateVisibility::Collapsed);
	if (!bIsChecked) RoomPassword->SetText(FText::GetEmpty());
}

void UASMatchmakingBrowserWidget::ApplyHostingPresentation()
{
	Super::ApplyHostingPresentation();
	if (!CreateButton) return;
	CreateButton->SetIsEnabled(!bIsHosting);
	CreateButtonLabel->SetText(CreateRoomViewModel->Presentation.SubmitLabel);
	RoomName->SetIsReadOnly(bIsHosting);
	RoomPassword->SetIsReadOnly(bIsHosting);
	RequirePassword->SetIsEnabled(!bIsHosting);
	BackButton->SetIsEnabled(!bIsHosting);
	CreateBackButton->SetIsEnabled(!bIsHosting);
}

void UASMatchmakingRoomRow::NativeOnInitialized()
{
	Super::NativeOnInitialized();
	UnselectedStyle = Button->GetStyle();
	Button->OnClicked.AddUniqueDynamic(this, &ThisClass::Select);
}

void UASMatchmakingRoomRow::SetRoom(const FASSessionSearchResult& Room)
{
	ResultIndex = Room.Index;
	const bool bFull = Room.CurrentPlayers >= Room.MaxPlayers;
	const FText Name = FText::FromString(Room.RoomName);
	const FText Capacity = FText::Format(NSLOCTEXT("Matchmaking", "RoomCapacity", "{0} / {1}"), Room.CurrentPlayers, Room.MaxPlayers);
	const FText Access = bFull ? NSLOCTEXT("Matchmaking", "Full", "가득 참")
		: Room.bRequiresPassword ? NSLOCTEXT("Matchmaking", "PasswordRequired", "비밀번호 필요")
		: NSLOCTEXT("Matchmaking", "Open", "바로 참가");
	RoomNameText->SetText(Name);
	CapacityText->SetText(Capacity);
	AccessText->SetText(Access);
	SetSelected(false);
}

void UASMatchmakingRoomRow::SetSelected(bool bSelected)
{
	Button->SetStyle(bSelected ? SelectedStyle : UnselectedStyle);
}

void UASMatchmakingRoomRow::Select()
{
	OnSelected.ExecuteIfBound(ResultIndex);
}
