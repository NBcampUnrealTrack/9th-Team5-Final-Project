#pragma once

#include "CoreMinimal.h"
#include "Blueprint/UserWidget.h"
#include "ASLeaveRoomConfirmationWidget.generated.h"

class UButton;
class UTextBlock;

UCLASS()
class APOCALYPSESURVIVAL_API UASLeaveRoomConfirmationWidget : public UUserWidget
{
	GENERATED_BODY()

public:
	UASLeaveRoomConfirmationWidget(const FObjectInitializer& ObjectInitializer);
	static TSubclassOf<UASLeaveRoomConfirmationWidget> GetConfiguredClass();
	void SetMessage(const FText& Text);
	void SetReturnFocusWidget(UUserWidget* Widget) { ReturnFocusWidget = Widget; }
	UFUNCTION()
	void Cancel();
	FSimpleDelegate OnConfirmed;
	FSimpleDelegate OnCancelled;

protected:
	virtual void NativeOnInitialized() override;
	virtual void NativeDestruct() override;
	virtual FReply NativeOnPreviewKeyDown(const FGeometry& InGeometry, const FKeyEvent& InKeyEvent) override;
	virtual FReply NativeOnMouseButtonDown(const FGeometry& InGeometry, const FPointerEvent& InMouseEvent) override;

private:
	UFUNCTION()
	void Confirm();
	UPROPERTY(meta = (BindWidget))
	TObjectPtr<UTextBlock> Message;
	UPROPERTY(meta = (BindWidget))
	TObjectPtr<UButton> ConfirmButton;
	UPROPERTY(meta = (BindWidget))
	TObjectPtr<UButton> CancelButton;
	TWeakObjectPtr<UUserWidget> ReturnFocusWidget;
	bool bResolved = false;
};
