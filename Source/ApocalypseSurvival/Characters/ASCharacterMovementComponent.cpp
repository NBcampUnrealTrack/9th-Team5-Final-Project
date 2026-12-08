#include "Characters/ASCharacterMovementComponent.h"

#include "Characters/Enemy/ASMonsterCharacter.h"
#include "Characters/Enemy/BossSpider/ASBossSpiderEgg.h"
#include "Characters/Enemy/Data/ASMonsterDefinition.h"
#include "Characters/Player/ASPlayerCharacter.h"
#include "Components/CapsuleComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Engine/HitResult.h"
#include "Engine/OverlapResult.h"
#include "Engine/World.h"
#include "GameFramework/Character.h"
#include "HAL/IConsoleManager.h"
#include "Mass/Monster/Combat/ASMassMonsterBodyCollision.h"
#include "Mass/Monster/Subsystems/ASMassMonsterTargetQuerySubsystem.h"
#include "NavMesh/RecastNavMesh.h"
#include "NavigationData.h"
#include "NavigationSystem.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(ASCharacterMovementComponent)

DEFINE_LOG_CATEGORY_STATIC(LogASNavReturn, Log, All);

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
	// 공중에 떠 있는 동안 내비메시를 찾는 수직 범위(cm). 올려치기나 던져짐으로 발이 땅에서 250cm 넘게 떠도
	// 그 아래 내비메시를 기준으로 수평 위치를 계속 본다(범위 밖이면 "이미 밖에 있는 캐릭터"로 잘못 다뤄진다).
	constexpr double NavLeashAirHalfHeight = 1200.0;
	// 시작 위치가 제한 거리를 이만큼(cm) 넘어도 제한 안에 있던 것으로 본다. 서버와 클라이언트의 작은 위치 차이를 흡수한다.
	constexpr double NavLeashStartSlack = 5.0;
	// 이미 제한 거리보다 멀리 나가 있는 캐릭터는 지금보다 더 멀어지는 이동만 막는다(돌아오는 이동은 된다).
	// 그 거리를 재려고 내비메시를 찾는 수평 범위(cm). 이보다 멀리 있으면 기준이 없으므로 막지 않는다(되돌리기가 맡는다).
	constexpr double NavLeashRecoverRange = 400.0;
	// 땅을 딛고 움직이는 몬스터: 발과 내비메시의 높이 차이가 이보다 크면(cm) 그 내비메시는 다른 층으로 본다
	// (다리 밑 강바닥에서 본 다리 위 내비메시, 길에서 본 담 위 등). 경사와 내비메시 높이 오차는 이보다 작다.
	constexpr double NavLeashGroundHeightRange = 100.0;
	// 찾은 내비 데이터를 기억해 두는 시간(초). 어느 내비 데이터인지는 에이전트 크기로만 정해져서 게임 중에는 바뀌지 않는다.
	constexpr double NavGuardDataCacheAge = 1.0;
	// 되돌리기 검사가 앞선 확인(이동 제한이나 자기 자신의 확인)을 다시 쓰는 시간(초)과 그동안 허용하는 발 높이 차이(cm).
	constexpr double NavGuardConfirmedAge = 0.5;
	constexpr double NavGuardConfirmedHeightRange = 30.0;

	TAutoConsoleVariable<float> CVarNavLeash(
		TEXT("as.Move.NavLeash"), 40.0f,
		TEXT("플레이어와 몬스터의 발이 자기 내비메시에서 벗어날 수 있는 수평 거리(cm). 0 이면 제한하지 않는다. ")
		TEXT("엔진은 길찾기 출발점을 50cm 안에서 찾으므로, 그보다 작아야 가장자리에서도 길찾기가 된다. ")
		TEXT("내비메시가 벽과 턱에서 물러난 거리(에이전트 반지름)보다는 항상 작게 쓴다. ")
		TEXT("서버와 클라이언트가 같은 값을 써야 한다."), ECVF_Cheat);

	// 제한 거리는 내비메시가 벽과 턱에서 물러난 거리(에이전트 반지름)보다 이만큼(cm) 작게 잡는다.
	// 그래야 턱 가장자리의 내비메시 끝에서 제한 거리만큼 나가도 캡슐 중심이 턱 밖으로 넘어가지 않는다.
	constexpr double NavLeashAgentRadiusMargin = 4.0;
	// 겹친 캐릭터 몸에서 밀려나는 이동의 수평 거리가 내비메시 끝에서 이 비율 밑으로 줄었으면 위로 가는 몫을 주지 않는다.
	constexpr double NavPushOutLiftMinRatio = 0.9;
	// LimitMoveToNavigation 이 직선 이동을 나눠 보는 간격(cm). 긴 이동이 내비메시 없는 곳을 건너뛰지 못하게 한다.
	constexpr double NavLimitStepLength = 40.0;
	// 내비메시 가장자리 위치를 좁혀 찾는 횟수. 간격 40cm 를 6번 반으로 나누면 1cm 안쪽이다.
	constexpr int32 NavLimitRefineSteps = 6;

	// FindNavigableSpot 이 착지 자리를 찾는 원의 간격(cm)과 원 하나에서 보는 방향 수.
	constexpr double NavSpotRingStep = 50.0;
	constexpr int32 NavSpotRingDirections = 16;
	// 원 위의 점에서 내비메시를 찾는 수평 범위(cm). 원 간격의 반이라서 가까운 원의 자리가 먼저 나온다.
	constexpr double NavSpotProbeExtent = 25.0;
	// 원이 멀어질수록 땅 높이가 달라질 수 있다. 원 반지름의 이 비율만큼 수직 범위를 넓힌다(약 27도 비탈까지).
	constexpr double NavSpotSlopeAllowance = 0.5;
	// 찾은 내비메시 점의 위아래로 실제 바닥을 찾는 범위(cm). 위쪽을 낮게 잡아서 그 자리 위의 지붕이나 차양을 바닥으로 잡지 않는다.
	constexpr double NavSpotFloorProbeHeight = 60.0;
	constexpr double NavSpotFloorProbeDepth = 150.0;

	// 내비메시 밖에 이만큼(초) 이어서 남아야 되돌린다. 잠깐 나갔다 들어오는 순간은 건드리지 않는다.
	constexpr float NavReturnDelay = 0.5f;
	// 되돌릴 자리를 못 찾으면 이만큼(초) 뒤에 다시 찾는다.
	constexpr float NavReturnRetryDelay = 2.0f;
	// 되돌릴 자리를 찾는 원의 반지름(cm). 0 은 발에서 가장 가까운 내비메시 점이다.
	constexpr double NavReturnSearchRadii[] = {0.0, 100.0, 200.0, 300.0, 450.0, 600.0, 800.0, 1000.0, 1250.0, 1500.0};
	constexpr double NavReturnMaxSearchRadius = 1500.0;
	// 원 하나에서 내비메시 점을 찾는 방향 수.
	constexpr int32 NavReturnSearchDirections = 16;
	// 바닥·겹침·길 검사를 하는 후보 수의 상한. 발에서 가까운 순서로 본다.
	constexpr int32 NavReturnMaxCandidates = 24;
	// SnapToNavigation 이 다른 캐릭터와 겹친 채 놓인 캐릭터의 빈 자리를 찾을 때 세워 보는 자리 수의 상한(스폰 때 한 번).
	constexpr int32 NavSnapFreeMaxCandidates = 72;
	// 후보끼리 이보다 가까우면(cm) 같은 자리로 본다.
	constexpr double NavReturnCandidateSpacing = 25.0;
	// 내비메시 점 아래로 실제 바닥을 찾는 깊이(cm). 내비메시는 바닥보다 조금 위나 아래에 있을 수 있다.
	constexpr double NavReturnFloorProbeDepth = 100.0;

	TAutoConsoleVariable<float> CVarNavReturn(
		TEXT("as.Move.NavReturn"), 50.0f,
		TEXT("플레이어의 발이 내비메시에서 이 수평 거리(cm)보다 멀리 0.5초 넘게 남아 있으면, 벽을 지나지 않고 갈 수 있는 ")
		TEXT("가장 가까운 내비메시 위 자리로 옮긴다(서버). 공중, 루트 모션 이동, 잡힘·던져짐·넉다운·경직·속박·쓰러짐·사망 중에는 ")
		TEXT("하지 않는다. 몬스터(보스와 알 제외)는 2초 넘게 남아 있으면 걸어서 돌아오고, 3초 안에 못 돌아오면 옮긴다. ")
		TEXT("0 이면 끈다. as.Move.NavLeash 에 그 시작 여유(5cm)를 더한 값보다 커야 평소 이동을 건드리지 않는다."),
		ECVF_Cheat);

	// 몬스터: 내비메시 밖에 이만큼(초) 이어서 남으면 되돌리기 시작한다. 돌진이나 넉백 뒤 스스로 돌아오는 순간은 건드리지 않는다.
	constexpr float MonsterNavReturnDelay = 2.0f;
	// 몬스터: 걸어서 돌아가기 시작한 뒤 이만큼(초) 안에 못 돌아오면 그 자리로 바로 옮긴다.
	constexpr float MonsterNavReturnWalkTime = 3.0f;
	// 몬스터를 바로 옮길 자리를 찾는 수직 범위(cm). 담이나 지붕 위에 올라간 몬스터도 아래 땅의 내비메시를 찾는다.
	constexpr double MonsterNavReturnHalfHeight = 1200.0;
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
	ReturnToNavigationIfStranded(DeltaTime);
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

