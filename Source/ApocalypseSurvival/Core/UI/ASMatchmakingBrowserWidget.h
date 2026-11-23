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

protected:
	virtual void NativeOnInitialized() override;
	virtual void FailHosting(const FText& Message) override;

private:
	UFUNCTION() void ShowHome();
	UFUNCTION() void ShowJoin();
	UFUNCTION() void ShowCreate();
	UFUNCTION() void CreateRoom();
	UFUNCTION() void UpdatePasswordInput(bool bIsChecked);
	void UpdateCreateForm();
	UPROPERTY(Transient) TObjectPtr<UHorizontalBox> PageHeader;
	UPROPERTY(Transient) TObjectPtr<UTextBlock> PageTitle;
	UPROPERTY(Transient) TObjectPtr<UButton> BackButton;
	UPROPERTY(Transient) TObjectPtr<UButton> CreateButton;
	UPROPERTY(Transient) TObjectPtr<UEditableTextBox> RoomName;
	UPROPERTY(Transient) TObjectPtr<UEditableTextBox> RoomPassword;
	UPROPERTY(Transient) TObjectPtr<UCheckBox> RequirePassword;
};

UCLASS()
class UASMatchmakingRoomRow : public UUserWidget
{
	GENERATED_BODY()

public:
	void SetRoom(const FASSessionSearchResult& Room);
	void SetSelected(bool bSelected);
	int32 GetResultIndex() const { return ResultIndex; }
	TDelegate<void(int32)> OnSelected;

private:
	UFUNCTION() void Select();
	UPROPERTY(Transient) TObjectPtr<UButton> Button;
	int32 ResultIndex = INDEX_NONE;
};
