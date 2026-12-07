#include "Core/Loading/ASMonsterAssetPreloadSubsystem.h"

#include "Core/Loading/ASLoadingFlowSubsystem.h"
#include "Core/Loading/ASMonsterPreloadRequest.h"
#include "Engine/GameInstance.h"
#include "Engine/World.h"

bool UASMonsterAssetPreloadSubsystem::ShouldCreateSubsystem(UObject* Outer) const
{
	const UWorld* World = Cast<UWorld>(Outer);
	return World && World->IsGameWorld() && Super::ShouldCreateSubsystem(Outer);
}

void UASMonsterAssetPreloadSubsystem::OnWorldBeginPlay(UWorld& World)
{
	Super::OnWorldBeginPlay(World);
	Request = FindPreparedRequest();
	if (Request) return;

	// Direct travel and PIE prepare the destination once before the match starts.
	const TSharedRef<FASMonsterPreloadRequest> InitialRequest = MakeShared<FASMonsterPreloadRequest>();
	Request = InitialRequest;
	UWorld* Worlds[] = { &World };
	InitialRequest->Start(World, Worlds,
		FASMonsterPreloadRequest::FOnFinished::CreateUObject(this, &ThisClass::NotifyInitialPreloadFinished));
}

TSharedPtr<FASMonsterPreloadRequest> UASMonsterAssetPreloadSubsystem::FindPreparedRequest() const
{
	const UGameInstance* Instance = GetWorld()->GetGameInstance();
	const UASLoadingFlowSubsystem* Loading = Instance ? Instance->GetSubsystem<UASLoadingFlowSubsystem>() : nullptr;
	return Loading ? Loading->GetPreparedMonsterPreload(*GetWorld()) : nullptr;
}

bool UASMonsterAssetPreloadSubsystem::IsPreparingInitialAssets() const
{
	return Request && !Request->IsFinished();
}

void UASMonsterAssetPreloadSubsystem::NotifyInitialPreloadFinished(const FString&)
{
	OnInitialPreloadFinished.Broadcast();
}

void UASMonsterAssetPreloadSubsystem::Tick(float DeltaTime)
{
	Super::Tick(DeltaTime);
	if (Request) Request->TickPresentation(*GetWorld());
}

TStatId UASMonsterAssetPreloadSubsystem::GetStatId() const
{
	RETURN_QUICK_DECLARE_CYCLE_STAT(UASMonsterAssetPreloadSubsystem, STATGROUP_Tickables);
}

void UASMonsterAssetPreloadSubsystem::Deinitialize()
{
	OnInitialPreloadFinished.Clear();
	Request.Reset();
	Super::Deinitialize();
}
