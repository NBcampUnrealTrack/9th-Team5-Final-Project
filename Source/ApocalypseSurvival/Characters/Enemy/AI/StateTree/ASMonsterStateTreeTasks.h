#pragma once

#include "CoreMinimal.h"
#include "StateTreeTaskBase.h"
#include "ASMonsterStateTreeTasks.generated.h"

class UASMonsterCombatComponent;
class UASMonsterTargetingComponent;
class AASBossSpiderWebTrap;
class AASMonsterAIController;
class AASMonsterCharacter;

/** 타깃 획득 Task 의 인스턴스 데이터. */
USTRUCT()
struct FASMonsterAcquireTargetInstanceData
{
	GENERATED_BODY()

	/** 몬스터 컨텍스트 Global Task 의 TargetingComponent 를 바인딩한다. */
	UPROPERTY(EditAnywhere, Category = "Input")
	TObjectPtr<UASMonsterTargetingComponent> TargetingComponent;

	/** 타깃 탐색을 요청하는 간격(초). 매 프레임 탐색하지 않기 위한 값이다. */
	UPROPERTY(EditAnywhere, Category = "Parameter", meta = (ClampMin = "0.05", Units = "s"))
	float SearchInterval = 0.35f;

	/** 마지막 탐색 이후 지난 시간. */
	UPROPERTY(Transient)
	float TimeSinceSearch = 0.0f;
};

/**
 * 타깃을 얻을 때까지 SearchInterval 마다 TargetingComponent::AcquireTarget() 을 부른다.
 * 타깃이 잡히면 성공하고, 못 잡았으면 계속 실행한다. 서버가 아니면 실패한다.
 *
 * 누구를 고를지는 직접 정하지 않는다. 선택 규칙은 TargetingComponent 가 전부 갖는다.
 */
USTRUCT(meta = (DisplayName = "AS Monster Acquire Target", Category = "AS|Monster"))
struct APOCALYPSESURVIVAL_API FASMonsterAcquireTargetTask : public FStateTreeTaskCommonBase
{
	GENERATED_BODY()

	using FInstanceDataType = FASMonsterAcquireTargetInstanceData;

	virtual const UStruct* GetInstanceDataType() const override { return FInstanceDataType::StaticStruct(); }

	/** 상태에 들어오자마자 한 번 탐색한다. 이미 타깃이 있으면 바로 성공한다. */
	virtual EStateTreeRunStatus EnterState(FStateTreeExecutionContext& Context, const FStateTreeTransitionResult& Transition) const override;

	/** 간격이 찰 때마다 탐색한다. */
	virtual EStateTreeRunStatus Tick(FStateTreeExecutionContext& Context, const float DeltaTime) const override;
};

/** 공격 요청 Task 의 인스턴스 데이터. */
USTRUCT()
struct FASMonsterRequestAttackInstanceData
{
	GENERATED_BODY()

	/** 몬스터 컨텍스트 Global Task 의 CombatComponent 를 바인딩한다. */
	UPROPERTY(EditAnywhere, Category = "Input")
	TObjectPtr<UASMonsterCombatComponent> CombatComponent;

	/** 몬스터 컨텍스트 Global Task 의 TargetingComponent 를 바인딩한다. 타깃은 여기서 직접 읽는다. */
	UPROPERTY(EditAnywhere, Category = "Input")
	TObjectPtr<UASMonsterTargetingComponent> TargetingComponent;

	/** 패턴 공격을 정상 요청한 뒤 Ability 종료를 기다리는 중인지. */
	UPROPERTY(Transient)
	bool bWaitingForPatternAttack = false;
};

