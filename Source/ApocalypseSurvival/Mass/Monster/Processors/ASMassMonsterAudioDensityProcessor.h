#pragma once

#include "MassEntityQuery.h"
#include "MassProcessor.h"
#include "ASMassMonsterAudioDensityProcessor.generated.h"

/** Samples the strongest weighted swarm around this world's local audio listeners. */
UCLASS()
class APOCALYPSESURVIVAL_API UASMassMonsterAudioDensityProcessor : public UMassProcessor
{
	GENERATED_BODY()

public:
	UASMassMonsterAudioDensityProcessor();

protected:
	virtual void ConfigureQueries(const TSharedRef<FMassEntityManager>& EntityManager) override;
	virtual void Execute(FMassEntityManager& EntityManager, FMassExecutionContext& Context) override;

private:
	FMassEntityQuery EntityQuery;
	double NextSampleTime = 0.0;
	TMap<uint32, double> NextGroupRequestTimes;
};