UASCharacterMovementComponent::ENavGuardRole UASCharacterMovementComponent::GetNavGuardRole() const
{
	if (!CharacterOwner)
	{
		return ENavGuardRole::None;
	}
	if (CharacterOwner->IsA<AASPlayerCharacter>())
	{
		return ENavGuardRole::Player;
	}
	const AASMonsterCharacter* Monster = Cast<AASMonsterCharacter>(CharacterOwner);
	// 알은 움직이지 않는다. 놓일 때 내비메시 위인지는 알을 놓는 쪽이 확인한다(UASBossSpiderEggSummonAbility).
	if (!Monster || Monster->IsA<AASBossSpiderEgg>())
	{
		return ENavGuardRole::None;
	}
	const UASMonsterDefinition* Definition = Monster->GetMonsterDefinition();
	return Definition && Definition->RunRewardTier == EASMonsterRewardTier::Boss
		? ENavGuardRole::BossMonster : ENavGuardRole::Monster;
}

const ANavigationData* UASCharacterMovementComponent::GetNavGuardData(const FVector& Feet) const
{
	// 길찾기와 같은 내비 데이터를 쓴다(플레이어: ASClickMove::ResolveGoal, 몬스터: AI 컨트롤러의 길찾기).
	// 어느 내비 데이터인지는 위치와 상관없고 에이전트 크기로만 정해진다. 캡슐 크기가 등록된 에이전트와 꼭 같지 않으면
	// 엔진이 물을 때마다 맞는 에이전트를 다시 고르므로(배열 할당 포함), 찾은 것을 잠깐 기억해 둔다.
	const UWorld* World = GetWorld();
	const double Now = World ? World->GetTimeSeconds() : 0.0;
	if (const ANavigationData* Cached = NavGuardDataCache.Get())
	{
		if (Now >= NavGuardDataCacheTime && Now - NavGuardDataCacheTime < NavGuardDataCacheAge)
		{
			return Cached;
		}
	}
	const UNavigationSystemV1* NavSys = FNavigationSystem::GetCurrent<UNavigationSystemV1>(World);
	const ANavigationData* NavData = NavSys ? NavSys->GetNavDataForProps(GetNavAgentPropertiesRef(), Feet) : nullptr;
	NavGuardDataCache = NavData;
	NavGuardDataCacheTime = Now;
	return NavData;
}

double UASCharacterMovementComponent::GetNavGuardVerticalRange() const
{
	// 공중에서는 발이 땅에서 멀 수 있으므로 수직 범위를 넓혀 수평 위치만 본다.
	if (IsFalling())
	{
		return NavLeashAirHalfHeight;
	}
	// 다른 캐릭터의 몸 위에 올라선 동안(겹친 몸에서 위로 밀려 올라간 큰 몬스터 등)도 같다. 발밑이 땅이 아니므로
	// 그 아래 땅의 내비메시를 기준으로 본다. 평소 범위로 보면 "다른 층"이 되어 이탈 제한이 풀린다.
	const UActorComponent* Base = CharacterOwner ? Cast<UActorComponent>(CharacterOwner->GetMovementBaseObject()) : nullptr;
	const AActor* BaseOwner = Base ? Base->GetOwner() : nullptr;
	return BaseOwner && BaseOwner->IsA<APawn>() ? NavLeashAirHalfHeight : 0.0;
}

