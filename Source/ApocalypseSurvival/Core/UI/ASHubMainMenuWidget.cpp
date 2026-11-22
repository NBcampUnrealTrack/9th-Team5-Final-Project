#include "Core/UI/ASHubMainMenuWidget.h"
#include "Core/Settings/ASLocalSettingsSubsystem.h"
#include "Core/Settings/ASFrontendSettings.h"
#include "Core/Framework/ASSessionSubsystem.h"
#include "Core/Loading/ASLoadingFlowSubsystem.h"
#include "Core/UI/ASSettingsWidget.h"
#include "Core/UI/ASSettingsPageHost.h"
#include "Engine/GameInstance.h"
#include "Components/Button.h"
#include "Components/TextBlock.h"
#include "Components/WidgetSwitcher.h"
#include "InputCoreTypes.h"
#include "GameFramework/PlayerController.h"
#include "Kismet/GameplayStatics.h"
#include "Kismet/KismetSystemLibrary.h"
#include "Misc/PackageName.h"

UASHubMainMenuWidget::UASHubMainMenuWidget(const FObjectInitializer& Initializer) : Super(Initializer)
{
	SetIsFocusable(true);
}

void UASHubMainMenuWidget::NativeConstruct()
{
	Super::NativeConstruct();
	bEnteringLobby = false;
	if (!SettingsHost) SettingsHost = NewObject<UASSettingsPageHost>(this);
	SettingsHost->Initialize(this, MenuScreenSwitcher, SettingsButton);
	if (StartGameButton)
	{
		StartGameButton->SetIsEnabled(true);
		StartGameButton->OnClicked.AddUniqueDynamic(this, &ThisClass::HandleStartGame);
	}
	if (QuitGameButton) QuitGameButton->OnClicked.AddUniqueDynamic(this, &ThisClass::QuitGame);
	if (SettingsButton) SettingsButton->OnClicked.AddUniqueDynamic(this, &ThisClass::OpenSettings);
	if (StatusText)
	{
		auto* Sessions = GetGameInstance()->GetSubsystem<UASSessionSubsystem>();
		StatusText->SetText(Sessions ? Sessions->ReturnToMenuMessage : FText::GetEmpty());
		// Consume only after displaying it so it does not appear again in the matchmaking UI.
		if (Sessions) Sessions->ReturnToMenuMessage = FText::GetEmpty();
	}
}

void UASHubMainMenuWidget::NativeDestruct()
{
	if (StartGameButton) StartGameButton->OnClicked.RemoveDynamic(this, &ThisClass::HandleStartGame);
	if (QuitGameButton) QuitGameButton->OnClicked.RemoveDynamic(this, &ThisClass::QuitGame);
	if (SettingsButton) SettingsButton->OnClicked.RemoveDynamic(this, &ThisClass::OpenSettings);
	if (SettingsHost) SettingsHost->Shutdown();
	Super::NativeDestruct();
}

void UASHubMainMenuWidget::OpenSettings()
{
	if (!bEnteringLobby && SettingsHost) SettingsHost->Open((SettingsWidgetClass.IsNull() ? GetDefault<UASFrontendSettings>()->SettingsWidgetClass : SettingsWidgetClass).LoadSynchronous());
}

void UASHubMainMenuWidget::CloseSettings()
{
	if (SettingsHost) SettingsHost->Close();
}

FReply UASHubMainMenuWidget::NativeOnPreviewKeyDown(const FGeometry& Geometry, const FKeyEvent& Event)
{
	if (Event.GetKey() == EKeys::Escape && UASLocalSettingsSubsystem::IsLocalPlayerCapturingKey(GetOwningLocalPlayer()))
	{
		// 키 바인딩 입력 대기 중의 Esc 는 입력 취소에 쓰므로 메뉴가 가로채지 않는다.
		return Super::NativeOnPreviewKeyDown(Geometry, Event);
	}
	if (Event.GetKey() == EKeys::Escape && SettingsHost && SettingsHost->IsOpen())
	{
		if (!Event.IsRepeat()) CloseSettings();
		return FReply::Handled();
	}
	return Super::NativeOnPreviewKeyDown(Geometry, Event);
}

void UASHubMainMenuWidget::HandleStartGame() { StartGame(); }

bool UASHubMainMenuWidget::StartGame()
{
	const APlayerController* Player = GetOwningPlayer();
	if (bEnteringLobby || !Player || !Player->IsLocalController()) return false;
	const auto& Map = PrivateLobbyMap.IsNull() ? GetDefault<UASFrontendSettings>()->PrivateLobbyMap : PrivateLobbyMap;
	const FString Destination = Map.ToSoftObjectPath().GetLongPackageName();
	if (Destination.IsEmpty() || !FPackageName::DoesPackageExist(Destination))
	{
		if (StatusText) StatusText->SetText(NSLOCTEXT("HubMainMenu", "MissingLobby", "개인 로비 맵 설정을 확인해 주세요."));
		return false;
	}
	auto* Flow = GetGameInstance()->GetSubsystem<UASLoadingFlowSubsystem>();
	if (!Flow || !Flow->TravelThroughLoadingLevel(Destination))
	{
		if (StatusText) StatusText->SetText(NSLOCTEXT("HubMainMenu", "LoadingFailed", "로비 로딩을 시작하지 못했습니다. 잠시 후 다시 시도해 주세요."));
		return false;
	}
	bEnteringLobby = true;
	if (StartGameButton) StartGameButton->SetIsEnabled(false);
	if (SettingsButton) SettingsButton->SetIsEnabled(false);
	if (StatusText) StatusText->SetText(NSLOCTEXT("HubMainMenu", "EnteringLobby", "로비로 이동 중입니다."));
	// Stay offline while the shared loading level prepares the personal lobby.
	return true;
}

void UASHubMainMenuWidget::QuitGame()
{
	if (!bEnteringLobby) UKismetSystemLibrary::QuitGame(this, GetOwningPlayer(), EQuitPreference::Quit, false);
}
