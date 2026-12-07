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
	if (RemoveNumbers([NewMode](const FASDamageNumberPresentation& Number)
	{
		return !ShouldShowDamageNumber(NewMode, Number.bOwnDamage, Number.bEnvironmental);
	}))
	{
		UE_MVVM_BROADCAST_FIELD_VALUE_CHANGED(Numbers);
	}
}

void UASDamageNumberViewModel::AddNumbers(UWorld& World, const TArray<FASDamageNumberEntry>& Batch,
	const float Duration)
{
	if (Mode == EASDamageNumberMode::Off)
	{
		return;
	}
	const UASVisionWorldSubsystem* Vision = World.GetSubsystem<UASVisionWorldSubsystem>();
	const AASFogOfWarManager* Fog = Vision ? Vision->GetFogOfWarManager() : nullptr;
	const double Now = World.GetRealTimeSeconds();
	const double EndTime = Now + Duration;
	bool bChanged = RemoveExpiredNumbers(Now);
	for (const FASDamageNumberEntry& Entry : Batch)
	{
		if (!ShouldShowDamageNumber(Mode, Entry.bOwnDamage, Entry.bEnvironmental) || !FMath::IsFinite(Entry.Damage)
			|| Entry.Damage <= 0.0f || Entry.WorldPosition.ContainsNaN() || !FMath::IsFinite(Entry.Height)
			|| !CanShowInLocalVision(Fog, Entry))
		{
			continue;
		}
		FASDamageNumberPresentation& Number = Numbers.AddDefaulted_GetRef();
		Number.Id = ++NextId;
		Number.Text = FText::AsNumber(RoundDamageForDisplay(Entry.Damage));
		Number.WorldAnchor = FVector(Entry.WorldPosition) + FVector(0.0, 0.0, Entry.Height);
		Number.bOwnDamage = Entry.bOwnDamage;
		Number.bEnvironmental = Entry.bEnvironmental;
		Number.TargetId = Entry.TargetId;
		Number.bMassTarget = Entry.bMassTarget;
		Number.EndTime = EndTime;

		FTargetStack& Stack = TargetStacks.FindOrAdd(TPair<uint64, bool>{Number.TargetId, Number.bMassTarget});
		if (Stack.VacantRows.IsEmpty())
		{
			Number.StackRow = Stack.NextRow++;
		}
		else
		{
			Stack.VacantRows.HeapPop(Number.StackRow, EAllowShrinking::No);
		}
		NextExpirationTime = FMath::Min(NextExpirationTime, EndTime);
		bChanged = true;
	}
	if (bChanged)
	{
		UE_MVVM_BROADCAST_FIELD_VALUE_CHANGED(Numbers);
	}
}

void UASDamageNumberViewModel::ExpireNumbers(const double Now)
{
	if (RemoveExpiredNumbers(Now))
	{
		UE_MVVM_BROADCAST_FIELD_VALUE_CHANGED(Numbers);
	}
}

bool UASDamageNumberViewModel::RemoveNumbers(TFunctionRef<bool(const FASDamageNumberPresentation&)> ShouldRemove)
{
	NextExpirationTime = TNumericLimits<double>::Max();
	return Numbers.RemoveAll([this, ShouldRemove](const FASDamageNumberPresentation& Number)
	{
		if (!ShouldRemove(Number))
		{
			NextExpirationTime = FMath::Min(NextExpirationTime, Number.EndTime);
			return false;
		}

		const TPair<uint64, bool> TargetKey{Number.TargetId, Number.bMassTarget};
		FTargetStack& Stack = TargetStacks.FindChecked(TargetKey);
		if (Stack.VacantRows.Num() + 1 == Stack.NextRow)
		{
			TargetStacks.Remove(TargetKey);
		}
		else
		{
			Stack.VacantRows.HeapPush(Number.StackRow);
		}
		return true;
	}) > 0;
}

bool UASDamageNumberViewModel::RemoveExpiredNumbers(const double Now)
{
	return Now >= NextExpirationTime && RemoveNumbers([Now](const FASDamageNumberPresentation& Number)
	{
		return Number.EndTime <= Now;
	});
}
