#include "Core/UI/ASJoinRoomWidget.h"
#include "Components/Button.h"
#include "Components/ComboBoxString.h"
#include "Components/ScrollBox.h"
#include "Components/ScrollBoxSlot.h"
#include "Components/TextBlock.h"
#include "Engine/GameInstance.h"
#include "Components/EditableTextBox.h"
#include "Blueprint/WidgetTree.h"
#include "Components/Border.h"
#include "Components/CanvasPanel.h"
#include "Components/CanvasPanelSlot.h"
#include "Components/VerticalBox.h"
#include "Components/VerticalBoxSlot.h"
#include "Core/UI/ASMatchmakingBrowserWidget.h"
#include "Core/UI/ViewModels/ASJoinRoomViewModel.h"

void UASJoinRoomWidget::NativeConstruct()
{
	Super::NativeConstruct();
	EnsureRoomCodeControls();
	if (!JoinRoomViewModel) JoinRoomViewModel = NewObject<UASJoinRoomViewModel>(this);
	JoinRoomViewModel->AddFieldValueChangedDelegate(UASJoinRoomViewModel::FFieldNotificationClassDescriptor::VisibleRoomPositions,
		INotifyFieldValueChanged::FFieldValueChangedDelegate::CreateWeakLambda(this,
			[this](UObject*, UE::FieldNotification::FFieldId) { RefreshRoomList(); }));
	JoinRoomViewModel->AddFieldValueChangedDelegate(UASJoinRoomViewModel::FFieldNotificationClassDescriptor::Presentation,
		INotifyFieldValueChanged::FFieldValueChangedDelegate::CreateWeakLambda(this,
			[this](UObject*, UE::FieldNotification::FFieldId) { ApplyPresentation(); }));
	JoinRoomViewModel->OnRoomListUpdated.AddUObject(this, &ThisClass::OnRoomListUpdated);
	JoinRoomViewModel->OnPasswordRequired.AddWeakLambda(this, [this]()
	{
		if (PasswordTextBox) PasswordTextBox->SetKeyboardFocus();
	});
	if (SearchRoomsButton) SearchRoomsButton->OnClicked.AddUniqueDynamic(this, &ThisClass::SearchRooms);
	if (JoinRoomButton) JoinRoomButton->OnClicked.AddUniqueDynamic(this, &ThisClass::JoinSelectedRoom);
	if (JoinByCodeButton) JoinByCodeButton->OnClicked.AddUniqueDynamic(this, &ThisClass::JoinRoomByCode);
	if (RoomComboBox) RoomComboBox->OnSelectionChanged.AddUniqueDynamic(this, &ThisClass::HandleRoomSelectionChanged);
	if (FilterTextBox) FilterTextBox->OnTextChanged.AddUniqueDynamic(this, &ThisClass::HandleFilterChanged);
	if (PasswordTextBox)
	{
		PasswordTextBox->SetIsPassword(true);
		if (!RoomList) PasswordTextBox->SetHintText(NSLOCTEXT("Matchmaking", "PasswordHint", "비밀번호 · 숫자 4자리"));
		PasswordTextBox->OnTextChanged.AddUniqueDynamic(this, &ThisClass::HandlePasswordChanged);
	}
	if (RoomCodeTextBox)
	{
		if (!RoomList) RoomCodeTextBox->SetHintText(NSLOCTEXT("Matchmaking", "RoomCodeHint", "방 코드 · 숫자 6자리"));
		RoomCodeTextBox->OnTextChanged.AddUniqueDynamic(this, &ThisClass::HandleRoomCodeChanged);
	}
	UGameInstance* Instance = GetGameInstance();
	JoinRoomViewModel->Initialize(Instance ? Instance->GetSubsystem<UASSessionSubsystem>() : nullptr, RoomList != nullptr, CodePasswordTextBox != nullptr);
	if (RoomCodeTextBox) HandleRoomCodeChanged(RoomCodeTextBox->GetText());
	ApplyPresentation();
}

