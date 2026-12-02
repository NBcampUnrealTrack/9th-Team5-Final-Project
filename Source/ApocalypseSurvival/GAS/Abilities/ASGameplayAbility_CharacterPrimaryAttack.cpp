#include "GAS/Abilities/ASGameplayAbility_CharacterPrimaryAttack.h"
#include "Modules/ASModuleComponent.h"
#include "GAS/Abilities/ASGameplayAbilityTargetData.h"

#include "AbilitySystemComponent.h"
#include "Abilities/Tasks/AbilityTask_PlayMontageAndWait.h"
#include "Abilities/Tasks/AbilityTask_WaitGameplayEvent.h"
#include "Animation/AnimMontage.h"
#include "Characters/Player/Components/ASEquipmentComponent.h"
#include "Characters/Player/Components/ASPlayerAttackMoveComponent.h"
#include "Characters/Player/ASPlayerCharacter.h"
#include "Core/Combat/ASCombatTargetSubsystem.h"
#include "Core/Combat/ASCombatDiagnostics.h"
#include "Core/Framework/ASPlayerController.h"
#include "Engine/World.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/Character.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "GAS/ASAbilityTags.h"
#include "GAS/Attributes/ASPlayerAttributeSet.h"
#include "Items/ASItemInstance.h"
#include "Items/Combat/ASWeaponAttackProfile.h"
#include "Items/Data/ASItemDefinition.h"
#include "Items/Data/ASItemAssetLoading.h"
#include "Items/Inventory/ASInventoryComponent.h"
#include "MapSystem/Vision/ASVisibilityComponent.h"
#include "MapSystem/Vision/ASVisionSourceComponent.h"
#include "Skills/ASSkillTags.h"
#include "Skills/ASSkillEventNotify.h"
#include "Skills/Indicator/ASSkillRangeIndicatorActor.h"

UASGameplayAbility_CharacterPrimaryAttack::UASGameplayAbility_CharacterPrimaryAttack()
{
	InstancingPolicy = EGameplayAbilityInstancingPolicy::InstancedPerActor;
	NetExecutionPolicy = EGameplayAbilityNetExecutionPolicy::LocalPredicted;
	ActivationBlockedTags.AddTag(ASGameplayTags::State_Dead);
	ActivationBlockedTags.AddTag(ASGameplayTags::State_Dodging);
	ActivationBlockedTags.AddTag(ASGameplayTags::State_Casting);
	ActivationBlockedTags.AddTag(ASGameplayTags::State_Staggered);
	ActivationBlockedTags.AddTag(ASGameplayTags::State_UsingItem);
	ActivationBlockedTags.AddTag(ASGameplayTags::State_WeaponSwapping);
	ActivationBlockedTags.AddTag(ASGameplayTags::State_AttackLocked);
}

float UASGameplayAbility_CharacterPrimaryAttack::GetCurrentAttackRange() const
{
	FASWeaponAttackExecutionContext Context;
	const UASWeaponAttackExecution* Execution = nullptr;
	if (!BuildExecutionContext(Context, Execution) || !Context.Definition)
	{
		return 0.0f;
	}

	return GetAttackMode() == EASPrimaryAttackMode::Directional
		? FMath::Max(0.0f, Context.Definition->AttackRange)
		: FMath::Max(0.0f, AASPlayerCharacter::ResolveAttackRange(Context.Avatar, Context.Definition));
}

FGameplayTag UASGameplayAbility_CharacterPrimaryAttack::GetTargetingStateTag() const
{
	return ASGameplayTags::State_Targeting;
}

void UASGameplayAbility_CharacterPrimaryAttack::ActivateAbility(
	const FGameplayAbilitySpecHandle Handle, const FGameplayAbilityActorInfo* ActorInfo,
	const FGameplayAbilityActivationInfo ActivationInfo, const FGameplayEventData* TriggerEventData)
{
	Super::ActivateAbility(Handle, ActorInfo, ActivationInfo, TriggerEventData);
	bAttackStarted = false;
	bHitPerformed = false;
	bIsTargeting = false;
	bAddedTargetingTag = false;
	bBoundLocalConfirm = false;
	bBoundLocalCancel = false;
	ActiveTargetingStateTag = FGameplayTag();

	UAbilitySystemComponent* ASC = ActorInfo ? ActorInfo->AbilitySystemComponent.Get() : nullptr;
	if (!ASC || ASC->HasMatchingGameplayTag(ASGameplayTags::State_Dead))
	{
		EndAbility(Handle, ActorInfo, ActivationInfo, true, true);
		return;
	}

	if (ActorInfo->IsNetAuthority() && !IsLocallyControlled())
	{
		WaitForClientAim();
		return;
	}

	// A + 클릭 명령이 준비한 요청은 일반 조준 상태를 거치지 않고 즉시 한 번 공격한다.
	if (ShouldConsumeAttackMoveRequest())
	{
		if (AASPlayerController* PlayerController = Cast<AASPlayerController>(ActorInfo->PlayerController.Get()))
		{
			AActor* RequestedTarget = nullptr;
			FVector RequestedTargetLocation = FVector::ZeroVector;
			uint32 RequestedMassTargetNetworkId = 0;
			if (PlayerController->ConsumeAttackMoveRequest(RequestedTarget, RequestedTargetLocation,
				RequestedMassTargetNetworkId))
			{
				FVector AimDirection = RequestedTarget
					? (RequestedTarget->GetActorLocation() - GetAvatarActorFromActorInfo()->GetActorLocation()).GetSafeNormal2D()
					: (RequestedTargetLocation - GetAvatarActorFromActorInfo()->GetActorLocation()).GetSafeNormal2D();
				if (AimDirection.IsNearlyZero())
				{
					AimDirection = GetAvatarActorFromActorInfo()->GetActorForwardVector().GetSafeNormal2D();
				}

				if (!ActorInfo->IsNetAuthority())
				{
					SendAimToServer(AimDirection, RequestedTargetLocation, RequestedTarget,
						RequestedMassTargetNetworkId);
				}
				StartAttack(AimDirection, RequestedTargetLocation, RequestedTarget,
					RequestedMassTargetNetworkId);
				return;
			}
		}
	}

	BeginTargeting();
}

void UASGameplayAbility_CharacterPrimaryAttack::InputPressed(
	const FGameplayAbilitySpecHandle Handle, const FGameplayAbilityActorInfo* ActorInfo,
	const FGameplayAbilityActivationInfo ActivationInfo)
{
	Super::InputPressed(Handle, ActorInfo, ActivationInfo);

	// 조준 중 A를 다시 누르면 확정하지 않고 취소한다.
	if (bIsTargeting)
	{
		EndAbility(Handle, ActorInfo, ActivationInfo, true, true);
	}
}

