#include "Mass/Monster/Processors/ASMassMonsterVisualizationProcessors.h"

#include "Mass/Monster/Processors/ASMassMonsterClientInterpolationProcessor.h"
#include "Engine/World.h"
#include "GameFramework/PlayerController.h"
#include "MapSystem/Vision/ASFogOfWarManager.h"
#include "MapSystem/Vision/ASVisionDefinition.h"
#include "MapSystem/Vision/ASVisionWorldSubsystem.h"
#include "MassCommonFragments.h"
#include "MassCommonTypes.h"
#include "MassLODFragments.h"
#include "MassNavigationProcessors.h"
#include "MassRepresentationFragments.h"
#include "MassRepresentationSubsystem.h"
#include "Mass/Monster/Data/ASMassMonsterFragments.h"
#include "Mass/Monster/Data/ASMassMonsterTags.h"
#include "Mass/Monster/Replication/ASMassMonsterClientInterpolationFragment.h"
#include "Mass/Monster/Subsystems/ASMassMonsterFogMaterialSubsystem.h"
#include "Mass/Monster/Subsystems/ASMassMonsterPresentationSettingsSubsystem.h"
#include "MassExecutionContext.h"
#include "ProfilingDebugging/CpuProfilerTrace.h"
#include "ProfilingDebugging/CsvProfiler.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(ASMassMonsterVisualizationProcessors)

namespace
{
	bool HasLocalPlayer(const UWorld* World)
	{
		if (!World)
		{
			return false;
		}

		for (FConstPlayerControllerIterator It = World->GetPlayerControllerIterator(); It; ++It)
		{
			if (const APlayerController* Controller = It->Get(); Controller && Controller->IsLocalController())
			{
				return true;
			}
		}
		return false;
	}
}

UASMassMonsterLODCollectorProcessor::UASMassMonsterLODCollectorProcessor()
{
	bAutoRegisterWithProcessingPhases = true;
	ExecutionFlags = static_cast<int32>(EProcessorExecutionFlags::AllNetModes);
}

void UASMassMonsterLODCollectorProcessor::ConfigureQueries(
	const TSharedRef<FMassEntityManager>& EntityManager)
{
	Super::ConfigureQueries(EntityManager);

	EntityQuery_VisibleRangeAndOnLOD.AddTagRequirement<FASMassMonsterTag>(EMassFragmentPresence::All);
	EntityQuery_VisibleRangeOnly.AddTagRequirement<FASMassMonsterTag>(EMassFragmentPresence::All);
	EntityQuery_OnLODOnly.AddTagRequirement<FASMassMonsterTag>(EMassFragmentPresence::All);
	EntityQuery_NotVisibleRangeAndOffLOD.AddTagRequirement<FASMassMonsterTag>(EMassFragmentPresence::All);
}

void UASMassMonsterLODCollectorProcessor::Execute(
	FMassEntityManager& EntityManager,
	FMassExecutionContext& Context)
{
	TRACE_CPUPROFILER_EVENT_SCOPE(ASMassMonsterLODCollectorProcessor);
	CSV_SCOPED_TIMING_STAT_GLOBAL(ASMassMonsterLODCollectorProcessor);
	Super::Execute(EntityManager, Context);
}

UASMassMonsterVisualizationLODProcessor::UASMassMonsterVisualizationLODProcessor()
	: CombatDistanceQuery(*this)
{
	bAutoRegisterWithProcessingPhases = true;
	ExecutionFlags = static_cast<int32>(EProcessorExecutionFlags::AllNetModes);
}

void UASMassMonsterVisualizationLODProcessor::ConfigureQueries(
	const TSharedRef<FMassEntityManager>& EntityManager)
{
	Super::ConfigureQueries(EntityManager);

	CloseEntityQuery.AddTagRequirement<FASMassMonsterTag>(EMassFragmentPresence::All);
	CloseEntityAdjustDistanceQuery.AddTagRequirement<FASMassMonsterTag>(EMassFragmentPresence::All);
	FarEntityQuery.AddTagRequirement<FASMassMonsterTag>(EMassFragmentPresence::All);
	DebugEntityQuery.AddTagRequirement<FASMassMonsterTag>(EMassFragmentPresence::All);
	FilterTag = FASMassMonsterTag::StaticStruct();

	CombatDistanceQuery.AddRequirement<FTransformFragment>(EMassFragmentAccess::ReadOnly);
	CombatDistanceQuery.AddRequirement<FMassViewerInfoFragment>(EMassFragmentAccess::ReadWrite);
	CombatDistanceQuery.AddRequirement<FASMassMonsterTargetFragment>(EMassFragmentAccess::ReadOnly);
	CombatDistanceQuery.AddRequirement<FASMassMonsterCombatFragment>(EMassFragmentAccess::ReadOnly);
	CombatDistanceQuery.AddTagRequirement<FASMassMonsterTag>(EMassFragmentPresence::All);
	CombatDistanceQuery.AddTagRequirement<FMassVisualizationLODProcessorTag>(EMassFragmentPresence::All);
}

