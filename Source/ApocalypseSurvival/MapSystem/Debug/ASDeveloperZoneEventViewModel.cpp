#include "MapSystem/Debug/ASDeveloperZoneEventViewModel.h"

#include "Core/Framework/ASGameState.h"
#include "Core/Framework/ASPlayerController.h"
#include "Engine/LocalPlayer.h"
#include "Engine/World.h"
#include "MapSystem/Debug/ASZoneEventDebug.h"
#include "MapSystem/Ping/ASPingInputSubsystem.h"
#include "MapSystem/UI/ASMapViewModelSubsystem.h"
#include "MapSystem/Zone/ASMapDefinition.h"
#include "MapSystem/Zone/ASMapFunctionLibrary.h"
#include "MapSystem/Zone/ASMapStateComponent.h"
#include "MapSystem/Zone/Effects/ASZoneEffectDefinition.h"

#define LOCTEXT_NAMESPACE "ASDeveloperZoneEventViewModel"

void UASDeveloperZoneEventViewModel::Initialize(APlayerController* OwningPlayer)
{
	Player = Cast<AASPlayerController>(OwningPlayer);
	if (AASPlayerController* Controller = Player.Get())
	{
		Controller->OnDebugZoneEventResult.AddUObject(this, &ThisClass::SetActionMessage);
	}
}

void UASDeveloperZoneEventViewModel::Refresh()
{
#if !UE_BUILD_SHIPPING
	RefreshToggleStatuses();
	const AASPlayerController* Controller = Player.Get();
	const UASMapStateComponent* State = UASMapFunctionLibrary::GetMapStateComponent(Controller);
	const FASMapStateSnapshot* Snapshot = State ? &State->GetSnapshot() : nullptr;
	const UWorld* World = Controller ? Controller->GetWorld() : nullptr;
	const AASGameState* GameState = World ? World->GetGameState<AASGameState>() : nullptr;
	const bool bNewReadyPhase = GameState && GameState->GetCurrentPhase() == EGamePhase::Ready;
	const bool bNewMapRunning = GameState && Snapshot && Snapshot->bMapReady && Snapshot->bMapRunning;
	const FASMapStateSnapshot* RunningMap = bNewMapRunning ? Snapshot : nullptr;
	const UASMapDefinition* MapDefinition = State ? State->GetMapDefinition() : nullptr;
	UASZoneEffectDefinition* EffectDefinition = MapDefinition ? MapDefinition->ZoneEffectDefinition.Get() : nullptr;
	const int32 NewMatchId = RunningMap ? RunningMap->MatchId : INDEX_NONE;
	const bool bMapChanged = CurrentMapState.Get() != State || CurrentMapDefinition.Get() != MapDefinition || MatchId != NewMatchId;
	if (bMapChanged)
	{
		CurrentMapState = State;
		CurrentMapDefinition = MapDefinition;
		MatchId = NewMatchId;
		ActionMessage = FText::GetEmpty();
	}

	const bool bDefinitionChanged = CurrentDefinition.Get() != EffectDefinition;
	if (bDefinitionChanged)
	{
		CurrentDefinition = EffectDefinition;
		if (bPickerOpen && !IsDangerPicker())
		{
			RebuildEntries();
		}
	}

	const FASZoneRuntimeState* Zone = RunningMap && Controller
		? RunningMap->FindZone(ASZoneEventDebug::FindPawnZoneId(Controller->GetPawn())) : nullptr;
	const int32 NewDangerLevel = Zone ? Zone->DangerLevel : INDEX_NONE;
	const bool bDangerChanged = CurrentDangerLevel != NewDangerLevel;
	if (bMapChanged || bDefinitionChanged || bMapRunning != bNewMapRunning
		|| bReadyPhase != bNewReadyPhase || bDangerChanged)
	{
		bMapRunning = bNewMapRunning;
		bReadyPhase = bNewReadyPhase;
		CurrentDangerLevel = NewDangerLevel;
		UpdateStatusText();
	}
	if (bPickerOpen && IsDangerPicker() && bDangerChanged)
	{
		UpdatePickerTitle();
	}
#endif
}