/**
 * 상태에 들어올 때 UASMonsterCombatComponent::TryRequestAttack(Target) 을 한 번 부른다.
 * 타깃은 바인딩된 값이 아니라 TargetingComponent 에서 요청 순간에 직접 읽는다. Global Task 의
 * TargetActor 는 마지막 틱 값이라 뒤처질 수 있기 때문이다.
 * GAS 가 활성화를 받아들였을 때만 성공하고, 사거리 밖이거나 쿨다운 등으로 거절되면 실패한다.
 * 서버가 아니면 실패한다.
 *
 * 피해, 쿨다운, GameplayEffect 는 다루지 않는다. 그건 공격 Ability 와 그 Cooldown Effect 의 일이다.
 *
 * 패턴 몬스터는 State.Monster.Attacking 태그가 사라질 때까지 Running 상태로 기다린 뒤, CombatComponent에
 * 공격 종료를 알린다. 이 시점부터 공용 후딜이 시작된다. 기존 단일 공격 몬스터는 이전처럼 요청 성공 직후 끝낸다.
 */
USTRUCT(meta = (DisplayName = "AS Monster Request Attack", Category = "AS|Monster"))
struct APOCALYPSESURVIVAL_API FASMonsterRequestAttackTask : public FStateTreeTaskCommonBase
{
	GENERATED_BODY()

	using FInstanceDataType = FASMonsterRequestAttackInstanceData;

	FASMonsterRequestAttackTask()
	{
		// 패턴 Ability의 선딜·돌진·공격 후딜을 기다린다.
		bShouldCallTick = true;
	}

	virtual const UStruct* GetInstanceDataType() const override { return FInstanceDataType::StaticStruct(); }

	virtual EStateTreeRunStatus EnterState(FStateTreeExecutionContext& Context, const FStateTreeTransitionResult& Transition) const override;
	virtual EStateTreeRunStatus Tick(FStateTreeExecutionContext& Context, const float DeltaTime) const override;
};

/** 특정 PatternId를 명시적으로 요청하는 Task 인스턴스 데이터. */
USTRUCT()
struct FASMonsterRequestPatternByIdInstanceData
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, Category = "Input")
	TObjectPtr<UASMonsterCombatComponent> CombatComponent;

	/** 지정하면 TargetingComponent보다 우선한다. */
	UPROPERTY(EditAnywhere, Category = "Input")
	TObjectPtr<AActor> TargetActor;

	UPROPERTY(EditAnywhere, Category = "Input")
	TObjectPtr<UASMonsterTargetingComponent> TargetingComponent;

	UPROPERTY(EditAnywhere, Category = "Input", meta = (Categories = "Ability.Monster.Attack"))
	FGameplayTag PatternId;

	/** Indicator/Windup 전에 타깃 정면으로 회전하는 속도. */
	UPROPERTY(EditAnywhere, Category = "Parameter", meta = (ClampMin = "0.0", Units = "deg/s"))
	float FacingTurnRate = 180.0f;

	/** 이 각도 안에 들어오면 Pattern Ability 활성화를 허용한다. */
	UPROPERTY(EditAnywhere, Category = "Parameter", meta = (ClampMin = "0.0", ClampMax = "180.0", Units = "deg"))
	float FacingToleranceDegrees = 2.0f;

	/** 방향 정렬이 이 시간을 넘으면 선택을 폐기하고 상위 판단으로 복귀한다. */
	UPROPERTY(EditAnywhere, Category = "Parameter", meta = (ClampMin = "0.05", Units = "s"))
	float MaxFacingDuration = 0.4f;

	UPROPERTY(Transient)
	bool bRequestStarted = false;

	UPROPERTY(Transient)
	float FacingElapsedTime = 0.0f;
};

/** 타깃 정면 정렬을 완료한 뒤 PatternId를 요청하고 Ability 종료까지 기다린다. */
USTRUCT(meta = (DisplayName = "AS Monster Request Pattern By Id", Category = "AS|Monster"))
struct APOCALYPSESURVIVAL_API FASMonsterRequestPatternByIdTask : public FStateTreeTaskCommonBase
{
	GENERATED_BODY()

	using FInstanceDataType = FASMonsterRequestPatternByIdInstanceData;
	FASMonsterRequestPatternByIdTask() { bShouldCallTick = true; }

	virtual const UStruct* GetInstanceDataType() const override { return FInstanceDataType::StaticStruct(); }
	virtual EStateTreeRunStatus EnterState(FStateTreeExecutionContext& Context,
		const FStateTreeTransitionResult& Transition) const override;
	virtual EStateTreeRunStatus Tick(FStateTreeExecutionContext& Context, float DeltaTime) const override;
	virtual void ExitState(FStateTreeExecutionContext& Context,
		const FStateTreeTransitionResult& Transition) const override;
};

