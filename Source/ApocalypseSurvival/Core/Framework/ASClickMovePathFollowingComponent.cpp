#include "Core/Framework/ASClickMovePathFollowingComponent.h"

#include "Characters/ASCharacterMovementComponent.h"
#include "Components/CapsuleComponent.h"
#include "Core/Framework/ASClickMoveGoal.h"
#include "DrawDebugHelpers.h"
#include "Engine/World.h"
#include "GameFramework/Character.h"
#include "GameFramework/Controller.h"
#include "HAL/IConsoleManager.h"
#include "Mass/Monster/Subsystems/ASMassMonsterTargetQuerySubsystem.h"
#include "NavigationData.h"
#include "NavigationSystem.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(ASClickMovePathFollowingComponent)

namespace
{
	using ASMassMonsterBodyCollision::FBody;

	// ── 경로 추종 ──
	// 최종 목적지 도착 허용 거리(cm).
	constexpr float GoalAcceptanceRadius = 10.0f;
	// 중간 경유점을 지난 것으로 보는 거리(cm). 작을수록 코너를 정확히 돈다.
	constexpr double WaypointReachRadius = 12.0;
	constexpr double WaypointCornerTolerance = 2.0;

	// ── 몬스터 회피 ──
	// 앞을 내다보는 시간(초). 현재 속도 × 이 시간만큼 앞의 몬스터를 미리 피한다.
	constexpr double LookAheadSeconds = 0.35;
	// 내다보는 거리의 최대값(cm).
	constexpr double MaxLookAhead = 250.0;
	// 회피 방향을 다시 계산하는 간격(초). 몬스터 수가 많을 때 매 프레임 계산하지 않기 위함.
	constexpr double SteeringInterval = 0.05;
	// 직진 방향 기준으로 시험하는 회전 각도(도). 좌우 각각 시험한다. 90도를 넘는 각은 뒤로 빠지는 방향이다.
	constexpr double SampleAngles[] = {25.0, 50.0, 75.0, 100.0, 125.0, 150.0};
	// 이 거리(캡슐 반경 배수)보다 덜 열린 방향은 후보로 쓰지 않는다.
	constexpr double MinUsefulFreeInRadii = 0.5;
	// 직전에 돌아간 쪽을 이 시간(초) 동안 우선한다. 좌우로 왔다 갔다 하는 것을 막는다.
	constexpr double SideMemorySeconds = 0.6;
	// 직전에 돌아간 쪽 후보에 주는 점수 배율.
	constexpr double PreferredSideBonus = 1.15;
	// 이미 닿아 있는 몸체를 찾는 짧은 거리(cm). 안 보이는 몬스터도 닿았으면 막힌 것으로 본다.
	constexpr double ContactProbeDistance = 5.0;
	// 목적지를 차지한 몬스터에 닿았다고 볼 수 있는 목적지까지의 최대 거리(캡슐 반경 배수).
	constexpr double OccupiedGoalRangeInRadii = 4.0;
	// 회피하느라 경로에서 벗어났을 때, 다음 경유점까지 직선이 벽에 막혔는지 확인하는 간격(초).
	// 막혔으면 현재 위치에서 같은 목적지로 경로를 다시 찾는다.
	constexpr double RepathCheckInterval = 0.25;
	// 회피를 마친 뒤에도 이 시간(초) 동안은 위 확인을 계속한다.
	constexpr double RepathCheckAfterAvoidSeconds = 1.0;

#if !UE_BUILD_SHIPPING
	TAutoConsoleVariable<int32> CVarClickMoveDebug(
		TEXT("as.ClickMove.Debug"), 0,
		TEXT("클릭 이동 디버그 그리기. 1 = 경로와 회피 방향 표시."), ECVF_Cheat);
#endif