void UASDeveloperZoneEventViewModel::OpenPicker(EPickerMode Mode)
{
	if (bPickerOpen) return;

	PickerMode = Mode;
	if (!RefreshActionAvailability(Mode == EPickerMode::Danger)) return;

	RebuildEntries();
	UpdatePickerTitle();
	UE_MVVM_SET_PROPERTY_VALUE(bPickerOpen, true);
}

bool UASDeveloperZoneEventViewModel::ClosePicker()
{
	const bool bClosed = UE_MVVM_SET_PROPERTY_VALUE(bPickerOpen, false);
	if (bClosed)
	{
		UpdateStatusText();
	}
	return bClosed;
}

void UASDeveloperZoneEventViewModel::SelectEntry(FName EventId, int32 DangerLevel)
{
	if (!ClosePicker() || !RefreshActionAvailability(IsDangerPicker())) return;

	if (AASPlayerController* Controller = Player.Get())
	{
		if (IsDangerPicker())
		{
			Controller->ServerDebugSetZoneDanger(DangerLevel);
		}
		else
		{
			Controller->ServerDebugStartZoneEvent(EventId);
		}
	}
}

void UASDeveloperZoneEventViewModel::StopEvents()
{
	if (bPickerOpen) return;

	if (!RefreshActionAvailability(false)) return;

	if (AASPlayerController* Controller = Player.Get())
	{
		Controller->ServerDebugStopZoneEvents();
	}
}

void UASDeveloperZoneEventViewModel::ToggleSpawnRing()
{
#if !UE_BUILD_SHIPPING
	if (UASMapViewModelSubsystem* Map = UASMapViewModelSubsystem::Get(Player.Get()))
	{
		Map->SetShowNightSpawnRing(!Map->IsNightSpawnRingShown());
		RefreshToggleStatuses();
	}
#endif
}

void UASDeveloperZoneEventViewModel::TogglePingTeleport()
{
#if !UE_BUILD_SHIPPING
	if (UASPingInputSubsystem* PingInput = GetPingInputSubsystem())
	{
		PingInput->SetPingTeleportEnabled(!PingInput->IsPingTeleportEnabled());
		RefreshToggleStatuses();
	}
#endif
}

UASPingInputSubsystem* UASDeveloperZoneEventViewModel::GetPingInputSubsystem() const
{
	const AASPlayerController* Controller = Player.Get();
	const ULocalPlayer* LocalPlayer = Controller ? Controller->GetLocalPlayer() : nullptr;
	return LocalPlayer ? LocalPlayer->GetSubsystem<UASPingInputSubsystem>() : nullptr;
}

void UASDeveloperZoneEventViewModel::RefreshToggleStatuses()
{
#if !UE_BUILD_SHIPPING
	const UASMapViewModelSubsystem* Map = UASMapViewModelSubsystem::Get(Player.Get());
	const UASPingInputSubsystem* PingInput = GetPingInputSubsystem();
	const FText On = LOCTEXT("ToggleOn", "ON");
	const FText Off = LOCTEXT("ToggleOff", "OFF");

	const FText& SpawnRingStatus = Map && Map->IsNightSpawnRingShown() ? On : Off;
	if (!SpawnRingStatusText.EqualTo(SpawnRingStatus))
	{
		SpawnRingStatusText = SpawnRingStatus;
		UE_MVVM_BROADCAST_FIELD_VALUE_CHANGED(SpawnRingStatusText);
	}

	const FText& PingTeleportStatus = PingInput && PingInput->IsPingTeleportEnabled() ? On : Off;
	if (!PingTeleportStatusText.EqualTo(PingTeleportStatus))
	{
		PingTeleportStatusText = PingTeleportStatus;
		UE_MVVM_BROADCAST_FIELD_VALUE_CHANGED(PingTeleportStatusText);
	}
#endif
}

