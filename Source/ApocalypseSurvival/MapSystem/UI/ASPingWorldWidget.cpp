#include "MapSystem/UI/ASPingWorldWidget.h"

#include "Brushes/SlateRoundedBoxBrush.h"
#include "Engine/GameViewportClient.h"
#include "Engine/LocalPlayer.h"
#include "Fonts/FontMeasure.h"
#include "Framework/Application/SlateApplication.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/PlayerController.h"
#include "MapSystem/Ping/ASPingSubsystem.h"
#include "MapSystem/Zone/ASMapDefinition.h"
#include "MapSystem/Zone/ASMapFunctionLibrary.h"
#include "Rendering/DrawElements.h"
#include "Rendering/SlateRenderer.h"
#include "SceneView.h"
#include "Slate/SceneViewport.h"
#include "Styling/CoreStyle.h"

#define LOCTEXT_NAMESPACE "ASPingWorldWidget"

UASPingWorldWidget::UASPingWorldWidget(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer)
{
	SetVisibilityInternal(ESlateVisibility::HitTestInvisible);
	// 카메라 위치와 페이드가 매 프레임 바뀐다.
	ForceVolatile(true);
}

int32 UASPingWorldWidget::NativePaint(const FPaintArgs& Args, const FGeometry& Geometry, const FSlateRect& MyCullingRect,
	FSlateWindowElementList& Out, int32 LayerId, const FWidgetStyle& InWidgetStyle, bool bParentEnabled) const
{
	const int32 Layer = Super::NativePaint(Args, Geometry, MyCullingRect, Out, LayerId, InWidgetStyle, bParentEnabled);
	DrawnPingCount = 0;
	const UASPingSubsystem* Subsystem = UASPingSubsystem::Get(this);
	const APlayerController* Controller = GetOwningPlayer();
	const ULocalPlayer* Player = GetOwningLocalPlayer();
	FViewport* Viewport = Player && Player->ViewportClient ? Player->ViewportClient->GetGameViewport() : nullptr;
	if (!Subsystem || !Controller || !Viewport)
	{
		return Layer;
	}

	const TArray<FASPingState> Pings = Subsystem->GetActivePings();
	FSlateRenderer* Renderer = FSlateApplication::Get().GetRenderer();
	FSceneViewProjectionData Projection;
	if (Pings.IsEmpty() || !Renderer || !Player->GetProjectionData(Viewport, Projection))
	{
		return Layer;
	}

	const FIntRect PlayerRect = Projection.GetViewRect();
	const FIntRect ViewRect = Projection.GetConstrainedViewRect();
	const FVector2D LocalSize = Geometry.GetLocalSize();
	if (PlayerRect.IsEmpty() || ViewRect.IsEmpty() || LocalSize.X <= 1.0 || LocalSize.Y <= 1.0)
	{
		return Layer;
	}

	const APawn* ViewPawn = Cast<APawn>(Controller->GetViewTarget());
	if (!ViewPawn)
	{
		ViewPawn = Controller->GetPawnOrSpectator();
	}
	const FVector ViewLocation = ViewPawn ? ViewPawn->GetActorLocation() : Projection.ViewOrigin;
	const FMatrix ViewProjection = Projection.ComputeViewProjectionMatrix();
	const FVector2D PixelToLocal = LocalSize / FVector2D(PlayerRect.Width(), PlayerRect.Height());
	const FVector2D ViewHalfSize = FVector2D(ViewRect.Width(), ViewRect.Height()) * PixelToLocal * 0.5;
	const FVector2D Center = FVector2D(ViewRect.Min.X - PlayerRect.Min.X, ViewRect.Min.Y - PlayerRect.Min.Y) * PixelToLocal + ViewHalfSize;
	const FVector2D EdgeInset = (ViewHalfSize - FVector2D(44.0, 30.0)).ComponentMax(FVector2D(1.0));
	const FLinearColor Tint = InWidgetStyle.GetColorAndOpacityTint() * GetColorAndOpacity();
	const FSlateFontInfo Font = FCoreStyle::GetDefaultFontStyle(TEXT("Bold"), 12);
	const TSharedRef<FSlateFontMeasure> FontMeasure = Renderer->GetFontMeasureService();
	static const FSlateRoundedBoxBrush PlateBrush(FLinearColor::White, 4.0f);
	// 지면 점을 지면 링과 같은 높이에 투영해 링 중심과 맞춘다.
	const UASMapDefinition* Definition = UASMapFunctionLibrary::GetMapDefinition(this);
	const FVector AnchorOffset(0.0, 0.0, Definition ? Definition->PingGroundHeight : 0.0);

	for (const FASPingState& Ping : Pings)
	{
		const float Fade = FMath::Clamp(ASPing::DurationSeconds - UASPingSubsystem::GetPingAge(this, Ping), 0.0f, 1.0f);
		if (Fade <= 0.0f)
		{
			continue;
		}

		FLinearColor Color = UASPingSubsystem::GetTypeColor(Ping.Type) * Tint;
		Color.A *= Fade;
		const FVector Anchor = Ping.Location + AnchorOffset;
		const FVector4 Clip = ViewProjection.TransformFVector4(FVector4(Anchor, 1.0));
		const FVector2D ClipOffset(Clip.X * ViewHalfSize.X, -Clip.Y * ViewHalfSize.Y);
		const double ViewDepth = Projection.ViewRotationMatrix.TransformVector(Anchor - Projection.ViewOrigin).Z;
		const bool bOnScreen = ViewDepth > 0.0 && Clip.W > UE_SMALL_NUMBER
			&& FMath::Abs(Clip.X) <= Clip.W && FMath::Abs(Clip.Y) <= Clip.W;
		const FSlateBrush* Icon = PingIcons.Find(Ping.Type);
		const bool bHasIcon = Icon && (Icon->GetResourceObject() || !Icon->GetResourceName().IsNone());
		FVector2D LabelPosition;
		FText Label;
		if (bOnScreen)
		{
			const FVector2D Position = Center + ClipOffset / Clip.W;
			if (bHasIcon)
			{
				const FVector2D IconSize(24.0);
				FSlateDrawElement::MakeBox(Out, Layer + 1,
					Geometry.ToPaintGeometry(FVector2f(IconSize), FSlateLayoutTransform(FVector2f(Position - IconSize * 0.5))),
					Icon, ESlateDrawEffect::None, Color);
			}
			else
			{
				constexpr float RingRadius = 11.0f;
				const FSlateRoundedBoxBrush RingBrush(FLinearColor::Transparent, Color, 2.0f);
				FSlateDrawElement::MakeBox(Out, Layer + 1,
					Geometry.ToPaintGeometry(FVector2f(RingRadius * 2.0f), FSlateLayoutTransform(FVector2f(Position - FVector2D(RingRadius)))),
					&RingBrush, ESlateDrawEffect::None, FLinearColor::Transparent);
			}
			LabelPosition = Position + FVector2D(0.0, -23.0);
			Label = UASPingSubsystem::GetTypeLabel(Ping.Type);
		}
		else
		{
			// 뒤쪽은 음수 W로 나누면 방향이 뒤집힌다. 클립 좌표의 XY로 방향을 유지한다.
			FVector2D Direction = ClipOffset.GetSafeNormal();
			if (Direction.IsNearlyZero())
			{
				Direction = FVector2D(0.0, 1.0);
			}

			const double EdgeScale = FMath::Max(FMath::Abs(Direction.X) / EdgeInset.X, FMath::Abs(Direction.Y) / EdgeInset.Y);
			const FVector2D Position = Center + Direction / EdgeScale;
			const FVector2D Tip = Position + Direction * 10.0;
			const FVector2D Base = Position - Direction * 6.0;
			const FVector2D Side = FVector2D(-Direction.Y, Direction.X) * 7.0;
			TArray<FVector2f> Arrow{FVector2f(Base + Side), FVector2f(Tip), FVector2f(Base - Side)};
			FSlateDrawElement::MakeLines(Out, Layer + 1, Geometry.ToPaintGeometry(), MoveTemp(Arrow),
				ESlateDrawEffect::None, Color, true, 3.0f);
			LabelPosition = Position - Direction * 22.0;
			Label = FText::Format(LOCTEXT("PingDistance", "{0} m"),
				FText::AsNumber(FMath::RoundToInt(FVector::Dist(ViewLocation, Ping.Location) / 100.0)));
		}

		const FVector2D TextSize = FontMeasure->Measure(Label, Font);
		const bool bShowDistanceIcon = !bOnScreen && bHasIcon;
		const FVector2D DistanceIconSize(14.0);
		const double IconSpace = bShowDistanceIcon ? DistanceIconSize.X + 4.0 : 0.0;
		const double ContentHeight = bShowDistanceIcon ? FMath::Max(TextSize.Y, DistanceIconSize.Y) : TextSize.Y;
		const FVector2D PlateSize(TextSize.X + IconSpace + 10.0, ContentHeight + 4.0);
		const FVector2D PlatePosition = (LabelPosition - PlateSize * 0.5).ComponentMax(FVector2D::ZeroVector)
			.ComponentMin((LocalSize - PlateSize).ComponentMax(FVector2D::ZeroVector));
		FSlateDrawElement::MakeBox(Out, Layer + 2,
			Geometry.ToPaintGeometry(FVector2f(PlateSize), FSlateLayoutTransform(FVector2f(PlatePosition))),
			&PlateBrush, ESlateDrawEffect::None, FLinearColor(0.02f, 0.025f, 0.03f, 0.85f * Fade * Tint.A));
		if (bShowDistanceIcon)
		{
			const FVector2D IconPosition = PlatePosition + FVector2D(5.0, (PlateSize.Y - DistanceIconSize.Y) * 0.5);
			FSlateDrawElement::MakeBox(Out, Layer + 3,
				Geometry.ToPaintGeometry(FVector2f(DistanceIconSize), FSlateLayoutTransform(FVector2f(IconPosition))),
				Icon, ESlateDrawEffect::None, Color);
		}
		const FVector2D TextPosition = PlatePosition + FVector2D(5.0 + IconSpace, (PlateSize.Y - TextSize.Y) * 0.5);
		FSlateDrawElement::MakeText(Out, Layer + 3,
			Geometry.ToPaintGeometry(FVector2f(TextSize), FSlateLayoutTransform(FVector2f(TextPosition))),
			Label, Font, ESlateDrawEffect::None, Color);
		++DrawnPingCount;
	}

	return DrawnPingCount > 0 ? Layer + 3 : Layer;
}

#undef LOCTEXT_NAMESPACE
