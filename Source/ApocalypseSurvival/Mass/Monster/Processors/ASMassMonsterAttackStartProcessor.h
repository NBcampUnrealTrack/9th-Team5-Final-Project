#pragma once

#include "CoreMinimal.h"
#include "MassEntityQuery.h"
#include "MassProcessor.h"
#include "ASMassMonsterAttackStartProcessor.generated.h"

/** Commits attack starts after both attack processors have submitted this frame's eligible candidates. */
UCLASS()
class UASMassMonsterAttackStartProcessor : public UMassProcessor
{
	GENERATED_BODY()

public:
	UASMassMonsterAttackStartProcessor();

protected:
	virtual void ConfigureQueries(const TSharedRef<FMassEntityManager>& EntityManager) override;
	virtual void Execute(FMassEntityManager& EntityManager, FMassExecutionContext& Context) override;

private:
	FMassEntityQuery EntityQuery;
};