void UASDeveloperZoneEventViewModel::RebuildEntries()
{
	Entries.Reset();
	if (IsDangerPicker())
	{
		for (int32 Level = ASMap::MinDangerLevel; Level <= ASMap::MaxDangerLevel; ++Level)
		{
			FASDeveloperZoneEventEntry& Entry = Entries.AddDefaulted_GetRef();
			Entry.DangerLevel = Level;
			Entry.Label = FText::Format(LOCTEXT("DangerEntry", "위험도 {0}"), FText::AsNumber(Level));
		}
	}
	else if (CurrentDefinition)
	{
		Entries.Reserve(CurrentDefinition->Events.Num());
		for (const FASZoneEventSettings& Event : CurrentDefinition->Events)
		{
			FASDeveloperZoneEventEntry& Entry = Entries.AddDefaulted_GetRef();
			Entry.EventId = Event.EventId;
			Entry.Label = Event.DisplayName.IsEmpty() ? FText::FromName(Event.EventId) : Event.DisplayName;
		}
	}
	UE_MVVM_BROADCAST_FIELD_VALUE_CHANGED(Entries);
}

void UASDeveloperZoneEventViewModel::UpdatePickerTitle()
{
	FText NewTitle;
	if (!IsDangerPicker())
	{
		NewTitle = LOCTEXT("EventPickerTitle", "실행할 구역 이벤트 선택");
	}
	else if (CurrentDangerLevel == INDEX_NONE)
	{
		NewTitle = LOCTEXT("DangerPickerTitle", "위험도 선택");
	}
	else
	{
		NewTitle = FText::Format(LOCTEXT("CurrentDangerPickerTitle", "위험도 선택 (현재 {0})"),
			FText::AsNumber(CurrentDangerLevel));
	}

	if (!PickerTitle.EqualTo(NewTitle))
	{
		PickerTitle = MoveTemp(NewTitle);
		UE_MVVM_BROADCAST_FIELD_VALUE_CHANGED(PickerTitle);
	}
}

bool UASDeveloperZoneEventViewModel::RefreshActionAvailability(bool bDangerAction)
{
	Refresh();
	return UpdateStatusText(bDangerAction);
}

void UASDeveloperZoneEventViewModel::SetActionMessage(const FText& Message)
{
	ActionMessage = Message;
	UpdateStatusText();
}

bool UASDeveloperZoneEventViewModel::UpdateStatusText(bool bDangerAction)
{
#if !UE_BUILD_SHIPPING
	FText Availability;
	if (!Player.IsValid())
	{
		Availability = LOCTEXT("PlayerUnavailable", "플레이어 정보를 찾을 수 없습니다.");
	}
	else if (bReadyPhase)
	{
		Availability = ASZoneEventDebug::GetReadyPhaseMessage();
	}
	else if (!bDangerAction && (!CurrentDefinition || CurrentDefinition->Events.IsEmpty()))
	{
		Availability = LOCTEXT("NoEvents", "현재 맵에 등록된 구역 이벤트가 없습니다.");
	}
	else if (!bMapRunning)
	{
		Availability = ASZoneEventDebug::GetMapNotRunningMessage();
	}
	else if (CurrentDangerLevel == INDEX_NONE)
	{
		Availability = ASZoneEventDebug::GetOutsideZoneMessage();
	}

	FText NewStatus = ActionMessage;
	if (!Availability.IsEmpty() && !Availability.EqualTo(ActionMessage))
	{
		NewStatus = ActionMessage.IsEmpty() ? Availability
			: FText::Format(LOCTEXT("AvailabilityAndResult", "{0}\n{1}"), Availability, ActionMessage);
	}
	if (!StatusText.EqualTo(NewStatus))
	{
		StatusText = MoveTemp(NewStatus);
		UE_MVVM_BROADCAST_FIELD_VALUE_CHANGED(StatusText);
	}
	return Availability.IsEmpty();
#else
	return false;
#endif
}

#undef LOCTEXT_NAMESPACE
