#pragma once

#include "CoreMinimal.h"
#include "Subsystems/LocalPlayerSubsystem.h"
#include "ASModuleMenuSubsystem.generated.h"

class IInputProcessor;
class APlayerController;

/** Owns the U shortcut for both UI-only lobbies and gameplay controllers. */
UCLASS()
class APOCALYPSESURVIVAL_API UASModuleMenuSubsystem : public ULocalPlayerSubsystem
{
	GENERATED_BODY()
public:
	UASModuleMenuSubsystem();
	virtual void Initialize(FSubsystemCollectionBase& Collection) override;
	virtual void Deinitialize() override;
	UFUNCTION(BlueprintCallable, Category = "Modules|UI")
	void ToggleModuleMenu();
	UFUNCTION(BlueprintCallable, Category = "Modules|UI")
	void CloseModuleMenu();
	static bool CanEditLoadout(const APlayerController* Player);
private:
	UPROPERTY() TSoftClassPtr<class UASModuleMenuWidget> MenuWidgetClass;

	TSharedPtr<IInputProcessor> Shortcut;
};
