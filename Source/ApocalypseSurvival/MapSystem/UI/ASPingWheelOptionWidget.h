#pragma once

#include "CoreMinimal.h"
#include "Blueprint/UserWidget.h"
#include "MapSystem/Ping/ASPingTypes.h"
#include "Styling/SlateBrush.h"
#include "ASPingWheelOptionWidget.generated.h"

class UImage;
class UTextBlock;

/** 핑 휠에서 한 방향의 아이콘과 이름을 표시한다. */
UCLASS()
class APOCALYPSESURVIVAL_API UASPingWheelOptionWidget : public UUserWidget
{
	GENERATED_BODY()

public:
	void SetSelected(bool bSelected);

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Ping")
	EASPingType PingType = EASPingType::Default;

	/** 이 선택지의 핑 아이콘. 핑 종류의 색상을 입히고, 선택하면 글자색으로 바꾼다. 비우면 아이콘을 숨긴다. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Ping")
	FSlateBrush IconBrush;

protected:
	virtual void NativePreConstruct() override;

	UPROPERTY(meta = (BindWidget))
	TObjectPtr<UTextBlock> Label;

	UPROPERTY(meta = (BindWidgetOptional))
	TObjectPtr<UImage> Icon;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Ping")
	FLinearColor TextColor = FLinearColor(0.78f, 0.78f, 0.78f, 1.0f);

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Ping")
	FLinearColor SelectedTextColor = FLinearColor::White;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Ping")
	float UnselectedIconOpacity = 0.7f;
};
