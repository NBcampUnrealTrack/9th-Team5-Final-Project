#pragma once
#include "CoreMinimal.h"
#include "Blueprint/UserWidget.h"
#include "ASHubMainMenuWidget.generated.h"

class UButton;
class UTextBlock;
class UWidgetSwitcher;
class UASSettingsWidget;
class UASSettingsPageHost;

/** New entry menu, independent of the legacy room creation/join screens. */
UCLASS(Abstract)
class APOCALYPSESURVIVAL_API UASHubMainMenuWidget : public UUserWidget
{
	GENERATED_BODY()
public:
	UASHubMainMenuWidget(const FObjectInitializer& Initializer);
	UFUNCTION(BlueprintCallable, Category = "MainMenu")
	bool StartGame();
	UFUNCTION(BlueprintCallable, Category = "MainMenu")
	void QuitGame();
	UFUNCTION(BlueprintCallable, Category = "MainMenu")
	void OpenSettings();
	UFUNCTION(BlueprintCallable, Category = "MainMenu")
	void CloseSettings();
protected:
	virtual void NativeConstruct() override;
	virtual void NativeDestruct() override;
	virtual FReply NativeOnPreviewKeyDown(const FGeometry& Geometry, const FKeyEvent& Event) override;
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "MainMenu")
	TSoftObjectPtr<UWorld> PrivateLobbyMap;
	UPROPERTY(EditDefaultsOnly, Category = "MainMenu")
	TSoftClassPtr<UASSettingsWidget> SettingsWidgetClass;
	UPROPERTY(meta = (BindWidget)) TObjectPtr<UButton> StartGameButton;
	UPROPERTY(meta = (BindWidgetOptional)) TObjectPtr<UButton> SettingsButton;
	UPROPERTY(meta = (BindWidget)) TObjectPtr<UButton> QuitGameButton;
	UPROPERTY(meta = (BindWidgetOptional)) TObjectPtr<UWidgetSwitcher> MenuScreenSwitcher;
	UPROPERTY(meta = (BindWidgetOptional)) TObjectPtr<UTextBlock> StatusText;
private:
	UFUNCTION() void HandleStartGame();
	bool bEnteringLobby = false;
	UPROPERTY(Transient) TObjectPtr<UASSettingsPageHost> SettingsHost;
};