bool UASCharacterMovementComponent::IsWithinNavReturnThreshold(const ANavigationData& NavData, const FVector& Feet,
	const double Threshold) const
{
	// 얼마 전에 확인한 자리에서 거의 움직이지 않았으면 다시 묻지 않는다. 확인한 거리와 기준의 차이만큼은 더 나가 있어도 된다.
	const double Now = GetWorld()->GetTimeSeconds();
	const double Slack = Threshold - NavGuardConfirmedDistance;
	if (NavGuardConfirmedTime >= 0.0 && Now >= NavGuardConfirmedTime && Now - NavGuardConfirmedTime < NavGuardConfirmedAge
		&& Slack >= 0.0 && FVector::DistSquared2D(Feet, NavGuardConfirmedFeet) <= FMath::Square(Slack + 1.0)
		&& FMath::Abs(Feet.Z - NavGuardConfirmedFeet.Z) <= NavGuardConfirmedHeightRange)
	{
		return true;
	}
	if (!IsWithinNavigation(NavData, Feet, Threshold))
	{
		return false;
	}
	NavGuardConfirmedFeet = Feet;
	NavGuardConfirmedTime = Now;
	NavGuardConfirmedDistance = Threshold;
	return true;
}

double UASCharacterMovementComponent::GetNavLeashDistance(const ANavigationData& NavData) const
{
	const double Leash = CVarNavLeash.GetValueOnGameThread();
	// 내비메시가 벽과 턱에서 물러난 거리는 그 내비메시를 만들 때 쓴 에이전트 반지름이다.
	const ARecastNavMesh* Recast = Cast<ARecastNavMesh>(&NavData);
	const double AgentRadius = Recast ? Recast->AgentRadius : NavData.GetConfig().AgentRadius;
	return AgentRadius > NavLeashAgentRadiusMargin ? FMath::Min(Leash, AgentRadius - NavLeashAgentRadiusMargin) : Leash;
}

bool UASCharacterMovementComponent::IsWithinNavigation(const ANavigationData& NavData, const FVector& Feet,
	const double Distance, FNavLocation* OutNearest, const double HalfHeight) const
{
	const FSharedConstNavQueryFilter Filter = NavData.GetDefaultQueryFilter();
	const auto Project = [&](const double VerticalRange, FNavLocation& OutLocation)
	{
		return NavData.ProjectPoint(Feet, OutLocation, FVector(Distance, Distance, VerticalRange), Filter, CharacterOwner)
			&& FVector::DistSquared2D(Feet, OutLocation.Location) <= FMath::Square(Distance);
	};

	// 넘겨받은 수직 범위는 평소 범위를 넓히기만 한다.
	FNavLocation Nearest;
	bool bWithin = Project(FMath::Max(NavLeashHalfHeight, HalfHeight), Nearest);
	// 땅을 딛고 움직이는 몬스터: 찾은 내비메시가 발과 높이가 많이 다르면 다른 층이다. 그 수평 위치에 내비메시가 있어도
	// 거기로는 걸어갈 수 없다. 같은 층의 내비메시가 따로 있는지 좁은 수직 범위로 다시 보고, 없으면 내비메시 밖으로 본다.
	if (bWithin && HalfHeight <= 0.0 && FMath::Abs(Nearest.Location.Z - Feet.Z) > NavLeashGroundHeightRange
		&& !IsFalling() && GetNavGuardRole() != ENavGuardRole::Player)
	{
		bWithin = Project(NavLeashGroundHeightRange, Nearest);
	}
	if (bWithin && OutNearest)
	{
		*OutNearest = Nearest;
	}
	return bWithin;
}

FVector UASCharacterMovementComponent::ConstrainDeltaToNavigation(const FVector& Delta, const bool bKeepHeight) const
{
	if (CVarNavLeash.GetValueOnGameThread() <= 0.0f || Delta.SizeSquared2D() <= UE_SMALL_NUMBER || !HasValidData()
		|| (!IsMovingOnGround() && !IsFalling()) || CharacterOwner->GetLocalRole() == ROLE_SimulatedProxy)
	{
		return Delta;
	}
	const ENavGuardRole Role = GetNavGuardRole();
	// 몬스터가 루트 모션으로 공중을 나는 도약은 막지 않는다: 장애물 위를 넘어 플레이어 자리에 내려앉는 이동이다.
	if (Role == ENavGuardRole::None
		|| (Role != ENavGuardRole::Player && IsFalling() && (HasAnimRootMotion() || HasRootMotionSources())))
	{
		return Delta;
	}

	const FVector Feet = GetActorFeetLocation();
	const ANavigationData* NavData = GetNavGuardData(Feet);
	const double Leash = NavData ? GetNavLeashDistance(*NavData) : 0.0;
	if (Leash <= 0.0)
	{
		return Delta;
	}

	const double Vertical = GetNavGuardVerticalRange();

	// 대부분의 이동은 여기서 끝난다: 도착점이 내비메시에서 충분히 가깝다.
	const FVector Desired = Feet + Delta;
	if (IsWithinNavigation(*NavData, Desired, Leash, nullptr, Vertical))
	{
		bNavGuardWasOnNavigation = true;
		if (Vertical <= 0.0)
		{
			// 걷는 중에 확인한 도착점은 되돌리기 검사가 그대로 쓴다(공중에서는 수직 범위가 달라서 쓰지 않는다).
			NavGuardConfirmedFeet = Desired;
			NavGuardConfirmedTime = GetWorld()->GetTimeSeconds();
			NavGuardConfirmedDistance = Leash;
		}
		return Delta;
	}

	FNavLocation Start;
	double Limit = Leash;
	if (!IsWithinNavigation(*NavData, Feet, Leash + NavLeashStartSlack, &Start, Vertical))
	{
		// 이미 제한 거리보다 멀리 나가 있다(순간 이동, 다른 층 등). 돌아오는 이동을 막으면 돌아올 수도 없으므로
		// 지금보다 더 멀어지는 이동만 막는다: 지금 거리를 제한 거리로 쓴다. 내비메시 위에 선 적이 없거나(내비메시 밖에서
		// 시작하는 맵) 가까운 내비메시가 아예 없으면 기준이 없으므로 그대로 둔다.
		if (!bNavGuardWasOnNavigation || !IsWithinNavigation(*NavData, Feet, NavLeashRecoverRange, &Start, Vertical))
		{
			return Delta;
		}
		Limit = FVector::Dist2D(Feet, Start.Location);
		if (IsWithinNavigation(*NavData, Desired, Limit, nullptr, Vertical))
		{
			return Delta;
		}
	}

	// 내비메시 위로만 움직여서 도착점에 가장 가까이 간 지점을 찾고, 거기서 제한 거리까지만 나간다.
	// 가장자리에 비스듬히 닿은 이동은 가장자리를 따라 미끄러진다.
	FNavLocation Reached;
	if (!NavData->FindMoveAlongSurface(Start, Desired, Reached, NavData->GetDefaultQueryFilter(), CharacterOwner))
	{
		return Delta;
	}
	const FVector Outside = (Desired - Reached.Location).GetClampedToMaxSize2D(Limit);
	FVector Allowed(Reached.Location.X + Outside.X - Feet.X, Reached.Location.Y + Outside.Y - Feet.Y, Delta.Z);
	const double KeptRatio = FMath::Min(1.0, Allowed.Size2D() / Delta.Size2D());
	if (bKeepHeight)
	{
		// 겹친 캐릭터 몸에서 밀려나는 이동: 옆으로 나갈 길이 내비메시 끝에서 막혔는데 위로 가는 몫을 그대로 주면, 여럿에게 눌린 캐릭터가
		// 위로만 빠져나가 다른 캐릭터 머리 위에 올라선다. 수평 이동이 눈에 띄게 줄었으면 위로 가는 몫은 주지 않는다.
		// 아래로 가는 몫은 그대로 둔다(바닥이 막는다).
		if (Allowed.Z > 0.0 && KeptRatio < NavPushOutLiftMinRatio)
		{
			Allowed.Z = 0.0;
		}
	}
	else if (IsMovingOnGround())
	{
		// 경사를 따라 움직이는 이동이므로 수평 이동이 줄어든 만큼 높이 변화도 줄인다.
		Allowed.Z *= KeptRatio;
	}
	return Allowed;
}

