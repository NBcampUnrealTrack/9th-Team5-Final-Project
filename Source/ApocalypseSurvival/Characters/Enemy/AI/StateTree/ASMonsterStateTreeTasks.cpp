#include "Characters/Enemy/AI/StateTree/ASMonsterStateTreeTasks.h"

#include "AbilitySystemBlueprintLibrary.h"
#include "AbilitySystemComponent.h"
#include "BrainComponent.h"
#include "Characters/Enemy/AI/ASMonsterAIController.h"
#include "Characters/Enemy/ASMonsterCharacter.h"
#include "Characters/Enemy/BossSpider/ASBossSpiderWebTrap.h"
#include "Characters/Enemy/Components/ASMonsterCombatComponent.h"
#include "Characters/Enemy/Components/ASMonsterTargetingComponent.h"
#include "Characters/Enemy/Data/ASMonsterDefinition.h"
#include "Characters/Enemy/Data/ASBossSpiderPatternSet.h"
#include "Characters/Enemy/Data/ASMonsterPatternSet.h"
#include "Components/CapsuleComponent.h"
#include "Engine/World.h"
#include "GameFramework/Actor.h"
#include "GameFramework/Character.h"
#include "HAL/IConsoleManager.h"
#include "Navigation/PathFollowingComponent.h"
#include "StateTreeExecutionContext.h"
#include "GAS/ASAbilityTags.h"

namespace
{
	TAutoConsoleVariable<int32> CVarBossSpiderDecisionDebug(
		TEXT("as.BossSpider.DebugDecision"),
		0,
		TEXT("Logs Boss Spider StateTree selection, request, and tactical movement transitions."),
		ECVF_Cheat);

	bool IsBossSpiderDecisionDebugEnabled()
	{
		return CVarBossSpiderDecisionDebug.GetValueOnGameThread() != 0;
	}

	const TCHAR* GetTacticalMoveModeName(const EASMonsterTacticalMoveMode Mode)
	{
		switch (Mode)
		{
		case EASMonsterTacticalMoveMode::Approach: return TEXT("Approach");
		case EASMonsterTacticalMoveMode::Disengage: return TEXT("Disengage");
		case EASMonsterTacticalMoveMode::Strafe: return TEXT("Strafe");
		case EASMonsterTacticalMoveMode::Hold: return TEXT("Hold");
		default: return TEXT("None");
		}
	}

	/** AI 판단은 서버에서만 한다. 컴포넌트가 없거나 서버가 아니면 false. */
	bool IsServerComponent(const UActorComponent* Component)
	{
		return IsValid(Component) && Component->GetOwner() && Component->GetOwner()->HasAuthority();
	}

	float GetStateTreeTaskCapsuleRadius(const AActor* Actor)
	{
		const ACharacter* Character = Cast<ACharacter>(Actor);
		return Character ? Character->GetCapsuleComponent()->GetScaledCapsuleRadius() : 0.0f;
	}

	/** 전투 거리 설정은 액터 중심이 아니라 두 캡슐 표면 사이의 2D 거리로 해석한다. */
	float GetStateTreeTaskSurfaceDistance2D(const AActor* Source, const AActor* Target)
	{
		if (!IsValid(Source) || !IsValid(Target))
		{
			return 0.0f;
		}

		return FMath::Max(0.0f,
			FVector::Dist2D(Source->GetActorLocation(), Target->GetActorLocation())
			- GetStateTreeTaskCapsuleRadius(Source) - GetStateTreeTaskCapsuleRadius(Target));
	}

	/** 표면 간 목표 거리를 MoveToLocation에 사용할 중심 간 거리로 변환한다. */
	float GetStateTreeTaskCenterDistanceForSurfaceRange(
		const AActor* Source, const AActor* Target, const float SurfaceRange)
	{
		return FMath::Max(0.0f, SurfaceRange)
			+ GetStateTreeTaskCapsuleRadius(Source) + GetStateTreeTaskCapsuleRadius(Target);
	}

	/**
	 * 현재 거리만 제외하면 준비된 일반 패턴 중 가장 가까운 사거리 경계를 찾는다.
	 * TacticalMovement가 고정 FarEnter 구간에서 선회만 하지 않고 실제 다음 공격 거리로 진입하게 한다.
	 */
	bool ResolvePreparedPatternMovementGoal(const FASBossSpiderStateTreeConfig& Config,
		const UASMonsterCombatComponent& CombatComponent, const AActor& Target,
		const float SurfaceDistance, const float ArrivalPadding,
		EASMonsterTacticalMoveMode& OutMode, float& OutGoalDistance)
	{
		OutMode = EASMonsterTacticalMoveMode::None;
		OutGoalDistance = 0.0f;
		float BestDistanceToRange = TNumericLimits<float>::Max();

		const FGameplayTag GeneralPatternIds[] =
		{
			Config.BasicMelee1PatternId,
			Config.BasicMelee2PatternId,
			Config.FanPatternId,
			Config.ChargePatternId,
			Config.WebTrapPatternId,
			Config.CeilingSlamPatternId,
			Config.EggSummonPatternId,
			CombatComponent.GetDebugLockedPatternId() == Config.CloseEscapePatternId
				? Config.CloseEscapePatternId : FGameplayTag()
		};

		for (const FGameplayTag PatternId : GeneralPatternIds)
		{
			if (!PatternId.IsValid() || !CombatComponent.CanPreparePatternById(PatternId, &Target))
			{
				continue;
			}

			float MinRange = 0.0f;
			float MaxRange = 0.0f;
			if (!CombatComponent.TryGetPatternRangeById(PatternId, MinRange, MaxRange))
			{
				continue;
			}

			EASMonsterTacticalMoveMode CandidateMode = EASMonsterTacticalMoveMode::None;
			float DistanceToRange = 0.0f;
			float CandidateGoalDistance = 0.0f;
			if (SurfaceDistance > MaxRange)
			{
				CandidateMode = EASMonsterTacticalMoveMode::Approach;
				DistanceToRange = SurfaceDistance - MaxRange;
				CandidateGoalDistance = FMath::Max(0.0f, MaxRange - ArrivalPadding);
			}
			else if (SurfaceDistance < MinRange)
			{
				CandidateMode = EASMonsterTacticalMoveMode::Disengage;
				DistanceToRange = MinRange - SurfaceDistance;
				CandidateGoalDistance = MinRange + ArrivalPadding;
			}
			else
			{
				continue;
			}

			if (DistanceToRange < BestDistanceToRange)
			{
				BestDistanceToRange = DistanceToRange;
				OutMode = CandidateMode;
				OutGoalDistance = CandidateGoalDistance;
			}
		}

		return OutMode != EASMonsterTacticalMoveMode::None;
	}

	AASMonsterAIController* ResolveMonsterController(const FStateTreeExecutionContext& Context)
	{
		if (AASMonsterAIController* Controller = Cast<AASMonsterAIController>(Context.GetOwner()))
		{
			return Controller;
		}

		const UBrainComponent* Brain = Cast<UBrainComponent>(Context.GetOwner());
		return Brain ? Cast<AASMonsterAIController>(Brain->GetAIOwner()) : nullptr;
	}

	AASMonsterCharacter* ResolveMonster(const FStateTreeExecutionContext& Context)
	{
		const AASMonsterAIController* Controller = ResolveMonsterController(Context);
		return Controller ? Cast<AASMonsterCharacter>(Controller->GetPawn()) : nullptr;
	}
}

