#pragma once

#include "CoreMinimal.h"
#include "MassEntityQuery.h"
#include "MassProcessor.h"
#include "ASMassMonsterMeleeAttackProcessor.generated.h"

/** 근접 일반 몬스터의 선딜, 방향 고정, 서버 Cone 판정과 개체별 회복을 처리한다. */
UCLASS()
class APOCALYPSESURVIVAL_API UASMassMonsterMeleeAttackProcessor : public UMassProcessor
{
	GENERATED_BODY()

public:
	UASMassMonsterMeleeAttackProcessor();

protected:
	virtual void ConfigureQueries(const TSharedRef<FMassEntityManager>& EntityManager) override;
	virtual void Execute(FMassEntityManager& EntityManager, FMassExecutionContext& Context) override;

private:
	FMassEntityQuery EntityQuery;
};
