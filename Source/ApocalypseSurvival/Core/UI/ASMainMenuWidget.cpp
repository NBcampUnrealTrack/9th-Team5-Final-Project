#include "Core/UI/ASMainMenuWidget.h"
#include "Core/Settings/ASFrontendSettings.h"
#include "Core/Framework/ASPrivateLobbyGameMode.h"
#include "Core/Framework/ASLobbyPlayerController.h"
#include "Core/UI/ViewModels/ASCreateRoomViewModel.h"
#include "InputCoreTypes.h"

#include "Core/Framework/ASSessionSubsystem.h"
#include "Engine/GameInstance.h"
#include "Components/TextBlock.h"
#include "Components/Button.h"
#include "Components/CheckBox.h"
#include "Components/EditableTextBox.h"
#include "Components/CanvasPanel.h"
#include "Components/CanvasPanelSlot.h"
#include "Blueprint/WidgetTree.h"
#include "Components/WidgetSwitcher.h"
#include "Core/UI/ASJoinRoomWidget.h"
#include "Engine/World.h"
#include "TimerManager.h"

void UASMainMenuWidget::NativeConstruct()
{
	Super::NativeConstruct();
	if (AASPrivateLobbyGameMode::IsPrivateLobby(GetWorld())) SetIsFocusable(true);
	if (!ConnectionStatusText)
	{
		if (UCanvasPanel* Canvas = Cast<UCanvasPanel>(GetRootWidget()))
		{
			ConnectionStatusText = WidgetTree->ConstructWidget<UTextBlock>(UTextBlock::StaticClass(), TEXT("ConnectionStatusText"));
			ConnectionStatusText->SetAutoWrapText(true);
			ConnectionStatusText->SetColorAndOpacity(FSlateColor(FLinearColor(1.0f, 0.6f, 0.4f)));
			ConnectionStatusText->SetVisibility(ESlateVisibility::HitTestInvisible);
			UCanvasPanelSlot* StatusSlot = Canvas->AddChildToCanvas(ConnectionStatusText);
			StatusSlot->SetAnchors(FAnchors(0.0f, 0.0f, 1.0f, 0.0f));
			StatusSlot->SetOffsets(FMargin(24.0f, 20.0f, 24.0f, 80.0f));
			StatusSlot->SetZOrder(10);
		}
	}
	if (ScreenSwitcher)
	{
		ScreenSwitcher->RemoveAllFieldValueChangedDelegates(this);
		ScreenSwitcher->AddFieldValueChangedDelegate(UWidgetSwitcher::FFieldNotificationClassDescriptor::ActiveWidgetIndex,
			INotifyFieldValueChanged::FFieldValueChangedDelegate::CreateWeakLambda(this,
				[this](UObject*, UE::FieldNotification::FFieldId) { SearchActiveJoinRoom(); }));
	}

	if (ScreenSwitcher)
	{
		for (int32 Index = 0; Index < ScreenSwitcher->GetChildrenCount(); ++Index)
		{
			UUserWidget* Panel = Cast<UUserWidget>(ScreenSwitcher->GetChildAt(Index));
			UButton* Button = Panel ? Cast<UButton>(Panel->GetWidgetFromName(TEXT("CreateRoomButton"))) : nullptr;
			if (!Button) continue;
			CreateRoomPanel = Panel;
			CreateRoomValidationButton = Button;
			Button->OnClicked.AddUniqueDynamic(this, &ThisClass::ValidateRoomInput);
			break;
		}
	}
	if (!CreateRoomViewModel) CreateRoomViewModel = NewObject<UASCreateRoomViewModel>(this);
	CreateRoomViewModel->AddFieldValueChangedDelegate(UASCreateRoomViewModel::FFieldNotificationClassDescriptor::Presentation,
		INotifyFieldValueChanged::FFieldValueChangedDelegate::CreateWeakLambda(this,
			[this](UObject*, UE::FieldNotification::FFieldId) { ApplyHostingPresentation(); }));
	CreateRoomViewModel->OnHostedInPlace.AddUObject(this, &ThisClass::OpenHostedRoom);
	CreateRoomViewModel->OnHostFailed.AddUObject(this, &ThisClass::FailHosting);
	UGameInstance* Instance = GetGameInstance();
	CreateRoomViewModel->Initialize(Instance ? Instance->GetSubsystem<UASSessionSubsystem>() : nullptr, GetRoomCapacity(),
		LobbyMapPath.IsEmpty() ? GetDefault<UASFrontendSettings>()->LobbyMap.ToSoftObjectPath().GetLongPackageName() : LobbyMapPath,
		AASPrivateLobbyGameMode::IsPrivateLobby(GetWorld()), ConnectionStatusText != nullptr);
	ApplyHostingPresentation();
	SearchActiveJoinRoom();
}

