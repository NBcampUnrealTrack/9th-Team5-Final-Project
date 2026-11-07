#include "MapSystem/Spawn/ASCampMonsterAIController.h"

#include "Core/Framework/ASGameMode.h"
#include "Engine/World.h"

AASCampMonsterAIController::AASCampMonsterAIController()
{
	PrimaryActorTick.bCanEverTick = true;
	PrimaryActorTick.bStartWithTickEnabled = true;
	// 바인딩은 몬스터 초기화 직후 한 번 생기므로 매 프레임까지 확인할 필요는 없다.
	// 캠프는 낮에만 생성되어 이 간격 안에 밤이 시작될 일은 사실상 없다.
	PrimaryActorTick.TickInterval = 0.1f;
}

void AASCampMonsterAIController::OnPossess(APawn* InPawn)
{
	Super::OnPossess(InPawn);
	// 새 빙의에서는 기반 클래스가 다시 바인딩하므로 확인을 재개한다.
	SetActorTickEnabled(true);
}

void AASCampMonsterAIController::OnUnPossess()
{
	// 몬스터가 바인딩 전에 사라져도 폴링이 남지 않게 한다.
	SetActorTickEnabled(false);
	Super::OnUnPossess();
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
