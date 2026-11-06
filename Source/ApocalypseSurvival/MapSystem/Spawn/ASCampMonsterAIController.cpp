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
	// 새 빙의에서는 기반 클래스가 다시 바인딩하므로 확인을 재개한다.
	SetActorTickEnabled(true);
}

void AASCampMonsterAIController::Tick(float DeltaTime)
{
	Super::Tick(DeltaTime);
	if (AASGameMode* GameMode = GetWorld()->GetAuthGameMode<AASGameMode>())
	{
		if (GameMode->OnNightStarted.IsBoundToObject(this) || GameMode->OnNightEnded.IsBoundToObject(this))
		{
			// 늦게 생긴 OnNightStarted/OnNightEnded 바인딩을 제거한 뒤 폴링을 끝낸다.
			GameMode->OnNightStarted.RemoveAll(this);
			GameMode->OnNightEnded.RemoveAll(this);
			SetActorTickEnabled(false);
		}
	}
}
