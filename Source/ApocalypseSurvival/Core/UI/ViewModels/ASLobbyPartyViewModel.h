#pragma once

#include "CoreMinimal.h"
#include "MVVMViewModelBase.h"
#include "ASLobbyPartyViewModel.generated.h"

class AASLobbyGameState;
class APlayerState;
class UTexture2D;
class UASSessionSubsystem;

USTRUCT(BlueprintType)
struct FASLobbyPartyMember
{
	GENERATED_BODY()
	UPROPERTY(BlueprintReadOnly) int32 PlayerId = INDEX_NONE;
	UPROPERTY(BlueprintReadOnly) FText Name;
	UPROPERTY(BlueprintReadOnly) bool bHost = false;
	UPROPERTY(BlueprintReadOnly) bool bLocal = false;
	UPROPERTY(BlueprintReadOnly) bool bReady = false;
	UPROPERTY(BlueprintReadOnly) TObjectPtr<UTexture2D> Picture;
	bool operator==(const FASLobbyPartyMember& Other) const;
};

USTRUCT(BlueprintType)
struct FASLobbyPartyPresentation
{
	GENERATED_BODY()
	UPROPERTY(BlueprintReadOnly) TArray<FASLobbyPartyMember> Members;
	UPROPERTY(BlueprintReadOnly) FText Title;
	UPROPERTY(BlueprintReadOnly) FText Status;
	UPROPERTY(BlueprintReadOnly) FText ReadyLabel;
	UPROPERTY(BlueprintReadOnly) FText RoomCode;
	UPROPERTY(BlueprintReadOnly) FText InviteHint;
	UPROPERTY(BlueprintReadOnly) bool bCanInvite = false;
	UPROPERTY(BlueprintReadOnly) bool bCanCopyRoomCode = false;
	UPROPERTY(BlueprintReadOnly) FText CopyFeedback;
	UPROPERTY(BlueprintReadOnly) bool bReadyEnabled = false;
	UPROPERTY(BlueprintReadOnly) bool bStartEnabled = false;
	UPROPERTY(BlueprintReadOnly) bool bShowStart = false;
	UPROPERTY(BlueprintReadOnly) bool bLocalReady = false;
	bool operator==(const FASLobbyPartyPresentation& Other) const;
};

/** Projects the same authoritative room state as the matchmaking window. */
UCLASS(BlueprintType)
class APOCALYPSESURVIVAL_API UASLobbyPartyViewModel : public UMVVMViewModelBase
{
	GENERATED_BODY()
public:
	/** Returns a lobby code only when it is safe to copy. */
	static FString GetCopyableRoomCode(const AASLobbyGameState* State);
	void Refresh(const AASLobbyGameState* State, const APlayerState* LocalPlayer, bool bInRoom, bool bProfileReady);
	void InviteFriends(UASSessionSubsystem* Sessions);
	/** Copies the current local lobby code and shows copy feedback. */
	bool CopyRoomCode(const AASLobbyGameState* State);
	/** Clears the transient copy feedback. */
	void ClearCopyFeedback();
	void ClearInviteError() { InviteError = FText::GetEmpty(); }
	UPROPERTY(BlueprintReadOnly, FieldNotify, Category = "Lobby") FASLobbyPartyPresentation Presentation;

private:
	FText InviteError;
	FText CopyFeedbackText;
};
