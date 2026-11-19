#pragma once

#include "CoreMinimal.h"
#include "Blueprint/UserWidget.h"
#include "ASResultWidget.generated.h"

class UButton;
class UTextBlock;
class UPanelWidget;
class UASRunResultComponent;
class UASRunRewardComponent;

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
	UPROPERTY(meta=(BindWidgetOptional)) TObjectPtr<UTextBlock> PlayTimeText;
	UPROPERTY(meta=(BindWidgetOptional)) TObjectPtr<UTextBlock> TeamScoreText;
	UPROPERTY(meta=(BindWidgetOptional)) TObjectPtr<UTextBlock> RewardStatusText;
	UPROPERTY(meta=(BindWidgetOptional)) TObjectPtr<UPanelWidget> RewardListPanel;
	UPROPERTY(meta=(BindWidgetOptional)) TObjectPtr<UButton> RetrySaveButton;
private:
	UFUNCTION() void RefreshResult();
	UFUNCTION() void RetrySave();
	TWeakObjectPtr<UASRunResultComponent> ResultSource;
	TWeakObjectPtr<UASRunRewardComponent> RewardSource;
	TArray<FGuid> RenderedModules;
};
