#pragma once
#include "CoreMinimal.h"
#include "Engine/DeveloperSettings.h"
#include "Core/Rewards/ASRunRewardTypes.h"
#include "ASRunRewardSettings.generated.h"

class UASQuestComponent;

UCLASS(Config=Game, DefaultConfig, meta=(DisplayName="Run Rewards"))
class APOCALYPSESURVIVAL_API UASRunRewardSettings : public UDeveloperSettings
{
	GENERATED_BODY()
public:
	UPROPERTY(Config, EditAnywhere, Category="Score") TMap<EASMonsterRewardTier, int32> MonsterScores;
	UPROPERTY(Config, EditAnywhere, Category="Rewards", meta=(TitleProperty="MinimumScore")) TArray<FASRunRewardThreshold> Thresholds;
	/** False lets all active modules within the player's story tier drop. */
	UPROPERTY(Config, EditAnywhere, Category="Rewards") bool bUnlockedModulesOnly = false;
	static FName GetModuleTierUnlockQuest(int32 Tier);
	int32 GetKillScore(EASMonsterRewardTier Tier) const;
	int32 GetRewardCount(int64 Score) const;
	bool ValidateRules(FString& Error) const;
	bool RollModules(int64 Score, const UASQuestComponent* Quests, const TArray<FName>& PersonalUnlocked, FRandomStream& Random,
		TArray<FASModuleInstanceData>& OutModules, FString& Error) const;
};
