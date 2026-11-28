#include "Core/UI/ASOffscreenIndicatorWidget.h"

#include "Components/CanvasPanel.h"
#include "Components/CanvasPanelSlot.h"
#include "Core/UI/ASOffscreenIndicatorEntryWidget.h"
#include "Core/UI/ViewModels/ASOffscreenIndicatorViewModel.h"
#include "GameFramework/PlayerController.h"

void UASOffscreenIndicatorWidget::NativeTick(const FGeometry& MyGeometry, float InDeltaTime)
{
	Super::NativeTick(MyGeometry, InDeltaTime);
	APlayerController* Owner = GetOwningPlayer();
	if (!Owner || !Owner->IsLocalPlayerController() || !IndicatorCanvas || !EntryWidgetClass)
	{
		for (UASOffscreenIndicatorEntryWidget* EntryWidget : EntryPool)
		{
			if (EntryWidget) EntryWidget->SetVisibility(ESlateVisibility::Collapsed);
		}
		return;
	}

	if (!ViewModel)
	{
		ViewModel = NewObject<UASOffscreenIndicatorViewModel>(this);
	}
	const FVector2D ViewportSize = MyGeometry.GetLocalSize();
	ViewModel->SetMargin(Margin);
	ViewModel->Refresh(Owner, ViewportSize);
	ViewModel->SetColors(AllyColors, LocalColor);

	const TArray<FASOffscreenIndicatorEntry>& Entries = ViewModel->GetEntries();
	while (EntryPool.Num() < Entries.Num())
	{
		UASOffscreenIndicatorEntryWidget* EntryWidget = CreateWidget<UASOffscreenIndicatorEntryWidget>(Owner, EntryWidgetClass);
		if (!EntryWidget) break;
		UCanvasPanelSlot* CanvasSlot = IndicatorCanvas->AddChildToCanvas(EntryWidget);
		if (CanvasSlot)
		{
			CanvasSlot->SetAnchors(FAnchors(0.0f, 0.0f));
			CanvasSlot->SetAlignment(FVector2D(0.5f, 0.5f));
			// 슬롯 기본 크기에 갇혀 이름이 잘리지 않도록 엔트리 위젯의 자체 크기를 쓴다.
			CanvasSlot->SetAutoSize(true);
		}
		EntryPool.Add(EntryWidget);
	}

	for (int32 Index = 0; Index < EntryPool.Num(); ++Index)
	{
		UASOffscreenIndicatorEntryWidget* EntryWidget = EntryPool[Index];
		if (!EntryWidget) continue;
		if (!Entries.IsValidIndex(Index))
		{
			EntryWidget->SetVisibility(ESlateVisibility::Collapsed);
			continue;
		}
		EntryWidget->SetVisibility(ESlateVisibility::SelfHitTestInvisible);
		EntryWidget->SetEntry(Entries[Index]);
		if (UCanvasPanelSlot* CanvasSlot = Cast<UCanvasPanelSlot>(EntryWidget->Slot))
		{
			CanvasSlot->SetPosition(Entries[Index].ScreenPosition);
		}
	}
}