void UASJoinRoomWidget::EnsureRoomCodeControls()
{
	if (RoomCodeTextBox && JoinByCodeButton) return;
	UCanvasPanel* Canvas = Cast<UCanvasPanel>(GetRootWidget());
	if (!Canvas) return;
	UBorder* Panel = WidgetTree->ConstructWidget<UBorder>();
	Panel->SetBrushColor(FLinearColor(0.04f, 0.06f, 0.10f, 0.95f));
	Panel->SetPadding(FMargin(20));
	UCanvasPanelSlot* PanelSlot = Canvas->AddChildToCanvas(Panel);
	PanelSlot->SetAnchors(FAnchors(1, 0.5f));
	PanelSlot->SetAlignment(FVector2D(1, 0.5f));
	PanelSlot->SetPosition(FVector2D(-24, 0));
	PanelSlot->SetSize(FVector2D(340, 300));
	PanelSlot->SetZOrder(10);
	UVerticalBox* Layout = WidgetTree->ConstructWidget<UVerticalBox>();
	Panel->SetContent(Layout);
	UTextBlock* Title = WidgetTree->ConstructWidget<UTextBlock>();
	Title->SetText(FText::FromString(TEXT("방 코드로 참가")));
	Layout->AddChildToVerticalBox(Title)->SetPadding(FMargin(0, 0, 0, 12));
	if (!RoomCodeTextBox)
	{
		RoomCodeTextBox = WidgetTree->ConstructWidget<UEditableTextBox>(UEditableTextBox::StaticClass(), TEXT("RoomCodeTextBox"));
		Layout->AddChildToVerticalBox(RoomCodeTextBox)->SetPadding(FMargin(0, 0, 0, 12));
	}
	CodePasswordTextBox = WidgetTree->ConstructWidget<UEditableTextBox>();
	CodePasswordTextBox->SetIsPassword(true);
	CodePasswordTextBox->SetHintText(FText::FromString(TEXT("비밀번호 방만 입력 (숫자 4자리)")));
	Layout->AddChildToVerticalBox(CodePasswordTextBox)->SetPadding(FMargin(0, 0, 0, 12));
	if (!JoinByCodeButton)
	{
		JoinByCodeButton = WidgetTree->ConstructWidget<UButton>(UButton::StaticClass(), TEXT("JoinByCodeButton"));
		UTextBlock* Label = WidgetTree->ConstructWidget<UTextBlock>();
		Label->SetText(FText::FromString(TEXT("코드로 참가")));
		Label->SetColorAndOpacity(FSlateColor(FLinearColor::Black));
		Label->SetMargin(FMargin(8));
		JoinByCodeButton->SetContent(Label);
		Layout->AddChildToVerticalBox(JoinByCodeButton)->SetPadding(FMargin(0, 0, 0, 12));
	}
	CodeStatusText = WidgetTree->ConstructWidget<UTextBlock>();
	CodeStatusText->SetAutoWrapText(true);
	Layout->AddChildToVerticalBox(CodeStatusText);
}

void UASJoinRoomWidget::NativeDestruct()
{
	if (JoinRoomViewModel)
	{
		JoinRoomViewModel->RemoveAllFieldValueChangedDelegates(this);
		JoinRoomViewModel->OnRoomListUpdated.RemoveAll(this);
		JoinRoomViewModel->OnPasswordRequired.RemoveAll(this);
		JoinRoomViewModel->Shutdown();
	}
	if (SearchRoomsButton) SearchRoomsButton->OnClicked.RemoveDynamic(this, &ThisClass::SearchRooms);
	if (JoinRoomButton) JoinRoomButton->OnClicked.RemoveDynamic(this, &ThisClass::JoinSelectedRoom);
	if (JoinByCodeButton) JoinByCodeButton->OnClicked.RemoveDynamic(this, &ThisClass::JoinRoomByCode);
	if (RoomComboBox) RoomComboBox->OnSelectionChanged.RemoveDynamic(this, &ThisClass::HandleRoomSelectionChanged);
	if (FilterTextBox) FilterTextBox->OnTextChanged.RemoveDynamic(this, &ThisClass::HandleFilterChanged);
	if (PasswordTextBox) PasswordTextBox->OnTextChanged.RemoveDynamic(this, &ThisClass::HandlePasswordChanged);
	if (RoomCodeTextBox) RoomCodeTextBox->OnTextChanged.RemoveDynamic(this, &ThisClass::HandleRoomCodeChanged);
	Super::NativeDestruct();
}

void UASJoinRoomWidget::SearchRooms()
{
	if (JoinRoomViewModel) JoinRoomViewModel->SearchRooms();
}

void UASJoinRoomWidget::JoinSelectedRoom()
{
	if (JoinRoomViewModel) JoinRoom(JoinRoomViewModel->Presentation.SelectedRoomIndex);
}

void UASJoinRoomWidget::JoinRoom(int32 ResultIndex)
{
	if (JoinRoomViewModel)
		JoinRoomViewModel->JoinRoom(ResultIndex, PasswordTextBox ? PasswordTextBox->GetText().ToString() : FString());
}

void UASJoinRoomWidget::JoinRoomByCode()
{
	if (!JoinRoomViewModel || !RoomCodeTextBox) return;
	const UEditableTextBox* PasswordInput = CodePasswordTextBox ? CodePasswordTextBox.Get() : PasswordTextBox.Get();
	JoinRoomViewModel->JoinByCode(RoomCodeTextBox->GetText().ToString(), PasswordInput ? PasswordInput->GetText().ToString() : FString());
}

void UASJoinRoomWidget::HandleRoomCodeChanged(const FText& Text)
{
	const FString Input = Text.ToString();
	JoinRoomViewModel->SetRoomCode(Input);
	if (Input != JoinRoomViewModel->GetRoomCode())
		RoomCodeTextBox->SetText(FText::FromString(JoinRoomViewModel->GetRoomCode()));
}

void UASJoinRoomWidget::HandlePasswordChanged(const FText& Text)
{
	const FString Input = Text.ToString();
	JoinRoomViewModel->SetPassword(Input);
	if (Input != JoinRoomViewModel->GetPassword())
		PasswordTextBox->SetText(FText::FromString(JoinRoomViewModel->GetPassword()));
}

