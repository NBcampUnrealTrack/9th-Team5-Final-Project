#include "Mass/Monster/Testing/ASMassMonsterFunctionalTestActor.h"

#include "AbilitySystemBlueprintLibrary.h"
#include "AbilitySystemComponent.h"
#include "HAL/PlatformMisc.h"
#include "Engine/World.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/PlayerController.h"
#include "GAS/ASAbilityTags.h"
#include "Engine/Engine.h"
#include "Kismet/KismetSystemLibrary.h"
#include "MapSystem/Vision/ASFogOfWarManager.h"
#include "MapSystem/Vision/ASVisionWorldSubsystem.h"
#include "MassCommonFragments.h"
#include "MassEntityConfigAsset.h"
#include "MassEntityQuery.h"
#include "MassEntitySubsystem.h"
#include "MassExecutionContext.h"
#include "MassRepresentationFragments.h"
#include "Mass/Monster/Data/ASMassMonsterFragments.h"
#include "Mass/Monster/Data/ASMassMonsterTags.h"
#include "Mass/Monster/Presentation/ASMassMonsterPresentationTypes.h"
#include "Mass/Monster/Subsystems/ASMassMonsterSubsystem.h"
#include "Mass/Monster/Testing/ASMassMonsterISMSample.h"
#include "Materials/MaterialInterface.h"
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"
#include "NavigationSystem.h"
#include "TimerManager.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(ASMassMonsterFunctionalTestActor)

namespace ASMassMonsterVisibilityStress
{
	constexpr uint8 BrightStateBit = 1 << 0;
	constexpr uint8 BufferStateBit = 1 << 1;
	constexpr uint8 CulledStateBit = 1 << 2;
	constexpr uint8 AllStateBits = BrightStateBit | BufferStateBit | CulledStateBit;
	constexpr int32 OnScreenMessageKey = 0x4D565331;
}

AASMassMonsterFunctionalTestActor::AASMassMonsterFunctionalTestActor()
{
	// Visibility Stress가 켜졌을 때만 매 프레임 표시 상태를 샘플링한다.
	PrimaryActorTick.bCanEverTick = true;
	PrimaryActorTick.bStartWithTickEnabled = false;
	// Mass Processing Phase가 모두 끝난 뒤의 표시 상태를 읽는다.
	PrimaryActorTick.TickGroup = TG_PostUpdateWork;
}

void AASMassMonsterFunctionalTestActor::Tick(const float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	SampleVisibilityStress();
}

bool AASMassMonsterFunctionalTestActor::ApplyTargetingTestDamage(
	const int32 InstigatorPlayerIndex, const float Damage)
{
	UWorld* World = GetWorld();
	UASMassMonsterSubsystem* MonsterSubsystem = World ? World->GetSubsystem<UASMassMonsterSubsystem>() : nullptr;
	if (!HasAuthority() || !MonsterSubsystem || InstigatorPlayerIndex < 0 || Damage <= 0.0f)
	{
		return false;
	}

	int32 PlayerIndex = 0;
	APawn* InstigatorPawn = nullptr;
	for (FConstPlayerControllerIterator It = World->GetPlayerControllerIterator(); It; ++It, ++PlayerIndex)
	{
		if (PlayerIndex == InstigatorPlayerIndex)
		{
			const APlayerController* PlayerController = It->Get();
			InstigatorPawn = PlayerController ? PlayerController->GetPawn() : nullptr;
			break;
		}
	}

	if (!IsValid(InstigatorPawn))
	{
		UE_LOG(LogTemp, Warning,
			TEXT("[MassFunctionalTest] Targeting damage failed: PlayerIndex=%d has no Pawn."), InstigatorPlayerIndex);
		return false;
	}

	uint64 TargetId = 0;
	FVector TargetLocation = FVector::ZeroVector;
	float TargetRadius = 0.0f;
	if (!MonsterSubsystem->FindBestAliveMonsterTarget(InstigatorPawn->GetActorLocation(),
		TNumericLimits<float>::Max(), InstigatorPawn->GetActorLocation(), TargetId, TargetLocation, TargetRadius))
	{
		UE_LOG(LogTemp, Warning, TEXT("[MassFunctionalTest] Targeting damage failed: no alive Mass monster."));
		return false;
	}

	const int32 AppliedCount = MonsterSubsystem->ApplyDamageToTarget(TargetId, Damage, InstigatorPawn);
	UE_LOG(LogTemp, Display,
		TEXT("[MassFunctionalTest] Targeting damage PlayerIndex=%d Pawn=%s Entity=%llu Damage=%.2f Applied=%d"),
		InstigatorPlayerIndex, *GetNameSafe(InstigatorPawn), TargetId, Damage, AppliedCount);
	return AppliedCount == 1;
}