void UASGameplayAbility_CharacterPrimaryAttack::EndAbility(
	const FGameplayAbilitySpecHandle Handle, const FGameplayAbilityActorInfo* ActorInfo,
	const FGameplayAbilityActivationInfo ActivationInfo, const bool bReplicatedEndAbility, const bool bWasCancelled)
{
	if (UWorld* World = GetWorld())
	{
		World->GetTimerManager().ClearTimer(DeferredHitTimer);
		World->GetTimerManager().ClearTimer(DeferredFinishTimer);
	}
	if (UAbilitySystemComponent* ASC = ActorInfo ? ActorInfo->AbilitySystemComponent.Get() : nullptr)
	{
		const FPredictionKey PredictionKey = ActivationInfo.GetActivationPredictionKey();
		ASC->AbilityTargetDataSetDelegate(Handle, PredictionKey).RemoveAll(this);
		ASC->AbilityTargetDataCancelledDelegate(Handle, PredictionKey).RemoveAll(this);
	}

	bIsTargeting = false;
	StopTargetingInput(bWasCancelled);
	bAttackStarted = false;
	bHitPerformed = false;
	CachedExecutionContext = FASWeaponAttackExecutionContext();
	CachedExecution = nullptr;
	CachedRequestedTarget.Reset();
	ActiveMontage = nullptr;
	ActiveHitEventTag = FGameplayTag();
	bUseCancelWindowNotify = false;
	// 점사 타이머가 아직 돌고 있으면 몽타주가 먼저 끝난 것이다. 마지막 발이 나갈 때까지 이동 잠금을 유지하고
	// 타이머(EnterCancelWindow)가 풀게 둔다. 그 밖의 경우는 여기서 바로 푼다.
	UWorld* EndWorld = GetWorld();
	const bool bBurstStillFiring = bAddedAttackingTag && EndWorld
		&& EndWorld->GetTimerManager().IsTimerActive(CancelWindowTimer);
	if (!bBurstStillFiring)
	{
		if (EndWorld)
		{
			EndWorld->GetTimerManager().ClearTimer(CancelWindowTimer);
		}
		if (bAddedAttackingTag)
		{
			if (UAbilitySystemComponent* AttackingASC = ActorInfo ? ActorInfo->AbilitySystemComponent.Get() : nullptr)
			{
				AttackingASC->RemoveLooseGameplayTag(ASGameplayTags::State_Attacking);
			}
			bAddedAttackingTag = false;
		}
	}
	if (bAddedCancelableTag)
	{
		if (UAbilitySystemComponent* CancelableASC = ActorInfo ? ActorInfo->AbilitySystemComponent.Get() : nullptr)
		{
			CancelableASC->RemoveLooseGameplayTag(ASGameplayTags::State_AttackCancelable);
		}
		bAddedCancelableTag = false;
	}
	if (AASPlayerController* PlayerController = Cast<AASPlayerController>(ActorInfo ? ActorInfo->PlayerController.Get() : nullptr))
	{
		PlayerController->GetAttackMoveComponent()->NotifyAttackFinished();
	}
	Super::EndAbility(Handle, ActorInfo, ActivationInfo, bReplicatedEndAbility, bWasCancelled);
}

void UASGameplayAbility_CharacterPrimaryAttack::BeginTargeting()
{
	ASCombatDiagnostics::Record(this, TEXT("Attack.BeginTargeting"));
	// 일반 공격은 별도 쿨타임 GE 대신 이 인스턴스의 공격 간격을 사용한다.
	// A 입력이 쿨타임 중 조준 상태에 들어가면, 나중에 좌클릭해도 공격이 실패하고
	// 준비 상태만 남을 수 있으므로 시작 단계에서 무시한다.
	if (const AASPlayerController* PlayerController = Cast<AASPlayerController>(CurrentActorInfo->PlayerController.Get()))
	{
		if (!PlayerController->IsPrimaryAttackReady())
		{
			EndAbility(CurrentSpecHandle, CurrentActorInfo, CurrentActivationInfo, true, true);
			return;
		}
	}
	else
	{
		const AActor* Avatar = GetAvatarActorFromActorInfo();
		const UWorld* World = Avatar ? Avatar->GetWorld() : nullptr;
		if (World && World->GetTimeSeconds() < NextAttackTime)
		{
			EndAbility(CurrentSpecHandle, CurrentActorInfo, CurrentActivationInfo, true, true);
			return;
		}
	}

	FASWeaponAttackExecutionContext Context;
	const UASWeaponAttackExecution* Execution = nullptr;
	if (!BuildExecutionContext(Context, Execution))
	{
		ASCombatDiagnostics::Record(this, TEXT("Attack.Rejected MissingWeaponOrProfile"));
		UE_LOG(LogTemp, Warning, TEXT("[PrimaryAttack] %s 조준 시작 실패: 장착 무기/프로필 없음 (Authority=%d)"),
			*GetNameSafe(GetAvatarActorFromActorInfo()), CurrentActorInfo->IsNetAuthority());
		EndAbility(CurrentSpecHandle, CurrentActorInfo, CurrentActivationInfo, true, true);
		return;
	}
	if (!Execution->CanPayCost(Context))
	{
		ASCombatDiagnostics::Record(this, TEXT("Attack.Rejected CannotPayCost"));
		UE_LOG(LogTemp, Warning, TEXT("[PrimaryAttack] %s 조준 시작 실패: 비용 부족 (스태미나/탄약, Authority=%d)"),
			*GetNameSafe(GetAvatarActorFromActorInfo()), CurrentActorInfo->IsNetAuthority());
		EndAbility(CurrentSpecHandle, CurrentActorInfo, CurrentActivationInfo, true, true);
		return;
	}

	UAbilitySystemComponent* ASC = GetAbilitySystemComponentFromActorInfo();
	if (!ASC)
	{
		EndAbility(CurrentSpecHandle, CurrentActorInfo, CurrentActivationInfo, true, true);
		return;
	}

	bIsTargeting = true;
	// 로컬 전용 태그다. 좌클릭이 Primary Attack 재발동 대신 조준 확정으로 처리된다.
	ActiveTargetingStateTag = GetTargetingStateTag();
	ASC->AddLooseGameplayTag(ActiveTargetingStateTag);
	bAddedTargetingTag = true;
	ASC->GenericLocalConfirmCallbacks.AddDynamic(this, &UASGameplayAbility_CharacterPrimaryAttack::OnLocalInputConfirm);
	bBoundLocalConfirm = true;
	ASC->GenericLocalCancelCallbacks.AddDynamic(this, &UASGameplayAbility_CharacterPrimaryAttack::OnLocalInputCancel);
	bBoundLocalCancel = true;
	OnAttackTargetingStarted();
}

