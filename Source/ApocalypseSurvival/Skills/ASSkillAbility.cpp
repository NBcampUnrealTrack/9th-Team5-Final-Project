#include "ASSkillAbility.h"

#include "AbilitySystemComponent.h"
#include "Abilities/GameplayAbilityTargetTypes.h"
#include "Abilities/Tasks/AbilityTask_PlayMontageAndWait.h"
#include "Abilities/Tasks/AbilityTask_WaitGameplayEvent.h"
#include "Blueprint/AIBlueprintHelperLibrary.h"
#include "Core/Combat/ASCombatTargetSubsystem.h"
#include "Core/Combat/ASCombatDiagnostics.h"
#include "Core/Framework/ASPlayerController.h"
#include "Core/Input/ASInputTags.h"
#include "DrawDebugHelpers.h"
#include "Engine/World.h"
#include "GameFramework/Character.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "GameFramework/PlayerController.h"
#include "GameplayEffect.h"
#include "Navigation/PathFollowingComponent.h"
#include "Skills/ASSkillTags.h"
#include "Skills/Debug/ASSkillDamageDebug.h"
#include "Skills/Data/ASSkillData.h"
#include "Skills/Upgrade/ASSkillUpgradeComponent.h"
#include "AbilitySystemGlobals.h"
#include "GAS/ASAbilityTags.h"
#include "GAS/Attributes/ASPlayerAttributeSet.h"
#include "Skills/Indicator/ASSkillRangeIndicatorActor.h"
#include "Skills/Settings/ASSkillSettingsSubsystem.h"
#include "TimerManager.h"
#include "Characters/Player/Components/ASPlayerAttackMoveComponent.h"
#include "Engine/Texture2D.h"
#include "Sound/SoundBase.h"
#include "Particles/ParticleSystem.h"

UASSkillAbility::UASSkillAbility()
{
	InstancingPolicy = EGameplayAbilityInstancingPolicy::InstancedPerActor;
	NetExecutionPolicy = EGameplayAbilityNetExecutionPolicy::LocalPredicted;

	HitEventTag = ASGameplayTags::Event_Skill_Hit;
	ActivationBlockedTags.AddTag(ASGameplayTags::State_Staggered);
	ActivationBlockedTags.AddTag(ASGameplayTags::State_WeaponSwapping);
	ActivationBlockedTags.AddTag(ASGameplayTags::State_AttackLocked);
}

void UASSkillAbility::ActivateAbility(
	const FGameplayAbilitySpecHandle Handle,
	const FGameplayAbilityActorInfo* ActorInfo,
	const FGameplayAbilityActivationInfo ActivationInfo,
	const FGameplayEventData* TriggerEventData)
{
	Super::ActivateAbility(Handle, ActorInfo, ActivationInfo, TriggerEventData);

	//DT 수치 반영 (SkillData가 없으면 BP 값 그대로)
	if (const FASSkillStatsRow* Stats = FindSkillStats())
	{
		ApplySkillStats(*Stats);
	}

	//꾹 누르는 동안 범위 표시, 떼면 시전 (발동 가능 여부에서 비용·쿨타임은 이미 확인됨. 차감은 뗄 때)
	if (ShouldUseRangeIndicator())
	{
		BeginTargeting();
		return;
	}

	//서버에서 도는 원격 플레이어 스킬은 커서를 모르므로 클라이언트가 보낸 조준을 기다림
	if (ShouldWaitForClientAim())
	{
		WaitForClientAim();
		return;
	}

	//비용, 쿨다운
	if (!CommitAbility(Handle, ActorInfo, ActivationInfo))
	{
		EndAbility(Handle, ActorInfo, ActivationInfo, true, true);
		return;
	}

	// 즉발·자기 대상 스킬은 여기서 처음 실행이 확정된다. 조준형 스킬은
	// CastAtTarget에서 확정되므로, 입력을 누른 시점에는 기존 이동을 건드리지 않는다.
	if (AASPlayerController* PlayerController = Cast<AASPlayerController>(ActorInfo->PlayerController.Get()))
	{
		PlayerController->CancelMovementForCommittedAbility();
	}

	//조준은 시전 순간에 한 번 확정
	FVector AimDirection;
	FVector TargetLocation;
	ComputeAim(AimDirection, TargetLocation);

	//클라이언트는 같은 조준을 서버로 보냄 (호스트는 자기가 서버라 필요 없음)
	if (bAimAtCursor && !ActorInfo->IsNetAuthority())
	{
		SendAimToServer(AimDirection, TargetLocation);
	}

	StartSkill(AimDirection, TargetLocation);
}

void UASSkillAbility::BeginCastMovementLock()
{
	ACharacter* Character = GetOwnerCharacter();
	UCharacterMovementComponent* Movement = Character ? Character->GetCharacterMovement() : nullptr;
	if (!Movement || bCastMovementLocked)
	{
		return;
	}

	//진행 중인 클릭 이동은 본인 화면에서만 끊음 (서버가 원격 플레이어 이동을 끊으면 예측 이동과 충돌)
	if (const APlayerController* PlayerController = Cast<APlayerController>(Character->GetController()))
	{
		if (PlayerController->IsLocalController())
		{
			Character->GetController()->StopMovement();
		}
	}

	//서버·클라이언트 양쪽에서 같은 순간에 멈춤 (LocalPredicted라 양쪽에서 실행됨)
	Movement->StopMovementImmediately();
	Movement->DisableMovement();

	//시전 중 태그 (기본 공격이 이 태그로 막힘)
	if (UAbilitySystemComponent* ASC = GetAbilitySystemComponentFromActorInfo())
	{
		ASC->AddLooseGameplayTag(ASGameplayTags::State_Casting);
	}

	bCastMovementLocked = true;
}

void UASSkillAbility::EndCastMovementLock()
{
	if (!bCastMovementLocked)
	{
		return;
	}
	bCastMovementLocked = false;

	UAbilitySystemComponent* ASC = GetAbilitySystemComponentFromActorInfo();
	if (ASC)
	{
		ASC->RemoveLooseGameplayTag(ASGameplayTags::State_Casting);
	}

	ACharacter* Character = GetOwnerCharacter();
	UCharacterMovementComponent* Movement = Character ? Character->GetCharacterMovement() : nullptr;
	if (!Movement || Movement->MovementMode != MOVE_None)
	{
		return;
	}

	//경직·다운·사망 중이면 그쪽 처리가 이동을 맡으므로 건드리지 않음
	FGameplayTagContainer BlockingTags;
	BlockingTags.AddTag(ASGameplayTags::State_Staggered);
	BlockingTags.AddTag(ASGameplayTags::State_Downed);
	BlockingTags.AddTag(ASGameplayTags::State_Dead);
	if (ASC && ASC->HasAnyMatchingGameplayTags(BlockingTags))
	{
		return;
	}

	Movement->SetMovementMode(MOVE_Walking);
}