void UASMassMonsterVisualizationLODProcessor::Execute(
	FMassEntityManager& EntityManager,
	FMassExecutionContext& Context)
{
	TRACE_CPUPROFILER_EVENT_SCOPE(ASMassMonsterVisualizationLODProcessor);
	CSV_SCOPED_TIMING_STAT_GLOBAL(ASMassMonsterVisualizationLODProcessor);

	// 기본 Mass LOD는 카메라와의 3D 거리를 사용한다. 탑다운 카메라는 플레이어로부터 수천 cm
	// 떨어져 있으므로 그 값만 사용하면 플레이어 바로 옆의 공격자도 High LOD에 진입하지 못한다.
	// 서버/Standalone에서는 실제 전투 타깃과의 2D 거리를 더 가까운 Viewer 거리로 사용해 미리
	// 승격하고, 타깃 정보가 없는 복제 클라이언트에서는 공격 상태를 수신한 즉시 승격한다.
	CombatDistanceQuery.ForEachEntityChunk(Context, [](FMassExecutionContext& QueryContext)
	{
		const TConstArrayView<FTransformFragment> Transforms =
			QueryContext.GetFragmentView<FTransformFragment>();
		const TConstArrayView<FASMassMonsterTargetFragment> Targets =
			QueryContext.GetFragmentView<FASMassMonsterTargetFragment>();
		const TConstArrayView<FASMassMonsterCombatFragment> Combats =
			QueryContext.GetFragmentView<FASMassMonsterCombatFragment>();
		const TArrayView<FMassViewerInfoFragment> ViewerInfos =
			QueryContext.GetMutableFragmentView<FMassViewerInfoFragment>();

		for (FMassExecutionContext::FEntityIterator EntityIt = QueryContext.CreateEntityIterator(); EntityIt; ++EntityIt)
		{
			float CombatDistanceSquared = FLT_MAX;
			if (Targets[EntityIt].HasTarget())
			{
				CombatDistanceSquared = FVector::DistSquared2D(
					Transforms[EntityIt].GetTransform().GetLocation(),
					Targets[EntityIt].GetActiveTargetLocation());
			}

			if (Combats[EntityIt].AttackState != EASMassMonsterAttackState::Ready)
			{
				CombatDistanceSquared = 0.0f;
			}

			ViewerInfos[EntityIt].ClosestViewerDistanceSq = FMath::Min(
				ViewerInfos[EntityIt].ClosestViewerDistanceSq,
				CombatDistanceSquared);
		}
	});

	Super::Execute(EntityManager, Context);
}

UASMassMonsterVisualizationProcessor::UASMassMonsterVisualizationProcessor()
	: FogVisibilityQuery(*this)
{
	bAutoRegisterWithProcessingPhases = true;
	ExecutionFlags = static_cast<int32>(EProcessorExecutionFlags::AllNetModes);
	bRequiresGameThreadExecution = true;
	// Actor 대여와 ISM 전환에도 이동·분리·지면 높이 보정이 끝난 위치를 사용한다.
	ExecutionOrder.ExecuteAfter.Add(UE::Mass::ProcessorGroupNames::Movement);
	ExecutionOrder.ExecuteAfter.Add(UMassNavigationSmoothHeightProcessor::StaticClass()->GetFName());
}

void UASMassMonsterVisualizationProcessor::ConfigureQueries(
	const TSharedRef<FMassEntityManager>& EntityManager)
{
	Super::ConfigureQueries(EntityManager);
	EntityQuery.AddTagRequirement<FASMassMonsterTag>(EMassFragmentPresence::All);

	FogVisibilityQuery.AddRequirement<FTransformFragment>(EMassFragmentAccess::ReadOnly);
	FogVisibilityQuery.AddRequirement<FMassRepresentationLODFragment>(EMassFragmentAccess::ReadWrite);
	FogVisibilityQuery.AddRequirement<FASMassMonsterFogVisibilityFragment>(EMassFragmentAccess::ReadWrite);
	FogVisibilityQuery.AddRequirement<FASMassMonsterCombatFragment>(
		EMassFragmentAccess::ReadOnly, EMassFragmentPresence::Optional);
	FogVisibilityQuery.AddRequirement<FASMassMonsterHealthFragment>(
		EMassFragmentAccess::ReadOnly, EMassFragmentPresence::Optional);
	FogVisibilityQuery.AddTagRequirement<FASMassMonsterTag>(EMassFragmentPresence::All);
	FogVisibilityQuery.AddTagRequirement<FMassVisualizationProcessorTag>(EMassFragmentPresence::All);
}

