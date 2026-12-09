#pragma once

#include "CoreMinimal.h"
#include "Blueprint/UserWidget.h"
#include "Brushes/SlateNoResource.h"
#include "Engine/TimerHandle.h"
#include "Fonts/SlateFontInfo.h"
#include "MapSystem/Zone/Effects/ASZoneEffectDefinition.h"
#include "MVVMViewModelBase.h"
#include "ASZoneEffectHudWidget.generated.h"

class UBorder;
class UTextBlock;
class UVerticalBox;

/** 현재 구역의 이벤트와 효과, 잔류 피폭 피해 표시를 계산한다. */
UCLASS()
class APOCALYPSESURVIVAL_API UASZoneEffectHudViewModel : public UMVVMViewModelBase
{
	GENERATED_BODY()

public:
	void Refresh(const UObject* WorldContextObject);

	const TArray<FString>& GetDisplayedLines() const { return DisplayedLines; }
	const TArray<FText>& GetEventLines() const { return EventLines; }
	const TArray<FASZoneEffectDisplayLine>& GetEffectLines() const { return EffectLines; }

private:
	UPROPERTY(BlueprintReadOnly, FieldNotify, Category = "AS|Map|Zone Effects", meta = (AllowPrivateAccess = "true"))
	TArray<FString> DisplayedLines;

	TArray<FText> EventLines;
	TArray<FASZoneEffectDisplayLine> EffectLines;
	/** 줄 내용과 색이 바뀔 때만 알린다. */
	FString DisplayedSignature;
	TWeakObjectPtr<const UASZoneEffectDefinition> ValidatedEffectDefinition;
	bool bEffectDefinitionValid = false;
};

UCLASS(Abstract)
class APOCALYPSESURVIVAL_API UASZoneEffectHudRowWidget : public UUserWidget
{
	GENERATED_BODY()

public:
	void SetLine(const FText& Text, const FSlateFontInfo& Font, const FLinearColor& Color);

private:
	UPROPERTY(meta = (BindWidget))
	TObjectPtr<UTextBlock> LineText;
};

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
	FSlateBrush PanelBrush = FSlateNoResource();

	UPROPERTY(EditDefaultsOnly, Category = "Style")
	TSubclassOf<UASZoneEffectHudRowWidget> RowClass;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Style")
	FText Title;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Style")
	FLinearColor TitleColor = FLinearColor(0.8f, 0.8f, 0.8f, 1.0f);

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Style")
	FLinearColor EventColor = FLinearColor::Yellow;

	/** 플레이어에게 이로운 효과. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Style")
	FLinearColor BeneficialColor = FLinearColor(0.55f, 1.0f, 0.55f, 1.0f);

	/** 플레이어에게 불리한 효과. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Style")
	FLinearColor HarmfulColor = FLinearColor(1.0f, 0.5f, 0.45f, 1.0f);

	/** 패널 브러시를 지정하지 않았을 때 쓰는 색. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Style")
	FLinearColor BackgroundColor = FLinearColor(0.0f, 0.0f, 0.0f, 0.8f);

	UASZoneEffectHudWidget(const FObjectInitializer& ObjectInitializer);

	/** 지금 표시 중인 효과 줄. 로컬 PIE 테스트가 확인한다. */
	UFUNCTION(BlueprintPure, Category = "AS|Map|Zone Effects")
	TArray<FString> GetDisplayedLines() const { return ViewModel ? ViewModel->GetDisplayedLines() : TArray<FString>(); }

protected:
	virtual TSharedRef<SWidget> RebuildWidget() override;
	virtual void NativePreConstruct() override;
	virtual void NativeConstruct() override;
	virtual void NativeDestruct() override;

private:
	void Render();

	UPROPERTY(Transient)
	TObjectPtr<UASZoneEffectHudViewModel> ViewModel;

	UPROPERTY(meta = (BindWidgetOptional))
	TObjectPtr<UVerticalBox> List;

	UPROPERTY(meta = (BindWidgetOptional))
	TObjectPtr<UBorder> Panel;

	UPROPERTY(meta = (BindWidgetOptional))
	TObjectPtr<UTextBlock> TitleText;

	bool bWarnedAboutMissingList = false;
	FTimerHandle RefreshTimer;
};
