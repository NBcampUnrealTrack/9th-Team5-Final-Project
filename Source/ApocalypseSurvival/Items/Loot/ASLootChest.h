#pragma once

#include "CoreMinimal.h"
#include "Items/Data/ASItemAssetLoading.h"
#include "GameFramework/Actor.h"
#include "Interaction/ASInteractable.h"
#include "Items/Data/ASItemGrant.h"
#include "Items/Loot/ASLootDefinition.h"
#include "ASLootChest.generated.h"

class AASLootChest;
class UASInventoryComponent;
class UBoxComponent;
class USceneComponent;
class UStaticMeshComponent;
class UMaterialInterface;
class APawn;
class AASDroppedItem;
class UASRelicDefinition;

DECLARE_DYNAMIC_MULTICAST_DELEGATE_TwoParams(
	FASLootInteractionRequestedSignature,
	AASLootChest*, LootChest,
	AActor*, Interactor);

/** A world container whose contents can be transferred into another inventory. */
UCLASS(Blueprintable)
class APOCALYPSESURVIVAL_API AASLootChest : public AActor, public IASInteractable
{
	GENERATED_BODY()

public:
	AASLootChest();
	virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;

	UFUNCTION(BlueprintPure, Category = "Loot")
	UASInventoryComponent* GetLootInventory() const { return LootInventory; }

	/** Optional relic offered by this chest. The offer is shared and can be claimed once. */
	UFUNCTION(BlueprintPure, Category = "Loot|Relic")
	UASRelicDefinition* GetRelicReward() const { return RelicReward; }

	UFUNCTION(BlueprintPure, Category = "Loot|Relic")
	bool HasUnclaimedRelicReward() const;

	bool HasRemainingLoot() const;

	UFUNCTION(BlueprintPure, Category = "Loot|Appearance")
	bool IsOpened() const { return bIsOpened; }

	/** Server-only. Sets (or clears with nullptr) the relic offered by this chest. Used by preset spawning. */
	UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category = "Loot|Relic")
	void SetRelicReward(UASRelicDefinition* InRelic);

	/** Server-only. Equips this chest's optional relic offer to the interacting player's run. */
	UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category = "Loot|Relic")
	bool ClaimRelicReward(APawn* Interactor, FString& OutError);

	/** Replace default contents before FinishSpawning/BeginPlay. Empty explicitly spawns an empty chest.
	 * Server-only. Returns false for invalid grants or after initialization has begun.
	 */
	UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category = "Loot")
	bool SetInitialLoot(const TArray<FASItemGrant>& Items);

	/** Applies preset rarity appearance on the server; the resulting visual settings replicate to clients. */
	UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category = "Loot|Appearance")
	void SetLootRarityAppearance(EASLootRarity Rarity, UStaticMesh* MeshOverride,
		UMaterialInterface* MaterialOverride, int32 MaterialIndex, FLinearColor ColorParameterValue, FName ColorParameter);

	UFUNCTION(BlueprintPure, Category = "Loot|Appearance")
	EASLootRarity GetLootRarity() const { return LootRarity; }
	EASLootChestContents GetLootContents() const { return LootContents; }
	void SetLootContents(EASLootChestContents InContents);
	/** Resolve configured appearance asynchronously while preserving the immediate spawn API. */
	void SetLootRarityFromSettings(EASLootRarity Rarity);
	
	/** 루팅 창 제목. 비어 있으면 희귀도 기본 문구를 쓴다. (예: 시체 상자 "OOO의 시체") */
	UFUNCTION(BlueprintPure, Category = "Loot")
	FText GetLootDisplayName() const { return LootDisplayName; }

	/** 서버 전용. 스폰 직후(FinishSpawning 전)에 넣으면 첫 복제부터 같이 간다. */
	UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category = "Loot")
	void SetLootDisplayName(const FText& InDisplayName);

	/** Applied once after construction. Also used by BeginPlay; returns the cached result on repeat calls.
	 * Failed additions are rolled back. Spawn callers destroy the rejected chest.
	 */
	UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category = "Loot")
	bool InitializeInitialLoot(FString& OutError);
	const FString& GetInitialLootError() const { return InitialLootError; }

	/** Server revalidates range, recipient ownership and remaining quantity for every pickup. */
	UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category = "Loot")
	int32 TakeLoot(APawn* Interactor, UASInventoryComponent* TargetInventory, FGuid InstanceId, int32 Quantity);
	int32 TakeLootToSlot(APawn* Interactor, UASInventoryComponent* TargetInventory, FGuid InstanceId, int32 Quantity,
		int32 TargetSlot, FGuid ExpectedTarget);

	/** Server-only: transfer a whole stack directly from this chest to a nearby replicated world drop. */
	UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category = "Loot")
	AASDroppedItem* DropLoot(APawn* Interactor, FGuid InstanceId);

	virtual bool CanInteract_Implementation(AActor* Interactor) const override;
	virtual void Interact_Implementation(AActor* Interactor) override;
	virtual FVector GetInteractionLocation_Implementation() const override;
	virtual float GetInteractionRange_Implementation() const override;

	/** UI/controller code can subscribe without the chest depending on a widget class. */
	UPROPERTY(BlueprintAssignable, Category = "Loot")
	FASLootInteractionRequestedSignature OnLootInteractionRequested;

