#pragma once

#include "CoreMinimal.h"
#include "Engine/DataAsset.h"
#include "GameplayTagContainer.h"
#include "ASRelicDefinition.generated.h"

class UASAbilitySet;
class UASRelicPassiveAbility;
class UTexture2D;

/** Static design data. Runtime ownership and effect handles live in UASRelicComponent. */
UCLASS(BlueprintType, Const)
class APOCALYPSESURVIVAL_API UASRelicDefinition : public UPrimaryDataAsset
{
	GENERATED_BODY()

public:
	/** Stable identifier used for duplicate checks. Do not derive gameplay logic from the asset name. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Relic")
	FName RelicId = NAME_None;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Relic")
	FText DisplayName;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Relic", meta = (MultiLine = true))
	FText Description;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Relic|Visual")
	TSoftObjectPtr<UTexture2D> Icon;

	/** Descriptive build links for reward UI and future compatibility rules. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Relic|Build", meta = (Categories = "Build"))
	FGameplayTagContainer SynergyTags;

	/**
	 * 이 유물의 효과를 담당하는 패시브 GA (예: UASRelicAbility_ThirdHitBonus 또는 그 BP 자식 GA_Relic_ThirdHitBonus).
	 * 장착 시 플레이어 ASC 에 부여되고 서버에서 자동 활성화되며, 해제 시 회수된다.
	 * 비워 두면 RelicId 에 맞는 기본 C++ GA 를 사용한다.
	 */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Relic|GAS")
	TSubclassOf<UASRelicPassiveAbility> RelicAbility;

	/** (선택) 추가로 부여할 GA/GE 묶음. 기존 프로젝트 AbilitySet 형식. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Relic|GAS")
	TObjectPtr<const UASAbilitySet> AbilitySet;
};
