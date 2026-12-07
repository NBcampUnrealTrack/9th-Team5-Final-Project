#pragma once

#include "CoreMinimal.h"
#include "Mass/EntityHandle.h"
#include "MassEntityTypes.h"
#include "ASMassMonsterReviveSupportTypes.generated.h"

class AASMonsterAttackIndicatorActor;

USTRUCT()
struct FASMassMonsterReviveSupportConfigFragment : public FMassConstSharedFragment
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, Category = "Revive Support", meta = (DisplayName = "Can Raise Corpses"))
	bool bCanRaiseWalkers = false;

	UPROPERTY(EditAnywhere, Category = "Revive Support", meta = (ClampMin = "0.0", Units = "cm"))
	float SearchRadius = 600.0f;

	UPROPERTY(EditAnywhere, Category = "Revive Support", meta = (ClampMin = "0.0", Units = "cm"))
	float CastRange = 700.0f;

	UPROPERTY(EditAnywhere, Category = "Revive Support", meta = (ClampMin = "0.01", Units = "s"))
	float WindupDuration = 1.5f;

	UPROPERTY(EditAnywhere, Category = "Revive Support", meta = (ClampMin = "0.0", Units = "s"))
	float Cooldown = 10.0f;

	UPROPERTY(EditAnywhere, Category = "Revive Support", meta = (ClampMin = "1"))
	int32 MaxCorpsesPerCast = 3;

	UPROPERTY(EditAnywhere, Category = "Revive Support", meta = (ClampMin = "1"))
	int32 MaxCasts = 3;

	UPROPERTY(EditAnywhere, Category = "Revive Support")
	TSubclassOf<AASMonsterAttackIndicatorActor> IndicatorClass;

	UPROPERTY(EditAnywhere, Category = "Revive Support", meta = (ClampMin = "1.0", Units = "cm"))
	float IndicatorRadius = 70.0f;
};

USTRUCT()
struct FASMassMonsterReviveSupportFragment : public FMassFragment
{
	GENERATED_BODY()

	UPROPERTY(Transient)
	TArray<FMassEntityHandle> Targets;

	UPROPERTY(Transient)
	TArray<TWeakObjectPtr<AASMonsterAttackIndicatorActor>> Indicators;

	double ReadyTimeSeconds = 0.0;
	double CastEndTimeSeconds = 0.0;
	int32 CastCount = 0;
};

template<>
struct TMassFragmentTraits<FASMassMonsterReviveSupportFragment> final
{
	enum
	{
		// Only active Doctors allocate targets and indicators, and the limit is asset-configurable.
		AuthorAcceptsItsNotTriviallyCopyable = true
	};
};