FVector UASCharacterMovementComponent::LimitMoveToNavigation(const FVector& From, const FVector& To, bool* bOutLimited,
	const double VerticalTolerance) const
{
	if (bOutLimited)
	{
		*bOutLimited = false;
	}
	const FVector Move = To - From;
	const double Length = Move.Size2D();
	const UCapsuleComponent* Capsule = CharacterOwner ? CharacterOwner->GetCapsuleComponent() : nullptr;
	if (CVarNavLeash.GetValueOnGameThread() <= 0.0f || Length <= UE_KINDA_SMALL_NUMBER || !Capsule
		|| GetNavGuardRole() == ENavGuardRole::None)
	{
		return To;
	}
	const FVector FeetOffset(0.0, 0.0, -Capsule->GetScaledCapsuleHalfHeight());
	const ANavigationData* NavData = GetNavGuardData(From + FeetOffset);
	const double Leash = NavData ? GetNavLeashDistance(*NavData) : 0.0;
	if (Leash <= 0.0)
	{
		return To;
	}
	double Limit = Leash;
	if (IsWithinNavigation(*NavData, From + FeetOffset, Leash + NavLeashStartSlack))
	{
		bNavGuardWasOnNavigation = true;
	}
	else
	{
		// 이미 제한 거리보다 멀리 나가 있다. 돌아오는 이동은 막지 않고 지금보다 더 멀어지는 이동만 막는다
		// (ConstrainDeltaToNavigation 과 같은 규칙): 지금 거리를 제한 거리로 쓴다.
		FNavLocation Nearest;
		if (!bNavGuardWasOnNavigation || !IsWithinNavigation(*NavData, From + FeetOffset, NavLeashRecoverRange, &Nearest))
		{
			return To;
		}
		Limit = FVector::Dist2D(From + FeetOffset, Nearest.Location);
	}

	// 일정 간격으로 나눠 보면서 발이 처음으로 제한 밖에 나가는 구간을 찾는다.
	const int32 Steps = FMath::Max(1, FMath::CeilToInt32(Length / NavLimitStepLength));
	double Inside = 0.0;
	double Outside = -1.0;
	for (int32 Step = 1; Step <= Steps; ++Step)
	{
		const double Alpha = static_cast<double>(Step) / Steps;
		const FVector Feet = From + Move * Alpha + FeetOffset;
		if (!IsWithinNavigation(*NavData, Feet, Limit, nullptr, VerticalTolerance))
		{
			Outside = Alpha;
			break;
		}
		Inside = Alpha;
		// 밖에서 시작한 이동이 평소 제한 거리 안으로 돌아왔으면, 그 뒤로는 평소 제한 거리를 쓴다.
		if (Limit > Leash && IsWithinNavigation(*NavData, Feet, Leash, nullptr, VerticalTolerance))
		{
			Limit = Leash;
		}
	}
	if (Outside < 0.0)
	{
		return To;
	}

	// 그 구간 안에서 제한 안에 남는 가장 먼 지점을 좁혀 찾는다.
	for (int32 Refine = 0; Refine < NavLimitRefineSteps; ++Refine)
	{
		const double Middle = (Inside + Outside) * 0.5;
		if (IsWithinNavigation(*NavData, From + Move * Middle + FeetOffset, Limit, nullptr, VerticalTolerance))
		{
			Inside = Middle;
		}
		else
		{
			Outside = Middle;
		}
	}
	if (bOutLimited)
	{
		*bOutLimited = true;
	}
	return From + Move * Inside;
}

double UASCharacterMovementComponent::GetNavigableMoveDistance(const ACharacter& Character, const FVector& From,
	const FVector& To, const double VerticalTolerance)
{
	const auto* Movement = Cast<UASCharacterMovementComponent>(Character.GetCharacterMovement());
	if (!Movement)
	{
		return FVector::Dist2D(From, To);
	}
	return FVector::Dist2D(From, Movement->LimitMoveToNavigation(From, To, nullptr, VerticalTolerance));
}

FVector UASCharacterMovementComponent::LimitMoveToNavigation(const ACharacter& Character, const FVector& From,
	const FVector& To, bool* bOutLimited, const double VerticalTolerance)
{
	if (const auto* Movement = Cast<UASCharacterMovementComponent>(Character.GetCharacterMovement()))
	{
		return Movement->LimitMoveToNavigation(From, To, bOutLimited, VerticalTolerance);
	}
	if (bOutLimited)
	{
		*bOutLimited = false;
	}
	return To;
}

