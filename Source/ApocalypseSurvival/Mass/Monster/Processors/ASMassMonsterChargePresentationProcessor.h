#pragma once

#include "MassEntityQuery.h"
#include "MassProcessor.h"
#include "ASMassMonsterChargePresentationProcessor.generated.h"

/** Presents a ranged charge at the Mass entity's configured muzzle. */
UCLASS()
class APOCALYPSESURVIVAL_API UASMassMonsterChargePresentationProcessor : public UMassProcessor
{
	GENERATED_BODY()

public:
	UASMassMonsterChargePresentationProcessor();

protected:
	virtual void ConfigureQueries(const TSharedRef<FMassEntityManager>& EntityManager) override;
	virtual void Execute(FMassEntityManager& EntityManager, FMassExecutionContext& Context) override;

private:
	FMassEntityQuery EntityQuery;
};