void AASMassMonsterFunctionalTestActor::BeginPlay()
{
	Super::BeginPlay();

	if (!HasAuthority())
	{
		return;
	}

	if (ConfigureNavigationBenchmark())
	{
		return;
	}

	bCommandLineMeleeVerification = FParse::Param(
		FCommandLine::Get(), TEXT("MassMeleeVerify"));
	if (bCommandLineMeleeVerification)
	{
		MonsterCount = 1;
		WorldBehavior = EASMassMonsterWorldBehavior::NightAssault;
		InitialDelay = 0.5f;
		SpawnBatchSize = 1;
		SpawnInterval = 0.05f;
		MinSpawnRadius = 650.0f;
		MaxSpawnRadius = 650.0f;
		bGrantInvulnerability = true;
		StateReportDelay = 2.0f;
		UE_LOG(LogTemp, Display, TEXT("[MassMeleeVerify] Command-line verification configured."));
	}

	GetWorldTimerManager().SetTimer(StartTimer, this,
		&AASMassMonsterFunctionalTestActor::TryStartTest, FMath::Max(0.01f, InitialDelay), false);
}

void AASMassMonsterFunctionalTestActor::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	EndNavigationBenchmark();
	GetWorldTimerManager().ClearTimer(StartTimer);
	GetWorldTimerManager().ClearTimer(SpawnBatchTimer);
	GetWorldTimerManager().ClearTimer(StateReportTimer);
	GetWorldTimerManager().ClearTimer(BenchmarkSettleTimer);
	GetWorldTimerManager().ClearTimer(CsvCaptureTimer);
	GetWorldTimerManager().ClearTimer(BetweenCaptureTimer);
	GetWorldTimerManager().ClearTimer(TraceCaptureTimer);
	GetWorldTimerManager().ClearTimer(VisibilityReportTimer);
	GetWorldTimerManager().ClearTimer(VisibilityStressEndTimer);
	GetWorldTimerManager().ClearTimer(StressDayNightTimer);
	GetWorldTimerManager().ClearTimer(MeleeVerificationTimer);
	if (bCsvCaptureActive)
	{
		ExecuteBenchmarkCommand(TEXT("csvprofile stop"));
		bCsvCaptureActive = false;
	}
	if (bTraceCaptureActive)
	{
		ExecuteBenchmarkCommand(TEXT("Trace.Stop"));
		bTraceCaptureActive = false;
	}
	RemoveGrantedInvulnerability();
	Super::EndPlay(EndPlayReason);
}

void AASMassMonsterFunctionalTestActor::TryStartTest()
{
	UWorld* World = GetWorld();
	if (!World)
	{
		return;
	}

	if (MonsterCount > 0 && !IsValid(EntityConfig))
	{
		UE_LOG(LogTemp, Error, TEXT("[MassFunctionalTest] EntityConfig is not assigned."));
		return;
	}

	if (UNavigationSystemV1::IsNavigationBeingBuiltOrLocked(World))
	{
		if (NavigationBenchmark)
		{
			WaitForNavigationBenchmark(TEXT("NavMesh is being built or locked."));
			return;
		}
		GetWorldTimerManager().SetTimer(StartTimer, this,
			&AASMassMonsterFunctionalTestActor::TryStartTest, 0.25f, false);
		return;
	}

	if (NavigationBenchmark)
	{
		PrepareNavigationBenchmark();
		return;
	}

	if (bGrantInvulnerability)
	{
		GrantPlayerInvulnerability();
	}

	NextSpawnIndex = 0;
	if (MonsterCount == 0)
	{
		PendingSpawnTransforms.Reset();
		HandleSpawnComplete();
		return;
	}

	if (!BuildSpawnTransforms())
	{
		UE_LOG(LogTemp, Error, TEXT("[MassFunctionalTest] Could not create %d projected NavMesh spawn transforms."), MonsterCount);
		return;
	}

	SpawnNextBatch();
	if (NextSpawnIndex < PendingSpawnTransforms.Num())
	{
		GetWorldTimerManager().SetTimer(SpawnBatchTimer, this,
			&AASMassMonsterFunctionalTestActor::SpawnNextBatch, FMath::Max(0.01f, SpawnInterval), true);
	}
}

