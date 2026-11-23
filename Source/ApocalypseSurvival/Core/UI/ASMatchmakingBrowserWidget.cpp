#include "Core/UI/ASMatchmakingBrowserWidget.h"

#include "Blueprint/WidgetTree.h"
#include "Brushes/SlateRoundedBoxBrush.h"
#include "Components/Border.h"
#include "Components/Button.h"
#include "Components/CheckBox.h"
#include "Components/EditableTextBox.h"
#include "Components/HorizontalBox.h"
#include "Components/HorizontalBoxSlot.h"
#include "Components/ScrollBox.h"
#include "Components/SizeBox.h"
#include "Components/Spacer.h"
#include "Components/TextBlock.h"
#include "Components/VerticalBox.h"
#include "Components/VerticalBoxSlot.h"
#include "Components/WidgetSwitcher.h"
#include "Core/UI/ASJoinRoomWidget.h"
#include "Core/UI/ASMatchmakingStyle.h"
#include "Items/UI/ASMenuStyle.h"

void ASMatchmakingStyle::StyleButton(UButton* Button, bool bPrimary, bool bSelected, const FMargin& Padding)
{
	const FLinearColor ControlBackground(.064f, .080f, .095f);
	const FLinearColor Normal = bPrimary ? Accent : bSelected ? FLinearColor(.13f, .135f, .12f) : ControlBackground;
	const FLinearColor Outline = bPrimary || bSelected ? Accent : ControlBorder;
	FButtonStyle Style;
	Style.SetNormal(FSlateRoundedBoxBrush(Normal, 6.f, Outline, 2.f));
	Style.SetHovered(FSlateRoundedBoxBrush(bPrimary ? FLinearColor(1.f, .76f, .42f) : FLinearColor(.12f, .15f, .18f), 6.f, Accent, 2.f));
	Style.SetPressed(FSlateRoundedBoxBrush(bPrimary ? FLinearColor(.72f, .47f, .18f) : PanelBackground, 6.f, Accent, 2.f));
	Style.SetDisabled(FSlateRoundedBoxBrush(bPrimary ? FLinearColor(.46f, .38f, .29f) : PanelBackground, 6.f, ControlBorder, 2.f));
	Style.SetNormalPadding(Padding);
	Style.SetPressedPadding(Padding);
	Button->SetStyle(Style);
	Button->SetBackgroundColor(FLinearColor::White);
}

namespace
{
	using ASMatchmakingStyle::Accent;
	using ASMatchmakingStyle::AccentText;
	using ASMatchmakingStyle::BodyText;
	using ASMatchmakingStyle::ControlBorder;
	using ASMatchmakingStyle::PanelBackground;
	using ASMatchmakingStyle::SecondaryText;
	using ASMatchmakingStyle::WindowBackground;
	constexpr int32 HomePage = 0;
	constexpr int32 CreateRoomPage = 1;
	constexpr int32 JoinRoomPage = 2;
	constexpr float CapacityWidth = 130.f;
	constexpr float AccessWidth = 210.f;

	FSlateChildSize Fill(float Weight = 1.f)
	{
		FSlateChildSize Size(ESlateSizeRule::Fill);
		Size.Value = Weight;
		return Size;
	}

	UTextBlock* MakeText(UWidgetTree* Tree, const FText& Text, int32 Size, FLinearColor Color = BodyText, bool bBold = false, FName Name = NAME_None)
	{
		UTextBlock* Label = Tree->ConstructWidget<UTextBlock>(UTextBlock::StaticClass(), Name);
		Label->SetText(Text);
		ASMenuStyle::StyleText(Label, Size, Color, bBold);
		return Label;
	}

	UButton* MakeButton(UWidgetTree* Tree, const FText& Text, bool bPrimary = false, FName Name = NAME_None, int32 FontSize = 26)
	{
		UButton* Button = Tree->ConstructWidget<UButton>(UButton::StaticClass(), Name);
		ASMatchmakingStyle::StyleButton(Button, bPrimary);
		Button->SetContent(MakeText(Tree, Text, FontSize, bPrimary ? AccentText : BodyText, true));
		return Button;
	}