	FBody MakeBody(const ACharacter& Character)
	{
		const UCapsuleComponent* Capsule = Character.GetCapsuleComponent();
		const float HalfHeight = Capsule->GetScaledCapsuleHalfHeight();
		return FBody{Capsule->GetComponentLocation() - FVector(0.0, 0.0, HalfHeight),
			Capsule->GetScaledCapsuleRadius(), HalfHeight * 2.0f};
	}

	/** 플레이어 이동 컴포넌트가 실제로 Mass 몸체와 충돌하는 조건(UASCharacterMovementComponent 와 같음). */
	const ANavigationData* FindNavData(const ACharacter& Character)
	{
		const UNavigationSystemV1* NavSys = FNavigationSystem::GetCurrent<UNavigationSystemV1>(Character.GetWorld());
		return NavSys ? NavSys->GetNavDataForProps(Character.GetNavAgentPropertiesRef(), Character.GetNavAgentLocation()) : nullptr;
	}

	bool CanCollideWithMass(const ACharacter& Character)
	{
		const UCapsuleComponent* Capsule = Character.GetCapsuleComponent();
		const UCharacterMovementComponent* Movement = Character.GetCharacterMovement();
		return Capsule && Movement && Movement->UpdatedComponent.Get() == Capsule && Character.GetActorEnableCollision()
			&& Capsule->IsQueryCollisionEnabled() && Capsule->GetCollisionResponseToChannel(ECC_Pawn) == ECR_Block;
	}
}

UASClickMovePathFollowingComponent::UASClickMovePathFollowingComponent()
{
}

void UASClickMovePathFollowingComponent::OnRegister()
{
	Super::OnRegister();
	PostProcessMove.BindUObject(this, &UASClickMovePathFollowingComponent::HandlePostProcessMove);
	OnRequestFinished.AddUObject(this, &UASClickMovePathFollowingComponent::HandleRequestFinished);
}

void UASClickMovePathFollowingComponent::OnUnregister()
{
	AbortClickMove();
	if (PostProcessMove.IsBoundToObject(this))
	{
		PostProcessMove.Unbind();
	}
	OnRequestFinished.RemoveAll(this);
	Super::OnUnregister();
}

FAIRequestID UASClickMovePathFollowingComponent::RequestClickMove(const ASClickMove::FGoal& Goal)
{
	if (!Goal.Path.IsValid() || !Goal.Path->IsValid() || !IsPathFollowingAllowed())
	{
		return FAIRequestID::InvalidRequest;
	}

	FAIMoveRequest Request(Goal.Location);
	Request.SetAllowPartialPath(true);
	Request.SetProjectGoalLocation(false);
	Request.SetAcceptanceRadius(GoalAcceptanceRadius);
	Request.SetReachTestIncludesAgentRadius(false);
	Request.SetReachTestIncludesGoalRadius(false);

	// RequestMove 는 이전 요청을 그 자리에서 끝낼 수 있다(HandleRequestFinished 가 먼저 불림).
	// 그래서 새 요청 정보는 RequestMove 가 돌아온 뒤에 기록한다.
	const FAIRequestID RequestId = RequestMove(Request, Goal.Path);
	if (!RequestId.IsValid())
	{
		return FAIRequestID::InvalidRequest;
	}
	ClickRequestId = RequestId;
	ClickGoal = Goal.Location;
	SteeringDirection = FVector::ZeroVector;
	NextSteeringTime = 0.0;
	NextRepathCheckTime = 0.0;
	bFinishAtOccupiedGoal = false;
	bRepathRequested = false;
	UE_LOG(LogASClickMove, Verbose, TEXT("Click move %u to %s (adjusted=%d, points=%d)"), RequestId.GetID(),
		*Goal.Location.ToCompactString(), Goal.bAdjusted, Goal.Path->GetPathPoints().Num());
	return RequestId;
}

void UASClickMovePathFollowingComponent::AbortClickMove()
{
	if (IsClickMoving())
	{
		AbortMove(*this, FPathFollowingResultFlags::MovementStop, ClickRequestId);
	}
}

