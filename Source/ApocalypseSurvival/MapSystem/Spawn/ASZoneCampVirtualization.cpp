#include "MapSystem/Spawn/ASZoneSpawnSubsystem.h"

#include "Algo/AnyOf.h"
#include "Characters/Enemy/ASMonsterCharacter.h"
#include "CoreGlobals.h"
#include "Engine/World.h"
#include "GameFramework/Pawn.h"
#include "MapSystem/Shared/ASMapAbilityUtils.h"
#include "MapSystem/Spawn/ASCampVirtualizationSettings.h"
#include "MapSystem/Spawn/ASSpawnDefinition.h"
#include "MapSystem/Vision/ASFogOfWarManager.h"
#include "MapSystem/Vision/ASVisionAttributeSet.h"
#include "MapSystem/Vision/ASVisionDefinition.h"
#include "MapSystem/Vision/ASVisionSourceComponent.h"
#include "MapSystem/Vision/ASVisionWorldSubsystem.h"
#include "MapSystem/Zone/ASMapDefinition.h"
#include "MapSystem/Zone/ASMapZone.h"
#include "Mass/Monster/Data/ASMassMonsterFragments.h"
#include "Mass/Monster/Subsystems/ASMassMonsterSubsystem.h"
#include "MassCommonFragments.h"
#include "MassEntitySubsystem.h"

double UASZoneSpawnSubsystem::GetCampMaterializeRadius(const UASVisionSourceComponent* Source) const
{
	const UASVisionWorldSubsystem* VisionWorld = UASVisionWorldSubsystem::Get(this);
	const AASFogOfWarManager* FogManager = VisionWorld ? VisionWorld->GetFogOfWarManager() : nullptr;
	const UASVisionDefinition* Definition = FogManager ? FogManager->GetVisionDefinition() : nullptr;
	if (!Definition && MapDefinition)
	{
		Definition = MapDefinition->VisionDefinition;
	}
	const FASVisionSettings DefaultVision;
	const FASVisionSettings& Vision = Definition ? Definition->Settings : DefaultVision;
	const float MaxVision = Source ? Source->GetMaxVisionRadius(Vision)
		: FMath::Max(Vision.DayVisionRadius, Vision.NightVisionRadius) * UASVisionAttributeSet::MaxVisionRadiusMultiplier;
	const UASCampVirtualizationSettings* Settings = GetDefault<UASCampVirtualizationSettings>();
	const double Radius = FMath::Max(Settings->MinimumMaterializeRadius, MaxVision + FMath::Max(0.0f, Settings->VisionMargin));
	const double WakeRadius = SpawnDefinition ? SpawnDefinition->NightCircleRadius : 0.0;
	return FMath::Max(Radius, WakeRadius + 1.0);
}

double UASZoneSpawnSubsystem::GetCampVirtualizeRadius(double MaterializeRadius) const
{
	return MaterializeRadius + FMath::Max(0.0f, GetDefault<UASCampVirtualizationSettings>()->VirtualizeRadiusPadding);
}

TArray<UASZoneSpawnSubsystem::FCampObserver> UASZoneSpawnSubsystem::GetCampObservers() const
{
	TArray<const APawn*> Pawns;
	ASMapAbilityUtils::GetLivingPlayerPawns(GetWorld(), Pawns);
	TArray<FCampObserver> Observers;
	Observers.Reserve(Pawns.Num());
	for (const APawn* Pawn : Pawns)
	{
		const double Radius = GetCampMaterializeRadius(Pawn->FindComponentByClass<UASVisionSourceComponent>());
		Observers.Add({Pawn->GetActorLocation(), Radius, GetCampVirtualizeRadius(Radius)});
	}
	return Observers;
}