	UEditableTextBox* MakeInput(UWidgetTree* Tree, const FText& Hint)
	{
		UEditableTextBox* Input = Tree->ConstructWidget<UEditableTextBox>();
		Input->SetHintText(Hint);
		FEditableTextBoxStyle Style = Input->GetWidgetStyle();
		Style.TextStyle.Font.Size = 26;
		Style.TextStyle.SetColorAndOpacity(FSlateColor(BodyText));
		Style.SetForegroundColor(FSlateColor(BodyText));
		Style.SetFocusedForegroundColor(FSlateColor(BodyText));
		Style.SetReadOnlyForegroundColor(FSlateColor(SecondaryText));
		Style.SetBackgroundColor(FSlateColor(FLinearColor::White));
		Style.SetBackgroundImageNormal(FSlateRoundedBoxBrush(WindowBackground, 6.f, ControlBorder, 2.f));
		Style.SetBackgroundImageHovered(FSlateRoundedBoxBrush(PanelBackground, 6.f, ControlBorder, 2.f));
		Style.SetBackgroundImageFocused(FSlateRoundedBoxBrush(WindowBackground, 6.f, Accent, 2.f));
		Style.SetBackgroundImageReadOnly(Style.BackgroundImageNormal);
		Style.SetPadding(FMargin(14.f, 10.f));
		Input->SetWidgetStyle(Style);
		return Input;
	}

	UBorder* MakePanel(UWidgetTree* Tree, UWidget* Content, FMargin Padding)
	{
		UBorder* Panel = Tree->ConstructWidget<UBorder>();
		Panel->SetBrushColor(PanelBackground);
		Panel->SetPadding(Padding);
		Panel->SetContent(Content);
		return Panel;
	}

	void AddRoomColumns(UWidgetTree* Tree, UHorizontalBox* Line, UTextBlock* Name, UTextBlock* Capacity, UTextBlock* Access)
	{
		Name->SetClipping(EWidgetClipping::ClipToBounds);
		Name->SetTextOverflowPolicy(ETextOverflowPolicy::Ellipsis);
		UHorizontalBoxSlot* NameSlot = Line->AddChildToHorizontalBox(Name);
		NameSlot->SetSize(FSlateChildSize(ESlateSizeRule::Fill));
		NameSlot->SetVerticalAlignment(VAlign_Center);
		NameSlot->SetPadding(FMargin(0.f, 0.f, 16.f, 0.f));
		auto AddColumn = [Tree, Line](UTextBlock* Label, float Width)
		{
			USizeBox* Column = Tree->ConstructWidget<USizeBox>();
			Column->SetWidthOverride(Width);
			Column->SetContent(Label);
			Line->AddChildToHorizontalBox(Column)->SetVerticalAlignment(VAlign_Center);
		};
		AddColumn(Capacity, CapacityWidth);
		AddColumn(Access, AccessWidth);
	}
}

