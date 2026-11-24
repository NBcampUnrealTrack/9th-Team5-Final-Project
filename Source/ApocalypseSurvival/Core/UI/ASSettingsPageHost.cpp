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

void UASSettingsPageHost::Open(TSubclassOf<UASSettingsWidget> Class, bool bShowDeveloperMode)
{
	if (!OwnerMenu.IsValid() || !Pages.IsValid() || !Class) return;
	const bool bCreate = !SettingsPanel;
	if (bCreate)
	{
		SettingsPanel = CreateWidget<UASSettingsWidget>(OwnerMenu->GetOwningPlayer(), Class);
		if (!SettingsPanel) return;
		if (bShowDeveloperMode) SettingsPanel->AddDeveloperModeOption();
		// BackButton already discards pending settings in ASSettingsWidget before this callback.
		SettingsPanel->OnBackRequested.BindUObject(this, &ThisClass::RestoreMenu);
		Pages->AddChild(SettingsPanel);
	}
	Pages->SetActiveWidget(SettingsPanel);
	// A newly constructed settings widget refreshes itself in NativeConstruct.
	if (!bCreate) SettingsPanel->RefreshSettings();
	OwnerMenu->SetKeyboardFocus();
}

bool UASSettingsPageHost::IsOpen() const
{
	return SettingsPanel && Pages.IsValid() && Pages->GetActiveWidget() == SettingsPanel;
}

void UASSettingsPageHost::Close()
{
	if (SettingsPanel)
	{
		SettingsPanel->CloseKeyBindings();
		SettingsPanel->RefreshSettings();
	}
	RestoreMenu();
}

void UASSettingsPageHost::RestoreMenu()
{
	if (Pages.IsValid()) Pages->SetActiveWidgetIndex(0);
	if (ReturnFocusWidget.IsValid()) ReturnFocusWidget->SetKeyboardFocus();
	else if (OwnerMenu.IsValid()) OwnerMenu->SetKeyboardFocus();
}

void UASSettingsPageHost::Shutdown()
{
	if (SettingsPanel)
	{
		SettingsPanel->OnBackRequested.Unbind();
		SettingsPanel->CloseKeyBindings();
		SettingsPanel->RemoveFromParent();
		SettingsPanel = nullptr;
	}
	Pages.Reset(); OwnerMenu.Reset(); ReturnFocusWidget.Reset();
}
