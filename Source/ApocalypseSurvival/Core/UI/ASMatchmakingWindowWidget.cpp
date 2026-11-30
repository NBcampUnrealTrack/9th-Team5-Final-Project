#include "Core/UI/ASMatchmakingWindowWidget.h"
#include "Core/UI/ASMatchmakingBrowserWidget.h"
#include "Core/Framework/ASLobbyPlayerController.h"
#include "Components/Button.h"
#include "Components/NamedSlot.h"
#include "InputCoreTypes.h"

void UASMatchmakingWindowWidget::NativeConstruct()
{
	Super::NativeConstruct();
	SetIsFocusable(true);
	if (CloseButton) CloseButton->OnClicked.AddUniqueDynamic(this, &ThisClass::CloseWindow);
}

void UASMatchmakingWindowWidget::NativeDestruct()
{
	if (CloseButton) CloseButton->OnClicked.RemoveDynamic(this, &ThisClass::CloseWindow);
	Super::NativeDestruct();
}

bool UASMatchmakingWindowWidget::SetContentClass(TSubclassOf<UUserWidget> ContentClass)
{
	if (!ContentSlot || !ContentClass) return false;
	if (const auto* Current = ContentSlot->GetContent(); Current && Current->GetClass() == ContentClass) return true;
	UUserWidget* Content = CreateWidget<UUserWidget>(GetOwningPlayer(), ContentClass);
	if (!Content) return false;
	ContentSlot->SetContent(Content);
	return true;
}

void UASMatchmakingWindowWidget::CloseWindow()
{
	if (auto* Player = GetOwningPlayer<AASLobbyPlayerController>()) Player->CloseMatchmaking();
}

FReply UASMatchmakingWindowWidget::NativeOnPreviewKeyDown(const FGeometry& Geometry, const FKeyEvent& Event)
{
	if (Event.GetKey() == EKeys::Escape)
	{
		if (!Event.IsRepeat())
		{
			auto* Browser = ContentSlot ? Cast<UASMatchmakingBrowserWidget>(ContentSlot->GetContent()) : nullptr;
			if (!Browser || !Browser->HandleBackRequest()) CloseWindow();
		}
		return FReply::Handled();
	}
	return Super::NativeOnPreviewKeyDown(Geometry, Event);
}
