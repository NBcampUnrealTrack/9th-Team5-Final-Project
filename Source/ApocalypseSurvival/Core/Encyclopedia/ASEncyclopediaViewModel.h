#pragma once

#include "CoreMinimal.h"
#include "Items/Data/ASItemTypes.h"
#include "MVVMViewModelBase.h"
#include "ASEncyclopediaViewModel.generated.h"

class APlayerController;
class UASEncyclopediaDiscoverySubsystem;
class UASModuleCollectionSubsystem;
class UTexture2D;

UENUM(BlueprintType)
enum class EASEncyclopediaTab : uint8
{
	Items,
	Modules,
	Relics,
	Monsters
};

USTRUCT(BlueprintType)
struct FASEncyclopediaEntry
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly, Category = "Encyclopedia")
	FName Id;

	UPROPERTY(BlueprintReadOnly, Category = "Encyclopedia")
	FText Name;

	UPROPERTY(BlueprintReadOnly, Category = "Encyclopedia")
	FText Category;

	UPROPERTY(BlueprintReadOnly, Category = "Encyclopedia")
	FText Status;

	UPROPERTY(BlueprintReadOnly, Category = "Encyclopedia")
	EASLootRarity Rarity = EASLootRarity::Uncommon;

	UPROPERTY(BlueprintReadOnly, Category = "Encyclopedia")
	FText Description;

	UPROPERTY(BlueprintReadOnly, Category = "Encyclopedia")
	FText UnlockCondition;

	UPROPERTY(BlueprintReadOnly, Category = "Encyclopedia")
	TSoftObjectPtr<UTexture2D> Icon;

	UPROPERTY(BlueprintReadOnly, Category = "Encyclopedia")
	bool bLocked = false;

	int32 Group = 0;
};

UCLASS()
class UASEncyclopediaViewModel : public UMVVMViewModelBase
{
	GENERATED_BODY()

public:
	void Initialize(APlayerController* Player);
	void Shutdown();
	void SelectTab(EASEncyclopediaTab Tab);
	void SelectFilter(int32 OptionIndex);
	void SelectEntry(FName Id);

	UPROPERTY(BlueprintReadOnly, FieldNotify, Category = "Encyclopedia")
	EASEncyclopediaTab ActiveTab = EASEncyclopediaTab::Items;

	UPROPERTY(BlueprintReadOnly, FieldNotify, Category = "Encyclopedia")
	TArray<FASEncyclopediaEntry> VisibleEntries;

	UPROPERTY(BlueprintReadOnly, FieldNotify, Category = "Encyclopedia")
	FASEncyclopediaEntry SelectedEntry;

	UPROPERTY(BlueprintReadOnly, Category = "Encyclopedia")
	TArray<FText> FilterOptions;

	UPROPERTY(BlueprintReadOnly, Category = "Encyclopedia")
	FText EmptyMessage;

	UPROPERTY(BlueprintReadOnly, Category = "Encyclopedia")
	FText CountText;

	int32 GetFilterIndex() const { return FilterIndex; }

private:
	void LoadActiveTab();
	void LoadItems();
	void LoadModules();
	void LoadRelics();
	void LoadMonsters();
	void ApplyFilter();
	void RefreshDiscoveries();

	UFUNCTION()
	void RefreshModules();

	UPROPERTY(Transient)
	TArray<FASEncyclopediaEntry> Entries;

	TWeakObjectPtr<UASEncyclopediaDiscoverySubsystem> Discoveries;
	TWeakObjectPtr<UASModuleCollectionSubsystem> Collection;
	int32 FilterIndex = 0;
};
