#include "MapSystem/UI/ASMapViewModel.h"

#include "Algo/Compare.h"
#include "Engine/Texture2D.h"
#include "MapSystem/Zone/ASMapDefinition.h"
#include "MapSystem/Zone/ASMapStateComponent.h"
#include "MapSystem/Zone/Effects/ASZoneEffectDefinition.h"

const FName UASMapViewModel::GlobalName(TEXT("Map"));

void UASMapViewModel::SetExpandedMapOpen(bool bOpen)
{
	if (UE_MVVM_SET_PROPERTY_VALUE(bExpandedMapOpen, bOpen))
	{
		UE_MVVM_BROADCAST_FIELD_VALUE_CHANGED(GetExpandedMapVisibility);
		UE_MVVM_BROADCAST_FIELD_VALUE_CHANGED(GetMapSidePanelVisibility);
	}
}

ESlateVisibility UASMapViewModel::GetExpandedMapVisibility() const
{
	return bExpandedMapOpen ? ESlateVisibility::Visible : ESlateVisibility::Collapsed;
}

ESlateVisibility UASMapViewModel::GetMapSidePanelVisibility() const
{
	return bExpandedMapOpen && ExpandedMapContentWidth > 0.0f && ExpandedMapContentHeight > 0.0f
		? ESlateVisibility::HitTestInvisible : ESlateVisibility::Collapsed;
}

void UASMapViewModel::SetExpandedMapContentSize(const FVector2D& InSize)
{
	const ESlateVisibility PreviousVisibility = GetMapSidePanelVisibility();
	const float Width = static_cast<float>(InSize.X);
	const float Height = static_cast<float>(InSize.Y);
	const bool bWidthChanged = ExpandedMapContentWidth != Width;
	const bool bHeightChanged = ExpandedMapContentHeight != Height;
	ExpandedMapContentWidth = Width;
	ExpandedMapContentHeight = Height;

	if (bWidthChanged)
	{
		UE_MVVM_BROADCAST_FIELD_VALUE_CHANGED(ExpandedMapContentWidth);
	}
	if (bHeightChanged)
	{
		UE_MVVM_BROADCAST_FIELD_VALUE_CHANGED(ExpandedMapContentHeight);
	}
	if (GetMapSidePanelVisibility() != PreviousVisibility)
	{
		UE_MVVM_BROADCAST_FIELD_VALUE_CHANGED(GetMapSidePanelVisibility);
	}
}

void UASMapViewModel::SetToggleMapKey(const FKey& InKey)
{
	const bool bKeyChanged = ToggleMapKey != InKey;
	ToggleMapKey = InKey;
	const FText KeyText = InKey.IsValid() ? InKey.GetDisplayName()
		: NSLOCTEXT("ASMapViewModelSubsystem", "UnboundToggleMapKey", "미지정");
	if (!ToggleMapKeyText.EqualTo(KeyText))
	{
		ToggleMapKeyText = KeyText;
		UE_MVVM_BROADCAST_FIELD_VALUE_CHANGED(ToggleMapKeyText);
	}
	if (bKeyChanged)
	{
		UE_MVVM_BROADCAST_FIELD_VALUE_CHANGED(ToggleMapKey);
	}
}

void UASMapViewModel::SetLocalJammed(bool bJammed)
{
	UE_MVVM_SET_PROPERTY_VALUE(bLocalJammed, bJammed);
}

void UASMapViewModel::SetLocalJamWarning(bool bWarning)
{
	UE_MVVM_SET_PROPERTY_VALUE(bLocalJamWarning, bWarning);
}

void UASMapViewModel::SetNightWave(bool bActive, int32 Spawned, int32 Killed, int32 Camp)
{
	const bool bSpawnedChanged = UE_MVVM_SET_PROPERTY_VALUE(NightWaveSpawned, Spawned);
	const bool bKilledChanged = UE_MVVM_SET_PROPERTY_VALUE(NightWaveKilled, Killed);
	UE_MVVM_SET_PROPERTY_VALUE(NightWaveCamp, Camp);
	if (bSpawnedChanged || bKilledChanged)
	{
		UE_MVVM_BROADCAST_FIELD_VALUE_CHANGED(GetNightWaveRemaining);
	}
	if (UE_MVVM_SET_PROPERTY_VALUE(bNightWaveActive, bActive))
	{
		UE_MVVM_BROADCAST_FIELD_VALUE_CHANGED(GetNightWaveVisibility);
	}
}

ESlateVisibility UASMapViewModel::GetNightWaveVisibility() const
{
	return bNightWaveActive ? ESlateVisibility::HitTestInvisible : ESlateVisibility::Collapsed;
}

int32 UASMapViewModel::GetNightWaveRemaining() const
{
	return FMath::Max(0, NightWaveSpawned - NightWaveKilled);
}

void UASMapViewModel::SetMapStatus(int32 TeamRevives, int32 DiscoveredCamps, int32 RespawningCamps, int32 KnownChests)
{
	UE_MVVM_SET_PROPERTY_VALUE(TeamRevivesRemaining, TeamRevives);
	UE_MVVM_SET_PROPERTY_VALUE(DiscoveredCampCount, DiscoveredCamps);
	UE_MVVM_SET_PROPERTY_VALUE(RespawningCampCount, RespawningCamps);
	UE_MVVM_SET_PROPERTY_VALUE(KnownChestCount, KnownChests);
}

