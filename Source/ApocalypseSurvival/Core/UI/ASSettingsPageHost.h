#pragma once

#include "CoreMinimal.h"
#include "UObject/Object.h"
#include "ASSettingsPageHost.generated.h"

class UUserWidget;
class UWidget;
class UWidgetSwitcher;
class UASSettingsWidget;

/** Shared settings-page lifecycle. The owning menu keeps its authored layout and public actions. */
UCLASS()
class APOCALYPSESURVIVAL_API UASSettingsPageHost : public UObject
{
	GENERATED_BODY()
public:
	void Initialize(UUserWidget* Owner, UWidgetSwitcher* Switcher, UWidget* ReturnFocus);
	UASSettingsWidget* Open(TSubclassOf<UASSettingsWidget> Class, bool bInGame = false);
	void SetOnClose(FSimpleDelegate Action);
	void RestoreSettingsPage();
	void FocusActivePanel();
	bool Close();
	bool IsOpen() const;
	void Shutdown();
private:
	void RestoreMenu();
	TWeakObjectPtr<UUserWidget> OwnerMenu;
	TWeakObjectPtr<UWidgetSwitcher> Pages;
	TWeakObjectPtr<UWidget> ReturnFocusWidget;
	FSimpleDelegate OnClose;
	UPROPERTY(Transient) TObjectPtr<UASSettingsWidget> SettingsPanel;
};
