#pragma once

#include "Blueprint/UserWidget.h"
#include "ASGameHUDWidget.generated.h"

UCLASS(Abstract)
class UASGameHUDWidget : public UUserWidget
{
	GENERATED_BODY()

public:
	void HideDownedStatus();

private:
	UPROPERTY(meta = (BindWidget))
	TObjectPtr<UWidget> WBP_DownedStatus;
};
