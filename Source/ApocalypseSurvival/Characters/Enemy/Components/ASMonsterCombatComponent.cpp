#include "Characters/Enemy/Components/ASMonsterCombatComponent.h"
#include "Characters/Enemy/Components/ASMonsterPatternPolicy.h"

#include "AIController.h"
#include "AbilitySystemInterface.h"
#include "Characters/Enemy/ASMonsterCharacter.h" // 추가됨: 체력 조회를 위한 몬스터 캐릭터 헤더
#include "GAS/Attributes/ASHealthAttributeSet.h" // 추가됨: 체력 AttributeSet 헤더
#include "Characters/Enemy/Data/ASMonsterDefinition.h"
#include "Characters/Enemy/Data/ASBossSpiderPatternSet.h"
#include "Characters/Enemy/Data/ASMonsterTags.h"
#include "Characters/Enemy/Data/ASZombieRiotPatternSet.h"
#include "Characters/Enemy/ASMonsterAttackIndicatorActor.h"
#include "Characters/Enemy/ZombieElite/ASZombieRiotCharacter.h"
#include "Abilities/GameplayAbilityTypes.h"
#include "Characters/ASCharacterMovementComponent.h"
#include "Components/CapsuleComponent.h"
#include "GameFramework/Character.h"
#include "GAS/ASAbilitySystemComponent.h"
#include "GAS/Characters/Enemies/Abilities/ASMonsterChargeAbility.h"
#include "GAS/Characters/Enemies/Abilities/ASZombieBruteGrabAbility.h"
#include "HAL/IConsoleManager.h"

namespace
{
    float GetCapsuleRadius(const AActor* Actor)
    {
       const ACharacter* Character = Cast<ACharacter>(Actor);
       return Character ? Character->GetCapsuleComponent()->GetScaledCapsuleRadius() : 0.0f;
    }

	TAutoConsoleVariable<int32> CVarChargeNeedsWalkableLine(
		TEXT("as.Monster.ChargeNeedsWalkableLine"), 1,
		TEXT("1 이면 직선 돌진 패턴(좀비 브루트의 잡기 돌진, 갑옷 거미·거미 보스·인간형 보스의 돌진)은 대상까지 걸을 수 있는 땅")
		TEXT("(몬스터 내비메시)이 직선으로 이어질 때만 쓴다. 이어지지 않으면 그 패턴이 없는 것처럼 계속 걸어서 다가간다. ")
		TEXT("돌진은 내비메시가 끝나는 곳에서 멈추므로, 걸을 수 없는 땅을 사이에 둔 대상에게는 닿지 못한다. 0 이면 거리만 본다. 기본 1."),
		ECVF_Cheat);
	// 같은 판정을 이 시간(초) 동안 다시 쓴다.
	constexpr double ChargeLineCacheTime = 0.25;
	// 내비메시가 끝나는 곳이 대상의 몸에서 이 거리(cm) 안이면 돌진이 닿는 것으로 본다.
	constexpr double ChargeLineReachSlack = 30.0;
}

UASMonsterCombatComponent::UASMonsterCombatComponent()
{
    PrimaryComponentTick.bCanEverTick = false;
}

void UASMonsterCombatComponent::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	if (UASAbilitySystemComponent* ASC = BoundAbilitySystemComponent.Get(); ASC && AbilityEndedHandle.IsValid())
	{
		ASC->OnAbilityEnded.Remove(AbilityEndedHandle);
	}
	AbilityEndedHandle.Reset();
	BoundAbilitySystemComponent.Reset();
	bPatternFacingPreparationActive = false;
	Super::EndPlay(EndPlayReason);
}

void UASMonsterCombatComponent::Configure(float InAttackRange, FGameplayTag InAttackAbilityTag)
{
    AttackRange = FMath::Max(0.0f, InAttackRange);
    AttackAbilityTag = InAttackAbilityTag;
}

void UASMonsterCombatComponent::ConfigurePatterns(const TArray<FASMonsterPatternEntry>& InPatterns,
    const TArray<FGameplayAbilitySpecHandle>& InAbilityHandles,
    const EASMonsterPatternSelectionPolicy InSelectionPolicy)
{
    AttackPatterns = InPatterns;
	DebugLockedPatternId = FGameplayTag();
    PatternSelectionPolicy = InSelectionPolicy;
    bPatternPolicyResolved = false;
    PatternRuntime.Reset();
    PatternRuntime.Reserve(AttackPatterns.Num());
    NextAttackAllowedTime = 0.0;
    bWaitingForPatternAttackEnd = false;
	ActivePatternAbilityHandle = FGameplayAbilitySpecHandle();
	LastStartedPatternId = FGameplayTag();
	PatternStartSerial = 0;
	bPatternFacingPreparationActive = false;
	ResetTacticalMovementHistory();
	ResetCloseEscapePressure();
	CloseCounterPatternIndex = AttackPatterns.IndexOfByPredicate([](const FASMonsterPatternEntry& Pattern)
	{
		const FASBossSpiderCloseEscapeConfig* Config = Pattern.RuntimeConfig.GetPtr<FASBossSpiderCloseEscapeConfig>();
		return Pattern.bEnabled && Pattern.AbilityClass && Config && Config->CounterMontage;
	});
	EnsureAbilityEndedBinding();

    for (int32 PatternIndex = 0; PatternIndex < AttackPatterns.Num(); ++PatternIndex)
    {
       FPatternRuntime& Runtime = PatternRuntime.AddDefaulted_GetRef();
       if (InAbilityHandles.IsValidIndex(PatternIndex))
       {
          Runtime.AbilityHandle = InAbilityHandles[PatternIndex];
       }
    }
}

