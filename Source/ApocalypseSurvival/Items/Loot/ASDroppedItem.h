#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "Blueprint/UserWidget.h"
#include "Components/WidgetComponent.h"
#include "Interaction/ASInteractable.h"
#include "Items/Data/ASItemAssetLoading.h"
#include "Items/Data/ASItemTypes.h"
#include "MVVMViewModelBase.h"
#include "ASDroppedItem.generated.h"

class AASDroppedItem;
class UASInventoryComponent;
class UASItemInstance;
class UBoxComponent;
class UStaticMeshComponent;
class UWidgetComponent;
class UTextBlock;
class UBorder;
class UASItemInteractionComponent;

UCLASS()
class UASDroppedItemNameViewModel : public UMVVMViewModelBase
{
	GENERATED_BODY()
public:
	void SetItem(const UASItemInstance* Item);
	bool CanShow(const AASDroppedItem* Drop, const UASItemInteractionComponent* Interaction) const;
	bool RequestPickup(AASDroppedItem* Drop, UASItemInteractionComponent* Interaction) const;

	UPROPERTY(BlueprintReadOnly, FieldNotify, Category = "Item")
	FText DisplayName;

	UPROPERTY(BlueprintReadOnly, FieldNotify, Category = "Item")
	EASLootRarity Rarity = EASLootRarity::Uncommon;
};

/** Moves a hovered nameplate above other world labels while preserving the same widget and input. */
UCLASS()
class APOCALYPSESURVIVAL_API UASDroppedItemNameComponent : public UWidgetComponent
{
	GENERATED_BODY()
public:
	void SetRaised(bool bRaised);
	virtual void TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction) override;
private:
	// Keep the Slate widget alive until the component joins its new layer on the next tick.
	TSharedPtr<SWidget> TransitionWidget;
};

/** Screen-facing item name; the only mouse pickup target for a dropped item. */
UCLASS(Abstract)
class APOCALYPSESURVIVAL_API UASDroppedItemNameWidget : public UUserWidget
{
	GENERATED_BODY()
public:
	void SetItem(AASDroppedItem* InItem);
	void RefreshVisibility();
	void SetWorldHovered(bool bHovered);
protected:
	virtual bool Initialize() override;
	virtual FReply NativeOnMouseButtonDown(const FGeometry& Geometry, const FPointerEvent& Event) override;
	virtual void NativeOnMouseEnter(const FGeometry& Geometry, const FPointerEvent& Event) override;
	virtual void NativeOnMouseLeave(const FPointerEvent& Event) override;
	virtual void NativeDestruct() override;
	virtual int32 NativePaint(const FPaintArgs& Args, const FGeometry& Geometry, const FSlateRect& CullingRect,
		FSlateWindowElementList& Elements, int32 LayerId, const FWidgetStyle& Style, bool bParentEnabled) const override;

	UPROPERTY(meta = (BindWidget))
	TObjectPtr<UTextBlock> ItemName;
	UPROPERTY(meta = (BindWidget))
	TObjectPtr<UBorder> NameBackground;
	UPROPERTY(EditDefaultsOnly, Category = "Appearance")
	TMap<EASLootRarity, FLinearColor> RarityTextColors;
	UPROPERTY(EditDefaultsOnly, Category = "Appearance")
	FLinearColor HoverBackgroundColor = FLinearColor(0.015f, 0.018f, 0.022f, 0.68f);
	UPROPERTY(EditDefaultsOnly, Category = "Appearance")
	FLinearColor HoverBracketColor = FLinearColor(1, 1, 1, 0.95f);
	UPROPERTY(EditDefaultsOnly, Category = "Appearance", meta = (ClampMin = "0.0"))
	float HoverBracketLength = 8.0f;

private:
	void RenderRarity();
	void RefreshHoverAppearance();
	UASItemInteractionComponent* GetLocalInteraction() const;
	UPROPERTY(Transient)
	TWeakObjectPtr<AASDroppedItem> ItemActor;
	UPROPERTY(Transient)
	TObjectPtr<UASDroppedItemNameViewModel> ViewModel;
	FLinearColor DefaultBackgroundColor;
	FSlateColor DefaultTextColor;
	bool bPointerHovered = false;
	bool bWorldHovered = false;
};

