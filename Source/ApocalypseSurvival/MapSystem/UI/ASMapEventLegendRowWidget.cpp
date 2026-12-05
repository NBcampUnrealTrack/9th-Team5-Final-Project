#include "MapSystem/UI/ASMapEventLegendRowWidget.h"

#include "Components/Image.h"
#include "Components/TextBlock.h"
#include "Engine/Texture2D.h"
#include "MapSystem/UI/ASMapViewModel.h"
#include "Materials/MaterialInstanceDynamic.h"

UASMapEventLegendRowWidget::UASMapEventLegendRowWidget(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer)
	, PatternMaterial(FSoftObjectPath(TEXT("/Game/ApocalypseSurvival/MapSystem/UI/MapEvent/M_MapZoneEventPattern.M_MapZoneEventPattern")))
{
}

void UASMapEventLegendRowWidget::SetEntry(const FASZoneEventLegendEntry& Entry)
{
	if (NameText)
	{
		NameText->SetText(Entry.Name);
	}
	if (!SwatchImage)
	{
		return;
	}

	// 견본은 작으므로 지도보다 진하게 보여 준다.
	FLinearColor Color = Entry.PatternColor;
	Color.A = FMath::Min(1.0f, Color.A * SwatchOpacityScale);
	SwatchImage->SetColorAndOpacity(Color);

	// 사이드 패널이 범례 머티리얼을 미리 요청한다. 준비 전에 열면 텍스처 견본부터 표시한다.
	if (!PatternInstance)
	{
		UMaterialInterface* Material = PatternMaterial.Get();
		PatternInstance = Material ? UMaterialInstanceDynamic::Create(Material, this) : nullptr;
	}
	if (!PatternInstance)
	{
		SwatchImage->SetBrushFromTexture(Entry.PatternTexture);
		return;
	}
	// 행을 다른 이벤트에 다시 쓸 때 이전 텍스처가 남지 않게 지운다(텍스처가 없으면 머티리얼 기본 흰색).
	PatternInstance->ClearParameterValues();
	if (Entry.PatternTexture)
	{
		PatternInstance->SetTextureParameterValue(TEXT("PatternTexture"), Entry.PatternTexture);
	}
	PatternInstance->SetVectorParameterValue(TEXT("Scroll"),
		FLinearColor(static_cast<float>(Entry.PatternScroll.X), static_cast<float>(Entry.PatternScroll.Y), 0.0f, 0.0f));
	PatternInstance->SetScalarParameterValue(TEXT("UVScale"), SwatchUVScale);
	SwatchImage->SetBrushFromMaterial(PatternInstance);
}
