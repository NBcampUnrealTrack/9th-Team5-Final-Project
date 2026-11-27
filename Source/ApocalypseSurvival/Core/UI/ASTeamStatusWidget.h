#pragma once

#include "CoreMinimal.h"
#include "Blueprint/UserWidget.h"
#include "ASTeamStatusWidget.generated.h"

class UASTeamMemberViewModel;
class UASTeamStatusViewModel;
class UButton;
class UTextBlock;
class UProgressBar;
class UVerticalBox;

UCLASS(Blueprintable)
class APOCALYPSESURVIVAL_API UASTeamMemberWidget : public UUserWidget
{
	GENERATED_BODY()

public:
	void SetViewModel(UASTeamMemberViewModel* Model);

protected:
	virtual void NativeConstruct() override;
	virtual void NativeDestruct() override;
	UPROPERTY(BlueprintReadOnly, meta = (BindWidgetOptional))
	TObjectPtr<UButton> FocusButton;
	UPROPERTY(BlueprintReadOnly, meta = (BindWidget))
	TObjectPtr<UTextBlock> PlayerNameText;
	UPROPERTY(BlueprintReadOnly, meta = (BindWidget))
	TObjectPtr<UTextBlock> HealthText;
	UPROPERTY(BlueprintReadOnly, meta = (BindWidget))
	TObjectPtr<UTextBlock> StatusText;
	UPROPERTY(BlueprintReadOnly, meta = (BindWidget))
	TObjectPtr<UProgressBar> HealthBar;
	UPROPERTY(Transient, BlueprintReadOnly)
	TObjectPtr<UASTeamMemberViewModel> ViewModel;

private:
	UFUNCTION()
	void HandleFocusClicked();
	void RefreshView();
};

UCLASS(Blueprintable, meta = (DisplayName = "AS Team Status HUD"))
class APOCALYPSESURVIVAL_API UASTeamStatusWidget : public UUserWidget
{
	GENERATED_BODY()

public:
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Team HUD")
	TSubclassOf<UASTeamMemberWidget> MemberWidgetClass;

protected:
	virtual void NativeConstruct() override;
	virtual void NativeDestruct() override;
	UPROPERTY(BlueprintReadOnly, meta = (BindWidget))
	TObjectPtr<UVerticalBox> TeamList;
	UPROPERTY(Transient, BlueprintReadOnly)
	TObjectPtr<UASTeamStatusViewModel> ViewModel;

private:
	void RefreshRoster();
	void RebuildRows();
	FTimerHandle RefreshTimer;
};