void AASMassMonsterFunctionalTestActor::SpawnNextBatch()
{
	UWorld* World = GetWorld();
	UASMassMonsterSubsystem* MonsterSubsystem = World ? World->GetSubsystem<UASMassMonsterSubsystem>() : nullptr;
	if (!MonsterSubsystem || NextSpawnIndex >= PendingSpawnTransforms.Num())
	{
		GetWorldTimerManager().ClearTimer(SpawnBatchTimer);
		return;
	}

	const int32 BatchCount = FMath::Min(FMath::Max(1, SpawnBatchSize), PendingSpawnTransforms.Num() - NextSpawnIndex);
	TArray<FTransform> Batch;
	Batch.Append(PendingSpawnTransforms.GetData() + NextSpawnIndex, BatchCount);

	const FASMassMonsterSpawnResult Result = NavigationBenchmark
		? SpawnNavigationBenchmarkBatch(*MonsterSubsystem, Batch)
		: MonsterSubsystem->SpawnMonstersAtTransforms(EntityConfig, Batch, WorldBehavior);
	if (!Result.IsSuccess())
	{
		UE_LOG(LogTemp, Error, TEXT("[MassFunctionalTest] Spawn failed at %d/%d: %s"),
			NextSpawnIndex, PendingSpawnTransforms.Num(), *Result.ErrorMessage);
		GetWorldTimerManager().ClearTimer(SpawnBatchTimer);
		if (NavigationBenchmark)
		{
			FailNavigationBenchmark(Result.ErrorMessage);
		}
		return;
	}

	NextSpawnIndex += Result.SpawnedCount;
	if (NextSpawnIndex >= PendingSpawnTransforms.Num())
	{
		GetWorldTimerManager().ClearTimer(SpawnBatchTimer);
		HandleSpawnComplete();
	}
}

void AASMassMonsterFunctionalTestActor::HandleSpawnComplete()
{
	if (NavigationBenchmark)
	{
		CompleteNavigationBenchmarkSpawning();
		return;
	}
	UE_LOG(LogTemp, Display, TEXT("[MassFunctionalTest] Spawn complete: %d Mass monsters."), NextSpawnIndex);
	GetWorldTimerManager().SetTimer(StateReportTimer, this,
		&AASMassMonsterFunctionalTestActor::ReportStateCounts, FMath::Max(0.01f, StateReportDelay), false);
	if (bCommandLineMeleeVerification)
	{
		MeleeVerificationDeadline = GetWorld()->GetTimeSeconds() + 20.0;
		GetWorldTimerManager().SetTimer(
			MeleeVerificationTimer,
			this,
			&AASMassMonsterFunctionalTestActor::CheckMeleeVerification,
			0.25f,
			true);
	}

	if (bEnableVisibilityStress)
	{
		StartVisibilityStress();
	}

	if (bEnableBenchmarkCapture)
	{
		UE_LOG(LogTemp, Display, TEXT("[MassBenchmark] Settle start N=%d Duration=%.2fs"),
			MonsterCount, BenchmarkSettleDelay);
		GetWorldTimerManager().SetTimer(BenchmarkSettleTimer, this,
			&AASMassMonsterFunctionalTestActor::StartCsvCapture, FMath::Max(0.01f, BenchmarkSettleDelay), false);
	}
}

