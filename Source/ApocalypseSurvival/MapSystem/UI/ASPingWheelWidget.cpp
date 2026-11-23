#include "MapSystem/UI/ASPingWheelWidget.h"

#include "Brushes/SlateRoundedBoxBrush.h"
#include "Fonts/FontMeasure.h"
#include "Framework/Application/SlateApplication.h"
#include "MapSystem/Ping/ASPingSubsystem.h"
#include "Math/Box2D.h"
#include "Rendering/DrawElements.h"
#include "Rendering/SlateRenderer.h"
#include "Styling/CoreStyle.h"
#include "Types/PaintArgs.h"
#include "Widgets/SWidget.h"

void UASPingWheelWidget::ShowAt(const FVector2D& InScreenPosition, EASPingType InSelectedType)
{
	if (IsVisible() && ScreenPosition == InScreenPosition && SelectedType == InSelectedType
		&& GetVisibility() == ESlateVisibility::HitTestInvisible)
	{
		return;
	}

	ScreenPosition = InScreenPosition;
	SelectedType = InSelectedType;
	SetVisibility(ESlateVisibility::HitTestInvisible);
	if (const TSharedPtr<SWidget> SlateWidget = GetCachedWidget())
	{
		SlateWidget->Invalidate(EInvalidateWidgetReason::Paint);
	}
}

int32 UASPingWheelWidget::NativePaint(const FPaintArgs& Args, const FGeometry& Geometry, const FSlateRect& MyCullingRect,
	FSlateWindowElementList& Out, int32 LayerId, const FWidgetStyle& InWidgetStyle, bool bParentEnabled) const
{
	const int32 Layer = Super::NativePaint(Args, Geometry, MyCullingRect, Out, LayerId, InWidgetStyle, bParentEnabled);
	FSlateRenderer* Renderer = FSlateApplication::Get().GetRenderer();
	const FVector2D LocalSize(Geometry.GetLocalSize());
	if (!Renderer || LocalSize.X <= 0.0 || LocalSize.Y <= 0.0)
	{
		return Layer;
	}

	FGeometry DesktopGeometry = Geometry;
	DesktopGeometry.AppendTransform(FSlateLayoutTransform(Args.GetWindowToDesktopTransform()));
	const FVector2D PressLocal = DesktopGeometry.AbsoluteToLocal(ScreenPosition);
	const FSlateFontInfo Font = FCoreStyle::GetDefaultFontStyle(TEXT("Bold"), 12);
	const TSharedRef<FSlateFontMeasure> FontMeasure = Renderer->GetFontMeasureService();
	const FLinearColor Tint = InWidgetStyle.GetColorAndOpacityTint() * GetColorAndOpacity();
	static const FSlateRoundedBoxBrush BlockBrush(FLinearColor::White, 5.0f);
	const FSlateRoundedBoxBrush CenterBrush(FLinearColor::Transparent, Tint, 1.25f);
	struct FBlock
	{
		EASPingType Type;
		FVector2D Offset;
		FText Label = FText::GetEmpty();
		FVector2D TextSize = FVector2D::ZeroVector;
		FVector2D Size = FVector2D::ZeroVector;
	};
	FBlock Blocks[] = {
		{EASPingType::Danger, FVector2D(0.0, -51.0)},
		{EASPingType::OnMyWay, FVector2D(84.0, 0.0)},
		{EASPingType::Help, FVector2D(0.0, 51.0)},
		{EASPingType::Enemy, FVector2D(-84.0, 0.0)}
	};

	const FVector2D CenterSize(18.0);
	FBox2D Bounds(-CenterSize * 0.5, CenterSize * 0.5);
	for (FBlock& Block : Blocks)
	{
		Block.Label = UASPingSubsystem::GetTypeLabel(Block.Type);
		Block.TextSize = FVector2D(FontMeasure->Measure(Block.Label, Font));
		Block.Size = FVector2D(FMath::Max(104.0, Block.TextSize.X + 24.0), FMath::Max(34.0, Block.TextSize.Y + 12.0));
		Bounds += Block.Offset - Block.Size * 0.5;
		Bounds += Block.Offset + Block.Size * 0.5;
	}

	// 선택 기준인 누른 위치는 유지한다. 그리기는 위젯 안으로 옮기고 공간이 부족하면 축소한다.
	const FVector2D WheelSize = Bounds.GetSize();
	const double DrawScale = FMath::Min3(1.0, LocalSize.X / WheelSize.X, LocalSize.Y / WheelSize.Y);
	const FVector2D Center = PressLocal.ComponentMax(-Bounds.Min * DrawScale)
		.ComponentMin(LocalSize - Bounds.Max * DrawScale);
	const auto PaintAt = [&Geometry, Center, DrawScale](const FVector2D& Offset, const FVector2D& Size)
	{
		return Geometry.ToPaintGeometry(FVector2f(Size),
			FSlateLayoutTransform(static_cast<float>(DrawScale), FVector2f(Center + Offset * DrawScale)));
	};

	for (const FBlock& Block : Blocks)
	{
		const bool bSelected = Block.Type == SelectedType;
		const FVector2D BlockTopLeft = Block.Offset - Block.Size * 0.5;
		FLinearColor Color = UASPingSubsystem::GetTypeColor(Block.Type);
		Color.A = bSelected ? 1.0f : 0.88f;
		const FLinearColor Fill = bSelected ? Color : FLinearColor(0.025f, 0.03f, 0.04f, 0.94f);
		const FLinearColor TextColor = bSelected && Color.GetLuminance() > 0.35f ? FLinearColor::Black : FLinearColor::White;
		FSlateDrawElement::MakeBox(Out, Layer + 1, PaintAt(BlockTopLeft, Block.Size),
			&BlockBrush, ESlateDrawEffect::None, Color * Tint);
		FSlateDrawElement::MakeBox(Out, Layer + 2, PaintAt(BlockTopLeft + FVector2D(2.0), Block.Size - FVector2D(4.0)),
			&BlockBrush, ESlateDrawEffect::None, Fill * Tint);
		FSlateDrawElement::MakeText(Out, Layer + 3, PaintAt(Block.Offset - Block.TextSize * 0.5, Block.TextSize),
			Block.Label, Font, ESlateDrawEffect::None, TextColor * Tint);
	}

	FSlateDrawElement::MakeBox(Out, Layer + 1, PaintAt(-CenterSize * 0.5, CenterSize),
		&CenterBrush, ESlateDrawEffect::None, FLinearColor::Transparent);
	return Layer + 3;
}
