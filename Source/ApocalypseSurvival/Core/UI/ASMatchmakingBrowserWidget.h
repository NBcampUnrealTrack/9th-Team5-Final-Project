#pragma once

#include "CoreMinimal.h"
#include "Blueprint/UserWidget.h"
#include "Core/UI/ASMainMenuWidget.h"
#include "ASMatchmakingBrowserWidget.generated.h"

class UCheckBox;
class UEditableTextBox;
class UHorizontalBox;
struct FASSessionSearchResult;

UCLASS()
class APOCALYPSESURVIVAL_API UASMatchmakingBrowserWidget : public UASMainMenuWidget
{
	GENERATED_BODY()

public:
	bool HandleBackRequest();

protected:
	virtual void NativeOnInitialized() override;
	virtual void ApplyHostingPresentation() override;

private:
	UFUNCTION() void ShowHome();
	UFUNCTION() void ShowJoin();
	UFUNCTION() void ShowCreate();
	UFUNCTION() void CreateRoom();
	UFUNCTION() void UpdatePasswordInput(bool bIsChecked);
	UPROPERTY(meta = (BindWidget)) TObjectPtr<UHorizontalBox> PageHeader;
	UPROPERTY(meta = (BindWidget)) TObjectPtr<UTextBlock> PageTitle;
	UPROPERTY(meta = (BindWidget)) TObjectPtr<UWidget> HomePage;
	UPROPERTY(meta = (BindWidget)) TObjectPtr<UWidget> CreateRoomPage;
	UPROPERTY(meta = (BindWidget)) TObjectPtr<UWidget> JoinRoomPage;
	UPROPERTY(meta = (BindWidget)) TObjectPtr<UButton> BackButton;
	UPROPERTY(meta = (BindWidget)) TObjectPtr<UButton> CreateBackButton;
	UPROPERTY(meta = (BindWidget)) TObjectPtr<UButton> OpenCreateButton;
	UPROPERTY(meta = (BindWidget)) TObjectPtr<UButton> OpenJoinButton;
	UPROPERTY(meta = (BindWidget)) TObjectPtr<UButton> CreateButton;
	UPROPERTY(meta = (BindWidget)) TObjectPtr<UTextBlock> CreateButtonLabel;
	UPROPERTY(meta = (BindWidget)) TObjectPtr<UTextBlock> RoomCapacityText;
	UPROPERTY(meta = (BindWidget)) TObjectPtr<UEditableTextBox> RoomName;
	UPROPERTY(meta = (BindWidget)) TObjectPtr<UEditableTextBox> RoomPassword;
	UPROPERTY(meta = (BindWidget)) TObjectPtr<UCheckBox> RequirePassword;
};

UCLASS()
class APOCALYPSESURVIVAL_API UASMatchmakingRoomRow : public UUserWidget
{
	GENERATED_BODY()

public:
	void SetRoom(const FASSessionSearchResult& Room);
	void SetSelected(bool bSelected);
	int32 GetResultIndex() const { return ResultIndex; }
	TDelegate<void(int32)> OnSelected;

protected:
	virtual void NativeOnInitialized() override;
	UPROPERTY(EditDefaultsOnly, Category = "Matchmaking|Appearance")
	FButtonStyle SelectedStyle;

private:
	UFUNCTION() void Select();
	UPROPERTY(meta = (BindWidget)) TObjectPtr<UButton> Button;
	UPROPERTY(meta = (BindWidget)) TObjectPtr<UTextBlock> RoomNameText;
	UPROPERTY(meta = (BindWidget)) TObjectPtr<UTextBlock> CapacityText;
	UPROPERTY(meta = (BindWidget)) TObjectPtr<UTextBlock> AccessText;
	UPROPERTY(Transient) FButtonStyle UnselectedStyle;
	int32 ResultIndex = INDEX_NONE;
};