void UASGameplayAbility_CharacterPrimaryAttack::ConfirmTargeting()
{
	if (!bIsTargeting) return;

	bIsTargeting = false;
	StopTargetingInput(false);

	FVector AimDirection;
	FVector TargetLocation;
	ComputeLocalAim(AimDirection, TargetLocation);
	AActor* RequestedTarget = nullptr;
	uint32 RequestedMassTargetNetworkId = 0;
	if (ShouldConsumeAttackMoveRequest())
	{
		if (AASPlayerController* PlayerController = Cast<AASPlayerController>(CurrentActorInfo->PlayerController.Get()))
		{
			if (PlayerController->ConsumeAttackMoveRequest(RequestedTarget, TargetLocation,
				RequestedMassTargetNetworkId))
			{
				TargetLocation = RequestedTarget ? RequestedTarget->GetActorLocation() : TargetLocation;
				AimDirection = (TargetLocation - GetAvatarActorFromActorInfo()->GetActorLocation()).GetSafeNormal2D();
				if (AimDirection.IsNearlyZero())
				{
					AimDirection = GetAvatarActorFromActorInfo()->GetActorForwardVector().GetSafeNormal2D();
				}
			}
		}
	}
	if (!CurrentActorInfo->IsNetAuthority())
	{
		SendAimToServer(AimDirection, TargetLocation, RequestedTarget, RequestedMassTargetNetworkId);
	}
	StartAttack(AimDirection, TargetLocation, RequestedTarget, RequestedMassTargetNetworkId);
}

void UASGameplayAbility_CharacterPrimaryAttack::StopTargetingInput(const bool bWasCancelled)
{
	if (UAbilitySystemComponent* ASC = GetAbilitySystemComponentFromActorInfo())
	{
		if (bAddedTargetingTag)
		{
			ASC->RemoveLooseGameplayTag(ActiveTargetingStateTag);
		}
		if (bBoundLocalConfirm)
		{
			ASC->GenericLocalConfirmCallbacks.RemoveDynamic(this, &UASGameplayAbility_CharacterPrimaryAttack::OnLocalInputConfirm);
		}
		if (bBoundLocalCancel)
		{
			ASC->GenericLocalCancelCallbacks.RemoveDynamic(this, &UASGameplayAbility_CharacterPrimaryAttack::OnLocalInputCancel);
		}
	}

	if (bAddedTargetingTag || bBoundLocalConfirm || bBoundLocalCancel)
	{
		OnAttackTargetingEnded(bWasCancelled);
	}
	bAddedTargetingTag = false;
	bBoundLocalConfirm = false;
	bBoundLocalCancel = false;
	ActiveTargetingStateTag = FGameplayTag();
}

void UASGameplayAbility_CharacterPrimaryAttack::OnLocalInputConfirm()
{
	// LocalInputConfirm이 호출되면 ASC가 구독을 비우므로 상태도 함께 정리한다.
	bBoundLocalConfirm = false;
	ConfirmTargeting();
}

void UASGameplayAbility_CharacterPrimaryAttack::OnLocalInputCancel()
{
	if (bIsTargeting)
	{
		EndAbility(CurrentSpecHandle, CurrentActorInfo, CurrentActivationInfo, true, true);
	}
}

bool UASGameplayAbility_CharacterPrimaryAttack::BuildExecutionContext(
	FASWeaponAttackExecutionContext& OutContext, const UASWeaponAttackExecution*& OutExecution) const
{
	OutContext = FASWeaponAttackExecutionContext();
	OutExecution = nullptr;
	APawn* Avatar = Cast<APawn>(GetAvatarActorFromActorInfo());
	UAbilitySystemComponent* ASC = GetAbilitySystemComponentFromActorInfo();
	UASEquipmentComponent* Equipment = Avatar ? Avatar->FindComponentByClass<UASEquipmentComponent>() : nullptr;
	UASItemInstance* Weapon = Equipment ? Equipment->GetEquippedItem() : nullptr;
	const UASItemDefinition* Definition = Weapon ? Weapon->GetItemDefinition() : nullptr;
	UASInventoryComponent* Inventory = Weapon ? Weapon->GetTypedOuter<UASInventoryComponent>() : nullptr;
	if (!Avatar || !ASC || !Weapon || !Definition || !Inventory || Definition->ItemType != EASItemType::Weapon)
	{
		UE_LOG(LogTemp, Warning, TEXT("[PrimaryAttack] 컨텍스트 실패 (Authority=%d): Avatar=%d ASC=%d Equipment=%d Weapon=%d Definition=%d Inventory=%d IsWeapon=%d WeaponOuter=%s"),
			Avatar ? Avatar->HasAuthority() : -1,
			Avatar != nullptr, ASC != nullptr, Equipment != nullptr, Weapon != nullptr, Definition != nullptr, Inventory != nullptr,
			Definition ? Definition->ItemType == EASItemType::Weapon : -1,
			*GetNameSafe(Weapon ? Weapon->GetOuter() : nullptr));
		return false;
	}

	if (!ASItemAssetLoading::AreLoaded(ASItemAssetLoading::Gather(*Definition, false))) return false;
	const UASWeaponAttackProfile* Profile = Definition->AttackProfile.Get();
	UClass* ExecutionClass = Profile ? Profile->ExecutionClass.Get() : nullptr;
	OutExecution = ExecutionClass ? ExecutionClass->GetDefaultObject<UASWeaponAttackExecution>() : nullptr;
	if (!OutExecution)
	{
		UE_LOG(LogTemp, Warning, TEXT("[PrimaryAttack] 컨텍스트 실패: Profile=%s ExecutionClass=%s"),
			*GetNameSafe(Profile), *GetNameSafe(ExecutionClass));
		return false;
	}

	OutContext.Avatar = Avatar;
	OutContext.AbilitySystem = ASC;
	OutContext.Inventory = Inventory;
	OutContext.Weapon = Weapon;
	OutContext.Definition = Definition;
	OutContext.Profile = Profile;
	if (const auto* Ranged = Cast<UASRangedAttackProfile>(Profile))
	{
		OutContext.Ammo = Inventory->ResolveWeaponAmmo(*Ranged);
	}
	OutContext.AttackMode = GetAttackMode();
	return true;
}

void UASGameplayAbility_CharacterPrimaryAttack::ResolveAnimation(
	const FASWeaponAttackExecutionContext& Context, UAnimMontage*& OutMontage,
	FGameplayTag& OutHitEventTag, bool& bOutScaleToInterval) const
{
	OutMontage = nullptr;
	OutHitEventTag = ASGameplayTags::Event_Skill_Hit;
	bOutScaleToInterval = true;
	if (!Context.Profile) return;
	OutMontage = Context.Profile->AttackMontage.Get();
	OutHitEventTag = Context.Profile->HitEventTag;
	bOutScaleToInterval = Context.Profile->bScaleMontageToAttackInterval;
}

