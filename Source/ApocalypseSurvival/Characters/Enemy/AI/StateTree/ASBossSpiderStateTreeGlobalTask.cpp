#include "Characters/Enemy/AI/StateTree/ASBossSpiderStateTreeGlobalTask.h"

#include "Characters/Enemy/ASMonsterCharacter.h"
#include "Characters/Enemy/Components/ASMonsterCombatComponent.h"
#include "Characters/Enemy/Components/ASMonsterTargetingComponent.h"
#include "Characters/Enemy/Data/ASBossSpiderPatternSet.h"
#include "Characters/Enemy/Data/ASMonsterDefinition.h"
#include "Characters/Enemy/Data/ASMonsterPatternSet.h"
#include "Engine/World.h"
#include "GAS/ASAbilitySystemComponent.h"
#include "GAS/ASAbilityTags.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "StateTreeExecutionContext.h"

EStateTreeRunStatus FASBossSpiderContextGlobalTask::EnterState(FStateTreeExecutionContext& Context,
	const FStateTreeTransitionResult& Transition) const
{
	FInstanceDataType& InstanceData = Context.GetInstanceData(*this);
	AASMonsterCharacter* Monster = InstanceData.Monster;
	UASMonsterCombatComponent* Combat = InstanceData.CombatComponent;
	UASAbilitySystemComponent* ASC = InstanceData.AbilitySystemComponent;
	if (!IsValid(Monster) || !Monster->HasAuthority() || !IsValid(Combat) || !IsValid(ASC))
	{
		return EStateTreeRunStatus::Failed;
	}

	const UASMonsterDefinition* Definition = Monster->GetMonsterDefinition();
	FASResolvedMonsterPatternSet ResolvedSet;
	const FASBossSpiderStateTreeConfig* Config = Definition && Definition->PatternSet
		&& Definition->PatternSet->ResolvePatternSet(ResolvedSet)
		? ResolvedSet.SelectionPolicyConfig.GetPtr<FASBossSpiderStateTreeConfig>()
		: nullptr;
	if (!Config)
	{
		return EStateTreeRunStatus::Failed;
	}

	InstanceData.FanPatternId = Config->FanPatternId;
	InstanceData.ChargePatternId = Config->ChargePatternId;
	InstanceData.WebTrapPatternId = Config->WebTrapPatternId;
	InstanceData.EggSummonPatternId = Config->EggSummonPatternId;
	InstanceData.CeilingSlamPatternId = Config->CeilingSlamPatternId;
	InstanceData.CaptureChargePatternId = Config->CaptureChargePatternId;
	InstanceData.CloseEscapePatternId = Config->CloseEscapePatternId;
	InstanceData.DecisionInterval = FMath::Max(0.05f, Config->DecisionInterval);
	InstanceData.PhaseTwoHealthPercent = FMath::Clamp(Config->PhaseTwoHealthPercent, 0.0f, 1.0f);
	InstanceData.MajorPatternInterval = FMath::Max(0.0f, Config->MajorPatternInterval);
	InstanceData.WebTrapInterval = FMath::Max(0.0f, Config->WebTrapInterval);
	InstanceData.bPreferEggSummon = Config->bPreferEggSummonFirst;
	InstanceData.IdleTurnStartAngle = FMath::Clamp(Config->CombatFacing.IdleTurnStartAngle, 0.0f, 180.0f);
	InstanceData.IdleTurnStopAngle = FMath::Clamp(
		Config->CombatFacing.IdleTurnStopAngle, 0.0f, InstanceData.IdleTurnStartAngle);
	InstanceData.IdleTurnMaxYawRate = FMath::Max(1.0f, Config->CombatFacing.IdleTurnMaxYawRate);
	InstanceData.IdleTurnYawAcceleration = FMath::Max(1.0f, Config->CombatFacing.IdleTurnYawAcceleration);
	InstanceData.MinTurnCommitTime = FMath::Max(0.0f, Config->CombatFacing.MinTurnCommitTime);
	InstanceData.ReverseTurnThreshold = FMath::Clamp(
		Config->CombatFacing.ReverseTurnThreshold, InstanceData.IdleTurnStartAngle, 180.0f);
	InstanceData.MoveStartSpeed = FMath::Max(0.0f, Config->CombatFacing.MoveStartSpeed);
	InstanceData.MovingTurnRate = FMath::Max(1.0f, Config->CombatFacing.MovingTurnRate);
	ResetCombatFacingRuntime(InstanceData);
	Monster->SetManagedCombatFacingEnabled(true);
	Monster->SetManagedCombatFacingMovementMode(false, InstanceData.MovingTurnRate);
	InstanceData.bCloseEscapeConfigured = false;
	if (const FASMonsterPatternEntry* CloseEscapePattern =
		ResolvedSet.FindPattern(Config->CloseEscapePatternId))
	{
		if (const FASBossSpiderCloseEscapeConfig* CloseEscapeConfig =
			CloseEscapePattern->RuntimeConfig.GetPtr<FASBossSpiderCloseEscapeConfig>())
		{
			InstanceData.CloseEscapePressureEnterDistance =
				FMath::Max(0.0f, CloseEscapeConfig->PressureEnterDistance);
			InstanceData.CloseEscapePressureExitDistance = FMath::Max(
				InstanceData.CloseEscapePressureEnterDistance, CloseEscapeConfig->PressureExitDistance);
			InstanceData.CloseEscapeRequiredPressureDuration =
				FMath::Max(0.0f, CloseEscapeConfig->RequiredPressureDuration);
			InstanceData.CloseEscapeCooldown = FMath::Max(0.0f, CloseEscapeConfig->EscapeCooldown);
			InstanceData.bCloseEscapeConfigured = true;
		}
	}
	Combat->ResetCloseEscapePressure();
	InstanceData.LastObservedPatternStartSerial = Combat->GetPatternStartSerial();
	InstanceData.LastStartedPatternId = Combat->GetLastStartedPatternId();
	InstanceData.PreviousStartedPatternId = FGameplayTag();

	const UWorld* World = Monster->GetWorld();
	const double CurrentTime = World ? World->GetTimeSeconds() : 0.0;
	InstanceData.NextDecisionTime = CurrentTime;
	InstanceData.NextMajorPatternTime = CurrentTime + InstanceData.MajorPatternInterval;
	InstanceData.NextWebTrapTime = CurrentTime + InstanceData.WebTrapInterval;
	return UpdateContext(InstanceData, true) ? EStateTreeRunStatus::Running : EStateTreeRunStatus::Failed;
}