EStateTreeRunStatus FASMonsterAcquireTargetTask::EnterState(FStateTreeExecutionContext& Context, const FStateTreeTransitionResult& Transition) const
{
	FInstanceDataType& InstanceData = Context.GetInstanceData(*this);
	if (!IsServerComponent(InstanceData.TargetingComponent))
	{
		return EStateTreeRunStatus::Failed;
	}

	InstanceData.TimeSinceSearch = 0.0f;
	return InstanceData.TargetingComponent->AcquireTarget() ? EStateTreeRunStatus::Succeeded : EStateTreeRunStatus::Running;
}

EStateTreeRunStatus FASMonsterAcquireTargetTask::Tick(FStateTreeExecutionContext& Context, const float DeltaTime) const
{
	FInstanceDataType& InstanceData = Context.GetInstanceData(*this);
	if (!IsServerComponent(InstanceData.TargetingComponent))
	{
		return EStateTreeRunStatus::Failed;
	}

	InstanceData.TimeSinceSearch += DeltaTime;
	if (InstanceData.TimeSinceSearch < InstanceData.SearchInterval)
	{
		return EStateTreeRunStatus::Running;
	}

	InstanceData.TimeSinceSearch = 0.0f;
	return InstanceData.TargetingComponent->AcquireTarget() ? EStateTreeRunStatus::Succeeded : EStateTreeRunStatus::Running;
}

EStateTreeRunStatus FASMonsterRequestAttackTask::EnterState(FStateTreeExecutionContext& Context, const FStateTreeTransitionResult& Transition) const
{
	FInstanceDataType& InstanceData = Context.GetInstanceData(*this);
	InstanceData.bWaitingForPatternAttack = false;
	if (!IsServerComponent(InstanceData.CombatComponent) || !IsValid(InstanceData.TargetingComponent))
	{
		return EStateTreeRunStatus::Failed;
	}

	// 타깃은 요청 순간의 값을 TargetingComponent 에서 직접 읽는다.
	AActor* Target = InstanceData.TargetingComponent->GetTargetActor();
	if (!IsValid(Target))
	{
		return EStateTreeRunStatus::Failed;
	}

	// 사거리, 패턴 쿨다운, 활성화 가능 여부는 CombatComponent 와 GAS 가 판단한다.
	if (!InstanceData.CombatComponent->TryRequestAttack(Target))
	{
		return EStateTreeRunStatus::Failed;
	}

	if (!InstanceData.CombatComponent->UsesAttackPatterns())
	{
		return EStateTreeRunStatus::Succeeded;
	}

	InstanceData.bWaitingForPatternAttack = true;
	if (!InstanceData.CombatComponent->IsPatternAttackActive())
	{
		// 몽타주 없는 즉발 Ability는 TryActivateAbility 안에서 이미 끝난다.
		InstanceData.CombatComponent->NotifyPatternAttackFinished();
		return EStateTreeRunStatus::Succeeded;
	}

	return EStateTreeRunStatus::Running;
}

EStateTreeRunStatus FASMonsterRequestAttackTask::Tick(FStateTreeExecutionContext& Context, const float DeltaTime) const
{
	FInstanceDataType& InstanceData = Context.GetInstanceData(*this);
	if (!InstanceData.bWaitingForPatternAttack || !IsServerComponent(InstanceData.CombatComponent))
	{
		return EStateTreeRunStatus::Failed;
	}

	if (InstanceData.CombatComponent->IsPatternAttackActive())
	{
		return EStateTreeRunStatus::Running;
	}

	InstanceData.CombatComponent->NotifyPatternAttackFinished();
	InstanceData.bWaitingForPatternAttack = false;
	return EStateTreeRunStatus::Succeeded;
}

namespace
{
	AActor* ResolvePatternRequestTarget(AActor* ExplicitTarget,
		const UASMonsterTargetingComponent* TargetingComponent)
	{
		return IsValid(ExplicitTarget)
			? ExplicitTarget
			: (IsValid(TargetingComponent) ? TargetingComponent->GetTargetActor() : nullptr);
	}
}

EStateTreeRunStatus FASMonsterRequestPatternByIdTask::EnterState(FStateTreeExecutionContext& Context,
	const FStateTreeTransitionResult& Transition) const
{
	FInstanceDataType& InstanceData = Context.GetInstanceData(*this);
	InstanceData.bRequestStarted = false;
	InstanceData.FacingElapsedTime = 0.0f;
	if (!IsValid(InstanceData.CombatComponent) || !IsValid(InstanceData.TargetingComponent))
	{
		if (AASMonsterCharacter* Monster = ResolveMonster(Context))
		{
			InstanceData.CombatComponent = Monster->GetCombatComponent();
			InstanceData.TargetingComponent = Monster->GetTargetingComponent();
		}
	}

	if (!IsServerComponent(InstanceData.CombatComponent) || !InstanceData.PatternId.IsValid())
	{
		return EStateTreeRunStatus::Failed;
	}
	InstanceData.CombatComponent->SetPatternFacingPreparationActive(true);

	return Tick(Context, 0.0f);
}

EStateTreeRunStatus FASMonsterRequestPatternByIdTask::Tick(FStateTreeExecutionContext& Context,
	const float DeltaTime) const
{
	FInstanceDataType& InstanceData = Context.GetInstanceData(*this);
	if (!IsServerComponent(InstanceData.CombatComponent) || !InstanceData.PatternId.IsValid())
	{
		return EStateTreeRunStatus::Failed;
	}

	if (!InstanceData.bRequestStarted)
	{
		AActor* Target = ResolvePatternRequestTarget(InstanceData.TargetActor, InstanceData.TargetingComponent);
		if (!IsValid(Target)
			|| !InstanceData.CombatComponent->CanRequestPatternById(InstanceData.PatternId, Target))
		{
			if (IsBossSpiderDecisionDebugEnabled())
			{
				const AActor* Owner = InstanceData.CombatComponent->GetOwner();
				UE_LOG(LogTemp, Warning,
					TEXT("[BossSpiderDecision] RequestRejected Pattern=%s Distance=%.1f Velocity=%.1f"),
					*InstanceData.PatternId.ToString(),
					GetStateTreeTaskSurfaceDistance2D(Owner, Target),
					Owner ? Owner->GetVelocity().Size2D() : 0.0f);
			}
			return EStateTreeRunStatus::Failed;
		}

		if (!InstanceData.CombatComponent->PreparePatternFacingById(InstanceData.PatternId, Target,
			InstanceData.FacingTurnRate, InstanceData.FacingToleranceDegrees))
		{
			InstanceData.FacingElapsedTime += FMath::Max(0.0f, DeltaTime);
			if (InstanceData.FacingElapsedTime >= FMath::Max(0.05f, InstanceData.MaxFacingDuration))
			{
				if (IsBossSpiderDecisionDebugEnabled())
				{
					UE_LOG(LogTemp, Warning,
						TEXT("[BossSpiderDecision] FacingTimeout Pattern=%s Elapsed=%.3f Distance=%.1f"),
						*InstanceData.PatternId.ToString(), InstanceData.FacingElapsedTime,
						GetStateTreeTaskSurfaceDistance2D(InstanceData.CombatComponent->GetOwner(), Target));
				}
				return EStateTreeRunStatus::Failed;
			}
			return EStateTreeRunStatus::Running;
		}

		if (!InstanceData.CombatComponent->TryRequestPatternAttackById(InstanceData.PatternId, Target))
		{
			if (IsBossSpiderDecisionDebugEnabled())
			{
				UE_LOG(LogTemp, Warning,
					TEXT("[BossSpiderDecision] ActivationFailed Pattern=%s Distance=%.1f"),
					*InstanceData.PatternId.ToString(),
					GetStateTreeTaskSurfaceDistance2D(InstanceData.CombatComponent->GetOwner(), Target));
			}
			return EStateTreeRunStatus::Failed;
		}
		if (IsBossSpiderDecisionDebugEnabled())
		{
			UE_LOG(LogTemp, Warning,
				TEXT("[BossSpiderDecision] PatternCommitted Pattern=%s Distance=%.1f"),
				*InstanceData.PatternId.ToString(),
				GetStateTreeTaskSurfaceDistance2D(InstanceData.CombatComponent->GetOwner(), Target));
		}

		InstanceData.bRequestStarted = true;
	}

	return InstanceData.CombatComponent->IsPatternAttackActive()
		? EStateTreeRunStatus::Running
		: EStateTreeRunStatus::Succeeded;
}

