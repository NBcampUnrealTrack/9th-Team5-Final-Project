#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "Quests/Data/ASQuestTypes.h"
#include "ASQuestMonsterSpawner.generated.h"

class AASMonsterCharacter;
class UASQuestComponent;
class UASQuestDefinition;

/** Server-owned encounter, enabled only by the listen-server host's personal objective.
 * Other players keep their own quests and use the ordinary shared kill-credit rules. */
UCLASS(Blueprintable)
class APOCALYPSESURVIVAL_API AASQuestMonsterSpawner : public AActor
{
	GENERATED_BODY()
public:
	AASQuestMonsterSpawner();

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Quest")
	TSoftObjectPtr<UASQuestDefinition> QuestDefinition;

	/** Must identify a Defeat Monster objective in QuestDefinition. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Quest")
	FName ObjectiveId;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Spawn")
	TSoftClassPtr<AASMonsterCharacter> MonsterClass;

	/** Maximum simultaneously alive monsters; also capped by the host's remaining objective count. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Spawn", meta = (ClampMin = "1", ClampMax = "64"))
	int32 SpawnCount = 1;

	/** Relative transforms. Additional monsters use a spaced line if no point is supplied. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Spawn", meta = (MakeEditWidget))
	TArray<FTransform> SpawnPoints;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Spawn", meta = (ClampMin = "50", Units = "cm"))
	float SpawnSpacing = 200.0f;

	/** Retry after disappearance, death without objective credit, or failed spawning. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Spawn", meta = (ClampMin = "0.5", Units = "s"))
	float RespawnDelay = 5.0f;

	/** Refreshes from authoritative host state; safe to call repeatedly. */
	UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category = "Quest")
	void RefreshSpawnState();

	UFUNCTION(BlueprintPure, Category = "Quest")
	int32 GetAliveMonsterCount() const;

	/** Uses the same sequential eligibility rule as normal quest progression. */
	static int32 GetRemainingObjectiveCount(const FASQuestProgress& Progress, FName Id);

#if WITH_EDITOR
	virtual EDataValidationResult IsDataValid(class FDataValidationContext& Context) const override;
#endif

protected:
	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;

private:
	UASQuestComponent* FindHostQuests() const;
	void ClearSpawnedMonsters();
	TWeakObjectPtr<UASQuestComponent> CurrentHost;
	TArray<TWeakObjectPtr<AASMonsterCharacter>> SpawnedMonsters;
	FTimerHandle RefreshTimer;
	double NextSpawnTime = 0.0;
	int32 LastPublishedAliveCount = 0;
};