void UASSkillAbility::StartSkill(const FVector& AimDirection, const FVector& TargetLocation)
{
	if (ASCombatDiagnostics::IsEnabled())
	{
		ASCombatDiagnostics::Record(this, FString::Printf(TEXT("Skill.Start Aim=%s Target=%s Montage=%s HitTag=%s Authority=%d"),
			*AimDirection.ToString(), *TargetLocation.ToString(), *GetNameSafe(AnimMontage), *HitEventTag.ToString(), HasSkillAuthority()));
	}
	const bool bHasMontage = AnimMontage != nullptr;
	const bool bWaitForHitEvent = bHasMontage && HitEventTag.IsValid();

	//이 몽타주가 다른 스킬을 끊기 전에, 아직 효과를 못 낸 스킬이 있으면 효과부터 냄 (쿨타임만 돌고 안 나가는 문제 방지)
	ResolveOtherSkillsBeforeCast();

	bWaitingForHitEvent = bWaitForHitEvent;
	bHitEventReceived = false;

	//효과가 나갈 때까지(직접 끝내는 스킬은 끝날 때까지) 다른 스킬이 끊지 못하게 잠금
	if (bWaitForHitEvent || bEndAbilityManually)
	{
		AcquireCastLock();
	}

	CachedAimDirection = AimDirection;
	CachedTargetLocation = TargetLocation;
	bHasCachedAim = true;
	// Notify only confirmed server casts, never targeting previews or actor-snapped skills.
	if (HasSkillAuthority() && DamageEffectClass && !bCanHitPlayers && !bSnapToActorTarget)
	{
		const APawn* Pawn = Cast<APawn>(GetAvatarActorFromActorInfo());
		if (Pawn && Pawn->IsPlayerControlled())
		{
			const FASSkillIndicatorSettings Settings = GetIndicatorSettings();
			FASCombatTargetQuery Threat;
			Threat.Instigator = Pawn; Threat.Domain = EASCombatTargetDomain::ActorOnly;
			Threat.Direction = AimDirection.GetSafeNormal2D();
			Threat.SearchOrigin = TargetingType == EASSkillTargetingType::Location ? TargetLocation
				: Pawn->GetActorLocation() + Threat.Direction * Settings.ForwardOffset;
			Threat.SearchRadius = Settings.Radius; Threat.AngleDegrees = Settings.Angle;
			Threat.Shape = Settings.Shape == EASSkillIndicatorShape::Cone ? EASCombatTargetShape::Cone : EASCombatTargetShape::Radius;
			if (Settings.Shape == EASSkillIndicatorShape::Line)
			{
				Threat.Shape = EASCombatTargetShape::Segment;
				Threat.EndLocation = Threat.SearchOrigin + Threat.Direction * Settings.Length;
				Threat.SearchRadius = Settings.Width * 0.5f;
			}
			if (auto* Combat = GetWorld()->GetSubsystem<UASCombatTargetSubsystem>()) Combat->OnNonTargetedSkillCommitted.Broadcast(Threat);
		}
	}

	//시전 중 이동 막기 (몽타주가 있을 때만, 끝나면 EndAbility에서 해제)
	if (bStopMovementWhileCasting && bHasMontage)
	{
		BeginCastMovementLock();
	}

	if (bFaceAimDirection)
	{
		if (AActor* Avatar = GetAvatarActorFromActorInfo())
		{
			Avatar->SetActorRotation(FRotator(0.0f, CachedAimDirection.Rotation().Yaw, 0.0f));
		}
	}

	//몽타주보다 먼저 대기 시작
	if (bWaitForHitEvent)
	{
		UAbilityTask_WaitGameplayEvent* WaitHitTask = UAbilityTask_WaitGameplayEvent::WaitGameplayEvent(
			this, HitEventTag, nullptr, /*OnlyTriggerOnce*/ false, /*OnlyMatchExact*/ true);

		if (WaitHitTask)
		{
			WaitHitTask->EventReceived.AddDynamic(this, &UASSkillAbility::HandleHitEvent);
			WaitHitTask->ReadyForActivation();
		}
	}

	if (bHasMontage)
	{
		UAbilityTask_PlayMontageAndWait* PlayMontageTask =
			UAbilityTask_PlayMontageAndWait::CreatePlayMontageAndWaitProxy(
				this, NAME_None, AnimMontage, MontagePlayRate, NAME_None, /*bStopWhenAbilityEnds*/ true);

		if (PlayMontageTask)
		{
			PlayMontageTask->OnCompleted.AddDynamic(this, &UASSkillAbility::OnMontageCompleted);
			PlayMontageTask->OnBlendOut.AddDynamic(this, &UASSkillAbility::OnMontageCompleted);
			PlayMontageTask->OnInterrupted.AddDynamic(this, &UASSkillAbility::OnMontageInterrupted);
			PlayMontageTask->OnCancelled.AddDynamic(this, &UASSkillAbility::OnMontageInterrupted);
			PlayMontageTask->ReadyForActivation();

			if (!bWaitForHitEvent)
			{
				OnSkillEffect();
			}

			return;
		}
	}

	//몽타주 없음: 즉시 발동 후 종료
	OnSkillEffect();

	if (IsActive() && !bEndAbilityManually)
	{
		FinishSkill(false);
	}
}

void UASSkillAbility::EndAbility(
	const FGameplayAbilitySpecHandle Handle,
	const FGameplayAbilityActorInfo* ActorInfo,
	const FGameplayAbilityActivationInfo ActivationInfo,
	bool bReplicatedEndAbility,
	bool bWasCancelled)
{
	//정상 종료면 잠금 중 받아 둔 선입력을 이어서 발동, 끊긴 경우(경직·사망·회피 등)는 버림
	ReleaseCastLock(!bWasCancelled);

	bHasCachedAim = false;
	bIsTargeting = false;
	bIsWalkingToCast = false;
	EndCastMovementLock();
	StopTargetingInput();
	StopPendingWatch();
	DestroyRangeIndicator();

	//서버에서 조준을 기다리던 중이면 델리게이트 해제
	if (UAbilitySystemComponent* ASC = ActorInfo ? ActorInfo->AbilitySystemComponent.Get() : nullptr)
	{
		const FPredictionKey PredictionKey = ActivationInfo.GetActivationPredictionKey();
		ASC->AbilityTargetDataSetDelegate(Handle, PredictionKey).RemoveAll(this);
		ASC->AbilityTargetDataCancelledDelegate(Handle, PredictionKey).RemoveAll(this);
	}

	Super::EndAbility(Handle, ActorInfo, ActivationInfo, bReplicatedEndAbility, bWasCancelled);
}

void UASSkillAbility::OnSkillEffect_Implementation()
{
	//자식 클래스에서 구현
}

float UASSkillAbility::CalculateDamage_Implementation() const
{
	float AttackPower = 0.0f;

	if (AttackPowerAttribute.IsValid())
	{
		if (const UAbilitySystemComponent* ASC = GetAbilitySystemComponentFromActorInfo())
		{
			bool bFound = false;
			AttackPower = ASC->GetGameplayAttributeValue(AttackPowerAttribute, bFound);
		}
	}

	return FMath::Max(0.0f, BaseDamage + AttackPower * AttackPowerScale);
}

FVector UASSkillAbility::GetAimDirection_Implementation() const
{
	return bHasCachedAim ? CachedAimDirection : ComputeAimDirection();
}

FVector UASSkillAbility::ComputeAimDirection() const
{
	const AActor* Avatar = GetAvatarActorFromActorInfo();
	if (!Avatar)
	{
		return FVector::ForwardVector;
	}

	//커서는 본인 화면에서만 읽힘. 서버의 원격 플레이어는 ShouldWaitForClientAim으로 따로 처리
	FVector CursorLocation;
	if (bAimAtCursor && AASSkillRangeIndicatorActor::GetCursorWorldLocation(Cast<APawn>(Avatar), CursorLocation))
	{
		const FVector ToCursor = (CursorLocation - Avatar->GetActorLocation()).GetSafeNormal2D();
		if (!ToCursor.IsNearlyZero())
		{
			return ToCursor;
		}
	}

	return Avatar->GetActorForwardVector().GetSafeNormal2D();
}

void UASSkillAbility::ComputeAim(FVector& OutAimDirection, FVector& OutTargetLocation) const
{
	const AActor* Avatar = GetAvatarActorFromActorInfo();

	OutAimDirection = ComputeAimDirection();
	OutTargetLocation = Avatar ? Avatar->GetActorLocation() : FVector::ZeroVector;

	if (!Avatar || TargetingType != EASSkillTargetingType::Location)
	{
		return;
	}

	//커서가 없으면(AI 등) 조준 방향으로 사거리 끝
	FVector Desired;
	if (!bAimAtCursor || !AASSkillRangeIndicatorActor::GetCursorWorldLocation(Cast<APawn>(Avatar), Desired))
	{
		Desired = Avatar->GetActorLocation() + OutAimDirection * MaxCastRange;
	}
	else
	{
		//커서 근처 Actor 적에게 달라붙기 (인디케이터와 같은 규칙)
		Desired = ApplyActorSnap(Desired);
	}

	OutTargetLocation = ResolveAimLocation(Desired);

	//위치형은 목표 지점을 바라보게
	const FVector ToTarget = (OutTargetLocation - Avatar->GetActorLocation()).GetSafeNormal2D();
	if (!ToTarget.IsNearlyZero())
	{
		OutAimDirection = ToTarget;
	}
}

FVector UASSkillAbility::ResolveAimLocation(const FVector& DesiredLocation) const
{
	const AActor* Avatar = GetAvatarActorFromActorInfo();
	if (!Avatar)
	{
		return DesiredLocation;
	}

	if (TargetingType == EASSkillTargetingType::Location)
	{
		return AASSkillRangeIndicatorActor::ResolveTargetLocation(Avatar, DesiredLocation, MaxCastRange);
	}

	return Avatar->GetActorLocation();
}

FVector UASSkillAbility::GetTargetLocation() const
{
	if (bHasCachedAim)
	{
		return CachedTargetLocation;
	}

	const AActor* Avatar = GetAvatarActorFromActorInfo();
	return Avatar ? Avatar->GetActorLocation() : FVector::ZeroVector;
}

FASSkillIndicatorSettings UASSkillAbility::GetIndicatorSettings_Implementation() const
{
	FASSkillIndicatorSettings Settings;
	Settings.TargetingType = TargetingType;
	Settings.MaxCastRange = MaxCastRange;
	Settings.RangeRingRadius = TargetingType == EASSkillTargetingType::Location ? MaxCastRange : 0.0f;

	//Actor 적에게 달라붙기
	Settings.bSnapToActorTarget = bSnapToActorTarget && TargetingType == EASSkillTargetingType::Location;
	Settings.SnapRadius = SnapRadius;
	Settings.bSnapCanHitPlayers = bCanHitPlayers;

	//걸어가서 시전 모드면 커서가 사거리 밖이어도 효과 원이 커서를 따라감
	Settings.bClampToRange = !(TargetingType == EASSkillTargetingType::Location && ShouldWalkToCast());
	return Settings;
}

bool UASSkillAbility::ShouldUseRangeIndicator() const
{
	const FGameplayAbilityActorInfo* ActorInfo = GetCurrentActorInfo();

	//AI는 PlayerController가 없으므로 제외
	return bShowRangeIndicator
		&& bAimAtCursor
		&& ActorInfo
		&& ActorInfo->PlayerController.IsValid()
		&& IsLocallyControlled()
		&& GetCastMode() != EASSkillCastMode::QuickCast;
}

