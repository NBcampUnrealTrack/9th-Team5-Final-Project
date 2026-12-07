#pragma once

#include "MVVMViewModelBase.h"
#include "ASAmmoWheelViewModel.generated.h"

class UASInventoryComponent;
class UASItemInteractionComponent;
class UTexture2D;

USTRUCT(BlueprintType)
struct FASAmmoWheelOption
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly) TObjectPtr<UTexture2D> Icon;
	UPROPERTY(BlueprintReadOnly) FText Name;
	UPROPERTY(BlueprintReadOnly) FText Count;
	UPROPERTY(BlueprintReadOnly) bool bAvailable = false;

	bool operator==(const FASAmmoWheelOption& Other) const;
};

USTRUCT(BlueprintType)
struct FASAmmoWheelPresentation
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly) TArray<FASAmmoWheelOption> Options;
	UPROPERTY(BlueprintReadOnly) int32 Selected = INDEX_NONE;
	UPROPERTY(BlueprintReadOnly) int32 Hovered = INDEX_NONE;
	UPROPERTY(BlueprintReadOnly) FText Name;
	UPROPERTY(BlueprintReadOnly) FText Status;

	int32 GetFocusedIndex() const { return Hovered == INDEX_NONE ? Selected : Hovered; }
	bool operator==(const FASAmmoWheelPresentation& Other) const;
};

UCLASS()
class APOCALYPSESURVIVAL_API UASAmmoWheelViewModel : public UMVVMViewModelBase
{
	GENERATED_BODY()

public:
	void Initialize(UASInventoryComponent* Source, UASItemInteractionComponent* Actions);
	void Shutdown();
	void Hover(FVector2D Position);
	void Choose(FVector2D Position);
	static int32 FindSector(FVector2D Position, int32 Count);

	UPROPERTY(BlueprintReadOnly, FieldNotify, Category="Ammo") FASAmmoWheelPresentation Presentation;

private:
	UFUNCTION() void Refresh();
	TWeakObjectPtr<UASInventoryComponent> Inventory;
	TWeakObjectPtr<UASItemInteractionComponent> Interaction;
	int32 HoveredIndex = INDEX_NONE;
};
