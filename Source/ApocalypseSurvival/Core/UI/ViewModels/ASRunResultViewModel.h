#pragma once

#include "Containers/Ticker.h"
#include "Core/Rewards/ASRunRewardTypes.h"
#include "MVVMViewModelBase.h"
#include "ASRunResultViewModel.generated.h"

class APlayerController;
class UASRunResultComponent;
class UASRunRewardComponent;

USTRUCT(BlueprintType)
struct FASRunResultPresentation
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly) FText Title;
	UPROPERTY(BlueprintReadOnly) FText Subtitle;
	UPROPERTY(BlueprintReadOnly) FText PlayTime;
	UPROPERTY(BlueprintReadOnly) FText TeamScore;
	UPROPERTY(BlueprintReadOnly) FText RewardStatus;
	UPROPERTY(BlueprintReadOnly) FText ReturnLabel;
	UPROPERTY(BlueprintReadOnly) TArray<FASModuleInstanceData> Modules;
	UPROPERTY(BlueprintReadOnly) bool bCanRetrySave = false;
	UPROPERTY(BlueprintReadOnly) bool bCanReturn = false;
	UPROPERTY(BlueprintReadOnly) bool bHasResult = false;
	UPROPERTY(BlueprintReadOnly) bool bShowingWipeIntro = false;
	UPROPERTY(BlueprintReadOnly) bool bHideDownedStatus = false;
};

UCLASS()
class UASRunResultViewModel : public UMVVMViewModelBase
{
	GENERATED_BODY()

public:
	void Initialize(APlayerController* InPlayer, const FText& InDefaultSubtitle, float InWipeIntroSeconds, float InWipeFadeSeconds);
	void Shutdown();
	void RetrySave();
	void ReturnToLobby();

	UPROPERTY(BlueprintReadOnly, FieldNotify, Category = "Run Result") FASRunResultPresentation Presentation;
	UPROPERTY(BlueprintReadOnly, FieldNotify, Category = "Run Result") float WipeIntroOpacity = 0.0f;

private:
	static FText GetFailureMessage(EASRunFailureReason Reason);
	UFUNCTION() void Refresh();
	bool TickWipeIntro(float DeltaSeconds);

	TWeakObjectPtr<APlayerController> Player;
	TWeakObjectPtr<UASRunResultComponent> ResultSource;
	TWeakObjectPtr<UASRunRewardComponent> RewardSource;
	FText DefaultSubtitle;
	FTSTicker::FDelegateHandle WipeIntroTicker;
	FGuid WipeIntroRunId;
	float WipeIntroSeconds = 0.0f;
	float WipeFadeSeconds = 0.0f;
	float WipeElapsed = 0.0f;
};
