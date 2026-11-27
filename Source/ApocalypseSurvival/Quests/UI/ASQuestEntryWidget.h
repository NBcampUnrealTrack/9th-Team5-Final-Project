#pragma once
#include "CoreMinimal.h"
#include "Blueprint/UserWidget.h"
#include "ASQuestEntryWidget.generated.h"

class UImage;
class UPanelWidget;
class UTextBlock;
class UASQuestEntryViewModel;
struct FASQuestItemPresentation;

UCLASS(Abstract)
class APOCALYPSESURVIVAL_API UASQuestItemRowWidget : public UUserWidget
{
	GENERATED_BODY()

public:
	void SetItem(const FASQuestItemPresentation& Item);

private:
	UPROPERTY(meta = (BindWidget)) TObjectPtr<UImage> ItemIcon;
	UPROPERTY(meta = (BindWidget)) TObjectPtr<UWidget> ItemIconFrame;
	UPROPERTY(meta = (BindWidget)) TObjectPtr<UTextBlock> ItemName;
	UPROPERTY(meta = (BindWidget)) TObjectPtr<UTextBlock> ItemAcquisition;
};

UCLASS(Blueprintable)
class APOCALYPSESURVIVAL_API UASQuestEntryWidget : public UUserWidget
{
	GENERATED_BODY()

public:
	void SetViewModel(UASQuestEntryViewModel* Model);

	UPROPERTY(EditDefaultsOnly, Category = "Quest")
	TSubclassOf<UASQuestItemRowWidget> ItemRowClass;

protected:
	virtual void NativeConstruct() override;
	virtual void NativeDestruct() override;

private:
	void BindViewModel();
	void RefreshItemRows();

	UPROPERTY(meta = (BindWidgetOptional)) TObjectPtr<UPanelWidget> QuestItemRows;
	UPROPERTY(BlueprintReadOnly, meta = (BindWidgetOptional, AllowPrivateAccess = "true")) TObjectPtr<UTextBlock> QuestItems;
	UPROPERTY(Transient) TObjectPtr<UASQuestEntryViewModel> ViewModel;
};