void FASMonsterRequestPatternByIdTask::ExitState(FStateTreeExecutionContext& Context,
	const FStateTreeTransitionResult& Transition) const
{
	FInstanceDataType& InstanceData = Context.GetInstanceData(*this);
	if (IsValid(InstanceData.CombatComponent))
	{
		InstanceData.CombatComponent->SetPatternFacingPreparationActive(false);
	}
}

EStateTreeRunStatus FASEliteSelectPatternTask::EnterState(FStateTreeExecutionContext& Context,
	const FStateTreeTransitionResult& Transition) const
{
	FInstanceDataType& InstanceData = Context.GetInstanceData(*this);
	const UASMonsterCombatComponent* Combat = InstanceData.CombatComponent;
	const UASMonsterTargetingComponent* Targeting = InstanceData.TargetingComponent;
	InstanceData.SelectedPatternId = IsValid(Combat) && IsValid(Targeting)
		? Combat->SelectElitePattern(Targeting->GetTargetActor())
		: FGameplayTag();

	// 같은 상태의 Request Task가 실행과 상태 완료를 맡는다.
	return EStateTreeRunStatus::Running;
}

EStateTreeRunStatus FASBossSpiderSelectExecutablePatternTask::EnterState(
	FStateTreeExecutionContext& Context, const FStateTreeTransitionResult& Transition) const
{
	FInstanceDataType& InstanceData = Context.GetInstanceData(*this);
	InstanceData.SelectedPatternId = FGameplayTag();

	if (!IsValid(InstanceData.Monster))
	{
		InstanceData.Monster = ResolveMonster(Context);
	}
	if (IsValid(InstanceData.Monster))
	{
		if (!IsValid(InstanceData.CombatComponent))
		{
			InstanceData.CombatComponent = InstanceData.Monster->GetCombatComponent();
		}
		if (!IsValid(InstanceData.TargetingComponent))
		{
			InstanceData.TargetingComponent = InstanceData.Monster->GetTargetingComponent();
		}
	}

	if (!IsValid(InstanceData.Monster) || !InstanceData.Monster->HasAuthority()
		|| !IsServerComponent(InstanceData.CombatComponent))
	{
		return EStateTreeRunStatus::Failed;
	}

	AActor* Target = ResolvePatternRequestTarget(InstanceData.TargetActor, InstanceData.TargetingComponent);
	const UASMonsterDefinition* Definition = InstanceData.Monster->GetMonsterDefinition();
	FASResolvedMonsterPatternSet ResolvedSet;
	const FASBossSpiderStateTreeConfig* Config = IsValid(Target) && Definition && Definition->PatternSet
		&& Definition->PatternSet->ResolvePatternSet(ResolvedSet)
		? ResolvedSet.SelectionPolicyConfig.GetPtr<FASBossSpiderStateTreeConfig>()
		: nullptr;
	if (!Config)
	{
		return EStateTreeRunStatus::Failed;
	}

	InstanceData.ResolvedMaxFacingDuration = FMath::Max(0.05f, Config->MaxFacingDuration);
	if (Config->CloseEscapePatternId.IsValid()
		&& InstanceData.CombatComponent->IsCloseEscapeReady()
		&& InstanceData.CombatComponent->CanRequestPatternById(Config->CloseEscapePatternId, Target))
	{
		InstanceData.SelectedPatternId = Config->CloseEscapePatternId;
		++InstanceData.SelectionSerial;
		if (IsBossSpiderDecisionDebugEnabled())
		{
			UE_LOG(LogTemp, Warning,
				TEXT("[BossSpiderDecision] PatternSelected Pattern=%s Distance=%.1f Serial=%u"),
				*InstanceData.SelectedPatternId.ToString(),
				GetStateTreeTaskSurfaceDistance2D(InstanceData.Monster, Target),
				InstanceData.SelectionSerial);
		}
		return EStateTreeRunStatus::Succeeded;
	}

	FGameplayTag SelectedGeneralPattern;
	const FGameplayTag LockedPattern = InstanceData.CombatComponent->GetDebugLockedPatternId();
	if (LockedPattern.IsValid())
	{
		// CaptureCharge is requested by the trap event. CloseEscape is handled by the pressure check above.
		if (LockedPattern != Config->CaptureChargePatternId && LockedPattern != Config->CloseEscapePatternId
			&& (LockedPattern != Config->EggSummonPatternId || !InstanceData.bHasActiveEggs)
			&& InstanceData.CombatComponent->CanRequestPatternById(LockedPattern, Target))
		{
			SelectedGeneralPattern = LockedPattern;
		}
	}
	else
	{
		TArray<FGameplayTag> GeneralPatternIds;
		GeneralPatternIds.Reserve(7);
		GeneralPatternIds.Add(Config->BasicMelee1PatternId);
		GeneralPatternIds.Add(Config->BasicMelee2PatternId);
		GeneralPatternIds.Add(Config->FanPatternId);
		GeneralPatternIds.Add(Config->ChargePatternId);
		GeneralPatternIds.Add(Config->WebTrapPatternId);
		GeneralPatternIds.Add(Config->CeilingSlamPatternId);
		if (!InstanceData.bHasActiveEggs)
		{
			GeneralPatternIds.Add(Config->EggSummonPatternId);
		}

		InstanceData.CombatComponent->SelectWeightedExecutablePattern(Target, GeneralPatternIds,
			InstanceData.LastStartedPatternId, InstanceData.PreviousStartedPatternId,
			Config->SamePatternRepeatMultiplier, Config->RecentPatternRepeatMultiplier,
			true, SelectedGeneralPattern);
	}
	if (SelectedGeneralPattern.IsValid())
	{
		InstanceData.SelectedPatternId = SelectedGeneralPattern;
		++InstanceData.SelectionSerial;
		if (IsBossSpiderDecisionDebugEnabled())
		{
			UE_LOG(LogTemp, Warning,
				TEXT("[BossSpiderDecision] PatternSelected Pattern=%s Distance=%.1f Serial=%u"),
				*InstanceData.SelectedPatternId.ToString(),
				GetStateTreeTaskSurfaceDistance2D(InstanceData.Monster, Target),
				InstanceData.SelectionSerial);
		}
		return EStateTreeRunStatus::Succeeded;
	}
	if (IsBossSpiderDecisionDebugEnabled())
	{
		UE_LOG(LogTemp, Warning,
			TEXT("[BossSpiderDecision] NoExecutablePattern Distance=%.1f Velocity=%.1f"),
			GetStateTreeTaskSurfaceDistance2D(InstanceData.Monster, Target),
			InstanceData.Monster->GetVelocity().Size2D());
	}

	return EStateTreeRunStatus::Failed;
}

EStateTreeRunStatus FASBossSpiderRequestCaptureChargeTask::EnterState(FStateTreeExecutionContext& Context,
	const FStateTreeTransitionResult& Transition) const
{
	FInstanceDataType& InstanceData = Context.GetInstanceData(*this);
	InstanceData.bRequestStarted = false;
	InstanceData.PreparationElapsedTime = 0.0f;
	return Tick(Context, 0.0f);
}

