#include "Characters/ASCharacterMovementComponent.h"

#include "Characters/Player/ASPlayerCharacter.h"
#include "Components/CapsuleComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Engine/HitResult.h"
#include "Engine/World.h"
#include "GameFramework/Character.h"
#include "HAL/IConsoleManager.h"
#include "Mass/Monster/Combat/ASMassMonsterBodyCollision.h"
#include "Mass/Monster/Subsystems/ASMassMonsterTargetQuerySubsystem.h"
#include "NavigationData.h"
#include "NavigationSystem.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(ASCharacterMovementComponent)

namespace
{
	// Mass 몸체 충돌로 만든 가짜 HitResult 표시. 실제 컴포넌트가 없으므로 계단 오르기 대상이 아니다.
	constexpr int32 MassBodyHitItem = INDEX_NONE - 1;
	// 즉시 방향 전환 플래그. 서버로 보내는 압축 플래그의 사용자 정의 비트 0 을 쓴다.
	constexpr uint8 InstantTurnFlag = FSavedMove_Character::FLAG_Custom_0;
	// 방향이 이만큼 같아야 두 저장 이동을 하나로 합친다. 즉시 전환은 방향이 결과를 바로 바꾸기 때문이다.
	constexpr double InstantTurnCombineDirectionDot = 0.9999;

	// 내비메시를 찾는 수직 범위(cm). 턱과 경사, 넉백으로 떠 있는 높이를 덮는다(엔진의 길찾기 출발점 범위와 같은 값).
	constexpr double NavLeashHalfHeight = 250.0;
	// 시작 위치가 제한 거리를 이만큼(cm) 넘어도 제한 안에 있던 것으로 본다. 서버와 클라이언트의 작은 위치 차이를 흡수한다.
	constexpr double NavLeashStartSlack = 5.0;

	TAutoConsoleVariable<float> CVarNavLeash(
		TEXT("as.Move.NavLeash"), 40.0f,
		TEXT("플레이어의 발이 내비메시에서 벗어날 수 있는 수평 거리(cm). 0 이면 제한하지 않는다. ")
		TEXT("엔진은 길찾기 출발점을 50cm 안에서 찾으므로, 그보다 작아야 가장자리에서도 우클릭 이동이 된다. ")
		TEXT("서버와 클라이언트가 같은 값을 써야 한다."), ECVF_Cheat);
}

/** 즉시 방향 전환 여부를 저장 이동에 담아 서버로 보낸다. */
class FASClickMoveSavedMove final : public FSavedMove_Character
{
public:
	virtual void Clear() override
	{
		FSavedMove_Character::Clear();
		bInstantTurn = false;
	}

	virtual void SetMoveFor(ACharacter* Character, float InDeltaTime, const FVector& NewAcceleration,
		FNetworkPredictionData_Client_Character& ClientData) override
	{
		FSavedMove_Character::SetMoveFor(Character, InDeltaTime, NewAcceleration, ClientData);
		const auto* Movement = Cast<UASCharacterMovementComponent>(Character->GetCharacterMovement());
		bInstantTurn = Movement && Movement->bActiveInstantTurn && Movement->CanUseInstantTurn();
	}

	virtual uint8 GetCompressedFlags() const override
	{
		return FSavedMove_Character::GetCompressedFlags() | (bInstantTurn ? InstantTurnFlag : 0);
	}

	virtual bool CanCombineWith(const FSavedMovePtr& NewMove, ACharacter* Character, float MaxDelta) const override
	{
		const auto* Other = static_cast<const FASClickMoveSavedMove*>(NewMove.Get());
		return FSavedMove_Character::CanCombineWith(NewMove, Character, MaxDelta)
			&& bInstantTurn == Other->bInstantTurn
			&& (!bInstantTurn || FVector::DotProduct(AccelNormal, NewMove->AccelNormal) >= InstantTurnCombineDirectionDot);
	}

private:
	bool bInstantTurn = false;
};