void AASMassMonsterFunctionalTestActor::CheckMeleeVerification()
{
	UMassEntitySubsystem* EntitySubsystem = GetWorld()->GetSubsystem<UMassEntitySubsystem>();
	UMassRepresentationSubsystem* RepresentationSubsystem = GetWorld()->GetSubsystem<UMassRepresentationSubsystem>();
	if (!EntitySubsystem || !RepresentationSubsystem)
	{
		return;
	}

	int32 EntityCount = 0;
	uint8 HighestAttackSequence = 0;
	bool bISMAlignedThisCheck = false;
	FMassEntityManager& EntityManager = EntitySubsystem->GetMutableEntityManager();
	FMassEntityQuery Query(EntityManager.AsShared());
	Query.AddTagRequirement<FASMassMonsterTag>(EMassFragmentPresence::All);
	Query.AddRequirement<FTransformFragment>(EMassFragmentAccess::ReadOnly);
	Query.AddRequirement<FASMassMonsterCombatFragment>(EMassFragmentAccess::ReadOnly);
	Query.AddRequirement<FMassRepresentationFragment>(EMassFragmentAccess::ReadOnly);
	Query.AddRequirement<FASMassMonsterVATPlaybackFragment>(EMassFragmentAccess::ReadOnly);
	Query.AddConstSharedRequirement<FASMassMonsterPresentationConfigFragment>();
	FMassExecutionContext Context(EntityManager, 0.0f, false);
	Query.ForEachEntityChunk(Context, [&](FMassExecutionContext& ChunkContext)
	{
		const TConstArrayView<FTransformFragment> Transforms =
			ChunkContext.GetFragmentView<FTransformFragment>();
		const TConstArrayView<FASMassMonsterCombatFragment> Combats =
			ChunkContext.GetFragmentView<FASMassMonsterCombatFragment>();
		const TConstArrayView<FMassRepresentationFragment> Representations =
			ChunkContext.GetFragmentView<FMassRepresentationFragment>();
		const auto VAT = ChunkContext.GetFragmentView<FASMassMonsterVATPlaybackFragment>();
		const FASMassMonsterPresentationConfigFragment& PresentationConfig =
			ChunkContext.GetConstSharedFragment<FASMassMonsterPresentationConfigFragment>();
		for (FMassExecutionContext::FEntityIterator EntityIt = ChunkContext.CreateEntityIterator(); EntityIt; ++EntityIt)
		{
			++EntityCount;
			const FTransform& EntityTransform = Transforms[EntityIt].GetTransform();
			const FVector EntityLocation = EntityTransform.GetLocation();
			if (!bMeleeVerificationHasInitialLocation)
			{
				MeleeVerificationInitialLocation = EntityLocation;
				bMeleeVerificationHasInitialLocation = true;
			}
			bMeleeVerificationSawMovement |= FVector::DistSquared2D(
				MeleeVerificationInitialLocation,
				EntityLocation) >= FMath::Square(100.0f);
			HighestAttackSequence = FMath::Max(HighestAttackSequence, Combats[EntityIt].AttackSequence);
			bMeleeVerificationSawAttack |= Combats[EntityIt].AttackSequence > 0;
			const auto& Representation = Representations[EntityIt];
			const auto Instance = ASMassMonsterTesting::SampleISM(*RepresentationSubsystem,
				ChunkContext.GetEntity(EntityIt), Representation);
			const bool bSingleISM = Representation.CurrentRepresentation == EMassRepresentationType::StaticMeshInstance
				&& Instance.Count == 1;
			const bool bVATReady = bSingleISM && Instance.CustomData.IsValidIndex(0)
				&& FMath::IsNearlyEqual(Instance.CustomData[0], VAT[EntityIt].Frame);
			bMeleeVerificationSawSingleISM |= bSingleISM;
			bMeleeVerificationSawReadyVAT |= bVATReady;
			bMeleeVerificationSawVATAttack |= bVATReady && VAT[EntityIt].Clip == EASMassMonsterVATClip::Attack;
			const FVector ExpectedLocation = (Instance.TransformOffset * EntityTransform).GetLocation();
			bISMAlignedThisCheck |= bSingleISM
				&& FVector::DistSquared(Instance.InstanceTransform.GetLocation(), ExpectedLocation) <= FMath::Square(5.0f);
			UMaterialInterface* AppliedMaterial = bSingleISM ? Instance.Component->GetMaterial(0) : nullptr;
			bMeleeVerificationSawMaterialConfig |= PresentationConfig.VertexAnimation && Instance.ConfiguredMaterial
				&& AppliedMaterial && AppliedMaterial->IsDependent(Instance.ConfiguredMaterial);
		}
	});
	bMeleeVerificationSawAlignedISM |= bISMAlignedThisCheck;

	if (EntityCount == 1
		&& bMeleeVerificationSawAttack
		&& bMeleeVerificationSawMovement
		&& bMeleeVerificationSawSingleISM
		&& bMeleeVerificationSawReadyVAT
		&& bMeleeVerificationSawVATAttack
		&& bISMAlignedThisCheck
		&& bMeleeVerificationSawMaterialConfig)
	{
		FinishMeleeVerification(true, FString::Printf(
			TEXT("Entities=%d AttackSequence=%u Moved=1 SingleISM=1 VATReady=1 VATAttack=1 ISMAligned=1 MaterialConfig=1"),
			EntityCount,
			HighestAttackSequence));
		return;
	}

	if (GetWorld()->GetTimeSeconds() >= MeleeVerificationDeadline)
	{
		FinishMeleeVerification(false, FString::Printf(
			TEXT("Timeout Entities=%d AttackSequence=%u SawAttack=%d SawMovement=%d SawSingleISM=%d SawVATReady=%d SawVATAttack=%d SawISMAligned=%d MaterialConfig=%d"),
			EntityCount,
			HighestAttackSequence,
			bMeleeVerificationSawAttack,
			bMeleeVerificationSawMovement,
			bMeleeVerificationSawSingleISM,
			bMeleeVerificationSawReadyVAT,
			bMeleeVerificationSawVATAttack,
			bMeleeVerificationSawAlignedISM,
			bMeleeVerificationSawMaterialConfig));
	}
}