bool UASCharacterMovementComponent::FindNavigableSpot(const ACharacter& Character, const FVector& DesiredGround,
	const double SearchRadius, FVector& OutGround, const FVector* KeepAwayFrom, const double KeepAwayDistance)
{
	OutGround = DesiredGround;
	const auto* Movement = Cast<UASCharacterMovementComponent>(Character.GetCharacterMovement());
	const UCapsuleComponent* Capsule = Character.GetCapsuleComponent();
	const UWorld* World = Character.GetWorld();
	if (!Movement || !Capsule || !World || CVarNavLeash.GetValueOnGameThread() <= 0.0f
		|| Movement->GetNavGuardRole() == ENavGuardRole::None)
	{
		return true;
	}
	const ANavigationData* NavData = Movement->GetNavGuardData(DesiredGround);
	const double Leash = NavData ? Movement->GetNavLeashDistance(*NavData) : 0.0;
	if (Leash <= 0.0)
	{
		return true;
	}

	const FSharedConstNavQueryFilter Filter = NavData->GetDefaultQueryFilter();
	const auto IsFarEnough = [&](const FVector& Point)
	{
		return !KeepAwayFrom || FVector::DistSquared2D(Point, *KeepAwayFrom) >= FMath::Square(KeepAwayDistance);
	};

	// 착지 자리는 땅 위의 점이다. 같은 층의 내비메시만 본다(지붕 위나 다리 밑의 내비메시는 다른 층이다).
	FNavLocation Nearest;
	if (IsFarEnough(DesiredGround)
		&& NavData->ProjectPoint(DesiredGround, Nearest, FVector(Leash, Leash, NavLeashGroundHeightRange), Filter, &Character)
		&& FVector::DistSquared2D(DesiredGround, Nearest.Location) <= FMath::Square(Leash))
	{
		return true;
	}

	// 가까운 원부터 본다. 한 원에 쓸 자리가 여럿이면 지금 캐릭터 위치에서 가장 가까운 자리를 고른다.
	const FVector Reference = Character.GetActorLocation();
	bool bFound = false;
	FVector Found = FVector::ZeroVector;
	for (double Radius = NavSpotRingStep; !bFound && Radius <= SearchRadius + UE_KINDA_SMALL_NUMBER; Radius += NavSpotRingStep)
	{
		const FVector Extent(NavSpotProbeExtent, NavSpotProbeExtent, NavLeashGroundHeightRange + Radius * NavSpotSlopeAllowance);
		double BestDistanceSquared = 0.0;
		for (int32 Index = 0; Index < NavSpotRingDirections; ++Index)
		{
			const double Angle = 2.0 * UE_DOUBLE_PI * Index / NavSpotRingDirections;
			const FVector Sample = DesiredGround + FVector(FMath::Cos(Angle), FMath::Sin(Angle), 0.0) * Radius;
			FNavLocation Projected;
			if (!NavData->ProjectPoint(Sample, Projected, Extent, Filter, &Character) || !IsFarEnough(Projected.Location))
			{
				continue;
			}
			const double DistanceSquared = FVector::DistSquared2D(Reference, Projected.Location);
			if (!bFound || DistanceSquared < BestDistanceSquared)
			{
				bFound = true;
				BestDistanceSquared = DistanceSquared;
				Found = Projected.Location;
			}
		}
	}
	if (!bFound)
	{
		return false;
	}

	// 내비메시는 실제 바닥보다 조금 위나 아래에 있을 수 있다. 그 자리의 실제 바닥 높이로 맞춘다(다른 캐릭터는 바닥이 아니다).
	FCollisionObjectQueryParams Ground;
	Ground.AddObjectTypesToQuery(ECC_WorldStatic);
	Ground.AddObjectTypesToQuery(ECC_WorldDynamic);
	const FCollisionQueryParams Params(SCENE_QUERY_STAT(ASNavigableSpot), false, &Character);
	FHitResult Floor;
	OutGround = World->LineTraceSingleByObjectType(Floor, Found + FVector(0.0, 0.0, NavSpotFloorProbeHeight),
		Found - FVector(0.0, 0.0, NavSpotFloorProbeDepth), Ground, Params) ? Floor.ImpactPoint : Found;
	return true;
}

// ── 내비메시 밖에 남은 캐릭터 되돌리기 ─────────────────────

void UASCharacterMovementComponent::ReturnToNavigationIfStranded(const float DeltaTime)
{
	const double Threshold = CVarNavReturn.GetValueOnGameThread();
	if (Threshold <= 0.0 || !HasValidData() || !CharacterOwner->HasAuthority())
	{
		return;
	}
	switch (GetNavGuardRole())
	{
	case ENavGuardRole::Player:
		ReturnPlayerToNavigation(DeltaTime, Threshold);
		break;
	case ENavGuardRole::Monster:
		ReturnMonsterToNavigation(DeltaTime, Threshold);
		break;
	default:
		// 보스는 패턴(돌진, 도약)으로 스스로 돌아온다. 알과 그 밖의 캐릭터는 대상이 아니다.
		break;
	}
}

void UASCharacterMovementComponent::ReturnPlayerToNavigation(const float DeltaTime, const double Threshold)
{
	const AASPlayerCharacter* Player = Cast<AASPlayerCharacter>(CharacterOwner);
	if (!IsValid(Player))
	{
		return;
	}
	if (MovementMode != MOVE_Walking || UpdatedComponent != Player->GetCapsuleComponent() || !Player->GetActorEnableCollision()
		|| HasAnimRootMotion() || HasRootMotionSources() || Player->IsDead() || Player->IsDowned() || Player->IsLyingDown()
		|| Player->IsStaggered() || Player->GetKnockdownPhase() != EASKnockdownPhase::None || Player->IsWebBound()
		|| Player->IsZombieGrabControlLocked() || Player->IsZombieGrabSlamDescending())
	{
		// 그 동작이 끝난 뒤 처음부터 다시 잰다. 다시 찾기를 기다리는 중(음수)이면 그 기다림은 남긴다.
		NavReturnStrandedTime = FMath::Min(NavReturnStrandedTime, 0.0f);
		return;
	}

	// 내비메시 이탈 제한(ConstrainDeltaToNavigation)과 같은 내비 데이터, 같은 수직 범위로 잰다.
	const FVector Feet = GetActorFeetLocation();
	const ANavigationData* NavData = GetNavGuardData(Feet);
	if (!NavData)
	{
		return;
	}
	if (IsWithinNavReturnThreshold(*NavData, Feet, Threshold))
	{
		bNavReturnArmed = true;
		NavReturnStrandedTime = 0.0f;
		return;
	}
	if (!bNavReturnArmed)
	{
		return;
	}
	NavReturnStrandedTime += DeltaTime;
	if (NavReturnStrandedTime < NavReturnDelay)
	{
		return;
	}

	FVector To;
	if (!FindNavReturnLocation(*NavData, To, NavLeashHalfHeight, true))
	{
		UE_LOG(LogASNavReturn, Warning,
			TEXT("[NavReturn] %s: feet (%.0f, %.0f, %.0f) off the player navmesh, no walkable spot within %.0f cm ")
			TEXT("reachable without crossing a wall; retry in %.0f s"),
			*GetNameSafe(CharacterOwner), Feet.X, Feet.Y, Feet.Z, NavReturnMaxSearchRadius, NavReturnRetryDelay);
		NavReturnStrandedTime = NavReturnDelay - NavReturnRetryDelay;
		return;
	}
	const float StrandedFor = NavReturnStrandedTime;
	NavReturnStrandedTime = 0.0f;
	const double Moved = TeleportToNavReturnLocation(To);
	if (Moved < 0.0)
	{
		return;
	}
	const FVector NewFeet = GetActorFeetLocation();
	UE_LOG(LogASNavReturn, Warning,
		TEXT("[NavReturn] %s: feet (%.0f, %.0f, %.0f) off the player navmesh for %.1f s -> moved %.0f cm to (%.0f, %.0f, %.0f)"),
		*GetNameSafe(CharacterOwner), Feet.X, Feet.Y, Feet.Z, StrandedFor, Moved, NewFeet.X, NewFeet.Y, NewFeet.Z);
}