namespace
{
	class FASClickMoveClientPrediction final : public FNetworkPredictionData_Client_Character
	{
	public:
		explicit FASClickMoveClientPrediction(const UCharacterMovementComponent& Movement)
			: FNetworkPredictionData_Client_Character(Movement)
		{
		}

		virtual FSavedMovePtr AllocateNewMove() override
		{
			return MakeShared<FASClickMoveSavedMove>();
		}
	};
}

void UASCharacterMovementComponent::BeginPlay()
{
	Super::BeginPlay();
	if (Cast<AASPlayerCharacter>(GetOwner()) && !IsNetMode(NM_DedicatedServer))
	{
		FWorldDelegates::OnWorldPostActorTick.AddUObject(this, &ThisClass::ApplyProneTraversalVisualOffset);
	}
}

void UASCharacterMovementComponent::EndPlay(EEndPlayReason::Type EndPlayReason)
{
	FWorldDelegates::OnWorldPostActorTick.RemoveAll(this);
	ClearProneTraversalVisualOffset();
	Super::EndPlay(EndPlayReason);
}

void UASCharacterMovementComponent::TickComponent(float DeltaTime, ELevelTick TickType,
	FActorComponentTickFunction* ThisTickFunction)
{
	// The animation graph and its floor IK evaluate against the authored mesh transform.
	ClearProneTraversalVisualOffset();
	Super::TickComponent(DeltaTime, TickType, ThisTickFunction);
}

void UASCharacterMovementComponent::ClearProneTraversalVisualOffset()
{
	if (USkeletalMeshComponent* Mesh = ProneTraversalVisualMesh.Get())
	{
		const FVector Current = Mesh->GetRelativeLocation();
		if (Current.Equals(MeshLocationWithProneOffset))
		{
			Mesh->SetRelativeLocation(Current - AppliedProneMeshOffset);
		}
	}
	ProneTraversalVisualMesh.Reset();
}

void UASCharacterMovementComponent::ApplyProneTraversalVisualOffset(UWorld* World, ELevelTick, float)
{
	if (!World || World != GetWorld())
	{
		return;
	}
	ClearProneTraversalVisualOffset();
	AASPlayerCharacter* Player = Cast<AASPlayerCharacter>(CharacterOwner);
	if (!IsValid(Player) || !HasValidData()
		|| !GetGravityDirection().Equals(FVector::DownVector)
		|| Player->IsDead() || Player->IsDowned() || Player->IsPlayingRootMotion() || HasRootMotionSources())
	{
		return;
	}
	const bool bCanTraverseProne = IsMovingOnGround() || IsFalling();
	const float SlamOffset = Player->GetZombieSlamPresentationOffset();
	if (!bCanTraverseProne && FMath::IsNearlyZero(SlamOffset))
	{
		return;
	}

	const UCapsuleComponent* Capsule = Player->GetCapsuleComponent();
	USkeletalMeshComponent* Mesh = Player->GetMesh();
	const USceneComponent* MeshParent = Mesh ? Mesh->GetAttachParent() : nullptr;
	const auto* Monsters = World->GetSubsystem<UASMassMonsterTargetQuerySubsystem>();
	if (!Capsule || UpdatedComponent != Capsule || !MeshParent || Mesh->IsSimulatingPhysics() || !Monsters)
	{
		return;
	}
	const float HalfHeight = Capsule->GetScaledCapsuleHalfHeight();
	const FVector SmoothingOffset = MeshParent->GetComponentTransform().TransformVector(
		Mesh->GetRelativeLocation() - Player->GetBaseTranslationOffset());
	FVector Feet = Capsule->GetComponentLocation() + SmoothingOffset - FVector::UpVector * HalfHeight;
	Feet.Z = FMath::Min(Feet.Z, Mesh->GetComponentLocation().Z);
	if (IsMovingOnGround() && CurrentFloor.IsWalkableFloor())
	{
		Feet.Z = FMath::Min(Feet.Z, CurrentFloor.HitResult.ImpactPoint.Z);
	}
	const float ProneLift = bCanTraverseProne
		? Monsters->GetProneTraversalLift({Feet, Capsule->GetScaledCapsuleRadius(), HalfHeight * 2.0f}) : 0.0f;
	const float Offset = ProneLift > UE_SMALL_NUMBER ? FMath::Max(SlamOffset, ProneLift) : SlamOffset;
	if (FMath::IsNearlyZero(Offset))
	{
		return;
	}

	USkeletalMeshComponent* Visual = Player->FindComponentByTag<USkeletalMeshComponent>(TEXT("EquipmentAttach"));
	if (!Visual)
	{
		Visual = Mesh;
	}
	if (Visual->IsSimulatingPhysics())
	{
		return;
	}
	const FVector BaseLocation = Visual->GetRelativeLocation();
	// Apply the render offset after both the source pose and the retargeted floor IK have finished.
	Visual->AddWorldOffset(FVector::UpVector * Offset);
	ProneTraversalVisualMesh = Visual;
	MeshLocationWithProneOffset = Visual->GetRelativeLocation();
	AppliedProneMeshOffset = MeshLocationWithProneOffset - BaseLocation;
}

