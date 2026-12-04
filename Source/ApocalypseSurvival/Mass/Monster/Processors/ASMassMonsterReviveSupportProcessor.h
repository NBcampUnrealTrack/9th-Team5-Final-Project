#pragma once

#include "MassEntityQuery.h"
#include "MassProcessor.h"
#include "ASMassMonsterReviveSupportProcessor.generated.h"

UCLASS()
class UASMassMonsterReviveSupportProcessor : public UMassProcessor
{
	GENERATED_BODY()

public:
	UASMassMonsterReviveSupportProcessor();

protected:
	virtual void ConfigureQueries(const TSharedRef<FMassEntityManager>& EntityManager) override;
	virtual void Execute(FMassEntityManager& EntityManager, FMassExecutionContext& Context) override;

private:
	FMassEntityQuery Doctors;
	FMassEntityQuery Corpses;
};