EASSkillCastMode UASSkillAbility::GetCastMode() const
{
	const FGameplayAbilityActorInfo* ActorInfo = GetCurrentActorInfo();
	const UASSkillSettingsSubsystem* SkillSettings = UASSkillSettingsSubsystem::Get(ActorInfo ? ActorInfo->PlayerController.Get() : nullptr);
	return SkillSettings ? SkillSettings->GetCastMode() : EASSkillCastMode::NormalCast;
}

void UASSkillAbility::BeginTargeting()
{
	bIsTargeting = true;
	bConfirmOnRelease = GetCastMode() != EASSkillCastMode::NormalCast;

	APawn* Caster = Cast<APawn>(GetAvatarActorFromActorInfo());
	if (UWorld* World = Caster ? Caster->GetWorld() : nullptr)
	{
		UClass* IndicatorClass = RangeIndicatorClass ? RangeIndicatorClass.Get() : AASSkillRangeIndicatorActor::StaticClass();

		FActorSpawnParameters SpawnParams;
		SpawnParams.Owner = Caster;
		SpawnParams.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;

		RangeIndicator = World->SpawnActor<AASSkillRangeIndicatorActor>(IndicatorClass, Caster->GetActorTransform(), SpawnParams);
		if (RangeIndicator)
		{
			RangeIndicator->InitIndicator(Caster, GetIndicatorSettings());
		}
	}

	//일반 시전: 좌클릭을 조준 확정으로 받음 (ASC가 State.Targeting을 보고 기본 공격 대신 확정 신호를 보냄)
	if (!bConfirmOnRelease)
	{
		if (UAbilitySystemComponent* ASC = GetAbilitySystemComponentFromActorInfo())
		{
			//입력은 본인 화면에서만 처리하므로 복제하지 않는 로컬 태그
			ASC->AddLooseGameplayTag(ASGameplayTags::State_Targeting);
			bAddedTargetingTag = true;
			ASC->GenericLocalConfirmCallbacks.AddDynamic(this, &UASSkillAbility::OnLocalInputConfirm);
			bBoundLocalConfirm = true;
		}
	}

	//우클릭 이동·다른 스킬 사용 감지
	StartPendingWatch();

	//범위 표시 후 빠른 시전: 발동되는 사이에 이미 키를 뗐으면 바로 시전
	if (bConfirmOnRelease)
	{
		if (const FGameplayAbilitySpec* Spec = GetCurrentAbilitySpec(); Spec && !Spec->InputPressed)
		{
			ConfirmTargeting();
		}
	}
}

void UASSkillAbility::InputPressed(
	const FGameplayAbilitySpecHandle Handle,
	const FGameplayAbilityActorInfo* ActorInfo,
	const FGameplayAbilityActivationInfo ActivationInfo)
{
	Super::InputPressed(Handle, ActorInfo, ActivationInfo);

	if (bIsTargeting && !bConfirmOnRelease)
	{
		CancelPendingCast();
	}
}

void UASSkillAbility::OnLocalInputConfirm()
{
	//LocalInputConfirm은 호출 후 구독을 비우므로 표시만 정리
	bBoundLocalConfirm = false;

	if (bIsTargeting && !bConfirmOnRelease)
	{
		ConfirmTargeting();
	}
}

void UASSkillAbility::StopTargetingInput()
{
	if (UAbilitySystemComponent* ASC = GetAbilitySystemComponentFromActorInfo())
	{
		if (bAddedTargetingTag)
		{
			ASC->RemoveLooseGameplayTag(ASGameplayTags::State_Targeting);
		}

		if (bBoundLocalConfirm)
		{
			ASC->GenericLocalConfirmCallbacks.RemoveDynamic(this, &UASSkillAbility::OnLocalInputConfirm);
		}
	}

	bAddedTargetingTag = false;
	bBoundLocalConfirm = false;
}

void UASSkillAbility::InputReleased(
	const FGameplayAbilitySpecHandle Handle,
	const FGameplayAbilityActorInfo* ActorInfo,
	const FGameplayAbilityActivationInfo ActivationInfo)
{
	Super::InputReleased(Handle, ActorInfo, ActivationInfo);

	if (bIsTargeting && bConfirmOnRelease)
	{
		ConfirmTargeting();
	}
}

void UASSkillAbility::ConfirmTargeting()
{
	if (!bIsTargeting)
	{
		return;
	}

	bIsTargeting = false;
	StopTargetingInput();

	FVector AimDirection;
	FVector TargetLocation;
	ComputeAim(AimDirection, TargetLocation);

	//사거리 밖을 지정했고 걸어가서 시전 모드면 이동 후 시전
	FVector WalkTarget;
	if (GetOutOfRangeWalkTarget(WalkTarget))
	{
		BeginWalkToCast(WalkTarget);
		return;
	}

	StopPendingWatch();
	DestroyRangeIndicator();
	CastAtTarget(AimDirection, TargetLocation);
}

void UASSkillAbility::CastAtTarget(const FVector& AimDirection, const FVector& TargetLocation)
{
	UAbilitySystemComponent* ASC = GetAbilitySystemComponentFromActorInfo();
	if (!ASC)
	{
		EndAbility(CurrentSpecHandle, CurrentActorInfo, CurrentActivationInfo, true, true);
		return;
	}

	//발동 순간이 지났으므로 예측 창을 새로 열어야 클라이언트의 비용·쿨타임 차감이 서버와 맞음
	FScopedPredictionWindow ScopedPrediction(ASC, !HasSkillAuthority());

	if (!CommitAbility(CurrentSpecHandle, CurrentActorInfo, CurrentActivationInfo))
	{
		EndAbility(CurrentSpecHandle, CurrentActorInfo, CurrentActivationInfo, true, true);
		return;
	}

	if (AASPlayerController* PlayerController = Cast<AASPlayerController>(CurrentActorInfo->PlayerController.Get()))
	{
		PlayerController->CancelMovementForCommittedAbility();
	}

	if (!HasSkillAuthority())
	{
		SendAimToServer(AimDirection, TargetLocation);
	}

	StartSkill(AimDirection, TargetLocation);
}

bool UASSkillAbility::ShouldWalkToCast() const
{
	const FGameplayAbilityActorInfo* ActorInfo = GetCurrentActorInfo();
	const APlayerController* PlayerController = ActorInfo ? ActorInfo->PlayerController.Get() : nullptr;

	//설정은 로컬 플레이어에만 있음 (서버의 원격 플레이어·AI는 걸어가기 판단을 하지 않음)
	const UASSkillSettingsSubsystem* SkillSettings = UASSkillSettingsSubsystem::Get(PlayerController);
	return SkillSettings && SkillSettings->GetWalkToCastWhenOutOfRange();
}

FVector UASSkillAbility::ApplyActorSnap(const FVector& CursorLocation) const
{
	const AActor* Avatar = GetAvatarActorFromActorInfo();
	if (!bSnapToActorTarget || TargetingType != EASSkillTargetingType::Location || !Avatar)
	{
		return CursorLocation;
	}

	const AActor* SnapActor = AASSkillRangeIndicatorActor::FindSnapActor(
		Avatar, CursorLocation, SnapRadius, MaxCastRange, !ShouldWalkToCast(), bCanHitPlayers);
	return SnapActor ? SnapActor->GetActorLocation() : CursorLocation;
}

bool UASSkillAbility::GetOutOfRangeWalkTarget(FVector& OutTargetLocation) const
{
	if (TargetingType != EASSkillTargetingType::Location || !ShouldWalkToCast())
	{
		return false;
	}

	const AActor* Avatar = GetAvatarActorFromActorInfo();
	FVector CursorLocation;
	if (!Avatar || !AASSkillRangeIndicatorActor::GetCursorWorldLocation(Cast<APawn>(Avatar), CursorLocation))
	{
		return false;
	}

	//사거리 제한 없이 바닥 높이만 맞춘 커서 위치 (달라붙을 적이 있으면 그 적 위치)
	OutTargetLocation = AASSkillRangeIndicatorActor::ResolveTargetLocation(Avatar, ApplyActorSnap(CursorLocation), 0.0f);
	return FVector::DistSquared2D(Avatar->GetActorLocation(), OutTargetLocation) > FMath::Square(MaxCastRange);
}

void UASSkillAbility::BeginWalkToCast(const FVector& InTargetLocation)
{
	const AActor* Avatar = GetAvatarActorFromActorInfo();
	UWorld* World = Avatar ? Avatar->GetWorld() : nullptr;
	const FGameplayAbilityActorInfo* ActorInfo = GetCurrentActorInfo();
	APlayerController* PlayerController = ActorInfo ? ActorInfo->PlayerController.Get() : nullptr;

	if (!World || !PlayerController)
	{
		CancelPendingCast();
		return;
	}

	bIsWalkingToCast = true;
	WalkTargetLocation = InTargetLocation;
	WalkStartTime = World->GetTimeSeconds();

	//걷는 동안은 범위 표시를 지움 (롤과 같음)
	DestroyRangeIndicator();

	//클릭 이동과 같은 경로찾기 이동
	if (AASPlayerController* ASPlayerController = Cast<AASPlayerController>(PlayerController))
	{
		// 위치를 확정해 스킬 전용 이동을 시작했으므로 기존 공격 이동은 더 이상
		// 새 길찾기 요청을 덮어쓰면 안 된다. 비용·쿨타임은 사거리 진입 시 커밋한다.
		ASPlayerController->GetAttackMoveComponent()->CancelAttackMove();
		ASPlayerController->RequestMoveTo(InTargetLocation);
	}
	else
	{
		UAIBlueprintHelperLibrary::SimpleMoveToLocation(PlayerController, InTargetLocation);
	}

	//방금 보낸 이동 요청 번호를 기록 (이후 바뀌면 다른 이동 명령)
	StartPendingWatch();
	UpdatePendingCast();
}

