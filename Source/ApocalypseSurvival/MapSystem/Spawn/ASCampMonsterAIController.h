#pragma once

#include "CoreMinimal.h"
#include "Characters/Enemy/AI/ASMonsterAIController.h"
#include "ASCampMonsterAIController.generated.h"

/** 캠프 몬스터는 밤에도 낮의 영역 행동을 유지한다. */
UCLASS()
class APOCALYPSESURVIVAL_API AASCampMonsterAIController : public AASMonsterAIController
{
	GENERATED_BODY()

public:
	AASCampMonsterAIController();
	/** 기반 AASMonsterAIController가 private 경로에서 밤 이벤트를 늦게 바인딩하므로 Tick으로 확인한다. */
	virtual void Tick(float DeltaTime) override;

protected:
	virtual void OnPossess(APawn* InPawn) override;
	virtual void OnUnPossess() override;
};