USTRUCT()
struct FASEliteSelectPatternInstanceData
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, Category = "Input")
	TObjectPtr<UASMonsterCombatComponent> CombatComponent;

	UPROPERTY(EditAnywhere, Category = "Input")
	TObjectPtr<UASMonsterTargetingComponent> TargetingComponent;

	UPROPERTY(VisibleAnywhere, Category = "Output", meta = (Categories = "Ability.Monster.Attack"))
	FGameplayTag SelectedPatternId;
};

/** 우선순위에 따라 선택하고 같은 상태의 Request Task에 ID를 전달한다. */
USTRUCT(meta = (DisplayName = "AS Elite Select Pattern", Category = "AS|Monster|Elite"))
struct APOCALYPSESURVIVAL_API FASEliteSelectPatternTask : public FStateTreeTaskCommonBase
{
	GENERATED_BODY()

	using FInstanceDataType = FASEliteSelectPatternInstanceData;

	FASEliteSelectPatternTask()
	{
		bShouldCallTick = false;
		#if WITH_EDITORONLY_DATA
		bConsideredForCompletion = false;
		bCanEditConsideredForCompletion = false;
		#endif
	}

	virtual const UStruct* GetInstanceDataType() const override { return FInstanceDataType::StaticStruct(); }
	virtual EStateTreeRunStatus EnterState(FStateTreeExecutionContext& Context,
		const FStateTreeTransitionResult& Transition) const override;
};

/** 보스 스파이더의 현재 즉시 실행 가능한 패턴을 결정하는 Task 데이터. */
USTRUCT()
struct FASBossSpiderSelectExecutablePatternInstanceData
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, Category = "Input")
	TObjectPtr<AASMonsterCharacter> Monster;

	UPROPERTY(EditAnywhere, Category = "Input")
	TObjectPtr<UASMonsterCombatComponent> CombatComponent;

	UPROPERTY(EditAnywhere, Category = "Input")
	TObjectPtr<AActor> TargetActor;

	UPROPERTY(EditAnywhere, Category = "Input")
	TObjectPtr<UASMonsterTargetingComponent> TargetingComponent;

	/** 기존 StateTree 바인딩 호환용이다. 통합 일반 풀 선택에서는 사용하지 않는다. */
	UPROPERTY(EditAnywhere, Category = "Input")
	bool bWebTrapDue = false;

	/** 기존 StateTree 바인딩 호환용이다. 통합 일반 풀 선택에서는 사용하지 않는다. */
	UPROPERTY(EditAnywhere, Category = "Input")
	bool bMajorPatternDue = false;

	/** 기존 StateTree 바인딩 호환용이다. 통합 일반 풀 선택에서는 사용하지 않는다. */
	UPROPERTY(EditAnywhere, Category = "Input")
	bool bPreferEggSummon = false;

	UPROPERTY(EditAnywhere, Category = "Input")
	bool bHasActiveEggs = false;

	UPROPERTY(EditAnywhere, Category = "Input", meta = (Categories = "Ability.Monster.Attack"))
	FGameplayTag LastStartedPatternId;

	UPROPERTY(EditAnywhere, Category = "Input", meta = (Categories = "Ability.Monster.Attack"))
	FGameplayTag PreviousStartedPatternId;

	UPROPERTY(VisibleAnywhere, Category = "Output", meta = (Categories = "Ability.Monster.Attack"))
	FGameplayTag SelectedPatternId;

	UPROPERTY(VisibleAnywhere, Category = "Output")
	uint32 SelectionSerial = 0;

	UPROPERTY(VisibleAnywhere, Category = "Output", meta = (Units = "s"))
	float ResolvedMaxFacingDuration = 0.4f;
};

