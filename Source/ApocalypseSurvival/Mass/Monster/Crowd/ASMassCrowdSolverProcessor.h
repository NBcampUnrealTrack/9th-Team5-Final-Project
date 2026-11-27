#pragma once

#include "CoreMinimal.h"
#include "MassEntityQuery.h"
#include "MassProcessor.h"
#include "ASMassCrowdSolverProcessor.generated.h"

/** Resolves authoritative monster movement against the crowd, obstacles, and NavMesh. */
UCLASS()
class APOCALYPSESURVIVAL_API UASMassCrowdSolverProcessor : public UMassProcessor
{
	GENERATED_BODY()

public:
	UASMassCrowdSolverProcessor();

protected:
	virtual bool ShouldAllowQueryBasedPruning(bool) const override { return false; }
	virtual void ConfigureQueries(const TSharedRef<FMassEntityManager>& EntityManager) override;
	virtual void Execute(FMassEntityManager& EntityManager, FMassExecutionContext& Context) override;

private:
	FMassEntityQuery EntityQuery;
};