void UASSkillAbility::StartPendingWatch()
{
	const FGameplayAbilityActorInfo* ActorInfo = GetCurrentActorInfo();
	APlayerController* PlayerController = ActorInfo ? ActorInfo->PlayerController.Get() : nullptr;

	WatchedPathFollowing = PlayerController ? PlayerController->FindComponentByClass<UPathFollowingComponent>() : nullptr;
	WatchedMoveRequestId = WatchedPathFollowing.IsValid() ? WatchedPathFollowing->GetCurrentRequestId() : FAIRequestID::InvalidRequest;

	UAbilitySystemComponent* ASC = GetAbilitySystemComponentFromActorInfo();
	if (ASC && !OtherAbilityActivatedHandle.IsValid())
	{
		OtherAbilityActivatedHandle = ASC->AbilityActivatedCallbacks.AddUObject(this, &UASSkillAbility::OnOtherAbilityActivated);
		OtherAbilityFailedHandle = ASC->AbilityFailedCallbacks.AddUObject(this, &UASSkillAbility::OnOtherAbilityFailed);
	}

	const AActor* Avatar = GetAvatarActorFromActorInfo();
	if (UWorld* World = Avatar ? Avatar->GetWorld() : nullptr)
	{
		FTimerManager& TimerManager = World->GetTimerManager();
		if (!TimerManager.IsTimerActive(PendingWatchTimerHandle))
		{
			TimerManager.SetTimer(PendingWatchTimerHandle,
				FTimerDelegate::CreateUObject(this, &UASSkillAbility::UpdatePendingCast), 0.05f, true);
		}
	}
}

void UASSkillAbility::StopPendingWatch()
{
	if (const AActor* Avatar = GetAvatarActorFromActorInfo())
	{
		if (UWorld* World = Avatar->GetWorld())
		{
			World->GetTimerManager().ClearTimer(PendingWatchTimerHandle);
		}
	}

	if (UAbilitySystemComponent* ASC = GetAbilitySystemComponentFromActorInfo())
	{
		ASC->AbilityActivatedCallbacks.Remove(OtherAbilityActivatedHandle);
		ASC->AbilityFailedCallbacks.Remove(OtherAbilityFailedHandle);
	}

	OtherAbilityActivatedHandle.Reset();
	OtherAbilityFailedHandle.Reset();
	WatchedPathFollowing.Reset();
}

void UASSkillAbility::UpdatePendingCast()
{
	const AActor* Avatar = GetAvatarActorFromActorInfo();
	const UWorld* World = Avatar ? Avatar->GetWorld() : nullptr;
	if (!World)
	{
		CancelPendingCast();
		return;
	}

	//새 이동 명령 = 유효한 요청 번호가 기록한 번호와 다름
	//이동이 끝나면 번호가 Invalid로 초기화되므로 그건 새 명령으로 보지 않음
	const UPathFollowingComponent* PathFollowing = WatchedPathFollowing.Get();
	const FAIRequestID CurrentMoveRequestId = PathFollowing ? PathFollowing->GetCurrentRequestId() : FAIRequestID::InvalidRequest;
	const bool bMoveReplaced = CurrentMoveRequestId.IsValid() && !(CurrentMoveRequestId == WatchedMoveRequestId);

	if (bIsTargeting)
	{
		//일반 시전 조준 중 우클릭 이동 → 조준 취소 (이동은 그대로 진행)
		//범위 표시 후 빠른 시전은 키를 누른 채 이동할 수 있으므로 취소하지 않음
		if (!bConfirmOnRelease && bMoveReplaced)
		{
			CancelPendingCast();
		}
		return;
	}

	if (!bIsWalkingToCast)
	{
		StopPendingWatch();
		return;
	}

	//사거리 안에 들어오면 멈추고 시전
	if (FVector::DistSquared2D(Avatar->GetActorLocation(), WalkTargetLocation) <= FMath::Square(MaxCastRange))
	{
		const FVector TargetLocation = WalkTargetLocation;
		bIsWalkingToCast = false;
		StopPendingWatch();

		if (const FGameplayAbilityActorInfo* ActorInfo = GetCurrentActorInfo())
		{
			if (APlayerController* PlayerController = ActorInfo->PlayerController.Get())
			{
				PlayerController->StopMovement();
			}
		}

		FVector AimDirection = (TargetLocation - Avatar->GetActorLocation()).GetSafeNormal2D();
		if (AimDirection.IsNearlyZero())
		{
			AimDirection = Avatar->GetActorForwardVector().GetSafeNormal2D();
		}

		CastAtTarget(AimDirection, TargetLocation);
		return;
	}

	//시간 초과
	if (World->GetTimeSeconds() - WalkStartTime > WalkToCastTimeout)
	{
		CancelPendingCast();
		return;
	}

	//다른 이동 명령이 들어왔거나, 이동이 멈춤 (갈 수 없는 곳 등)
	if (bMoveReplaced || (PathFollowing && PathFollowing->GetStatus() == EPathFollowingStatus::Idle))
	{
		CancelPendingCast();
	}
}

void UASSkillAbility::CancelPendingCast()
{
	//조준·걸어가기 정리는 EndAbility에서 함
	EndAbility(CurrentSpecHandle, CurrentActorInfo, CurrentActivationInfo, true, true);
}

void UASSkillAbility::OnOtherAbilityActivated(UGameplayAbility* ActivatedAbility)
{
	if ((bIsTargeting || bIsWalkingToCast) && ActivatedAbility != this)
	{
		CancelPendingCast();
	}
}

void UASSkillAbility::OnOtherAbilityFailed(const UGameplayAbility* FailedAbility, const FGameplayTagContainer& FailureTags)
{
	if (!(bIsTargeting || bIsWalkingToCast) || !FailedAbility || FailedAbility == this || FailedAbility->GetClass() == GetClass())
	{
		return;
	}

	// 쿨타임·비용 부족은 현재 조준 중인 스킬과 무관한 정상적인 입력 실패다.
	// 이 경우 기존 조준/걸어가서 시전을 취소하거나 실패한 스킬을 재시도하면 안 된다.
	const UAbilitySystemGlobals& AbilitySystemGlobals = UAbilitySystemGlobals::Get();
	if (FailureTags.HasTagExact(AbilitySystemGlobals.ActivateFailCooldownTag)
		|| FailureTags.HasTagExact(AbilitySystemGlobals.ActivateFailCostTag))
	{
		return;
	}

	//다른 스킬의 시전 잠금으로 막힌 입력은 그 스킬이 선입력으로 처리하므로 여기서 건드리지 않음
	if (FailureTags.HasTagExact(ASGameplayTags::State_Skill_CastLock))
	{
		return;
	}

	//조준·이동 중인 이 스킬 때문에 막혔을 수 있으므로, 취소한 뒤 다음 틱에 그 스킬을 다시 발동
	UAbilitySystemComponent* ASC = GetAbilitySystemComponentFromActorInfo();
	const FGameplayAbilitySpec* FailedSpec = ASC ? ASC->FindAbilitySpecFromClass(FailedAbility->GetClass()) : nullptr;
	const FGameplayAbilitySpecHandle RetryHandle = FailedSpec ? FailedSpec->Handle : FGameplayAbilitySpecHandle();

	const AActor* Avatar = GetAvatarActorFromActorInfo();
	UWorld* World = Avatar ? Avatar->GetWorld() : nullptr;

	CancelPendingCast();

	if (ASC && World && RetryHandle.IsValid())
	{
		TWeakObjectPtr<UAbilitySystemComponent> WeakASC = ASC;
		World->GetTimerManager().SetTimerForNextTick(FTimerDelegate::CreateWeakLambda(ASC, [WeakASC, RetryHandle]()
		{
			if (UAbilitySystemComponent* RetryASC = WeakASC.Get())
			{
				RetryASC->TryActivateAbility(RetryHandle);
			}
		}));
	}
}

void UASSkillAbility::DestroyRangeIndicator()
{
	if (IsValid(RangeIndicator))
	{
		RangeIndicator->Destroy();
	}

	RangeIndicator = nullptr;
}

bool UASSkillAbility::ShouldWaitForClientAim() const
{
	return bAimAtCursor && HasSkillAuthority() && !IsLocallyControlled();
}

