#pragma once
#include "CoreMinimal.h"
#include "Blueprint/UserWidget.h"
#include "Components/ComboBoxString.h"
#include "Core/Framework/ASSessionSubsystem.h"
#include "ASJoinRoomWidget.generated.h"

class UButton;
class UTextBlock;
class UEditableTextBox;
class UScrollBox;
class UASMatchmakingRoomRow;

UCLASS()
class APOCALYPSESURVIVAL_API UASJoinRoomWidget : public UUserWidget
{
	GENERATED_BODY()
public:
	UFUNCTION(BlueprintCallable, Category = "Session")
	void SearchRooms();
	UFUNCTION(BlueprintCallable, Category = "Session")
	void JoinSelectedRoom();
	UFUNCTION(BlueprintCallable, Category = "Session")
	void JoinRoomByCode();
	UFUNCTION(BlueprintCallable, Category = "Session")
	void JoinRoom(int32 ResultIndex);
	UPROPERTY(BlueprintReadOnly, Category = "Session")
	TArray<FASSessionSearchResult> AvailableRooms;

protected:
	virtual void NativeOnInitialized() override;
	virtual void NativeConstruct() override;
	virtual void NativeDestruct() override;
	UFUNCTION(BlueprintImplementableEvent, Category = "Session")
	void OnRoomListUpdated(bool bSuccess);
	UPROPERTY(meta = (BindWidgetOptional))
	TObjectPtr<UButton> SearchRoomsButton;
	UPROPERTY(meta = (BindWidgetOptional))
	TObjectPtr<UButton> JoinRoomButton;
	UPROPERTY(meta = (BindWidgetOptional))
	TObjectPtr<UComboBoxString> RoomComboBox;
	UPROPERTY(meta = (BindWidgetOptional))
	TObjectPtr<UTextBlock> RoomStatusText;
	UPROPERTY(BlueprintReadOnly, Category = "Session", meta = (BindWidgetOptional))
	TObjectPtr<UEditableTextBox> PasswordTextBox;
	UPROPERTY(BlueprintReadOnly, Category = "Session", meta = (BindWidgetOptional))
	TObjectPtr<UEditableTextBox> RoomCodeTextBox;
	UPROPERTY(meta = (BindWidgetOptional))
	TObjectPtr<UButton> JoinByCodeButton;

private:
	friend class FASMatchmakingBrowserTest;
	void EnsureRoomCodeControls();
	void RefreshRoomList();
	void SelectRoom(int32 ResultIndex);
	const FASSessionSearchResult* GetSelectedRoom() const;
	UFUNCTION()
	void HandleFilterChanged(const FText& Text);
	UPROPERTY(Transient)
	TObjectPtr<UScrollBox> RoomList;
	UPROPERTY(Transient)
	TObjectPtr<UEditableTextBox> FilterTextBox;
	UPROPERTY(Transient)
	TObjectPtr<UTextBlock> RoomCountText;
	UPROPERTY(Transient)
	TObjectPtr<UTextBlock> EmptyRoomListText;
	UPROPERTY(Transient)
	TObjectPtr<UTextBlock> SelectedRoomText;
	UPROPERTY(Transient)
	TArray<TObjectPtr<UASMatchmakingRoomRow>> RoomRows;
	int32 SelectedRoomIndex = INDEX_NONE;
	UPROPERTY(Transient)
	TObjectPtr<UEditableTextBox> CodePasswordTextBox;
	UPROPERTY(Transient)
	TObjectPtr<UTextBlock> CodeStatusText;
	UFUNCTION()
	void HandleRoomSelectionChanged(FString SelectedItem, ESelectInfo::Type SelectionType);
	void UpdatePasswordVisibility();
	UFUNCTION()
	void HandlePasswordChanged(const FText& Text);
	UFUNCTION()
	void HandleRoomCodeChanged(const FText& Text);
	FString LastValidPassword;
	FString LastValidRoomCode;
	UFUNCTION()
	void HandleSessionsFound(bool bSuccess, const TArray<FASSessionSearchResult>& Results);
	UFUNCTION()
	void HandleSessionJoined(bool bSuccess, const FString& ErrorMessage);
	void SetStatus(const FString& Message);
	void UpdateButtons();
	bool bSearching = false;
	bool bSearchFailed = false;
	bool bJoining = false;
	UPROPERTY(Transient)
	TObjectPtr<UASSessionSubsystem> SessionSubsystem;
};
