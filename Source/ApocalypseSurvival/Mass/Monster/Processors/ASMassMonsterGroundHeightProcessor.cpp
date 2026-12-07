#include "Mass/Monster/Processors/ASMassMonsterGroundHeightProcessor.h"

#include "CoreGlobals.h"
#include "Engine/World.h"
#include "HAL/IConsoleManager.h"
#include "Mass/Monster/Crowd/ASMassCrowdNavMeshBaker.h"
#include "Mass/Monster/Data/ASMassMonsterTags.h"
#include "Mass/Monster/Processors/ASMassMonsterBodySnapshotProcessor.h"
#include "Mass/Monster/Processors/ASMassMonsterVisualizationProcessors.h"
#include "Mass/Monster/Replication/ASMassMonsterClientInterpolationFragment.h"
#include "MassCommonFragments.h"
#include "MassCommonTypes.h"
#include "MassExecutionContext.h"
#include "MassLODFragments.h"
#include "MassMovementFragments.h"
#include "MassNavigationFragments.h"
#include "MassNavigationProcessors.h"
#include "NavMesh/RecastNavMesh.h"
#include "ProfilingDebugging/CpuProfilerTrace.h"
#include "ProfilingDebugging/CsvProfiler.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(ASMassMonsterGroundHeightProcessor)

// 프레임마다 높이를 맞춘 몬스터 수 (비용을 몬스터 수로 나눠 보려고 남긴다). CSV 열: MassMonsterGround/Queried
CSV_DEFINE_CATEGORY(MassMonsterGround, true);

namespace
{
	TAutoConsoleVariable<int32> CVarMassGroundHeight(
		TEXT("as.Mass.GroundHeight"),
		1,
		TEXT("1: Mass 몬스터 높이를 발밑 몬스터 네비메시 높이에 맞춘다. 0: 엔진 기본(경로 점 사이 직선 높이)."),
		ECVF_Default);

	/** 발밑에서 위아래로 이 거리 안의 네비메시만 찾는다(엔진 높이는 볼록한 둑에서 1 m 넘게 땅속이었다). */
	constexpr double GroundSearchHalfHeight = 200.0;
	/** 네비메시 가장자리 밖으로 조금 밀린 몸도 가장 가까운 바닥 높이를 쓴다. */
	constexpr double GroundSearchRadius = 30.0;
	/** 이보다 크게 벌어지면(층이 바뀜, 순간 이동) 한 번에 옮기지 않고 부드럽게 따라간다. */
	constexpr double GroundSnapLimit = 60.0;
	constexpr float GroundCatchUpSeconds = 0.12f;
	/** 지난번 맞춘 뒤 이보다 덜 움직인 몬스터는 건너뛴다(제자리에 선 몬스터가 대부분이다). */
	constexpr double GroundUnmovedTolerance = 0.5;
	/** 건너뛰는 몬스터도 이 프레임 수마다 한 번은 다시 확인한다(엔티티마다 다른 프레임에 나눠서). */
	constexpr uint64 GroundIdleRecheckFrames = 16;
	/** 네비메시 밖으로 나간 몸(돌진이 물가나 둑 속으로 데려감)을 되돌릴 때 찾는 범위. 2026-12-06 돌진 몬스터는 시간의 31 %를 네비메시 밖에 있었다. */
	constexpr double GroundLeashRadius = 600.0;
	constexpr double GroundLeashHalfHeight = 400.0;
	const FVector GroundNotFixedYet(UE_BIG_NUMBER);
}

UASMassMonsterGroundHeightProcessor::UASMassMonsterGroundHeightProcessor()
	: EntityQuery(*this)
{
	bAutoRegisterWithProcessingPhases = true;
	// ARecastNavMesh::ProjectPoint는 게임 스레드에서 공유 쿼리 객체를 쓴다.
	bRequiresGameThreadExecution = true;
	// 서버(와 혼자 하기)에서만 위치를 고친다. 클라이언트 복제본은 복제된 위치를 보간한다.
	ExecutionFlags = static_cast<int32>(EProcessorExecutionFlags::Server | EProcessorExecutionFlags::Standalone);
	ExecutionOrder.ExecuteAfter.Add(UE::Mass::ProcessorGroupNames::Movement);
	ExecutionOrder.ExecuteAfter.Add(UMassNavigationSmoothHeightProcessor::StaticClass()->GetFName());
	ExecutionOrder.ExecuteBefore.Add(UASMassMonsterVisualizationProcessor::StaticClass()->GetFName());
	ExecutionOrder.ExecuteBefore.Add(UASMassMonsterBodySnapshotProcessor::StaticClass()->GetFName());
}

