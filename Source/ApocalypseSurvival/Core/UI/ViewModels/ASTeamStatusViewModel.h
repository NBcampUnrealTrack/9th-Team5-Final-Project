#pragma once

#include "CoreMinimal.h"
#include "MVVMViewModelBase.h"
#include "ASTeamStatusViewModel.generated.h"

class AASGameState;
class AASPlayerController;
class AASPlayerState;

UCLASS(BlueprintType)
class APOCALYPSESURVIVAL_API UASTeamMemberViewModel : public UMVVMViewModelBase
{
	GENERATED_BODY()

public:
	void Refresh(AASPlayerState* InPlayerState, AASPlayerController* InLocalController);
	void FocusCamera();
	bool CanFocusCamera() const { return bCanFocusCamera; }
	AASPlayerState* GetPlayerState() const { return PlayerState.Get(); }
	const FText& GetPlayerNameText() const { return PlayerNameText; }
	const FText& GetHealthText() const { return HealthText; }
	const FText& GetStatusText() const { return StatusText; }
	float GetHealthPercent() const { return HealthPercent; }
	FLinearColor GetStatusColor() const { return StatusColor; }

private:
	AASPlayerController* GetCameraFocusController() const;

	TWeakObjectPtr<AASPlayerState> PlayerState;
	TWeakObjectPtr<AASPlayerController> LocalController;
	UPROPERTY(BlueprintReadOnly, FieldNotify, meta = (AllowPrivateAccess = "true"))
	FText PlayerNameText;
	UPROPERTY(BlueprintReadOnly, FieldNotify, meta = (AllowPrivateAccess = "true"))
	FText HealthText;
	UPROPERTY(BlueprintReadOnly, FieldNotify, meta = (AllowPrivateAccess = "true"))
	FText StatusText;
	UPROPERTY(BlueprintReadOnly, FieldNotify, meta = (AllowPrivateAccess = "true"))
	float HealthPercent = 0.0f;
	UPROPERTY(BlueprintReadOnly, FieldNotify, meta = (AllowPrivateAccess = "true"))
	FLinearColor StatusColor = FLinearColor::White;
	UPROPERTY(BlueprintReadOnly, FieldNotify, meta = (AllowPrivateAccess = "true"))
	bool bCanFocusCamera = false;
};

UCLASS(BlueprintType)
class APOCALYPSESURVIVAL_API UASTeamStatusViewModel : public UMVVMViewModelBase
{
	GENERATED_BODY()

public:
	void Refresh(const AASGameState* State, const AASPlayerState* LocalPlayerState);
	const TArray<TObjectPtr<UASTeamMemberViewModel>>& GetMembers() const { return Members; }

private:
	UPROPERTY(BlueprintReadOnly, FieldNotify, meta = (AllowPrivateAccess = "true"))
	TArray<TObjectPtr<UASTeamMemberViewModel>> Members;
};
