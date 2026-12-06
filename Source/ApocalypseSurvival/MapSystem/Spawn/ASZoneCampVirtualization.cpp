#include "MapSystem/Spawn/ASZoneSpawnSubsystem.h"

#include "Algo/AnyOf.h"
#include "Characters/Enemy/ASMonsterCharacter.h"
#include "CoreGlobals.h"
#include "Engine/World.h"
#include "MapSystem/Spawn/ASSpawnDefinition.h"
#include "MapSystem/Vision/ASFogOfWarManager.h"
#include "MapSystem/Vision/ASVisionAttributeSet.h"
#include "MapSystem/Vision/ASVisionDefinition.h"
#include "MapSystem/Vision/ASVisionWorldSubsystem.h"
#include "MapSystem/Zone/ASMapDefinition.h"
#include "MapSystem/Zone/ASMapZone.h"
#include "Mass/Monster/Data/ASMassMonsterFragments.h"
#include "Mass/Monster/Subsystems/ASMassMonsterSubsystem.h"
#include "MassCommonFragments.h"
#include "MassEntitySubsystem.h"

namespace
{
	// 캠프 관찰자 확인 주기(초).
	constexpr double ObserverCheckInterval = 0.25;
}

double UASZoneSpawnSubsystem::GetCampMaterializeRadius() const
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
	const float MaxVision = FMath::Max(Vision.DayVisionRadius, Vision.NightVisionRadius) * UASVisionAttributeSet::MaxVisionRadiusMultiplier;
	return FMath::Max(SpawnDefinition->NightCircleRadius, MaxVision);
}

double UASZoneSpawnSubsystem::GetCampCandidateDistanceSquared(const FCamp& Camp, TConstArrayView<FVector> Players)
{
	const FVector Location = Camp.Anchor.GetLocation();
	double Nearest = TNumericLimits<double>::Max();
	for (const FVector& Player : Players)
	{
		Nearest = FMath::Min(Nearest, FVector::DistSquared2D(Location, Player));
	}
	return Nearest;
}

void UASZoneSpawnSubsystem::UpdateCampPresence()
{
	if (!bRunning || !SpawnDefinition || (!IsDay() && !IsNight()))
	{
		return;
	}
	const double Now = GetWorld()->GetTimeSeconds();
	if (Now >= NextCampObserverCheckAt)
	{
		NextCampObserverCheckAt = Now + ObserverCheckInterval;
		const TArray<FVector> Players = GetLivingPlayerLocations();
		const double MaterializeRadius = GetCampMaterializeRadius();
		const double MaterializeRadiusSquared = FMath::Square(MaterializeRadius);
		const float VirtualizeDelay = FMath::Max(0.0f, SpawnDefinition->VirtualizeDelay);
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
				const double Nearest = GetCampCandidateDistanceSquared(Camp, Players);
				if (Nearest <= MaterializeRadiusSquared)
				{
					PendingCampMaterializations.Add({CampIndex, Nearest});
				}
				continue;
			}
			const bool bObserved = Algo::AnyOf(Players, [&Camp, MaterializeRadiusSquared](const FVector& Player)
			{
				return FVector::DistSquared2D(Camp.Anchor.GetLocation(), Player) <= MaterializeRadiusSquared;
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
			if (Now - Camp.UnobservedSince >= VirtualizeDelay)
			{
				VirtualizeCamp(Camp);
			}
		}
		PendingCampMaterializations.Sort([](const FCampSpawnCandidate& A, const FCampSpawnCandidate& B)
		{
			return A.DistanceSquared < B.DistanceSquared
				|| (A.DistanceSquared == B.DistanceSquared && A.CampIndex < B.CampIndex);
		});
	}
	if (LastCampMaterializationFrame == GFrameCounter || PendingCampMaterializations.IsEmpty())
	{
		return;
	}

	const FCampSpawnCandidate Candidate = PendingCampMaterializations[0];
	PendingCampMaterializations.RemoveAt(0, 1, EAllowShrinking::No);
	LastCampMaterializationFrame = GFrameCounter;
	FCamp& Camp = Camps[Candidate.CampIndex];
	const AASMapZone* Zone = Camp.Zone.Get();
	if (Camp.State != ECampState::Ready || Camp.Presence != ECampPresence::Virtual || !Zone)
	{
		return;
	}
	MaterializeCamp(Camp, *Zone, Now);
	// 즉시 기상 여부는 이번 관찰자 확인에서 저장한 거리로 판단한다.
	if (Camp.State == ECampState::Ready && Camp.Presence == ECampPresence::Materialized
		&& IsNight() && IsCampWakeWindowOpen(Now)
		&& Candidate.DistanceSquared <= FMath::Square(SpawnDefinition->NightCircleRadius))
	{
		WakeCamp(Camp);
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
