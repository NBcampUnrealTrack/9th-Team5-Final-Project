#pragma once

#include "CoreMinimal.h"
#include "Engine/DataAsset.h"
#include "Engine/DeveloperSettings.h"
#include "ASEncyclopediaMonsterCatalog.generated.h"

class UASMonsterDefinition;
class UASMonsterStatDefinition;
class UTexture2D;

USTRUCT()
struct FASEncyclopediaMonsterPresentation
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, Category = "Monster")
	TSoftObjectPtr<UASMonsterStatDefinition> MonsterStats;

	UPROPERTY(EditAnywhere, Category = "Monster")
	FText DisplayName;

	UPROPERTY(EditAnywhere, Category = "Monster", meta = (MultiLine = true))
	FText Description;

	UPROPERTY(EditAnywhere, Category = "Monster")
	TSoftObjectPtr<UTexture2D> Icon;
};

UCLASS()
class APOCALYPSESURVIVAL_API UASEncyclopediaMonsterCatalog : public UDataAsset
{
	GENERATED_BODY()

public:
	UPROPERTY(EditDefaultsOnly, Category = "Encyclopedia", meta = (TitleProperty = "MonsterStats"))
	TArray<FASEncyclopediaMonsterPresentation> Monsters;

	UPROPERTY(EditDefaultsOnly, Category = "Encyclopedia")
	TMap<TSoftObjectPtr<UASMonsterDefinition>, TSoftObjectPtr<UTexture2D>> ActorPortraits;

	const FASEncyclopediaMonsterPresentation* FindPresentation(const FSoftObjectPath& MonsterPath) const
	{
		return Monsters.FindByPredicate([&MonsterPath](const FASEncyclopediaMonsterPresentation& Entry)
			{ return Entry.MonsterStats.ToSoftObjectPath() == MonsterPath; });
	}
};

UCLASS(Config = Game, DefaultConfig, meta = (DisplayName = "Encyclopedia"))
class APOCALYPSESURVIVAL_API UASEncyclopediaSettings : public UDeveloperSettings
{
	GENERATED_BODY()

public:
	virtual FName GetCategoryName() const override { return TEXT("Game"); }

	UPROPERTY(Config, EditAnywhere, Category = "Monsters")
	TSoftObjectPtr<UASEncyclopediaMonsterCatalog> MonsterCatalog;
};
