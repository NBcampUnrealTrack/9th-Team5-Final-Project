#pragma once

#include "CoreMinimal.h"
#include "Blueprint/UserWidget.h"
#include "ASMinimapFrameWidget.generated.h"

class UMaterialInstanceDynamic;
class UNamedSlot;
class URetainerBox;

UCLASS(Abstract)
class APOCALYPSESURVIVAL_API UASMinimapFrameWidget : public UUserWidget
{
	GENERATED_BODY()

public:
	bool SetMapContent(UWidget& Minimap);

protected:
	virtual void NativePreConstruct() override;
	virtual void NativeTick(const FGeometry& MyGeometry, float InDeltaTime) override;

	UPROPERTY(meta = (BindWidget))
	TObjectPtr<URetainerBox> MapRetainer;

	UPROPERTY(meta = (BindWidget))
	TObjectPtr<UNamedSlot> MapContent;

	UPROPERTY(EditDefaultsOnly, Category = "Style", meta = (ClampMin = "0.0"))
	float CornerRadius = 8.0f;

private:
	TWeakObjectPtr<UMaterialInstanceDynamic> LastMaskMaterial;
	FVector2D LastMaskSize = FVector2D::ZeroVector;
};
