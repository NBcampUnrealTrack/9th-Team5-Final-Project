#pragma once

#include "Blueprint/UserWidget.h"
#include "UObject/SoftObjectPtr.h"
#include "ASStatusEffectIconWidget.generated.h"

class UBorder;
class UImage;
class UTextBlock;
class UTexture2D;
struct FASStatusEffectIconRow;
struct FStreamableHandle;

UCLASS(Abstract, Blueprintable)
class APOCALYPSESURVIVAL_API UASStatusEffectIconWidget : public UUserWidget
{
	GENERATED_BODY()

public:
	void SetEffect(const FASStatusEffectIconRow& Effect, int32 StackCount);

protected:
	virtual void NativeConstruct() override;
	virtual void BeginDestroy() override;

	UPROPERTY(meta = (BindWidget))
	TObjectPtr<UImage> EffectIcon;

	UPROPERTY(meta = (BindWidgetOptional))
	TObjectPtr<UBorder> IconBacking;

	UPROPERTY(meta = (BindWidgetOptional))
	TObjectPtr<UTextBlock> StackCountText;

	UPROPERTY(EditDefaultsOnly, Category = "Status Effect|Appearance")
	FLinearColor BuffBackgroundColor = FLinearColor::White;

	UPROPERTY(EditDefaultsOnly, Category = "Status Effect|Appearance")
	FLinearColor DebuffBackgroundColor = FLinearColor::White;

private:
	void UpdateIcon(UTexture2D* Texture);
	void CancelIconLoad();
	void UpdateAccessibleName();

	TSoftObjectPtr<UTexture2D> IconTexture;
	TSharedPtr<FStreamableHandle> IconLoadHandle;
	FText EffectName;
};
