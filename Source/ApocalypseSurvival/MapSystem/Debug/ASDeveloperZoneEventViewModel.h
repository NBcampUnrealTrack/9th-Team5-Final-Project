#pragma once

#include "CoreMinimal.h"
#include "MVVMViewModelBase.h"
#include "ASDeveloperZoneEventViewModel.generated.h"

class AASPlayerController;
class APlayerController;
class UASMapDefinition;
class UASMapStateComponent;
class UASZoneEffectDefinition;

USTRUCT(BlueprintType)
struct FASDeveloperZoneEventEntry
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly, Category = "Developer")
	FName EventId;

	UPROPERTY(BlueprintReadOnly, Category = "Developer")
	FText Label;
};

UCLASS()
class UASDeveloperZoneEventViewModel : public UMVVMViewModelBase
{
	GENERATED_BODY()

public:
	void Initialize(APlayerController* OwningPlayer);
	void Refresh();
	void OpenEventPicker();
	bool CloseEventPicker();
	void StartEvent(FName EventId);
	void StopEvents();

	const TArray<FASDeveloperZoneEventEntry>& GetEntries() const { return Entries; }
	bool IsEventPickerOpen() const { return bEventPickerOpen; }
	const FText& GetStatusText() const { return StatusText; }

private:
	void SetActionMessage(const FText& Message);
	void UpdateStatusText();

	UPROPERTY(BlueprintReadOnly, FieldNotify, Category = "Developer", meta = (AllowPrivateAccess = "true"))
	TArray<FASDeveloperZoneEventEntry> Entries;

	UPROPERTY(BlueprintReadOnly, FieldNotify, Category = "Developer", meta = (AllowPrivateAccess = "true"))
	bool bEventPickerOpen = false;

	UPROPERTY(BlueprintReadOnly, FieldNotify, Category = "Developer", meta = (AllowPrivateAccess = "true"))
	FText StatusText;

	UPROPERTY(Transient)
	TObjectPtr<UASZoneEffectDefinition> CurrentDefinition;

	TWeakObjectPtr<AASPlayerController> Player;
	TWeakObjectPtr<const UASMapStateComponent> CurrentMapState;
	TWeakObjectPtr<const UASMapDefinition> CurrentMapDefinition;
	int32 MatchId = INDEX_NONE;
	FText ActionMessage;
	bool bMapRunning = false;
	bool bInZone = false;
};
