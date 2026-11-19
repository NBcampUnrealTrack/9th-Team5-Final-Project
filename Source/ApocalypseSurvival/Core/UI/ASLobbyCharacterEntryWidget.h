#pragma once
#include "CoreMinimal.h"
#include "Blueprint/UserWidget.h"
#include "ASLobbyCharacterEntryWidget.generated.h"

class UASCharacterDefinition;
class UButton;
class UBorder;
class UTextBlock;
DECLARE_MULTICAST_DELEGATE_OneParam(FASLobbyCharacterChosen, int32);

UCLASS(Abstract)
class APOCALYPSESURVIVAL_API UASLobbyCharacterEntryWidget : public UUserWidget
{
	GENERATED_BODY()
public:
	void SetCharacter(const UASCharacterDefinition* Character, int32 Index);
	void UpdateSelection(bool bSelected, bool bEquipped);
	FASLobbyCharacterChosen OnChosen;
protected:
	virtual void NativeConstruct() override;
	UPROPERTY(meta = (BindWidget)) TObjectPtr<UButton> SelectButton;
	UPROPERTY(meta = (BindWidget)) TObjectPtr<UBorder> SelectionMarker;
	UPROPERTY(meta = (BindWidget)) TObjectPtr<UTextBlock> NameText;
	UPROPERTY(meta = (BindWidget)) TObjectPtr<UTextBlock> RoleText;
	UPROPERTY(meta = (BindWidget)) TObjectPtr<UTextBlock> EquippedText;
private:
	UFUNCTION() void Choose();
	int32 CharacterIndex = INDEX_NONE;
};
