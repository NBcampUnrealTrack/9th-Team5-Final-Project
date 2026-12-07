#pragma once

#include "CoreMinimal.h"
#include "MVVMViewModelBase.h"
#include "ASDeveloperZoneEventViewModel.generated.h"

class AASPlayerController;
class APlayerController;
class UASMapDefinition;
class UASMapStateComponent;
class UASPingInputSubsystem;
class UASZoneEffectDefinition;

USTRUCT(BlueprintType)
struct FASDeveloperZoneEventEntry
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly, Category = "Developer")
	FName EventId;

	UPROPERTY(BlueprintReadOnly, Category = "Developer")
	FText Label;

	UPROPERTY(BlueprintReadOnly, Category = "Developer")
	int32 DangerLevel = INDEX_NONE;
};

UCLASS()
class UASDeveloperZoneEventViewModel : public UMVVMViewModelBase
{
	GENERATED_BODY()

public:
	enum class EPickerMode : uint8 { Events, Danger };

	void Initialize(APlayerController* OwningPlayer);
	void Refresh();
	void OpenPicker(EPickerMode Mode);
	bool ClosePicker();
	void SelectEntry(FName EventId, int32 DangerLevel);
	void StopEvents();
	void ToggleSpawnRing();
	void TogglePingTeleport();

	const TArray<FASDeveloperZoneEventEntry>& GetEntries() const { return Entries; }
	bool IsPickerOpen() const { return bPickerOpen; }
	bool IsDangerPicker() const { return PickerMode == EPickerMode::Danger; }
	const FText& GetPickerTitle() const { return PickerTitle; }
	const FText& GetStatusText() const { return StatusText; }
	const FText& GetSpawnRingStatusText() const { return SpawnRingStatusText; }
	const FText& GetPingTeleportStatusText() const { return PingTeleportStatusText; }

private:
	void RebuildEntries();
	void RefreshToggleStatuses();
	UASPingInputSubsystem* GetPingInputSubsystem() const;
	void UpdatePickerTitle();
	/** bDangerAction이면 이벤트가 없어도 위험도 설정은 허용한다. */
	bool RefreshActionAvailability(bool bDangerAction);
	void SetActionMessage(const FText& Message);
	/** 상태를 표시하고 현재 구역 디버그 명령의 요청 가능 여부를 반환한다. */
	bool UpdateStatusText(bool bDangerAction);
	/** 닫힌 메뉴는 공통 안내를, 위험도 팝업은 위험도 기준 안내를 보인다. */
	bool UpdateStatusText() { return UpdateStatusText(bPickerOpen && IsDangerPicker()); }

	UPROPERTY(BlueprintReadOnly, FieldNotify, Category = "Developer", meta = (AllowPrivateAccess = "true"))
	TArray<FASDeveloperZoneEventEntry> Entries;

	UPROPERTY(BlueprintReadOnly, FieldNotify, Category = "Developer", meta = (AllowPrivateAccess = "true"))
	bool bPickerOpen = false;

	UPROPERTY(BlueprintReadOnly, FieldNotify, Category = "Developer", meta = (AllowPrivateAccess = "true"))
	FText PickerTitle;

	UPROPERTY(BlueprintReadOnly, FieldNotify, Category = "Developer", meta = (AllowPrivateAccess = "true"))
	FText StatusText;

	UPROPERTY(BlueprintReadOnly, FieldNotify, Category = "Developer", meta = (AllowPrivateAccess = "true"))
	FText SpawnRingStatusText;

	UPROPERTY(BlueprintReadOnly, FieldNotify, Category = "Developer", meta = (AllowPrivateAccess = "true"))
	FText PingTeleportStatusText;

	UPROPERTY(Transient)
	TObjectPtr<UASZoneEffectDefinition> CurrentDefinition;

	TWeakObjectPtr<AASPlayerController> Player;
	TWeakObjectPtr<const UASMapStateComponent> CurrentMapState;
	TWeakObjectPtr<const UASMapDefinition> CurrentMapDefinition;
	int32 MatchId = INDEX_NONE;
	int32 CurrentDangerLevel = INDEX_NONE;
	FText ActionMessage;
	EPickerMode PickerMode = EPickerMode::Events;
	bool bMapRunning = false;
	bool bReadyPhase = false;
};
