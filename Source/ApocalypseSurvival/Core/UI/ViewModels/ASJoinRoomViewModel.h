#pragma once

#include "CoreMinimal.h"
#include "Core/Framework/ASSessionSubsystem.h"
#include "MVVMViewModelBase.h"
#include "ASJoinRoomViewModel.generated.h"

USTRUCT(BlueprintType)
struct FASJoinRoomPresentation
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly) FText Status;
	UPROPERTY(BlueprintReadOnly) FText RoomCount;
	UPROPERTY(BlueprintReadOnly) FText EmptyListMessage;
	UPROPERTY(BlueprintReadOnly) FText SelectedRoomName;
	UPROPERTY(BlueprintReadOnly) int32 SelectedRoomIndex = INDEX_NONE;
	UPROPERTY(BlueprintReadOnly) bool bIdle = true;
	UPROPERTY(BlueprintReadOnly) bool bCanJoinSelected = false;
	UPROPERTY(BlueprintReadOnly) bool bCanJoinByCode = false;
	UPROPERTY(BlueprintReadOnly) bool bShowPassword = false;

	bool operator==(const FASJoinRoomPresentation& Other) const;
};

UCLASS(BlueprintType)
class APOCALYPSESURVIVAL_API UASJoinRoomViewModel : public UMVVMViewModelBase
{
	GENERATED_BODY()

public:
	void Initialize(UASSessionSubsystem* Sessions, bool bUseRoomList, bool bHasSeparateCodePassword);
	void Shutdown();
	void SearchRooms();
	void JoinRoom(int32 ResultIndex, const FString& EnteredPassword);
	void JoinByCode(const FString& EnteredCode, const FString& EnteredPassword);
	void FilterRooms(const FString& FilterText);
	void SelectRoom(int32 ResultIndex);
	void SetPassword(const FString& Input);
	void SetRoomCode(const FString& Input);
	const FString& GetPassword() const { return Password; }
	const FString& GetRoomCode() const { return RoomCode; }
	const TArray<FASSessionSearchResult>& GetAvailableRooms() const { return AvailableRooms; }

	UPROPERTY(BlueprintReadOnly, FieldNotify, Category = "Session") FASJoinRoomPresentation Presentation;
	// Positions in AvailableRooms. Selection and join requests use the session's result index.
	UPROPERTY(BlueprintReadOnly, FieldNotify, Category = "Session") TArray<int32> VisibleRoomPositions;
	TMulticastDelegate<void(bool)> OnRoomListUpdated;
	FSimpleMulticastDelegate OnPasswordRequired;

private:
	friend class FASMatchmakingBrowserTest;
	UFUNCTION() void HandleSessionsFound(bool bSuccess, const TArray<FASSessionSearchResult>& Results);
	UFUNCTION() void HandleSessionJoined(bool bSuccess, const FString& ErrorMessage);
	const FASSessionSearchResult* FindRoom(int32 ResultIndex) const;
	void RefreshRooms();
	void Publish();

	UPROPERTY(Transient) TObjectPtr<UASSessionSubsystem> SessionSubsystem;
	TArray<FASSessionSearchResult> AvailableRooms;
	FString Filter;
	FString Password;
	FString RoomCode;
	FText Status;
	int32 SelectedRoomIndex = INDEX_NONE;
	bool bRoomList = false;
	bool bSeparateCodePassword = false;
	bool bSearching = false;
	bool bSearchFailed = false;
	bool bJoining = false;
};
