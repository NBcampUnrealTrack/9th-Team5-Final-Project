#include "Core/UI/ASMatchmakingWindowWidget.h"
#include "Core/Framework/ASLobbyPlayerController.h"
#include "Core/UI/ASMatchmakingStyle.h"
#include "Components/Border.h"
#include "Components/Button.h"
#include "Components/NamedSlot.h"
#include "Components/TextBlock.h"
#include "Components/VerticalBox.h"
#include "InputCoreTypes.h"
#include "Items/UI/ASMenuStyle.h"

void UASMatchmakingWindowWidget::NativeConstruct()
{
	Super::NativeConstruct();
	SetIsFocusable(true);
	if (CloseButton)
	{
		ASMatchmakingStyle::StyleButton(CloseButton, false, false, FMargin(14.f, 5.f));
		ASMenuStyle::StyleText(Cast<UTextBlock>(CloseButton->GetContent()), 20, ASMatchmakingStyle::BodyText, true);
		CloseButton->OnClicked.AddUniqueDynamic(this, &ThisClass::CloseWindow);
	}
	// The shipped Blueprint has an unnamed text footer as its final row.
	const UBorder* Frame = Cast<UBorder>(GetWidgetFromName(TEXT("WindowFrame")));
	const UVerticalBox* Layout = Frame ? Cast<UVerticalBox>(Frame->GetContent()) : nullptr;
	if (Layout)
		if (UTextBlock* Footer = Cast<UTextBlock>(Layout->GetChildAt(Layout->GetChildrenCount() - 1)))
			Footer->SetVisibility(ESlateVisibility::Collapsed);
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
		CloseWindow();
		return FReply::Handled();
	}
	return Super::NativeOnPreviewKeyDown(Geometry, Event);
}
