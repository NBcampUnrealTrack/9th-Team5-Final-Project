#include "Core/UI/ASInGameMenuWidget.h"

#include "Blueprint/WidgetTree.h"
#include "Components/Border.h"
#include "Components/Button.h"
#include "Components/SizeBox.h"
#include "Components/TextBlock.h"
#include "Components/VerticalBox.h"
#include "Components/VerticalBoxSlot.h"
#include "Components/WidgetSwitcher.h"
#include "Containers/Ticker.h"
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
	Background->SetBrushColor(FLinearColor::Transparent);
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
	if (ASDeveloperAccess::IsDeveloperUIEnabled())
	{
		DeveloperModeButton = AddButton(TEXT("DeveloperModeButton"), TEXT("개발자 모드"));
		DeveloperModeButton->GetParent()->SetVisibility(ESlateVisibility::Collapsed);
	}
	LeaveRoomButton = AddButton(TEXT("LeaveRoomButton"), TEXT("방 나가기"));
}

void UASInGameMenuWidget::NativeConstruct()
{
	Super::NativeConstruct();
	if (UBorder* Background = Cast<UBorder>(WidgetTree->RootWidget)) Background->SetBrushColor(FLinearColor::Transparent);
	// 기존 Blueprint 바인딩용 페이지를 남기고 설정을 바로 연다.
	if (UWidget* LegacyPage = MenuScreenSwitcher ? MenuScreenSwitcher->GetChildAt(0) : nullptr)
	{
		LegacyPage->SetVisibility(ESlateVisibility::Collapsed);
	}
	if (!SettingsHost) SettingsHost = NewObject<UASSettingsPageHost>(this);
	SettingsHost->Initialize(this, MenuScreenSwitcher, nullptr);
	SettingsHost->SetOnClose(FSimpleDelegate::CreateUObject(this, &ThisClass::ResumeGame));
	if (ResumeButton) ResumeButton->OnClicked.AddUniqueDynamic(this, &ThisClass::ResumeGame);
	if (SettingsButton) SettingsButton->OnClicked.AddUniqueDynamic(this, &ThisClass::OpenSettings);
	if (DeveloperModeButton)
	{
		DeveloperModeButton->OnClicked.AddUniqueDynamic(this, &ThisClass::OpenDeveloperMenu);
		RefreshDeveloperModeButton();
	}
	if (LeaveRoomButton)
	{
		LeaveRoomButton->OnClicked.AddUniqueDynamic(this, &ThisClass::LeaveRoom);
		if (AASPrivateLobbyGameMode::IsPrivateLobby(GetWorld()))
			if (UTextBlock* Label = Cast<UTextBlock>(LeaveRoomButton->GetContent()))
				Label->SetText(NSLOCTEXT("ASInGameMenu", "LeaveForMainMenu", "메인 메뉴로 나가기"));
	}
	OpenSettings();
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
	}
	if (SettingsHost) SettingsHost->Shutdown();
	Super::NativeDestruct();
}

FReply UASInGameMenuWidget::NativeOnPreviewKeyDown(const FGeometry& InGeometry, const FKeyEvent& InKeyEvent)
{
	if (InKeyEvent.GetKey() != EKeys::Escape || UASLocalSettingsSubsystem::IsLocalPlayerCapturingKey(GetOwningLocalPlayer()))
	{
		// 키 바인딩 입력 대기 중의 Esc 는 입력 취소에 쓰므로 메뉴가 가로채지 않는다.
		return Super::NativeOnPreviewKeyDown(InGeometry, InKeyEvent);
	}
	if (!InKeyEvent.IsRepeat()) HandleEscape();
	return FReply::Handled();
}

void UASInGameMenuWidget::HandleEscape()
{
	if (bLeavingRoom || UASLocalSettingsSubsystem::IsLocalPlayerCapturingKey(GetOwningLocalPlayer())) return;
	if (LeaveConfirmation && LeaveConfirmation->IsInViewport())
	{
		LeaveConfirmation->Cancel();
	}
	else if (DeveloperMenu && MenuScreenSwitcher && MenuScreenSwitcher->GetActiveWidget() == DeveloperMenu)
	{
		DeveloperMenu->GoBack();
	}
	else if (SettingsHost && SettingsHost->IsOpen())
	{
		SettingsHost->Close();
	}
	else ResumeGame();
}

