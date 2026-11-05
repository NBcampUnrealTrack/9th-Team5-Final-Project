#include "MapSystem/Spawn/ASCampMonsterAIController.h"

#include "Core/Framework/ASGameMode.h"
#include "Engine/World.h"

AASCampMonsterAIController::AASCampMonsterAIController()
{
	PrimaryActorTick.bCanEverTick = true;
	PrimaryActorTick.bStartWithTickEnabled = true;
}

void AASCampMonsterAIController::OnPossess(APawn* InPawn)
{
	Super::OnPossess(InPawn);
	SetActorTickEnabled(true);
}

void AASCampMonsterAIController::Tick(float DeltaTime)
{
	Super::Tick(DeltaTime);
	if (AASGameMode* GameMode = GetWorld()->GetAuthGameMode<AASGameMode>())
	{
		if (GameMode->OnNightStarted.IsBoundToObject(this) || GameMode->OnNightEnded.IsBoundToObject(this))
		{
			GameMode->OnNightStarted.RemoveAll(this);
			GameMode->OnNightEnded.RemoveAll(this);
			SetActorTickEnabled(false);
		}
	}
}