EStateTreeRunStatus FASBossSpiderContextGlobalTask::Tick(FStateTreeExecutionContext& Context,
	const float DeltaTime) const
{
	FInstanceDataType& InstanceData = Context.GetInstanceData(*this);
	return UpdateCombatFacing(InstanceData, DeltaTime)
		&& UpdateContext(InstanceData, false)
		? EStateTreeRunStatus::Running
		: EStateTreeRunStatus::Failed;
}

void FASBossSpiderContextGlobalTask::ExitState(FStateTreeExecutionContext& Context,
	const FStateTreeTransitionResult& Transition) const
{
	FInstanceDataType& InstanceData = Context.GetInstanceData(*this);
	if (IsValid(InstanceData.Monster))
	{
		InstanceData.Monster->SetManagedCombatFacingEnabled(false);
	}
	InstanceData = FInstanceDataType();
}

bool FASBossSpiderContextGlobalTask::UpdateCombatFacing(FInstanceDataType& InstanceData,
	const float DeltaTime) const
{
	AASMonsterCharacter* Monster = InstanceData.Monster;
	UASMonsterCombatComponent* Combat = InstanceData.CombatComponent;
	if (!IsValid(Monster) || !Monster->HasAuthority() || !IsValid(Combat))
	{
		return false;
	}

	const UCharacterMovementComponent* Movement = Monster->GetCharacterMovement();
	const float MovementSpeed = Movement ? Movement->Velocity.Size2D() : 0.0f;
	const UASMonsterTargetingComponent* Targeting = Monster->GetTargetingComponent();
	const AActor* Target = Targeting ? Targeting->GetTargetActor() : nullptr;

	Monster->SetManagedCombatFacingEnabled(true);
	if (Monster->IsDead() || Monster->IsHitReacting()
		|| Combat->IsPatternFacingPreparationActive() || Combat->IsPatternAttackActive())
	{
		Monster->SetManagedCombatFacingMovementMode(false, InstanceData.MovingTurnRate);
		ResetCombatFacingRuntime(InstanceData);
		return true;
	}

	const bool bIsMoving = Movement
		&& MovementSpeed > InstanceData.MoveStartSpeed;
	if (!IsValid(Target) || DeltaTime <= 0.0f)
	{
		Monster->SetManagedCombatFacingMovementMode(bIsMoving, InstanceData.MovingTurnRate);
		ResetCombatFacingRuntime(InstanceData);
		return true;
	}

	const FVector DesiredFacing =
		(Target->GetActorLocation() - Monster->GetActorLocation()).GetSafeNormal2D();
	if (DesiredFacing.IsNearlyZero())
	{
		Monster->SetManagedCombatFacingMovementMode(bIsMoving, InstanceData.MovingTurnRate);
		ResetCombatFacingRuntime(InstanceData);
		return true;
	}

	// 유효한 전투 타깃이 있는 동안에는 이동/정지 여부와 무관하게 하나의
	// Dead Zone, 방향 Commit, 각속도 제어기를 사용한다. 이동 속도 임계값을
	// 넘을 때마다 별도 고속 회전기로 전환하면 미세 경로 이동도 즉각 추적으로 보인다.
	Monster->SetManagedCombatFacingMovementMode(false, InstanceData.MovingTurnRate);

	InstanceData.TurnCommitRemaining = FMath::Max(
		0.0f, InstanceData.TurnCommitRemaining - FMath::Max(0.0f, DeltaTime));
	const float DesiredYaw = DesiredFacing.Rotation().Yaw;
	const float YawError = FMath::FindDeltaAngleDegrees(Monster->GetActorRotation().Yaw, DesiredYaw);
	const float AbsoluteYawError = FMath::Abs(YawError);
	int32 DesiredDirection = YawError > 0.0f ? 1 : (YawError < 0.0f ? -1 : 0);
	const float RearAmbiguityAngle = 180.0f - InstanceData.IdleTurnStopAngle;
	if (AbsoluteYawError >= RearAmbiguityAngle)
	{
		if (InstanceData.CommittedTurnDirection != 0)
		{
			DesiredDirection = InstanceData.CommittedTurnDirection;
		}
		else if (!FMath::IsNearlyZero(InstanceData.CurrentYawSpeed))
		{
			DesiredDirection = InstanceData.CurrentYawSpeed > 0.0f ? 1 : -1;
		}
	}

	if (InstanceData.bIdleTurnActive)
	{
		if (AbsoluteYawError <= InstanceData.IdleTurnStopAngle)
		{
			InstanceData.bIdleTurnActive = false;
			InstanceData.CommittedTurnDirection = 0;
			InstanceData.TurnCommitRemaining = 0.0f;
		}
		else if (DesiredDirection != 0
			&& DesiredDirection != InstanceData.CommittedTurnDirection
			&& (InstanceData.TurnCommitRemaining <= 0.0f
				|| AbsoluteYawError >= InstanceData.ReverseTurnThreshold))
		{
			InstanceData.CommittedTurnDirection = DesiredDirection;
			InstanceData.TurnCommitRemaining = InstanceData.MinTurnCommitTime;
		}
	}
	else if (AbsoluteYawError >= InstanceData.IdleTurnStartAngle && DesiredDirection != 0)
	{
		InstanceData.bIdleTurnActive = true;
		InstanceData.CommittedTurnDirection = DesiredDirection;
		InstanceData.TurnCommitRemaining = InstanceData.MinTurnCommitTime;
	}

	float TargetYawSpeed = 0.0f;
	if (InstanceData.bIdleTurnActive && InstanceData.CommittedTurnDirection != 0)
	{
		const bool bTurnDirectionStillValid = DesiredDirection == InstanceData.CommittedTurnDirection;
		const bool bCanReverseNow = InstanceData.TurnCommitRemaining <= 0.0f
			|| AbsoluteYawError >= InstanceData.ReverseTurnThreshold;
		if (bTurnDirectionStillValid || bCanReverseNow)
		{
			TargetYawSpeed = InstanceData.CommittedTurnDirection * InstanceData.IdleTurnMaxYawRate;
		}
	}

	InstanceData.CurrentYawSpeed = FMath::FInterpConstantTo(
		InstanceData.CurrentYawSpeed, TargetYawSpeed, DeltaTime, InstanceData.IdleTurnYawAcceleration);
	if (!FMath::IsNearlyZero(InstanceData.CurrentYawSpeed)
		&& DesiredDirection != 0
		&& FMath::Sign(InstanceData.CurrentYawSpeed) != static_cast<float>(DesiredDirection)
		&& AbsoluteYawError < InstanceData.ReverseTurnThreshold)
	{
		InstanceData.CurrentYawSpeed = 0.0f;
	}

	Monster->ApplyManagedCombatFacingYaw(DesiredYaw, InstanceData.CurrentYawSpeed, DeltaTime);
	return true;
}