void UASMonsterCombatComponent::GetTacticalMovementHistory(uint8& OutLastMoveMode,
	int32& OutConsecutiveMoveCount, double& OutNextDisengageAllowedTime) const
{
	OutLastMoveMode = LastTacticalMoveMode;
	OutConsecutiveMoveCount = ConsecutiveTacticalMoveCount;
	OutNextDisengageAllowedTime = NextTacticalDisengageAllowedTime;
}

void UASMonsterCombatComponent::RecordTacticalMovement(const uint8 MoveMode,
	const double InNextDisengageAllowedTime)
{
	ConsecutiveTacticalMoveCount = MoveMode == LastTacticalMoveMode
		? ConsecutiveTacticalMoveCount + 1 : 1;
	LastTacticalMoveMode = MoveMode;
	NextTacticalDisengageAllowedTime = FMath::Max(
		NextTacticalDisengageAllowedTime, InNextDisengageAllowedTime);
}

void UASMonsterCombatComponent::ResetTacticalMovementHistory()
{
	LastTacticalMoveMode = 0;
	ConsecutiveTacticalMoveCount = 0;
	NextTacticalDisengageAllowedTime = 0.0;
}

void UASMonsterCombatComponent::UpdateCloseEscapePressure(AActor* Target,
	const float EnterDistance, const float ExitDistance, const float RequiredDuration)
{
	if (!GetOwner() || !GetOwner()->HasAuthority() || !IsValid(Target))
	{
		ClosePressureTarget.Reset();
		ClosePressureStartTime = 0.0;
		bClosePressureActive = false;
		bCloseEscapeReady = false;
		return;
	}

	const double CurrentTime = GetWorldTimeSeconds();
	const float SafeEnterDistance = FMath::Max(0.0f, EnterDistance);
	const float SafeExitDistance = FMath::Max(SafeEnterDistance, ExitDistance);
	const float SurfaceDistance = FMath::Max(0.0f,
		FVector::Dist2D(GetOwner()->GetActorLocation(), Target->GetActorLocation())
		- GetCapsuleRadius(GetOwner()) - GetCapsuleRadius(Target));

	if (ClosePressureTarget.Get() != Target || SurfaceDistance >= SafeExitDistance)
	{
		ClosePressureTarget = Target;
		ClosePressureStartTime = 0.0;
		bClosePressureActive = false;
		bCloseEscapeReady = false;
	}

	if (CurrentTime < NextCloseEscapeAllowedTime)
	{
		ClosePressureStartTime = 0.0;
		bClosePressureActive = false;
		bCloseEscapeReady = false;
		return;
	}

	if (SurfaceDistance <= SafeEnterDistance && !bClosePressureActive)
	{
		ClosePressureStartTime = CurrentTime;
		bClosePressureActive = true;
	}

	if (bClosePressureActive
		&& CurrentTime - ClosePressureStartTime >= FMath::Max(0.0f, RequiredDuration))
	{
		bCloseEscapeReady = true;
	}
}

void UASMonsterCombatComponent::UpdateConfiguredCloseCounterPressure(AActor* Target)
{
	if (AttackPatterns.IsValidIndex(CloseCounterPatternIndex))
	{
		const FASBossSpiderCloseEscapeConfig& Config =
			AttackPatterns[CloseCounterPatternIndex].RuntimeConfig.Get<FASBossSpiderCloseEscapeConfig>();
		UpdateCloseEscapePressure(Target, Config.PressureEnterDistance, Config.PressureExitDistance,
			Config.RequiredPressureDuration);
	}
}

void UASMonsterCombatComponent::ConsumeCloseEscapePressure(const float Cooldown)
{
	if (!GetOwner() || !GetOwner()->HasAuthority())
	{
		return;
	}

	NextCloseEscapeAllowedTime = FMath::Max(NextCloseEscapeAllowedTime,
		GetWorldTimeSeconds() + FMath::Max(0.0f, Cooldown));
	ClosePressureTarget.Reset();
	ClosePressureStartTime = 0.0;
	bClosePressureActive = false;
	bCloseEscapeReady = false;
}

void UASMonsterCombatComponent::ResetCloseEscapePressure()
{
	ClosePressureTarget.Reset();
	ClosePressureStartTime = 0.0;
	NextCloseEscapeAllowedTime = 0.0;
	bClosePressureActive = false;
	bCloseEscapeReady = false;
}

void UASMonsterCombatComponent::ConfigureLegacyTelegraphPatterns(const TArray<FASMonsterAttackPattern>& InPatterns)
{
    LegacyTelegraphPatterns = InPatterns;
}

void UASMonsterCombatComponent::SetInterPatternDelay(const float InInterPatternDelay)
{
    if (GetOwner() && GetOwner()->HasAuthority())
    {
       PostAttackRecovery = FMath::Max(0.0f, InInterPatternDelay);
    }
}

// 새로 추가된 체력 비율 조회 함수 구현
float UASMonsterCombatComponent::GetHealthPercent() const
{
    const AActor* OwnerActor = GetOwner();
    if (!IsValid(OwnerActor))
    {
        return 1.0f;
    }

    if (const AASMonsterCharacter* MonsterChar = Cast<AASMonsterCharacter>(OwnerActor))
    {
        if (const UASAbilitySystemComponent* ASC = Cast<UASAbilitySystemComponent>(MonsterChar->GetAbilitySystemComponent()))
        {
            float CurrentHealth = ASC->GetNumericAttribute(UASHealthAttributeSet::GetHealthAttribute());
            float MaxHealth = ASC->GetNumericAttribute(UASHealthAttributeSet::GetMaxHealthAttribute());

            if (MaxHealth > 0.0f)
            {
                return FMath::Clamp(CurrentHealth / MaxHealth, 0.0f, 1.0f);
            }
        }
    }

    return 1.0f;
}