// ── 즉시 방향 전환 ─────────────────────────────────────────

void UASCharacterMovementComponent::SetClickMoveInstantTurn(bool bEnable)
{
	bPendingInstantTurn = bEnable && CanUseInstantTurn() && CharacterOwner->IsLocallyControlled();
}

bool UASCharacterMovementComponent::CanUseInstantTurn() const
{
	return HasValidData() && CharacterOwner->IsA<AASPlayerCharacter>() && MovementMode == MOVE_Walking
		&& CharacterOwner->GetLocalRole() != ROLE_SimulatedProxy && !HasAnimRootMotion() && !HasRootMotionSources()
		&& !bForceMaxAccel && !bUseRVOAvoidance && !IsMoveInputIgnored() && GetGravityDirection().Equals(FVector::DownVector);
}

FNetworkPredictionData_Client* UASCharacterMovementComponent::GetPredictionData_Client() const
{
	// 원격 클라이언트의 플레이어만 확장 저장 이동이 필요하다. 그 외는 엔진 기본값을 쓴다.
	if (!ClientPredictionData && CharacterOwner && CharacterOwner->IsA<AASPlayerCharacter>()
		&& CharacterOwner->GetLocalRole() == ROLE_AutonomousProxy && CharacterOwner->IsLocallyControlled() && IsNetMode(NM_Client))
	{
		const_cast<UASCharacterMovementComponent*>(this)->ClientPredictionData = new FASClickMoveClientPrediction(*this);
	}
	return Super::GetPredictionData_Client();
}

void UASCharacterMovementComponent::ControlledCharacterMove(const FVector& InputVector, float DeltaSeconds)
{
	// 로컬 입력으로 이동할 때: 이번 프레임 요청 값을 이동 동안만 적용하고 비운다. 저장 이동도 이 값을 기록한다.
	TGuardValue<bool> ScopedInstantTurn(bActiveInstantTurn, bPendingInstantTurn);
	bPendingInstantTurn = false;
	Super::ControlledCharacterMove(InputVector, DeltaSeconds);
}

void UASCharacterMovementComponent::MoveAutonomous(float ClientTimeStamp, float DeltaTime, uint8 CompressedFlags,
	const FVector& NewAccel)
{
	// 서버 재현과 클라이언트 재생: 값은 압축 플래그(UpdateFromCompressedFlags)에서만 온다.
	TGuardValue<bool> ScopedInstantTurn(bActiveInstantTurn, false);
	Super::MoveAutonomous(ClientTimeStamp, DeltaTime, CompressedFlags, NewAccel);
}

void UASCharacterMovementComponent::UpdateFromCompressedFlags(uint8 Flags)
{
	Super::UpdateFromCompressedFlags(Flags);
	bActiveInstantTurn = CharacterOwner && CharacterOwner->IsA<AASPlayerCharacter>() && (Flags & InstantTurnFlag) != 0;
}