bool UASClickMovePathFollowingComponent::IsClickMoving() const
{
	return ClickRequestId.IsValid() && ClickRequestId == GetCurrentRequestId() && GetStatus() != EPathFollowingStatus::Idle;
}

void UASClickMovePathFollowingComponent::HandleRequestFinished(FAIRequestID RequestId, const FPathFollowingResult& Result)
{
	if (RequestId != ClickRequestId)
	{
		return;
	}
	UE_LOG(LogASClickMove, Verbose, TEXT("Click move %u finished: %s"), RequestId.GetID(), *Result.ToString());
	ClickRequestId = FAIRequestID::InvalidRequest;
	SteeringDirection = FVector::ZeroVector;
	// PreferredSide 는 지우지 않는다. 홀드나 재탐색으로 요청이 바뀌어도 돌던 쪽을 잠깐 유지해야 흔들리지 않는다.
	bFinishAtOccupiedGoal = false;
	bRepathRequested = false;
}

void UASClickMovePathFollowingComponent::TickComponent(float DeltaTime, ELevelTick TickType,
	FActorComponentTickFunction* ThisTickFunction)
{
	Super::TickComponent(DeltaTime, TickType, ThisTickFunction);

	// 경로 추종 도중(FollowPathSegment 안)에 요청을 끝내거나 바꾸지 않고, 틱이 끝난 뒤 안전하게 처리한다.
	if (bFinishAtOccupiedGoal)
	{
		bFinishAtOccupiedGoal = false;
		bRepathRequested = false;
		if (IsClickMoving())
		{
			OnPathFinished(EPathFollowingResult::Success, FPathFollowingResultFlags::None);
		}
		return;
	}
	if (bRepathRequested)
	{
		bRepathRequested = false;
		const AController* Controller = Cast<AController>(GetOwner());
		const ACharacter* Character = GetClickMoveCharacter();
		ASClickMove::FGoal Goal;
		if (IsClickMoving() && Controller && Character && ASClickMove::ResolveGoal(*Character, *Controller, ClickGoal, Goal))
		{
			UE_LOG(LogASClickMove, Verbose, TEXT("Click move %u repath after leaving the path"), ClickRequestId.GetID());
			RequestClickMove(Goal);
		}
	}
}

bool UASClickMovePathFollowingComponent::HasReachedCurrentTarget(const FVector& CurrentLocation) const
{
	// 최종 구간과 내비 링크는 엔진 기본 판정을 쓴다.
	if (!IsClickMoving() || !Path.IsValid() || IsCurrentSegmentNavigationLink()
		|| MoveSegmentEndIndex >= Path->GetPathPoints().Num() - 1)
	{
		return Super::HasReachedCurrentTarget(CurrentLocation);
	}

	const FVector ToTarget = GetCurrentTargetLocation() - CurrentLocation;
	const double DistanceSquared = ToTarget.SizeSquared2D();
	if (DistanceSquared <= FMath::Square(WaypointCornerTolerance))
	{
		return true;
	}
	const FVector SegmentDirection = GetCurrentDirection().GetSafeNormal2D();
	const bool bPassedTarget = FVector::DotProduct(ToTarget, SegmentDirection) < 0.0;
	if (!bPassedTarget && DistanceSquared > FMath::Square(WaypointReachRadius))
	{
		return false;
	}

	// 문틀에서 다음 구간을 향해 일찍 돌면 내비메시 바깥을 가로지를 수 있다.
	const ANavigationData* NavData = Path->GetNavigationDataUsed();
	FVector WallHit;
	return NavData && !NavData->Raycast(CurrentLocation, *Path->GetPathPointLocation(MoveSegmentEndIndex + 1),
		WallHit, nullptr, NavData->GetDefaultQueryFilter(), GetOwner());
}