void UASCharacterMovementComponent::ReturnMonsterToNavigation(const float DeltaTime, const double Threshold)
{
	const AASMonsterCharacter* Monster = Cast<AASMonsterCharacter>(CharacterOwner);
	// 패턴 이동(이동을 끄고 직접 옮기는 돌진, 루트 모션), 경직, 사망, 등장 연출, 공중에서는 하지 않는다.
	if (!IsValid(Monster) || MovementMode != MOVE_Walking || UpdatedComponent != Monster->GetCapsuleComponent()
		|| !Monster->GetActorEnableCollision() || HasAnimRootMotion() || HasRootMotionSources() || Monster->IsDead()
		|| Monster->IsHitReacting() || Monster->IsBossIntroPending())
	{
		// 밖에 남은 시간은 지우지 않는다(그 동작이 끝나면 이어서 잰다). 걸어서 돌아가던 중이었으면 자리부터 다시 찾는다.
		bNavReturnWalking = false;
		return;
	}

	const FVector Feet = GetActorFeetLocation();
	const ANavigationData* NavData = GetNavGuardData(Feet);
	if (!NavData)
	{
		return;
	}
	if (IsWithinNavReturnThreshold(*NavData, Feet, Threshold))
	{
		if (bNavReturnWalking)
		{
			UE_LOG(LogASNavReturn, Log, TEXT("[NavReturn] %s: back on the navmesh at feet (%.0f, %.0f, %.0f) after walking %.1f s"),
				*GetNameSafe(CharacterOwner), Feet.X, Feet.Y, Feet.Z, NavReturnWalkTime);
		}
		NavReturnStrandedTime = 0.0f;
		bNavReturnWalking = false;
		return;
	}
	NavReturnStrandedTime += DeltaTime;
	if (NavReturnStrandedTime < MonsterNavReturnDelay)
	{
		return;
	}

	if (bNavReturnWalking && NavReturnWalkTime < MonsterNavReturnWalkTime)
	{
		// AI 는 내비메시 밖에서 길을 찾지 못해 이동 입력을 주지 않는다. 그 대신 찾아 둔 자리로 걷게 한다.
		NavReturnWalkTime += DeltaTime;
		AddInputVector((NavReturnWalkTarget - UpdatedComponent->GetComponentLocation()).GetSafeNormal2D());
		return;
	}

	FVector Target;
	// 걸어갈 방향만 정하는 자리이므로 그 자리에 다른 캐릭터가 서 있어도 된다. 무리 속에서는 빈 자리만 찾으면 하나도 없을 때가 많고,
	// 그 자리까지 가지 않아도 내비메시 가장자리만 넘으면 돌아온 것이다.
	if (!bNavReturnWalking && FindNavReturnLocation(*NavData, Target, NavLeashHalfHeight, true, true))
	{
		bNavReturnWalking = true;
		NavReturnWalkTarget = Target;
		NavReturnWalkTime = 0.0f;
		UE_LOG(LogASNavReturn, Log,
			TEXT("[NavReturn] %s: feet (%.0f, %.0f, %.0f) off the navmesh for %.1f s -> walking %.0f cm back to (%.0f, %.0f, %.0f)"),
			*GetNameSafe(CharacterOwner), Feet.X, Feet.Y, Feet.Z, NavReturnStrandedTime,
			FVector::Dist2D(UpdatedComponent->GetComponentLocation(), Target), Target.X, Target.Y, Target.Z);
		return;
	}

	// 곧게 걸어갈 수 있는 자리가 없거나, 걸었는데 시간 안에 못 돌아왔다: 가장 가까운 내비메시 위 자리로 바로 옮긴다.
	const bool bWalkFailed = bNavReturnWalking;
	bNavReturnWalking = false;
	if (!FindNavReturnLocation(*NavData, Target, MonsterNavReturnHalfHeight, false))
	{
		UE_LOG(LogASNavReturn, Log,
			TEXT("[NavReturn] %s: feet (%.0f, %.0f, %.0f) off the navmesh, no navmesh spot within %.0f cm where it fits; retry in %.0f s"),
			*GetNameSafe(CharacterOwner), Feet.X, Feet.Y, Feet.Z, NavReturnMaxSearchRadius, NavReturnRetryDelay);
		NavReturnStrandedTime = MonsterNavReturnDelay - NavReturnRetryDelay;
		return;
	}
	const float StrandedFor = NavReturnStrandedTime;
	NavReturnStrandedTime = 0.0f;
	const double Moved = TeleportToNavReturnLocation(Target);
	if (Moved < 0.0)
	{
		return;
	}
	const FVector NewFeet = GetActorFeetLocation();
	UE_LOG(LogASNavReturn, Warning,
		TEXT("[NavReturn] %s: feet (%.0f, %.0f, %.0f) off the navmesh for %.1f s%s -> moved %.0f cm to (%.0f, %.0f, %.0f)"),
		*GetNameSafe(CharacterOwner), Feet.X, Feet.Y, Feet.Z, StrandedFor,
		bWalkFailed ? TEXT(" (walking back did not get there)") : TEXT(""), Moved, NewFeet.X, NewFeet.Y, NewFeet.Z);
}

