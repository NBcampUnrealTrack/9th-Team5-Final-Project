#pragma once

#include "CoreMinimal.h"
#include "Blueprint/UserWidget.h"
#include "Engine/TimerHandle.h"
#include "Fonts/SlateFontInfo.h"
#include "ASZoneEffectHudWidget.generated.h"

class UASZoneEffectDefinition;
class UVerticalBox;

/**
 * 미니맵 아래에 지금 받고 있는 구역 효과를 한 줄씩 보여 준다(예: "이동 속도 -10%").
 * 클라이언트가 복제된 구역 위험도와 구역 효과 정의로 서버와 같은 규칙으로 계산하며, 효과가 없으면 접힌다.
 * 관전 중에는 미니맵처럼 관전 대상의 구역을 따른다.
 * 블루프린트 자식 클래스는 이름이 "List"인 UVerticalBox를 포함한 레이아웃을 제공할 수 있다.
 */
UCLASS(meta = (DisplayName = "AS Zone Effect HUD"))
class APOCALYPSESURVIVAL_API UASZoneEffectHudWidget : public UUserWidget
{
	GENERATED_BODY()

public:
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Style")
	FSlateFontInfo Font;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Style")
	FText Title;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Style")
	FLinearColor TitleColor = FLinearColor(0.8f, 0.8f, 0.8f, 1.0f);

	/** 플레이어에게 이로운 효과. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Style")
	FLinearColor BeneficialColor = FLinearColor(0.55f, 1.0f, 0.55f, 1.0f);

	/** 플레이어에게 불리한 효과. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Style")
	FLinearColor HarmfulColor = FLinearColor(1.0f, 0.5f, 0.45f, 1.0f);

	/** 미니맵 머리 띠와 같은 반투명 검정. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Style")
	FLinearColor BackgroundColor = FLinearColor(0.0f, 0.0f, 0.0f, 0.7f);

	UASZoneEffectHudWidget(const FObjectInitializer& ObjectInitializer);

	/** 지금 표시 중인 효과 줄. 로컬 PIE 테스트가 확인한다. */
	UFUNCTION(BlueprintPure, Category = "AS|Map|Zone Effects")
	TArray<FString> GetDisplayedLines() const { return DisplayedLines; }

protected:
	virtual TSharedRef<SWidget> RebuildWidget() override;
	virtual void NativeConstruct() override;
	virtual void NativeDestruct() override;

private:
	void Refresh();

	UPROPERTY(meta = (BindWidgetOptional))
	TObjectPtr<UVerticalBox> List;

	bool bWarnedAboutMissingList = false;
	TWeakObjectPtr<const UASZoneEffectDefinition> ValidatedEffectDefinition;
	bool bEffectDefinitionValid = false;

	TArray<FString> DisplayedLines;
	/** 줄 내용과 색이 바뀔 때만 다시 만든다. */
	FString DisplayedSignature;
	FTimerHandle RefreshTimer;
};