void UASSkillAbility::SendAimToServer(const FVector& AimDirection, const FVector& TargetLocation)
{
	UAbilitySystemComponent* ASC = GetAbilitySystemComponentFromActorInfo();
	if (!ASC)
	{
		return;
	}

	//회전 = 조준 방향, 위치 = 목표 지점
	FGameplayAbilityTargetData_LocationInfo* AimData = new FGameplayAbilityTargetData_LocationInfo();
	AimData->TargetLocation.LocationType = EGameplayAbilityTargetingLocationType::LiteralTransform;
	AimData->TargetLocation.LiteralTransform = FTransform(AimDirection.Rotation(), TargetLocation);

	FGameplayAbilityTargetDataHandle TargetData;
	TargetData.Add(AimData);

	ASC->CallServerSetReplicatedTargetData(
		CurrentSpecHandle,
		CurrentActivationInfo.GetActivationPredictionKey(),
		TargetData,
		FGameplayTag(),
		ASC->ScopedPredictionKey);
}

void UASSkillAbility::WaitForClientAim()
{
	UAbilitySystemComponent* ASC = GetAbilitySystemComponentFromActorInfo();
	if (!ASC)
	{
		EndAbility(CurrentSpecHandle, CurrentActorInfo, CurrentActivationInfo, true, true);
		return;
	}

	const FPredictionKey PredictionKey = CurrentActivationInfo.GetActivationPredictionKey();
	ASC->AbilityTargetDataSetDelegate(CurrentSpecHandle, PredictionKey).AddUObject(this, &UASSkillAbility::OnClientAimReceived);
	ASC->AbilityTargetDataCancelledDelegate(CurrentSpecHandle, PredictionKey).AddUObject(this, &UASSkillAbility::OnClientAimCancelled);

	//데이터가 발동보다 먼저 도착했으면 바로 처리
	ASC->CallReplicatedTargetDataDelegatesIfSet(CurrentSpecHandle, PredictionKey);
}

void UASSkillAbility::OnClientAimReceived(const FGameplayAbilityTargetDataHandle& Data, FGameplayTag ApplicationTag)
{
	//이미 시작했으면 무시 (중복 수신 방지)
	if (bHasCachedAim)
	{
		return;
	}

	//받은 데이터는 바로 비움. 남겨 두면 다음 발동에 섞임
	if (UAbilitySystemComponent* ASC = GetAbilitySystemComponentFromActorInfo())
	{
		ASC->ConsumeClientReplicatedTargetData(CurrentSpecHandle, CurrentActivationInfo.GetActivationPredictionKey());
	}

	const AActor* Avatar = GetAvatarActorFromActorInfo();

	FVector AimDirection = FVector::ZeroVector;
	FVector TargetLocation = Avatar ? Avatar->GetActorLocation() : FVector::ZeroVector;

	const FGameplayAbilityTargetData* AimData = Data.Get(0);
	if (AimData && AimData->HasEndPoint())
	{
		const FTransform AimTransform = AimData->GetEndPointTransform();
		AimDirection = AimTransform.GetRotation().Vector().GetSafeNormal2D();
		TargetLocation = AimTransform.GetLocation();
	}

	if (AimDirection.IsNearlyZero())
	{
		AimDirection = ComputeAimDirection();
	}

	//서버에서 한 번 더 사거리 제한 (잘못된 값 방지)
	TargetLocation = ResolveAimLocation(TargetLocation);

	//예측 창 안이므로 클라이언트의 예측 차감과 맞춰짐
	if (!CommitAbility(CurrentSpecHandle, CurrentActorInfo, CurrentActivationInfo))
	{
		EndAbility(CurrentSpecHandle, CurrentActorInfo, CurrentActivationInfo, true, true);
		return;
	}

	if (AASPlayerController* PlayerController = Cast<AASPlayerController>(CurrentActorInfo->PlayerController.Get()))
	{
		PlayerController->CancelMovementForCommittedAbility();
	}

	StartSkill(AimDirection, TargetLocation);
}

void UASSkillAbility::OnClientAimCancelled()
{
	EndAbility(CurrentSpecHandle, CurrentActorInfo, CurrentActivationInfo, true, true);
}

ACharacter* UASSkillAbility::GetOwnerCharacter() const
{
	// Owner는 PlayerState일 수 있다. Ability 종료 중에는 CurrentActorInfo가 이미 해제될 수 있으므로
	// GetAvatarActorFromActorInfo() 대신 명시적으로 유효성을 확인한다.
	const FGameplayAbilityActorInfo* ActorInfo = GetCurrentActorInfo();
	return ActorInfo ? Cast<ACharacter>(ActorInfo->AvatarActor.Get()) : nullptr;
}

bool UASSkillAbility::ShouldDrawDebug() const
{
	return bDrawDebug && ASSkillDamageDebug::IsSkillDrawEnabled();
}

bool UASSkillAbility::HasSkillAuthority() const
{
	const FGameplayAbilityActorInfo* ActorInfo = GetCurrentActorInfo();
	return ActorInfo && ActorInfo->IsNetAuthority();
}

bool UASSkillAbility::IsValidSkillTarget(const AActor* Target, const AActor* Instigator, bool bCanHitPlayers)
{
	return UASCombatTargetSubsystem::IsValidActorTarget(Target, Instigator, bCanHitPlayers);
}

TArray<AActor*> UASSkillAbility::FindSkillTargets(const UWorld* World, const FVector& Center, float Radius, const AActor* Instigator, bool bCanHitPlayers)
{
	const UASCombatTargetSubsystem* CombatTargets = World
		? World->GetSubsystem<UASCombatTargetSubsystem>()
		: nullptr;
	if (!CombatTargets)
	{
		return TArray<AActor*>();
	}

	FASCombatTargetQuery Query;
	Query.SearchOrigin = Center;
	Query.SearchRadius = Radius;
	Query.Instigator = Instigator;
	Query.Domain = EASCombatTargetDomain::ActorOnly;
	Query.bCanHitPlayers = bCanHitPlayers;
	Query.bRequireAlive = false;
	return CombatTargets->FindActorTargets(Query);
}

void UASSkillAbility::ApplyDamageSpecToTarget(const FGameplayEffectSpecHandle& DamageSpec, AActor* Target)
{
	UASCombatTargetSubsystem::ApplyEffectSpecToActor(DamageSpec, Target);
}

TArray<AActor*> UASSkillAbility::FindTargetsInRadius(const FVector& Center, float Radius) const
{
	const AActor* Avatar = GetAvatarActorFromActorInfo();
	const UWorld* World = Avatar ? Avatar->GetWorld() : nullptr;
	const UASCombatTargetSubsystem* CombatTargets = World
		? World->GetSubsystem<UASCombatTargetSubsystem>()
		: nullptr;
	FASCombatTargetQuery Query;
	Query.SearchOrigin = Center;
	Query.SearchRadius = Radius;
	Query.Instigator = Avatar;
	Query.Domain = EASCombatTargetDomain::ActorOnly;
	Query.bCanHitPlayers = bCanHitPlayers;
	Query.bRequireAlive = false;
	TArray<AActor*> Targets = CombatTargets ? CombatTargets->FindActorTargets(Query) : TArray<AActor*>();

	if (ShouldDrawDebug() && World)
	{
		DrawDebugSphere(World, Center, Radius, 16, Targets.Num() > 0 ? FColor::Red : FColor::Green, false, 1.0f);
	}

	return Targets;
}

FGameplayEffectSpecHandle UASSkillAbility::MakeDamageSpec() const
{
	if (!DamageEffectClass)
	{
		return FGameplayEffectSpecHandle();
	}

	FGameplayEffectSpecHandle SpecHandle = MakeOutgoingGameplayEffectSpec(DamageEffectClass, GetAbilityLevel());
	if (SpecHandle.IsValid())
	{
		//Health에 더하므로 음수
		SpecHandle.Data->SetSetByCallerMagnitude(ASGameplayTags::Data_Damage, -CalculateDamage());
	}

	return SpecHandle;
}

void UASSkillAbility::ApplySkillDamage(AActor* Target)
{
	if (!HasSkillAuthority())
	{
		return;
	}

	UASCombatTargetSubsystem::ApplyEffectSpecToActor(MakeDamageSpec(), Target);
}

void UASSkillAbility::HandleHitEvent(FGameplayEventData Payload)
{
	ASCombatDiagnostics::Record(this, TEXT("Skill.HitEvent"));
	bHitEventReceived = true;
	OnSkillEffect();

	//효과가 나갔으니 후딜레이는 다음 스킬로 끊을 수 있음 (직접 끝내는 스킬은 끝날 때 해제)
	if (!bEndAbilityManually)
	{
		ReleaseCastLock(true);
	}
}

void UASSkillAbility::OnMontageCompleted()
{
	ASCombatDiagnostics::Record(this, TEXT("Skill.MontageCompleted"));
	if (!bEndAbilityManually)
	{
		FinishSkill(false);
	}
}

void UASSkillAbility::OnMontageInterrupted()
{
	ASCombatDiagnostics::Record(this, TEXT("Skill.MontageInterrupted"));
	FinishSkill(true);
}

void UASSkillAbility::FinishSkill(bool bWasCancelled)
{
#if !UE_BUILD_SHIPPING
	if (bWaitingForHitEvent && !bHitEventReceived && !bWasCancelled)
	{
		UE_LOG(LogTemp, Warning, TEXT("[Skill] %s: %s에 '%s' AnimNotify가 없습니다."),
			*GetName(), *GetNameSafe(AnimMontage), *HitEventTag.ToString());
	}
#endif

	bWaitingForHitEvent = false;

	EndAbility(CurrentSpecHandle, CurrentActorInfo, CurrentActivationInfo, true, bWasCancelled);
}