void UASGameplayAbility_CharacterPrimaryAttack::ComputeLocalAim(FVector& OutAimDirection, FVector& OutTargetLocation) const
{
	const AActor* Avatar = GetAvatarActorFromActorInfo();
	const FVector Origin = Avatar ? Avatar->GetActorLocation() : FVector::ZeroVector;
	OutAimDirection = Avatar ? Avatar->GetActorForwardVector().GetSafeNormal2D() : FVector::ForwardVector;
	OutTargetLocation = Origin;
	FVector CursorLocation;
	bool bHasCursorLocation = Avatar
		&& AASSkillRangeIndicatorActor::GetCursorWorldLocation(Cast<APawn>(Avatar), CursorLocation);
	if (!bHasCursorLocation)
	{
		const FGameplayAbilityActorInfo* ActorInfo = GetCurrentActorInfo();
		if (ActorInfo)
		{
			if (const AASPlayerController* PlayerController = Cast<AASPlayerController>(ActorInfo->PlayerController.Get()))
			{
				bHasCursorLocation = PlayerController->GetCursorPlaneLocation(CursorLocation);
			}
		}
	}
	if (bHasCursorLocation)
	{
		const FVector ToCursor = (CursorLocation - Origin).GetSafeNormal2D();
		if (!ToCursor.IsNearlyZero()) OutAimDirection = ToCursor;
		OutTargetLocation = CursorLocation;
	}
}

void UASGameplayAbility_CharacterPrimaryAttack::SendAimToServer(
	const FVector& AimDirection, const FVector& TargetLocation, AActor* RequestedTarget,
	const uint32 RequestedMassTargetNetworkId)
{
	UAbilitySystemComponent* ASC = GetAbilitySystemComponentFromActorInfo();
	if (!ASC) return;
	FGameplayAbilityTargetData_LocationInfo* AimData = new FGameplayAbilityTargetData_LocationInfo();
	AimData->TargetLocation.LocationType = EGameplayAbilityTargetingLocationType::LiteralTransform;
	AimData->TargetLocation.LiteralTransform = FTransform(AimDirection.Rotation(), TargetLocation);
	FGameplayAbilityTargetDataHandle TargetData;
	TargetData.Add(AimData);
	if (IsValid(RequestedTarget))
	{
		FGameplayAbilityTargetData_ActorArray* ActorData = new FGameplayAbilityTargetData_ActorArray();
		ActorData->TargetActorArray.Add(TWeakObjectPtr<AActor>(RequestedTarget));
		TargetData.Add(ActorData);
	}
	if (RequestedMassTargetNetworkId != 0)
	{
		FASGameplayAbilityTargetData_MassTarget* MassData =
			new FASGameplayAbilityTargetData_MassTarget();
		MassData->MassNetworkId = RequestedMassTargetNetworkId;
		TargetData.Add(MassData);
	}
	ASC->CallServerSetReplicatedTargetData(CurrentSpecHandle, CurrentActivationInfo.GetActivationPredictionKey(),
		TargetData, FGameplayTag(), ASC->ScopedPredictionKey);
}

void UASGameplayAbility_CharacterPrimaryAttack::WaitForClientAim()
{
	UAbilitySystemComponent* ASC = GetAbilitySystemComponentFromActorInfo();
	if (!ASC)
	{
		EndAbility(CurrentSpecHandle, CurrentActorInfo, CurrentActivationInfo, true, true);
		return;
	}
	const FPredictionKey PredictionKey = CurrentActivationInfo.GetActivationPredictionKey();
	ASC->AbilityTargetDataSetDelegate(CurrentSpecHandle, PredictionKey).AddUObject(
		this, &UASGameplayAbility_CharacterPrimaryAttack::OnClientAimReceived);
	ASC->AbilityTargetDataCancelledDelegate(CurrentSpecHandle, PredictionKey).AddUObject(
		this, &UASGameplayAbility_CharacterPrimaryAttack::OnClientAimCancelled);
	ASC->CallReplicatedTargetDataDelegatesIfSet(CurrentSpecHandle, PredictionKey);
}

void UASGameplayAbility_CharacterPrimaryAttack::OnClientAimReceived(
	const FGameplayAbilityTargetDataHandle& Data, FGameplayTag ApplicationTag)
{
	if (bAttackStarted) return;
	if (UAbilitySystemComponent* ASC = GetAbilitySystemComponentFromActorInfo())
	{
		ASC->ConsumeClientReplicatedTargetData(CurrentSpecHandle, CurrentActivationInfo.GetActivationPredictionKey());
	}
	FVector AimDirection;
	FVector TargetLocation;
	ComputeLocalAim(AimDirection, TargetLocation);
	AActor* RequestedTarget = nullptr;
	uint32 RequestedMassTargetNetworkId = 0;
	for (int32 DataIndex = 0; DataIndex < Data.Num(); ++DataIndex)
	{
		const FGameplayAbilityTargetData* AimData = Data.Get(DataIndex);
		if (!AimData)
		{
			continue;
		}
		if (AimData->GetScriptStruct() == FASGameplayAbilityTargetData_MassTarget::StaticStruct())
		{
			const FASGameplayAbilityTargetData_MassTarget* MassData =
				static_cast<const FASGameplayAbilityTargetData_MassTarget*>(AimData);
			RequestedMassTargetNetworkId = MassData->MassNetworkId;
			continue;
		}
		if (AimData->HasEndPoint())
		{
			AimDirection = AimData->GetEndPointTransform().GetRotation().Vector().GetSafeNormal2D();
			TargetLocation = AimData->GetEndPointTransform().GetLocation();
		}
		const TArray<TWeakObjectPtr<AActor>> TargetActors = AimData->GetActors();
		if (!TargetActors.IsEmpty())
		{
			RequestedTarget = TargetActors[0].Get();
		}
	}
#if !UE_BUILD_SHIPPING
	UE_LOG(LogTemp, Log,
		TEXT("[MassRangedTarget][T1Receive] Authority=%d Avatar=%s Target=(%.1f,%.1f,%.1f) Aim=(%.4f,%.4f,%.4f) RequestedActor=%s MassNetworkId=%u"),
		CurrentActorInfo && CurrentActorInfo->IsNetAuthority(), *GetNameSafe(GetAvatarActorFromActorInfo()),
		TargetLocation.X, TargetLocation.Y, TargetLocation.Z,
		AimDirection.X, AimDirection.Y, AimDirection.Z, *GetNameSafe(RequestedTarget), RequestedMassTargetNetworkId);
#endif
	StartAttack(AimDirection, TargetLocation, RequestedTarget, RequestedMassTargetNetworkId);
}

void UASGameplayAbility_CharacterPrimaryAttack::OnClientAimCancelled()
{
	EndAbility(CurrentSpecHandle, CurrentActorInfo, CurrentActivationInfo, true, true);
}

