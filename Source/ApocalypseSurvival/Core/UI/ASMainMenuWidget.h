#pragma once

#include "CoreMinimal.h"
#include "Blueprint/UserWidget.h"
#include "ASMainMenuWidget.generated.h"

class UASSessionSubsystem;
class UTextBlock;
class UWidgetSwitcher;
class UButton;

UCLASS(Abstract)
class APOCALYPSESURVIVAL_API UASMainMenuWidget : public UUserWidget
{
	GENERATED_BODY()

public:
	UFUNCTION(BlueprintCallable, Category = "Session")
	void HostRoom(const FString& RoomName, bool bUsePassword, const FString& Password);
	UFUNCTION(BlueprintCallable, Category = "Session")
	void CloseMatchmaking();

	UPROPERTY(BlueprintReadOnly, Category = "Session")
	bool bIsHosting = false;

protected:
	UPROPERTY(BlueprintReadOnly, Category = "Menu", meta = (BindWidgetOptional))
	TObjectPtr<UWidgetSwitcher> ScreenSwitcher;
	UPROPERTY(BlueprintReadOnly, Category = "Session", meta = (BindWidgetOptional))
	TObjectPtr<UTextBlock> ConnectionStatusText;
	virtual void NativeConstruct() override;
	virtual void NativeDestruct() override;
	virtual FReply NativeOnKeyDown(const FGeometry& Geometry, const FKeyEvent& Event) override;

	UFUNCTION(BlueprintImplementableEvent, Category = "Session")
	void OnHostRoomFailed(const FText& Message);

	UPROPERTY(EditDefaultsOnly, Category = "Session", meta = (ClampMin = "2", ClampMax = "3"))
	int32 PublicConnections = 3;

	UPROPERTY(EditDefaultsOnly, Category = "Session")
	FString LobbyMapPath;
	int32 GetRoomCapacity() const;
	virtual void FailHosting(const FText& Message);

private:
	void SearchActiveJoinRoom();
	void SetConnectionNotice(const FText& Notice);
	FTimerHandle JoinRoomSearchTimer;
	UFUNCTION()
	void HandleSessionCreated(bool bSuccess);
	UFUNCTION()
	void HandleSessionJoined(bool bSuccess, const FString& ErrorMessage);

	UFUNCTION()
	void ValidateRoomInput();
	TWeakObjectPtr<UUserWidget> CreateRoomPanel;
	UPROPERTY(Transient)
	TObjectPtr<UButton> CreateRoomValidationButton;

	UPROPERTY(Transient)
	TObjectPtr<UASSessionSubsystem> SessionSubsystem;
};
