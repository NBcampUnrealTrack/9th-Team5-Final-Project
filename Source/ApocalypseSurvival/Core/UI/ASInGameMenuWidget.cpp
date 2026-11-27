#include "Core/UI/ASInGameMenuWidget.h"

#include "Blueprint/WidgetTree.h"
#include "Components/Border.h"
#include "Components/Button.h"
#include "Components/SizeBox.h"
#include "Components/TextBlock.h"
#include "Components/VerticalBox.h"
#include "Components/VerticalBoxSlot.h"
#include "Components/WidgetSwitcher.h"
#include "Core/Cheats/ASDeveloperAccess.h"
#include "Core/Framework/ASPlayerController.h"
#include "Core/Framework/ASPrivateLobbyGameMode.h"
#include "Core/Framework/ASSessionSubsystem.h"
#include "Core/Settings/ASFrontendSettings.h"
#include "Core/Settings/ASLocalSettingsSubsystem.h"
#include "Core/UI/ASDeveloperMenuWidget.h"
#include "Core/UI/ASSettingsWidget.h"
#include "Core/UI/ASSettingsPageHost.h"
#include "Core/UI/ASLeaveRoomConfirmationWidget.h"
#include "Core/UI/ASUIManagerSubsystem.h"
#include "Engine/LocalPlayer.h"
#include "Engine/GameInstance.h"
#include "InputCoreTypes.h"

UASInGameMenuWidget::UASInGameMenuWidget(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer)
{
	SetIsFocusable(true);
}

void UASInGameMenuWidget::NativeOnInitialized()
{
	Super::NativeOnInitialized();
	if (WidgetTree->RootWidget) return;

	UBorder* Background = WidgetTree->ConstructWidget<UBorder>();
	Background->SetBrushColor(FLinearColor(0.0f, 0.0f, 0.0f, 0.8f));
	WidgetTree->RootWidget = Background;
	MenuScreenSwitcher = WidgetTree->ConstructWidget<UWidgetSwitcher>(UWidgetSwitcher::StaticClass(), TEXT("MenuScreenSwitcher"));
	Background->SetContent(MenuScreenSwitcher);
	UBorder* MenuPanel = WidgetTree->ConstructWidget<UBorder>();
	MenuPanel->SetBrushColor(FLinearColor::Transparent);
	MenuPanel->SetHorizontalAlignment(HAlign_Center);
	MenuPanel->SetVerticalAlignment(VAlign_Center);
	MenuScreenSwitcher->AddChild(MenuPanel);
	UVerticalBox* Layout = WidgetTree->ConstructWidget<UVerticalBox>();
	MenuPanel->SetContent(Layout);
	UTextBlock* Title = WidgetTree->ConstructWidget<UTextBlock>();
	Title->SetText(FText::FromString(TEXT("메뉴")));
	Title->SetJustification(ETextJustify::Center);
	Layout->AddChildToVerticalBox(Title)->SetPadding(FMargin(0.0f, 0.0f, 0.0f, 20.0f));
	auto AddButton = [this, Layout](const FName Name, const TCHAR* Text)
	{
		USizeBox* ButtonSize = WidgetTree->ConstructWidget<USizeBox>();
		ButtonSize->SetWidthOverride(360.0f);
		ButtonSize->SetHeightOverride(50.0f);
		Layout->AddChildToVerticalBox(ButtonSize)->SetPadding(FMargin(0.0f, 4.0f));
		UButton* Button = WidgetTree->ConstructWidget<UButton>(UButton::StaticClass(), Name);
		ButtonSize->SetContent(Button);
		UTextBlock* Label = WidgetTree->ConstructWidget<UTextBlock>();
		Label->SetText(FText::FromString(Text));
		Label->SetColorAndOpacity(FSlateColor(FLinearColor::Black));
		FSlateFontInfo Font = Label->GetFont();
		Font.Size = 20;
		Label->SetFont(Font);
		Button->SetContent(Label);
		return Button;
	};
	ResumeButton = AddButton(TEXT("ResumeButton"), TEXT("계속하기 (ESC)"));
	SettingsButton = AddButton(TEXT("SettingsButton"), TEXT("환경설정"));
	if (ASDeveloperAccess::IsEnabled())
	{
		DeveloperModeButton = AddButton(TEXT("DeveloperModeButton"), TEXT("개발자 모드"));
		DeveloperModeButton->GetParent()->SetVisibility(ESlateVisibility::Collapsed);
	}
	LeaveRoomButton = AddButton(TEXT("LeaveRoomButton"), TEXT("방 나가기"));
}