bool UASClickMovePathFollowingComponent::UpdateBlockDetection()
{
	// 클릭 이동은 막혀도 스스로 끝내지 않는다. 틈이 생기면 바로 지나가야 하기 때문이다.
	return IsClickMoving() ? false : Super::UpdateBlockDetection();
}

ACharacter* UASClickMovePathFollowingComponent::GetClickMoveCharacter() const
{
	const AController* Controller = Cast<AController>(GetOwner());
	return Controller ? Cast<ACharacter>(Controller->GetPawn()) : nullptr;
}

void UASClickMovePathFollowingComponent::HandlePostProcessMove(UPathFollowingComponent* /*Component*/, FVector& MoveInput)
{
	if (!IsClickMoving())
	{
		return;
	}
	ACharacter* Character = GetClickMoveCharacter();
	auto* Movement = Character ? Cast<UASCharacterMovementComponent>(Character->GetCharacterMovement()) : nullptr;
	if (!Movement || !Movement->IsMovingOnGround() || Movement->HasAnimRootMotion() || Movement->HasRootMotionSources()
		|| Movement->IsMoveInputIgnored() || IsCurrentSegmentNavigationLink())
	{
		return;
	}
	const FVector Desired = MoveInput.GetSafeNormal2D();
	const double Strength = MoveInput.Size();
	if (Desired.IsNearlyZero())
	{
		return;
	}

	const UWorld* World = GetWorld();
	const double Now = World->GetTimeSeconds();
	const UASMassMonsterTargetQuerySubsystem* Monsters = CanCollideWithMass(*Character)
		? World->GetSubsystem<UASMassMonsterTargetQuerySubsystem>() : nullptr;

	// 목적지를 몬스터가 차지하고 있으면, 그 몬스터에 닿는 순간 도착으로 처리한다.
	if (Monsters && IsTouchingGoalOccupant(*Character, Monsters))
	{
		MoveInput = FVector::ZeroVector;
		bFinishAtOccupiedGoal = true;
		return;
	}

	// 내다보는 거리: 빠를수록 멀리 본다. 단, 목적지 너머의 몬스터는 볼 필요가 없다.
	const double Radius = Character->GetCapsuleComponent()->GetScaledCapsuleRadius();
	const double Speed = FMath::Max(Movement->Velocity.Size2D(), Movement->GetMaxSpeed() * Strength);
	const double DistanceToGoal = FVector::Dist2D(Movement->GetFeetLocation(), ClickGoal);
	const double LookAhead = FMath::Max(ContactProbeDistance,
		FMath::Min(FMath::Clamp(Speed * LookAheadSeconds, 2.0 * Radius, MaxLookAhead), DistanceToGoal));

	if (Monsters && Now >= NextSteeringTime)
	{
		SteeringDirection = ChooseSteeringDirection(*Character, Monsters, Desired, LookAhead, Now);
		NextSteeringTime = Now + SteeringInterval;
	}
	else if (!Monsters)
	{
		SteeringDirection = FVector::ZeroVector;
	}

	if (!SteeringDirection.IsNearlyZero())
	{
		LastAvoidTime = Now;
	}
	const FVector Chosen = SteeringDirection.IsNearlyZero() ? Desired : SteeringDirection;
	MoveInput = Chosen * Strength;
	// 진행 방향을 즉시 바꾼다(RTS 조작감). 서버에도 같은 규칙이 적용되도록 이동 컴포넌트가 플래그로 보낸다.
	Movement->SetClickMoveInstantTurn(true);

	// 회피하다 경로에서 벗어나 다음 경유점까지 직선으로 갈 수 없게 되면(사이에 벽) 경로를 다시 찾는다.
	if (Now - LastAvoidTime <= RepathCheckAfterAvoidSeconds && Now >= NextRepathCheckTime)
	{
		NextRepathCheckTime = Now + RepathCheckInterval;
		if (const ANavigationData* NavData = FindNavData(*Character))
		{
			FVector WallHit;
			bRepathRequested = NavData->Raycast(Character->GetNavAgentLocation(), GetCurrentTargetLocation(), WallHit,
				nullptr, NavData->GetDefaultQueryFilter(), GetOwner());
		}
	}

	DrawDebug(*Character, Desired, Chosen, LookAhead);
}