bool UASSkillAbility::CanActivateAbility(
	const FGameplayAbilitySpecHandle Handle,
	const FGameplayAbilityActorInfo* ActorInfo,
	const FGameplayTagContainer* SourceTags,
	const FGameplayTagContainer* TargetTags,
	FGameplayTagContainer* OptionalRelevantTags) const
{
	if (!Super::CanActivateAbility(Handle, ActorInfo, SourceTags, TargetTags, OptionalRelevantTags))
	{
		return false;
	}

	//본인 키 입력으로 발동할 때만 검사 (패시브·자동 발동은 그대로)
	//서버의 원격 플레이어는 검사하지 않음: 클라이언트가 이미 순서를 맞춰 보내고, 서버는 ResolveOtherSkillsBeforeCast로 처리
	if (!ActorInfo || !ActorInfo->IsLocallyControlled())
	{
		return true;
	}

	const UAbilitySystemComponent* ASC = ActorInfo->AbilitySystemComponent.Get();
	const FGameplayAbilitySpec* Spec = ASC ? ASC->FindAbilitySpecFromHandle(Handle) : nullptr;
	if (Spec && Spec->InputPressed && ASC->HasMatchingGameplayTag(ASGameplayTags::State_Skill_CastLock))
	{
		if (OptionalRelevantTags)
		{
			OptionalRelevantTags->AddTag(ASGameplayTags::State_Skill_CastLock);
		}
		return false;
	}

	return true;
}

void UASSkillAbility::AcquireCastLock()
{
	UAbilitySystemComponent* ASC = GetAbilitySystemComponentFromActorInfo();
	if (bHoldingCastLock || !ASC)
	{
		return;
	}

	//로컬 태그 (복제 안 함). 서버·클라이언트가 각자 붙이고 뗌
	ASC->AddLooseGameplayTag(ASGameplayTags::State_Skill_CastLock);
	//이동을 막지 않는 스킬도 이 구간엔 기본 공격(State.Casting으로 막힘)이 끼어들어 몽타주를 끊지 못하게
	ASC->AddLooseGameplayTag(ASGameplayTags::State_Casting);
	bHoldingCastLock = true;
	BufferedSkillHandle = FGameplayAbilitySpecHandle();
	bBufferedConfirm = false;

	//선입력은 키를 누른 본인 화면에서만 받음
	if (IsLocallyControlled())
	{
		CastLockBlockedHandle = ASC->AbilityFailedCallbacks.AddUObject(this, &UASSkillAbility::OnSkillBlockedDuringCastLock);
	}
}

void UASSkillAbility::ReleaseCastLock(bool bFireBufferedSkill)
{
	if (!bHoldingCastLock)
	{
		return;
	}
	bHoldingCastLock = false;

	const FGameplayAbilitySpecHandle SkillToFire = BufferedSkillHandle;
	const bool bConfirmAfterFire = bBufferedConfirm;
	BufferedSkillHandle = FGameplayAbilitySpecHandle();
	bBufferedConfirm = false;
	ClearBufferTargeting();

	UAbilitySystemComponent* ASC = GetAbilitySystemComponentFromActorInfo();
	if (!ASC)
	{
		return;
	}

	ASC->RemoveLooseGameplayTag(ASGameplayTags::State_Skill_CastLock);
	ASC->RemoveLooseGameplayTag(ASGameplayTags::State_Casting);
	ASC->AbilityFailedCallbacks.Remove(CastLockBlockedHandle);
	CastLockBlockedHandle.Reset();

	//몽타주 노티파이 처리 중일 수 있으므로 다음 틱에 발동 (발동 조건은 그때 다시 검사됨)
	const AActor* Avatar = GetAvatarActorFromActorInfo();
	UWorld* World = Avatar ? Avatar->GetWorld() : nullptr;
	if (bFireBufferedSkill && SkillToFire.IsValid() && World)
	{
		TWeakObjectPtr<UAbilitySystemComponent> WeakASC = ASC;
		World->GetTimerManager().SetTimerForNextTick(FTimerDelegate::CreateWeakLambda(ASC, [WeakASC, SkillToFire, bConfirmAfterFire]()
		{
			UAbilitySystemComponent* BufferedASC = WeakASC.Get();
			if (!BufferedASC || !BufferedASC->TryActivateAbility(SkillToFire))
			{
				return;
			}

			//일반 시전으로 조준에 들어갔고 잠금 중에 좌클릭도 눌렀으면 바로 확정 (현재 커서 위치로 시전)
			if (bConfirmAfterFire && BufferedASC->HasMatchingGameplayTag(ASGameplayTags::State_Targeting))
			{
				BufferedASC->LocalInputConfirm();
			}
		}));
	}
}

void UASSkillAbility::OnSkillBlockedDuringCastLock(const UGameplayAbility* FailedAbility, const FGameplayTagContainer& FailureTags)
{
	if (!bHoldingCastLock || !FailedAbility || !FailureTags.HasTagExact(ASGameplayTags::State_Skill_CastLock))
	{
		return;
	}

	const UAbilitySystemComponent* ASC = GetAbilitySystemComponentFromActorInfo();
	if (const FGameplayAbilitySpec* FailedSpec = ASC ? ASC->FindAbilitySpecFromClass(FailedAbility->GetClass()) : nullptr)
	{
		//여러 개 눌렀으면 마지막 입력만 이어서 발동 (확정 클릭은 새 스킬 기준으로 다시 받음)
		BufferedSkillHandle = FailedSpec->Handle;
		bBufferedConfirm = false;
		BeginBufferTargeting();
	}
}

void UASSkillAbility::BeginBufferTargeting()
{
	UAbilitySystemComponent* ASC = GetAbilitySystemComponentFromActorInfo();
	if (!ASC)
	{
		return;
	}

	//선입력이 생기면 조준 중으로 취급: ASC가 좌클릭을 기본 공격 대신 LocalInputConfirm으로 보냄
	if (!bAddedBufferTargetingTag)
	{
		ASC->AddLooseGameplayTag(ASGameplayTags::State_Targeting);
		bAddedBufferTargetingTag = true;
	}

	//LocalInputConfirm/Cancel은 호출 후 구독을 비우므로 새 선입력마다 다시 구독
	if (!bBoundBufferConfirm)
	{
		ASC->GenericLocalConfirmCallbacks.AddDynamic(this, &UASSkillAbility::OnBufferedSkillConfirm);
		bBoundBufferConfirm = true;
	}
	if (!bBoundBufferCancel)
	{
		ASC->GenericLocalCancelCallbacks.AddDynamic(this, &UASSkillAbility::OnBufferedSkillCancel);
		bBoundBufferCancel = true;
	}
}

void UASSkillAbility::ClearBufferTargeting()
{
	UAbilitySystemComponent* ASC = GetAbilitySystemComponentFromActorInfo();
	if (ASC)
	{
		if (bAddedBufferTargetingTag)
		{
			ASC->RemoveLooseGameplayTag(ASGameplayTags::State_Targeting);
		}
		if (bBoundBufferConfirm)
		{
			ASC->GenericLocalConfirmCallbacks.RemoveDynamic(this, &UASSkillAbility::OnBufferedSkillConfirm);
		}
		if (bBoundBufferCancel)
		{
			ASC->GenericLocalCancelCallbacks.RemoveDynamic(this, &UASSkillAbility::OnBufferedSkillCancel);
		}
	}

	bAddedBufferTargetingTag = false;
	bBoundBufferConfirm = false;
	bBoundBufferCancel = false;
}

void UASSkillAbility::OnBufferedSkillConfirm()
{
	//LocalInputConfirm은 호출 후 구독을 비우므로 표시만 정리
	bBoundBufferConfirm = false;

	if (bHoldingCastLock && BufferedSkillHandle.IsValid())
	{
		bBufferedConfirm = true;
	}
}

void UASSkillAbility::OnBufferedSkillCancel()
{
	//우클릭 이동·A·상호작용 등으로 취소하면 받아 둔 선입력도 버림
	bBoundBufferCancel = false;
	BufferedSkillHandle = FGameplayAbilitySpecHandle();
	bBufferedConfirm = false;
	ClearBufferTargeting();
}

void UASSkillAbility::ResolveOtherSkillsBeforeCast()
{
	UAbilitySystemComponent* ASC = GetAbilitySystemComponentFromActorInfo();
	if (!ASC)
	{
		return;
	}

	//효과를 내는 중 목록이 바뀔 수 있어서 먼저 모아 둠
	TArray<UASSkillAbility*> LockedSkills;
	for (const FGameplayAbilitySpec& Spec : ASC->GetActivatableAbilities())
	{
		UASSkillAbility* Skill = Spec.IsActive() ? Cast<UASSkillAbility>(Spec.GetPrimaryInstance()) : nullptr;
		if (Skill && Skill != this && Skill->bHoldingCastLock)
		{
			LockedSkills.Add(Skill);
		}
	}

	for (UASSkillAbility* Skill : LockedSkills)
	{
		Skill->ResolvePendingHitBeforeInterrupt();
	}
}

