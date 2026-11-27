#pragma once

#include "CoreMinimal.h"
#include "Core/Loading/ASLoadingMember.h"
#include "Engine/EngineBaseTypes.h"
#include "Subsystems/GameInstanceSubsystem.h"
#include "ASLoadingScreenSubsystem.generated.h"

class SWidget;
class UGameViewportClient;
class UNetDriver;
class APlayerController;
class UASLoadingScreenViewModel;
class UASLoadingScreenWidget;
struct FASLoadingStatus;

UCLASS()
class APOCALYPSESURVIVAL_API UASLoadingScreenSubsystem : public UGameInstanceSubsystem
{
	GENERATED_BODY()

public:
	virtual void Initialize(FSubsystemCollectionBase& Collection) override;
	virtual void Deinitialize() override;
	void ShowLoadingScreen(const FSimpleDelegate& OnCancel = FSimpleDelegate());
	void HideLoadingScreen();
	void UpdateLoadingStatus(const FASLoadingStatus& Status, EASLoadingMemberStage LocalStage,
		bool bBoardingPresentationPending, TConstArrayView<FASLoadingMember> Party);

private:
	void ShowOverlay(const FASLoadingStatus& Status, EASLoadingMemberStage LocalStage,
		TConstArrayView<FASLoadingMember> Party, const FSimpleDelegate& OnCancel = {});
	void HandleNetworkFailure(UWorld* World, UNetDriver* Driver, ENetworkFailure::Type FailureType, const FString& Error);
	void HandleTravelFailure(UWorld* World, ETravelFailure::Type FailureType, const FString& Error);
	TSharedPtr<SWidget> ViewportScreen;
	TWeakObjectPtr<UGameViewportClient> LoadingViewport;
	UPROPERTY(Transient) TObjectPtr<UASLoadingScreenViewModel> ViewModel;
	UPROPERTY(Transient) TObjectPtr<UASLoadingScreenWidget> Widget;
	UPROPERTY(Transient) TSubclassOf<UASLoadingScreenWidget> ScreenClass;
	TWeakObjectPtr<APlayerController> ErrorController;
	bool bPreviousMouseCursor = false;
};
