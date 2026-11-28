#include "MapSystem/UI/ASMapViewModel.h"

#include "Algo/Compare.h"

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
	return bExpandedMapOpen && ExpandedMapContentWidth > 0.0f ? ESlateVisibility::HitTestInvisible : ESlateVisibility::Collapsed;
}

void UASMapViewModel::SetExpandedMapContentWidth(float InWidth)
{
	if (FMath::Abs(ExpandedMapContentWidth - InWidth) >= 0.5f
		&& UE_MVVM_SET_PROPERTY_VALUE(ExpandedMapContentWidth, InWidth))
	{
		UE_MVVM_BROADCAST_FIELD_VALUE_CHANGED(GetMapSidePanelVisibility);
	}
}

void UASMapViewModel::SetToggleMapKeyText(const FText& InText)
{
	if (!ToggleMapKeyText.EqualTo(InText))
	{
		ToggleMapKeyText = InText;
		UE_MVVM_BROADCAST_FIELD_VALUE_CHANGED(ToggleMapKeyText);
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

void UASMapViewModel::SetNightWave(bool bActive, int32 Spawned, int32 Killed)
{
	const bool bSpawnedChanged = UE_MVVM_SET_PROPERTY_VALUE(NightWaveSpawned, Spawned);
	const bool bKilledChanged = UE_MVVM_SET_PROPERTY_VALUE(NightWaveKilled, Killed);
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