void UASMassMonsterVisualizationProcessor::Execute(
	FMassEntityManager& EntityManager,
	FMassExecutionContext& Context)
{
	TRACE_CPUPROFILER_EVENT_SCOPE(ASMassMonsterVisualizationProcessor);
	CSV_SCOPED_TIMING_STAT_GLOBAL(ASMassMonsterVisualizationProcessor);

	UWorld* World = GetWorld();
	const UASVisionWorldSubsystem* VisionSubsystem = UASVisionWorldSubsystem::Get(World);
	const AASFogOfWarManager* FogManager = VisionSubsystem ? VisionSubsystem->GetFogOfWarManager() : nullptr;
	const bool bHasLocalRendering = World && World->GetNetMode() != NM_DedicatedServer;
	if (bHasLocalRendering)
	{
		if (UASMassMonsterFogMaterialSubsystem* FogMaterials =
			World->GetSubsystem<UASMassMonsterFogMaterialSubsystem>())
		{
			FogMaterials->Refresh(FogManager);
		}
	}
	if (!bHasLocalRendering || !FogManager)
	{
		const bool bVisibleWithoutFog = FogManager == nullptr;
		FogVisibilityQuery.ForEachEntityChunk(Context, [bVisibleWithoutFog](FMassExecutionContext& QueryContext)
		{
			for (FASMassMonsterFogVisibilityFragment& FogState :
				QueryContext.GetMutableFragmentView<FASMassMonsterFogVisibilityFragment>())
			{
				FogState.bInitialized = true;
				FogState.bVisibleToLocalTeam = bVisibleWithoutFog;
				FogState.bRetainedInFogBuffer = bVisibleWithoutFog;
				FogState.SecondsOutsideFogBuffer = 0.0f;
			}
		});
		Super::Execute(EntityManager, Context);
		return;
	}

	const bool bHasLocalVisionMask = HasLocalPlayer(World) && FogManager->HasLocalVisionMask();
	const UASMassMonsterPresentationSettingsSubsystem* PresentationSettings =
		UASMassMonsterPresentationSettingsSubsystem::GetForWorld(World);
	const bool bCanRetainHiddenRepresentation =
		PresentationSettings && !PresentationSettings->IsMassMonsterShadowsEnabled();
	const double Now = World->GetTimeSeconds();
	const float DeltaTime = Context.GetDeltaTimeSeconds();
	const float CullDelaySeconds = FogManager->GetVisionDefinition()
		? FogManager->GetVisionDefinition()->Settings.MassVisibilityCullDelaySeconds
		: 0.2f;
	FogVisibilityQuery.ForEachEntityChunk(Context,
		[FogManager, bHasLocalVisionMask, bCanRetainHiddenRepresentation, Now, DeltaTime, CullDelaySeconds](FMassExecutionContext& QueryContext)
	{
		const TConstArrayView<FTransformFragment> Transforms = QueryContext.GetFragmentView<FTransformFragment>();
		const TConstArrayView<FASMassMonsterCombatFragment> Combats =
			QueryContext.GetFragmentView<FASMassMonsterCombatFragment>();
		const TConstArrayView<FASMassMonsterHealthFragment> Healths =
			QueryContext.GetFragmentView<FASMassMonsterHealthFragment>();
		const bool bIsReplica = QueryContext.DoesArchetypeHaveTag<FASMassMonsterClientReplicaTag>();
		const TArrayView<FMassRepresentationLODFragment> LODs =
			QueryContext.GetMutableFragmentView<FMassRepresentationLODFragment>();
		const TArrayView<FASMassMonsterFogVisibilityFragment> FogVisibility =
			QueryContext.GetMutableFragmentView<FASMassMonsterFogVisibilityFragment>();

		for (FMassExecutionContext::FEntityIterator EntityIt = QueryContext.CreateEntityIterator(); EntityIt; ++EntityIt)
		{
			FASMassMonsterFogVisibilityFragment& FogState = FogVisibility[EntityIt];
			const FVector Location = Transforms[EntityIt].GetTransform().GetLocation();
			const bool bVisibleByTerrain = bHasLocalVisionMask && FogManager->IsLocationVisibleLocally(Location);
			const bool bCombatRevealed = bIsReplica
				? FogState.bCombatRevealed
				: (!Combats.IsEmpty() && !Healths.IsEmpty()
					&& (Combats[EntityIt].AttackState != EASMassMonsterAttackState::Ready
						|| Now < Healths[EntityIt].PlayerDamageRevealEndTimeSeconds));
			const bool bInLocalTeamVision = bVisibleByTerrain
				&& (bCombatRevealed || !FogManager->IsLocationConcealedByBushLocally(Location));

			if (bInLocalTeamVision)
			{
				FogState.bInitialized = true;
				FogState.bVisibleToLocalTeam = true;
				FogState.bRetainedInFogBuffer = true;
				FogState.SecondsOutsideFogBuffer = 0.0f;
			}
			else if (!bHasLocalVisionMask || !bCanRetainHiddenRepresentation || bVisibleByTerrain)
			{
				// 시야 마스크가 없거나 수풀에 가려진 몬스터는 즉시 제거한다.
				// 그림자가 켜져 있으면 머티리얼로 숨겨도 그림자가 남을 수 있어 인스턴스도 제거한다.
				FogState.bInitialized = true;
				FogState.bVisibleToLocalTeam = false;
				FogState.bRetainedInFogBuffer = false;
				FogState.SecondsOutsideFogBuffer = CullDelaySeconds;
			}
			else if (FogManager->IsLocationInLocalVisionBuffer(Location))
			{
				// Buffer 안에서는 ISM을 유지하지만 적 위치가 노출되지 않도록 즉시 숨긴다.
				FogState.bInitialized = true;
				FogState.bVisibleToLocalTeam = false;
				FogState.bRetainedInFogBuffer = true;
				FogState.SecondsOutsideFogBuffer = 0.0f;
			}
			else
			{
				// Buffer 밖에서는 숨긴 상태를 유지한다. 한 번도 Buffer에 들어오지 않은 Spawn은
				// 바로 Off로 두고, 이미 등록된 ISM만 제거 지연을 적용한다.
				FogState.bVisibleToLocalTeam = false;
				if (!FogState.bInitialized || !FogState.bRetainedInFogBuffer)
				{
					FogState.bInitialized = true;
					FogState.bRetainedInFogBuffer = false;
					FogState.SecondsOutsideFogBuffer = CullDelaySeconds;
				}
				else
				{
					FogState.SecondsOutsideFogBuffer += DeltaTime;
					if (FogState.SecondsOutsideFogBuffer >= CullDelaySeconds)
					{
						FogState.bRetainedInFogBuffer = false;
					}
				}
			}

			FMassRepresentationLODFragment& LOD = LODs[EntityIt];
			EMassLOD::Type RepresentationLOD = LOD.LOD;
			if (!FogState.bRetainedInFogBuffer)
			{
				RepresentationLOD = EMassLOD::Off;
			}
			else if (!FogState.bVisibleToLocalTeam && RepresentationLOD == EMassLOD::High)
			{
				// 시야 밖 Buffer에서는 High Actor 대신 Masked ISM만 유지한다.
				RepresentationLOD = EMassLOD::Medium;
			}
			FogState.bHasTemporaryRepresentationLOD = RepresentationLOD != LOD.LOD;
			if (FogState.bHasTemporaryRepresentationLOD)
			{
				FogState.SavedLOD = LOD.LOD;
				LOD.LOD = RepresentationLOD;
			}
		}
	});

	Super::Execute(EntityManager, Context);

	// UpdateISM이 정상 거리 LOD를 계속 사용하도록 Super 이후에만 원래 LOD를 되돌린다.
	FogVisibilityQuery.ForEachEntityChunk(Context, [](FMassExecutionContext& QueryContext)
	{
		const TArrayView<FMassRepresentationLODFragment> LODs =
			QueryContext.GetMutableFragmentView<FMassRepresentationLODFragment>();
		const TArrayView<FASMassMonsterFogVisibilityFragment> FogVisibility =
			QueryContext.GetMutableFragmentView<FASMassMonsterFogVisibilityFragment>();

		for (FMassExecutionContext::FEntityIterator EntityIt = QueryContext.CreateEntityIterator(); EntityIt; ++EntityIt)
		{
			FASMassMonsterFogVisibilityFragment& FogState = FogVisibility[EntityIt];
			if (FogState.bHasTemporaryRepresentationLOD)
			{
				LODs[EntityIt].LOD = FogState.SavedLOD;
				FogState.bHasTemporaryRepresentationLOD = false;
			}
		}
	});
}