/** One world item stack. Right-click picks it up directly, without opening a loot window. */
UCLASS()
class APOCALYPSESURVIVAL_API AASDroppedItem : public AActor, public IASInteractable
{
	GENERATED_BODY()
public:
	AASDroppedItem();
	/** Height of the shared interaction and effect origin above a traced drop surface. */
	static constexpr float GroundAnchorHeight = 30.0f;
	UASInventoryComponent* GetLootInventory() const { return DroppedInventory; }
	UASItemInstance* GetDroppedItem() const;
	/** MaxDistance 가 0 보다 크면 상호작용 거리 대신 그 거리로 검사한다 (F 일괄 줍기용). */
	int32 Pickup(APawn* Interactor, UASInventoryComponent* TargetInventory, float MaxDistance = -1.0f);
	/** Local cosmetic state only; each player's item interaction component updates it. */
	void SetWorldHovered(bool bHovered);
	UFUNCTION()
	void RefreshNameVisibility();
	bool IsInInitialNameReveal() const { return bInInitialNameReveal; }

	virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;
	virtual bool CanInteract_Implementation(AActor* Interactor) const override;
	virtual void Interact_Implementation(AActor* Interactor) override;
	virtual FVector GetInteractionLocation_Implementation() const override { return GetActorLocation(); }
	virtual float GetInteractionRange_Implementation() const override { return 250.0f; }
protected:
	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;
private:
	/** Server placement shared by inventory, chest and monster drops, including late mesh loads. */
	void SeparateFromNearbyDrops();
	void RefineGroundHeight(const FVector2D& MeshExtent);
	void FinishInitialNameReveal();
	float GetDropFootprintRadius() const;
	/** Minimum centre-to-centre distance. Larger meshes also reserve their actual footprint. */
	UPROPERTY(EditDefaultsOnly, Category = "Item|Drop", meta = (ClampMin = "30.0", Units = "cm"))
	float MinimumDropSpacing = 100.0f;
	UPROPERTY(EditDefaultsOnly, Category = "Item|Drop", meta = (ClampMin = "150.0", Units = "cm"))
	float DropSearchRadius = 1500.0f;
	UFUNCTION()
	void HandleInventoryChanged();
	UPROPERTY(VisibleAnywhere)
	TObjectPtr<UBoxComponent> InteractionCollision;
	UPROPERTY(VisibleAnywhere)
	TObjectPtr<UStaticMeshComponent> ItemMesh;
	/** Cosmetic only; enabled on clients while a Legendary item remains in this drop. */
	UPROPERTY(VisibleAnywhere, Category = "Item|Appearance")
	TObjectPtr<UStaticMeshComponent> LegendaryBeam;
	UPROPERTY(VisibleAnywhere)
	TObjectPtr<UWidgetComponent> NameLabel;
	UPROPERTY(EditDefaultsOnly, Category = "Item|Appearance")
	TSoftClassPtr<UASDroppedItemNameWidget> NameWidgetClass = TSoftClassPtr<UASDroppedItemNameWidget>(FSoftObjectPath(
		TEXT("/Game/ApocalypseSurvival/Items/UI/WBP_DroppedItemName.WBP_DroppedItemName_C")));
	UPROPERTY(VisibleAnywhere)
	TObjectPtr<UASInventoryComponent> DroppedInventory;
	UPROPERTY(ReplicatedUsing = RefreshNameVisibility)
	bool bInInitialNameReveal = false;
	FTimerHandle InitialNameRevealTimer;
	FASItemAssetRequest MeshAssetRequest;
	bool bStartedInitialNameReveal = false;
	bool bWorldHovered = false;
};