protected:
	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;

	/** Blueprint hook for opening a loot widget or playing presentation. */
	UFUNCTION(BlueprintImplementableEvent, Category = "Loot", meta = (DisplayName = "On Loot Interaction Requested"))
	void BP_OnLootInteractionRequested(AActor* Interactor);

private:
	bool IsWithinInteractionRange(const AActor* Interactor) const;
	void ApplyLootRarityAppearance();
	void UpdateEmptyDespawnTimer();
	void DespawnIfStillEmpty();

	UFUNCTION()
	void HandleLootInventoryChanged();

	UFUNCTION()
	void OnRep_LootRarityAppearance();

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Components", meta = (AllowPrivateAccess = "true"))
	TObjectPtr<USceneComponent> SceneRoot;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Components", meta = (AllowPrivateAccess = "true"))
	TObjectPtr<UStaticMeshComponent> ChestMesh;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Components", meta = (AllowPrivateAccess = "true"))
	TObjectPtr<UBoxComponent> InteractionCollision;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Components", meta = (AllowPrivateAccess = "true"))
	TObjectPtr<UASInventoryComponent> LootInventory;

	/** Optional build reward. A chest's relic can be claimed by one player. */
	UPROPERTY(Replicated, EditAnywhere, BlueprintReadOnly, Category = "Loot|Relic", meta = (AllowPrivateAccess = "true", ExposeOnSpawn = "true"))
	TObjectPtr<UASRelicDefinition> RelicReward;

	UPROPERTY(Replicated, VisibleInstanceOnly, BlueprintReadOnly, Category = "Loot|Relic", meta = (AllowPrivateAccess = "true"))
	bool bRelicRewardClaimed = false;

	/** Spawn input overrides the Blueprint defaults; applied once on the server before Blueprint BeginPlay. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Loot", meta = (AllowPrivateAccess = "true", ExposeOnSpawn = "true"))
	TArray<FASItemGrant> InitialLoot;

	/** Preserve explicit API input if a Blueprint construction script changes InitialLoot defaults. */
	UPROPERTY(Transient)
	TArray<FASItemGrant> SpawnInitialLoot;
	bool bHasSpawnInitialLoot = false;
	bool bInitialLootAttempted = false;
	bool bInitialLootSucceeded = false;
	FString InitialLootError;

	UPROPERTY(ReplicatedUsing = OnRep_LootRarityAppearance, VisibleInstanceOnly, BlueprintReadOnly,
		Category = "Loot|Appearance", meta = (AllowPrivateAccess = "true"))
	EASLootRarity LootRarity = EASLootRarity::Uncommon;
	UPROPERTY(ReplicatedUsing = OnRep_LootRarityAppearance, VisibleInstanceOnly, BlueprintReadOnly,
		Category = "Loot|Appearance", meta = (AllowPrivateAccess = "true"))
	TObjectPtr<UStaticMesh> LootMeshOverride;
	UPROPERTY(ReplicatedUsing = OnRep_LootRarityAppearance, VisibleInstanceOnly, BlueprintReadOnly,
		Category = "Loot|Appearance", meta = (AllowPrivateAccess = "true"))
	TObjectPtr<UMaterialInterface> LootMaterialOverride;
	UPROPERTY(ReplicatedUsing = OnRep_LootRarityAppearance, VisibleInstanceOnly, BlueprintReadOnly,
		Category = "Loot|Appearance", meta = (AllowPrivateAccess = "true"))
	int32 LootAppearanceMaterialIndex = 0;
	UPROPERTY(ReplicatedUsing = OnRep_LootRarityAppearance, VisibleInstanceOnly, BlueprintReadOnly,
		Category = "Loot|Appearance", meta = (AllowPrivateAccess = "true"))
	FLinearColor LootRarityColor = FLinearColor::White;
	UPROPERTY(ReplicatedUsing = OnRep_LootRarityAppearance, VisibleInstanceOnly, BlueprintReadOnly,
		Category = "Loot|Appearance", meta = (AllowPrivateAccess = "true"))
	FName LootRarityColorParameter = NAME_None;

	/** Open variants keyed by the closed mesh, including any meshes selected by loot presets. */
	UPROPERTY(EditDefaultsOnly, Category = "Loot|Appearance")
	TMap<TObjectPtr<UStaticMesh>, TObjectPtr<UStaticMesh>> OpenMeshVariants;

	UPROPERTY(ReplicatedUsing = OnRep_LootRarityAppearance)
	bool bIsOpened = false;
	
	UPROPERTY(Replicated, VisibleInstanceOnly, BlueprintReadOnly, Category = "Loot", meta = (AllowPrivateAccess = "true"))
	FText LootDisplayName;
	UPROPERTY(Replicated)
	EASLootChestContents LootContents = EASLootChestContents::Mixed;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Interaction", meta = (AllowPrivateAccess = "true", ClampMin = "0.0", Units = "cm"))
	float InteractionRange = 250.0f;

	/** Enable cleanup for temporary containers such as corpse loot. */
	UPROPERTY(EditDefaultsOnly, Category = "Loot")
	bool bDespawnWhenEmpty = false;

	/** Seconds a temporary empty container remains in the world. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Loot", meta = (AllowPrivateAccess = "true", ClampMin = "0.0", Units = "s"))
	float EmptyDespawnDelay = 30.0f;

	FTimerHandle EmptyDespawnTimerHandle;
	FASItemAssetRequest AppearanceAssetRequest;
	bool bApplyingRaritySettings = false;
};
