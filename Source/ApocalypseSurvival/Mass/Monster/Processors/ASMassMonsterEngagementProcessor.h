#pragma once

#include "CoreMinimal.h"
#include "MassEntityQuery.h"
#include "MassProcessor.h"
#include "ASMassMonsterEngagementProcessor.generated.h"

/** Refreshes melee reservations after the server has selected this frame's targets. */
UCLASS()
class APOCALYPSESURVIVAL_API UASMassMonsterEngagementProcessor : public UMassProcessor
{
	GENERATED_BODY()

public:
	UASMassMonsterEngagementProcessor();

protected:
	virtual void ConfigureQueries(const TSharedRef<FMassEntityManager>& EntityManager) override;
	virtual void Execute(FMassEntityManager& EntityManager, FMassExecutionContext& Context) override;

private:
	FMassEntityQuery EntityQuery;
};