/**
 * 패턴별 이동 없이 현재 프레임에 실행 가능한 후보만 선택한다.
 * 초근접 압박이 누적된 CloseEscape는 일반 풀보다 먼저 선택한다.
 * BasicMelee/Fan/Charge/WebTrap/CeilingSlam/EggSummon을 하나의 일반 풀로 서버 가중 선택한다.
 * 활성 알 상한처럼 패턴 고유 안전 조건만 후보 생성 단계에서 제외한다.
 */
USTRUCT(meta = (DisplayName = "AS Boss Spider Select Executable Pattern", Category = "AS|Monster|Boss Spider"))
struct APOCALYPSESURVIVAL_API FASBossSpiderSelectExecutablePatternTask : public FStateTreeTaskCommonBase
{
	GENERATED_BODY()

	using FInstanceDataType = FASBossSpiderSelectExecutablePatternInstanceData;
	virtual const UStruct* GetInstanceDataType() const override { return FInstanceDataType::StaticStruct(); }
	virtual EStateTreeRunStatus EnterState(FStateTreeExecutionContext& Context,
		const FStateTreeTransitionResult& Transition) const override;
};

/** CaptureReady Event Payload를 보관하며 CaptureCharge를 요청하는 Task 인스턴스 데이터. */
USTRUCT()
struct FASBossSpiderRequestCaptureChargeInstanceData
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, Category = "Input")
	TObjectPtr<UASMonsterCombatComponent> CombatComponent;

	UPROPERTY(EditAnywhere, Category = "Input")
	TObjectPtr<AActor> TargetActor;

	UPROPERTY(EditAnywhere, Category = "Input")
	TObjectPtr<AASBossSpiderWebTrap> SourceTrap;

	UPROPERTY(EditAnywhere, Category = "Input", meta = (Categories = "Ability.Monster.Attack"))
	FGameplayTag CaptureChargePatternId;

	/** 현재 패턴 종료 대기와 방향 준비를 포함한 강제 연계의 최대 준비시간이다. */
	UPROPERTY(EditAnywhere, Category = "Parameter", meta = (ClampMin = "0.05", Units = "s"))
	float MaxPreparationDuration = 2.0f;

	UPROPERTY(Transient)
	bool bRequestStarted = false;

	UPROPERTY(Transient)
	float PreparationElapsedTime = 0.0f;
};

/** 현재 패턴/후딜이 끝날 때까지 Payload를 유지하고, 유효한 WebBound 대상에게 CaptureCharge를 요청한다. */
USTRUCT(meta = (DisplayName = "AS Boss Spider Request Capture Charge", Category = "AS|Monster|Boss Spider"))
struct APOCALYPSESURVIVAL_API FASBossSpiderRequestCaptureChargeTask : public FStateTreeTaskCommonBase
{
	GENERATED_BODY()

	using FInstanceDataType = FASBossSpiderRequestCaptureChargeInstanceData;
	FASBossSpiderRequestCaptureChargeTask() { bShouldCallTick = true; }

	virtual const UStruct* GetInstanceDataType() const override { return FInstanceDataType::StaticStruct(); }
	virtual EStateTreeRunStatus EnterState(FStateTreeExecutionContext& Context,
		const FStateTreeTransitionResult& Transition) const override;
	virtual EStateTreeRunStatus Tick(FStateTreeExecutionContext& Context, float DeltaTime) const override;
};