bool UASCharacterMovementComponent::SnapToNavigation(const bool bAlsoFreeFromCharacters)
{
	const double Threshold = CVarNavReturn.GetValueOnGameThread();
	if (Threshold <= 0.0 || !HasValidData() || !CharacterOwner->HasAuthority() || GetNavGuardRole() == ENavGuardRole::None)
	{
		return false;
	}
	const FVector Feet = GetActorFeetLocation();
	const ANavigationData* NavData = GetNavGuardData(Feet);
	if (!NavData)
	{
		return false;
	}
	const bool bOnNavigation = IsWithinNavigation(*NavData, Feet, Threshold);
	// 다른 캐릭터의 몸과 겹쳐 있는가. 이 캡슐이 움직일 때 무시하는 것(알에서 나온 새끼에게는 그 알)은 보지 않는다.
	bool bInsideCharacter = false;
	if (bOnNavigation && bAlsoFreeFromCharacters && UpdatedPrimitive)
	{
		if (const UCapsuleComponent* Capsule = CharacterOwner->GetCapsuleComponent())
		{
			FCollisionQueryParams Params(SCENE_QUERY_STAT(ASNavSnapOverlap), false, CharacterOwner);
			FCollisionResponseParams Response;
			UpdatedPrimitive->InitSweepCollisionParams(Params, Response);
			TArray<FOverlapResult> Overlaps;
			const float Radius = Capsule->GetScaledCapsuleRadius();
			GetWorld()->OverlapMultiByChannel(Overlaps, UpdatedComponent->GetComponentLocation(), FQuat::Identity,
				UpdatedPrimitive->GetCollisionObjectType(), FCollisionShape::MakeCapsule(FMath::Max(Radius - 2.0f, 1.0f),
					FMath::Max(Capsule->GetScaledCapsuleHalfHeight() - 2.0f, Radius - 2.0f)), Params, Response);
			bInsideCharacter = Overlaps.ContainsByPredicate([](const FOverlapResult& Overlap)
			{
				return Overlap.bBlockingHit && Cast<APawn>(Overlap.GetActor()) != nullptr;
			});
		}
	}
	if (bOnNavigation && !bInsideCharacter)
	{
		return true;
	}

	FVector To;
	// 겹침을 풀려고 옮길 때는 벽 너머로 보내지 않고(곧게 갈 수 있는 자리만), 한 번뿐인 호출이라 더 많은 자리를 세워 본다.
	if (!FindNavReturnLocation(*NavData, To, MonsterNavReturnHalfHeight, bInsideCharacter, false,
		bInsideCharacter ? NavSnapFreeMaxCandidates : 0))
	{
		if (bInsideCharacter)
		{
			UE_LOG(LogASNavReturn, Log,
				TEXT("[NavReturn] %s: placed inside another character at feet (%.0f, %.0f, %.0f), no free navmesh spot nearby; stays"),
				*GetNameSafe(CharacterOwner), Feet.X, Feet.Y, Feet.Z);
			return true;
		}
		UE_LOG(LogASNavReturn, Warning,
			TEXT("[NavReturn] %s: placed off the navmesh at feet (%.0f, %.0f, %.0f), no navmesh spot within %.0f cm where it fits"),
			*GetNameSafe(CharacterOwner), Feet.X, Feet.Y, Feet.Z, NavReturnMaxSearchRadius);
		return false;
	}
	const double Moved = TeleportToNavReturnLocation(To);
	if (Moved < 0.0)
	{
		return bOnNavigation;
	}
	const FVector NewFeet = GetActorFeetLocation();
	UE_LOG(LogASNavReturn, Log,
		TEXT("[NavReturn] %s: placed %s at feet (%.0f, %.0f, %.0f) -> moved %.0f cm to (%.0f, %.0f, %.0f)"),
		*GetNameSafe(CharacterOwner), bInsideCharacter ? TEXT("inside another character") : TEXT("off the navmesh"),
		Feet.X, Feet.Y, Feet.Z, Moved, NewFeet.X, NewFeet.Y, NewFeet.Z);
	return true;
}

double UASCharacterMovementComponent::TeleportToNavReturnLocation(const FVector& CapsuleCenter)
{
	const FVector From = UpdatedComponent->GetComponentLocation();
	if (!CharacterOwner->TeleportTo(CapsuleCenter, CharacterOwner->GetActorRotation(), false, true))
	{
		return -1.0;
	}
	StopMovementImmediately();
	if (CharacterOwner->GetRemoteRole() == ROLE_AutonomousProxy)
	{
		// 원격 클라이언트의 캐릭터: 다음 이동 확인에서 기다리지 않고 새 위치로 고치게 한다.
		ForceClientAdjustment();
	}
	return FVector::Dist(From, CapsuleCenter);
}