void UASMatchmakingBrowserWidget::NativeOnInitialized()
{
	Super::NativeOnInitialized();
	if (WidgetTree->RootWidget) return;

	UVerticalBox* Layout = WidgetTree->ConstructWidget<UVerticalBox>();
	UBorder* Background = MakePanel(WidgetTree, Layout, FMargin(32.f));
	Background->SetBrushColor(WindowBackground);
	WidgetTree->RootWidget = Background;

	ConnectionStatusText = MakeText(WidgetTree, FText::GetEmpty(), 27, SecondaryText, false, TEXT("ConnectionStatusText"));
	ConnectionStatusText->SetAutoWrapText(true);
	ConnectionStatusText->SetVisibility(ESlateVisibility::Collapsed);
	Layout->AddChildToVerticalBox(ConnectionStatusText)->SetPadding(FMargin(0.f, 0.f, 0.f, 26.f));

	PageHeader = WidgetTree->ConstructWidget<UHorizontalBox>();
	Layout->AddChildToVerticalBox(PageHeader)->SetPadding(FMargin(0.f, 0.f, 0.f, 22.f));
	BackButton = MakeButton(WidgetTree, NSLOCTEXT("Matchmaking", "Back", "뒤로"), false, TEXT("BackButton"));
	BackButton->OnClicked.AddUniqueDynamic(this, &ThisClass::ShowHome);
	PageHeader->AddChildToHorizontalBox(BackButton)->SetPadding(FMargin(0.f, 0.f, 24.f, 0.f));
	PageTitle = MakeText(WidgetTree, FText::GetEmpty(), 34, BodyText, true);
	PageHeader->AddChildToHorizontalBox(PageTitle)->SetVerticalAlignment(VAlign_Center);

	ScreenSwitcher = WidgetTree->ConstructWidget<UWidgetSwitcher>(UWidgetSwitcher::StaticClass(), TEXT("ScreenSwitcher"));
	Layout->AddChildToVerticalBox(ScreenSwitcher)->SetSize(Fill());

	UVerticalBox* Home = WidgetTree->ConstructWidget<UVerticalBox>();
	ScreenSwitcher->AddChild(Home);
	UHorizontalBox* Choices = WidgetTree->ConstructWidget<UHorizontalBox>();
	UVerticalBoxSlot* ChoicesSlot = Home->AddChildToVerticalBox(Choices);
	ChoicesSlot->SetSize(Fill());
	ChoicesSlot->SetVerticalAlignment(VAlign_Center);
	auto AddChoice = [this, Choices](UButton* Button, const FMargin& Margin)
	{
		USizeBox* ButtonSize = WidgetTree->ConstructWidget<USizeBox>();
		ButtonSize->SetHeightOverride(104.f);
		ButtonSize->SetContent(Button);
		UHorizontalBoxSlot* CardSlot = Choices->AddChildToHorizontalBox(MakePanel(WidgetTree, ButtonSize, FMargin(40.f)));
		CardSlot->SetSize(Fill());
		CardSlot->SetPadding(Margin);
	};
	UButton* OpenCreateButton = MakeButton(WidgetTree, NSLOCTEXT("Matchmaking", "CreateAction", "방 생성"), true, TEXT("OpenCreateButton"), 36);
	OpenCreateButton->OnClicked.AddUniqueDynamic(this, &ThisClass::ShowCreate);
	AddChoice(OpenCreateButton, FMargin(0.f, 0.f, 12.f, 0.f));
	UButton* OpenJoinButton = MakeButton(WidgetTree, NSLOCTEXT("Matchmaking", "JoinAction", "방 참가"), false, TEXT("OpenJoinButton"), 36);
	OpenJoinButton->OnClicked.AddUniqueDynamic(this, &ThisClass::ShowJoin);
	AddChoice(OpenJoinButton, FMargin(12.f, 0.f, 0.f, 0.f));

	UHorizontalBox* CreatePage = WidgetTree->ConstructWidget<UHorizontalBox>();
	ScreenSwitcher->AddChild(CreatePage);
	UVerticalBox* Form = WidgetTree->ConstructWidget<UVerticalBox>();
	UHorizontalBoxSlot* FormSlot = CreatePage->AddChildToHorizontalBox(MakePanel(WidgetTree, Form, FMargin(36.f)));
	FormSlot->SetSize(Fill(1.65f));
	FormSlot->SetPadding(FMargin(0.f, 0.f, 24.f, 0.f));
	Form->AddChildToVerticalBox(MakeText(WidgetTree, NSLOCTEXT("Matchmaking", "CreateTitle", "새 방 만들기"), 40, BodyText, true))
		->SetPadding(FMargin(0.f, 0.f, 0.f, 34.f));
	Form->AddChildToVerticalBox(MakeText(WidgetTree, NSLOCTEXT("Matchmaking", "RoomName", "방 이름"), 25, BodyText, true))
		->SetPadding(FMargin(0.f, 0.f, 0.f, 10.f));
	RoomName = MakeInput(WidgetTree, NSLOCTEXT("Matchmaking", "RoomNameHint", "공개 방 목록에 표시할 이름"));
	Form->AddChildToVerticalBox(RoomName)->SetPadding(FMargin(0.f, 0.f, 0.f, 24.f));
	RequirePassword = WidgetTree->ConstructWidget<UCheckBox>();
	RequirePassword->SetContent(MakeText(WidgetTree, NSLOCTEXT("Matchmaking", "RequirePassword", "비밀번호 설정"), 25));
	Form->AddChildToVerticalBox(RequirePassword)->SetPadding(FMargin(0.f, 0.f, 0.f, 12.f));
	RequirePassword->OnCheckStateChanged.AddUniqueDynamic(this, &ThisClass::UpdatePasswordInput);
	RoomPassword = MakeInput(WidgetTree, NSLOCTEXT("Matchmaking", "PasswordHint", "비밀번호 · 숫자 4자리"));
	RoomPassword->SetIsPassword(true);
	Form->AddChildToVerticalBox(RoomPassword);
	UpdatePasswordInput(false);
	Form->AddChildToVerticalBox(WidgetTree->ConstructWidget<USpacer>())->SetSize(FSlateChildSize(ESlateSizeRule::Fill));
	CreateButton = MakeButton(WidgetTree, NSLOCTEXT("Matchmaking", "CreateButton", "방 만들기"), true);
	Form->AddChildToVerticalBox(CreateButton)->SetHorizontalAlignment(HAlign_Left);
	CreateButton->OnClicked.AddUniqueDynamic(this, &ThisClass::CreateRoom);

	UVerticalBox* Details = WidgetTree->ConstructWidget<UVerticalBox>();
	CreatePage->AddChildToHorizontalBox(MakePanel(WidgetTree, Details, FMargin(36.f)))->SetSize(Fill());
	Details->AddChildToVerticalBox(MakeText(WidgetTree, NSLOCTEXT("Matchmaking", "RoomDetails", "방 정보"), 32, BodyText, true))
		->SetPadding(FMargin(0.f, 0.f, 0.f, 25.f));
	Details->AddChildToVerticalBox(MakeText(WidgetTree,
		FText::Format(NSLOCTEXT("Matchmaking", "Capacity", "최대 {0}명 (방장 포함)"), FText::AsNumber(GetRoomCapacity())), 27))
		->SetPadding(FMargin(0.f, 0.f, 0.f, 16.f));
	UTextBlock* CodeInfo = MakeText(WidgetTree,
		NSLOCTEXT("Matchmaking", "ShareCode", "방을 만든 뒤 6자리 방 코드를 공유해 친구를 초대할 수 있습니다."), 26, SecondaryText);
	CodeInfo->SetAutoWrapText(true);
	Details->AddChildToVerticalBox(CodeInfo);
	ScreenSwitcher->AddChild(WidgetTree->ConstructWidget<UASJoinRoomWidget>());
	ShowHome();
}