void UASInGameMenuWidget::NativeConstruct()
{
	Super::NativeConstruct();
	if (!SettingsHost) SettingsHost = NewObject<UASSettingsPageHost>(this);
	SettingsHost->Initialize(this, MenuScreenSwitcher, SettingsButton);
	if (ResumeButton) ResumeButton->OnClicked.AddUniqueDynamic(this, &ThisClass::ResumeGame);
	if (SettingsButton) SettingsButton->OnClicked.AddUniqueDynamic(this, &ThisClass::OpenSettings);
	if (DeveloperModeButton)
	{
		DeveloperModeButton->OnClicked.AddUniqueDynamic(this, &ThisClass::OpenDeveloperMenu);
		if (const ULocalPlayer* Local = GetOwningLocalPlayer())
		{
			if (UASLocalSettingsSubsystem* Settings = Local->GetSubsystem<UASLocalSettingsSubsystem>())
			{
				Settings->OnDeveloperModeChanged.AddUObject(this, &ThisClass::RefreshDeveloperModeButton);
			}
		}
		RefreshDeveloperModeButton();
	}
	if (LeaveRoomButton)
	{
		LeaveRoomButton->OnClicked.AddUniqueDynamic(this, &ThisClass::LeaveRoom);
		if (AASPrivateLobbyGameMode::IsPrivateLobby(GetWorld()))
			if (UTextBlock* Label = Cast<UTextBlock>(LeaveRoomButton->GetContent()))
				Label->SetText(NSLOCTEXT("ASInGameMenu", "LeaveForMainMenu", "메인 메뉴로 나가기"));
	}
}

void UASInGameMenuWidget::NativeDestruct()
{
	if (LeaveConfirmation) LeaveConfirmation->RemoveFromParent();
	if (ResumeButton) ResumeButton->OnClicked.RemoveDynamic(this, &ThisClass::ResumeGame);
	if (SettingsButton) SettingsButton->OnClicked.RemoveDynamic(this, &ThisClass::OpenSettings);
	if (LeaveRoomButton) LeaveRoomButton->OnClicked.RemoveDynamic(this, &ThisClass::LeaveRoom);
	if (DeveloperModeButton)
	{
		DeveloperModeButton->OnClicked.RemoveDynamic(this, &ThisClass::OpenDeveloperMenu);
		if (const ULocalPlayer* Local = GetOwningLocalPlayer())
		{
			if (UASLocalSettingsSubsystem* Settings = Local->GetSubsystem<UASLocalSettingsSubsystem>())
			{
				Settings->OnDeveloperModeChanged.RemoveAll(this);
			}
		}
	}
	if (SettingsHost) SettingsHost->Shutdown();
	Super::NativeDestruct();
}

FReply UASInGameMenuWidget::NativeOnPreviewKeyDown(const FGeometry& InGeometry, const FKeyEvent& InKeyEvent)
{
	if (InKeyEvent.GetKey() == EKeys::Escape && UASLocalSettingsSubsystem::IsLocalPlayerCapturingKey(GetOwningLocalPlayer()))
	{
		// 키 바인딩 입력 대기 중의 Esc 는 입력 취소에 쓰므로 메뉴가 가로채지 않는다.
		return Super::NativeOnPreviewKeyDown(InGeometry, InKeyEvent);
	}
	if (InKeyEvent.GetKey() == EKeys::Escape)
	{
		if (!InKeyEvent.IsRepeat() && !bLeavingRoom)
		{
			if (DeveloperMenu && MenuScreenSwitcher && MenuScreenSwitcher->GetActiveWidget() == DeveloperMenu)
				DeveloperMenu->GoBack();
			else if (SettingsHost && SettingsHost->IsOpen()) ShowMainMenu();
			else ResumeGame();
		}
		return FReply::Handled();
	}
	return Super::NativeOnPreviewKeyDown(InGeometry, InKeyEvent);
}

void UASInGameMenuWidget::ResumeGame()
{
	if (bLeavingRoom) return;
	if (AASPlayerController* Player = GetOwningPlayer<AASPlayerController>()) Player->CloseInGameMenu();
}