/** 특정 PatternId의 사거리까지 접근하는 Task 인스턴스 데이터. */
USTRUCT()
struct FASMonsterMoveIntoPatternRangeInstanceData
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, Category = "Input")
	TObjectPtr<AASMonsterAIController> MonsterController;

	UPROPERTY(EditAnywhere, Category = "Input")
	TObjectPtr<UASMonsterCombatComponent> CombatComponent;

	UPROPERTY(EditAnywhere, Category = "Input")
	TObjectPtr<AActor> TargetActor;

	UPROPERTY(EditAnywhere, Category = "Input")
	TObjectPtr<UASMonsterTargetingComponent> TargetingComponent;

	UPROPERTY(EditAnywhere, Category = "Input", meta = (Categories = "Ability.Monster.Attack"))
	FGameplayTag PatternId;

	UPROPERTY(EditAnywhere, Category = "Parameter", meta = (ClampMin = "0.05", Units = "s"))
	float RepathInterval = 0.25f;

	/** 이 시간 동안 유의미한 거리 진전이 없으면 막힌 경로로 판단하고 실패한다. */
	UPROPERTY(EditAnywhere, Category = "Parameter", meta = (ClampMin = "0.1", Units = "s"))
	float MoveTimeout = 5.0f;

	/** 임시 호환 루틴이 한 PatternId를 유지할 수 있는 전체 시간 상한이다. */
	UPROPERTY(EditAnywhere, Category = "Parameter", meta = (ClampMin = "0.05", Units = "s"))
	float MaxTotalDuration = 1.5f;

	/** 임시 호환 루틴이 한 PatternId를 위해 이동할 수 있는 누적 거리 상한이다. */
	UPROPERTY(EditAnywhere, Category = "Parameter", meta = (ClampMin = "1.0", Units = "cm"))
	float MaxTravelDistance = 350.0f;

	/** 이동 정지 타이머를 초기화할 최소 누적 진전 거리. */
	UPROPERTY(EditAnywhere, Category = "Parameter", meta = (ClampMin = "0.1", Units = "cm"))
	float ProgressTolerance = 5.0f;

	/** 최소 사거리 경계에서 반복적으로 진입/이탈하는 것을 막는 후퇴 여유 거리. */
	UPROPERTY(EditAnywhere, Category = "Parameter", meta = (ClampMin = "0.0", Units = "cm"))
	float RetreatPadding = 50.0f;

	/** PathFollowing의 도착 오차를 흡수하기 위해 최대 사거리보다 안쪽으로 진입하는 여유 거리. */
	UPROPERTY(EditAnywhere, Category = "Parameter", meta = (ClampMin = "0.0", Units = "cm"))
	float ApproachPadding = 50.0f;

	/** PathFollowing이 목표 경계 밖에서 도착 처리하는 오차를 감안해 실제 이동 목표를 더 안쪽으로 설정한다. */
	UPROPERTY(EditAnywhere, Category = "Parameter", meta = (ClampMin = "0.0", Units = "cm"))
	float PathArrivalPadding = 25.0f;

	UPROPERTY(Transient)
	float TimeSinceMoveRequest = 0.0f;

	UPROPERTY(Transient)
	float TimeWithoutProgress = 0.0f;

	UPROPERTY(Transient)
	float LastDistanceToDesiredRange = TNumericLimits<float>::Max();

	UPROPERTY(Transient)
	bool bMovementModeInitialized = false;

	UPROPERTY(Transient)
	bool bRetreating = false;

	UPROPERTY(Transient)
	float ElapsedTime = 0.0f;

	UPROPERTY(Transient)
	float TotalTravelDistance = 0.0f;

	UPROPERTY(Transient)
	FVector LastLocation = FVector::ZeroVector;

	UPROPERTY(Transient)
	bool bHasLastLocation = false;
};

/**
 * 기존 StateTree 호환용으로 선택된 패턴의 사거리까지 접근하거나 후퇴한다.
 * 최종 구조에서는 일반 패턴에 사용하지 않고 Tactical Movement로 교체한다.
 * 전환 전에도 무한 이동하지 않도록 총시간·총이동거리 상한을 적용한다.
 */
USTRUCT(meta = (DisplayName = "AS Monster Move Into Pattern Range", Category = "AS|Monster"))
struct APOCALYPSESURVIVAL_API FASMonsterMoveIntoPatternRangeTask : public FStateTreeTaskCommonBase
{
	GENERATED_BODY()

	using FInstanceDataType = FASMonsterMoveIntoPatternRangeInstanceData;
	FASMonsterMoveIntoPatternRangeTask() { bShouldCallTick = true; }

	virtual const UStruct* GetInstanceDataType() const override { return FInstanceDataType::StaticStruct(); }
	virtual EStateTreeRunStatus EnterState(FStateTreeExecutionContext& Context,
		const FStateTreeTransitionResult& Transition) const override;
	virtual EStateTreeRunStatus Tick(FStateTreeExecutionContext& Context, float DeltaTime) const override;
	virtual void ExitState(FStateTreeExecutionContext& Context,
		const FStateTreeTransitionResult& Transition) const override;
};

