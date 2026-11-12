#include "Characters/Enemy/Animation/ASBossSpiderAnimInstance.h"

#include "Characters/Enemy/ASMonsterCharacter.h"
#include "GameFramework/Pawn.h"

void UASBossSpiderAnimInstance::NativeInitializeAnimation()
{
	Super::NativeInitializeAnimation();

	ResetRuntimeState();
	RefreshOwnerCache();
}

void UASBossSpiderAnimInstance::NativeUpdateAnimation(const float DeltaSeconds)
{
	Super::NativeUpdateAnimation(DeltaSeconds);

	AASMonsterCharacter* CurrentOwner = Cast<AASMonsterCharacter>(TryGetPawnOwner());
	if (BossCharacter.Get() != CurrentOwner)
	{
		ResetRuntimeState();
		RefreshOwnerCache();
		CurrentOwner = BossCharacter.Get();
	}

	if (!IsValid(CurrentOwner))
	{
		ResetRuntimeState();
		return;
	}

	GroundSpeed2D = CurrentOwner->GetVelocity().Size2D();
	bOwnerMoving = GroundSpeed2D > FMath::Max(0.0f, MoveSpeedThreshold);
	bOwnerDead = CurrentOwner->IsDead();

	const float CurrentYaw = CurrentOwner->GetActorRotation().Yaw;
	if (!bHasPreviousActorYaw || DeltaSeconds <= SMALL_NUMBER)
	{
		PreviousActorYaw = CurrentYaw;
		bHasPreviousActorYaw = true;
		ClearTurnOutput();
		return;
	}

	const float DeltaYaw = FMath::FindDeltaAngleDegrees(PreviousActorYaw, CurrentYaw);
	PreviousActorYaw = CurrentYaw;
	TurnYawRate = DeltaYaw / DeltaSeconds;

	// 이동, 사망, Pattern/Hit Montage 중에는 Locomotion Turn Additive가 Montage와 경쟁하지 않는다.
	const bool bCanTurnInPlace = !bOwnerMoving && !bOwnerDead && !IsAnyMontagePlaying();
	if (!bCanTurnInPlace)
	{
		ClearTurnOutput();
		return;
	}

	const float StartThreshold = FMath::Max(0.0f, TurnStartYawRate);
	const float StopThreshold = FMath::Clamp(TurnStopYawRate, 0.0f, StartThreshold);
	const float ActiveThreshold = bTurnInPlaceActive ? StopThreshold : StartThreshold;
	const float AbsoluteYawRate = FMath::Abs(TurnYawRate);

	bTurnInPlaceActive = AbsoluteYawRate > ActiveThreshold;
	if (!bTurnInPlaceActive)
	{
		ClearTurnOutput();
		return;
	}

	bTurnInPlaceRight = DeltaYaw > 0.0f;

	const float SafeReferenceYawRate = FMath::Max(0.01f, TurnReferenceYawRate);
	const float SafeMinPlayRate = FMath::Max(0.01f, TurnMinPlayRate);
	const float SafeMaxPlayRate = FMath::Max(SafeMinPlayRate, TurnMaxPlayRate);
	TurnInPlacePlayRate = FMath::Clamp(
		AbsoluteYawRate / SafeReferenceYawRate,
		SafeMinPlayRate,
		SafeMaxPlayRate);
}

void UASBossSpiderAnimInstance::RefreshOwnerCache()
{
	AASMonsterCharacter* CurrentOwner = Cast<AASMonsterCharacter>(TryGetPawnOwner());
	BossCharacter = CurrentOwner;
	if (IsValid(CurrentOwner))
	{
		PreviousActorYaw = CurrentOwner->GetActorRotation().Yaw;
		bHasPreviousActorYaw = true;
	}
}

void UASBossSpiderAnimInstance::ResetRuntimeState()
{
	BossCharacter.Reset();
	GroundSpeed2D = 0.0f;
	bOwnerMoving = false;
	bOwnerDead = false;
	PreviousActorYaw = 0.0f;
	bHasPreviousActorYaw = false;
	ClearTurnOutput();
}

void UASBossSpiderAnimInstance::ClearTurnOutput()
{
	TurnYawRate = 0.0f;
	bTurnInPlaceActive = false;
	bTurnInPlaceRight = false;
	TurnInPlacePlayRate = 1.0f;
}
