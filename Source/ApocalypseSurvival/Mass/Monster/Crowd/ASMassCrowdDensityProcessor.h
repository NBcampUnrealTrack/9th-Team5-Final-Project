#pragma once

#include "CoreMinimal.h"
#include "MassEntityQuery.h"
#include "MassProcessor.h"
#include "ASMassCrowdDensityProcessor.generated.h"

UCLASS()
class APOCALYPSESURVIVAL_API UASMassCrowdDensityProcessor : public UMassProcessor
{
	GENERATED_BODY()

public:
	UASMassCrowdDensityProcessor();

protected:
	virtual void ConfigureQueries(const TSharedRef<FMassEntityManager>& EntityManager) override;
	virtual void Execute(FMassEntityManager& EntityManager, FMassExecutionContext& Context) override;

private:
	FMassEntityQuery EntityQuery;
};