bool UASGameplayAbility_CharacterPrimaryAttack::IsValidAttackRequest(
	const FASWeaponAttackExecutionContext& Context, AActor* RequestedTarget,
	const uint32 RequestedMassTargetNetworkId, const FVector& TargetLocation, FVector& OutAimDirection) const
{
	if (!Context.Avatar || !Context.Definition)
	{
		return false;
	}
	if (Context.AttackMode == EASPrimaryAttackMode::Directional)
	{
		// 방향 공격은 적을 지정하지 않는다. 서버는 클릭 위치에서 방향만 재구성한다.
		if (IsValid(RequestedTarget) || RequestedMassTargetNetworkId != 0)
		{
			return false;
		}
		OutAimDirection = (TargetLocation - Context.Avatar->GetActorLocation()).GetSafeNormal2D();
		if (OutAimDirection.IsNearlyZero())
		{
			OutAimDirection = Context.Avatar->GetActorForwardVector().GetSafeNormal2D();
		}
		return !OutAimDirection.IsNearlyZero();
	}

	const UASRangedAttackProfile* RangedProfile = Cast<UASRangedAttackProfile>(Context.Profile);
	const bool bUsesAttackMoveTargeting = Cast<UASMeleeAttackProfile>(Context.Profile) != nullptr
		|| (RangedProfile && RangedProfile->bUseAttackMoveTargeting);
	if (RangedProfile && !RangedProfile->bUseAttackMoveTargeting && IsValid(RequestedTarget))
	{
		// 방향성 투사체는 타깃 Actor를 받지 않는다. 클라이언트는 위치가 아니라 방향만 보낸다.
		return false;
	}

	if (RequestedMassTargetNetworkId != 0)
	{
		if (!bUsesAttackMoveTargeting || IsValid(RequestedTarget))
		{
			return false;
		}

		FVector ValidatedTargetLocation = TargetLocation;
		if (Context.Avatar->HasAuthority())
		{
			UASCombatTargetSubsystem* CombatTargets =
				Context.Avatar->GetWorld()->GetSubsystem<UASCombatTargetSubsystem>();
			FASCombatTargetRef ServerTarget;
			if (!CombatTargets || !CombatTargets->GetMassTargetByNetworkId(
				RequestedMassTargetNetworkId, ServerTarget))
			{
				return false;
			}

			const float AllowedRange = FMath::Max(0.0f, AASPlayerCharacter::ResolveAttackRange(Context.Avatar, Context.Definition)) + 15.0f
				+ ServerTarget.GetHitRadius();
			if (FVector::DistSquared2D(Context.Avatar->GetActorLocation(), ServerTarget.GetLocation())
				> FMath::Square(AllowedRange))
			{
				return false;
			}
			ValidatedTargetLocation = ServerTarget.GetLocation();
		}

		// 근거리 공격은 이 방향으로 부채꼴 판정을 하므로 서버에서 확인한 Mass 위치를 사용한다.
		OutAimDirection = (ValidatedTargetLocation - Context.Avatar->GetActorLocation()).GetSafeNormal2D();
		if (OutAimDirection.IsNearlyZero())
		{
			OutAimDirection = Context.Avatar->GetActorForwardVector().GetSafeNormal2D();
		}
		return !OutAimDirection.IsNearlyZero();
	}

	if (!IsValid(RequestedTarget))
	{
		// 방향성 투사체와 기존 수동 조준은 대상 없이도 발사할 수 있다.
		OutAimDirection = (TargetLocation - Context.Avatar->GetActorLocation()).GetSafeNormal2D();
		if (OutAimDirection.IsNearlyZero())
		{
			OutAimDirection = Context.Avatar->GetActorForwardVector().GetSafeNormal2D();
		}
		return !OutAimDirection.IsNearlyZero();
	}

	if (!UASCombatTargetSubsystem::IsValidActorTarget(RequestedTarget, Context.Avatar, false))
	{
		return false;
	}

	// 서버도 공격자의 시야 팀에서 보이는 타깃인지 확인한다. 시야 컴포넌트가 없는 대상은
	// 기존 전투 규칙과 동일하게 보이는 대상으로 취급한다.
	if (Context.Avatar->HasAuthority())
	{
		if (const UASVisionSourceComponent* VisionSource = Context.Avatar->FindComponentByClass<UASVisionSourceComponent>())
		{
			if (const UASVisibilityComponent* Visibility = RequestedTarget->FindComponentByClass<UASVisibilityComponent>();
				Visibility && !Visibility->IsVisibleToTeam(VisionSource->GetTeamId()))
			{
				return false;
			}
		}
	}

	const FVector ToTarget = RequestedTarget->GetActorLocation() - Context.Avatar->GetActorLocation();
	const float AllowedRange = FMath::Max(0.0f, AASPlayerCharacter::ResolveAttackRange(Context.Avatar, Context.Definition)) + 15.0f;
	if (ToTarget.SizeSquared2D() > FMath::Square(AllowedRange))
	{
		return false;
	}

	OutAimDirection = ToTarget.GetSafeNormal2D();
	if (OutAimDirection.IsNearlyZero())
	{
		OutAimDirection = Context.Avatar->GetActorForwardVector().GetSafeNormal2D();
	}
	return !OutAimDirection.IsNearlyZero();
}

