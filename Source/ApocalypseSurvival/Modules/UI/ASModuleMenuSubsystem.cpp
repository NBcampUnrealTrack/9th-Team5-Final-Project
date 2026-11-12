#include "Modules/UI/ASModuleMenuSubsystem.h"

#include "Core/Framework/ASLobbyGameState.h"
#include "Core/Framework/ASLobbyPlayerController.h"
#include "Core/Framework/ASPlayerController.h"
#include "Core/Framework/ASGameState.h"
#include "Core/UI/ASUIManagerSubsystem.h"
#include "Engine/LocalPlayer.h"
#include "Engine/World.h"
#include "Framework/Application/IInputProcessor.h"
#include "Framework/Application/SlateApplication.h"
#include "Framework/Application/SlateUser.h"
#include "Modules/UI/ASModuleMenuWidget.h"
#include "Widgets/SWidget.h"

namespace
{
class FModuleShortcut : public IInputProcessor
{
public:
	explicit FModuleShortcut(UASModuleMenuSubsystem* InOwner) : Owner(InOwner) {}
	virtual void Tick(float, FSlateApplication&, TSharedRef<ICursor>) override {}
	virtual bool HandleKeyDownEvent(FSlateApplication& Slate, const FKeyEvent& Event) override
	{
		if (!Owner.IsValid() || Event.GetKey() != EKeys::U || Event.IsRepeat()
			|| Event.IsControlDown() || Event.IsAltDown() || Event.IsShiftDown() || Event.IsCommandDown()) return false;
		const auto User = Owner->GetLocalPlayer()->GetSlateUser();
		if (!User || User->GetUserIndex() != Event.GetUserIndex()) return false;
		const TSharedPtr<SWidget> Focus = Slate.GetUserFocusedWidget(Event.GetUserIndex());
		if (Focus && Focus->GetTypeAsString().Contains(TEXT("EditableText"))) return false;
		APlayerController* Player = Owner->GetLocalPlayer()->GetPlayerController(Owner->GetWorld());
		if (!Player || (!Player->IsA<AASLobbyPlayerController>() && !Player->IsA<AASPlayerController>())) return false;
		const AASGameState* State = Player->GetWorld()->GetGameState<AASGameState>();
		if (State && State->IsGameEnded()) return false;
		Owner->ToggleModuleMenu();
		return true;
	}
private:
	TWeakObjectPtr<UASModuleMenuSubsystem> Owner;
};
}

UASModuleMenuSubsystem::UASModuleMenuSubsystem()
{
	MenuWidgetClass=FSoftObjectPath(TEXT("/Game/ApocalypseSurvival/Modules/UI/WBP_ModuleMenu.WBP_ModuleMenu_C"));
}

void UASModuleMenuSubsystem::Initialize(FSubsystemCollectionBase& Collection)
{
	Collection.InitializeDependency<UASUIManagerSubsystem>();
	Super::Initialize(Collection);
	if (FSlateApplication::IsInitialized())
	{
		Shortcut = MakeShared<FModuleShortcut>(this);
		FSlateApplication::Get().RegisterInputPreProcessor(Shortcut);
	}
}

void UASModuleMenuSubsystem::Deinitialize()
{
	if (FSlateApplication::IsInitialized() && Shortcut) FSlateApplication::Get().UnregisterInputPreProcessor(Shortcut);
	Shortcut.Reset();
	CloseModuleMenu();
	Super::Deinitialize();
}

bool UASModuleMenuSubsystem::CanEditLoadout(const APlayerController* Player)
{
	const AASLobbyGameState* Lobby = Player && Player->GetWorld() ? Player->GetWorld()->GetGameState<AASLobbyGameState>() : nullptr;
	return Player && Player->IsA<AASLobbyPlayerController>() && Lobby
		&& Lobby->LobbyPhase == EASLobbyPhase::Waiting && !Lobby->bGameStarting;
}

void UASModuleMenuSubsystem::ToggleModuleMenu()
{
	UASUIManagerSubsystem* UI = GetLocalPlayer()->GetSubsystem<UASUIManagerSubsystem>();
	if (!UI) return;
	if (UI->GetScreen(TEXT("ModuleMenu"))) { CloseModuleMenu(); return; }
	if (UI->GetScreen(TEXT("GameResult"))) return;
	APlayerController* Player = GetLocalPlayer()->GetPlayerController(GetWorld());
	if (!Player || !Player->IsLocalController()) return;
	if (AASPlayerController* GamePlayer = Cast<AASPlayerController>(Player))
		if (!GamePlayer->PrepareForModuleMenu()) return;
	if (const auto Class=MenuWidgetClass.LoadSynchronous()) UI->OpenScreen(TEXT("ModuleMenu"), Class, 60);
}

void UASModuleMenuSubsystem::CloseModuleMenu()
{
	if (UASUIManagerSubsystem* UI = GetLocalPlayer()->GetSubsystem<UASUIManagerSubsystem>()) UI->CloseScreen(TEXT("ModuleMenu"));
}
