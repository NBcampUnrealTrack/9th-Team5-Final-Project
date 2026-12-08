#include "Core/UI/ASSettingsPageHost.h"
#include "Core/UI/ASSettingsWidget.h"
#include "Blueprint/UserWidget.h"
#include "Components/WidgetSwitcher.h"

void UASSettingsPageHost::Initialize(UUserWidget* Owner, UWidgetSwitcher* Switcher, UWidget* ReturnFocus)
{
	OwnerMenu = Owner;
	Pages = Switcher;
	ReturnFocusWidget = ReturnFocus;
}

UASSettingsWidget* UASSettingsPageHost::Open(TSubclassOf<UASSettingsWidget> Class, bool bInGame)
{
	if (!OwnerMenu.IsValid() || !Pages.IsValid() || !Class) return nullptr;
	const bool bCreate = !SettingsPanel;
	if (bCreate)
	{
		SettingsPanel = CreateWidget<UASSettingsWidget>(OwnerMenu->GetOwningPlayer(), Class);
		if (!SettingsPanel) return nullptr;
		SettingsPanel->OnBackRequested.BindUObject(this, &ThisClass::RestoreMenu);
		Pages->AddChild(SettingsPanel);
	}
	SettingsPanel->SetGameActionsVisible(bInGame);
	Pages->SetActiveWidget(SettingsPanel);
	// A newly constructed settings widget refreshes itself in NativeConstruct.
	if (!bCreate) SettingsPanel->RefreshSettings();
	FocusActivePanel();
	return SettingsPanel;
}

void UASSettingsPageHost::SetOnClose(FSimpleDelegate Action)
{
	OnClose = MoveTemp(Action);
}

void UASSettingsPageHost::RestoreSettingsPage()
{
	if (!Pages.IsValid() || !SettingsPanel) return;
	Pages->SetActiveWidget(SettingsPanel);
	FocusActivePanel();
}

void UASSettingsPageHost::FocusActivePanel()
{
	if (IsOpen() && !SettingsPanel->FocusForShortcuts() && OwnerMenu.IsValid()) OwnerMenu->SetKeyboardFocus();
}

bool UASSettingsPageHost::IsOpen() const
{
	return SettingsPanel && Pages.IsValid() && Pages->GetActiveWidget() == SettingsPanel;
}

bool UASSettingsPageHost::Close()
{
	if (IsOpen()) return SettingsPanel->RequestClose();
	RestoreMenu();
	return true;
}

void UASSettingsPageHost::RestoreMenu()
{
	if (OnClose.IsBound())
	{
		// The owning screen may destroy the host while handling the close.
		FSimpleDelegate Action = OnClose;
		Action.ExecuteIfBound();
		return;
	}
	if (Pages.IsValid()) Pages->SetActiveWidgetIndex(0);
	if (ReturnFocusWidget.IsValid()) ReturnFocusWidget->SetKeyboardFocus();
	else if (OwnerMenu.IsValid()) OwnerMenu->SetKeyboardFocus();
}

void UASSettingsPageHost::Shutdown()
{
	if (SettingsPanel)
	{
		SettingsPanel->OnBackRequested.Unbind();
		SettingsPanel->OnLeaveRoomRequested.Unbind();
		SettingsPanel->OnDeveloperMenuRequested.Unbind();
		SettingsPanel->CloseKeyBindings();
		SettingsPanel->RemoveFromParent();
		SettingsPanel = nullptr;
	}
	OnClose.Unbind();
	Pages.Reset(); OwnerMenu.Reset(); ReturnFocusWidget.Reset();
}
