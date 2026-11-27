#include "Core/UI/ASLoadingScreenSubsystem.h"

#include "Core/UI/ASLoadingScreenWidget.h"
#include "Core/UI/ViewModels/ASLoadingScreenViewModel.h"
#include "Core/Loading/ASLoadingFlowSubsystem.h"
#include "Core/Framework/ASSessionSubsystem.h"
#include "Engine/Engine.h"
#include "Engine/GameInstance.h"
#include "Engine/GameViewportClient.h"
#include "Engine/World.h"
#include "Engine/NetDriver.h"
#include "GameFramework/PlayerController.h"
#include "Framework/Application/SlateApplication.h"

void UASLoadingScreenSubsystem::Initialize(FSubsystemCollectionBase& Collection)
{
	Super::Initialize(Collection);
	if (GEngine)
	{
		GEngine->OnNetworkFailure().AddUObject(this, &ThisClass::HandleNetworkFailure);
		GEngine->OnTravelFailure().AddUObject(this, &ThisClass::HandleTravelFailure);
	}
}

void UASLoadingScreenSubsystem::Deinitialize()
{
	if (GEngine)
	{
		GEngine->OnNetworkFailure().RemoveAll(this);
		GEngine->OnTravelFailure().RemoveAll(this);
	}
	HideLoadingScreen();
	Super::Deinitialize();
}

void UASLoadingScreenSubsystem::ShowLoadingScreen(const FSimpleDelegate& OnCancel)
{
	const auto* Flow = GetGameInstance()->GetSubsystem<UASLoadingFlowSubsystem>();
	if (!GetWorld() || !Flow || !Flow->IsLoadingLevelMap(GetWorld()->GetOutermost()->GetName())) return;
	ShowOverlay(Flow->GetStatus(), Flow->GetLocalStage(), {}, OnCancel);
}

void UASLoadingScreenSubsystem::ShowOverlay(const FASLoadingStatus& Status, EASLoadingMemberStage LocalStage,
	TConstArrayView<FASLoadingMember> Party, const FSimpleDelegate& OnCancel)
{
	if (ViewportScreen.IsValid() || IsRunningDedicatedServer() || IsRunningCommandlet() || !FSlateApplication::IsInitialized()) return;
	UGameViewportClient* Viewport = GetGameInstance()->GetGameViewportClient();
	if (!Viewport) return;
	if (!ScreenClass)
	{
		ScreenClass = LoadClass<UASLoadingScreenWidget>(nullptr,
			TEXT("/Game/ApocalypseSurvival/Core/UI/Loading/WBP_LoadingScreen.WBP_LoadingScreen_C"));
		if (!ensureMsgf(ScreenClass, TEXT("WBP_LoadingScreen is required for the loading overlay."))) return;
	}
	// Own the widget through the game instance and keep its viewport slot across world changes.
	Widget = CreateWidget<UASLoadingScreenWidget>(GetGameInstance(), ScreenClass);
	if (!Widget) return;
	ViewModel = NewObject<UASLoadingScreenViewModel>(Widget);
	ViewModel->SetActions(OnCancel, FSimpleDelegate::CreateWeakLambda(this, [this]()
		{ GetGameInstance()->GetSubsystem<UASLoadingFlowSubsystem>()->ReturnToMainMenu(); }));
	ViewModel->Update(Status, LocalStage, Party);
	Widget->SetViewModel(ViewModel);
	LoadingViewport = Viewport;
	ViewportScreen = Widget->TakeWidget();
	Viewport->AddViewportWidgetContent(ViewportScreen.ToSharedRef(), 10000);
	UE_LOG(LogTemp, Log, TEXT("[Loading] Show"));
}

void UASLoadingScreenSubsystem::HideLoadingScreen()
{
	if (ViewportScreen.IsValid()) UE_LOG(LogTemp, Log, TEXT("[Loading] Hide"));
	if (APlayerController* PC = ErrorController.Get()) PC->bShowMouseCursor = bPreviousMouseCursor;
	ErrorController.Reset();
	if (UGameViewportClient* Viewport = LoadingViewport.Get(); Viewport && ViewportScreen.IsValid())
	{
		Viewport->RemoveViewportWidgetContent(ViewportScreen.ToSharedRef());
	}
	ViewportScreen.Reset();
	LoadingViewport.Reset();
	Widget = nullptr;
	ViewModel = nullptr;
}

void UASLoadingScreenSubsystem::UpdateLoadingStatus(const FASLoadingStatus& Status, EASLoadingMemberStage LocalStage,
	bool bBoardingPresentationPending, TConstArrayView<FASLoadingMember> Party)
{
	if (bBoardingPresentationPending)
	{
		HideLoadingScreen();
		return;
	}
	if (Status.Phase == EASLoadingPhase::Failed && !ErrorController.IsValid())
	{
		if (APlayerController* PC = GetGameInstance()->GetFirstLocalPlayerController())
		{
			ErrorController = PC;
			bPreviousMouseCursor = PC->bShowMouseCursor;
			PC->bShowMouseCursor = true;
		}
	}
	if (Status.Phase != EASLoadingPhase::Completed && Status.Phase != EASLoadingPhase::Cancelled
		&& Status.Phase != EASLoadingPhase::Idle)
	{
		if (ViewModel) ViewModel->Update(Status, LocalStage, Party);
		else ShowOverlay(Status, LocalStage, Party);
	}
	else HideLoadingScreen();
}

void UASLoadingScreenSubsystem::HandleNetworkFailure(UWorld* World, UNetDriver* Driver, ENetworkFailure::Type FailureType, const FString& Error)
{
	if (World && Driver && Driver != World->GetNetDriver() && Driver->NetDriverName != FName(TEXT("PendingNetDriver"))
		&& Driver->NetDriverName != FName(TEXT("GameNetDriver"))) return;
	if (World && World->GetGameInstance() == GetGameInstance()
		&& (World->GetNetMode() != NM_ListenServer || UASSessionSubsystem::ShouldEndHostSessionForNetworkFailure(FailureType)))
	{
		GetGameInstance()->GetSubsystem<UASLoadingFlowSubsystem>()->AbortForTravelFailure();
		HideLoadingScreen();
	}
}

void UASLoadingScreenSubsystem::HandleTravelFailure(UWorld* World, ETravelFailure::Type FailureType, const FString& Error)
{
	if (World && World->GetGameInstance() == GetGameInstance())
	{
		GetGameInstance()->GetSubsystem<UASLoadingFlowSubsystem>()->AbortForTravelFailure();
		HideLoadingScreen();
	}
}
