#pragma once

#include "CoreMinimal.h"
#include "Blueprint/UserWidget.h"
#include "ASResultWidget.generated.h"

class UButton;
class UTextBlock;
class UPanelWidget;
class UASRunResultViewModel;
class UWidget;

UCLASS(Abstract)
class APOCALYPSESURVIVAL_API UASResultWidget : public UUserWidget
{
	GENERATED_BODY()

public:
	UFUNCTION(BlueprintCallable, Category = "Session")
	void ReturnToLobby();

protected:
	virtual void NativeConstruct() override;
	virtual void NativeDestruct() override;

	UPROPERTY(BlueprintReadOnly, Category = "Session", meta = (BindWidget))
	TObjectPtr<UButton> MainMenuButton;
	UPROPERTY(meta=(BindWidgetOptional)) TObjectPtr<UTextBlock> ResultTitleText;
	UPROPERTY(meta=(BindWidgetOptional)) TObjectPtr<UTextBlock> RunResultSubtitle;
	UPROPERTY(meta=(BindWidgetOptional)) TObjectPtr<UWidget> RunResultsBackdrop;
	UPROPERTY(meta=(BindWidgetOptional)) TObjectPtr<UWidget> WipeIntroOverlay;
	UPROPERTY(meta=(BindWidgetOptional)) TObjectPtr<UTextBlock> PlayTimeText;
	UPROPERTY(meta=(BindWidgetOptional)) TObjectPtr<UTextBlock> TeamScoreText;
	UPROPERTY(meta=(BindWidgetOptional)) TObjectPtr<UTextBlock> RewardStatusText;
	UPROPERTY(meta=(BindWidgetOptional)) TObjectPtr<UPanelWidget> RewardListPanel;
	UPROPERTY(meta=(BindWidgetOptional)) TObjectPtr<UButton> RetrySaveButton;

	UPROPERTY(EditDefaultsOnly, Category = "Run Result", meta = (ClampMin = "0.0", Units = "s"))
	float WipeIntroSeconds = 2.0f;

	UPROPERTY(EditDefaultsOnly, Category = "Run Result", meta = (ClampMin = "0.0", Units = "s"))
	float WipeFadeSeconds = 0.35f;

private:
	void Render();
	void RenderWipeOpacity();
	UFUNCTION() void RetrySave();
	UPROPERTY(Transient) TObjectPtr<UASRunResultViewModel> ViewModel;
	TArray<FGuid> RenderedModules;
};