void UASGameplayAbility_CharacterPrimaryAttack::StartAttack(
	const FVector& AimDirection, const FVector& TargetLocation, AActor* RequestedTarget,
	const uint32 RequestedMassTargetNetworkId)
{
	if (ASCombatDiagnostics::IsEnabled())
	{
		ASCombatDiagnostics::Record(this, FString::Printf(TEXT("Attack.Start Aim=%s Target=%s Authority=%d"),
			*AimDirection.ToString(), *TargetLocation.ToString(), CurrentActorInfo && CurrentActorInfo->IsNetAuthority()));
	}
	if (bAttackStarted || !CurrentActorInfo) return;
	const UASWeaponAttackExecution* Execution = nullptr;
	FASWeaponAttackExecutionContext Context;
	if (!BuildExecutionContext(Context, Execution) || !Execution->CanPayCost(Context))
	{
		UE_LOG(LogTemp, Warning, TEXT("[PrimaryAttack] 공격 시작 실패: 무기/비용 (Authority=%d)"), CurrentActorInfo->IsNetAuthority());
		EndAbility(CurrentSpecHandle, CurrentActorInfo, CurrentActivationInfo, true, true);
		return;
	}

	FVector ValidAimDirection = AimDirection;
	if (!IsValidAttackRequest(Context, RequestedTarget, RequestedMassTargetNetworkId, TargetLocation, ValidAimDirection))
	{
		UE_LOG(LogTemp, Warning, TEXT("[PrimaryAttack] 공격 시작 실패: 요청 검증 (Target=%s, Authority=%d)"),
			*GetNameSafe(RequestedTarget), CurrentActorInfo->IsNetAuthority());
		EndAbility(CurrentSpecHandle, CurrentActorInfo, CurrentActivationInfo, true, true);
		return;
	}

	UWorld* World = Context.Avatar->GetWorld();
	if (!World)
	{
		EndAbility(CurrentSpecHandle, CurrentActorInfo, CurrentActivationInfo, true, true);
		return;
	}
	if (AASPlayerController* PlayerController = Cast<AASPlayerController>(CurrentActorInfo->PlayerController.Get()))
	{
		if (!PlayerController->IsPrimaryAttackReady())
		{
			EndAbility(CurrentSpecHandle, CurrentActorInfo, CurrentActivationInfo, true, true);
			return;
		}
	}
	else if (World->GetTimeSeconds() < NextAttackTime)
	{
		EndAbility(CurrentSpecHandle, CurrentActorInfo, CurrentActivationInfo, true, true);
		return;
	}

	if (CurrentActorInfo->IsNetAuthority() && !Execution->CommitCost(Context))
	{
		UE_LOG(LogTemp, Warning, TEXT("[PrimaryAttack] 공격 시작 실패: 비용 지불 (Authority=%d)"), CurrentActorInfo->IsNetAuthority());
		EndAbility(CurrentSpecHandle, CurrentActorInfo, CurrentActivationInfo, true, true);
		return;
	}

	bAttackStarted = true;
	bHitPerformed = false;
	// Weapon executions pay their own cost instead of calling CommitAbility.
	// Publish the same success signal only after server validation and payment.
	if (CurrentActorInfo->IsNetAuthority())
	{
		if (const AActor* Owner = Context.AbilitySystem->GetOwnerActor())
			if (UASModuleComponent* Modules = Owner->FindComponentByClass<UASModuleComponent>())
				Context.ModuleDamageBonus = Modules->ConsumeBasicAttackDamageBonus();
		Context.AbilitySystem->NotifyAbilityCommit(this);
	}
	if (AASPlayerController* PlayerController = Cast<AASPlayerController>(CurrentActorInfo->PlayerController.Get()))
	{
		PlayerController->StartPrimaryAttackCooldown(GetEffectiveAttackInterval(Context.Definition));
	}
	else
	{
		NextAttackTime = World->GetTimeSeconds() + FMath::Max(0.01f, GetEffectiveAttackInterval(Context.Definition));
	}
	CachedAimDirection = ValidAimDirection.GetSafeNormal2D();
	if (CachedAimDirection.IsNearlyZero()) CachedAimDirection = Context.Avatar->GetActorForwardVector().GetSafeNormal2D();
	Context.AimDirection = CachedAimDirection;
	Context.RequestedTarget = RequestedTarget;
	Context.RequestedMassTargetNetworkId = RequestedMassTargetNetworkId;
	Context.TargetLocation = TargetLocation;
	CachedExecutionContext = Context;
	CachedExecution = Execution;
	CachedRequestedTarget = RequestedTarget;
#if !UE_BUILD_SHIPPING
	if (CurrentActorInfo->IsNetAuthority())
	{
		UE_LOG(LogTemp, Log,
			TEXT("[MassRangedTarget][T1Start] Avatar=%s Target=(%.1f,%.1f,%.1f) Aim=(%.4f,%.4f,%.4f) RequestedActor=%s MassNetworkId=%u"),
			*GetNameSafe(Context.Avatar), TargetLocation.X, TargetLocation.Y, TargetLocation.Z,
			CachedAimDirection.X, CachedAimDirection.Y, CachedAimDirection.Z, *GetNameSafe(RequestedTarget),
			RequestedMassTargetNetworkId);
	}
#endif
	// 공격이 시작되는 순간 걷기를 멈추고 대상 방향으로 몸을 돌린다.
	// (어택땅 중 사거리에 적이 들어와 공격할 때, 남은 이동 때문에 몸이 이동 방향으로 다시 돌아가는 것을 막는다)
	if (ACharacter* AttackingCharacter = Cast<ACharacter>(Context.Avatar))
	{
		if (AController* AttackingController = AttackingCharacter->GetController())
		{
			AttackingController->StopMovement();
		}
		AttackingCharacter->GetCharacterMovement()->StopMovementImmediately();
	}
	
	// 공격 몽타주가 도는 동안 이동 입력을 잠근다. 이동 요청은 본인 화면에서만 나오므로 로컬 태그로 충분하다.
	if (IsLocallyControlled() && !bAddedAttackingTag)
	{
		if (UAbilitySystemComponent* AttackingASC = GetAbilitySystemComponentFromActorInfo())
		{
			AttackingASC->AddLooseGameplayTag(ASGameplayTags::State_Attacking);
			bAddedAttackingTag = true;
		}
	}
	const float AttackYaw = CachedAimDirection.Rotation().Yaw;
    
	// 원거리는 0프레임에 총알·총구 화염·반동이 함께 나온다. 몽타주 시작 전에 즉시 돌려 둬야
	// 첫 프레임부터 목표 방향을 본다. 근접은 부드럽게 돈다 (판정 방향은 CachedAimDirection 이라 회전 중에도 정확).
	const bool bSnapTurn = Context.Profile && Context.Profile->IsA<UASRangedAttackProfile>();
    
	if (AASPlayerCharacter* TurningCharacter = Cast<AASPlayerCharacter>(Context.Avatar))
	{
		// 감속 중 남은 속도 때문에 이동 방향으로 다시 돌아가지 않도록 즉시 정지
		if (UCharacterMovementComponent* MoveComp = TurningCharacter->GetCharacterMovement())
		{
			MoveComp->StopMovementImmediately();
		}
    
		if (bSnapTurn)
		{
			// 남은 이동 입력·가속도·길찾기 요청 속도를 모두 비운다. 하나라도 남으면 다음 이동 계산에서
			// 이동 방향으로 몸이 다시 돌아간다 (bOrientRotationToMovement). 길찾기 이동은 요청 속도를 쓰므로
			// 입력 벡터만 비우는 것으로는 부족하다.
			TurningCharacter->ConsumeMovementInputVector();
			if (UCharacterMovementComponent* SnapMoveComp = TurningCharacter->GetCharacterMovement())
			{
				SnapMoveComp->StopActiveMovement();
			}
			TurningCharacter->SetActorRotation(FRotator(0.0f, AttackYaw, 0.0f));
		}
    
		// 즉시 돈 경우에도 호출한다. 이전 공격의 회전 목표가 남아 있으면 Tick 이 예전 방향으로 되돌리기 때문이다.
		TurningCharacter->TurnToYaw(AttackYaw);
	}
	else
	{
		Context.Avatar->SetActorRotation(FRotator(0.0f, AttackYaw, 0.0f));
	}

	bool bScaleToInterval = true;
	UAnimMontage* ResolvedMontage = nullptr;
	ResolveAnimation(Context, ResolvedMontage, ActiveHitEventTag, bScaleToInterval);
	ActiveMontage = ResolvedMontage;
	
	// 근접처럼 이펙트가 타격보다 늦게 나오는 몽타주는 평캔 시점을 노티파이로 따로 지정한다(본인 화면에서만).
	bUseCancelWindowNotify = false;
	if (bAddedAttackingTag && ActiveMontage)
	{
		for (const FAnimNotifyEvent& NotifyEvent : ActiveMontage->Notifies)
		{
			const UASSkillEventNotify* EventNotify = Cast<UASSkillEventNotify>(NotifyEvent.Notify);
			if (EventNotify && EventNotify->GetEventTag() == ASGameplayTags::Event_Attack_CancelWindow)
			{
				bUseCancelWindowNotify = true;
				break;
			}
		}
	}
	if (bUseCancelWindowNotify)
	{
		UAbilityTask_WaitGameplayEvent* CancelWindowTask = UAbilityTask_WaitGameplayEvent::WaitGameplayEvent(
			this, ASGameplayTags::Event_Attack_CancelWindow, nullptr, true, true);
		CancelWindowTask->EventReceived.AddDynamic(this, &UASGameplayAbility_CharacterPrimaryAttack::OnCancelWindowEvent);
		CancelWindowTask->ReadyForActivation();
	}
	
	// 타격 이벤트가 없는 공격은 시작 즉시 타격이다. 타격 이벤트가 있으면 OnHitEvent에서 같은 처리를 한다.
	if (!ActiveHitEventTag.IsValid() && !bUseCancelWindowNotify)
	{
		ScheduleCancelWindow();
	}
	if (ActiveMontage)
	{
		if (ActiveHitEventTag.IsValid())
		{
			UAbilityTask_WaitGameplayEvent* WaitTask = UAbilityTask_WaitGameplayEvent::WaitGameplayEvent(
				this, ActiveHitEventTag, nullptr, true, true);
			WaitTask->EventReceived.AddDynamic(this, &UASGameplayAbility_CharacterPrimaryAttack::OnHitEvent);
			WaitTask->ReadyForActivation();
		}
		// 섹션이 여러 개인 몽타주(근접 평타)는 공격마다 섹션 하나를 골라 그 섹션만 재생한다.
		const FName StartSection = PickAttackSection(ActiveMontage);
		UAbilityTask_PlayMontageAndWait* MontageTask = UAbilityTask_PlayMontageAndWait::CreatePlayMontageAndWaitProxy(
			this, NAME_None, ActiveMontage,
			GetMontagePlayRate(ActiveMontage, Context.Definition, bScaleToInterval, StartSection),
			StartSection, true);
		MontageTask->OnCompleted.AddDynamic(this, &UASGameplayAbility_CharacterPrimaryAttack::OnMontageFinished);
		MontageTask->OnBlendOut.AddDynamic(this, &UASGameplayAbility_CharacterPrimaryAttack::OnMontageFinished);
		MontageTask->OnInterrupted.AddDynamic(this, &UASGameplayAbility_CharacterPrimaryAttack::OnMontageCancelled);
		MontageTask->OnCancelled.AddDynamic(this, &UASGameplayAbility_CharacterPrimaryAttack::OnMontageCancelled);
		MontageTask->ReadyForActivation();
		if (!ActiveHitEventTag.IsValid() && CurrentActorInfo->IsNetAuthority()) PerformHit();
		return;
	}

	if (CurrentActorInfo->IsNetAuthority())
	{
		OnMontageFinished();
	}
	// A predicting client with no montage waits for the server's replicated end. Ending here can
	// race the TargetData RPC and cancel the authoritative activation before it receives the aim.
}

