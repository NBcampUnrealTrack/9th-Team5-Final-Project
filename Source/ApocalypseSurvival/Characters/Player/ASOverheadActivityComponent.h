#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "ASOverheadActivityComponent.generated.h"

class UWidgetComponent;
class UASOverheadActivityViewModel;
class UASOverheadActivityWidget;

UENUM(BlueprintType)
enum class EASOverheadActivity : uint8
{
	None,
	Inventory,
	Crafting
};

DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FASOverheadActivityChanged, EASOverheadActivity, NewActivity);

UCLASS(ClassGroup = (UI), meta = (BlueprintSpawnableComponent))
class APOCALYPSESURVIVAL_API UASOverheadActivityComponent : public UActorComponent
{
	GENERATED_BODY()

public:
	UASOverheadActivityComponent();

	UFUNCTION(BlueprintPure, Category = "UI|Overhead Activity")
	EASOverheadActivity GetActivity() const { return Activity; }

	UFUNCTION(Server, Reliable, Category = "UI|Overhead Activity")
	void ServerSetActivity(EASOverheadActivity NewActivity);

	/** Server only. Resets replicated activity when the character becomes unavailable. */
	void ClearActivity();

	static EASOverheadActivity SanitizeActivity(EASOverheadActivity NewActivity);

	UPROPERTY(BlueprintAssignable, Category = "UI|Overhead Activity")
	FASOverheadActivityChanged OnActivityChanged;

protected:
	virtual void BeginPlay() override;
	virtual void TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction) override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;
	virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;

private:
	UPROPERTY(ReplicatedUsing = OnRep_Activity)
	EASOverheadActivity Activity = EASOverheadActivity::None;

	UPROPERTY(Transient)
	TObjectPtr<UWidgetComponent> ActivityWidgetComponent;

	UPROPERTY(Transient)
	TObjectPtr<UASOverheadActivityViewModel> ViewModel;

	UFUNCTION()
	void OnRep_Activity();

	void ApplyActivity();
	void UpdateVisibility();
	void RefreshAnchor();
	void SetActivityInternal(EASOverheadActivity NewActivity);
};