EStateTreeRunStatus FASBossSpiderRequestCaptureChargeTask::Tick(FStateTreeExecutionContext& Context,
	const float DeltaTime) const
{
	FInstanceDataType& InstanceData = Context.GetInstanceData(*this);
	if (!IsServerComponent(InstanceData.CombatComponent)
		|| !InstanceData.CaptureChargePatternId.IsValid()
		|| !IsValid(InstanceData.TargetActor)
		|| !IsValid(InstanceData.SourceTrap)
		|| !InstanceData.SourceTrap->IsCaptureActiveFor(InstanceData.TargetActor))
	{
		return EStateTreeRunStatus::Failed;
	}

	const UAbilitySystemComponent* TargetASC =
		UAbilitySystemBlueprintLibrary::GetAbilitySystemComponent(InstanceData.TargetActor);
	if (!TargetASC || !TargetASC->HasMatchingGameplayTag(ASGameplayTags::State_WebBound))
	{
		return EStateTreeRunStatus::Failed;
	}

	if (!InstanceData.bRequestStarted)
	{
		const FGameplayTag LockedPattern = InstanceData.CombatComponent->GetDebugLockedPatternId();
		if (LockedPattern.IsValid() && LockedPattern != InstanceData.CaptureChargePatternId)
		{
			return EStateTreeRunStatus::Failed;
		}

		InstanceData.PreparationElapsedTime += FMath::Max(0.0f, DeltaTime);
		if (InstanceData.PreparationElapsedTime >= FMath::Max(0.05f, InstanceData.MaxPreparationDuration))
		{
			return EStateTreeRunStatus::Failed;
		}

		if (!InstanceData.CombatComponent->TryRequestPatternAttackById(
			InstanceData.CaptureChargePatternId, InstanceData.TargetActor))
		{
			// 현재 다른 패턴/공용 후딜/사거리 조건 때문에 거절된 경우 Payload를 유지하고 재시도한다.
			return EStateTreeRunStatus::Running;
		}
		InstanceData.bRequestStarted = true;
	}

	return InstanceData.CombatComponent->IsPatternAttackActive()
		? EStateTreeRunStatus::Running
		: EStateTreeRunStatus::Succeeded;
}

EStateTreeRunStatus FASMonsterMoveIntoPatternRangeTask::EnterState(FStateTreeExecutionContext& Context,
	const FStateTreeTransitionResult& Transition) const
{
	FInstanceDataType& InstanceData = Context.GetInstanceData(*this);
	InstanceData.TimeSinceMoveRequest = TNumericLimits<float>::Max();
	InstanceData.TimeWithoutProgress = 0.0f;
	InstanceData.LastDistanceToDesiredRange = TNumericLimits<float>::Max();
	InstanceData.bMovementModeInitialized = false;
	InstanceData.bRetreating = false;
	InstanceData.ElapsedTime = 0.0f;
	InstanceData.TotalTravelDistance = 0.0f;
	InstanceData.LastLocation = FVector::ZeroVector;
	InstanceData.bHasLastLocation = false;
	return Tick(Context, 0.0f);
}

EStateTreeRunStatus FASMonsterMoveIntoPatternRangeTask::Tick(FStateTreeExecutionContext& Context,
	const float DeltaTime) const
{
	FInstanceDataType& InstanceData = Context.GetInstanceData(*this);
	if (!IsValid(InstanceData.MonsterController))
	{
		InstanceData.MonsterController = ResolveMonsterController(Context);
	}
	if (!IsValid(InstanceData.CombatComponent) || !IsValid(InstanceData.TargetingComponent))
	{
		if (AASMonsterCharacter* Monster = ResolveMonster(Context))
		{
			InstanceData.CombatComponent = Monster->GetCombatComponent();
			InstanceData.TargetingComponent = Monster->GetTargetingComponent();
		}
	}

	if (!IsValid(InstanceData.MonsterController) || !InstanceData.MonsterController->HasAuthority()
		|| !IsServerComponent(InstanceData.CombatComponent) || !InstanceData.PatternId.IsValid())
	{
		return EStateTreeRunStatus::Failed;
	}

	AActor* Target = ResolvePatternRequestTarget(InstanceData.TargetActor, InstanceData.TargetingComponent);
	if (!IsValid(Target))
	{
		return EStateTreeRunStatus::Failed;
	}
	if (!InstanceData.CombatComponent->CanPreparePatternById(InstanceData.PatternId, Target))
	{
		// 접근 중 패턴이 더 이상 준비 가능하지 않으면 선택을 해제하고 상위 판단으로 복귀한다.
		return EStateTreeRunStatus::Failed;
	}

	float MinRange = 0.0f;
	float MaxRange = 0.0f;
	if (!InstanceData.CombatComponent->TryGetPatternRangeById(InstanceData.PatternId, MinRange, MaxRange))
	{
		return EStateTreeRunStatus::Failed;
	}

	APawn* MonsterPawn = InstanceData.MonsterController->GetPawn();
	if (!IsValid(MonsterPawn))
	{
		return EStateTreeRunStatus::Failed;
	}

	const float SafeDeltaTime = FMath::Max(0.0f, DeltaTime);
	InstanceData.ElapsedTime += SafeDeltaTime;
	const FVector CurrentLocation = MonsterPawn->GetActorLocation();
	if (InstanceData.bHasLastLocation)
	{
		InstanceData.TotalTravelDistance += FVector::Dist2D(CurrentLocation, InstanceData.LastLocation);
	}
	else
	{
		InstanceData.bHasLastLocation = true;
	}
	InstanceData.LastLocation = CurrentLocation;
	if (InstanceData.ElapsedTime >= FMath::Max(0.05f, InstanceData.MaxTotalDuration)
		|| InstanceData.TotalTravelDistance >= FMath::Max(1.0f, InstanceData.MaxTravelDistance))
	{
		return EStateTreeRunStatus::Failed;
	}

	const float SurfaceDistance = GetStateTreeTaskSurfaceDistance2D(MonsterPawn, Target);
	const float HalfRangeWidth = FMath::Max(0.0f, MaxRange - MinRange) * 0.5f;
	const float DesiredMinRange = MinRange
		+ FMath::Min(FMath::Max(0.0f, InstanceData.RetreatPadding), HalfRangeWidth);
	const float DesiredMaxRange = MaxRange
		- FMath::Min(FMath::Max(0.0f, InstanceData.ApproachPadding), HalfRangeWidth);

	if (!InstanceData.bMovementModeInitialized)
	{
		if (SurfaceDistance >= MinRange && SurfaceDistance <= MaxRange)
		{
			InstanceData.MonsterController->StopMovement();
			InstanceData.MonsterController->ClearCombatFocus();
			return EStateTreeRunStatus::Succeeded;
		}

		InstanceData.bRetreating = SurfaceDistance < MinRange;
		InstanceData.bMovementModeInitialized = true;
	}
	else if (InstanceData.bRetreating && SurfaceDistance > MaxRange)
	{
		InstanceData.bRetreating = false;
		InstanceData.LastDistanceToDesiredRange = TNumericLimits<float>::Max();
	}
	else if (!InstanceData.bRetreating && SurfaceDistance < MinRange)
	{
		InstanceData.bRetreating = true;
		InstanceData.LastDistanceToDesiredRange = TNumericLimits<float>::Max();
	}

	const bool bReachedDesiredRange = InstanceData.bRetreating
		? SurfaceDistance >= DesiredMinRange && SurfaceDistance <= MaxRange
		: SurfaceDistance <= DesiredMaxRange && SurfaceDistance >= MinRange;
	if (bReachedDesiredRange)
	{
		InstanceData.MonsterController->StopMovement();
		InstanceData.MonsterController->ClearCombatFocus();
		return EStateTreeRunStatus::Succeeded;
	}

	const float DistanceToDesiredRange = InstanceData.bRetreating
		? FMath::Max(0.0f, DesiredMinRange - SurfaceDistance)
		: FMath::Max(0.0f, SurfaceDistance - DesiredMaxRange);
	if (InstanceData.LastDistanceToDesiredRange == TNumericLimits<float>::Max()
		|| DistanceToDesiredRange <= InstanceData.LastDistanceToDesiredRange
			- FMath::Max(0.1f, InstanceData.ProgressTolerance))
	{
		InstanceData.LastDistanceToDesiredRange = DistanceToDesiredRange;
		InstanceData.TimeWithoutProgress = 0.0f;
	}
	else
	{
		InstanceData.TimeWithoutProgress += DeltaTime;
		if (InstanceData.TimeWithoutProgress >= FMath::Max(0.1f, InstanceData.MoveTimeout))
		{
			return EStateTreeRunStatus::Failed;
		}
	}

	InstanceData.TimeSinceMoveRequest += DeltaTime;
	if (InstanceData.TimeSinceMoveRequest >= FMath::Max(0.05f, InstanceData.RepathInterval))
	{
		InstanceData.TimeSinceMoveRequest = 0.0f;
		if (InstanceData.bRetreating)
		{
			FVector RetreatDirection = (MonsterPawn->GetActorLocation() - Target->GetActorLocation()).GetSafeNormal2D();
			if (RetreatDirection.IsNearlyZero())
			{
				RetreatDirection = -MonsterPawn->GetActorForwardVector().GetSafeNormal2D();
			}

			const float RetreatGoalRange = FMath::Min(MaxRange,
				DesiredMinRange + FMath::Max(0.0f, InstanceData.PathArrivalPadding));
			const float DesiredCenterDistance = GetStateTreeTaskCenterDistanceForSurfaceRange(
				MonsterPawn, Target, RetreatGoalRange);
			FVector RetreatLocation = Target->GetActorLocation() + RetreatDirection * DesiredCenterDistance;
			RetreatLocation.Z = MonsterPawn->GetActorLocation().Z;
			InstanceData.MonsterController->SetCombatFocus(Target);
			InstanceData.MonsterController->MoveToLocation(RetreatLocation, 25.0f, false);
		}
		else
		{
			InstanceData.MonsterController->ClearCombatFocus();
			const float ApproachGoalRange = FMath::Max(MinRange,
				DesiredMaxRange - FMath::Max(0.0f, InstanceData.PathArrivalPadding));
			InstanceData.MonsterController->MoveToActor(Target, FMath::Max(1.0f, ApproachGoalRange));
		}
	}
	return EStateTreeRunStatus::Running;
}

