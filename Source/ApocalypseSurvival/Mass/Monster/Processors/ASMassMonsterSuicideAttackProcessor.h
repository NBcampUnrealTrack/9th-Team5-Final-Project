#pragma once

#include "CoreMinimal.h"
#include "MassEntityQuery.h"
#include "MassProcessor.h"
#include "ASMassMonsterSuicideAttackProcessor.generated.h"

/** 죽은 자폭형 Mass 몬스터의 예고, 범위 피해, 시체 제거를 처리한다. */
UCLASS()
class APOCALYPSESURVIVAL_API UASMassMonsterSuicideAttackProcessor : public UMassProcessor
{
	GENERATED_BODY()

public:
	UASMassMonsterSuicideAttackProcessor();

protected:
	virtual void ConfigureQueries(const TSharedRef<FMassEntityManager>& EntityManager) override;
	virtual void Execute(FMassEntityManager& EntityManager, FMassExecutionContext& Context) override;

private:
	FMassEntityQuery EntityQuery;
};
