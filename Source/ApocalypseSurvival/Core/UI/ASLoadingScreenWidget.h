#pragma once

#include "Blueprint/UserWidget.h"
#include "ASLoadingScreenWidget.generated.h"

class UASLoadingScreenViewModel;
class UButton;
class UPanelWidget;
class UProgressBar;
class UTextBlock;
struct FASLoadingMemberPresentation;

UCLASS(Abstract)
class APOCALYPSESURVIVAL_API UASLoadingMemberWidget : public UUserWidget
{
	GENERATED_BODY()

public:
	void Render(const FASLoadingMemberPresentation& Member);

private:
	UPROPERTY(meta=(BindWidget)) TObjectPtr<UTextBlock> PlayerNameText;
	UPROPERTY(meta=(BindWidget)) TObjectPtr<UProgressBar> LoadingFill;
};

UCLASS(Abstract)
class APOCALYPSESURVIVAL_API UASLoadingScreenWidget : public UUserWidget
{
	GENERATED_BODY()

public:
	void SetViewModel(UASLoadingScreenViewModel* InViewModel);

protected:
	virtual void NativeConstruct() override;
	virtual void NativeDestruct() override;

private:
	UPROPERTY(meta=(BindWidget)) TObjectPtr<UTextBlock> TitleText;
	UPROPERTY(meta=(BindWidget)) TObjectPtr<UTextBlock> DetailText;
	UPROPERTY(meta=(BindWidget)) TObjectPtr<UWidget> BusyIndicator;
	UPROPERTY(meta=(BindWidget)) TObjectPtr<UWidget> PartyPanel;
	UPROPERTY(meta=(BindWidget)) TObjectPtr<UPanelWidget> PartyRows;
	UPROPERTY(meta=(BindWidget)) TObjectPtr<UButton> CancelButton;
	UPROPERTY(meta=(BindWidget)) TObjectPtr<UButton> MenuButton;
	UPROPERTY(EditDefaultsOnly, Category="Loading") TSubclassOf<UASLoadingMemberWidget> PartyRowClass;
	UPROPERTY(Transient) TObjectPtr<UASLoadingScreenViewModel> ViewModel;

	void Render();
	UFUNCTION() void HandleCancel();
	UFUNCTION() void HandleMenu();
};