void FASMonsterMoveIntoPatternRangeTask::ExitState(FStateTreeExecutionContext& Context,
	const FStateTreeTransitionResult& Transition) const
{
	if (AASMonsterAIController* Controller = Context.GetInstanceData(*this).MonsterController)
	{
		Controller->StopMovement();
		Controller->ClearCombatFocus();
	}
}

EStateTreeRunStatus FASBossSpiderTacticalMovementTask::EnterState(FStateTreeExecutionContext& Context,
	const FStateTreeTransitionResult& Transition) const
{
	FInstanceDataType& InstanceData = Context.GetInstanceData(*this);
	InstanceData.bPreserveMovementOnExit = false;
	if (!IsValid(InstanceData.Monster))
	{
		InstanceData.Monster = ResolveMonster(Context);
	}
	if (!IsValid(InstanceData.MonsterController))
	{
		InstanceData.MonsterController = ResolveMonsterController(Context);
	}
	if (!IsValid(InstanceData.TargetingComponent) && IsValid(InstanceData.Monster))
	{
		InstanceData.TargetingComponent = InstanceData.Monster->GetTargetingComponent();
	}

	AActor* Target = ResolvePatternRequestTarget(InstanceData.TargetActor, InstanceData.TargetingComponent);
	const UASMonsterDefinition* Definition = IsValid(InstanceData.Monster)
		? InstanceData.Monster->GetMonsterDefinition() : nullptr;
	FASResolvedMonsterPatternSet ResolvedSet;
	const FASBossSpiderStateTreeConfig* Config = Definition && Definition->PatternSet
		&& Definition->PatternSet->ResolvePatternSet(ResolvedSet)
		? ResolvedSet.SelectionPolicyConfig.GetPtr<FASBossSpiderStateTreeConfig>()
		: nullptr;
	if (!Config || !IsValid(Target) || !IsValid(InstanceData.Monster)
		|| !InstanceData.Monster->HasAuthority() || !IsValid(InstanceData.MonsterController))
	{
		return EStateTreeRunStatus::Failed;
	}

	UASMonsterCombatComponent* CombatComponent = InstanceData.Monster->GetCombatComponent();
	if (!IsValid(CombatComponent))
	{
		return EStateTreeRunStatus::Failed;
	}

	const FASBossSpiderTacticalMovementConfig& Movement = Config->TacticalMovement;
	InstanceData.ResolvedCloseExitDistance = FMath::Max(0.0f, Movement.CloseExitDistance);
	InstanceData.ResolvedFarExitDistance = FMath::Max(InstanceData.ResolvedCloseExitDistance,
		Movement.FarExitDistance);
	InstanceData.ResolvedMaxDuration = FMath::Max(0.05f, Movement.MaxDuration);
	InstanceData.ResolvedMaxTravelDistance = FMath::Max(1.0f, Movement.MaxTravelDistance);
	InstanceData.ResolvedRepathInterval = FMath::Max(0.05f, Movement.RepathInterval);
	InstanceData.ResolvedNoProgressTimeout = FMath::Max(0.05f, Movement.NoProgressTimeout);
	InstanceData.ResolvedDisengageCooldown = FMath::Max(0.0f, Movement.DisengageCooldown);
	InstanceData.ResolvedMaxConsecutiveSameMove = FMath::Max(1, Movement.MaxConsecutiveSameMove);
	InstanceData.ResolvedStrafeDistance = FMath::Max(0.0f, Movement.StrafeDistance);
	InstanceData.ResolvedAcceptanceRadius = FMath::Max(1.0f, Movement.AcceptanceRadius);

	const float SurfaceDistance = GetStateTreeTaskSurfaceDistance2D(InstanceData.Monster, Target);
	const UWorld* World = InstanceData.Monster->GetWorld();
	const double CurrentTime = World ? World->GetTimeSeconds() : 0.0;
	EASMonsterTacticalMoveMode PreparedPatternMoveMode = EASMonsterTacticalMoveMode::None;
	float PreparedPatternGoalDistance = 0.0f;
	const bool bUsingPreparedPatternGoal = ResolvePreparedPatternMovementGoal(*Config,
		*CombatComponent, *Target, SurfaceDistance, InstanceData.ResolvedAcceptanceRadius,
		PreparedPatternMoveMode, PreparedPatternGoalDistance);
	if (PreparedPatternMoveMode == EASMonsterTacticalMoveMode::Approach)
	{
		InstanceData.ResolvedFarExitDistance = PreparedPatternGoalDistance;
	}
	else if (PreparedPatternMoveMode == EASMonsterTacticalMoveMode::Disengage)
	{
		InstanceData.ResolvedCloseExitDistance = PreparedPatternGoalDistance;
	}

	uint8 LastMoveModeValue = static_cast<uint8>(EASMonsterTacticalMoveMode::None);
	int32 ConsecutiveSameMoveCount = 0;
	double NextDisengageAllowedTime = 0.0;
	CombatComponent->GetTacticalMovementHistory(LastMoveModeValue,
		ConsecutiveSameMoveCount, NextDisengageAllowedTime);
	const bool bHasValidLastMoveMode = LastMoveModeValue
		<= static_cast<uint8>(EASMonsterTacticalMoveMode::Hold);
	const EASMonsterTacticalMoveMode LastMoveMode = bHasValidLastMoveMode
		? static_cast<EASMonsterTacticalMoveMode>(LastMoveModeValue)
		: EASMonsterTacticalMoveMode::None;
	EASMonsterTacticalMoveMode DesiredMode = EASMonsterTacticalMoveMode::Strafe;
	if (bUsingPreparedPatternGoal)
	{
		DesiredMode = PreparedPatternMoveMode;
	}
	else if (SurfaceDistance < FMath::Max(0.0f, Movement.CloseEnterDistance))
	{
		const bool bDisengageCoolingDown = CurrentTime < NextDisengageAllowedTime;
		const bool bReachedConsecutiveLimit = LastMoveMode
			== EASMonsterTacticalMoveMode::Disengage
			&& ConsecutiveSameMoveCount >= InstanceData.ResolvedMaxConsecutiveSameMove;
		DesiredMode = !bDisengageCoolingDown && !bReachedConsecutiveLimit
			? EASMonsterTacticalMoveMode::Disengage
			: (InstanceData.ResolvedStrafeDistance > 0.0f
				? EASMonsterTacticalMoveMode::Strafe : EASMonsterTacticalMoveMode::Hold);
	}
	else if (SurfaceDistance > FMath::Max(InstanceData.ResolvedFarExitDistance,
		Movement.FarEnterDistance))
	{
		DesiredMode = EASMonsterTacticalMoveMode::Approach;
	}
	else if (InstanceData.ResolvedStrafeDistance <= 0.0f)
	{
		DesiredMode = EASMonsterTacticalMoveMode::Hold;
	}

	if (!bUsingPreparedPatternGoal && DesiredMode == LastMoveMode
		&& ConsecutiveSameMoveCount >= InstanceData.ResolvedMaxConsecutiveSameMove)
	{
		DesiredMode = DesiredMode == EASMonsterTacticalMoveMode::Strafe
			? EASMonsterTacticalMoveMode::Hold
			: (InstanceData.ResolvedStrafeDistance > 0.0f
				? EASMonsterTacticalMoveMode::Strafe : EASMonsterTacticalMoveMode::Hold);
	}

	InstanceData.ResolvedMode = DesiredMode;
	InstanceData.bMoveRequestIssued = DesiredMode == LastMoveMode
		&& InstanceData.MonsterController->GetMoveStatus() == EPathFollowingStatus::Moving;
	double UpdatedNextDisengageAllowedTime = NextDisengageAllowedTime;
	if (DesiredMode == EASMonsterTacticalMoveMode::Disengage)
	{
		UpdatedNextDisengageAllowedTime = CurrentTime + InstanceData.ResolvedDisengageCooldown;
	}
	CombatComponent->RecordTacticalMovement(static_cast<uint8>(DesiredMode),
		UpdatedNextDisengageAllowedTime);
	if (IsBossSpiderDecisionDebugEnabled())
	{
		UE_LOG(LogTemp, Warning,
			TEXT("[BossSpiderDecision] TacticalEnter Mode=%s Last=%s Count=%d PreparedGoal=%d Distance=%.1f Goal=%.1f MoveStatus=%d Velocity=%.1f"),
			GetTacticalMoveModeName(DesiredMode), GetTacticalMoveModeName(LastMoveMode),
			ConsecutiveSameMoveCount, bUsingPreparedPatternGoal ? 1 : 0,
			SurfaceDistance,
			DesiredMode == EASMonsterTacticalMoveMode::Disengage
				? InstanceData.ResolvedCloseExitDistance : InstanceData.ResolvedFarExitDistance,
			static_cast<int32>(InstanceData.MonsterController->GetMoveStatus()),
			InstanceData.Monster->GetVelocity().Size2D());
	}

	InstanceData.ElapsedTime = 0.0f;
	InstanceData.TotalTravelDistance = 0.0f;
	InstanceData.TimeWithoutProgress = 0.0f;
	InstanceData.BestDistanceToGoal = TNumericLimits<float>::Max();
	InstanceData.TimeSinceMoveRequest = TNumericLimits<float>::Max();
	InstanceData.StrafeDirectionSign = FMath::RandBool() ? 1.0f : -1.0f;
	InstanceData.LastLocation = InstanceData.Monster->GetActorLocation();
	if (DesiredMode == EASMonsterTacticalMoveMode::Hold)
	{
		InstanceData.MonsterController->StopMovement();
	}
	InstanceData.MonsterController->SetCombatFocus(Target);
	return Tick(Context, 0.0f);
}