void AASMassMonsterFunctionalTestActor::FinishMeleeVerification(
	const bool bSuccess,
	const FString& Detail)
{
	GetWorldTimerManager().ClearTimer(MeleeVerificationTimer);
	if (bSuccess)
	{
		UE_LOG(LogTemp, Display, TEXT("[MassMeleeVerify] PASS %s"), *Detail);
	}
	else
	{
		UE_LOG(LogTemp, Error, TEXT("[MassMeleeVerify] FAIL %s"), *Detail);
	}
	if (FParse::Param(FCommandLine::Get(), TEXT("MassMeleeVerifyExit")))
	{
		FPlatformMisc::RequestExitWithStatus(false, bSuccess ? 0 : 1, TEXT("MassMeleeVerify"));
	}
}

void AASMassMonsterFunctionalTestActor::ReportStateCounts()
{
	UWorld* World = GetWorld();
	const UASMassMonsterSubsystem* MonsterSubsystem = World ? World->GetSubsystem<UASMassMonsterSubsystem>() : nullptr;
	if (!MonsterSubsystem)
	{
		return;
	}

	const FASMassMonsterStateCounts Counts = MonsterSubsystem->GetManagedMonsterStateCounts();
	UE_LOG(LogTemp, Display,
		TEXT("[MassFunctionalTest] States Total=%d Idle=%d Chase=%d Attack=%d ReturnHome=%d Dead=%d"),
		Counts.Total, Counts.Idle, Counts.Chase, Counts.Attack, Counts.ReturnHome, Counts.Dead);
}

void AASMassMonsterFunctionalTestActor::StartCsvCapture()
{
	UE_LOG(LogTemp, Display, TEXT("[MassBenchmark] CSV start N=%d Duration=%.2fs"),
		MonsterCount, CsvCaptureDuration);
	ExecuteBenchmarkCommand(TEXT("csvprofile start"));
	bCsvCaptureActive = true;
	GetWorldTimerManager().SetTimer(CsvCaptureTimer, this,
		&AASMassMonsterFunctionalTestActor::StopCsvCapture, FMath::Max(1.0f, CsvCaptureDuration), false);
}

void AASMassMonsterFunctionalTestActor::StopCsvCapture()
{
	ExecuteBenchmarkCommand(TEXT("csvprofile stop"));
	bCsvCaptureActive = false;
	UE_LOG(LogTemp, Display, TEXT("[MassBenchmark] CSV stop N=%d"), MonsterCount);

	if (bCaptureTrace)
	{
		GetWorldTimerManager().SetTimer(BetweenCaptureTimer, this,
			&AASMassMonsterFunctionalTestActor::StartTraceCapture, FMath::Max(0.01f, BetweenCaptureDelay), false);
	}
	else
	{
		FinishBenchmark();
	}
}

void AASMassMonsterFunctionalTestActor::StartTraceCapture()
{
	UE_LOG(LogTemp, Display, TEXT("[MassBenchmark] Trace start N=%d Duration=%.2fs"),
		MonsterCount, TraceCaptureDuration);
	ExecuteBenchmarkCommand(TEXT("Trace.File cpu,frame,bookmark"));
	bTraceCaptureActive = true;
	GetWorldTimerManager().SetTimer(TraceCaptureTimer, this,
		&AASMassMonsterFunctionalTestActor::StopTraceCapture, FMath::Max(1.0f, TraceCaptureDuration), false);
}

void AASMassMonsterFunctionalTestActor::StopTraceCapture()
{
	ExecuteBenchmarkCommand(TEXT("Trace.Stop"));
	bTraceCaptureActive = false;
	UE_LOG(LogTemp, Display, TEXT("[MassBenchmark] Trace stop N=%d"), MonsterCount);
	FinishBenchmark();
}

void AASMassMonsterFunctionalTestActor::FinishBenchmark()
{
	ReportStateCounts();
	UE_LOG(LogTemp, Display, TEXT("[MassBenchmark] Done N=%d"), MonsterCount);
}