void UASGameplayAbility_CharacterPrimaryAttack::PerformHit()
{
	ASCombatDiagnostics::Record(this, TEXT("Attack.PerformHit"));
	if (!IsActive() || bHitPerformed || !CurrentActorInfo || !CurrentActorInfo->IsNetAuthority()) return;
	if (UASCombatTargetSubsystem* Targets = GetWorld()->GetSubsystem<UASCombatTargetSubsystem>())
	{
		if (Targets->DeferUntilMassIdle(DeferredHitTimer,
			FTimerDelegate::CreateWeakLambda(this, [this]()
			{
				DeferredHitTimer.Invalidate();
				PerformHit();
			}))) return;
	}
	bHitPerformed = true;

	// The equipped weapon is authoritative. Do not finish an old weapon's attack after a swap.
	FASWeaponAttackExecutionContext CurrentContext;
	const UASWeaponAttackExecution* CurrentExecution = nullptr;
	if (!BuildExecutionContext(CurrentContext, CurrentExecution)
		|| CurrentContext.Weapon != CachedExecutionContext.Weapon
		|| CurrentExecution != CachedExecution
		|| CurrentContext.AbilitySystem->HasMatchingGameplayTag(ASGameplayTags::State_Dead))
	{
		return;
	}

	if (const UASWeaponAttackExecution* Execution = CachedExecution)
	{
		Execution->ExecuteHit(CachedExecutionContext);
	}
}

float UASGameplayAbility_CharacterPrimaryAttack::GetMontagePlayRate(
	const UAnimMontage* Montage, const UASItemDefinition* Definition, const bool bScaleToInterval,
	const FName SectionName) const
{
	const float AttackInterval = GetEffectiveAttackInterval(Definition);
	if (!bScaleToInterval || !Montage || AttackInterval <= 0.0f) return 1.0f;

	// 섹션 하나만 재생하면 그 섹션 길이로 맞춘다. 전체 길이로 나누면 섹션이 여러 개인 몽타주가 지나치게 빨라진다.
	float PlayLength = Montage->GetPlayLength();
	const int32 SectionIndex = SectionName.IsNone() ? INDEX_NONE : Montage->GetSectionIndex(SectionName);
	if (SectionIndex != INDEX_NONE)
	{
		PlayLength = Montage->GetSectionLength(SectionIndex);
	}
	return FMath::Max(1.0f, PlayLength / AttackInterval);
}

float UASGameplayAbility_CharacterPrimaryAttack::GetEffectiveAttackInterval(const UASItemDefinition* Definition) const
{
	if (!Definition) return 0.0f;

	// 공속 버프(오버클록 등)는 ASPlayerAttributeSet::AttackSpeed 배율로 들어온다. 세트가 없으면(몬스터 등) 1배
	float AttackSpeed = 1.0f;
	if (const UAbilitySystemComponent* ASC = GetAbilitySystemComponentFromActorInfo())
	{
		bool bFound = false;
		const float Value = ASC->GetGameplayAttributeValue(UASPlayerAttributeSet::GetAttackSpeedAttribute(), bFound);
		if (bFound) AttackSpeed = FMath::Max(Value, 0.1f);
	}
	return Definition->AttackInterval / AttackSpeed;
}