double UASZoneSpawnSubsystem::GetCampCandidateDistanceSquared(const FCamp& Camp, TConstArrayView<FCampObserver> Observers)
{
	double Nearest = TNumericLimits<double>::Max();
	for (const FCampObserver& Observer : Observers)
	{
		const double Distance = FVector::DistSquared2D(Camp.Anchor.GetLocation(), Observer.Location);
		if (Distance <= FMath::Square(Observer.MaterializeRadius))
		{
			Nearest = FMath::Min(Nearest, Distance);
		}
	}
	return Nearest;
}

void UASZoneSpawnSubsystem::UpdateCampPresence()
{
	if (!bRunning || CampDayStartFrame == GFrameCounter || (!IsDay() && !IsNight()))
	{
		return;
	}
	const double Now = GetWorld()->GetTimeSeconds();
	const bool bCheckObservers = Now >= NextCampObserverCheckAt;
	if (!bCheckObservers && PendingCampMaterializations.IsEmpty())
	{
		return;
	}
	const TArray<FCampObserver> Observers = GetCampObservers();
	if (bCheckObservers)
	{
		const UASCampVirtualizationSettings* Settings = GetDefault<UASCampVirtualizationSettings>();
		NextCampObserverCheckAt = Now + FMath::Max(Settings->ObserverCheckInterval, UE_KINDA_SMALL_NUMBER);
		PendingCampMaterializations.Reset();
		for (int32 CampIndex = 0; CampIndex < Camps.Num(); ++CampIndex)
		{
			FCamp& Camp = Camps[CampIndex];
			if (Camp.State != ECampState::Ready || !Camp.Zone.IsValid())
			{
				continue;
			}
			if (Camp.Presence == ECampPresence::Virtual)
			{
				const double Nearest = GetCampCandidateDistanceSquared(Camp, Observers);
				if (Nearest < TNumericLimits<double>::Max())
				{
					PendingCampMaterializations.Add({CampIndex, Nearest});
				}
				continue;
			}
			const bool bObserved = Algo::AnyOf(Observers, [&Camp](const FCampObserver& Observer)
			{
				return FVector::DistSquared2D(Camp.Anchor.GetLocation(), Observer.Location)
					<= FMath::Square(Observer.VirtualizeRadius);
			});
			if (bObserved)
			{
				Camp.UnobservedSince = -1.0;
				continue;
			}
			if (Camp.UnobservedSince < 0.0)
			{
				Camp.UnobservedSince = Now;
			}
			if (Now - Camp.UnobservedSince >= FMath::Max(0.0f, Settings->VirtualizeDelay))
			{
				VirtualizeCamp(Camp);
			}
		}
	}
	if (LastCampMaterializationFrame == GFrameCounter)
	{
		return;
	}
	// 플레이어가 이동했으면 남은 후보의 거리와 유효성을 갱신한다.
	for (int32 Index = PendingCampMaterializations.Num() - 1; Index >= 0; --Index)
	{
		FCampSpawnCandidate& Candidate = PendingCampMaterializations[Index];
		const FCamp& Camp = Camps[Candidate.CampIndex];
		Candidate.DistanceSquared = GetCampCandidateDistanceSquared(Camp, Observers);
		if (Camp.State != ECampState::Ready || Camp.Presence != ECampPresence::Virtual || !Camp.Zone.IsValid()
			|| Candidate.DistanceSquared == TNumericLimits<double>::Max())
		{
			PendingCampMaterializations.RemoveAtSwap(Index, 1, EAllowShrinking::No);
		}
	}
	if (!PendingCampMaterializations.IsEmpty())
	{
		const FCampSpawnCandidate* Nearest = &PendingCampMaterializations[0];
		for (const FCampSpawnCandidate& Candidate : PendingCampMaterializations)
		{
			if (Candidate.DistanceSquared < Nearest->DistanceSquared
				|| (Candidate.DistanceSquared == Nearest->DistanceSquared && Candidate.CampIndex < Nearest->CampIndex))
			{
				Nearest = &Candidate;
			}
		}
		FCamp& Camp = Camps[Nearest->CampIndex];
		PendingCampMaterializations.RemoveAtSwap(Nearest - PendingCampMaterializations.GetData(), 1, EAllowShrinking::No);
		LastCampMaterializationFrame = GFrameCounter;
		MaterializeCamp(Camp, *Camp.Zone.Get(), Now);
	}
}

