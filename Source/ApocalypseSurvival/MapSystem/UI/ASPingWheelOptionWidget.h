#pragma once

#include "CoreMinimal.h"
#include "Blueprint/UserWidget.h"
#include "MapSystem/Ping/ASPingTypes.h"
#include "Styling/SlateBrush.h"
#include "ASPingWheelOptionWidget.generated.h"

class UBorder;
class UImage;
class UTextBlock;

/** 핑 휠에서 한 방향의 이름과 선택 색상을 표시한다. */
UCLASS()
class APOCALYPSESURVIVAL_API UASPingWheelOptionWidget : public UUserWidget
{
	GENERATED_BODY()

public:
	void SetSelected(bool bSelected);

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Ping")
	EASPingType PingType = EASPingType::Default;

	/** 이 선택지의 핑 아이콘. 흰 실루엣을 글자색으로 틴트한다. 비우면 아이콘을 숨긴다. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Ping")
	FSlateBrush IconBrush;

protected:
	virtual void NativePreConstruct() override;

	UPROPERTY(meta = (BindWidget))
	TObjectPtr<UBorder> Frame;

	UPROPERTY(meta = (BindWidget))
	TObjectPtr<UBorder> Fill;

	UPROPERTY(meta = (BindWidget))
	TObjectPtr<UTextBlock> Label;

	UPROPERTY(meta = (BindWidgetOptional))
	TObjectPtr<UImage> Icon;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Ping")
	FLinearColor UnselectedFillColor = FLinearColor(0.025f, 0.03f, 0.04f, 0.94f);

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Ping")
	float UnselectedFrameAlpha = 0.88f;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Ping")
	FLinearColor TextColor = FLinearColor::White;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Ping")
	FLinearColor SelectedDarkTextColor = FLinearColor::Black;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Ping")
	float DarkTextLuminance = 0.35f;
};