EStateTreeRunStatus FASBossSpiderTacticalMovementTask::Tick(FStateTreeExecutionContext& Context,
	const float DeltaTime) const
{
	FInstanceDataType& InstanceData = Context.GetInstanceData(*this);
	AASMonsterCharacter* Monster = InstanceData.Monster;
	AASMonsterAIController* Controller = InstanceData.MonsterController;
	AActor* Target = ResolvePatternRequestTarget(InstanceData.TargetActor, InstanceData.TargetingComponent);
	if (!IsValid(Monster) || Monster->IsDead() || !Monster->HasAuthority()
		|| !IsValid(Controller) || !IsValid(Target))
	{
		return EStateTreeRunStatus::Failed;
	}

	const float SafeDeltaTime = FMath::Max(0.0f, DeltaTime);
	InstanceData.ElapsedTime += SafeDeltaTime;
	const FVector MonsterLocation = Monster->GetActorLocation();
	InstanceData.TotalTravelDistance += FVector::Dist2D(MonsterLocation, InstanceData.LastLocation);
	InstanceData.LastLocation = MonsterLocation;
	const float SurfaceDistance = GetStateTreeTaskSurfaceDistance2D(Monster, Target);
	float DistanceToGoal = 0.0f;
	bool bReachedMovementGoal = false;
	if (InstanceData.ResolvedMode == EASMonsterTacticalMoveMode::Approach)
	{
		if (SurfaceDistance <= InstanceData.ResolvedFarExitDistance)
		{
			bReachedMovementGoal = true;
		}
		DistanceToGoal = SurfaceDistance - InstanceData.ResolvedFarExitDistance;
	}
	else if (InstanceData.ResolvedMode == EASMonsterTacticalMoveMode::Disengage)
	{
		if (SurfaceDistance >= InstanceData.ResolvedCloseExitDistance)
		{
			bReachedMovementGoal = true;
		}
		DistanceToGoal = InstanceData.ResolvedCloseExitDistance - SurfaceDistance;
	}
	if (bReachedMovementGoal)
	{
		if (IsBossSpiderDecisionDebugEnabled())
		{
			UE_LOG(LogTemp, Warning,
				TEXT("[BossSpiderDecision] TacticalComplete Reason=ReachedGoal Mode=%s Distance=%.1f Goal=%.1f Velocity=%.1f"),
				GetTacticalMoveModeName(InstanceData.ResolvedMode), SurfaceDistance,
				InstanceData.ResolvedMode == EASMonsterTacticalMoveMode::Disengage
					? InstanceData.ResolvedCloseExitDistance : InstanceData.ResolvedFarExitDistance,
				Monster->GetVelocity().Size2D());
		}
		return EStateTreeRunStatus::Succeeded;
	}

	if (InstanceData.ElapsedTime >= InstanceData.ResolvedMaxDuration
		|| InstanceData.TotalTravelDistance >= InstanceData.ResolvedMaxTravelDistance)
	{
		InstanceData.bPreserveMovementOnExit =
			InstanceData.ResolvedMode == EASMonsterTacticalMoveMode::Approach
			|| InstanceData.ResolvedMode == EASMonsterTacticalMoveMode::Disengage
			|| InstanceData.ResolvedMode == EASMonsterTacticalMoveMode::Strafe;
		if (IsBossSpiderDecisionDebugEnabled())
		{
			UE_LOG(LogTemp, Warning,
				TEXT("[BossSpiderDecision] TacticalComplete Reason=Budget Mode=%s Elapsed=%.3f Travel=%.1f Preserve=%d Velocity=%.1f"),
				GetTacticalMoveModeName(InstanceData.ResolvedMode), InstanceData.ElapsedTime,
				InstanceData.TotalTravelDistance, InstanceData.bPreserveMovementOnExit ? 1 : 0,
				Monster->GetVelocity().Size2D());
		}
		return EStateTreeRunStatus::Succeeded;
	}

	if (InstanceData.ResolvedMode == EASMonsterTacticalMoveMode::Approach
		|| InstanceData.ResolvedMode == EASMonsterTacticalMoveMode::Disengage)
	{
		if (InstanceData.BestDistanceToGoal == TNumericLimits<float>::Max()
			|| DistanceToGoal <= InstanceData.BestDistanceToGoal - 5.0f)
		{
			InstanceData.BestDistanceToGoal = DistanceToGoal;
			InstanceData.TimeWithoutProgress = 0.0f;
		}
		else
		{
			InstanceData.TimeWithoutProgress += SafeDeltaTime;
			if (InstanceData.TimeWithoutProgress >= InstanceData.ResolvedNoProgressTimeout)
			{
				// 움직이는 Target이 보스보다 빠르면 목표 거리와의 차이는 줄지 않아도
				// MoveToActor 자체는 정상 실행 중일 수 있다. 이 경우 판단만 다시 하고
				// PathFollowing을 보존해야 Walk/Idle이 주기적으로 끊기지 않는다.
				InstanceData.bPreserveMovementOnExit =
					Controller->GetMoveStatus() == EPathFollowingStatus::Moving
					&& InstanceData.ResolvedMode != EASMonsterTacticalMoveMode::Hold;
				if (IsBossSpiderDecisionDebugEnabled())
				{
					UE_LOG(LogTemp, Warning,
						TEXT("[BossSpiderDecision] TacticalComplete Reason=NoProgress Mode=%s NoProgress=%.3f Distance=%.1f Goal=%.1f Preserve=%d Velocity=%.1f"),
						GetTacticalMoveModeName(InstanceData.ResolvedMode), InstanceData.TimeWithoutProgress,
						SurfaceDistance,
						InstanceData.ResolvedMode == EASMonsterTacticalMoveMode::Disengage
							? InstanceData.ResolvedCloseExitDistance : InstanceData.ResolvedFarExitDistance,
						InstanceData.bPreserveMovementOnExit ? 1 : 0,
						Monster->GetVelocity().Size2D());
				}
				return EStateTreeRunStatus::Succeeded;
			}
		}
	}

	Controller->SetCombatFocus(Target);
	if (InstanceData.ResolvedMode == EASMonsterTacticalMoveMode::Hold)
	{
		return EStateTreeRunStatus::Running;
	}

	InstanceData.TimeSinceMoveRequest += SafeDeltaTime;
	if (InstanceData.ResolvedMode == EASMonsterTacticalMoveMode::Approach)
	{
		// MoveToActor가 움직이는 Target의 위치를 PathFollowing 내부에서 계속 관찰한다.
		// 같은 좌표 요청을 주기적으로 교체하지 않아 가감속과 Walk/Idle 전환이 끊기지 않는다.
		if (InstanceData.bMoveRequestIssued
			&& Controller->GetMoveStatus() == EPathFollowingStatus::Moving)
		{
			return EStateTreeRunStatus::Running;
		}
		if (InstanceData.TimeSinceMoveRequest < InstanceData.ResolvedRepathInterval)
		{
			return EStateTreeRunStatus::Running;
		}

		InstanceData.TimeSinceMoveRequest = 0.0f;
		const EPathFollowingRequestResult::Type MoveResult = Controller->MoveToActor(
			Target, FMath::Max(1.0f, InstanceData.ResolvedFarExitDistance));
		InstanceData.bMoveRequestIssued = MoveResult != EPathFollowingRequestResult::Failed;
		if (IsBossSpiderDecisionDebugEnabled())
		{
			UE_LOG(LogTemp, Warning,
				TEXT("[BossSpiderDecision] MoveIssued Mode=Approach Result=%d Distance=%.1f Goal=%.1f"),
				static_cast<int32>(MoveResult), SurfaceDistance, InstanceData.ResolvedFarExitDistance);
		}
		return EStateTreeRunStatus::Running;
	}

	if (InstanceData.TimeSinceMoveRequest < InstanceData.ResolvedRepathInterval)
	{
		return EStateTreeRunStatus::Running;
	}
	InstanceData.TimeSinceMoveRequest = 0.0f;

	const FVector TargetLocation = Target->GetActorLocation();
	FVector RadialDirection = (MonsterLocation - TargetLocation).GetSafeNormal2D();
	if (RadialDirection.IsNearlyZero())
	{
		RadialDirection = -Monster->GetActorForwardVector().GetSafeNormal2D();
	}

	FVector DesiredLocation = MonsterLocation;
	if (InstanceData.ResolvedMode == EASMonsterTacticalMoveMode::Disengage)
	{
		const float DesiredCenterDistance = GetStateTreeTaskCenterDistanceForSurfaceRange(
			Monster, Target, InstanceData.ResolvedCloseExitDistance);
		DesiredLocation = TargetLocation + RadialDirection * DesiredCenterDistance;
	}
	else if (InstanceData.ResolvedMode == EASMonsterTacticalMoveMode::Strafe)
	{
		const float CurrentCenterDistance = FMath::Max(1.0f,
			FVector::Dist2D(MonsterLocation, TargetLocation));
		const FVector TangentDirection(-RadialDirection.Y, RadialDirection.X, 0.0f);
		const float TangentWeight = InstanceData.ResolvedStrafeDistance / CurrentCenterDistance;
		const FVector DesiredDirection = (RadialDirection
			+ TangentDirection * InstanceData.StrafeDirectionSign * TangentWeight).GetSafeNormal2D();
		DesiredLocation = TargetLocation + DesiredDirection * CurrentCenterDistance;
	}
	DesiredLocation.Z = MonsterLocation.Z;

	const EPathFollowingRequestResult::Type MoveResult = Controller->MoveToLocation(
		DesiredLocation, InstanceData.ResolvedAcceptanceRadius, false);
	InstanceData.bMoveRequestIssued = MoveResult != EPathFollowingRequestResult::Failed;
	if (MoveResult == EPathFollowingRequestResult::Failed
		&& InstanceData.ResolvedMode == EASMonsterTacticalMoveMode::Strafe)
	{
		InstanceData.StrafeDirectionSign *= -1.0f;
	}
	return EStateTreeRunStatus::Running;
}