bool UASCharacterMovementComponent::FindNavReturnLocation(const ANavigationData& NavData, FVector& OutCapsuleCenter,
	const double SearchHalfHeight, const bool bRequireClearPath, const bool bAllowCharactersAtSpot, const int32 MaxCandidates) const
{
	UWorld* World = GetWorld();
	const UCapsuleComponent* Capsule = CharacterOwner ? CharacterOwner->GetCapsuleComponent() : nullptr;
	if (!World || !Capsule || !UpdatedPrimitive)
	{
		return false;
	}
	const FSharedConstNavQueryFilter Filter = NavData.GetDefaultQueryFilter();
	const FVector Feet = GetActorFeetLocation();
	const FVector Current = UpdatedComponent->GetComponentLocation();
	const float Radius = Capsule->GetScaledCapsuleRadius();
	const float HalfHeight = Capsule->GetScaledCapsuleHalfHeight();

	// 1) 가까운 원부터 여러 방향에서 내비메시 위의 점을 모아, 발에서 가까운 순서로 놓는다.
	TArray<FVector, TInlineAllocator<160>> Candidates;
	for (const double SearchRadius : NavReturnSearchRadii)
	{
		const int32 Directions = SearchRadius > 0.0 ? NavReturnSearchDirections : 1;
		const double Extent = SearchRadius > 0.0 ? FMath::Clamp(SearchRadius * 0.4, 75.0, 300.0) : 300.0;
		for (int32 Index = 0; Index < Directions; ++Index)
		{
			const double Angle = 2.0 * UE_DOUBLE_PI * Index / Directions;
			const FVector Sample = Feet + FVector(FMath::Cos(Angle), FMath::Sin(Angle), 0.0) * SearchRadius;
			FNavLocation Projected;
			if (NavData.ProjectPoint(Sample, Projected, FVector(Extent, Extent, SearchHalfHeight), Filter, CharacterOwner))
			{
				Candidates.Add(Projected.Location);
			}
		}
	}
	Candidates.Sort([&Feet](const FVector& A, const FVector& B)
	{
		return FVector::DistSquared2D(Feet, A) < FVector::DistSquared2D(Feet, B);
	});

	// 이 캡슐이 평소 막히는 것(벽, 투명 강 벽 등)을 그대로 본다. 바닥 찾기와 길 검사에서 다른 캐릭터(몬스터 포함)는 벽이 아니다.
	// 옮길 자리에 다른 캐릭터가 서 있으면 그 자리는 쓰지 않는다(bAllowCharactersAtSpot 이면 쓴다).
	FCollisionQueryParams Params(SCENE_QUERY_STAT(ASNavReturn), false, CharacterOwner);
	FCollisionResponseParams FitResponse;
	UpdatedPrimitive->InitSweepCollisionParams(Params, FitResponse);
	FCollisionResponseParams PathResponse = FitResponse;
	PathResponse.CollisionResponse.SetResponse(ECC_Pawn, ECR_Ignore);
	const ECollisionChannel Channel = UpdatedPrimitive->GetCollisionObjectType();
	const float StepHeight = FMath::Clamp(MaxStepHeight, 0.0f, HalfHeight);
	const FCollisionShape FloorShape = FCollisionShape::MakeCapsule(Radius * 0.9f, HalfHeight);
	const FCollisionShape FitShape = FCollisionShape::MakeCapsule(FMath::Max(Radius - 2.0f, 1.0f),
		FMath::Max(HalfHeight - 2.0f, Radius - 2.0f));
	// 길 검사는 넘을 수 있는 턱(MaxStepHeight) 위로 한다: 캡슐 아래쪽만 그만큼 줄이고 머리 높이는 그대로 둔다.
	const float PathRadius = Radius * 0.9f;
	const float PathHalfHeight = FMath::Max(HalfHeight - StepHeight * 0.5f, PathRadius);
	const FCollisionShape PathShape = FCollisionShape::MakeCapsule(PathRadius, PathHalfHeight);
	const FVector PathLift(0.0, 0.0, HalfHeight - PathHalfHeight);
	const auto IsPathClear = [&](const FVector& Start, const FVector& End)
	{
		FCollisionQueryParams PathParams = Params;
		for (int32 Attempt = 0; Attempt < 4; ++Attempt)
		{
			FHitResult Hit;
			if (!World->SweepSingleByChannel(Hit, Start, End, FQuat::Identity, Channel, PathShape, PathParams, PathResponse))
			{
				return true;
			}
			if (!Hit.bStartPenetrating || !Hit.GetComponent())
			{
				return false;
			}
			// 이미 겹쳐 있던 것(밀려 들어간 덤불 등)에서는 빠져나올 수 있다.
			PathParams.AddIgnoredComponent(Hit.GetComponent());
		}
		return false;
	};

	const int32 CandidateLimit = MaxCandidates > 0 ? MaxCandidates : NavReturnMaxCandidates;
	TArray<FVector, TInlineAllocator<NavReturnMaxCandidates>> Tried;
	for (const FVector& NavPoint : Candidates)
	{
		if (Tried.Num() >= CandidateLimit)
		{
			break;
		}
		if (Tried.ContainsByPredicate([&NavPoint](const FVector& Other)
			{
				return FVector::DistSquared(NavPoint, Other) < FMath::Square(NavReturnCandidateSpacing);
			}))
		{
			continue;
		}
		Tried.Add(NavPoint);

		// 2) 내비메시 점에 캡슐을 내려 세운다. 걸을 수 있는 바닥이어야 하고, 그 자리에 겹치는 것이 없어야 한다.
		FHitResult Floor;
		const FVector FloorStart = NavPoint + FVector(0.0, 0.0, HalfHeight + StepHeight);
		const FVector FloorEnd = NavPoint + FVector(0.0, 0.0, HalfHeight - NavReturnFloorProbeDepth);
		if (!World->SweepSingleByChannel(Floor, FloorStart, FloorEnd, FQuat::Identity, Channel, FloorShape, Params, PathResponse)
			|| Floor.bStartPenetrating || !IsWalkable(Floor))
		{
			continue;
		}
		// 엔진의 바닥 거리 범위 가운데에 세워서 옮긴 뒤에도 걷기 상태가 이어지게 한다.
		const FVector Center = Floor.Location + FVector(0.0, 0.0, (MIN_FLOOR_DIST + MAX_FLOOR_DIST) * 0.5f);
		if (World->OverlapBlockingTestByChannel(Center, FQuat::Identity, Channel, FitShape, Params,
			bAllowCharactersAtSpot ? PathResponse : FitResponse))
		{
			continue;
		}

		// 3) 걸어가거나 플레이어를 옮길 때는 지금 자리에서 그 자리까지 벽이 없어야 한다.
		if (!bRequireClearPath || IsPathClear(Current + PathLift, Center + PathLift))
		{
			OutCapsuleCenter = Center;
			return true;
		}
	}
	return false;
}

// ── Mass 몬스터 몸체 충돌 ──────────────────────────────────

bool UASCharacterMovementComponent::MoveUpdatedComponentImpl(const FVector& InDelta, const FQuat& NewRotation,
	const bool bSweep, FHitResult* OutHit, const ETeleportType Teleport)
{
	// 보통 이동과, 겹친 캐릭터 몸에서 밀려나는 이동(엔진은 순간 이동으로 처리한다)에 내비메시 이탈 제한을 건다.
	const bool bPushOut = bResolvingPawnPenetration && Teleport != ETeleportType::None;
	const FVector Delta = Teleport == ETeleportType::None ? ConstrainDeltaToNavigation(InDelta)
		: bPushOut ? ConstrainDeltaToNavigation(InDelta, true) : InDelta;
	if (bPushOut && !Delta.Equals(InDelta, UE_KINDA_SMALL_NUMBER))
	{
		// 줄인 이동의 도착점은 엔진이 비어 있다고 확인한 자리가 아니다. 다른 것 속으로 들어가지 않게 쓸어서 옮긴다.
		return Super::MoveUpdatedComponentImpl(Delta, NewRotation, true, OutHit, Teleport);
	}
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

bool UASCharacterMovementComponent::ResolvePenetrationImpl(const FVector& Adjustment, const FHitResult& Hit,
	const FQuat& NewRotation)
{
	// 엔진은 겹친 몸에서 밀려나는 이동을 순간 이동으로 처리해서, 보통 이동에 거는 내비메시 이탈 제한을 지나친다.
	// 돌진하는 몬스터의 몸과 겹친 플레이어가 그렇게 걸을 수 없는 구역까지 밀려 들어갔다. 캐릭터 몸에서 밀려나는 동안에는
	// MoveUpdatedComponentImpl 이 그 이동에도 제한을 건다. 벽이나 문 같은 것에서 빠져나오는 이동은 건드리지 않는다.
	TGuardValue<bool> ScopedPawnPenetration(bResolvingPawnPenetration, Cast<APawn>(Hit.GetActor()) != nullptr);
	return Super::ResolvePenetrationImpl(Adjustment, Hit, NewRotation);
}
