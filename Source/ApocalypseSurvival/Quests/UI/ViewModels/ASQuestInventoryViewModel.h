#pragma once
#include "CoreMinimal.h"
#include "MVVMViewModelBase.h"
#include "ASQuestInventoryViewModel.generated.h"

class APlayerController;
class APawn;
class UTexture2D;

UENUM(BlueprintType)
enum class EASQuestJournalTab : uint8
{
	InProgress,
	Completed
};

USTRUCT(BlueprintType)
struct FASQuestGoalPresentation
{
	GENERATED_BODY()
	UPROPERTY(BlueprintReadOnly) FText Label;
	UPROPERTY(BlueprintReadOnly) FText Count;
	UPROPERTY(BlueprintReadOnly) bool bComplete = false;
	bool operator==(const FASQuestGoalPresentation& Other) const { return Label.EqualTo(Other.Label) && Count.EqualTo(Other.Count) && bComplete == Other.bComplete; }
};

USTRUCT(BlueprintType)
struct FASQuestItemPresentation
{
	GENERATED_BODY()
	UPROPERTY(BlueprintReadOnly) FText Name;
	UPROPERTY(BlueprintReadOnly) FText Acquisition;
	UPROPERTY(BlueprintReadOnly) TSoftObjectPtr<UTexture2D> Icon;
	UPROPERTY(BlueprintReadOnly) bool bAcquired = false;
	bool operator==(const FASQuestItemPresentation& Other) const
	{
		return Name.EqualTo(Other.Name) && Acquisition.EqualTo(Other.Acquisition) && Icon == Other.Icon && bAcquired == Other.bAcquired;
	}
};

USTRUCT(BlueprintType)
struct FASQuestJournalEntryPresentation
{
	GENERATED_BODY()
	UPROPERTY(BlueprintReadOnly) FName QuestId;
	UPROPERTY(BlueprintReadOnly) FText Title;
	UPROPERTY(BlueprintReadOnly) FText Description;
	UPROPERTY(BlueprintReadOnly) FText Status;
	UPROPERTY(BlueprintReadOnly) bool bReported = false;
	UPROPERTY(BlueprintReadOnly) bool bReadyToReport = false;
	UPROPERTY(BlueprintReadOnly) TArray<FASQuestGoalPresentation> Goals;
	UPROPERTY(BlueprintReadOnly) TArray<FASQuestItemPresentation> Items;
	bool operator==(const FASQuestJournalEntryPresentation& Other) const;
};

USTRUCT(BlueprintType)
struct FASQuestInventoryPresentation
{
	GENERATED_BODY()
	UPROPERTY(BlueprintReadOnly) TArray<FASQuestJournalEntryPresentation> Entries;
	UPROPERTY(BlueprintReadOnly) FText EmptyMessage;
	UPROPERTY(BlueprintReadOnly) bool bLoading = true;
	UPROPERTY(BlueprintReadOnly) EASQuestJournalTab SelectedTab = EASQuestJournalTab::InProgress;
	UPROPERTY(BlueprintReadOnly) int32 InProgressCount = 0;
	UPROPERTY(BlueprintReadOnly) int32 CompletedCount = 0;
	bool operator==(const FASQuestInventoryPresentation& Other) const { return Entries == Other.Entries && EmptyMessage.EqualTo(Other.EmptyMessage) && bLoading == Other.bLoading && SelectedTab == Other.SelectedTab && InProgressCount == Other.InProgressCount && CompletedCount == Other.CompletedCount; }
};

/** Local projection only. Accepting, collecting and reporting remain server gameplay operations. */
UCLASS(BlueprintType)
class APOCALYPSESURVIVAL_API UASQuestInventoryViewModel : public UMVVMViewModelBase
{
	GENERATED_BODY()
public:
	void Initialize(APlayerController* Controller);
	void Shutdown();
	virtual void BeginDestroy() override;
	UFUNCTION(BlueprintCallable, Category = "Quest|ViewModel") void Refresh();
	UFUNCTION(BlueprintCallable, Category = "Quest|ViewModel") void SelectTab(EASQuestJournalTab Tab);
	UPROPERTY(BlueprintReadOnly, FieldNotify, Category = "Quest|ViewModel") FASQuestInventoryPresentation Presentation;
private:
	EASQuestJournalTab SelectedTab = EASQuestJournalTab::InProgress;
	UFUNCTION() void HandlePawnChanged(APawn* Pawn);
	TWeakObjectPtr<APlayerController> Player;
	TWeakObjectPtr<class AASPlayerController> ObservedController;
	TWeakObjectPtr<class UASQuestComponent> Quests;
};