void UASMassMonsterGroundHeightProcessor::ConfigureQueries(const TSharedRef<FMassEntityManager>& EntityManager)
{
	EntityQuery.AddRequirement<FTransformFragment>(EMassFragmentAccess::ReadWrite);
	// 움직이는 몬스터(경로 이동 대상)만: 이동 목표 조각이 있는 엔티티.
	EntityQuery.AddRequirement<FMassMoveTargetFragment>(EMassFragmentAccess::ReadOnly);
	EntityQuery.AddTagRequirement<FASMassMonsterTag>(EMassFragmentPresence::All);
	EntityQuery.AddTagRequirement<FASMassMonsterDeadTag>(EMassFragmentPresence::None);
	EntityQuery.AddTagRequirement<FASMassMonsterClientReplicaTag>(EMassFragmentPresence::None);
	EntityQuery.AddTagRequirement<FMassOffLODTag>(EMassFragmentPresence::None);
}

void UASMassMonsterGroundHeightProcessor::Execute(FMassEntityManager& EntityManager, FMassExecutionContext& Context)
{
	if (CVarMassGroundHeight.GetValueOnGameThread() == 0)
	{
		return;
	}

	TRACE_CPUPROFILER_EVENT_SCOPE(ASMassMonsterGroundHeight);
	CSV_SCOPED_TIMING_STAT_GLOBAL(ASMassMonsterGroundHeight);

	UWorld* World = Context.GetWorld();
	const ARecastNavMesh* NavMesh = World ? ASMassCrowdNavMeshBaker::FindNavMesh(*World) : nullptr;
	if (!NavMesh)
	{
		return;
	}

	const FSharedConstNavQueryFilter Filter = NavMesh->GetDefaultQueryFilter();
	const FVector Extent(GroundSearchRadius, GroundSearchRadius, GroundSearchHalfHeight);
	int32 NumQueried = 0;
	int32 NumLeashed = 0;
	const uint64 Frame = GFrameCounter;
	TArray<FVector>& LastFixed = LastFixedLocations;
	EntityQuery.ForEachEntityChunk(Context, [NavMesh, &Filter, &Extent, &NumQueried, &NumLeashed, &LastFixed, Frame](FMassExecutionContext& Chunk)
	{
		const float DeltaTime = Chunk.GetDeltaTimeSeconds();
		const TArrayView<FTransformFragment> Transforms = Chunk.GetMutableFragmentView<FTransformFragment>();
		for (FMassExecutionContext::FEntityIterator It = Chunk.CreateEntityIterator(); It; ++It)
		{
			const int32 EntityIndex = Chunk.GetEntity(It).Index;
			if (EntityIndex >= LastFixed.Num())
			{
				const int32 OldNum = LastFixed.Num();
				const int32 NewNum = FMath::Max(EntityIndex + 1, OldNum * 2);
				LastFixed.SetNumUninitialized(NewNum);
				for (int32 Index = OldNum; Index < NewNum; ++Index)
				{
					LastFixed[Index] = GroundNotFixedYet;
				}
			}
			// 공격 동작(Animate) 중에도 고친다: 돌진(UASMassMonsterChargeAttackProcessor)과 넉백은
			// 그 상태에서 몸을 수평으로만 옮기므로, 여기서 맞추지 않으면 비탈에서 땅속이나 공중으로 간다.
			FTransform& Transform = Transforms[It].GetMutableTransform();
			FVector Location = Transform.GetLocation();
			if (LastFixed[EntityIndex].Equals(Location, GroundUnmovedTolerance) && (Frame + EntityIndex) % GroundIdleRecheckFrames != 0)
			{
				continue;
			}

			FNavLocation Ground;
			++NumQueried;
			if (!NavMesh->ProjectPoint(Location, Ground, Extent, Filter))
			{
				// 네비메시 밖: 가장 가까운 네비메시 위로 되돌린다. 돌진은 네비메시를 보지 않고 직선으로 움직여서
				// 물가나 둑 속으로 나가 그대로 갇혔다. 매 프레임 되돌리면 몸은 네비메시 가장자리에서 멈춘다.
				const FVector LeashExtent(GroundLeashRadius, GroundLeashRadius, GroundLeashHalfHeight);
				if (NavMesh->ProjectPoint(Location, Ground, LeashExtent, Filter))
				{
					Location = Ground.Location;
					Transform.SetLocation(Location);
					++NumLeashed;
				}
				LastFixed[EntityIndex] = Location;
				continue;
			}

			const double GroundZ = Ground.Location.Z;
			if (FMath::Abs(GroundZ - Location.Z) <= GroundSnapLimit)
			{
				Location.Z = GroundZ;
				LastFixed[EntityIndex] = Location;
			}
			else
			{
				// 크게 벌어진 높이는 여러 프레임에 걸쳐 따라가므로, 다음 프레임에도 반드시 다시 맞춘다.
				FMath::ExponentialSmoothingApprox(Location.Z, GroundZ, DeltaTime, GroundCatchUpSeconds);
				LastFixed[EntityIndex] = GroundNotFixedYet;
			}
			Transform.SetLocation(Location);
		}
	});
	CSV_CUSTOM_STAT(MassMonsterGround, Queried, NumQueried, ECsvCustomStatOp::Set);
	CSV_CUSTOM_STAT(MassMonsterGround, Leashed, NumLeashed, ECsvCustomStatOp::Set);
}