void UASCharacterMovementComponent::CalcVelocity(float DeltaTime, float Friction, bool bFluid, float BrakingDeceleration)
{
	if (bActiveInstantTurn && !bFluid && CanUseInstantTurn())
	{
		// 속도 크기는 그대로 두고 방향만 입력 방향으로 바꾼다. 가속·감속은 아래 엔진 계산이 그대로 한다.
		const FVector Direction = Acceleration.GetSafeNormal2D();
		if (!Direction.IsNearlyZero())
		{
			const double Speed = Velocity.Size2D();
			Velocity.X = Direction.X * Speed;
			Velocity.Y = Direction.Y * Speed;
		}
	}
	Super::CalcVelocity(DeltaTime, Friction, bFluid, BrakingDeceleration);
}

// ── 내비메시 이탈 제한 ─────────────────────────────────────

FVector UASCharacterMovementComponent::ConstrainDeltaToNavigation(const FVector& Delta) const
{
	const double Leash = CVarNavLeash.GetValueOnGameThread();
	if (Leash <= 0.0 || Delta.SizeSquared2D() <= UE_SMALL_NUMBER || !HasValidData() || (!IsMovingOnGround() && !IsFalling())
		|| CharacterOwner->GetLocalRole() == ROLE_SimulatedProxy || !CharacterOwner->IsA<AASPlayerCharacter>())
	{
		return Delta;
	}

	// 우클릭 이동과 같은 내비 데이터를 쓴다(ASClickMove::ResolveGoal).
	const UNavigationSystemV1* NavSys = FNavigationSystem::GetCurrent<UNavigationSystemV1>(GetWorld());
	const FVector Feet = GetActorFeetLocation();
	const ANavigationData* NavData = NavSys ? NavSys->GetNavDataForProps(GetNavAgentPropertiesRef(), Feet) : nullptr;
	if (!NavData)
	{
		return Delta;
	}
	const FSharedConstNavQueryFilter Filter = NavData->GetDefaultQueryFilter();
	const auto FindWithin = [&](const FVector& Point, const double Distance, FNavLocation& OutNearest)
	{
		return NavData->ProjectPoint(Point, OutNearest, FVector(Distance, Distance, NavLeashHalfHeight), Filter, CharacterOwner)
			&& FVector::DistSquared2D(Point, OutNearest.Location) <= FMath::Square(Distance);
	};

	// 대부분의 이동은 여기서 끝난다: 도착점이 내비메시에서 충분히 가깝다.
	const FVector Desired = Feet + Delta;
	FNavLocation Nearest;
	if (FindWithin(Desired, Leash, Nearest))
	{
		return Delta;
	}

	// 이미 더 멀리 있으면(순간 이동, 겹친 몸에서 밀려남) 막지 않는다. 막으면 돌아올 수도 없다.
	FNavLocation Start;
	if (!FindWithin(Feet, Leash + NavLeashStartSlack, Start))
	{
		return Delta;
	}

	// 내비메시 위로만 움직여서 도착점에 가장 가까이 간 지점을 찾고, 거기서 제한 거리까지만 나간다.
	// 가장자리에 비스듬히 닿은 이동은 가장자리를 따라 미끄러진다.
	FNavLocation Reached;
	if (!NavData->FindMoveAlongSurface(Start, Desired, Reached, Filter, CharacterOwner))
	{
		return Delta;
	}
	const FVector Outside = (Desired - Reached.Location).GetClampedToMaxSize2D(Leash);
	FVector Allowed(Reached.Location.X + Outside.X - Feet.X, Reached.Location.Y + Outside.Y - Feet.Y, Delta.Z);
	if (IsMovingOnGround())
	{
		// 경사를 따라 움직이는 이동이므로 수평 이동이 줄어든 만큼 높이 변화도 줄인다.
		Allowed.Z *= FMath::Min(1.0, Allowed.Size2D() / Delta.Size2D());
	}
	return Allowed;
}

// ── Mass 몬스터 몸체 충돌 ──────────────────────────────────

