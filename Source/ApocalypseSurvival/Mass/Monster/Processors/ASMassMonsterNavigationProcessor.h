#pragma once

#include "CoreMinimal.h"
#include "MassEntityQuery.h"
#include "MassProcessor.h"
#include "ASMassMonsterNavigationProcessor.generated.h"

/**
 * 가까운 일반 추격에는 Flow를 적용하고, 그 외 Chase/ReturnHome 목적지는 Mass NavMesh 경로로 변환한다.
 * 동기 NavMesh 경로 탐색 수는 프레임 단위로 제한한다.
 */
UCLASS(Config = Game, DefaultConfig)
class APOCALYPSESURVIVAL_API UASMassMonsterNavigationProcessor : public UMassProcessor
{
	GENERATED_BODY()

public:
	UASMassMonsterNavigationProcessor();
	int32 GetPathRequestBudget() const { return FMath::Max(1, MaxPathRequestsPerFrame); }
	float GetCorridorWidth() const { return CorridorWidth; }
	float GetOffsetFromBoundaries() const { return OffsetFromBoundaries; }

protected:
	virtual void ConfigureQueries(const TSharedRef<FMassEntityManager>& EntityManager) override;
	virtual void Execute(FMassEntityManager& EntityManager, FMassExecutionContext& Context) override;

private:
	FMassEntityQuery EntityQuery;

	/** 한 프레임에 허용할 동기 NavMesh 경로 탐색 수. 나머지는 다음 프레임으로 이월한다. */
	UPROPERTY(Config, EditDefaultsOnly, Category = "Mass|Monster|Navigation", meta = (ClampMin = "1"))
	int32 MaxPathRequestsPerFrame = 16;

	UPROPERTY(Config, EditDefaultsOnly, Category = "Mass|Monster|Navigation", meta = (ClampMin = "1.0", Units = "cm"))
	float CorridorWidth = 600.0f;

	UPROPERTY(Config, EditDefaultsOnly, Category = "Mass|Monster|Navigation", meta = (ClampMin = "0.0", Units = "cm"))
	float OffsetFromBoundaries = 10.0f;
};