void UASSkillAbility::ResolvePendingHitBeforeInterrupt()
{
	//이미 커밋(쿨타임·비용 차감)했는데 노티파이 전에 끊기게 됐으면 효과를 지금 냄
	if (IsActive() && bWaitingForHitEvent && !bHitEventReceived)
	{
		ASCombatDiagnostics::Record(this, TEXT("Skill.HitResolvedBeforeInterrupt"));
		bHitEventReceived = true;
		OnSkillEffect();
	}

	//곧 새 스킬 몽타주에 끊기므로 잠금만 풀고 선입력은 버림
	ReleaseCastLock(false);
}

const FASSkillStatsRow* UASSkillAbility::FindSkillStats() const
{
	const FASSkillStatsRow* BaseStats = SkillData ? SkillData->FindStats() : nullptr;
	if (!BaseStats)
	{
		return nullptr;
	}

	//강화가 없으면 DT 원본 그대로
	const UASSkillUpgradeComponent* Upgrades = FindSkillUpgradeComponent();
	if (!Upgrades || !Upgrades->HasUpgradesFor(SkillData))
	{
		return BaseStats;
	}

	//원본 복사 -> 장부 수치 적용 (클라이언트도 장부를 복제받아 같은 값으로 예측)
	UpgradedStatsCache = *BaseStats;
	Upgrades->ApplyStatModifiers(SkillData, UpgradedStatsCache);
	return &UpgradedStatsCache;
}

const UASSkillUpgradeComponent* UASSkillAbility::FindSkillUpgradeComponent() const
{
	//ASC가 PlayerState에 있으므로 OwnerActor = PlayerState
	const FGameplayAbilityActorInfo* Info = GetCurrentActorInfo();
	const AActor* Owner = Info ? Info->OwnerActor.Get() : nullptr;
	return Owner ? Owner->FindComponentByClass<UASSkillUpgradeComponent>() : nullptr;
}

bool UASSkillAbility::HasSkillUpgrade(FGameplayTag UpgradeTag) const
{
	const UASSkillUpgradeComponent* Upgrades = FindSkillUpgradeComponent();
	return Upgrades && Upgrades->HasUpgradeTag(UpgradeTag);
}

float UASSkillAbility::GetUpgradedValue(FName StatName, float BaseValue) const
{
	const UASSkillUpgradeComponent* Upgrades = FindSkillUpgradeComponent();
	return Upgrades ? Upgrades->GetModifiedValue(SkillData, StatName, BaseValue) : BaseValue;
}

void UASSkillAbility::ApplySkillStats(const FASSkillStatsRow& Stats)
{
	BaseDamage = Stats.BaseDamage;
	AttackPowerScale = Stats.AttackPowerScale;
	MaxCastRange = Stats.MaxCastRange;
}

namespace ASSkillAbilityCheat
{
	//치트 태그(DebugSkillNoCost / DebugSkillNoCooldown)가 시전자 ASC에 있는가
	bool HasTag(const FGameplayAbilityActorInfo* ActorInfo, const FGameplayTag& Tag)
	{
		const UAbilitySystemComponent* ASC = ActorInfo ? ActorInfo->AbilitySystemComponent.Get() : nullptr;
		return ASC && ASC->HasMatchingGameplayTag(Tag);
	}
}

void UASSkillAbility::ApplyCooldown(
	const FGameplayAbilitySpecHandle Handle,
	const FGameplayAbilityActorInfo* ActorInfo,
	const FGameplayAbilityActivationInfo ActivationInfo) const
{
	if (ASSkillAbilityCheat::HasTag(ActorInfo, ASGameplayTags::Cheat_Skill_NoCooldown))
	{
		return;
	}

	const UGameplayEffect* CooldownGE = GetCooldownGameplayEffect();
	const FASSkillStatsRow* Stats = FindSkillStats();
	const bool bOverrideDuration = Stats && Stats->Cooldown > 0.0f;
	const bool bAddTag = SkillData && SkillData->CooldownTag.IsValid();
	const UAbilitySystemComponent* ASC = ActorInfo ? ActorInfo->AbilitySystemComponent.Get() : nullptr;
	const FGameplayAbilitySpec* AbilitySpec = ASC ? ASC->FindAbilitySpecFromHandle(Handle) : nullptr;
	const auto IsBasicSkillSlot = [&](FGameplayTag Tag)
	{
		return GetAssetTags().HasTagExact(Tag) || AbilitySpec->GetDynamicSpecSourceTags().HasTagExact(Tag);
	};
	const bool bBasicSkill = AbilitySpec && (IsBasicSkillSlot(ASGameplayTags::InputTag_Skill_Q)
		|| IsBasicSkillSlot(ASGameplayTags::InputTag_Skill_W) || IsBasicSkillSlot(ASGameplayTags::InputTag_Skill_E));
	const float Reduction = bBasicSkill ? ASC->GetNumericAttribute(UASPlayerAttributeSet::GetBasicSkillCooldownReductionAttribute()) : 0.0f;
	if (!CooldownGE || (!bOverrideDuration && !bAddTag && Reduction <= 0.0f))
	{
		//몬스터 등 SkillData 없음: GE에 적힌 시간·태그 그대로
		Super::ApplyCooldown(Handle, ActorInfo, ActivationInfo);
		return;
	}

	FGameplayEffectSpecHandle SpecHandle = MakeOutgoingGameplayEffectSpec(
		Handle, ActorInfo, ActivationInfo, CooldownGE->GetClass(), GetAbilityLevel(Handle, ActorInfo));
	if (!SpecHandle.IsValid())
	{
		return;
	}

	if (bOverrideDuration)
	{
		//true = 이후 재계산으로 덮어써지지 않게 고정
		SpecHandle.Data->SetDuration(Stats->Cooldown * (1.0f - Reduction), true);
	}
	else if (Reduction > 0.0f)
	{
		float Duration = 0.0f;
		if (SpecHandle.Data->AttemptCalculateDurationFromDef(Duration) && Duration > 0.0f)
			SpecHandle.Data->SetDuration(Duration * (1.0f - Reduction), true);
	}

	if (bAddTag)
	{
		//공용 GE라 태그가 없으므로 이 스킬의 쿨타임 태그를 붙임
		SpecHandle.Data->DynamicGrantedTags.AddTag(SkillData->CooldownTag);
	}

	ApplyGameplayEffectSpecToOwner(Handle, ActorInfo, ActivationInfo, SpecHandle);
}

const FGameplayTagContainer* UASSkillAbility::GetCooldownTags() const
{
	if (!SkillData || !SkillData->CooldownTag.IsValid())
	{
		return Super::GetCooldownTags();
	}

	//DA 태그만 사용 (공용 GE의 태그는 모든 스킬이 같이 붙이므로 넣으면 스킬 하나가 쿨타임일 때 전부 막힘)
	CooldownTagsCache.Reset();
	CooldownTagsCache.AddTag(SkillData->CooldownTag);
	return &CooldownTagsCache;
}

bool UASSkillAbility::CheckCooldown(
	const FGameplayAbilitySpecHandle Handle,
	const FGameplayAbilityActorInfo* ActorInfo,
	FGameplayTagContainer* OptionalRelevantTags) const
{
	if (ASSkillAbilityCheat::HasTag(ActorInfo, ASGameplayTags::Cheat_Skill_NoCooldown))
	{
		return true;
	}

	return Super::CheckCooldown(Handle, ActorInfo, OptionalRelevantTags);
}

bool UASSkillAbility::CheckCost(
	const FGameplayAbilitySpecHandle Handle,
	const FGameplayAbilityActorInfo* ActorInfo,
	FGameplayTagContainer* OptionalRelevantTags) const
{
	if (ASSkillAbilityCheat::HasTag(ActorInfo, ASGameplayTags::Cheat_Skill_NoCost))
	{
		return true;
	}

	const FASSkillStatsRow* Stats = FindSkillStats();
	if (!Stats)
	{
		//SkillData 없음 (몬스터 등): 코스트 GE에 적힌 값으로 확인
		return Super::CheckCost(Handle, ActorInfo, OptionalRelevantTags);
	}

	//DT 코스트가 둘 다 0이면 소모 없음 (공용 GE를 SetByCaller 없이 확인하면 에러 로그가 나므로 기본 확인 생략)
	if (Stats->ManaCost <= 0.0f && Stats->StaminaCost <= 0.0f)
	{
		return true;
	}

	//SetByCaller 값은 기본 확인 로직이 몰라서 현재 마나·스태미나와 직접 비교
	const UAbilitySystemComponent* ASC = ActorInfo ? ActorInfo->AbilitySystemComponent.Get() : nullptr;

	//코스트가 0이면 확인 생략
	auto HasEnough = [ASC](const FGameplayAttribute& Attribute, float Cost)
	{
		if (Cost <= 0.0f)
		{
			return true;
		}

		bool bFound = false;
		const float Current = ASC ? ASC->GetGameplayAttributeValue(Attribute, bFound) : 0.0f;
		return bFound && Current >= Cost;
	};

	const bool bEnoughMana = HasEnough(UASPlayerAttributeSet::GetManaAttribute(), Stats->ManaCost);
	const bool bEnoughStamina = HasEnough(UASPlayerAttributeSet::GetStaminaAttribute(), Stats->StaminaCost);

	if (!bEnoughMana || !bEnoughStamina)
	{
		const FGameplayTag& CostFailTag = UAbilitySystemGlobals::Get().ActivateFailCostTag;
		if (OptionalRelevantTags && CostFailTag.IsValid())
		{
			OptionalRelevantTags->AddTag(CostFailTag);
		}
		return false;
	}

	return true;
}