void FASBossSpiderTacticalMovementTask::ExitState(FStateTreeExecutionContext& Context,
	const FStateTreeTransitionResult& Transition) const
{
	FInstanceDataType& InstanceData = Context.GetInstanceData(*this);
	if (AASMonsterAIController* Controller = InstanceData.MonsterController)
	{
		if (InstanceData.bPreserveMovementOnExit)
		{
			if (IsBossSpiderDecisionDebugEnabled())
			{
				UE_LOG(LogTemp, Warning,
					TEXT("[BossSpiderDecision] TacticalExit Action=Preserve Mode=%s MoveStatus=%d Velocity=%.1f"),
					GetTacticalMoveModeName(InstanceData.ResolvedMode),
					static_cast<int32>(Controller->GetMoveStatus()),
					InstanceData.Monster ? InstanceData.Monster->GetVelocity().Size2D() : 0.0f);
			}
			return;
		}
		if (IsBossSpiderDecisionDebugEnabled())
		{
			UE_LOG(LogTemp, Warning,
				TEXT("[BossSpiderDecision] TacticalExit Action=Stop Mode=%s MoveStatus=%d Velocity=%.1f"),
				GetTacticalMoveModeName(InstanceData.ResolvedMode),
				static_cast<int32>(Controller->GetMoveStatus()),
				InstanceData.Monster ? InstanceData.Monster->GetVelocity().Size2D() : 0.0f);
		}
		Controller->StopMovement();
		Controller->ClearCombatFocus();
	}
}