void UASMapViewModel::SetLootChestMarkers(TArray<FASLootChestMapMarker> InMarkers)
{
	UE_MVVM_SET_PROPERTY_VALUE(LootChestMarkers, MoveTemp(InMarkers));
}

TArray<FASZoneEventMapEntry> UASMapViewModel::BuildZoneEventMapEntries(const UASMapStateComponent& MapState, double ServerTime)
{
	TArray<FASZoneEventMapEntry> Entries;
	const UASMapDefinition* Definition = MapState.GetMapDefinition();
	const UASZoneEffectDefinition* Effects = Definition ? Definition->ZoneEffectDefinition.Get() : nullptr;
	if (!Effects)
	{
		return Entries;
	}

	TArray<FASZoneEventStatus> Statuses;
	for (const FASZoneRuntimeState& Zone : MapState.GetSnapshot().Zones)
	{
		MapState.GetZoneEventStates(Zone.ZoneId, ServerTime, Statuses);
		for (const FASZoneEventStatus& Status : Statuses)
		{
			const FASZoneEventSettings* Event = Effects->FindEvent(Status.EventId);
			if (Event)
			{
				FASZoneEventMapEntry& Entry = Entries.AddDefaulted_GetRef();
				Entry.ZoneId = Zone.ZoneId;
				Entry.EventId = Status.EventId;
				Entry.bActive = Status.bActive;
				// 디버그 명령은 지속 시간을 바꿀 수 있으므로 설정값이 아니라 실제 시작·종료 시각으로 비율을 구한다.
				const double Duration = ServerTime + Status.SecondsLeft - Status.StartServerTime;
				if (Status.bActive && Duration > 0.0)
				{
					Entry.RemainingRatio = static_cast<float>(FMath::Clamp(Status.SecondsLeft / Duration, 0.0, 1.0));
				}
			}
		}
	}
	return Entries;
}

TArray<FASZoneEventLegendEntry> UASMapViewModel::BuildZoneEventLegend(const UASZoneEffectDefinition* Effects)
{
	TArray<FASZoneEventLegendEntry> Entries;
	if (!Effects)
	{
		return Entries;
	}

	for (const FASZoneEventSettings& Event : Effects->Events)
	{
		if (!Event.ZoneIds.IsEmpty() && Event.MapPatternColor.A > 0.0f)
		{
			FASZoneEventLegendEntry& Entry = Entries.AddDefaulted_GetRef();
			Entry.EventId = Event.EventId;
			Entry.Name = Event.DisplayName;
			Entry.PatternTexture = Event.MapPatternTexture;
			Entry.PatternColor = Event.MapPatternColor;
			Entry.PatternScroll = Event.MapPatternScroll;
		}
	}
	return Entries;
}

void UASMapViewModel::SetZoneEventLegend(TArray<FASZoneEventLegendEntry> InEntries)
{
	if (!Algo::Compare(ZoneEventLegend, InEntries, [](const FASZoneEventLegendEntry& A, const FASZoneEventLegendEntry& B)
		{
			return A.EventId == B.EventId && A.Name.EqualTo(B.Name)
				&& A.PatternTexture == B.PatternTexture && A.PatternColor == B.PatternColor && A.PatternScroll == B.PatternScroll;
		}))
	{
		ZoneEventLegend = MoveTemp(InEntries);
		UE_MVVM_BROADCAST_FIELD_VALUE_CHANGED(ZoneEventLegend);
	}
}

void UASMapViewModel::SetZoneEventMapEntries(TArray<FASZoneEventMapEntry> InEntries)
{
	if (!Algo::Compare(ZoneEventMapEntries, InEntries, [](const FASZoneEventMapEntry& A, const FASZoneEventMapEntry& B)
		{
			return A.ZoneId == B.ZoneId && A.EventId == B.EventId && A.bActive == B.bActive && A.RemainingRatio == B.RemainingRatio;
		}))
	{
		ZoneEventMapEntries = MoveTemp(InEntries);
		UE_MVVM_BROADCAST_FIELD_VALUE_CHANGED(ZoneEventMapEntries);
	}
}

void UASMapViewModel::SetZoneEvents(const FText& InTitle, TArray<FASZoneEventPanelEntry> InEvents)
{
	const bool bVisibilityChanged = ZoneEventTitle.IsEmpty() != InTitle.IsEmpty();
	const bool bTitleChanged = !ZoneEventTitle.EqualTo(InTitle);
	const bool bEventsChanged = !Algo::Compare(ZoneEvents, InEvents,
		[](const FASZoneEventPanelEntry& A, const FASZoneEventPanelEntry& B)
		{
			return A.State == B.State && A.Name.EqualTo(B.Name) && A.Status.EqualTo(B.Status);
		});

	if (bTitleChanged)
	{
		ZoneEventTitle = InTitle;
	}
	if (bEventsChanged)
	{
		ZoneEvents = MoveTemp(InEvents);
	}

	if (bTitleChanged)
	{
		UE_MVVM_BROADCAST_FIELD_VALUE_CHANGED(ZoneEventTitle);
	}
	if (bEventsChanged)
	{
		UE_MVVM_BROADCAST_FIELD_VALUE_CHANGED(ZoneEvents);
	}
	if (bVisibilityChanged)
	{
		UE_MVVM_BROADCAST_FIELD_VALUE_CHANGED(GetZoneEventSectionVisibility);
	}
}

ESlateVisibility UASMapViewModel::GetZoneEventSectionVisibility() const
{
	return ZoneEventTitle.IsEmpty() ? ESlateVisibility::Collapsed : ESlateVisibility::HitTestInvisible;
}