void AASMassMonsterFunctionalTestActor::StartVisibilityStress()
{
	if (bHoldMonstersInPlace)
	{
		HoldMonstersInPlace();
	}

	VisibilityStressTracks.Reset();
	VisibilityFlickerEvents = 0;
	VisibilityStressStartTime = GetWorld()->GetTimeSeconds();
	SetActorTickEnabled(true);

	FTimerManager& TimerManager = GetWorldTimerManager();
	TimerManager.SetTimer(VisibilityReportTimer, this,
		&AASMassMonsterFunctionalTestActor::ReportVisibilityStress, FMath::Max(0.05f, VisibilityReportInterval), true);
	TimerManager.SetTimer(VisibilityStressEndTimer, this,
		&AASMassMonsterFunctionalTestActor::FinishVisibilityStress, FMath::Max(1.0f, VisibilityStressDuration), false);
	if (StressDayNightHalfCycleSeconds > 0.0f)
	{
		// 낮에서 시작해 반주기마다 밤/낮을 바꾼다. 실제 GameMode 시간표는 건드리지 않는다.
		bStressNight = true;
		StressDayNightToggleCount = 0;
		ToggleStressDayNight();
		TimerManager.SetTimer(StressDayNightTimer, this,
			&AASMassMonsterFunctionalTestActor::ToggleStressDayNight, StressDayNightHalfCycleSeconds, true);
	}
	UE_LOG(LogTemp, Display, TEXT("[MassVisibilityStress] Start Monsters=%d Duration=%.1fs"),
		NextSpawnIndex, VisibilityStressDuration);
}

void AASMassMonsterFunctionalTestActor::HoldMonstersInPlace()
{
	UMassEntitySubsystem* EntitySubsystem = GetWorld()->GetSubsystem<UMassEntitySubsystem>();
	if (!EntitySubsystem)
	{
		return;
	}

	FMassEntityManager& EntityManager = EntitySubsystem->GetMutableEntityManager();
	FMassEntityQuery Query(EntityManager.AsShared());
	Query.AddTagRequirement<FASMassMonsterTag>(EMassFragmentPresence::All);
	Query.AddRequirement<FASMassMonsterHomeFragment>(EMassFragmentAccess::ReadWrite);
	FMassExecutionContext Context(EntityManager, 0.0f, false);
	Query.ForEachEntityChunk(Context, [](FMassExecutionContext& ChunkContext)
	{
		// 테스트 전용: 플레이어를 감지하지 않아 시야 경계에 놓인 위치를 유지한다.
		for (FASMassMonsterHomeFragment& Home : ChunkContext.GetMutableFragmentView<FASMassMonsterHomeFragment>())
		{
			Home.DetectionRadius = 0.0f;
		}
	});
}

void AASMassMonsterFunctionalTestActor::SampleVisibilityStress()
{
	UMassEntitySubsystem* EntitySubsystem = GetWorld()->GetSubsystem<UMassEntitySubsystem>();
	if (!EntitySubsystem)
	{
		return;
	}

	using namespace ASMassMonsterVisibilityStress;
	const double Now = GetWorld()->GetTimeSeconds();
	FMassEntityManager& EntityManager = EntitySubsystem->GetMutableEntityManager();
	FMassEntityQuery Query(EntityManager.AsShared());
	Query.AddTagRequirement<FASMassMonsterTag>(EMassFragmentPresence::All);
	Query.AddRequirement<FASMassMonsterFogVisibilityFragment>(EMassFragmentAccess::ReadOnly);
	FMassExecutionContext Context(EntityManager, 0.0f, false);
	Query.ForEachEntityChunk(Context, [this, Now](FMassExecutionContext& ChunkContext)
	{
		const TConstArrayView<FASMassMonsterFogVisibilityFragment> FogVisibility =
			ChunkContext.GetFragmentView<FASMassMonsterFogVisibilityFragment>();
		for (FMassExecutionContext::FEntityIterator EntityIt = ChunkContext.CreateEntityIterator(); EntityIt; ++EntityIt)
		{
			const FASMassMonsterFogVisibilityFragment& FogState = FogVisibility[EntityIt];
			if (!FogState.bInitialized)
			{
				continue;
			}

			FVisibilityStressTrack& Track = VisibilityStressTracks.FindOrAdd(ChunkContext.GetEntity(EntityIt));
			Track.VisitedStateMask |= FogState.bVisibleToLocalTeam ? BrightStateBit
				: (FogState.bRetainedInFogBuffer ? BufferStateBit : CulledStateBit);
			if (Track.bHasState && Track.bVisible != FogState.bVisibleToLocalTeam)
			{
				// 직전 전환 직후 다시 되돌아가면 사용자가 보게 되는 깜빡임이다.
				if (Track.LastToggleTime >= 0.0 && Now - Track.LastToggleTime <= FlickerWindowSeconds)
				{
					++VisibilityFlickerEvents;
				}
				Track.LastToggleTime = Now;
				++Track.ToggleCount;
			}
			Track.bHasState = true;
			Track.bVisible = FogState.bVisibleToLocalTeam;
		}
	});
}

