#include "MapSystem/UI/ASMinimapFrameWidget.h"

#include "Components/NamedSlot.h"
#include "Components/RetainerBox.h"
#include "Materials/MaterialInstanceDynamic.h"

namespace
{
	const FName CornerRadiusParameter(TEXT("CornerRadius"));
	const FName WidgetSizeParameter(TEXT("WidgetSize"));
}

bool UASMinimapFrameWidget::SetMapContent(UWidget& Minimap)
{
	return MapContent && MapContent->SetContent(&Minimap) != nullptr;
}

void UASMinimapFrameWidget::NativePreConstruct()
{
	Super::NativePreConstruct();
	if (UMaterialInstanceDynamic* Material = MapRetainer ? MapRetainer->GetEffectMaterial() : nullptr)
	{
		Material->SetScalarParameterValue(CornerRadiusParameter, CornerRadius);
	}
}

void UASMinimapFrameWidget::NativeTick(const FGeometry& MyGeometry, float InDeltaTime)
{
	Super::NativeTick(MyGeometry, InDeltaTime);

	// The root retainer fills the frame. Use local UMG units so the radius follows HUD DPI scaling.
	const FVector2D Size = MyGeometry.GetLocalSize();
	UMaterialInstanceDynamic* Material = MapRetainer ? MapRetainer->GetEffectMaterial() : nullptr;
	if (Material && Size.X > 0.0 && Size.Y > 0.0 && (Material != LastMaskMaterial.Get() || Size != LastMaskSize))
	{
		Material->SetVectorParameterValue(WidgetSizeParameter, FLinearColor(Size.X, Size.Y, 0.0f, 0.0f));
		Material->SetScalarParameterValue(CornerRadiusParameter, CornerRadius);
		LastMaskMaterial = Material;
		LastMaskSize = Size;
	}
}
