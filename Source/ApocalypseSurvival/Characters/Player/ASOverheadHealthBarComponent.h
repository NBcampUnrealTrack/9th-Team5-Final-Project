#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "Characters/Player/ASOverheadHealthBarSettings.h"
#include "GameplayTagContainer.h"
#include "ASOverheadHealthBarComponent.generated.h"

class UAbilitySystemComponent;
class UWidgetComponent;
class UASOverheadHealthBarViewModel;
struct FOnAttributeChangeData;

UCLASS(ClassGroup = (UI), meta = (BlueprintSpawnableComponent))
class APOCALYPSESURVIVAL_API UASOverheadHealthBarComponent : public UActorComponent
{
	GENERATED_BODY()

public:
	UASOverheadHealthBarComponent();
	void BindAbilitySystem(UAbilitySystemComponent* InAbilitySystem);
	void Unbind();
	static FLinearColor ResolveFillColor(TConstArrayView<FASOverheadHealthStatusColor> Rows,
		const FGameplayTagContainer& OwnedTags, const FLinearColor& Base);

protected:
	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;

private:
	struct FStatusTagDelegate
	{
		FGameplayTag Tag;
		FDelegateHandle Handle;
	};

	UPROPERTY(Transient)
	TObjectPtr<UWidgetComponent> WidgetComponent;
	UPROPERTY(Transient)
	TObjectPtr<UASOverheadHealthBarViewModel> ViewModel;
	TWeakObjectPtr<UAbilitySystemComponent> AbilitySystem;
	FDelegateHandle HealthChangedHandle;
	FDelegateHandle MaxHealthChangedHandle;
	TArray<FStatusTagDelegate> StatusTagDelegates;
	FTimerHandle VisibilityTimerHandle;

	void CreateHealthBarWidget();
	void BindDelegates();
	void RefreshFromAbilitySystem();
	void RefreshStatusColor();
	void HandleHealthChanged(const FOnAttributeChangeData& Data);
	void HandleMaxHealthChanged(const FOnAttributeChangeData& Data);
	void HandleStatusTagChanged(const FGameplayTag Tag, int32 NewCount);
	void UpdateVisibilityAndAnchor();
};