void UASInGameMenuWidget::FocusCurrentPage()
{
	if (DeveloperMenu && MenuScreenSwitcher && MenuScreenSwitcher->GetActiveWidget() == DeveloperMenu)
	{
		DeveloperMenu->SetFocus();
	}
	else if (SettingsHost && SettingsHost->IsOpen())
	{
		SettingsHost->FocusActivePanel();
		// The viewport can still be applying its own focus reply during a screen transition.
		FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateWeakLambda(this, [this](float)
		{
			if (IsInViewport() && GetIsEnabled() && !bLeavingRoom && MenuScreenSwitcher && SettingsHost && SettingsHost->IsOpen() &&
				(!LeaveConfirmation || !LeaveConfirmation->IsInViewport()))
			{
				const UWidget* Panel = MenuScreenSwitcher->GetActiveWidget();
				APlayerController* Player = GetOwningPlayer();
				if (Panel && !Panel->HasUserFocus(Player) && !Panel->HasUserFocusedDescendants(Player))
				{
					SettingsHost->FocusActivePanel();
				}
			}
			return false;
		}));
	}
	else SetKeyboardFocus();
}

void UASInGameMenuWidget::ResumeGame()
{
	if (bLeavingRoom) return;
	if (AASPlayerController* Player = GetOwningPlayer<AASPlayerController>()) Player->CloseInGameMenu();
}

void UASInGameMenuWidget::OpenSettings()
{
	AASPlayerController* Player = GetOwningPlayer<AASPlayerController>();
	if (bLeavingRoom || !Player || !SettingsHost) return;
	TSubclassOf<UASSettingsWidget> PanelClass = Player->GetInGameSettingsWidgetClass();
	if (!PanelClass) PanelClass = GetDefault<UASFrontendSettings>()->SettingsWidgetClass.LoadSynchronous();
	if (UASSettingsWidget* Panel = SettingsHost->Open(PanelClass, true))
	{
		Panel->OnLeaveRoomRequested.BindUObject(this, &ThisClass::LeaveRoom);
		Panel->OnDeveloperMenuRequested.BindUObject(this, &ThisClass::OpenDeveloperMenu);
	}
}

void UASInGameMenuWidget::RefreshDeveloperModeButton()
{
	DeveloperModeButton->GetParent()->SetVisibility(ASDeveloperAccess::IsDeveloperUIEnabled()
		? ESlateVisibility::Visible : ESlateVisibility::Collapsed);
}

void UASInGameMenuWidget::OpenDeveloperMenu()
{
	if (bLeavingRoom || !MenuScreenSwitcher || !ASDeveloperAccess::IsDeveloperUIEnabled()) return;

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
	if (SettingsHost) SettingsHost->RestoreSettingsPage();
}

void UASInGameMenuWidget::ShowMainMenu()
{
	HandleEscape();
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
	LeaveConfirmation->OnCancelled.BindUObject(this, &ThisClass::OnLeaveRoomCancelled);
	SetIsEnabled(false);
	LeaveConfirmation->SetKeyboardFocus();
}

void UASInGameMenuWidget::OnLeaveRoomCancelled()
{
	if (ULocalPlayer* Local = GetOwningLocalPlayer())
	{
		if (UASUIManagerSubsystem* UI = Local->GetSubsystem<UASUIManagerSubsystem>())
		{
			// Finish restoring the screen stack before moving focus to the settings panel.
			UI->CloseScreen(TEXT("LeaveRoomConfirmation"));
		}
	}
	FocusCurrentPage();
}

void UASInGameMenuWidget::ConfirmLeaveRoom()
{
	if (bLeavingRoom || !GetGameInstance()) return;
	UASSessionSubsystem* Sessions = GetGameInstance()->GetSubsystem<UASSessionSubsystem>();
	if (!Sessions) return;
	bLeavingRoom = true;
	SetIsEnabled(false);
	// 솔로 일시정지 중이면 세션 종료와 맵 이동이 월드 틱·타이머에 의존하므로 먼저 푼다.
	if (AASPlayerController* Player = GetOwningPlayer<AASPlayerController>()) Player->ReleaseInGameMenuPause();
	if (ResumeButton) ResumeButton->SetIsEnabled(false);
	if (SettingsButton) SettingsButton->SetIsEnabled(false);
	if (DeveloperModeButton) DeveloperModeButton->SetIsEnabled(false);
	if (LeaveRoomButton) LeaveRoomButton->SetIsEnabled(false);
	if (AASPrivateLobbyGameMode::IsPrivateLobby(GetWorld())) Sessions->LeaveRoom();
	else Sessions->LeaveRoomForPrivateLobby();
}