void UASZoneSpawnSubsystem::MaterializeCamp(FCamp& Camp, const AASMapZone& Zone, double Now)
{
	check(Camp.Rows.IsValidIndex(Camp.SelectedRowIndex));
	const FASZoneCampRow& Row = Camp.Rows[Camp.SelectedRowIndex];
	Camp.Pack = SpawnUnits(Row.Units, Camp.Anchor, Zone.GetSpawnSettings(), EPackRole::Camp);
	if (Camp.Pack.Members.IsEmpty())
	{
		Camp.State = ECampState::RespawnPending;
		Camp.SelectedRowIndex = INDEX_NONE;
		Camp.SpawnAt = Now + FMath::Max(Camp.RespawnSeconds, 1.0f);
		bCampMarkersDirty = true;
		return;
	}
	Camp.Presence = ECampPresence::Materialized;
	Camp.UnobservedSince = -1.0;
}

bool UASZoneSpawnSubsystem::CanVirtualizeCamp(const FCamp& Camp) const
{
	if (Camp.State != ECampState::Ready || Camp.Pack.Members.IsEmpty())
	{
		return false;
	}
	const UMassEntitySubsystem* Mass = GetWorld()->GetSubsystem<UMassEntitySubsystem>();
	for (const FPackMember& Member : Camp.Pack.Members)
	{
		if (Member.bDeathHandled || !IsMemberAlive(Member))
		{
			return false;
		}
		if (const AASMonsterCharacter* Monster = Member.Actor.Get())
		{
			if (Monster->HasCampInteraction() || Monster->IsOutsideSpawnLeash())
			{
				return false;
			}
			continue;
		}
		const FMassEntityManager& Manager = Mass->GetEntityManager();
		const auto* Health = Manager.GetFragmentDataPtr<FASMassMonsterHealthFragment>(Member.Entity);
		const auto* Target = Manager.GetFragmentDataPtr<FASMassMonsterTargetFragment>(Member.Entity);
		const auto* Home = Manager.GetFragmentDataPtr<FASMassMonsterHomeFragment>(Member.Entity);
		const auto* Transform = Manager.GetFragmentDataPtr<FTransformFragment>(Member.Entity);
		if (!Health || !Target || !Home || !Transform || Health->bHasTakenDamage || Health->bDeathTimerStarted
			|| Target->bHasAcquiredTarget
			|| FVector::DistSquared2D(Transform->GetTransform().GetLocation(), Home->HomeLocation) > FMath::Square(Home->LeashRadius))
		{
			return false;
		}
	}
	return true;
}

bool UASZoneSpawnSubsystem::VirtualizeCamp(FCamp& Camp)
{
	if (!CanVirtualizeCamp(Camp))
	{
		return false;
	}
	TArray<FMassEntityHandle> Handles;
	for (const FPackMember& Member : Camp.Pack.Members)
	{
		if (Member.Entity.IsSet())
		{
			Handles.Add(Member.Entity);
		}
	}
	if (!Handles.IsEmpty())
	{
		UASMassMonsterSubsystem* Mass = GetWorld()->GetSubsystem<UASMassMonsterSubsystem>();
		if (!Mass || Mass->DestroyMonsters(Handles) != Handles.Num())
		{
			return false;
		}
	}
	// 먼저 팩을 분리해 거리로 제거한 개체가 전멸이나 밤 처치로 집계되지 않게 한다.
	TArray<FPackMember> Members = MoveTemp(Camp.Pack.Members);
	Camp.Presence = ECampPresence::Virtual;
	Camp.UnobservedSince = -1.0;
	for (const FPackMember& Member : Members)
	{
		if (AASMonsterCharacter* Monster = Member.Actor.Get())
		{
			Monster->Destroy();
		}
	}
	return true;
}