bool UASMonsterCombatComponent::IsTargetInAttackRange(const AActor* Target) const
{
    const AActor* Owner = GetOwner();
    if (!IsValid(Owner) || !IsValid(Target))
    {
       return false;
    }

    const float CenterDistance = FVector::Dist2D(Owner->GetActorLocation(), Target->GetActorLocation());
    const float SurfaceDistance = CenterDistance - GetCapsuleRadius(Owner) - GetCapsuleRadius(Target);
    return SurfaceDistance <= AttackRange;
}

bool UASMonsterCombatComponent::TryGetAutonomousPatternApproachRange(float& OutRange, const AActor* Target) const
{
	if (PatternSelectionPolicy == EASMonsterPatternSelectionPolicy::StateTreeDriven)
    {
        OutRange = 0.0f;
        return false;
    }

    float LargestEffectiveMaxRange = 0.0f;
    bool bHasAutonomousPattern = false;

    for (int32 PatternIndex = 0; PatternIndex < AttackPatterns.Num(); ++PatternIndex)
    {
        if (!PatternRuntime.IsValidIndex(PatternIndex))
        {
            continue;
        }

        const FASMonsterPatternEntry& Pattern = AttackPatterns[PatternIndex];
        // Other phases and cooling-down specials must not make this boss stop out of reach.
        if (PatternBehavior.bApproachUsingReadyPatternsOnly
            && !IsPatternReady(PatternIndex, GetWorldTimeSeconds(), true)) continue;
        if (!Pattern.bEnabled || !Pattern.bUseForAutonomousApproach || Pattern.SelectionWeight <= 0.0f
            || !PatternRuntime[PatternIndex].AbilityHandle.IsValid())
        {
            continue;
        }
        // 지금 자리에서는 쓸 수 없는 직선 돌진(걸을 수 있는 땅이 대상까지 이어지지 않는다)의 사거리에서 멈춰 서지 않는다.
        if (Target && IsChargeLineBlocked(Pattern, Target))
        {
            continue;
        }

        const float MinRange = FMath::Max(0.0f, Pattern.MinRange);
        float EffectiveMaxRange = FMath::Max(MinRange, Pattern.MaxRange);
        if (Pattern.MaxGuaranteedTargetSurfaceDistance > 0.0f)
        {
            EffectiveMaxRange = FMath::Min(EffectiveMaxRange, Pattern.MaxGuaranteedTargetSurfaceDistance);
        }

        if (Target && PatternBehavior.bMeasureRangeFromCenter)
        {
            // Leave 1m inside the cast boundary so path completion tolerance cannot strand the boss outside it.
            constexpr float ApproachInset = 100.0f;
            EffectiveMaxRange = FMath::Max(0.0f, EffectiveMaxRange - ApproachInset - GetCapsuleRadius(GetOwner()) - GetCapsuleRadius(Target));
        }
        LargestEffectiveMaxRange = FMath::Max(LargestEffectiveMaxRange, EffectiveMaxRange);
        bHasAutonomousPattern = true;
    }

    OutRange = LargestEffectiveMaxRange;
    return bHasAutonomousPattern;
}

bool UASMonsterCombatComponent::CanRequestAttack(const AActor* Target) const
{
    const AActor* Owner = GetOwner();
    const AASMonsterCharacter* Monster = Cast<AASMonsterCharacter>(Owner);
    if (!Owner || !Owner->HasAuthority() || !IsValid(Target) || (Monster && Monster->IsBossIntroPending()))
    {
       return false;
    }

    if (!UsesAttackPatterns())
    {
       return IsTargetInAttackRange(Target);
    }

	if (PatternSelectionPolicy == EASMonsterPatternSelectionPolicy::StateTreeDriven)
    {
       return false;
    }

    if (bWaitingForPatternAttackEnd)
    {
       return false;
    }

    const double CurrentTime = GetWorldTimeSeconds();
    if (CurrentTime < NextAttackAllowedTime)
    {
       for (int32 PatternIndex = 0; PatternIndex < AttackPatterns.Num(); ++PatternIndex)
       {
          const FASMonsterPatternEntry& Pattern = AttackPatterns[PatternIndex];
          if (Pattern.bCanStartDuringInterPatternDelay
             && IsPatternReady(PatternIndex, CurrentTime, true)
             && IsPatternInRange(Pattern, Target))
          {
             return true;
          }
       }

       return false;
    }

    for (int32 PatternIndex = 0; PatternIndex < AttackPatterns.Num(); ++PatternIndex)
    {
       if (IsPatternReady(PatternIndex, CurrentTime, true)
          && IsPatternInRange(AttackPatterns[PatternIndex], Target))
       {
          return true;
       }
    }

    return false;
}

bool UASMonsterCombatComponent::TryRequestAttack(AActor* Target)
{
    if (!CanRequestAttack(Target))
    {
       return false;
    }

    if (UsesAttackPatterns())
    {
       return TryRequestPatternAttack(Target);
    }

    if (!AttackAbilityTag.IsValid())
    {
       return false;
    }

    UASAbilitySystemComponent* AbilitySystemComponent = GetOwnerAbilitySystemComponent();
    if (!IsValid(AbilitySystemComponent)
       || AbilitySystemComponent->HasMatchingGameplayTag(ASGameplayTags::State_Monster_Dead)
       || AbilitySystemComponent->HasMatchingGameplayTag(ASGameplayTags::State_Monster_HitReact))
    {
       return false;
    }

    FGameplayTagContainer AbilityTags;
    AbilityTags.AddTag(AttackAbilityTag);
    return AbilitySystemComponent->TryActivateAbilitiesByTag(AbilityTags, false);
}

