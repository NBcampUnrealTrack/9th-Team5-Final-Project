#pragma once
#include "CoreMinimal.h"
#include "Blueprint/UserWidget.h"
#include "ASMatchmakingWindowWidget.generated.h"

class UButton;
class UNamedSlot;

/** Window frame around the existing room browser or room readiness screen. */
UCLASS(Abstract)
class APOCALYPSESURVIVAL_API UASMatchmakingWindowWidget : public UUserWidget
{
	GENERATED_BODY()
public:
	bool SetContentClass(TSubclassOf<UUserWidget> ContentClass);
	UFUNCTION(BlueprintCallable, Category = "Matchmaking")
	void CloseWindow();
protected:
	virtual void NativeConstruct() override;
	virtual void NativeDestruct() override;
	virtual FReply NativeOnPreviewKeyDown(const FGeometry& Geometry, const FKeyEvent& Event) override;
	UPROPERTY(meta = (BindWidget)) TObjectPtr<UButton> CloseButton;
	UPROPERTY(meta = (BindWidget)) TObjectPtr<UNamedSlot> ContentSlot;
};
