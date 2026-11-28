#pragma once

#include "CoreMinimal.h"

class AController;
class UWorld;

/** One player considered for a regular monster's experience share. */
struct FASExperienceShareCandidate
{
	FVector Location = FVector::ZeroVector;
	bool bAlive = true;
	bool bIsKiller = false;
};

/** Shares monster experience among eligible players on the server. */
class APOCALYPSESURVIVAL_API FASExperienceShare
{
public:
	/**
	 * Picks recipients for a regular monster. The killer is always included, even if far away or dead.
	 * Other living candidates are included when within KillLocationRadius of the death location
	 * or within KillerRadius of the killer. Returns candidate indices in ascending order, without duplicates.
	 */
	static TArray<int32> SelectNearRecipients(const TArray<FASExperienceShareCandidate>& Candidates,
		const FVector& DeathLocation, const FVector& KillerLocation, float KillLocationRadius, float KillerRadius);

	/** Returns the rounded-up experience amount for each recipient. */
	static int32 ComputeSharedAmount(int32 BaseExperience, int32 RecipientCount, const TArray<int32>& SharePercentByCount);

	/** Awards a regular monster's experience to its killer and nearby living players. */
	static void AwardExperienceNear(UWorld* World, int32 BaseExperience, const FVector& DeathLocation, AController* Killer);

	/** Awards a boss's experience to all living contributors, regardless of distance. */
	static void AwardExperienceToContributors(UWorld* World, int32 BaseExperience,
		const TArray<TWeakObjectPtr<AController>>& Contributors);
};
