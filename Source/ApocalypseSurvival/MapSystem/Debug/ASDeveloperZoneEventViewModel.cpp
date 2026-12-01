#include "MapSystem/Debug/ASDeveloperZoneEventViewModel.h"

#include "Core/Framework/ASPlayerController.h"
#include "MapSystem/Debug/ASZoneEventDebug.h"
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
	const AASPlayerController* Controller = Player.Get();
	const UASMapStateComponent* State = UASMapFunctionLibrary::GetMapStateComponent(Controller);
	const FASMapStateSnapshot* Snapshot = State ? &State->GetSnapshot() : nullptr;
	const bool bNewMapRunning = Snapshot && Snapshot->bMapReady && Snapshot->bMapRunning;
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
		Entries.Reset();
		if (EffectDefinition)
		{
			Entries.Reserve(EffectDefinition->Events.Num());
			for (const FASZoneEventSettings& Event : EffectDefinition->Events)
			{
				FASDeveloperZoneEventEntry& Entry = Entries.AddDefaulted_GetRef();
				Entry.EventId = Event.EventId;
				Entry.Label = Event.DisplayName.IsEmpty() ? FText::FromName(Event.EventId) : Event.DisplayName;
			}
		}
		UE_MVVM_BROADCAST_FIELD_VALUE_CHANGED(Entries);
	}

	const bool bNewInZone = RunningMap && Controller
		&& RunningMap->FindZone(ASZoneEventDebug::FindPawnZoneId(Controller->GetPawn()));
	if (bMapChanged || bDefinitionChanged || bMapRunning != bNewMapRunning || bInZone != bNewInZone)
	{
		bMapRunning = bNewMapRunning;
		bInZone = bNewInZone;
		UpdateStatusText();
	}
#endif
}

void UASDeveloperZoneEventViewModel::OpenEventPicker()
{
	Refresh();
	UpdateStatusText();
	UE_MVVM_SET_PROPERTY_VALUE(bEventPickerOpen, true);
}

bool UASDeveloperZoneEventViewModel::CloseEventPicker()
{
	return UE_MVVM_SET_PROPERTY_VALUE(bEventPickerOpen, false);
}

void UASDeveloperZoneEventViewModel::StartEvent(FName EventId)
{
	if (!CloseEventPicker()) return;

	if (AASPlayerController* Controller = Player.Get())
	{
		Controller->ServerDebugStartZoneEvent(EventId, NAME_None);
	}
	else
	{
		SetActionMessage(LOCTEXT("PlayerUnavailable", "플레이어 정보를 찾을 수 없습니다."));
	}
}

void UASDeveloperZoneEventViewModel::StopEvents()
{
	if (AASPlayerController* Controller = Player.Get())
	{
		Controller->ServerDebugStopZoneEvents();
	}
	else
	{
		SetActionMessage(LOCTEXT("PlayerUnavailable", "플레이어 정보를 찾을 수 없습니다."));
	}
}

void UASDeveloperZoneEventViewModel::SetActionMessage(const FText& Message)
{
	ActionMessage = Message;
	UpdateStatusText();
}

void UASDeveloperZoneEventViewModel::UpdateStatusText()
{
#if !UE_BUILD_SHIPPING
	FText Availability;
	if (Entries.IsEmpty())
	{
		Availability = LOCTEXT("NoEvents", "현재 맵에 등록된 구역 이벤트가 없습니다.");
	}
	else if (!bMapRunning)
	{
		Availability = LOCTEXT("MapNotRunning", "매치가 진행 중일 때 구역 이벤트를 시작할 수 있습니다.");
	}
	else if (!bInZone)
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
#endif
}

#undef LOCTEXT_NAMESPACE