UENUM()
enum class EASMonsterTacticalMoveMode : uint8
{
	None,
	Approach,
	Disengage,
	Strafe,
	Hold
};

/** 패턴을 예약하지 않고 제한된 시간·거리만 이동하는 보스 스파이더 전술 이동 데이터. */
USTRUCT()
struct FASBossSpiderTacticalMovementInstanceData
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, Category = "Input")
	TObjectPtr<AASMonsterCharacter> Monster;

	UPROPERTY(EditAnywhere, Category = "Input")
	TObjectPtr<AASMonsterAIController> MonsterController;

	UPROPERTY(EditAnywhere, Category = "Input")
	TObjectPtr<AActor> TargetActor;

	UPROPERTY(EditAnywhere, Category = "Input")
	TObjectPtr<UASMonsterTargetingComponent> TargetingComponent;

	UPROPERTY(VisibleAnywhere, Category = "Output")
	EASMonsterTacticalMoveMode ResolvedMode = EASMonsterTacticalMoveMode::None;

	UPROPERTY(Transient)
	float ElapsedTime = 0.0f;

	UPROPERTY(Transient)
	float TotalTravelDistance = 0.0f;

	UPROPERTY(Transient)
	float TimeWithoutProgress = 0.0f;

	UPROPERTY(Transient)
	float BestDistanceToGoal = TNumericLimits<float>::Max();

	UPROPERTY(Transient)
	float TimeSinceMoveRequest = 0.0f;

	UPROPERTY(Transient)
	float StrafeDirectionSign = 1.0f;

	UPROPERTY(Transient)
	FVector LastLocation = FVector::ZeroVector;

	/** 이동 예산만 끝난 경우 다음 전투 판단 동안 현재 PathFollowing 요청을 유지한다. */
	UPROPERTY(Transient)
	bool bPreserveMovementOnExit = false;

	/** 같은 이동 모드 재진입 시 기존 요청을 재사용하거나, 이번 Task에서 새 요청을 발행했는지 나타낸다. */
	UPROPERTY(Transient)
	bool bMoveRequestIssued = false;

	UPROPERTY(Transient)
	float ResolvedCloseExitDistance = 320.0f;

	UPROPERTY(Transient)
	float ResolvedFarExitDistance = 600.0f;

	UPROPERTY(Transient)
	float ResolvedMaxDuration = 0.8f;

	UPROPERTY(Transient)
	float ResolvedMaxTravelDistance = 300.0f;

	UPROPERTY(Transient)
	float ResolvedRepathInterval = 0.25f;

	UPROPERTY(Transient)
	float ResolvedNoProgressTimeout = 0.5f;

	UPROPERTY(Transient)
	float ResolvedDisengageCooldown = 1.5f;

	UPROPERTY(Transient)
	int32 ResolvedMaxConsecutiveSameMove = 1;

	UPROPERTY(Transient)
	float ResolvedStrafeDistance = 300.0f;

	UPROPERTY(Transient)
	float ResolvedAcceptanceRadius = 50.0f;
};

/**
 * 개별 PatternId와 무관하게 Approach/Disengage/Strafe/Hold를 선택한다.
 * 시간·이동거리 예산이 끝나면 이동을 유지한 채 전체 패턴 판단으로 돌아간다.
 * 목표 도착, Hold, 진전 없음, 타깃 소실 때만 이동을 정지한다.
 */
USTRUCT(meta = (DisplayName = "AS Boss Spider Tactical Movement", Category = "AS|Monster|Boss Spider"))
struct APOCALYPSESURVIVAL_API FASBossSpiderTacticalMovementTask : public FStateTreeTaskCommonBase
{
	GENERATED_BODY()

	using FInstanceDataType = FASBossSpiderTacticalMovementInstanceData;
	FASBossSpiderTacticalMovementTask() { bShouldCallTick = true; }