bool UASMonsterCombatComponent::CanRequestPatternById(FGameplayTag PatternId, const AActor* Target) const
{
    if (!PatternId.IsValid())
    {
       return false;
    }

    return CanRequestPatternAtIndex(FindPatternIndexById(PatternId), Target, false);
}

FGameplayTag UASMonsterCombatComponent::SelectElitePattern(const AActor* Target) const
{
	FGameplayTag SelectedPatternId;
	int32 BestPriority = 0;
	for (int32 PatternIndex = 0; PatternIndex < AttackPatterns.Num(); ++PatternIndex)
	{
		const FASMonsterPatternEntry& Pattern = AttackPatterns[PatternIndex];
		if (Pattern.EliteSelectionPriority > BestPriority && CanRequestPatternAtIndex(PatternIndex, Target, false))
		{
			BestPriority = Pattern.EliteSelectionPriority;
			SelectedPatternId = Pattern.PatternId;
		}
	}
	return SelectedPatternId;
}

bool UASMonsterCombatComponent::ShouldApproachForElitePattern(const AActor* Target) const
{
	const AActor* Owner = GetOwner();
	if (!IsValid(Owner) || !Owner->HasAuthority() || !IsValid(Target))
	{
		return false;
	}

	const float SurfaceDistance = FVector::Dist2D(Owner->GetActorLocation(), Target->GetActorLocation())
		- GetCapsuleRadius(Owner) - GetCapsuleRadius(Target);
	bool bHasApproachPattern = false;
	for (int32 PatternIndex = 0; PatternIndex < AttackPatterns.Num(); ++PatternIndex)
	{
		const FASMonsterPatternEntry& Pattern = AttackPatterns[PatternIndex];
		if (Pattern.EliteSelectionPriority <= 0 || !Pattern.bUseForAutonomousApproach
			|| !PatternRuntime.IsValidIndex(PatternIndex) || !PatternRuntime[PatternIndex].AbilityHandle.IsValid())
		{
			continue;
		}

		float MinRange = 0.0f;
		float MaxRange = 0.0f;
		if (TryGetPatternRangeById(Pattern.PatternId, MinRange, MaxRange))
		{
			// 사거리 안이어도 지금 자리에서는 쓸 수 없는 직선 돌진이면 더 다가가야 한다.
			if (SurfaceDistance <= MaxRange && !IsChargeLineBlocked(Pattern, Target))
			{
				return false;
			}
			bHasApproachPattern = true;
		}
	}
	return bHasApproachPattern && !SelectElitePattern(Target).IsValid();
}

bool UASMonsterCombatComponent::SelectWeightedExecutablePattern(const AActor* Target,
    const TArray<FGameplayTag>& AllowedPatternIds,
    const FGameplayTag InLastStartedPatternId,
    const FGameplayTag PreviousStartedPatternId,
    const float SamePatternRepeatMultiplier,
    const float RecentPatternRepeatMultiplier,
    const bool bRequirePositiveSelectionWeight,
    FGameplayTag& OutPatternId) const
{
    OutPatternId = FGameplayTag();
    if (!GetOwner() || !GetOwner()->HasAuthority() || !IsValid(Target) || AllowedPatternIds.IsEmpty())
    {
        return false;
    }

    struct FWeightedCandidate
    {
        FGameplayTag PatternId;
        float Weight = 0.0f;
    };

    TArray<FWeightedCandidate, TInlineAllocator<8>> Candidates;
    TSet<FGameplayTag> SeenPatternIds;
    float TotalWeight = 0.0f;
    for (const FGameplayTag PatternId : AllowedPatternIds)
    {
        if (!PatternId.IsValid() || SeenPatternIds.Contains(PatternId))
        {
            continue;
        }
        SeenPatternIds.Add(PatternId);

        const int32 PatternIndex = FindPatternIndexById(PatternId);
        if (!CanRequestPatternAtIndex(PatternIndex, Target, bRequirePositiveSelectionWeight))
        {
            continue;
        }

        const FASMonsterPatternEntry& Pattern = AttackPatterns[PatternIndex];
        float Weight = GetPatternSelectionWeight(Pattern);
        if (!bRequirePositiveSelectionWeight && Weight <= 0.0f)
        {
            // StateTree가 명시적으로 허용한 특수 패턴은 일반 가중치 0이어도 후보가 될 수 있다.
            Weight = 1.0f;
        }
        if (PatternId.MatchesTagExact(InLastStartedPatternId))
        {
            Weight *= FMath::Max(0.0f, SamePatternRepeatMultiplier);
        }
        else if (PatternId.MatchesTagExact(PreviousStartedPatternId))
        {
            Weight *= FMath::Max(0.0f, RecentPatternRepeatMultiplier);
        }

        if (Weight <= KINDA_SMALL_NUMBER)
        {
            continue;
        }

        Candidates.Add({PatternId, Weight});
        TotalWeight += Weight;
    }

    if (Candidates.IsEmpty() || TotalWeight <= KINDA_SMALL_NUMBER)
    {
        return false;
    }

    float Roll = FMath::FRandRange(0.0f, TotalWeight);
    for (const FWeightedCandidate& Candidate : Candidates)
    {
        Roll -= Candidate.Weight;
        if (Roll <= 0.0f)
        {
            OutPatternId = Candidate.PatternId;
            return true;
        }
    }

    OutPatternId = Candidates.Last().PatternId;
    return true;
}

bool UASMonsterCombatComponent::CanPreparePatternById(const FGameplayTag PatternId, const AActor* Target) const
{
	if (!PatternId.IsValid())
	{
		return false;
	}

	return CanPreparePatternAtIndex(FindPatternIndexById(PatternId), Target, false);
}