FName UASGameplayAbility_CharacterPrimaryAttack::PickAttackSection(const UAnimMontage* Montage) const
{
	// 섹션이 2개 이상일 때만 고른다 (사격 몽타주처럼 1개면 처음부터 재생)
	const int32 NumSections = Montage ? Montage->GetNumSections() : 0;
	if (NumSections <= 1) return NAME_None;

	// 클라이언트가 예측해서 쓴 공격은 예측 키가 서버와 같다. 이걸 시드로 쓰면 양쪽이 같은 섹션을 고른다.
	// 리슨 서버 호스트처럼 예측 키가 없으면 그냥 랜덤 (다른 화면에는 서버가 고른 몽타주가 복제된다)
	const int32 Key = GetCurrentActivationInfo().GetActivationPredictionKey().Current;
	const int32 Index = Key != 0
		? FRandomStream(Key).RandRange(0, NumSections - 1)
		: FMath::RandRange(0, NumSections - 1);
	return Montage->GetSectionName(Index);
}

void UASGameplayAbility_CharacterPrimaryAttack::OnHitEvent(FGameplayEventData Payload)
{
	PerformHit();
	// 평캔 노티파이가 따로 있으면 그 시점(OnCancelWindowEvent)까지 기다린다.
	if (!bUseCancelWindowNotify)
	{
		ScheduleCancelWindow();
	}
}

void UASGameplayAbility_CharacterPrimaryAttack::OnCancelWindowEvent(FGameplayEventData Payload)
{
	ScheduleCancelWindow();
}

void UASGameplayAbility_CharacterPrimaryAttack::EnterCancelWindow()
{
	// 타격(발사)이 끝났다. 이제부터 이동 입력은 공격을 끊고 바로 이동한다(평캔).
	if (!bAddedAttackingTag)
	{
		return;
	}

	if (UAbilitySystemComponent* AttackingASC = GetAbilitySystemComponentFromActorInfo())
	{
		AttackingASC->RemoveLooseGameplayTag(ASGameplayTags::State_Attacking);
		// 점사가 끝나기 전에 몽타주(어빌리티)가 먼저 끝났으면 끊을 공격이 없다. 잠금만 풀고 평캔 상태는 붙이지 않는다.
		if (IsActive())
		{
			AttackingASC->AddLooseGameplayTag(ASGameplayTags::State_AttackCancelable);
			bAddedCancelableTag = true;
		}
	}
	bAddedAttackingTag = false;
}

void UASGameplayAbility_CharacterPrimaryAttack::ScheduleCancelWindow()
{
	if (!bAddedAttackingTag || GetWorld()->GetTimerManager().IsTimerActive(CancelWindowTimer))
	{
		return;
	}

	// 점사는 마지막 발 뒤 한 간격까지 기다린다. 그 전에 이동하면 남은 탄이 움직인 위치에서 나간다.
	const UASRifleBurstAttackProfile* BurstProfile = Cast<UASRifleBurstAttackProfile>(CachedExecutionContext.Profile);
	const float FireDuration = BurstProfile
		? FMath::Max(0.0f, BurstProfile->BurstCount * BurstProfile->BurstShotInterval)
		: 0.0f;
	if (FireDuration > 0.0f)
	{
		// 엔진의 EndAbility는 이 어빌리티가 소유한 타이머를 전부 지운다. 몽타주가 점사보다 먼저 끝나도
		// 잠금이 풀리도록 타이머 소유자를 ASC로 둔다.
		UAbilitySystemComponent* TimerOwnerASC = GetAbilitySystemComponentFromActorInfo();
		TWeakObjectPtr<UASGameplayAbility_CharacterPrimaryAttack> WeakThis(this);
		GetWorld()->GetTimerManager().SetTimer(CancelWindowTimer,
			FTimerDelegate::CreateWeakLambda(TimerOwnerASC, [WeakThis]()
			{
				if (WeakThis.IsValid())
				{
					WeakThis->EnterCancelWindow();
				}
			}),
			FireDuration, false);
	}
	else
	{
		EnterCancelWindow();
	}
}

void UASGameplayAbility_CharacterPrimaryAttack::CancelForMove()
{
	if (!IsActive() || !CurrentActorInfo)
	{
		return;
	}

	// 서버: 클라이언트 화면은 타격이 끝났어도 서버 몽타주는 아직 타격 전일 수 있다. 피해가 빠지지 않게 먼저 처리한다.
	const bool bAuthority = CurrentActorInfo->IsNetAuthority();
	if (bAuthority && bAttackStarted && !bHitPerformed)
	{
		PerformHit();
	}

	// 클라이언트는 자기 쪽만 끝낸다. 서버 종료는 컨트롤러의 Server RPC가 맡고, 서버가 종료를 복제한다.
	EndAbility(CurrentSpecHandle, CurrentActorInfo, CurrentActivationInfo, bAuthority, true);
}

void UASGameplayAbility_CharacterPrimaryAttack::OnMontageFinished()
{
	ASCombatDiagnostics::Record(this, TEXT("Attack.MontageFinished"));
	if (!IsActive() || !CurrentActorInfo)
	{
		return;
	}

	// LocalPredicted 일반 공격은 클라이언트와 서버에 각각 Ability 인스턴스가 있다.
	// 예측 클라이언트가 여기서 EndAbility를 복제하면, 서버가 AnimNotify/Fallback으로
	// PerformHit를 호출하기 전에 authoritative Ability가 끝날 수 있다. 그 결과 클라이언트에는
	// 공격 몽타주만 보이고 서버 피해 판정과 디버그 콘은 실행되지 않는 레이스가 생긴다.
	// 타격이 시작된 뒤의 종료 권한은 서버에만 둔다. 클라이언트는 서버의 종료 복제를 기다린다.
	if (!CurrentActorInfo->IsNetAuthority())
	{
		return;
	}

	if (!bHitPerformed)
	{
		if (UASCombatTargetSubsystem* Targets = GetWorld()->GetSubsystem<UASCombatTargetSubsystem>())
		{
			if (Targets->DeferUntilMassIdle(DeferredFinishTimer,
				FTimerDelegate::CreateWeakLambda(this, [this]()
				{
					DeferredFinishTimer.Invalidate();
					OnMontageFinished();
				}))) return;
		}
		PerformHit();
	}
	EndAbility(CurrentSpecHandle, CurrentActorInfo, CurrentActivationInfo, true, false);
}

void UASGameplayAbility_CharacterPrimaryAttack::OnMontageCancelled()
{
	ASCombatDiagnostics::Record(this, TEXT("Attack.MontageCancelled"));
	if (!IsActive() || !CurrentActorInfo)
	{
		return;
	}

	// 로컬 몽타주의 중단은 표현 계층의 이벤트일 수 있으므로 서버 공격을 취소하지 않는다.
	// 서버가 실제 취소 여부와 Ability 종료를 권위적으로 결정해 클라이언트에 복제한다.
	if (!CurrentActorInfo->IsNetAuthority())
	{
		return;
	}

	EndAbility(CurrentSpecHandle, CurrentActorInfo, CurrentActivationInfo, true, true);
}
