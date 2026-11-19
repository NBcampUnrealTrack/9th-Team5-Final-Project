#pragma once

#include "MassEntityQuery.h"
#include "MassProcessor.h"
#include "ASMassMonsterVATProcessor.generated.h"

/** Entity의 재생 위치를 유지하고 Mass ISM 배치에 VAT 프레임을 추가한다. */
UCLASS()
class APOCALYPSESURVIVAL_API UASMassMonsterVATProcessor final : public UMassProcessor
{
	GENERATED_BODY()

public:
	UASMassMonsterVATProcessor();

protected:
	virtual void ConfigureQueries(const TSharedRef<FMassEntityManager>& EntityManager) override;
	virtual void Execute(FMassEntityManager& EntityManager, FMassExecutionContext& Context) override;

private:
	FMassEntityQuery EntityQuery;
};
