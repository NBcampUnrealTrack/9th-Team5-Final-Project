#include "Core/UI/ASLeaveRoomConfirmationWidget.h"

#include "Components/Button.h"
#include "Components/TextBlock.h"
#include "Core/Settings/ASFrontendSettings.h"
#include "InputCoreTypes.h"

UASLeaveRoomConfirmationWidget::UASLeaveRoomConfirmationWidget(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer)
{
	SetIsFocusable(true);
}

TSubclassOf<UASLeaveRoomConfirmationWidget> UASLeaveRoomConfirmationWidget::GetConfiguredClass()
{
	return GetDefault<UASFrontendSettings>()->LeaveRoomConfirmationWidgetClass.LoadSynchronous();
}

void UASLeaveRoomConfirmationWidget::NativeOnInitialized()
{
	Super::NativeOnInitialized();
	if (ConfirmButton) ConfirmButton->OnClicked.AddUniqueDynamic(this, &ThisClass::Confirm);
	if (CancelButton) CancelButton->OnClicked.AddUniqueDynamic(this, &ThisClass::Cancel);
}

void UASLeaveRoomConfirmationWidget::SetMessage(const FText& Text)
{
	if (Message) Message->SetText(Text);
}

void UASLeaveRoomConfirmationWidget::NativeDestruct()
{
	if (UUserWidget* Parent = ReturnFocusWidget.Get()) Parent->SetIsEnabled(true);
	OnConfirmed.Unbind();
	OnCancelled.Unbind();
	Super::NativeDestruct();
}

FReply UASLeaveRoomConfirmationWidget::NativeOnPreviewKeyDown(const FGeometry& InGeometry, const FKeyEvent& InKeyEvent)
{
	if (InKeyEvent.GetKey() == EKeys::Escape)
	{
		if (!InKeyEvent.IsRepeat()) Cancel();
		return FReply::Handled();
	}
	return Super::NativeOnPreviewKeyDown(InGeometry, InKeyEvent);
}

FReply UASLeaveRoomConfirmationWidget::NativeOnMouseButtonDown(const FGeometry& InGeometry, const FPointerEvent& InMouseEvent)
{
	return FReply::Handled();
}

void UASLeaveRoomConfirmationWidget::Confirm()
{
	if (bResolved) return;
	bResolved = true;
	FSimpleDelegate Action = OnConfirmed;
	RemoveFromParent();
	Action.ExecuteIfBound();
}

void UASLeaveRoomConfirmationWidget::Cancel()
{
	if (bResolved) return;
	bResolved = true;
	FSimpleDelegate Action = OnCancelled;
	RemoveFromParent();
	if (UUserWidget* Parent = ReturnFocusWidget.Get(); Parent && Parent->IsInViewport() && Parent->IsFocusable())
	{
		Parent->SetIsEnabled(true);
		Parent->SetKeyboardFocus();
	}
	Action.ExecuteIfBound();
}