void AASMassMonsterFunctionalTestActor::ReportVisibilityStress()
{
	UMassEntitySubsystem* EntitySubsystem = GetWorld()->GetSubsystem<UMassEntitySubsystem>();
	if (!EntitySubsystem)
	{
		return;
	}

	int32 BrightCount = 0;
	int32 BufferHiddenCount = 0;
	int32 CulledCount = 0;
	int32 ISMCount = 0;
	FMassEntityManager& EntityManager = EntitySubsystem->GetMutableEntityManager();
	FMassEntityQuery Query(EntityManager.AsShared());
	Query.AddTagRequirement<FASMassMonsterTag>(EMassFragmentPresence::All);
	Query.AddRequirement<FASMassMonsterFogVisibilityFragment>(EMassFragmentAccess::ReadOnly);
	Query.AddRequirement<FMassRepresentationFragment>(EMassFragmentAccess::ReadOnly);
	FMassExecutionContext Context(EntityManager, 0.0f, false);
	Query.ForEachEntityChunk(Context, [&](FMassExecutionContext& ChunkContext)
	{
		const TConstArrayView<FASMassMonsterFogVisibilityFragment> FogVisibility =
			ChunkContext.GetFragmentView<FASMassMonsterFogVisibilityFragment>();
		const TConstArrayView<FMassRepresentationFragment> Representations =
			ChunkContext.GetFragmentView<FMassRepresentationFragment>();
		for (FMassExecutionContext::FEntityIterator EntityIt = ChunkContext.CreateEntityIterator(); EntityIt; ++EntityIt)
		{
			const FASMassMonsterFogVisibilityFragment& FogState = FogVisibility[EntityIt];
			if (FogState.bVisibleToLocalTeam)
			{
				++BrightCount;
			}
			else if (FogState.bRetainedInFogBuffer)
			{
				++BufferHiddenCount;
			}
			else
			{
				++CulledCount;
			}
			ISMCount += Representations[EntityIt].CurrentRepresentation == EMassRepresentationType::StaticMeshInstance ? 1 : 0;
		}
	});

	const UASVisionWorldSubsystem* VisionSubsystem = UASVisionWorldSubsystem::Get(GetWorld());
	const AASFogOfWarManager* FogManager = VisionSubsystem ? VisionSubsystem->GetFogOfWarManager() : nullptr;
	const float NightAlpha = FogManager ? FogManager->GetNightAlpha() : 0.0f;
	const FString Message = FString::Printf(
		TEXT("[MassVisibilityStress] t=%.2f Night=%.2f Bright=%d BufferHidden=%d Culled=%d ISM=%d Flicker=%d"),
		GetWorld()->GetTimeSeconds() - VisibilityStressStartTime, NightAlpha,
		BrightCount, BufferHiddenCount, CulledCount, ISMCount, VisibilityFlickerEvents);
	UE_LOG(LogTemp, Display, TEXT("%s"), *Message);
	if (GEngine)
	{
		GEngine->AddOnScreenDebugMessage(ASMassMonsterVisibilityStress::OnScreenMessageKey,
			VisibilityReportInterval + 0.1f, VisibilityFlickerEvents > 0 ? FColor::Red : FColor::Green, Message);
	}
}

void AASMassMonsterFunctionalTestActor::ToggleStressDayNight()
{
	const UASVisionWorldSubsystem* VisionSubsystem = UASVisionWorldSubsystem::Get(GetWorld());
	AASFogOfWarManager* FogManager = VisionSubsystem ? VisionSubsystem->GetFogOfWarManager() : nullptr;
	if (!FogManager)
	{
		UE_LOG(LogTemp, Error, TEXT("[MassVisibilityStress] FogOfWarManager is missing; day/night cycle disabled."));
		GetWorldTimerManager().ClearTimer(StressDayNightTimer);
		return;
	}

	bStressNight = !bStressNight;
	++StressDayNightToggleCount;
	FogManager->SetNight(bStressNight);
	UE_LOG(LogTemp, Display, TEXT("[MassVisibilityStress] t=%.2f %s"),
		GetWorld()->GetTimeSeconds() - VisibilityStressStartTime, bStressNight ? TEXT("Night") : TEXT("Day"));
}

