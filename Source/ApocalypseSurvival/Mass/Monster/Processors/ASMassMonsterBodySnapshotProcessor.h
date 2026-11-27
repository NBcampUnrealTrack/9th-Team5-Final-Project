#pragma once

#include "CoreMinimal.h"
#include "MassEntityQuery.h"
#include "MassProcessor.h"
#include "ASMassMonsterBodySnapshotProcessor.generated.h"

/** Publishes settled body positions and local visibility for player movement queries. */
UCLASS()
class APOCALYPSESURVIVAL_API UASMassMonsterBodySnapshotProcessor : public UMassProcessor
{
	GENERATED_BODY()

public:
	UASMassMonsterBodySnapshotProcessor();

protected:
	virtual bool ShouldAllowQueryBasedPruning(bool) const override { return false; }
	virtual void ConfigureQueries(const TSharedRef<FMassEntityManager>& EntityManager) override;
	virtual void Execute(FMassEntityManager& EntityManager, FMassExecutionContext& Context) override;

private:
	FMassEntityQuery EntityQuery;
};