void FASBossSpiderContextGlobalTask::ResetCombatFacingRuntime(FInstanceDataType& InstanceData) const
{
	InstanceData.CurrentYawSpeed = 0.0f;
	InstanceData.TurnCommitRemaining = 0.0f;
	InstanceData.CommittedTurnDirection = 0;
	InstanceData.bIdleTurnActive = false;
}

bool FASBossSpiderContextGlobalTask::UpdateContext(FInstanceDataType& InstanceData,
	const bool bForceDecisionUpdate) const
{
	AASMonsterCharacter* Monster = InstanceData.Monster;
	UASMonsterCombatComponent* Combat = InstanceData.CombatComponent;
	UASAbilitySystemComponent* ASC = InstanceData.AbilitySystemComponent;
	if (!IsValid(Monster) || !Monster->HasAuthority() || !IsValid(Combat) || !IsValid(ASC))
	{
		return false;
	}

	const UWorld* World = Monster->GetWorld();
	const double CurrentTime = World ? World->GetTimeSeconds() : 0.0;
	const uint32 PatternStartSerial = Combat->GetPatternStartSerial();
	if (PatternStartSerial != InstanceData.LastObservedPatternStartSerial)
	{
		InstanceData.LastObservedPatternStartSerial = PatternStartSerial;
		const FGameplayTag StartedPatternId = Combat->GetLastStartedPatternId();
		InstanceData.PreviousStartedPatternId = InstanceData.LastStartedPatternId;
		InstanceData.LastStartedPatternId = StartedPatternId;
		if (StartedPatternId.MatchesTagExact(InstanceData.WebTrapPatternId))
		{
			InstanceData.NextWebTrapTime = CurrentTime + InstanceData.WebTrapInterval;
		}
		else if (StartedPatternId.MatchesTagExact(InstanceData.EggSummonPatternId)
			|| StartedPatternId.MatchesTagExact(InstanceData.CeilingSlamPatternId))
		{
			InstanceData.NextMajorPatternTime = CurrentTime + InstanceData.MajorPatternInterval;
			InstanceData.bPreferEggSummon = !StartedPatternId.MatchesTagExact(InstanceData.EggSummonPatternId);
		}
		else if (StartedPatternId.MatchesTagExact(InstanceData.CloseEscapePatternId))
		{
			Combat->ConsumeCloseEscapePressure(InstanceData.CloseEscapeCooldown);
		}
	}

	if (InstanceData.bCloseEscapeConfigured)
	{
		const UASMonsterTargetingComponent* Targeting = Monster->GetTargetingComponent();
		Combat->UpdateCloseEscapePressure(Targeting ? Targeting->GetTargetActor() : nullptr,
			InstanceData.CloseEscapePressureEnterDistance,
			InstanceData.CloseEscapePressureExitDistance,
			InstanceData.CloseEscapeRequiredPressureDuration);
	}

	if (!bForceDecisionUpdate && CurrentTime < InstanceData.NextDecisionTime)
	{
		return true;
	}
	InstanceData.NextDecisionTime = CurrentTime + InstanceData.DecisionInterval;
	InstanceData.bPhaseTwo = Combat->GetHealthPercent() <= InstanceData.PhaseTwoHealthPercent;
	InstanceData.bWebTrapDue = CurrentTime >= InstanceData.NextWebTrapTime;
	InstanceData.bMajorPatternDue = InstanceData.bPhaseTwo
		&& CurrentTime >= InstanceData.NextMajorPatternTime;
	InstanceData.bHasActiveEggs = ASC->HasMatchingGameplayTag(ASGameplayTags::State_BossSpider_Egg_Active);
	return true;
}
