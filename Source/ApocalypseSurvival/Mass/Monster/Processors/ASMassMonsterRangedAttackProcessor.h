#pragma once

#include "CoreMinimal.h"
#include "Mass/Monster/Targeting/ASMonsterTargetTypes.h"
#include "MassProcessor.h"
#include "MassEntityQuery.h"
#include "ASMassMonsterRangedAttackProcessor.generated.h"

/** Attack 상태인 원거리 일반 몬스터의 투사체 발사와 개체별 쿨다운을 처리한다. */
UCLASS()
class APOCALYPSESURVIVAL_API UASMassMonsterRangedAttackProcessor : public UMassProcessor
{
	GENERATED_BODY()

public:
	UASMassMonsterRangedAttackProcessor();

protected:
	virtual void ConfigureQueries(const TSharedRef<FMassEntityManager>& EntityManager) override;
	virtual void Execute(FMassEntityManager& EntityManager, FMassExecutionContext& Context) override;

private:
	static constexpr int32 MaxShotsInWindow = 5;
	static constexpr double ShotWindowSeconds = 0.4;

	struct FShotWindow
	{
		bool CanTakeTurn(double Now) const;
		bool IsExpired(double Now) const;
		void Record(double Now, float Gap);

		TArray<double, TInlineAllocator<MaxShotsInWindow>> Times;
		double NextTurnAt = 0.0;
	};

	struct FTargetShotWindows
	{
		FShotWindow Windups;
		FShotWindow Shots;
	};

	FMassEntityQuery EntityQuery;
	TMap<FASTargetHandle, FTargetShotWindows> TargetShotWindows;
};