bool UASCharacterMovementComponent::MoveUpdatedComponentImpl(const FVector& InDelta, const FQuat& NewRotation,
	const bool bSweep, FHitResult* OutHit, const ETeleportType Teleport)
{
	const FVector Delta = Teleport == ETeleportType::None ? ConstrainDeltaToNavigation(InDelta) : InDelta;
	if (Teleport != ETeleportType::None || !HasValidData() || !IsMovingOnGround()
		|| CharacterOwner->GetLocalRole() == ROLE_SimulatedProxy || HasAnimRootMotion() || HasRootMotionSources())
	{
		return Super::MoveUpdatedComponentImpl(Delta, NewRotation, bSweep, OutHit, Teleport);
	}

	const FVector MoveDelta = ConstrainDirectionToPlane(Delta);
	const bool bSweepBody = bSweep || MovementMode == MOVE_NavWalking;
	UWorld* World = GetWorld();
	const auto* Monsters = World ? World->GetSubsystem<UASMassMonsterTargetQuerySubsystem>() : nullptr;
	const UCapsuleComponent* Capsule = CharacterOwner->GetCapsuleComponent();
	if (!bSweepBody || !Monsters || UpdatedComponent != Capsule || !CharacterOwner->GetActorEnableCollision()
		|| !Capsule->IsQueryCollisionEnabled() || Capsule->GetCollisionResponseToChannel(ECC_Pawn) != ECR_Block
		|| MoveDelta.SizeSquared2D() <= UE_SMALL_NUMBER)
	{
		return Super::MoveUpdatedComponentImpl(Delta, NewRotation, bSweepBody, OutHit, Teleport);
	}

	// 이번 이동에서 처음 닿는 Mass 몸체를 찾는다. 없으면 일반 이동.
	const FVector Start = Capsule->GetComponentLocation();
	const float HalfHeight = Capsule->GetScaledCapsuleHalfHeight();
	const float Radius = Capsule->GetScaledCapsuleRadius();
	const ASMassMonsterBodyCollision::FBody CharacterBody{Start - FVector(0.0, 0.0, HalfHeight),
		Radius, HalfHeight * 2.0f};
	double ContactTime = 1.0;
	FVector ContactNormal;
	if (!Monsters->FindBodyContact(CharacterBody, MoveDelta, ContactTime, ContactNormal))
	{
		return Super::MoveUpdatedComponentImpl(Delta, NewRotation, bSweepBody, OutHit, Teleport);
	}

	// 닿는 지점까지만 움직이고, 월드 충돌이 더 먼저면 그쪽을 결과로 쓴다.
	FHitResult WorldHit(1.0f);
	const bool bMoved = Super::MoveUpdatedComponentImpl(MoveDelta * ContactTime, NewRotation,
		true, OutHit ? &WorldHit : nullptr, Teleport);
	if (OutHit)
	{
		if (WorldHit.bBlockingHit)
		{
			*OutHit = WorldHit;
			OutHit->Time *= static_cast<float>(ContactTime);
		}
		else
		{
			// 엔진이 이 결과로 몸체 표면을 따라 미끄러지게(SlideAlongSurface) Mass 몸체 충돌을 HitResult 로 만든다.
			*OutHit = FHitResult(static_cast<float>(ContactTime));
			OutHit->bBlockingHit = true;
			OutHit->Item = MassBodyHitItem;
			OutHit->Normal = OutHit->ImpactNormal = ContactNormal;
			OutHit->Location = Start + MoveDelta * ContactTime;
			OutHit->ImpactPoint = OutHit->Location - ContactNormal * Radius;
			OutHit->Distance = static_cast<float>(MoveDelta.Size() * ContactTime);
		}
		OutHit->TraceStart = Start;
		OutHit->TraceEnd = Start + MoveDelta;
	}
	return bMoved;
}

bool UASCharacterMovementComponent::CanStepUp(const FHitResult& Hit) const
{
	return Hit.Item != MassBodyHitItem && Super::CanStepUp(Hit);
}
