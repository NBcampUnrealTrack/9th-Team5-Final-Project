#pragma once
#include "CoreMinimal.h"
#include "Blueprint/UserWidget.h"
#include "ASPrivateLobbyPanelWidget.generated.h"

class UButton;
class UTextBlock;
class UASCharacterRoster;

/** Designer-authored hub window. Character changes happen in the current world. */
UCLASS(Abstract)
class APOCALYPSESURVIVAL_API UASPrivateLobbyPanelWidget : public UUserWidget
{
	GENERATED_BODY()
public:
	UASPrivateLobbyPanelWidget(const FObjectInitializer& Initializer);
	UFUNCTION(BlueprintCallable, Category = "PrivateLobby")
	void ClosePanel();
	UFUNCTION(BlueprintCallable, Category = "PrivateLobby")
	void NextCharacter();
	UFUNCTION(BlueprintCallable, Category = "PrivateLobby")
	void PreviousCharacter();
	UFUNCTION(BlueprintCallable, Category = "PrivateLobby")
	void ApplyCharacter();
protected:
	virtual void NativeConstruct() override;
	virtual FReply NativeOnKeyDown(const FGeometry& Geometry, const FKeyEvent& Event) override;
	UPROPERTY(meta = (BindWidgetOptional)) TObjectPtr<UButton> CloseButton;
	UPROPERTY(meta = (BindWidgetOptional)) TObjectPtr<UButton> NextButton;
	UPROPERTY(meta = (BindWidgetOptional)) TObjectPtr<UButton> PreviousButton;
	UPROPERTY(meta = (BindWidgetOptional)) TObjectPtr<UButton> ApplyButton;
	UPROPERTY(meta = (BindWidgetOptional)) TObjectPtr<UTextBlock> CharacterNameText;
	UPROPERTY(meta = (BindWidgetOptional)) TObjectPtr<UTextBlock> StatusText;
private:
	UPROPERTY() TObjectPtr<const UASCharacterRoster> Roster;
	void CycleCharacter(int32 Direction);
	void RefreshCharacter();
	int32 SelectedIndex = INDEX_NONE;
};
