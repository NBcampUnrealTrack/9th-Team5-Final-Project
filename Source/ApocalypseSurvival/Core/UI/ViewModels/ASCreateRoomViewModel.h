#pragma once

#include "CoreMinimal.h"
#include "MVVMViewModelBase.h"
#include "ASCreateRoomViewModel.generated.h"

class UASSessionSubsystem;

USTRUCT(BlueprintType)
struct FASCreateRoomPresentation
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly) FText Notice;
	UPROPERTY(BlueprintReadOnly) FText SubmitLabel;
	UPROPERTY(BlueprintReadOnly) bool bIsHosting = false;

	bool operator==(const FASCreateRoomPresentation& Other) const
	{
		return bIsHosting == Other.bIsHosting && Notice.EqualTo(Other.Notice) && SubmitLabel.EqualTo(Other.SubmitLabel);
	}
};

UCLASS(BlueprintType)
class APOCALYPSESURVIVAL_API UASCreateRoomViewModel : public UMVVMViewModelBase
{
	GENERATED_BODY()

public:
	void Initialize(UASSessionSubsystem* Sessions, int32 Capacity, FString Destination, bool bHostInPlace, bool bConsumeReturnNotice);
	void Shutdown();
	void HostRoom(const FString& RoomName, bool bUsePassword, const FString& Password);
	void ValidateRoomForm(const FString& RoomName, bool bUsePassword, const FString& Password);
	void FailHosting(const FText& Message);

	UPROPERTY(BlueprintReadOnly, FieldNotify, Category = "Session") FASCreateRoomPresentation Presentation;
	FSimpleMulticastDelegate OnHostedInPlace;
	TMulticastDelegate<void(const FText&)> OnHostFailed;

private:
	static FText GetInputError(const FString& RoomName, bool bUsePassword, const FString& Password);
	void Publish(bool bIsHosting, const FText& Notice);
	UFUNCTION() void HandleSessionCreated(bool bSuccess);
	UFUNCTION() void HandleSessionJoined(bool bSuccess, const FString& ErrorMessage);

	UPROPERTY(Transient) TObjectPtr<UASSessionSubsystem> SessionSubsystem;
	FString LobbyDestination;
	int32 PublicConnections = 0;
	bool bUseCurrentLobby = false;
};