double UASClickMovePathFollowingComponent::MeasureFreeDistance(const ACharacter& Character,
	const UASMassMonsterTargetQuerySubsystem* Monsters, const FVector& Direction, double Distance,
	FVector* OutBlockerNormal) const
{
	const FBody Body = MakeBody(Character);
	double Free = Distance;
	if (Monsters)
	{
		// 보이는 몬스터: 내다보는 거리 전체에서 피한다.
		double ContactTime = 1.0;
		FVector Normal;
		if (Monsters->FindVisibleBodyContact(Body, Direction * Distance, ContactTime, Normal))
		{
			Free = ContactTime * Distance;
			if (OutBlockerNormal) *OutBlockerNormal = Normal;
		}
		// 이미 닿은 몬스터: 시야와 상관없이 막힌 것으로 본다. 실제로 몸이 막히고, 닿은 것은 이미 드러난 정보다.
		double TouchTime = 1.0;
		FVector TouchNormal;
		if (Monsters->FindBodyContact(Body, Direction * ContactProbeDistance, TouchTime, TouchNormal)
			&& TouchTime * ContactProbeDistance < Free)
		{
			Free = TouchTime * ContactProbeDistance;
			if (OutBlockerNormal) *OutBlockerNormal = TouchNormal;
		}
	}
	return Free;
}

FVector UASClickMovePathFollowingComponent::ChooseSteeringDirection(const ACharacter& Character,
	const UASMassMonsterTargetQuerySubsystem* Monsters, const FVector& Desired, double LookAhead, double Now)
{
	// 1) 직진(경로 방향)이 몬스터에 막히지 않으면 그대로 간다. 경로 자체는 내비메시 위라 벽 검사가 필요 없다.
	FVector BlockerNormal = FVector::ZeroVector;
	const double FreeAhead = MeasureFreeDistance(Character, Monsters, Desired, LookAhead, &BlockerNormal);
	if (FreeAhead >= LookAhead - UE_KINDA_SMALL_NUMBER)
	{
		return FVector::ZeroVector;
	}

	// 2) 막혔으면 주변 방향을 시험한다. 먼저 볼 쪽: 직전에 돌던 쪽, 없으면 몬스터에서 멀어지는 쪽.
	const FVector Right = FVector::CrossProduct(FVector::UpVector, Desired);
	int32 FirstSide = 0;
	if (PreferredSide != 0 && Now - PreferredSideTime <= SideMemorySeconds)
	{
		FirstSide = PreferredSide;
	}
	else
	{
		// BlockerNormal 은 몬스터에서 플레이어 쪽을 가리킨다. 그 좌우 성분 쪽으로 돌면 몬스터에서 멀어진다.
		FirstSide = FVector::DotProduct(BlockerNormal, Right) >= 0.0 ? 1 : -1;
	}

	// 후보 방향의 벽(내비메시 경계) 검사에 쓸 내비 데이터.
	const ANavigationData* NavData = FindNavData(Character);
	const FSharedConstNavQueryFilter Filter = NavData ? NavData->GetDefaultQueryFilter() : FSharedConstNavQueryFilter();
	const FVector Feet = Character.GetNavAgentLocation();
	const double MinUsefulFree = Character.GetCapsuleComponent()->GetScaledCapsuleRadius() * MinUsefulFreeInRadii;

	// 점수 = 열린 거리 × 목적지 쪽을 향하는 정도. 직진은 열린 만큼만 점수를 받는다.
	// 정면이 완전히 막혔으면(FreeAhead≈0) 옆이나 뒤로 열린 방향이 이긴다.
	double BestScore = FreeAhead;
	FVector Best = FVector::ZeroVector;
	int32 BestSide = 0;
	for (const double Angle : SampleAngles)
	{
		const double Heading = 0.5 + 0.5 * FMath::Cos(FMath::DegreesToRadians(Angle));
		for (const int32 Side : {FirstSide, -FirstSide})
		{
			const FVector Direction = Desired.RotateAngleAxis(Angle * Side, FVector::UpVector);
			double Free = MeasureFreeDistance(Character, Monsters, Direction, LookAhead);
			if (NavData && Free > UE_KINDA_SMALL_NUMBER)
			{
				FVector WallHit;
				if (NavData->Raycast(Feet, Feet + Direction * Free, WallHit, nullptr, Filter, GetOwner()))
				{
					Free = FMath::Min(Free, FVector::Dist2D(Feet, WallHit));
				}
			}
			if (Free < MinUsefulFree)
			{
				continue;
			}
			const double Score = Free * Heading * (Side == FirstSide ? PreferredSideBonus : 1.0);
			if (Score > BestScore)
			{
				BestScore = Score;
				Best = Direction;
				BestSide = Side;
			}
		}
	}

	// 3) 열린 방향이 없으면 ZeroVector(직진)를 돌려준다. 몬스터 몸에 비비며 미끄러지다가 틈이 생기면 지나간다.
	if (BestSide != 0)
	{
		PreferredSide = BestSide;
		PreferredSideTime = Now;
	}
	return Best;
}

