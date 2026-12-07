#pragma once

#include "CoreMinimal.h"
#include "Blueprint/UserWidget.h"
#include "ASMapEventLegendRowWidget.generated.h"

class UImage;
class UMaterialInstanceDynamic;
class UMaterialInterface;
class UTextBlock;
struct FASZoneEventLegendEntry;

/** 확장 맵 사이드 패널의 구역 이벤트 범례 한 줄: 지도와 같은 무늬 견본과 이름. */
UCLASS()
class APOCALYPSESURVIVAL_API UASMapEventLegendRowWidget : public UUserWidget
{
	GENERATED_BODY()

public:
	UASMapEventLegendRowWidget(const FObjectInitializer& ObjectInitializer);

	void SetEntry(const FASZoneEventLegendEntry& Entry);
	FSoftObjectPath GetPatternMaterialPath() const { return PatternMaterial.ToSoftObjectPath(); }

protected:
	UPROPERTY(meta = (BindWidget))
	TObjectPtr<UImage> SwatchImage;

	UPROPERTY(meta = (BindWidget))
	TObjectPtr<UTextBlock> NameText;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Event Legend")
	TSoftObjectPtr<UMaterialInterface> PatternMaterial;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Event Legend")
	float SwatchUVScale = 0.35f;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Event Legend")
	float SwatchOpacityScale = 2.0f;

private:
	UPROPERTY(Transient)
	TObjectPtr<UMaterialInstanceDynamic> PatternInstance;
};