void UASJoinRoomWidget::HandleRoomSelectionChanged(FString SelectedItem, ESelectInfo::Type SelectionType)
{
	if (bUpdatingRoomCombo) return;
	const int32 Position = RoomComboBox->GetSelectedIndex();
	SelectRoom(AvailableRooms.IsValidIndex(Position) ? AvailableRooms[Position].Index : INDEX_NONE);
}

void UASJoinRoomWidget::HandleFilterChanged(const FText& Text)
{
	JoinRoomViewModel->FilterRooms(Text.ToString());
}

void UASJoinRoomWidget::SelectRoom(int32 ResultIndex)
{
	JoinRoomViewModel->SelectRoom(ResultIndex);
}

void UASJoinRoomWidget::RefreshRoomList()
{
	AvailableRooms = JoinRoomViewModel->GetAvailableRooms();
	if (RoomComboBox)
	{
		TGuardValue<bool> UpdatingCombo(bUpdatingRoomCombo, true);
		RoomComboBox->ClearOptions();
		for (const FASSessionSearchResult& Room : AvailableRooms)
		{
			RoomComboBox->AddOption(FString::Printf(TEXT("[%d] %s%s (%d/%d)"), Room.Index,
				Room.bRequiresPassword ? TEXT("[비밀번호] ") : TEXT(""), *Room.RoomName, Room.CurrentPlayers, Room.MaxPlayers));
		}
		if (!AvailableRooms.IsEmpty()) RoomComboBox->SetSelectedIndex(0);
	}
	if (!RoomList) return;
	RoomList->ClearChildren();
	RoomRows.Reset();
	// The browser embeds a join-page template. Read its current Blueprint class defaults.
	const auto* Defaults = GetClass()->GetDefaultObject<UASJoinRoomWidget>();
	for (const int32 Position : JoinRoomViewModel->VisibleRoomPositions)
	{
		const FASSessionSearchResult& Room = AvailableRooms[Position];
		UASMatchmakingRoomRow* Row = Defaults->RoomRowClass ? CreateWidget<UASMatchmakingRoomRow>(this, Defaults->RoomRowClass) : nullptr;
		if (!Row) break;
		Row->SetRoom(Room);
		Row->SetSelected(Room.Index == JoinRoomViewModel->Presentation.SelectedRoomIndex);
		Row->OnSelected.BindUObject(this, &ThisClass::SelectRoom);
		CastChecked<UScrollBoxSlot>(RoomList->AddChild(Row))->SetPadding(Defaults->RoomRowPadding);
		RoomRows.Add(Row);
	}
	RoomList->ScrollToStart();
	const bool bEmpty = RoomRows.IsEmpty();
	RoomList->SetVisibility(bEmpty ? ESlateVisibility::Collapsed : ESlateVisibility::Visible);
	if (EmptyRoomListText)
		EmptyRoomListText->SetVisibility(bEmpty ? ESlateVisibility::HitTestInvisible : ESlateVisibility::Collapsed);
}

void UASJoinRoomWidget::ApplyPresentation()
{
	const FASJoinRoomPresentation& Data = JoinRoomViewModel->Presentation;
	for (UASMatchmakingRoomRow* Row : RoomRows) Row->SetSelected(Row->GetResultIndex() == Data.SelectedRoomIndex);
	if (RoomStatusText) RoomStatusText->SetText(Data.Status);
	if (CodeStatusText) CodeStatusText->SetText(Data.Status);
	if (RoomCountText) RoomCountText->SetText(Data.RoomCount);
	if (EmptyRoomListText) EmptyRoomListText->SetText(Data.EmptyListMessage);
	if (SelectedRoomText) SelectedRoomText->SetText(Data.SelectedRoomName);
	if (PasswordTextBox)
	{
		const FString& Password = JoinRoomViewModel->GetPassword();
		if (PasswordTextBox->GetText().ToString() != Password)
			PasswordTextBox->SetText(FText::FromString(Password));
		PasswordTextBox->SetVisibility(Data.bShowPassword ? ESlateVisibility::Visible : ESlateVisibility::Collapsed);
		PasswordTextBox->SetIsEnabled(Data.bIdle);
	}
	if (SearchRoomsButton) SearchRoomsButton->SetIsEnabled(Data.bIdle);
	if (JoinRoomButton) JoinRoomButton->SetIsEnabled(Data.bCanJoinSelected);
	if (JoinByCodeButton) JoinByCodeButton->SetIsEnabled(Data.bCanJoinByCode);
	if (RoomCodeTextBox) RoomCodeTextBox->SetIsEnabled(Data.bIdle);
	if (CodePasswordTextBox) CodePasswordTextBox->SetIsEnabled(Data.bIdle);
	if (RoomList) RoomList->SetIsEnabled(Data.bIdle);
	if (FilterTextBox) FilterTextBox->SetIsEnabled(Data.bIdle);
}
