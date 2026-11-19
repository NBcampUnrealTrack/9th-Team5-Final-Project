#pragma once

#include "CoreMinimal.h"
#include "MassEntityQuery.h"
#include "MassProcessor.h"
#include "ASMassMonsterSkeletalPresentationProcessor.generated.h"

/** 활성화된 근거리 Presentation Actor의 애니메이션 상태를 Mass 데이터에서 갱신한다. */
UCLASS()
class APOCALYPSESURVIVAL_API UASMassMonsterSkeletalPresentationProcessor final : public UMassProcessor
{
	GENERATED_BODY()

public:
	UASMassMonsterSkeletalPresentationProcessor();

protected:
	virtual void ConfigureQueries(const TSharedRef<FMassEntityManager>& EntityManager) override;
	virtual void Execute(FMassEntityManager& EntityManager, FMassExecutionContext& Context) override;

private:
	FMassEntityQuery EntityQuery;
};
