#include "Items/UI/ASAmmoWheelWidget.h"

#include "Blueprint/WidgetLayoutLibrary.h"
#include "Components/CanvasPanelSlot.h"
#include "Components/Image.h"
#include "Components/SizeBox.h"
#include "Components/TextBlock.h"
#include "InputCoreTypes.h"
#include "Items/Data/ASAmmoCatalog.h"
#include "Items/Inventory/ASInventoryComponent.h"
#include "Items/UI/ViewModels/ASAmmoWheelViewModel.h"

void UASAmmoWheelWidget::SetInventory(UASInventoryComponent* Inventory, UASItemInteractionComponent* Interaction)
{
	const auto* Catalog = Inventory ? Inventory->GetAmmoCatalog() : nullptr;
	InitialPointerMovement = Catalog ? FMath::Max(0.f, Catalog->InitialPointerMovement) : 0.f;
	ViewModel = NewObject<UASAmmoWheelViewModel>(this);
	ViewModel->Initialize(Inventory, Interaction);
}

void UASAmmoWheelWidget::PlaceAtCursor(FVector2D ScreenPosition)
{
	OpeningCursor = ScreenPosition;
	UCanvasPanelSlot* WheelSlot = UWidgetLayoutLibrary::SlotAsCanvasSlot(WheelArea);
	if (!WheelSlot) return;
	FGeometry Screen = UWidgetLayoutLibrary::GetPlayerScreenWidgetGeometry(GetOwningPlayer());
	if (Screen.GetLocalSize().GetMin() <= 0) Screen = UWidgetLayoutLibrary::GetViewportWidgetGeometry(this);
	const FVector2D ScreenSize = Screen.GetLocalSize();
	if (ScreenSize.GetMin() <= 0) return;

	ForceLayoutPrepass();
	const FVector2D Desired = WheelArea->GetDesiredSize();
	if (Desired.GetMin() <= 0) return;
	const double Scale = FMath::Min(1., (ScreenSize / Desired).GetMin());
	const FVector2D HalfSize = Desired * (.5 * Scale);
	const FVector2D LocalCursor = Screen.AbsoluteToLocal(ScreenPosition);
	const FVector2D Center(FMath::Clamp(LocalCursor.X, HalfSize.X, ScreenSize.X - HalfSize.X),
		FMath::Clamp(LocalCursor.Y, HalfSize.Y, ScreenSize.Y - HalfSize.Y));
	WheelArea->SetRenderTransformPivot(FVector2D(.5, .5));
	WheelArea->SetRenderScale(FVector2D(Scale, Scale));
	WheelSlot->SetPosition(Center - ScreenSize * WheelSlot->GetAnchors().Minimum);
}

void UASAmmoWheelWidget::NativeConstruct()
{
	Super::NativeConstruct();
	SetVisibility(ESlateVisibility::Visible);
	if (!ViewModel) return;
	ViewModel->AddFieldValueChangedDelegate(UASAmmoWheelViewModel::FFieldNotificationClassDescriptor::Presentation,
		INotifyFieldValueChanged::FFieldValueChangedDelegate::CreateWeakLambda(this,
			[this](UObject*, UE::FieldNotification::FFieldId) { Render(); }));
	Render();
}

void UASAmmoWheelWidget::NativeDestruct()
{
	if (ViewModel)
	{
		ViewModel->RemoveAllFieldValueChangedDelegates(this);
		ViewModel->Shutdown();
	}
	Super::NativeDestruct();
}

void UASAmmoWheelWidget::Render()
{
	const FASAmmoWheelPresentation& State = ViewModel->Presentation;
	AmmoNameText->SetText(State.Name);
	AmmoStatusText->SetText(State.Status);
	UImage* Segments[] = {Segment0, Segment1, Segment2, Segment3, Segment4};
	UImage* Icons[] = {Icon0, Icon1, Icon2, Icon3, Icon4};
	UTextBlock* Counts[] = {Count0, Count1, Count2, Count3, Count4};
	const int32 Focused = State.GetFocusedIndex();
	const FLinearColor FocusColor = Focused == State.Selected ? SelectedColor : HoverColor;
	for (int32 Index = 0; Index < UE_ARRAY_COUNT(Segments); ++Index)
	{
		const FASAmmoWheelOption Option = State.Options.IsValidIndex(Index) ? State.Options[Index] : FASAmmoWheelOption();
		const FLinearColor Color = Option.bAvailable ? (Index == Focused ? FocusColor : NormalColor) : UnavailableColor;
		Segments[Index]->SetColorAndOpacity(Color);
		Icons[Index]->SetBrushFromTexture(Option.Icon);
		Icons[Index]->SetVisibility(Option.Icon ? ESlateVisibility::HitTestInvisible : ESlateVisibility::Hidden);
		Icons[Index]->SetRenderOpacity(Option.bAvailable ? 1.f : UnavailableIconOpacity);
		Counts[Index]->SetRenderOpacity(Option.bAvailable ? 1.f : UnavailableCountOpacity);
		Counts[Index]->SetText(Option.Count);
	}
}

FVector2D UASAmmoWheelWidget::GetWheelPosition(FVector2D ScreenPosition) const
{
	const FGeometry& Wheel = WheelArea->GetCachedGeometry();
	const FVector2D HalfSize = Wheel.GetLocalSize() * .5;
	if (HalfSize.GetMin() <= UE_SMALL_NUMBER) return FVector2D::ZeroVector;
	const FVector2D Pointer = Wheel.AbsoluteToLocal(ScreenPosition);
	// A wheel moved inward at the screen edge still needs an intentional mouse movement.
	if (OpeningCursor.IsSet() && (Pointer - Wheel.AbsoluteToLocal(OpeningCursor.GetValue())).SizeSquared() < FMath::Square(InitialPointerMovement))
		return FVector2D::ZeroVector;
	return (Pointer - HalfSize) / HalfSize;
}

void UASAmmoWheelWidget::SelectAt(FVector2D ScreenPosition)
{
	if (ViewModel) ViewModel->Choose(GetWheelPosition(ScreenPosition));
}

FReply UASAmmoWheelWidget::NativeOnMouseMove(const FGeometry& Geometry, const FPointerEvent& Event)
{
	if (ViewModel) ViewModel->Hover(GetWheelPosition(Event.GetScreenSpacePosition()));
	return FReply::Handled();
}

FReply UASAmmoWheelWidget::NativeOnMouseButtonDown(const FGeometry& Geometry, const FPointerEvent& Event)
{
	if (Event.GetEffectingButton() == EKeys::LeftMouseButton) SelectAt(Event.GetScreenSpacePosition());
	return FReply::Handled();
}

FReply UASAmmoWheelWidget::NativeOnMouseButtonDoubleClick(const FGeometry& Geometry, const FPointerEvent& Event)
{
	return NativeOnMouseButtonDown(Geometry, Event);
}
