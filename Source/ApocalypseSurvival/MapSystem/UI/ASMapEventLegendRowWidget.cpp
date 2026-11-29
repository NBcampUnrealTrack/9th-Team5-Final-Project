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

	// 확장 맵이 이미 같은 머티리얼을 불러오므로 동기 로드로 충분하다. 없으면 기본 흰 브러시에 색만 입힌다.
	if (!PatternInstance)
	{
		UMaterialInterface* Material = PatternMaterial.LoadSynchronous();
		PatternInstance = Material ? UMaterialInstanceDynamic::Create(Material, this) : nullptr;
	}
	if (!PatternInstance)
	{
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
