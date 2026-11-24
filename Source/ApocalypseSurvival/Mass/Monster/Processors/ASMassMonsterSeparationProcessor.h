#pragma once

#include "CoreMinimal.h"
#include "MassEntityQuery.h"
#include "MassProcessor.h"
#include "ASMassMonsterSeparationProcessor.generated.h"

/** 이동 후보를 살아 있는 Mass 몸통과 캐릭터 캡슐의 접촉 지점까지 허용한다. */
UCLASS()
class APOCALYPSESURVIVAL_API UASMassMonsterSeparationProcessor : public UMassProcessor
{
	GENERATED_BODY()

public:
	UASMassMonsterSeparationProcessor();

protected:
	virtual bool ShouldAllowQueryBasedPruning(bool) const override { return false; }
	virtual void ConfigureQueries(const TSharedRef<FMassEntityManager>& EntityManager) override;
	virtual void Execute(FMassEntityManager& EntityManager, FMassExecutionContext& Context) override;

private:
	FMassEntityQuery EntityQuery;
};
