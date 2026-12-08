#pragma once

#include "CoreMinimal.h"
#include "Blueprint/UserWidget.h"
#include "ASInGameMenuWidget.generated.h"

class UButton;
class UWidgetSwitcher;
class UASSettingsWidget;
class UASSettingsPageHost;
class UASLeaveRoomConfirmationWidget;
class UASDeveloperMenuWidget;

UCLASS()
class APOCALYPSESURVIVAL_API UASInGameMenuWidget : public UUserWidget
{
	GENERATED_BODY()

public:
	UASInGameMenuWidget(const FObjectInitializer& ObjectInitializer);
	UFUNCTION(BlueprintCallable, Category = "Menu")
	void ResumeGame();
	UFUNCTION(BlueprintCallable, Category = "Menu")
	void OpenSettings();
	UFUNCTION(BlueprintCallable, Category = "Menu")
	void ShowMainMenu();
	UFUNCTION(BlueprintCallable, Category = "Menu")
	void LeaveRoom();
	void HandleEscape();
	void FocusCurrentPage();

protected:
	virtual void NativeOnInitialized() override;
	virtual void NativeConstruct() override;
	virtual void NativeDestruct() override;
	virtual FReply NativeOnPreviewKeyDown(const FGeometry& InGeometry, const FKeyEvent& InKeyEvent) override;

	UPROPERTY(BlueprintReadOnly, Category = "Menu", meta = (BindWidgetOptional))
	TObjectPtr<UButton> ResumeButton;
	UPROPERTY(BlueprintReadOnly, Category = "Menu", meta = (BindWidgetOptional))
	TObjectPtr<UButton> SettingsButton;
	UPROPERTY(BlueprintReadOnly, Category = "Menu", meta = (BindWidgetOptional))
	TObjectPtr<UButton> LeaveRoomButton;
	UPROPERTY(BlueprintReadOnly, Category = "Menu", meta = (BindWidgetOptional))
	TObjectPtr<UWidgetSwitcher> MenuScreenSwitcher;

private:
	UFUNCTION()
	void OpenDeveloperMenu();
	void CloseDeveloperMenu();
	void RefreshDeveloperModeButton();
	void ConfirmLeaveRoom();
	void OnLeaveRoomCancelled();
	UPROPERTY(Transient)
	TObjectPtr<UButton> DeveloperModeButton;
	UPROPERTY(Transient)
	TObjectPtr<UASDeveloperMenuWidget> DeveloperMenu;
	UPROPERTY(Transient)
	TObjectPtr<UASLeaveRoomConfirmationWidget> LeaveConfirmation;
	UPROPERTY(Transient)
	TObjectPtr<UASSettingsPageHost> SettingsHost;
	bool bLeavingRoom = false;
};