void UASMatchmakingBrowserWidget::ShowHome()
{
	if (bIsHosting) return;
	PageHeader->SetVisibility(ESlateVisibility::Collapsed);
	ScreenSwitcher->SetActiveWidgetIndex(HomePage);
}

void UASMatchmakingBrowserWidget::ShowJoin()
{
	if (bIsHosting) return;
	PageTitle->SetText(NSLOCTEXT("Matchmaking", "JoinAction", "방 참가"));
	PageHeader->SetVisibility(ESlateVisibility::Visible);
	ScreenSwitcher->SetActiveWidgetIndex(JoinRoomPage);
}

void UASMatchmakingBrowserWidget::ShowCreate()
{
	if (bIsHosting) return;
	PageTitle->SetText(NSLOCTEXT("Matchmaking", "CreateAction", "방 생성"));
	PageHeader->SetVisibility(ESlateVisibility::Visible);
	ScreenSwitcher->SetActiveWidgetIndex(CreateRoomPage);
}

void UASMatchmakingBrowserWidget::CreateRoom()
{
	HostRoom(RoomName->GetText().ToString(), RequirePassword->IsChecked(), RoomPassword->GetText().ToString());
	UpdateCreateForm();
}

void UASMatchmakingBrowserWidget::FailHosting(const FText& Message)
{
	Super::FailHosting(Message);
	UpdateCreateForm();
}

void UASMatchmakingBrowserWidget::UpdatePasswordInput(bool bIsChecked)
{
	RoomPassword->SetVisibility(bIsChecked ? ESlateVisibility::Visible : ESlateVisibility::Collapsed);
	if (!bIsChecked) RoomPassword->SetText(FText::GetEmpty());
}

void UASMatchmakingBrowserWidget::UpdateCreateForm()
{
	if (!CreateButton) return;
	CreateButton->SetIsEnabled(!bIsHosting);
	CastChecked<UTextBlock>(CreateButton->GetContent())->SetText(bIsHosting
		? NSLOCTEXT("Matchmaking", "CreatingRoom", "방을 만드는 중…")
		: NSLOCTEXT("Matchmaking", "CreateButton", "방 만들기"));
	RoomName->SetIsReadOnly(bIsHosting);
	RoomPassword->SetIsReadOnly(bIsHosting);
	RequirePassword->SetIsEnabled(!bIsHosting);
	BackButton->SetIsEnabled(!bIsHosting);
}