bool UASMonsterCombatComponent::TryRequestPatternAttackById(FGameplayTag PatternId, AActor* Target)
{
    if (!PatternId.IsValid())
    {
       return false;
    }

    return TryRequestPatternAttackAtIndex(FindPatternIndexById(PatternId), Target, false);
}

bool UASMonsterCombatComponent::IsTargetInPatternRangeById(const FGameplayTag PatternId, const AActor* Target) const
{
	const int32 PatternIndex = FindPatternIndexById(PatternId);
	return AttackPatterns.IsValidIndex(PatternIndex)
		&& AttackPatterns[PatternIndex].bEnabled
		&& IsPatternInRange(AttackPatterns[PatternIndex], Target);
}

bool UASMonsterCombatComponent::TryGetPatternRangeById(const FGameplayTag PatternId,
	float& OutMinRange, float& OutMaxRange) const
{
	OutMinRange = 0.0f;
	OutMaxRange = 0.0f;
	const int32 PatternIndex = FindPatternIndexById(PatternId);
	if (!AttackPatterns.IsValidIndex(PatternIndex) || !AttackPatterns[PatternIndex].bEnabled)
	{
		return false;
	}

	const FASMonsterPatternEntry& Pattern = AttackPatterns[PatternIndex];
	OutMinRange = FMath::Max(0.0f, Pattern.MinRange);
	OutMaxRange = FMath::Max(OutMinRange, Pattern.MaxRange);
	if (Pattern.MaxGuaranteedTargetSurfaceDistance > 0.0f)
	{
		OutMaxRange = FMath::Min(OutMaxRange, Pattern.MaxGuaranteedTargetSurfaceDistance);
	}
	return OutMaxRange >= OutMinRange;
}

bool UASMonsterCombatComponent::PreparePatternFacingById(const FGameplayTag PatternId, const AActor* Target,
	const float DegreesPerSecond, const float ToleranceDegrees)
{
	return PreparePatternFacingAtIndex(FindPatternIndexById(PatternId), Target,
		DegreesPerSecond, ToleranceDegrees);
}

bool UASMonsterCombatComponent::PreparePatternFacingAtIndex(const int32 PatternIndex, const AActor* Target,
	const float DegreesPerSecond, const float ToleranceDegrees)
{
	if (!AttackPatterns.IsValidIndex(PatternIndex) || !IsValid(Target))
	{
		return false;
	}

	const FASMonsterPatternEntry& Pattern = AttackPatterns[PatternIndex];
	if (Pattern.FacingPolicy == EASMonsterPatternFacingPolicy::None)
	{
		return true;
	}

	AASMonsterCharacter* Monster = Cast<AASMonsterCharacter>(GetOwner());
	if (!IsValid(Monster) || !Monster->HasAuthority())
	{
		return false;
	}

	const FVector DesiredFacing = (Target->GetActorLocation() - Monster->GetActorLocation()).GetSafeNormal2D();
	if (DesiredFacing.IsNearlyZero())
	{
		return true;
	}

	if (AAIController* Controller = Cast<AAIController>(Monster->GetController()))
	{
		Controller->ClearFocus(EAIFocusPriority::Gameplay);
	}

	Monster->RotateTowardFacing(DesiredFacing, FMath::Max(0.0f, DegreesPerSecond));
	const float RemainingYaw = FMath::Abs(FMath::FindDeltaAngleDegrees(
		Monster->GetActorRotation().Yaw, DesiredFacing.Rotation().Yaw));
	return RemainingYaw <= FMath::Clamp(ToleranceDegrees, 0.0f, 180.0f);
}

bool UASMonsterCombatComponent::IsPatternAttackActive() const
{
	if (!bWaitingForPatternAttackEnd || !ActivePatternAbilityHandle.IsValid())
    {
       return false;
    }

    const UASAbilitySystemComponent* AbilitySystemComponent = GetOwnerAbilitySystemComponent();
	const FGameplayAbilitySpec* ActiveSpec = IsValid(AbilitySystemComponent)
		? AbilitySystemComponent->FindAbilitySpecFromHandle(ActivePatternAbilityHandle)
		: nullptr;
	return ActiveSpec && ActiveSpec->IsActive();
}

void UASMonsterCombatComponent::NotifyPatternAttackFinished()
{
    if (!bWaitingForPatternAttackEnd)
    {
       return;
    }

	if (!IsPatternAttackActive())
	{
		FinishPatternAttackLifecycle();
	}
}

bool UASMonsterCombatComponent::IsPatternInRange(const FASMonsterPatternEntry& Pattern, const AActor* Target) const
{
    const AActor* Owner = GetOwner();
    if (!IsValid(Owner) || !IsValid(Target))
    {
       return false;
    }

    if (AttackPatterns.IsValidIndex(CloseCounterPatternIndex)
        && Pattern.PatternId == AttackPatterns[CloseCounterPatternIndex].PatternId
        && (!bCloseEscapeReady || ClosePressureTarget.Get() != Target))
    {
        return false;
    }

    const bool bCenterRange = PatternBehavior.bMeasureRangeFromCenter;
    const float SurfaceDistance = FVector::Dist2D(Owner->GetActorLocation(), Target->GetActorLocation())
       - (bCenterRange ? 0.0f : GetCapsuleRadius(Owner) + GetCapsuleRadius(Target));
    const float MinRange = FMath::Max(0.0f, Pattern.MinRange);
    float MaxRange = FMath::Max(MinRange, Pattern.MaxRange);
    if (Pattern.MaxGuaranteedTargetSurfaceDistance > 0.0f)
    {
       MaxRange = FMath::Min(MaxRange, Pattern.MaxGuaranteedTargetSurfaceDistance);
    }

    return SurfaceDistance >= MinRange && SurfaceDistance <= MaxRange && !IsChargeLineBlocked(Pattern, Target);
}

