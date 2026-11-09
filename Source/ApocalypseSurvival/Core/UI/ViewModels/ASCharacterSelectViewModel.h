#pragma once

#include "CoreMinimal.h"
#include "MVVMViewModelBase.h"
#include "Characters/Player/UI/ASCharacterSelectWidget.h"
#include "ASCharacterSelectViewModel.generated.h"

class AASLobbyGameState;

UCLASS(BlueprintType)
class APOCALYPSESURVIVAL_API UASCharacterSelectViewModel : public UMVVMViewModelBase
{
	GENERATED_BODY()

public:
	void RefreshSelection(int32 Index, const FASCharacterDisplayInfo& Info);
	void RefreshNetwork(const AASLobbyGameState* State, int32 LocalPlayerId, float RemainingTime, bool bRequestPending);
	const FText& GetSelectionTimeText() const { return SelectionTimeText; }
	const FText& GetSelectionStatusText() const { return SelectionStatusText; }
	const FText& GetConfirmText() const { return ConfirmText; }
	const FText& GetPlayerListText() const { return PlayerListText; }
	bool IsReadyEnabled() const { return bReadyEnabled; }
	bool IsSelectionEnabled() const { return bSelectionEnabled; }
	const FASCharacterDisplayInfo& GetSelectedCharacterInfo() const { return SelectedCharacterInfo; }

private:
	UPROPERTY(BlueprintReadOnly, FieldNotify, Category = "CharacterSelect", meta = (AllowPrivateAccess = "true"))
	FASCharacterDisplayInfo SelectedCharacterInfo;
	UPROPERTY(BlueprintReadOnly, FieldNotify, Category = "CharacterSelect", meta = (AllowPrivateAccess = "true"))
	int32 SelectedIndex = INDEX_NONE;
	UPROPERTY(BlueprintReadOnly, FieldNotify, Category = "CharacterSelect", meta = (AllowPrivateAccess = "true"))
	FText SelectionTimeText;
	UPROPERTY(BlueprintReadOnly, FieldNotify, Category = "CharacterSelect", meta = (AllowPrivateAccess = "true"))
	FText SelectionStatusText;
	UPROPERTY(BlueprintReadOnly, FieldNotify, Category = "CharacterSelect", meta = (AllowPrivateAccess = "true"))
	FText ConfirmText;
	UPROPERTY(BlueprintReadOnly, FieldNotify, Category = "CharacterSelect", meta = (AllowPrivateAccess = "true"))
	FText PlayerListText;
	UPROPERTY(BlueprintReadOnly, FieldNotify, Category = "CharacterSelect", meta = (AllowPrivateAccess = "true"))
	bool bReadyEnabled = false;
	UPROPERTY(BlueprintReadOnly, FieldNotify, Category = "CharacterSelect", meta = (AllowPrivateAccess = "true"))
	bool bSelectionEnabled = false;
};
