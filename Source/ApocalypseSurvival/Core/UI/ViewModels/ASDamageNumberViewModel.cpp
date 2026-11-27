#include "Core/UI/ViewModels/ASDamageNumberViewModel.h"

#include "Engine/World.h"
#include "Internationalization/Text.h"
#include "MapSystem/Vision/ASFogOfWarManager.h"
#include "MapSystem/Vision/ASVisionWorldSubsystem.h"

namespace
{
	bool CanShowInLocalVision(const AASFogOfWarManager* Fog, const FASDamageNumberEntry& Entry)
	{
		if (!Entry.bMassTarget || !Fog || !Fog->GetVisionDefinition() || Fog->IsDebugMapRevealed())
		{
			return true;
		}
		return Fog->HasLocalVisionMask() && Fog->IsLocationVisibleLocally(Entry.WorldPosition)
			&& (Entry.bMassCombatRevealed || !Fog->IsLocationConcealedByBushLocally(Entry.WorldPosition));
	}
}

void UASDamageNumberViewModel::SetMode(const EASDamageNumberMode NewMode)
{
	Mode = NewMode;
	if (Numbers.RemoveAll([NewMode](const FASDamageNumberPresentation& Number)
	{
		return !ShouldShowDamageNumber(NewMode, Number.bOwnDamage);
	}) > 0)
	{
		UE_MVVM_BROADCAST_FIELD_VALUE_CHANGED(Numbers);
	}
}

void UASDamageNumberViewModel::AddNumbers(UWorld& World, const TArray<FASDamageNumberEntry>& Batch,
	const int32 Capacity, const float Duration)
{
	if (Mode == EASDamageNumberMode::Off)
	{
		return;
	}
	const UASVisionWorldSubsystem* Vision = World.GetSubsystem<UASVisionWorldSubsystem>();
	const AASFogOfWarManager* Fog = Vision ? Vision->GetFogOfWarManager() : nullptr;
	const double Now = World.GetRealTimeSeconds();
	bool bChanged = false;
	FNumberFormattingOptions Format;
	Format.SetMaximumFractionalDigits(1);
	for (const FASDamageNumberEntry& Entry : Batch)
	{
		if (!ShouldShowDamageNumber(Mode, Entry.bOwnDamage) || !FMath::IsFinite(Entry.Damage)
			|| Entry.Damage <= 0.0f || Entry.WorldPosition.ContainsNaN() || !FMath::IsFinite(Entry.Height)
			|| !CanShowInLocalVision(Fog, Entry))
		{
			continue;
		}
		if (Numbers.Num() >= Capacity)
		{
			const int32 OtherIndex = Numbers.IndexOfByPredicate([](const FASDamageNumberPresentation& Number)
			{
				return !Number.bOwnDamage;
			});
			if (OtherIndex == INDEX_NONE && !Entry.bOwnDamage)
			{
				continue;
			}
			Numbers.RemoveAt(OtherIndex == INDEX_NONE ? 0 : OtherIndex);
		}
		FASDamageNumberPresentation& Number = Numbers.AddDefaulted_GetRef();
		Number.Id = ++NextId;
		Number.Text = FText::AsNumber(Entry.Damage, &Format);
		Number.WorldAnchor = FVector(Entry.WorldPosition) + FVector(0.0, 0.0, Entry.Height);
		Number.bOwnDamage = Entry.bOwnDamage;
		Number.EndTime = Now + Duration;
		bChanged = true;
	}
	if (bChanged)
	{
		UE_MVVM_BROADCAST_FIELD_VALUE_CHANGED(Numbers);
	}
}

void UASDamageNumberViewModel::ExpireNumbers(const double Now)
{
	if (Numbers.RemoveAll([Now](const FASDamageNumberPresentation& Number) { return Number.EndTime <= Now; }) > 0)
	{
		UE_MVVM_BROADCAST_FIELD_VALUE_CHANGED(Numbers);
	}
}