bool UASClickMovePathFollowingComponent::IsTouchingGoalOccupant(const ACharacter& Character,
	const UASMassMonsterTargetQuerySubsystem* Monsters) const
{
	if (!Path.IsValid() || MoveSegmentEndIndex < Path->GetPathPoints().Num() - 1)
	{
		return false;
	}
	const FBody Body = MakeBody(Character);
	const FVector ToGoal = ClickGoal - Body.Base;
	if (ToGoal.SizeSquared2D() > FMath::Square(Body.Radius * OccupiedGoalRangeInRadii))
	{
		return false;
	}
	const FBody BodyAtGoal{FVector(ClickGoal.X, ClickGoal.Y, Body.Base.Z), Body.Radius, Body.Height};
	return Monsters->HasContactWithGoalOccupant(Body, ToGoal.GetSafeNormal2D() * ContactProbeDistance, BodyAtGoal);
}

void UASClickMovePathFollowingComponent::DrawDebug(const ACharacter& Character, const FVector& Desired,
	const FVector& Chosen, double LookAhead) const
{
#if !UE_BUILD_SHIPPING
	if (CVarClickMoveDebug.GetValueOnGameThread() == 0 || !Path.IsValid())
	{
		return;
	}
	const UWorld* World = GetWorld();
	const FVector Lift(0.0, 0.0, 10.0);
	const TArray<FNavPathPoint>& Points = Path->GetPathPoints();
	for (int32 Index = 1; Index < Points.Num(); ++Index)
	{
		DrawDebugLine(World, Points[Index - 1].Location + Lift, Points[Index].Location + Lift, FColor::Green, false, 0.0f, 0, 2.0f);
	}
	DrawDebugSphere(World, ClickGoal + Lift, GoalAcceptanceRadius, 8, FColor::Green, false, 0.0f);
	const FVector Feet = Character.GetNavAgentLocation() + Lift;
	DrawDebugDirectionalArrow(World, Feet, Feet + Desired * LookAhead, 20.0f, FColor::Blue, false, 0.0f, 0, 2.0f);
	if (!Chosen.Equals(Desired))
	{
		DrawDebugDirectionalArrow(World, Feet, Feet + Chosen * LookAhead, 20.0f, FColor::Yellow, false, 0.0f, 0, 3.0f);
	}
#endif
}