bool UASMonsterCombatComponent::IsChargeLineBlocked(const FASMonsterPatternEntry& Pattern, const AActor* Target) const
{
	if (CVarChargeNeedsWalkableLine.GetValueOnGameThread() == 0 || !Pattern.AbilityClass
		|| (!Pattern.AbilityClass->IsChildOf(UASMonsterChargeAbility::StaticClass())
			&& !Pattern.AbilityClass->IsChildOf(UASZombieBruteGrabAbility::StaticClass())))
	{
		return false;
	}
	const ACharacter* Owner = Cast<ACharacter>(GetOwner());
	if (!Owner || !IsValid(Target))
	{
		return false;
	}

	const double Now = GetWorldTimeSeconds();
	if (ChargeLineTarget.Get() != Target || ChargeLineCheckTime < 0.0 || FMath::Abs(Now - ChargeLineCheckTime) > ChargeLineCacheTime)
	{
		// 돌진이 가는 길(지금 자리에서 대상까지의 수평선)이 내비메시 이탈 제한에 걸리지 않고 어디까지 가는지 잰다.
		// 바닥 높이를 따라가지 않는 수평선으로 재므로 수직 범위는 거리만큼 넓게 준다(돌진이 시작할 때 재는 것과 같다).
		const FVector From = Owner->GetActorLocation();
		const FVector To(Target->GetActorLocation().X, Target->GetActorLocation().Y, From.Z);
		const double Distance = FVector::Dist2D(From, To);
		const double Reach = UASCharacterMovementComponent::GetNavigableMoveDistance(*Owner, From, To, Distance);
		const bool bBlocked = Reach + GetCapsuleRadius(Owner) + GetCapsuleRadius(Target) + ChargeLineReachSlack < Distance;
		ChargeLineTarget = Target;
		ChargeLineCheckTime = Now;
		bChargeLineBlocked = bBlocked;
	}
	return bChargeLineBlocked;
}

TArray<FGameplayTag> UASMonsterCombatComponent::GetDebugAvailablePatternIds() const
{
	TArray<FGameplayTag> PatternIds;
	for (int32 Index = 0; Index < AttackPatterns.Num(); ++Index)
	{
		const FASMonsterPatternEntry& Pattern = AttackPatterns[Index];
		if (Pattern.bEnabled && Pattern.PatternId.IsValid() && PatternRuntime.IsValidIndex(Index)
			&& PatternRuntime[Index].AbilityHandle.IsValid())
		{
			PatternIds.AddUnique(Pattern.PatternId);
		}
	}
	return PatternIds;
}

void UASMonsterCombatComponent::SetDebugLockedPatternId(FGameplayTag PatternId)
{
	if (GetOwner() && GetOwner()->HasAuthority())
	{
		DebugLockedPatternId = PatternId;
	}
}

FGameplayTag UASMonsterCombatComponent::GetDebugLockedPatternId() const
{
	return DebugLockedPatternId;
}

bool UASMonsterCombatComponent::IsPatternReady(int32 PatternIndex, double CurrentTime, const bool bRequireSelectionWeight) const
{
    if (!AttackPatterns.IsValidIndex(PatternIndex) || !PatternRuntime.IsValidIndex(PatternIndex))
    {
       return false;
    }

    const FASMonsterPatternEntry& Pattern = AttackPatterns[PatternIndex];
	if (DebugLockedPatternId.IsValid() && Pattern.PatternId != DebugLockedPatternId)
	{
		return false;
	}
    const FPatternRuntime& Runtime = PatternRuntime[PatternIndex];
    const float OwnerHealthPercent = GetHealthPercent();
    const IASMonsterPatternPolicy* Policy = GetPatternPolicy();
    return Pattern.bEnabled
       && (!Policy || Policy->AllowsPattern(Pattern))
       && (!bRequireSelectionWeight || Pattern.SelectionWeight > 0.0f)
       && Runtime.AbilityHandle.IsValid()
       && CurrentTime >= Runtime.CooldownEndTime
       && Pattern.IsOwnerHealthInRange(OwnerHealthPercent);
}

int32 UASMonsterCombatComponent::FindPatternIndexById(const FGameplayTag PatternId) const
{
    return AttackPatterns.IndexOfByPredicate([PatternId](const FASMonsterPatternEntry& Pattern)
    {
       return Pattern.PatternId.MatchesTagExact(PatternId);
    });
}

bool UASMonsterCombatComponent::CanPreparePatternAtIndex(const int32 PatternIndex, const AActor* Target,
    const bool bRequireSelectionWeight) const
{
    const AActor* Owner = GetOwner();
    const AASMonsterCharacter* Monster = Cast<AASMonsterCharacter>(Owner);
    if (!Owner || !Owner->HasAuthority() || !IsValid(Target) || (Monster && Monster->IsBossIntroPending())
       || !AttackPatterns.IsValidIndex(PatternIndex) || bWaitingForPatternAttackEnd)
    {
       return false;
    }

    const FASMonsterPatternEntry& Pattern = AttackPatterns[PatternIndex];
    const double CurrentTime = GetWorldTimeSeconds();
    return (CurrentTime >= NextAttackAllowedTime || Pattern.bCanStartDuringInterPatternDelay)
		&& IsPatternReady(PatternIndex, CurrentTime, bRequireSelectionWeight);
}