void UASMainMenuWidget::NativeDestruct()
{
	if (GetWorld()) GetWorld()->GetTimerManager().ClearTimer(JoinRoomSearchTimer);
	if (CreateRoomValidationButton) CreateRoomValidationButton->OnClicked.RemoveDynamic(this, &ThisClass::ValidateRoomInput);
	if (ScreenSwitcher) ScreenSwitcher->RemoveAllFieldValueChangedDelegates(this);
	if (CreateRoomViewModel)
	{
		CreateRoomViewModel->RemoveAllFieldValueChangedDelegates(this);
		CreateRoomViewModel->OnHostedInPlace.RemoveAll(this);
		CreateRoomViewModel->OnHostFailed.RemoveAll(this);
		CreateRoomViewModel->Shutdown();
	}

	Super::NativeDestruct();
}

void UASMainMenuWidget::SearchActiveJoinRoom()
{
	if (!GetWorld()) return;
	GetWorld()->GetTimerManager().ClearTimer(JoinRoomSearchTimer);
	// Field notification can run before the switcher's Slate child has changed.
	JoinRoomSearchTimer = GetWorld()->GetTimerManager().SetTimerForNextTick(FTimerDelegate::CreateWeakLambda(this, [this]()
	{
		UASJoinRoomWidget* JoinPanel = ScreenSwitcher ? Cast<UASJoinRoomWidget>(ScreenSwitcher->GetActiveWidget()) : nullptr;
		if (JoinPanel) JoinPanel->SearchRooms();
	}));
}

int32 UASMainMenuWidget::GetRoomCapacity() const
{
	return FMath::Clamp(PublicConnections, 2, UASSessionSubsystem::MaxRoomPlayers);
}

void UASMainMenuWidget::HostRoom(const FString& RoomName, bool bUsePassword, const FString& Password)
{
	if (CreateRoomViewModel) CreateRoomViewModel->HostRoom(RoomName, bUsePassword, Password);
}

void UASMainMenuWidget::OpenHostedRoom()
{
	if (auto* Player = GetOwningPlayer<AASLobbyPlayerController>())
	{
		Player->CloseMatchmaking();
		Player->OpenMatchmaking();
	}
}

void UASMainMenuWidget::CloseMatchmaking()
{
	if (AASPrivateLobbyGameMode::IsPrivateLobby(GetWorld()) && !bIsHosting)
		if (auto* Player = GetOwningPlayer<AASLobbyPlayerController>()) Player->CloseMatchmaking();
}

FReply UASMainMenuWidget::NativeOnKeyDown(const FGeometry& Geometry, const FKeyEvent& Event)
{
	if (Event.GetKey() == EKeys::Escape && AASPrivateLobbyGameMode::IsPrivateLobby(GetWorld()))
	{
		CloseMatchmaking();
		return FReply::Handled();
	}
	return Super::NativeOnKeyDown(Geometry, Event);
}

void UASMainMenuWidget::FailHosting(const FText& Message)
{
	OnHostRoomFailed(Message);
}

void UASMainMenuWidget::ApplyHostingPresentation()
{
	const FASCreateRoomPresentation& State = CreateRoomViewModel->Presentation;
	bIsHosting = State.bIsHosting;
	if (!ConnectionStatusText) return;
	ConnectionStatusText->SetText(State.Notice);
	ConnectionStatusText->SetVisibility(State.Notice.IsEmpty() ? ESlateVisibility::Collapsed : ESlateVisibility::HitTestInvisible);
}

void UASMainMenuWidget::ValidateRoomInput()
{
	UUserWidget* Panel = CreateRoomPanel.Get();
	if (!Panel || !CreateRoomViewModel) return;
	const UEditableTextBox* Name = Cast<UEditableTextBox>(Panel->GetWidgetFromName(TEXT("RoomNameTextBox")));
	const UCheckBox* UsePassword = Cast<UCheckBox>(Panel->GetWidgetFromName(TEXT("PasswordCheckBox")));
	const UEditableTextBox* Password = Cast<UEditableTextBox>(Panel->GetWidgetFromName(TEXT("PasswordTextBox")));
	if (Name) CreateRoomViewModel->ValidateRoomForm(Name->GetText().ToString(), UsePassword && UsePassword->IsChecked() && Password,
		Password ? Password->GetText().ToString() : FString());
}
