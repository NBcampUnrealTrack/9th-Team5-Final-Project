#pragma once
#include "CoreMinimal.h"
#include "Blueprint/UserWidget.h"
#include "ASPrivateLobbyPanelWidget.generated.h"

class UButton;
class UTextBlock;
class UASCharacterRoster;
class UVerticalBox;
class UASLobbyCharacterEntryWidget;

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
	UFUNCTION(BlueprintCallable, Category = "PrivateLobby")
	void SelectCharacter(int32 Index);
protected:
	virtual void NativeConstruct() override;
	virtual void NativeDestruct() override;
	virtual FReply NativeOnPreviewKeyDown(const FGeometry& Geometry, const FKeyEvent& Event) override;
	virtual FReply NativeOnKeyDown(const FGeometry& Geometry, const FKeyEvent& Event) override;
	UPROPERTY(meta = (BindWidgetOptional)) TObjectPtr<UButton> CloseButton;
	UPROPERTY(meta = (BindWidgetOptional)) TObjectPtr<UButton> NextButton;
	UPROPERTY(meta = (BindWidgetOptional)) TObjectPtr<UButton> PreviousButton;
	UPROPERTY(meta = (BindWidgetOptional)) TObjectPtr<UButton> ApplyButton;
	UPROPERTY(meta = (BindWidgetOptional)) TObjectPtr<UTextBlock> CharacterNameText;
	UPROPERTY(meta = (BindWidgetOptional)) TObjectPtr<UTextBlock> StatusText;
	UPROPERTY(meta = (BindWidgetOptional)) TObjectPtr<UTextBlock> CharacterTitleText;
	UPROPERTY(meta = (BindWidgetOptional)) TObjectPtr<UTextBlock> CharacterMetaText;
	UPROPERTY(meta = (BindWidgetOptional)) TObjectPtr<UTextBlock> DescriptionText;
	UPROPERTY(meta = (BindWidgetOptional)) TObjectPtr<UTextBlock> AbilityNameText;
	UPROPERTY(meta = (BindWidgetOptional)) TObjectPtr<UTextBlock> SkillDetailsText;
	UPROPERTY(meta = (BindWidgetOptional)) TObjectPtr<UTextBlock> CurrentCharacterText;
	UPROPERTY(meta = (BindWidgetOptional)) TObjectPtr<UTextBlock> ApplyLabel;
	UPROPERTY(meta = (BindWidgetOptional)) TObjectPtr<UVerticalBox> CharacterList;
	UPROPERTY(EditDefaultsOnly, Category = "PrivateLobby|UI")
	TSoftClassPtr<UASLobbyCharacterEntryWidget> CharacterEntryClass;
	UPROPERTY(EditDefaultsOnly, Category = "PrivateLobby|Layout")
	FMargin CharacterEntryPadding = FMargin(0, 0, 0, 8);
	UPROPERTY(EditDefaultsOnly, Category = "PrivateLobby|Input")
	FKey ApplyCharacterKey = EKeys::F;
private:
	UPROPERTY() TObjectPtr<const UASCharacterRoster> Roster;
	void CycleCharacter(int32 Direction);
	void RefreshCharacter();
	void HandleCharacterApplied(int32 Index, bool bSuccess);
	void BuildCharacterList();
	UPROPERTY() TArray<TObjectPtr<UASLobbyCharacterEntryWidget>> Entries;
	TArray<int32> EntryIndices;
	int32 SelectedIndex = INDEX_NONE;
};
