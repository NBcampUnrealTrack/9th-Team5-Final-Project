#pragma once

#include "CoreMinimal.h"
#include "Blueprint/UserWidget.h"
#include "Core/UI/ViewModels/ASLobbyPartyViewModel.h"
#include "ASLobbyPartyHUDWidget.generated.h"

class UButton;
class UBorder;
class UImage;
class UTextBlock;
class UPanelWidget;
class AASLobbyGameState;
class AGameStateBase;

UCLASS(Blueprintable)
class APOCALYPSESURVIVAL_API UASLobbyPartyMemberWidget : public UUserWidget
{
	GENERATED_BODY()
public:
	void SetMember(const FASLobbyPartyMember& Member);
protected:
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="Lobby|Appearance") FLinearColor LocalNameColor = FLinearColor(.66f,.53f,.28f);
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="Lobby|Appearance") FLinearColor OtherNameColor = FLinearColor(.83f,.82f,.75f);
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="Lobby|Appearance") FLinearColor ReadyTextColor = FLinearColor(.66f,.53f,.28f);
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="Lobby|Appearance") FLinearColor WaitingTextColor = FLinearColor(.43f,.46f,.42f);
	UPROPERTY(EditDefaultsOnly, Category="Lobby|Appearance") FLinearColor ReadyBadgeColor = FLinearColor(.32f, .80f, .54f);
	UPROPERTY(EditDefaultsOnly, Category="Lobby|Appearance") FLinearColor WaitingBadgeColor = FLinearColor(.016f, .021f, .027f);
	UPROPERTY(meta=(BindWidgetOptional)) TObjectPtr<UImage> ProfileImage;
	UPROPERTY(meta=(BindWidgetOptional)) TObjectPtr<UTextBlock> ProfileFallback;
	UPROPERTY(meta=(BindWidgetOptional)) TObjectPtr<UTextBlock> PlayerNameText;
	UPROPERTY(meta=(BindWidgetOptional)) TObjectPtr<UTextBlock> ReadyStateText;
	UPROPERTY(meta=(BindWidgetOptional)) TObjectPtr<UImage> ReadyShade;
	UPROPERTY(meta=(BindWidgetOptional)) TObjectPtr<UTextBlock> ReadyCheck;
private:
	UPROPERTY(meta=(BindWidgetOptional)) TObjectPtr<UBorder> ReadyBadge;
};

/** Compact room controls shown after the player minimizes matchmaking. */
UCLASS(Blueprintable)
class APOCALYPSESURVIVAL_API UASLobbyPartyHUDWidget : public UUserWidget
{
	GENERATED_BODY()
public:
	UASLobbyPartyHUDWidget(const FObjectInitializer& Initializer);
	UFUNCTION(BlueprintCallable, Category="Lobby") void RefreshParty();
	UFUNCTION(BlueprintCallable, Category="Lobby") void ToggleReady();
	UFUNCTION(BlueprintCallable, Category="Lobby") void StartGame();
	UFUNCTION(BlueprintCallable, Category="Lobby") void OpenMatchmaking();
	void SetMatchmakingMinimized(bool bMinimized);
	UFUNCTION(BlueprintPure, Category="Lobby") UASLobbyPartyViewModel* GetViewModel() const { return ViewModel; }
protected:
	virtual void NativeConstruct() override;
	virtual void NativeDestruct() override;
	UPROPERTY(meta=(BindWidget)) TObjectPtr<UPanelWidget> MembersPanel;
	UPROPERTY(meta=(BindWidget)) TObjectPtr<UButton> ReadyButton;
	UPROPERTY(meta=(BindWidget)) TObjectPtr<UButton> StartGameButton;
	UPROPERTY(meta=(BindWidgetOptional)) TObjectPtr<UButton> ExpandPartyButton;
	UPROPERTY(meta=(BindWidget)) TObjectPtr<UTextBlock> ReadyLabel;
	UPROPERTY(meta=(BindWidget)) TObjectPtr<UTextBlock> PartyTitleText;
	UPROPERTY(meta=(BindWidget)) TObjectPtr<UTextBlock> PartyStatusText;
	UPROPERTY(EditDefaultsOnly,Category="Lobby|UI") TSoftClassPtr<UASLobbyPartyMemberWidget> MemberWidgetClass;
private:
	void HandleGameStateSet(AGameStateBase* State);
	void ApplyPartyPresentation();
	UFUNCTION() void HandleSessionChanged(bool bSuccess);
	UFUNCTION() void HandleSessionJoined(bool bSuccess, const FString& ErrorMessage);
	bool bMatchmakingMinimized = false;
	UPROPERTY(Transient) TObjectPtr<UASLobbyPartyViewModel> ViewModel;
	UPROPERTY(Transient) TObjectPtr<AASLobbyGameState> BoundState;
	UPROPERTY(Transient) TArray<TObjectPtr<UASLobbyPartyMemberWidget>> Rows;
	FTimerHandle RefreshTimer;
};
