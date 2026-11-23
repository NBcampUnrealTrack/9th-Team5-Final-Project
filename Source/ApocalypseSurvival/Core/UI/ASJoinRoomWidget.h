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
class UASJoinRoomViewModel;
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
	UPROPERTY(BlueprintReadOnly, Transient, Category = "Session|MVVM")
	TObjectPtr<UASJoinRoomViewModel> JoinRoomViewModel;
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
	void ApplyPresentation();
	void SelectRoom(int32 ResultIndex);
	UFUNCTION()
	void HandleFilterChanged(const FText& Text);
	UPROPERTY(meta = (BindWidgetOptional))
	TObjectPtr<UScrollBox> RoomList;
	UPROPERTY(meta = (BindWidgetOptional))
	TObjectPtr<UEditableTextBox> FilterTextBox;
	UPROPERTY(meta = (BindWidgetOptional))
	TObjectPtr<UTextBlock> RoomCountText;
	UPROPERTY(meta = (BindWidgetOptional))
	TObjectPtr<UTextBlock> EmptyRoomListText;
	UPROPERTY(meta = (BindWidgetOptional))
	TObjectPtr<UTextBlock> SelectedRoomText;
	UPROPERTY(Transient)
	TArray<TObjectPtr<UASMatchmakingRoomRow>> RoomRows;
	UPROPERTY(meta = (BindWidgetOptional))
	TObjectPtr<UEditableTextBox> CodePasswordTextBox;
	UPROPERTY(Transient)
	TObjectPtr<UTextBlock> CodeStatusText;
	UPROPERTY(EditDefaultsOnly, Category = "Matchmaking|Appearance")
	TSubclassOf<UASMatchmakingRoomRow> RoomRowClass;
	UPROPERTY(EditDefaultsOnly, Category = "Matchmaking|Appearance")
	FMargin RoomRowPadding = FMargin(0.f, 0.f, 10.f, 6.f);
	UFUNCTION()
	void HandleRoomSelectionChanged(FString SelectedItem, ESelectInfo::Type SelectionType);
	UFUNCTION()
	void HandlePasswordChanged(const FText& Text);
	UFUNCTION()
	void HandleRoomCodeChanged(const FText& Text);
	bool bUpdatingRoomCombo = false;
};