EStateTreeRunStatus FASMonsterCombatRepositionTask::EnterState(FStateTreeExecutionContext& Context,
	const FStateTreeTransitionResult& Transition) const
{
	FInstanceDataType& InstanceData = Context.GetInstanceData(*this);
	if (!IsValid(InstanceData.MonsterController))
	{
		InstanceData.MonsterController = ResolveMonsterController(Context);
	}
	if (!IsValid(InstanceData.TargetingComponent))
	{
		if (AASMonsterCharacter* Monster = ResolveMonster(Context))
		{
			InstanceData.TargetingComponent = Monster->GetTargetingComponent();
		}
	}

	AASMonsterCharacter* Monster = InstanceData.MonsterController
		? Cast<AASMonsterCharacter>(InstanceData.MonsterController->GetPawn())
		: nullptr;
	AActor* Target = ResolvePatternRequestTarget(InstanceData.TargetActor, InstanceData.TargetingComponent);
	if (!IsValid(Monster) || !IsValid(Target) || !InstanceData.MonsterController->HasAuthority())
	{
		return EStateTreeRunStatus::Failed;
	}

	const UASMonsterDefinition* Definition = Monster->GetMonsterDefinition();
	const float CurrentDistance = GetStateTreeTaskSurfaceDistance2D(Monster, Target);
	const float PreferredDistance = Definition
		? FMath::Max(1.0f, Definition->PreferredCombatDistance > 0.0f
			? Definition->PreferredCombatDistance : Definition->AttackRange)
		: 1.0f;
	const float RetreatDistance = Definition ? FMath::Max(0.0f, Definition->RetreatDistance) : 0.0f;
	if (RetreatDistance > 0.0f && CurrentDistance < RetreatDistance)
	{
		InstanceData.Mode = EASMonsterCombatRepositionMode::Retreat;
	}
	else if (CurrentDistance > PreferredDistance + FMath::Max(0.0f, InstanceData.DistanceTolerance))
	{
		InstanceData.Mode = EASMonsterCombatRepositionMode::Approach;
	}
	else
	{
		InstanceData.Mode = EASMonsterCombatRepositionMode::Strafe;
	}

	const float MinDuration = FMath::Max(0.0f, InstanceData.MinDuration);
	const float MaxDuration = FMath::Max(MinDuration, InstanceData.MaxDuration);
	InstanceData.ResolvedDuration = FMath::FRandRange(MinDuration, MaxDuration);
	InstanceData.ElapsedTime = 0.0f;
	InstanceData.TimeSinceMoveRequest = TNumericLimits<float>::Max();
	InstanceData.StrafeDirectionSign = FMath::RandBool() ? 1.0f : -1.0f;
	InstanceData.MonsterController->StopMovement();
	InstanceData.MonsterController->SetCombatFocus(Target);
	return Tick(Context, 0.0f);
}

EStateTreeRunStatus FASMonsterCombatRepositionTask::Tick(FStateTreeExecutionContext& Context,
	const float DeltaTime) const
{
	FInstanceDataType& InstanceData = Context.GetInstanceData(*this);
	AASMonsterAIController* Controller = InstanceData.MonsterController;
	AASMonsterCharacter* Monster = Controller ? Cast<AASMonsterCharacter>(Controller->GetPawn()) : nullptr;
	AActor* Target = ResolvePatternRequestTarget(InstanceData.TargetActor, InstanceData.TargetingComponent);
	if (!IsValid(Controller) || !Controller->HasAuthority() || !IsValid(Monster) || Monster->IsDead()
		|| !IsValid(Target))
	{
		return EStateTreeRunStatus::Failed;
	}

	InstanceData.ElapsedTime += FMath::Max(0.0f, DeltaTime);
	if (InstanceData.ElapsedTime >= InstanceData.ResolvedDuration)
	{
		return EStateTreeRunStatus::Succeeded;
	}

	Controller->SetCombatFocus(Target);
	InstanceData.TimeSinceMoveRequest += FMath::Max(0.0f, DeltaTime);
	if (InstanceData.TimeSinceMoveRequest < FMath::Max(0.05f, InstanceData.RepathInterval))
	{
		return EStateTreeRunStatus::Running;
	}
	InstanceData.TimeSinceMoveRequest = 0.0f;

	const UASMonsterDefinition* Definition = Monster->GetMonsterDefinition();
	const float PreferredDistance = Definition
		? FMath::Max(1.0f, Definition->PreferredCombatDistance > 0.0f
			? Definition->PreferredCombatDistance : Definition->AttackRange)
		: 1.0f;
	const float PreferredCenterDistance = GetStateTreeTaskCenterDistanceForSurfaceRange(
		Monster, Target, PreferredDistance);
	const FVector MonsterLocation = Monster->GetActorLocation();
	const FVector TargetLocation = Target->GetActorLocation();
	FVector RadialDirection = (MonsterLocation - TargetLocation).GetSafeNormal2D();
	if (RadialDirection.IsNearlyZero())
	{
		RadialDirection = -Monster->GetActorForwardVector().GetSafeNormal2D();
	}

	FVector DesiredLocation;
	if (InstanceData.Mode == EASMonsterCombatRepositionMode::Strafe)
	{
		const FVector TangentDirection(-RadialDirection.Y, RadialDirection.X, 0.0f);
		const float TangentWeight = FMath::Max(0.0f, InstanceData.StrafeDistance)
			/ FMath::Max(1.0f, PreferredCenterDistance);
		const FVector DesiredRadial = (RadialDirection
			+ TangentDirection * InstanceData.StrafeDirectionSign * TangentWeight).GetSafeNormal2D();
		DesiredLocation = TargetLocation + DesiredRadial * PreferredCenterDistance;
	}
	else
	{
		DesiredLocation = TargetLocation + RadialDirection * PreferredCenterDistance;
	}
	DesiredLocation.Z = MonsterLocation.Z;

	const EPathFollowingRequestResult::Type MoveResult = Controller->MoveToLocation(
		DesiredLocation, FMath::Max(1.0f, InstanceData.AcceptanceRadius), false);
	if (MoveResult == EPathFollowingRequestResult::Failed
		&& InstanceData.Mode == EASMonsterCombatRepositionMode::Strafe)
	{
		InstanceData.StrafeDirectionSign *= -1.0f;
	}
	return EStateTreeRunStatus::Running;
}

void FASMonsterCombatRepositionTask::ExitState(FStateTreeExecutionContext& Context,
	const FStateTreeTransitionResult& Transition) const
{
	if (AASMonsterAIController* Controller = Context.GetInstanceData(*this).MonsterController)
	{
		Controller->StopMovement();
		Controller->ClearCombatFocus();
	}
}