void UASInGameMenuWidget::OpenSettings()
{
	AASPlayerController* Player = GetOwningPlayer<AASPlayerController>();
	if (!bLeavingRoom && Player && SettingsHost) SettingsHost->Open(Player->GetInGameSettingsWidgetClass(), true);
}

void UASInGameMenuWidget::RefreshDeveloperModeButton()
{
	const ULocalPlayer* Local = GetOwningLocalPlayer();
	const UASLocalSettingsSubsystem* Settings = Local ? Local->GetSubsystem<UASLocalSettingsSubsystem>() : nullptr;
	DeveloperModeButton->GetParent()->SetVisibility(Settings && Settings->IsDeveloperModeEnabled()
		? ESlateVisibility::Visible : ESlateVisibility::Collapsed);
}

void UASInGameMenuWidget::OpenDeveloperMenu()
{
	if (bLeavingRoom || !MenuScreenSwitcher || !DeveloperModeButton
		|| DeveloperModeButton->GetParent()->GetVisibility() != ESlateVisibility::Visible) return;

	if (!DeveloperMenu)
	{
		const TSubclassOf<UASDeveloperMenuWidget> MenuClass = GetDefault<UASFrontendSettings>()->DeveloperMenuWidgetClass.LoadSynchronous();
		if (!MenuClass) return;
		DeveloperMenu = CreateWidget<UASDeveloperMenuWidget>(GetOwningPlayer(), MenuClass);
		if (!DeveloperMenu) return;
		DeveloperMenu->OnBackRequested.BindUObject(this, &ThisClass::CloseDeveloperMenu);
		MenuScreenSwitcher->AddChild(DeveloperMenu);
	}
	MenuScreenSwitcher->SetActiveWidget(DeveloperMenu);
	DeveloperMenu->SetFocus();
}

void UASInGameMenuWidget::CloseDeveloperMenu()
{
	MenuScreenSwitcher->SetActiveWidgetIndex(0);
	DeveloperModeButton->SetFocus();
}

void UASInGameMenuWidget::ShowMainMenu()
{
	if (SettingsHost) SettingsHost->Close();
}

void UASInGameMenuWidget::LeaveRoom()
{
	if (bLeavingRoom || (LeaveConfirmation && LeaveConfirmation->IsInViewport())) return;
	ULocalPlayer* Local = GetOwningLocalPlayer();
	UASUIManagerSubsystem* UI = Local ? Local->GetSubsystem<UASUIManagerSubsystem>() : nullptr;
	if (!UI) return;
	LeaveConfirmation = Cast<UASLeaveRoomConfirmationWidget>(UI->OpenScreen(TEXT("LeaveRoomConfirmation"),
		UASLeaveRoomConfirmationWidget::GetConfiguredClass(), 200));
	if (!LeaveConfirmation) return;
	if (!AASPrivateLobbyGameMode::IsPrivateLobby(GetWorld()))
		LeaveConfirmation->SetMessage(NSLOCTEXT("ASInGameMenu", "LeaveForPrivateLobby", "개인 로비로 돌아가시겠습니까?"));
	LeaveConfirmation->SetReturnFocusWidget(this);
	LeaveConfirmation->OnConfirmed.BindUObject(this, &ThisClass::ConfirmLeaveRoom);
	SetIsEnabled(false);
	LeaveConfirmation->SetKeyboardFocus();
}

void UASInGameMenuWidget::ConfirmLeaveRoom()
{
	if (bLeavingRoom || !GetGameInstance()) return;
	UASSessionSubsystem* Sessions = GetGameInstance()->GetSubsystem<UASSessionSubsystem>();
	if (!Sessions) return;
	bLeavingRoom = true;
	// 솔로 일시정지 중이면 세션 종료와 맵 이동이 월드 틱·타이머에 의존하므로 먼저 푼다.
	if (AASPlayerController* Player = GetOwningPlayer<AASPlayerController>()) Player->ReleaseInGameMenuPause();
	if (ResumeButton) ResumeButton->SetIsEnabled(false);
	if (SettingsButton) SettingsButton->SetIsEnabled(false);
	if (DeveloperModeButton) DeveloperModeButton->SetIsEnabled(false);
	if (LeaveRoomButton) LeaveRoomButton->SetIsEnabled(false);
	if (AASPrivateLobbyGameMode::IsPrivateLobby(GetWorld())) Sessions->LeaveRoom();
	else Sessions->LeaveRoomForPrivateLobby();
}