void UASJoinRoomWidget::NativeOnInitialized()
{
	Super::NativeOnInitialized();
	if (WidgetTree->RootWidget) return;

	UVerticalBox* Layout = WidgetTree->ConstructWidget<UVerticalBox>();
	WidgetTree->RootWidget = Layout;
	UHorizontalBox* Body = WidgetTree->ConstructWidget<UHorizontalBox>();
	Layout->AddChildToVerticalBox(Body)->SetSize(FSlateChildSize(ESlateSizeRule::Fill));
	UVerticalBox* Browse = WidgetTree->ConstructWidget<UVerticalBox>();
	UHorizontalBoxSlot* BrowseSlot = Body->AddChildToHorizontalBox(MakePanel(WidgetTree, Browse, FMargin(26.f)));
	BrowseSlot->SetSize(Fill(1.8f));
	BrowseSlot->SetPadding(FMargin(0.f, 0.f, 24.f, 0.f));
	UHorizontalBox* Toolbar = WidgetTree->ConstructWidget<UHorizontalBox>();
	Browse->AddChildToVerticalBox(Toolbar)->SetPadding(FMargin(0.f, 0.f, 0.f, 22.f));
	Toolbar->AddChildToHorizontalBox(MakeText(WidgetTree, NSLOCTEXT("Matchmaking", "PublicRooms", "공개 방"), 32, BodyText, true))
		->SetVerticalAlignment(VAlign_Center);
	RoomCountText = MakeText(WidgetTree, FText::GetEmpty(), 23, SecondaryText);
	UHorizontalBoxSlot* CountSlot = Toolbar->AddChildToHorizontalBox(RoomCountText);
	CountSlot->SetSize(FSlateChildSize(ESlateSizeRule::Fill));
	CountSlot->SetVerticalAlignment(VAlign_Center);
	CountSlot->SetPadding(FMargin(14.f, 0.f, 0.f, 0.f));
	SearchRoomsButton = MakeButton(WidgetTree, NSLOCTEXT("Matchmaking", "Refresh", "새로고침"));
	Toolbar->AddChildToHorizontalBox(SearchRoomsButton);
	FilterTextBox = MakeInput(WidgetTree, NSLOCTEXT("Matchmaking", "FilterRooms", "방 이름으로 검색"));
	Browse->AddChildToVerticalBox(FilterTextBox)->SetPadding(FMargin(0.f, 0.f, 0.f, 18.f));

	UHorizontalBox* Columns = WidgetTree->ConstructWidget<UHorizontalBox>();
	AddRoomColumns(WidgetTree, Columns,
		MakeText(WidgetTree, NSLOCTEXT("Matchmaking", "NameColumn", "방 이름"), 24, SecondaryText),
		MakeText(WidgetTree, NSLOCTEXT("Matchmaking", "PlayersColumn", "인원"), 24, SecondaryText),
		MakeText(WidgetTree, NSLOCTEXT("Matchmaking", "AccessColumn", "참가 조건"), 24, SecondaryText));
	Browse->AddChildToVerticalBox(Columns)->SetPadding(FMargin(18.f, 8.f, 28.f, 12.f));
	RoomList = WidgetTree->ConstructWidget<UScrollBox>(UScrollBox::StaticClass(), TEXT("RoomList"));
	RoomList->SetClipping(EWidgetClipping::ClipToBounds);
	RoomList->SetAlwaysShowScrollbar(false);
	Browse->AddChildToVerticalBox(RoomList)->SetSize(FSlateChildSize(ESlateSizeRule::Fill));
	EmptyRoomListText = MakeText(WidgetTree, FText::GetEmpty(), 26, SecondaryText);
	EmptyRoomListText->SetAutoWrapText(true);
	UVerticalBoxSlot* EmptySlot = Browse->AddChildToVerticalBox(EmptyRoomListText);
	EmptySlot->SetSize(FSlateChildSize(ESlateSizeRule::Fill));
	EmptySlot->SetVerticalAlignment(VAlign_Center);
	EmptySlot->SetHorizontalAlignment(HAlign_Center);

	UVerticalBox* Actions = WidgetTree->ConstructWidget<UVerticalBox>();
	Body->AddChildToHorizontalBox(MakePanel(WidgetTree, Actions, FMargin(30.f)))->SetSize(Fill());
	Actions->AddChildToVerticalBox(MakeText(WidgetTree, NSLOCTEXT("Matchmaking", "SelectionTitle", "선택한 방"), 30, BodyText, true))
		->SetPadding(FMargin(0.f, 0.f, 0.f, 16.f));
	SelectedRoomText = MakeText(WidgetTree, FText::GetEmpty(), 26);
	SelectedRoomText->SetAutoWrapText(true);
	SelectedRoomText->SetClipping(EWidgetClipping::ClipToBounds);
	SelectedRoomText->SetTextOverflowPolicy(ETextOverflowPolicy::Ellipsis);
	USizeBox* SelectionSize = WidgetTree->ConstructWidget<USizeBox>();
	SelectionSize->SetHeightOverride(85.f);
	SelectionSize->SetContent(SelectedRoomText);
	Actions->AddChildToVerticalBox(SelectionSize);
	PasswordTextBox = MakeInput(WidgetTree, FText::GetEmpty());
	Actions->AddChildToVerticalBox(PasswordTextBox)->SetPadding(FMargin(0.f, 0.f, 0.f, 12.f));
	JoinRoomButton = MakeButton(WidgetTree, NSLOCTEXT("Matchmaking", "JoinSelected", "선택한 방 참가"), true);
	Actions->AddChildToVerticalBox(JoinRoomButton);
	Actions->AddChildToVerticalBox(WidgetTree->ConstructWidget<USpacer>())->SetSize(FSlateChildSize(ESlateSizeRule::Fill));
	Actions->AddChildToVerticalBox(MakeText(WidgetTree, NSLOCTEXT("Matchmaking", "JoinByCode", "방 코드로 참가"), 30, BodyText, true))
		->SetPadding(FMargin(0.f, 18.f, 0.f, 16.f));
	RoomCodeTextBox = MakeInput(WidgetTree, FText::GetEmpty());
	Actions->AddChildToVerticalBox(RoomCodeTextBox)->SetPadding(FMargin(0.f, 0.f, 0.f, 12.f));
	CodePasswordTextBox = MakeInput(WidgetTree, NSLOCTEXT("Matchmaking", "CodePasswordHint", "비밀번호가 있는 방만 입력"));
	CodePasswordTextBox->SetIsPassword(true);
	Actions->AddChildToVerticalBox(CodePasswordTextBox)->SetPadding(FMargin(0.f, 0.f, 0.f, 12.f));
	JoinByCodeButton = MakeButton(WidgetTree, NSLOCTEXT("Matchmaking", "JoinCodeButton", "코드로 참가"));
	Actions->AddChildToVerticalBox(JoinByCodeButton);
	RoomStatusText = MakeText(WidgetTree, FText::GetEmpty(), 24, SecondaryText);
	RoomStatusText->SetAutoWrapText(true);
	Layout->AddChildToVerticalBox(RoomStatusText)->SetPadding(FMargin(0.f, 14.f, 0.f, 0.f));
}

