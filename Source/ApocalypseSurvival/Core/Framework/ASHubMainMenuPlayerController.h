#pragma once
#include "CoreMinimal.h"
#include "GameFramework/PlayerController.h"
#include "ASHubMainMenuPlayerController.generated.h"

class UASHubMainMenuWidget;

UCLASS()
class APOCALYPSESURVIVAL_API AASHubMainMenuPlayerController : public APlayerController
{
	GENERATED_BODY()
public:
	AASHubMainMenuPlayerController();
protected:
	virtual void BeginPlay() override;
	virtual void ReceivedPlayer() override;
	virtual void EndPlay(const EEndPlayReason::Type Reason) override;
	virtual void PreClientTravel(const FString& PendingURL, ETravelType Type, bool bSeamless) override;
	UPROPERTY(EditDefaultsOnly, Category = "MainMenu")
	TSoftClassPtr<UASHubMainMenuWidget> MenuWidgetClass;
private:
	void ShowMainMenu();
	void CloseMainMenu();
	bool bMainMenuMusicStarted = false;
};
