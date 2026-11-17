#pragma once
#include "CoreMinimal.h"
#include "Blueprint/UserWidget.h"
#include "ASHubMainMenuWidget.generated.h"

class UButton;
class UTextBlock;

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
protected:
	virtual void NativeConstruct() override;
	virtual void NativeDestruct() override;
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "MainMenu")
	TSoftObjectPtr<UWorld> PrivateLobbyMap;
	UPROPERTY(meta = (BindWidget)) TObjectPtr<UButton> StartGameButton;
	UPROPERTY(meta = (BindWidget)) TObjectPtr<UButton> QuitGameButton;
	UPROPERTY(meta = (BindWidgetOptional)) TObjectPtr<UTextBlock> StatusText;
private:
	UFUNCTION() void HandleStartGame();
	bool bEnteringLobby = false;
};