	virtual const UStruct* GetInstanceDataType() const override { return FInstanceDataType::StaticStruct(); }
	virtual EStateTreeRunStatus EnterState(FStateTreeExecutionContext& Context,
		const FStateTreeTransitionResult& Transition) const override;
	virtual EStateTreeRunStatus Tick(FStateTreeExecutionContext& Context, float DeltaTime) const override;
	virtual void ExitState(FStateTreeExecutionContext& Context,
		const FStateTreeTransitionResult& Transition) const override;
};

UENUM()
enum class EASMonsterCombatRepositionMode : uint8
{
	Approach,
	Retreat,
	Strafe
};

/** 패턴 종료 뒤 다음 판단 전까지 수행하는 공통 전투 재배치 데이터. */
USTRUCT()
struct FASMonsterCombatRepositionInstanceData
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, Category = "Input")
	TObjectPtr<AASMonsterAIController> MonsterController;

	/** 지정하면 TargetingComponent의 현재 타깃보다 우선한다. */
	UPROPERTY(EditAnywhere, Category = "Input")
	TObjectPtr<AActor> TargetActor;

	UPROPERTY(EditAnywhere, Category = "Input")
	TObjectPtr<UASMonsterTargetingComponent> TargetingComponent;

	UPROPERTY(EditAnywhere, Category = "Parameter", meta = (ClampMin = "0.0", Units = "s"))
	float MinDuration = 0.8f;

	UPROPERTY(EditAnywhere, Category = "Parameter", meta = (ClampMin = "0.0", Units = "s"))
	float MaxDuration = 1.4f;

	UPROPERTY(EditAnywhere, Category = "Parameter", meta = (ClampMin = "0.05", Units = "s"))
	float RepathInterval = 0.25f;

	/** 적정 거리일 때 한 번의 경로 요청으로 옆으로 이동하려는 거리. */
	UPROPERTY(EditAnywhere, Category = "Parameter", meta = (ClampMin = "0.0", Units = "cm"))
	float StrafeDistance = 300.0f;

	/** 캡슐 표면 간 PreferredCombatDistance 주변에서 Strafe로 전환하는 거리 오차. */
	UPROPERTY(EditAnywhere, Category = "Parameter", meta = (ClampMin = "0.0", Units = "cm"))
	float DistanceTolerance = 75.0f;

	UPROPERTY(EditAnywhere, Category = "Parameter", meta = (ClampMin = "1.0", Units = "cm"))
	float AcceptanceRadius = 50.0f;

	UPROPERTY(Transient)
	EASMonsterCombatRepositionMode Mode = EASMonsterCombatRepositionMode::Strafe;

	UPROPERTY(Transient)
	float ResolvedDuration = 0.0f;

	UPROPERTY(Transient)
	float ElapsedTime = 0.0f;

	UPROPERTY(Transient)
	float TimeSinceMoveRequest = 0.0f;

	UPROPERTY(Transient)
	float StrafeDirectionSign = 1.0f;
};

/**
 * 패턴 사이에 명시적인 이동 리듬을 만든다.
 * MonsterDefinition의 RetreatDistance/PreferredCombatDistance를 캡슐 표면 간 거리로 사용해
 * 후퇴, 접근, 좌우 이동을 선택한다.
 */
USTRUCT(meta = (DisplayName = "AS Monster Combat Reposition", Category = "AS|Monster"))
struct APOCALYPSESURVIVAL_API FASMonsterCombatRepositionTask : public FStateTreeTaskCommonBase
{
	GENERATED_BODY()

	using FInstanceDataType = FASMonsterCombatRepositionInstanceData;
	FASMonsterCombatRepositionTask() { bShouldCallTick = true; }

	virtual const UStruct* GetInstanceDataType() const override { return FInstanceDataType::StaticStruct(); }
	virtual EStateTreeRunStatus EnterState(FStateTreeExecutionContext& Context,
		const FStateTreeTransitionResult& Transition) const override;
	virtual EStateTreeRunStatus Tick(FStateTreeExecutionContext& Context, float DeltaTime) const override;
	virtual void ExitState(FStateTreeExecutionContext& Context,
		const FStateTreeTransitionResult& Transition) const override;
};