bool UASMonsterCombatComponent::CanRequestPatternAtIndex(const int32 PatternIndex, const AActor* Target,
	const bool bRequireSelectionWeight) const
{
	return CanPreparePatternAtIndex(PatternIndex, Target, bRequireSelectionWeight)
		&& IsPatternInRange(AttackPatterns[PatternIndex], Target);
}

bool UASMonsterCombatComponent::TryRequestPatternAttackAtIndex(const int32 PatternIndex, AActor* Target,
    const bool bRequireSelectionWeight)
{
    if (!CanRequestPatternAtIndex(PatternIndex, Target, bRequireSelectionWeight))
    {
       return false;
    }

	const FASZombieRiotShieldBashConfig* Bash = AttackPatterns[PatternIndex].RuntimeConfig.GetPtr<FASZombieRiotShieldBashConfig>();
	if (AASZombieRiotCharacter* Riot = Bash ? Cast<AASZombieRiotCharacter>(GetOwner()) : nullptr;
		Riot && !Riot->CanStartShieldBash(Bash->BashStartSeparation, Bash->BashSeparationRadius))
	{
		Riot->LogShieldBashSpacingDeferred(Bash->BashStartSeparation);
		return false;
	}

    UASAbilitySystemComponent* AbilitySystemComponent = GetOwnerAbilitySystemComponent();
    if (!IsValid(AbilitySystemComponent)
       || AbilitySystemComponent->HasMatchingGameplayTag(ASGameplayTags::State_Monster_Dead)
       || AbilitySystemComponent->HasMatchingGameplayTag(ASGameplayTags::State_Monster_HitReact))
    {
       return false;
    }

	if (!PreparePatternFacingAtIndex(PatternIndex, Target, 180.0f, 2.0f))
	{
		return false;
	}

    const double CurrentTime = GetWorldTimeSeconds();
    FPatternRuntime& Runtime = PatternRuntime[PatternIndex];
	const double PreviousNextAttackAllowedTime = NextAttackAllowedTime;
	TGuardValue<TWeakObjectPtr<AActor>> RequestedTargetGuard(RequestedPatternTarget, Target);
	EnsureAbilityEndedBinding();
	ActivePatternAbilityHandle = Runtime.AbilityHandle;
	bWaitingForPatternAttackEnd = true;
    if (!AbilitySystemComponent->TryActivateAbility(Runtime.AbilityHandle))
    {
		if (ActivePatternAbilityHandle == Runtime.AbilityHandle)
		{
			ActivePatternAbilityHandle = FGameplayAbilitySpecHandle();
			bWaitingForPatternAttackEnd = false;
		}
       return false;
    }

	// 도약할 공간이 없으면 압박 반격이 동기적으로 취소된다. 이때 평타 후보를 계속 검사한다.
	if (PatternIndex == CloseCounterPatternIndex && !IsPatternAttackActive())
	{
		FinishPatternAttackLifecycle();
		NextAttackAllowedTime = PreviousNextAttackAllowedTime;
		Runtime.CooldownEndTime = CurrentTime + 0.5;
		return false;
	}

	// 패턴 선택이나 방향 정렬은 아직 커밋이 아니다. 움직이는 타깃을 추격하는 중
	// 여기서 미리 정지하면 Facing 실패와 재선택마다 Walk/Idle이 반복된다.
	// Ability 활성화 성공으로 패턴이 실제 커밋된 뒤에만 이동을 끝낸다.
	if (AASMonsterCharacter* Monster = Cast<AASMonsterCharacter>(GetOwner()))
	{
		if (AAIController* Controller = Cast<AAIController>(Monster->GetController()); Controller && !PatternBehavior.bAbilityOwnsPatternMovement)
		{
			Controller->StopMovement();
		}
	}

    const FASMonsterPatternEntry& Pattern = AttackPatterns[PatternIndex];
    Runtime.CooldownEndTime = CurrentTime + FMath::Max(0.0f, Pattern.Cooldown);
	LastStartedPatternId = Pattern.PatternId;
	if (IASMonsterPatternPolicy* Policy = GetPatternPolicy()) Policy->OnPatternStarted(Pattern.PatternId);
	++PatternStartSerial;

	// 즉발 Ability가 TryActivateAbility 내부에서 이미 종료됐는데 delegate를 받지 못한 예외도 정리한다.
	if (bWaitingForPatternAttackEnd && !IsPatternAttackActive())
	{
		FinishPatternAttackLifecycle();
	}
    return true;
}

void UASMonsterCombatComponent::EnsureAbilityEndedBinding()
{
	UASAbilitySystemComponent* ASC = GetOwnerAbilitySystemComponent();
	if (!IsValid(ASC) || (BoundAbilitySystemComponent.Get() == ASC && AbilityEndedHandle.IsValid()))
	{
		return;
	}

	if (UASAbilitySystemComponent* PreviousASC = BoundAbilitySystemComponent.Get(); PreviousASC && AbilityEndedHandle.IsValid())
	{
		PreviousASC->OnAbilityEnded.Remove(AbilityEndedHandle);
	}

	BoundAbilitySystemComponent = ASC;
	AbilityEndedHandle = ASC->OnAbilityEnded.AddUObject(this, &ThisClass::HandleAbilityEnded);
}

void UASMonsterCombatComponent::HandleAbilityEnded(const FAbilityEndedData& EndedData)
{
	if (bWaitingForPatternAttackEnd && EndedData.AbilitySpecHandle == ActivePatternAbilityHandle)
	{
		FinishPatternAttackLifecycle();
	}
}