void AASMassMonsterFunctionalTestActor::FinishVisibilityStress()
{
	using namespace ASMassMonsterVisibilityStress;
	SampleVisibilityStress();
	ReportVisibilityStress();
	SetActorTickEnabled(false);
	GetWorldTimerManager().ClearTimer(VisibilityReportTimer);
	GetWorldTimerManager().ClearTimer(StressDayNightTimer);

	int32 AllStatesVisited = 0;
	int32 MaxToggles = 0;
	for (const TPair<FMassEntityHandle, FVisibilityStressTrack>& Pair : VisibilityStressTracks)
	{
		AllStatesVisited += Pair.Value.VisitedStateMask == AllStateBits ? 1 : 0;
		MaxToggles = FMath::Max(MaxToggles, Pair.Value.ToggleCount);
	}

	// 경계가 실제로 몬스터 위를 지나가지 않았다면 깜빡임 0은 의미가 없으므로 실패로 본다.
	const bool bPassed = VisibilityFlickerEvents == 0 && AllStatesVisited > 0;
	UE_LOG(LogTemp, Display,
		TEXT("[MassVisibilityStress] Done DayNightToggles=%d Tracked=%d AllStatesVisited=%d MaxToggles=%d Flicker=%d Result=%s"),
		StressDayNightToggleCount, VisibilityStressTracks.Num(), AllStatesVisited, MaxToggles, VisibilityFlickerEvents,
		bPassed ? TEXT("PASS") : TEXT("FAIL"));
}

void AASMassMonsterFunctionalTestActor::ExecuteBenchmarkCommand(const FString& Command)
{
	UKismetSystemLibrary::ExecuteConsoleCommand(this, Command, nullptr);
}

bool AASMassMonsterFunctionalTestActor::BuildSpawnTransforms()
{
	PendingSpawnTransforms.Reset();
	UWorld* World = GetWorld();
	UNavigationSystemV1* NavigationSystem = World ? UNavigationSystemV1::GetCurrent(World) : nullptr;
	if (!NavigationSystem || MonsterCount <= 0)
	{
		return false;
	}

	FVector Center = GetActorLocation();
	if (APlayerController* PlayerController = World->GetFirstPlayerController())
	{
		if (const APawn* PlayerPawn = PlayerController->GetPawn())
		{
			Center = PlayerPawn->GetActorLocation();
		}
	}

	const float SafeMinRadius = FMath::Max(0.0f, MinSpawnRadius);
	const float SafeMaxRadius = FMath::Max(SafeMinRadius + 1.0f, MaxSpawnRadius);
	constexpr double GoldenAngleRadians = 2.39996322972865332;
	const FVector ProjectionExtent(250.0f, 250.0f, 500.0f);

	for (int32 Index = 0; Index < MonsterCount; ++Index)
	{
		const double Fraction = (static_cast<double>(Index) + 0.5) / static_cast<double>(MonsterCount);
		const double RadiusSquared = FMath::Lerp(
			FMath::Square(static_cast<double>(SafeMinRadius)),
			FMath::Square(static_cast<double>(SafeMaxRadius)),
			Fraction);
		const double Radius = FMath::Sqrt(RadiusSquared);
		const double Angle = static_cast<double>(Index) * GoldenAngleRadians;
		const FVector DesiredLocation = Center + FVector(FMath::Cos(Angle) * Radius, FMath::Sin(Angle) * Radius, 0.0);

		FNavLocation ProjectedLocation;
		if (!NavigationSystem->ProjectPointToNavigation(DesiredLocation, ProjectedLocation, ProjectionExtent))
		{
			continue;
		}

		const FRotator FacingRotation = (Center - ProjectedLocation.Location).Rotation();
		PendingSpawnTransforms.Emplace(FacingRotation, ProjectedLocation.Location);
	}

	return PendingSpawnTransforms.Num() == MonsterCount;
}

void AASMassMonsterFunctionalTestActor::GrantPlayerInvulnerability()
{
	ModifiedAbilitySystems.Reset();
	UWorld* World = GetWorld();
	if (!World)
	{
		return;
	}

	for (FConstPlayerControllerIterator It = World->GetPlayerControllerIterator(); It; ++It)
	{
		const APlayerController* PlayerController = It->Get();
		APawn* PlayerPawn = PlayerController ? PlayerController->GetPawn() : nullptr;
		UAbilitySystemComponent* ASC = IsValid(PlayerPawn)
			? UAbilitySystemBlueprintLibrary::GetAbilitySystemComponent(PlayerPawn)
			: nullptr;
		if (!IsValid(ASC))
		{
			continue;
		}

		ASC->AddLooseGameplayTag(ASGameplayTags::State_Invulnerable, 1,
			EGameplayTagReplicationState::TagAndCountToAll);
		ModifiedAbilitySystems.Add(ASC);
	}
}

void AASMassMonsterFunctionalTestActor::RemoveGrantedInvulnerability()
{
	for (const TWeakObjectPtr<UAbilitySystemComponent>& WeakASC : ModifiedAbilitySystems)
	{
		if (UAbilitySystemComponent* ASC = WeakASC.Get())
		{
			ASC->RemoveLooseGameplayTag(ASGameplayTags::State_Invulnerable, 1,
				EGameplayTagReplicationState::TagAndCountToAll);
		}
	}
	ModifiedAbilitySystems.Reset();
}
