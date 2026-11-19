#pragma once
#include "CoreMinimal.h"
#include "ASPlayerMenuTypes.generated.h"

UENUM(BlueprintType)
enum class EASPlayerMenuTab : uint8 { Inventory, Quest, Modules, Crafting };

/** Navigation order and widget bindings are independent from the enum's serialized values. */
USTRUCT(BlueprintType)
struct FASPlayerMenuTabDefinition
{
	GENERATED_BODY()
	UPROPERTY(EditAnywhere, BlueprintReadWrite) EASPlayerMenuTab Tab = EASPlayerMenuTab::Inventory;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) FText Label;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) FName ButtonName;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) FName LabelName;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) FName IndicatorName;
	/** Index in the inventory screen's TabContent switcher; INDEX_NONE opens a separate screen. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, meta=(ClampMin="-1")) int32 ContentIndex = INDEX_NONE;
};

USTRUCT(BlueprintType)
struct FASPlayerMenuTabPresentation
{
	GENERATED_BODY()
	UPROPERTY(BlueprintReadOnly) EASPlayerMenuTab Tab = EASPlayerMenuTab::Inventory;
	UPROPERTY(BlueprintReadOnly) FText Label;
	UPROPERTY(BlueprintReadOnly) bool bActive = false;
	bool operator==(const FASPlayerMenuTabPresentation& Other) const { return Tab == Other.Tab && Label.EqualTo(Other.Label) && bActive == Other.bActive; }
};

USTRUCT(BlueprintType)
struct FASPlayerMenuPresentation
{
	GENERATED_BODY()
	UPROPERTY(BlueprintReadOnly) EASPlayerMenuTab ActiveTab = EASPlayerMenuTab::Inventory;
	UPROPERTY(BlueprintReadOnly) int32 ContentIndex = 0;
	UPROPERTY(BlueprintReadOnly) TArray<FASPlayerMenuTabPresentation> Tabs;
	bool operator==(const FASPlayerMenuPresentation& Other) const { return ActiveTab == Other.ActiveTab && ContentIndex == Other.ContentIndex && Tabs == Other.Tabs; }
};