void UASSkillAbility::ApplyCost(
	const FGameplayAbilitySpecHandle Handle,
	const FGameplayAbilityActorInfo* ActorInfo,
	const FGameplayAbilityActivationInfo ActivationInfo) const
{
	if (ASSkillAbilityCheat::HasTag(ActorInfo, ASGameplayTags::Cheat_Skill_NoCost))
	{
		return;
	}

	const UGameplayEffect* CostGE = GetCostGameplayEffect();
	const FASSkillStatsRow* Stats = FindSkillStats();
	if (!Stats)
	{
		//SkillData 없음 (몬스터 등): 코스트 GE 그대로
		Super::ApplyCost(Handle, ActorInfo, ActivationInfo);
		return;
	}

	//DT 코스트가 둘 다 0이거나 코스트 GE가 없으면 소모 없음
	if (!CostGE || (Stats->ManaCost <= 0.0f && Stats->StaminaCost <= 0.0f))
	{
		return;
	}

	FGameplayEffectSpecHandle SpecHandle = MakeOutgoingGameplayEffectSpec(
		Handle, ActorInfo, ActivationInfo, CostGE->GetClass(), GetAbilityLevel(Handle, ActorInfo));
	if (SpecHandle.IsValid())
	{
		//GE_SkillCost는 Mana·Stamina Add라서 음수로 넣음
		//안 쓰는 쪽도 0을 넣어야 SetByCaller 값 없음 에러가 안 남
		SpecHandle.Data->SetSetByCallerMagnitude(ASGameplayTags::Data_ManaCost, -FMath::Max(0.0f, Stats->ManaCost));
		SpecHandle.Data->SetSetByCallerMagnitude(ASGameplayTags::Data_StaminaCost, -FMath::Max(0.0f, Stats->StaminaCost));
		ApplyGameplayEffectSpecToOwner(Handle, ActorInfo, ActivationInfo, SpecHandle);
	}

	//스태미나를 썼으면 회복 지연 → 끝나면 Slow → Fast 회복 시작 (안 걸면 기본 공격 전까지 회복 안 됨)
	if (Stats->StaminaCost > 0.0f && StaminaRegenDelayEffect)
	{
		FGameplayEffectSpecHandle DelaySpec = MakeOutgoingGameplayEffectSpec(
			Handle, ActorInfo, ActivationInfo, StaminaRegenDelayEffect, GetAbilityLevel(Handle, ActorInfo));
		if (DelaySpec.IsValid())
		{
			ApplyGameplayEffectSpecToOwner(Handle, ActorInfo, ActivationInfo, DelaySpec);
		}
	}
}

USoundBase* UASSkillAbility::GetHitSound() const
{
	return HitSound;
}

UFXSystemAsset* UASSkillAbility::GetHitFX() const
{
	return HitFX;
}

UTexture2D* UASSkillAbility::GetSkillIcon() const
{
	if (SkillData && SkillData->Icon)
	{
		return SkillData->Icon;
	}
	return SkillIcon;
}

FText UASSkillAbility::FormatTooltipNumber(const float Value)
{
	FNumberFormattingOptions Options;
	Options.SetUseGrouping(false);
	Options.SetMinimumFractionalDigits(0);
	Options.SetMaximumFractionalDigits(1);
	return FText::AsNumber(Value, &Options);
}

FASSkillTooltipData UASSkillAbility::BuildTooltipData(const UAbilitySystemComponent* ASC) const
{
	FASSkillTooltipData Data;
	Data.Icon = GetSkillIcon();
	if (!SkillData)
	{
		return Data;
	}
	Data.bValid = true;
	Data.Name = SkillData->DisplayName;

	//수치: DT 행 + 이 플레이어가 고른 강화 (발동 때와 같은 계산, DT가 없으면 BP 값)
	FASSkillStatsRow Stats;
	if (const FASSkillStatsRow* BaseStats = SkillData->FindStats())
	{
		Stats = *BaseStats;
		//ASC가 PlayerState에 있으므로 OwnerActor = PlayerState (강화 장부가 있는 곳)
		const AActor* Owner = ASC ? ASC->GetOwnerActor() : nullptr;
		if (const UASSkillUpgradeComponent* Upgrades = Owner ? Owner->FindComponentByClass<UASSkillUpgradeComponent>() : nullptr)
		{
			Upgrades->ApplyStatModifiers(SkillData, Stats);
		}
	}
	else
	{
		Stats.BaseDamage = BaseDamage;
		Stats.AttackPowerScale = AttackPowerScale;
	}

	//피해 = 기본 피해 + 공격력 × 계수 (CalculateDamage와 같은 식)
	float AttackPower = 0.0f;
	if (ASC && AttackPowerAttribute.IsValid())
	{
		bool bFound = false;
		AttackPower = ASC->GetGameplayAttributeValue(AttackPowerAttribute, bFound);
	}
	const bool bScalesWithAttack = AttackPowerAttribute.IsValid() && Stats.AttackPowerScale > 0.0f;
	const float TotalDamage = FMath::Max(0.0f, Stats.BaseDamage + (bScalesWithAttack ? AttackPower * Stats.AttackPowerScale : 0.0f));
	const FText DamageText = bScalesWithAttack
		? FText::Format(NSLOCTEXT("ASSkillTooltip", "DamageWithScale", "{0} ({1} + 공격력 {2}%)"),
			FormatTooltipNumber(TotalDamage), FormatTooltipNumber(Stats.BaseDamage), FormatTooltipNumber(Stats.AttackPowerScale * 100.0f))
		: FormatTooltipNumber(TotalDamage);

	//쿨타임: DT 값, 없으면 쿨타임 GE의 고정 시간
	float Cooldown = Stats.Cooldown;
	if (Cooldown <= 0.0f)
	{
		if (const UGameplayEffect* CooldownEffect = GetCooldownGameplayEffect())
		{
			float Magnitude = 0.0f;
			if (CooldownEffect->DurationMagnitude.GetStaticMagnitudeIfPossible(1.0f, Magnitude))
			{
				Cooldown = Magnitude;
			}
		}
	}
	if (Cooldown > 0.0f)
	{
		Data.CooldownText = FText::Format(NSLOCTEXT("ASSkillTooltip", "Cooldown", "쿨타임 {0}초"), FormatTooltipNumber(Cooldown));
	}

	//소모: DT 값 (0이면 표시 안 함)
	TArray<FText> Costs;
	if (Stats.ManaCost > 0.0f)
	{
		Costs.Add(FText::Format(NSLOCTEXT("ASSkillTooltip", "ManaCost", "마나 {0}"), FormatTooltipNumber(Stats.ManaCost)));
	}
	if (Stats.StaminaCost > 0.0f)
	{
		Costs.Add(FText::Format(NSLOCTEXT("ASSkillTooltip", "StaminaCost", "스태미나 {0}"), FormatTooltipNumber(Stats.StaminaCost)));
	}
	Data.CostText = FText::Join(NSLOCTEXT("ASSkillTooltip", "CostSeparator", " · "), Costs);

	//설명 자리표시 (DA Description에 {이름}으로 사용)
	FFormatNamedArguments Args;
	Args.Add(TEXT("Damage"), DamageText);
	Args.Add(TEXT("TotalDamage"), FormatTooltipNumber(TotalDamage));
	Args.Add(TEXT("BaseDamage"), FormatTooltipNumber(Stats.BaseDamage));
	Args.Add(TEXT("AttackPowerScale"), FormatTooltipNumber(Stats.AttackPowerScale * 100.0f));
	Args.Add(TEXT("Cooldown"), FormatTooltipNumber(Cooldown));
	Args.Add(TEXT("ManaCost"), FormatTooltipNumber(Stats.ManaCost));
	Args.Add(TEXT("StaminaCost"), FormatTooltipNumber(Stats.StaminaCost));
	Args.Add(TEXT("MaxCastRange"), FormatTooltipNumber(Stats.MaxCastRange));
	Args.Add(TEXT("MeleeRadius"), FormatTooltipNumber(Stats.MeleeRadius));
	Args.Add(TEXT("Angle"), FormatTooltipNumber(Stats.Angle));
	Args.Add(TEXT("Speed"), FormatTooltipNumber(Stats.Speed));
	Args.Add(TEXT("MaxRange"), FormatTooltipNumber(Stats.MaxRange));
	Args.Add(TEXT("PierceCount"), FText::AsNumber(Stats.PierceCount));
	Args.Add(TEXT("AreaRadius"), FormatTooltipNumber(Stats.AreaRadius));
	Args.Add(TEXT("Duration"), FormatTooltipNumber(Stats.Duration));
	Args.Add(TEXT("TickInterval"), FormatTooltipNumber(Stats.TickInterval));
	Args.Add(TEXT("DashDistance"), FormatTooltipNumber(Stats.DashDistance));
	Args.Add(TEXT("BuffDuration"), FormatTooltipNumber(Stats.BuffDuration));
	AddTooltipArguments(Args, Stats, TotalDamage);

	Data.Description = FText::Format(FTextFormat(SkillData->Description), Args);
	return Data;
}