void UASMonsterCombatComponent::FinishPatternAttackLifecycle()
{
	if (!bWaitingForPatternAttackEnd)
	{
		return;
	}

	HideTelegraph();
	bWaitingForPatternAttackEnd = false;
	ActivePatternAbilityHandle = FGameplayAbilitySpecHandle();
	const IASMonsterPatternPolicy* Policy = GetPatternPolicy();
	const float Delay = Policy ? Policy->GetPostAttackRecovery(LastStartedPatternId, PostAttackRecovery) : PostAttackRecovery;
	NextAttackAllowedTime = GetWorldTimeSeconds() + FMath::Max(0.0f, Delay);
}

bool UASMonsterCombatComponent::TryRequestPatternAttack(AActor* Target)
{
    if (CloseCounterPatternIndex != INDEX_NONE
        && TryRequestPatternAttackAtIndex(CloseCounterPatternIndex, Target, true))
    {
        return true;
    }

    const double CurrentTime = GetWorldTimeSeconds();
    TArray<int32> CandidateIndices;
    float TotalWeight = 0.0f;
    for (int32 PatternIndex = 0; PatternIndex < AttackPatterns.Num(); ++PatternIndex)
    {
       if (PatternIndex != CloseCounterPatternIndex && IsPatternReady(PatternIndex, CurrentTime)
           && IsPatternInRange(AttackPatterns[PatternIndex], Target))
       {
          CandidateIndices.Add(PatternIndex);
          TotalWeight += GetPatternSelectionWeight(AttackPatterns[PatternIndex]);
       }
    }

    while (!CandidateIndices.IsEmpty() && TotalWeight > 0.0f)
    {
       float Roll = FMath::FRandRange(0.0f, TotalWeight);
       int32 SelectedCandidateArrayIndex = CandidateIndices.Num() - 1;
       for (int32 CandidateArrayIndex = 0; CandidateArrayIndex < CandidateIndices.Num(); ++CandidateArrayIndex)
       {
          const float Weight = GetPatternSelectionWeight(AttackPatterns[CandidateIndices[CandidateArrayIndex]]);
          if (Roll <= Weight)
          {
             SelectedCandidateArrayIndex = CandidateArrayIndex;
             break;
          }
          Roll -= Weight;
       }

       const int32 PatternIndex = CandidateIndices[SelectedCandidateArrayIndex];
       if (TryRequestPatternAttackAtIndex(PatternIndex, Target, true))
       {
          return true;
       }

       TotalWeight -= GetPatternSelectionWeight(AttackPatterns[PatternIndex]);
       CandidateIndices.RemoveAtSwap(SelectedCandidateArrayIndex);
    }

    return false;
}

void UASMonsterCombatComponent::ShowTelegraphForPattern(int32 PatternIndex)
{
    AActor* Owner = GetOwner();
    if (!Owner || !Owner->HasAuthority() || !LegacyTelegraphPatterns.IsValidIndex(PatternIndex))
    {
       return;
    }

    HideTelegraph();

    const FASMonsterAttackPattern& Pattern = LegacyTelegraphPatterns[PatternIndex];
    if (Pattern.ShapeType == ETelegraphShape::None)
    {
       return;
    }

    UWorld* World = GetWorld();
    if (!World)
    {
       return;
    }

    FActorSpawnParameters SpawnParams;
    SpawnParams.Owner = Owner;
    SpawnParams.Instigator = Cast<APawn>(Owner);
    SpawnParams.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;

    FTransform SpawnTransform = Owner->GetTransform();
    CurrentTelegraphActor = World->SpawnActor<AASMonsterAttackIndicatorActor>(AASMonsterAttackIndicatorActor::StaticClass(), SpawnTransform, SpawnParams);

    if (CurrentTelegraphActor)
    {
       CurrentTelegraphActor->InitializeTelegraph(Pattern, Owner);
    }
}

void UASMonsterCombatComponent::HideTelegraph()
{
    if (IsValid(CurrentTelegraphActor))
    {
       CurrentTelegraphActor->Destroy();
       CurrentTelegraphActor = nullptr;
    }
}

void UASMonsterCombatComponent::ApplyPatternDamage(int32 PatternIndex)
{
    AActor* Owner = GetOwner();
    if (!Owner || !Owner->HasAuthority() || !LegacyTelegraphPatterns.IsValidIndex(PatternIndex))
    {
       return;
    }

    const FASMonsterAttackPattern& Pattern = LegacyTelegraphPatterns[PatternIndex];
    if (IsValid(CurrentTelegraphActor))
    {
       CurrentTelegraphActor->ApplyDamageAndExecute(Pattern, Owner);
    }

    HideTelegraph();
}

double UASMonsterCombatComponent::GetWorldTimeSeconds() const
{
    const UWorld* World = GetWorld();
    return World ? World->GetTimeSeconds() : 0.0;
}

UASAbilitySystemComponent* UASMonsterCombatComponent::GetOwnerAbilitySystemComponent() const
{
    if (const IAbilitySystemInterface* AbilitySystemOwner = Cast<IAbilitySystemInterface>(GetOwner()))
    {
       return Cast<UASAbilitySystemComponent>(AbilitySystemOwner->GetAbilitySystemComponent());
    }

    return nullptr;
}


float UASMonsterCombatComponent::GetPatternSelectionWeight(const FASMonsterPatternEntry& Pattern) const
{
	const IASMonsterPatternPolicy* Policy = GetPatternPolicy();
	return Policy ? Policy->GetSelectionWeight(Pattern) : Pattern.SelectionWeight;
}

IASMonsterPatternPolicy* UASMonsterCombatComponent::GetPatternPolicy() const
{
	if (!bPatternPolicyResolved && GetOwner())
	{
		PatternPolicyComponent = GetOwner()->FindComponentByInterface(UASMonsterPatternPolicy::StaticClass());
		bPatternPolicyResolved = true;
	}
	return Cast<IASMonsterPatternPolicy>(PatternPolicyComponent.Get());
}