void UASMatchmakingRoomRow::SetRoom(const FASSessionSearchResult& Room)
{
	ResultIndex = Room.Index;
	Button = WidgetTree->ConstructWidget<UButton>();
	WidgetTree->RootWidget = Button;
	Button->OnClicked.AddUniqueDynamic(this, &ThisClass::Select);
	UHorizontalBox* Columns = WidgetTree->ConstructWidget<UHorizontalBox>();
	Button->SetContent(Columns);
	const bool bFull = Room.CurrentPlayers >= Room.MaxPlayers;
	const FText Name = FText::FromString(Room.RoomName);
	const FText Capacity = FText::Format(NSLOCTEXT("Matchmaking", "RoomCapacity", "{0} / {1}"), Room.CurrentPlayers, Room.MaxPlayers);
	const FText Access = bFull ? NSLOCTEXT("Matchmaking", "Full", "가득 참")
		: Room.bRequiresPassword ? NSLOCTEXT("Matchmaking", "PasswordRequired", "비밀번호 필요")
		: NSLOCTEXT("Matchmaking", "Open", "바로 참가");
	AddRoomColumns(WidgetTree, Columns, MakeText(WidgetTree, Name, 28, BodyText, true),
		MakeText(WidgetTree, Capacity, 26, SecondaryText), MakeText(WidgetTree, Access, 25, SecondaryText));
	Button->SetToolTipText(Name);
	SetSelected(false);
}

void UASMatchmakingRoomRow::SetSelected(bool bSelected)
{
	ASMatchmakingStyle::StyleButton(Button, false, bSelected);
}

void UASMatchmakingRoomRow::Select()
{
	OnSelected.ExecuteIfBound(ResultIndex);
}
