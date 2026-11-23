#pragma once

#include "Blueprint/UserWidget.h"
#include "GameplayTagContainer.h"
#include "ASStatusEffectIconListWidget.generated.h"

class UASStatusEffectIconWidget;
class UASStatusEffectListViewModel;
class UHorizontalBox;

UCLASS(Abstract, Blueprintable)
class APOCALYPSESURVIVAL_API UASStatusEffectIconListWidget : public UUserWidget
{
	GENERATED_BODY()

public:
	void SetViewModel(UASStatusEffectListViewModel* Model);

protected:
	virtual void NativeConstruct() override;
	virtual void NativeDestruct() override;

	UPROPERTY(meta = (BindWidget))
	TObjectPtr<UHorizontalBox> IconsPanel;

	UPROPERTY(EditDefaultsOnly, Category = "Status Effect")
	TSubclassOf<UASStatusEffectIconWidget> IconWidgetClass;

private:
	void UnbindViewModel();
	void RefreshIcons();

	UPROPERTY(Transient)
	TObjectPtr<UASStatusEffectListViewModel> ViewModel;

	UPROPERTY(Transient)
	TMap<FGameplayTag, TObjectPtr<UASStatusEffectIconWidget>> IconsByTag;

	FDelegateHandle ActiveEffectsChangedHandle;
};
