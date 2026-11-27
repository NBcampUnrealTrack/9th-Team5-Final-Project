#pragma once

#include "CoreMinimal.h"
#include "MassEntityQuery.h"
#include "MassProcessor.h"
#include "ASMassMonsterActorSeparationProcessor.generated.h"

struct FASCrowdObstacle;
struct FASTargetSnapshot;

/** BlockingTarget 설치물의 충돌 형태에서 Mass 몬스터를 분리한다. */
UCLASS(Config = Game, DefaultConfig)
class APOCALYPSESURVIVAL_API UASMassMonsterActorSeparationProcessor : public UMassProcessor
{
	GENERATED_BODY()

public:
	UASMassMonsterActorSeparationProcessor();
	float GetSeparationPadding() const { return FMath::Max(0.0f, SeparationPadding); }
	static bool TryMakeObstacle(const FASTargetSnapshot& Snapshot, FASCrowdObstacle& OutObstacle);

protected:
	virtual void ConfigureQueries(const TSharedRef<FMassEntityManager>& EntityManager) override;
	virtual void Execute(FMassEntityManager& EntityManager, FMassExecutionContext& Context) override;

private:
	FMassEntityQuery EntityQuery;

	UPROPERTY(Config, EditDefaultsOnly, Category = "Mass|Monster|Separation", meta = (ClampMin = "0.0", Units = "cm"))
	float SeparationPadding = 4.0f;

	UPROPERTY(Config, EditDefaultsOnly, Category = "Mass|Monster|Separation", meta = (ClampMin = "1.0", Units = "cm"))
	float MaxCorrectionPerFrame = 100.0f;
};
