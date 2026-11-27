#pragma once

#include "CoreMinimal.h"
#include "Core/Combat/ASStatusEffectStack.h"
#include "Engine/DataTable.h"
#include "GameplayTagContainer.h"
#include "MVVMViewModelBase.h"
#include "ASStatusEffectListViewModel.generated.h"

class UAbilitySystemComponent;
class UTexture2D;

UENUM(BlueprintType)
enum class EASStatusEffectCategory : uint8
{
	Buff,
	Debuff
};

USTRUCT(BlueprintType)
struct APOCALYPSESURVIVAL_API FASStatusEffectIconRow : public FTableRowBase
{
	GENERATED_BODY()

	/** The tag must be explicitly owned by the target to display this icon. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Status Effects")
	FGameplayTag EffectTag;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Status Effects")
	FText DisplayName;

	/** Rows without an icon are hidden. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Status Effects")
	TSoftObjectPtr<UTexture2D> Icon;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Status Effects")
	EASStatusEffectCategory Category = EASStatusEffectCategory::Buff;

	/** Lower values appear first. Effects with the same order are sorted by tag. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Status Effects")
	int32 SortOrder = 0;

	bool operator==(const FASStatusEffectIconRow& Other) const;
};

USTRUCT(BlueprintType)
struct APOCALYPSESURVIVAL_API FASActiveStatusEffect
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly, Category = "Status Effects")
	FASStatusEffectIconRow Definition;

	UPROPERTY(BlueprintReadOnly, Category = "Status Effects")
	int32 StackCount = 1;

	bool operator==(const FASActiveStatusEffect& Other) const = default;
};

/** Presents active status effects from a local ASC or a replicated stack snapshot. */
UCLASS(BlueprintType)
class APOCALYPSESURVIVAL_API UASStatusEffectListViewModel : public UMVVMViewModelBase
{
	GENERATED_BODY()

public:
	/** Pass a null ASC when the encounter supplies replicated stacks. */
	void Bind(UAbilitySystemComponent* InAbilitySystem, const UDataTable* IconTable);
	void SetReplicatedStacks(TConstArrayView<FASStatusEffectStack> Stacks);
	void Unbind();
	virtual void BeginDestroy() override;

	const TArray<FASActiveStatusEffect>& GetActiveEffects() const { return ActiveEffects; }

private:
	struct FObservedEffect
	{
		FASStatusEffectIconRow Definition;
		FDelegateHandle EventHandle;
	};

	UPROPERTY(Transient, BlueprintReadOnly, FieldNotify, Category = "Status Effects", meta = (AllowPrivateAccess = "true"))
	TArray<FASActiveStatusEffect> ActiveEffects;

	void DisconnectSource();
	void HandleTagChanged(FGameplayTag ChangedTag, int32 NewCount);
	void RefreshActiveEffects();
	void ApplyStackCounts(const TMap<FGameplayTag, int32>& StackCounts);

	TWeakObjectPtr<UAbilitySystemComponent> AbilitySystem;
	TArray<FObservedEffect> ObservedEffects;
};
