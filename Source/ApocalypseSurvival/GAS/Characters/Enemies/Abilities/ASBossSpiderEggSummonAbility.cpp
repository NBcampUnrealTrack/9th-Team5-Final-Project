#include "GAS/Characters/Enemies/Abilities/ASBossSpiderEggSummonAbility.h"

#include "AIController.h"
#include "Characters/Enemy/ASMonsterCharacter.h"
#include "Characters/Enemy/BossSpider/ASBossSpiderEgg.h"
#include "Characters/Enemy/Components/ASMonsterCombatComponent.h"
#include "Characters/Enemy/Components/ASMonsterTargetingComponent.h"
#include "Characters/Enemy/Data/ASMonsterDefinition.h"
#include "Characters/Player/ASPlayerCharacter.h"
#include "Components/CapsuleComponent.h"
#include "EngineUtils.h"
#include "Engine/World.h"
#include "GAS/Characters/Enemies/Abilities/ASBossSpiderPresentationTags.h"
#include "GameFramework/Character.h"
#include "GameplayAbilitySpec.h"
#include "GameplayEffectTypes.h"
#include "NavFilters/NavigationQueryFilter.h"
#include "NavigationData.h"
#include "NavigationSystem.h"
#include "TimerManager.h"

namespace
{
    // 알을 놓을 자리를 몬스터용 내비메시에서 찾는 범위(cm): 고른 점에서 이 안의 가장 가까운 내비메시 점을 쓴다.
    const FVector EggNavProjectionExtent(150.0, 150.0, 400.0);
    // 보스가 선 자리의 내비메시 점(길 검사의 기준점)을 찾는 범위(cm).
    const FVector EggBossNavProjectionExtent(200.0, 200.0, 250.0);
    // 내비메시 점 위아래로 실제 바닥을 찾는 선의 길이(cm). 위쪽은 내비메시가 보장하는 빈 높이(몬스터 키)보다 낮게 잡는다.
    constexpr float EggFloorProbeUp = 100.0f;
    constexpr float EggFloorProbeDown = 150.0f;
    // 알의 캡슐을 바닥에 세울 때: 바닥에서 이만큼(cm) 위에서 내려 보고, 닿은 자리에서 이만큼 띄워 놓는다.
    constexpr float EggCapsuleProbeUp = 40.0f;
    constexpr float EggCapsuleFloorGap = 2.0f;
    // 알 하나의 자리를 찾는 동안 하는 길 검사 수의 상한과, 길 검사 한 번이 살피는 내비메시 칸 수의 상한.
    constexpr int32 EggMaxPathTests = 6;
    constexpr uint32 EggPathMaxSearchNodes = 1024;

    float GetEggSummonActorCapsuleRadius(const AActor& Actor)
    {
        const ACharacter* Character = Cast<ACharacter>(&Actor);
        const UCapsuleComponent* Capsule = Character ? Character->GetCapsuleComponent() : nullptr;
        return Capsule ? Capsule->GetScaledCapsuleRadius() : 0.0f;
    }
}

void UASBossSpiderEggSummonAbility::ActivateAbility(const FGameplayAbilitySpecHandle Handle,
    const FGameplayAbilityActorInfo* ActorInfo, const FGameplayAbilityActivationInfo ActivationInfo,
    const FGameplayEventData* TriggerEventData)
{
    UGameplayAbility::ActivateAbility(Handle, ActorInfo, ActivationInfo, TriggerEventData);
    if (!HasSkillAuthority())
    {
        FinishComboStep(true);
        return;
    }

    AASMonsterCharacter* Monster = Cast<AASMonsterCharacter>(GetOwnerCharacter());
    const UASMonsterCombatComponent* Combat = Monster ? Monster->GetCombatComponent() : nullptr;
    const UASMonsterTargetingComponent* Targeting = Monster ? Monster->GetTargetingComponent() : nullptr;
    AActor* Target = Targeting ? Targeting->GetTargetActor() : nullptr;
    FASBossSpiderEggSummonConfig ConfigSnapshot;
    FASMonsterPatternEntry PatternSnapshot;
    if (!IsValid(Monster) || !IsValid(Combat) || !IsValid(Target)
        || !ResolveEggSummonConfig(ConfigSnapshot, PatternSnapshot)
        || !PatternSnapshot.IsOwnerHealthInRange(Combat->GetHealthPercent())
        || !ConfigSnapshot.EggActorClass || !ConfigSnapshot.EliteMinionClass
        || !IsTargetInActivationRange(*Monster, *Target, PatternSnapshot))
    {
        FinishComboStep(true);
        return;
    }

    const FVector InitialFacing = (Target->GetActorLocation() - Monster->GetActorLocation()).GetSafeNormal2D();
    if (InitialFacing.IsNearlyZero() || !CommitAbility(Handle, ActorInfo, ActivationInfo))
    {
        FinishComboStep(true);
        return;
    }

    ActiveConfig = ConfigSnapshot;
    ActivePattern = PatternSnapshot;
    LockedFacing = InitialFacing;
    LockedTargetLocation = Target->GetActorLocation();
    bHasActiveConfig = true;
    bCleanupComplete = false;
    bEggsSpawned = false;
    StopAIMovement();
    ApplyLockedFacing();
    if (ActivePattern.FacingPolicy != EASMonsterPatternFacingPolicy::None)
    {
        Monster->GetWorldTimerManager().SetTimer(FacingTimerHandle, this, &ThisClass::ApplyLockedFacing, 0.02f, true);
    }

    StartWindupPresentation();
    PlayPresentationAudio(ASBossSpiderAudioTags::EggSummon_WindupVoice);
    OnEggSummonStarted();
    if (ActiveConfig.CastWindupTime <= 0.0f)
    {
        BeginEggSummonAction();
        return;
    }

    Monster->GetWorldTimerManager().SetTimer(WindupTimerHandle, this, &ThisClass::BeginEggSummonAction,
        ActiveConfig.CastWindupTime, false);
}

void UASBossSpiderEggSummonAbility::EndAbility(const FGameplayAbilitySpecHandle Handle,
    const FGameplayAbilityActorInfo* ActorInfo, const FGameplayAbilityActivationInfo ActivationInfo,
    const bool bReplicatedEndAbility, const bool bWasCancelled)
{
    CleanupEggSummon(bWasCancelled);
    Super::EndAbility(Handle, ActorInfo, ActivationInfo, bReplicatedEndAbility, bWasCancelled);
}

void UASBossSpiderEggSummonAbility::StartWindupPresentation()
{
    PlayPresentationMontage(WindupMontageSection);
}

void UASBossSpiderEggSummonAbility::StartActionPresentation()
{
    JumpPresentationMontageSection(ActionMontageSection);
}

void UASBossSpiderEggSummonAbility::StartRecoveryPresentation()
{
    JumpPresentationMontageSection(RecoveryMontageSection);
}

bool UASBossSpiderEggSummonAbility::ResolveEggSummonConfig(FASBossSpiderEggSummonConfig& OutConfig,
    FASMonsterPatternEntry& OutPattern) const
{
    const AASMonsterCharacter* Monster = Cast<AASMonsterCharacter>(GetOwnerCharacter());
    const UASMonsterDefinition* Definition = Monster ? Monster->GetMonsterDefinition() : nullptr;
    const FGameplayAbilitySpec* CurrentSpec = GetCurrentAbilitySpec();
    if (!Definition || !Definition->PatternSet || !CurrentSpec)
    {
        return false;
    }

    for (const FGameplayTag& PatternId : CurrentSpec->GetDynamicSpecSourceTags())
    {
        FASMonsterPatternEntry Pattern;
        if (Definition->PatternSet->ResolvePatternConfig(PatternId, Pattern))
        {
            if (const FASBossSpiderEggSummonConfig* Config = Pattern.RuntimeConfig.GetPtr<FASBossSpiderEggSummonConfig>())
            {
                OutConfig = *Config;
                OutPattern = Pattern;
                return true;
            }
        }
    }
    return false;
}

bool UASBossSpiderEggSummonAbility::IsTargetInActivationRange(const AASMonsterCharacter& Monster,
    const AActor& Target, const FASMonsterPatternEntry& Pattern) const
{
    const float SurfaceDistance = FVector::Dist2D(Monster.GetActorLocation(), Target.GetActorLocation())
        - GetEggSummonActorCapsuleRadius(Monster) - GetEggSummonActorCapsuleRadius(Target);
    const float MinRange = FMath::Max(0.0f, Pattern.MinRange);
    float MaxRange = FMath::Max(MinRange, Pattern.MaxRange);
    if (Pattern.MaxGuaranteedTargetSurfaceDistance > 0.0f)
    {
        MaxRange = FMath::Min(MaxRange, Pattern.MaxGuaranteedTargetSurfaceDistance);
    }
    return SurfaceDistance >= MinRange && SurfaceDistance <= MaxRange;
}

int32 UASBossSpiderEggSummonAbility::CalculateEggCount() const
{
    UWorld* World = GetWorld();
    if (!World)
    {
        return 0;
    }

    int32 AlivePlayerCount = 0;
    for (TActorIterator<AASPlayerCharacter> It(World); It; ++It)
    {
        const AASPlayerCharacter* Player = *It;
        if (IsValid(Player) && !Player->IsDead() && !Player->IsDowned())
        {
            ++AlivePlayerCount;
        }
    }

    const int32 AdditionalPlayers = FMath::Max(0, AlivePlayerCount - 1);
    const int32 DesiredCount = ActiveConfig.BaseEggCount
        + AdditionalPlayers * FMath::Max(0, ActiveConfig.AdditionalEggsPerAlivePlayer);
    return FMath::Clamp(DesiredCount, 1, FMath::Clamp(ActiveConfig.MaxEggCount, 1, 6));
}

bool UASBossSpiderEggSummonAbility::FindEggSpawnLocation(const FVector& AnchorLocation,
    const TArray<FVector>& ExistingLocations, FVector& OutLocation, bool& bOutCapsuleCenter) const
{
    bOutCapsuleCenter = false;
    UWorld* World = GetWorld();
    AASMonsterCharacter* Monster = Cast<AASMonsterCharacter>(GetOwnerCharacter());
    if (!World || !IsValid(Monster))
    {
        return false;
    }

    // 알에서 나온 몬스터가 걸어 나올 수 있어야 한다. 그래서 알은 몬스터용 내비메시 위, 보스가 선 곳과 길이 이어진 자리에만 놓는다.
    // 예전에는 12m 위에서 아래로 쏜 선이 처음 닿는 표면에 놓아서 지붕과 담 위, 내비메시가 없는 땅에도 알이 놓였고,
    // 거기서 나온 몬스터는 길을 찾지 못해 그 자리에 갇혔다. 내비메시가 없는 맵에서는 예전처럼 선이 닿는 표면에 놓는다.
    const UNavigationSystemV1* NavSys = FNavigationSystem::GetCurrent<UNavigationSystemV1>(World);
    const FVector BossFeet = Monster->GetNavAgentLocation();
    const ANavigationData* NavData = NavSys
        ? NavSys->GetNavDataForProps(Monster->GetNavAgentPropertiesRef(), BossFeet) : nullptr;
    FNavLocation BossNavLocation;
    FSharedNavQueryFilter PathFilter;
    if (NavData && NavSys->ProjectPointToNavigation(BossFeet, BossNavLocation, EggBossNavProjectionExtent, NavData))
    {
        // 가까운 길만 본다. 멀리 돌아야 닿는 자리는 이어지지 않은 것으로 치고, 검사 한 번의 비용도 그만큼으로 묶는다.
        PathFilter = NavData->GetDefaultQueryFilter()->GetCopy();
        PathFilter->SetMaxSearchNodes(EggPathMaxSearchNodes);
    }
    int32 PathTests = 0;

    // 알(캐릭터)의 위치는 캡슐 중심이다. 예전에는 바닥 점을 그대로 위치로 주고 엔진의 스폰 위치 보정이 알을 바닥 위로
    // 밀어 올리게 했는데, 보정이 실패하면 알이 바닥에 반쯤 묻혔고, 옆으로 밀어내면 내비메시 밖에 놓였다.
    // 그래서 내비메시가 있는 맵에서는 알의 캡슐이 바닥 위에 서는 자리를 여기서 정하고(bOutCapsuleCenter), 보정 없이 그 자리에 놓는다.
    const ACharacter* EggDefaults = ActiveConfig.EggActorClass ? ActiveConfig.EggActorClass->GetDefaultObject<ACharacter>() : nullptr;
    const UCapsuleComponent* EggCapsule = EggDefaults ? EggDefaults->GetCapsuleComponent() : nullptr;
    const float EggScale = EggCapsule ? static_cast<float>(EggCapsule->GetRelativeScale3D().GetAbsMin()) : 0.0f;
    const float EggRadius = EggCapsule ? EggCapsule->GetUnscaledCapsuleRadius() * EggScale : 0.0f;
    const float EggHalfHeight = EggCapsule ? EggCapsule->GetUnscaledCapsuleHalfHeight() * EggScale : 0.0f;
    const bool bPlaceCapsule = NavData && EggRadius > 0.0f && EggHalfHeight >= EggRadius;
    bOutCapsuleCenter = bPlaceCapsule;

    FCollisionQueryParams QueryParams(SCENE_QUERY_STAT(BossSpiderEggSpawn), false, Monster);
    const float MinRadius = FMath::Max(0.0f, ActiveConfig.SpawnMinRadius);
    const float MaxRadius = FMath::Max(MinRadius, ActiveConfig.SpawnMaxRadius);
    const float MinSpacingSquared = FMath::Square(FMath::Max(1.0f, ActiveConfig.MinEggSpacing));
    for (int32 Attempt = 0; Attempt < 20; ++Attempt)
    {
        const float AngleRadians = FMath::FRandRange(0.0f, 2.0f * PI);
        const float Radius = FMath::FRandRange(MinRadius, MaxRadius);
        FVector Candidate = AnchorLocation + FVector(FMath::Cos(AngleRadians), FMath::Sin(AngleRadians), 0.0f) * Radius;
        FVector TraceStart = Candidate + FVector(0.0f, 0.0f, 1200.0f);
        FVector TraceEnd = Candidate - FVector(0.0f, 0.0f, 2400.0f);
        FNavLocation CandidateNavLocation;
        if (NavData)
        {
            if (!NavSys->ProjectPointToNavigation(Candidate, CandidateNavLocation, EggNavProjectionExtent, NavData))
            {
                continue;
            }
            // 내비메시 점 바로 아래의 실제 바닥에 놓는다. 내비메시는 바닥보다 조금 위나 아래에 있을 수 있다.
            Candidate = CandidateNavLocation.Location;
            TraceStart = Candidate + FVector(0.0f, 0.0f, EggFloorProbeUp);
            TraceEnd = Candidate - FVector(0.0f, 0.0f, EggFloorProbeDown);
        }

        FHitResult FloorHit;
        if (bPlaceCapsule)
        {
            // 알의 캡슐을 내비메시 점 조금 위에서 아래로 내려 바닥에 세운다. 시작 자리부터 무엇인가(벽, 소품, 낮은 지붕,
            // 다른 캐릭터)와 겹치면 알이 설 수 없는 자리다. Pawn 을 막는 것을 모두 본다(보스 자신은 뺀다).
            const FVector SweepStart = Candidate + FVector(0.0f, 0.0f, EggHalfHeight + EggCapsuleProbeUp);
            const FVector SweepEnd = Candidate + FVector(0.0f, 0.0f, EggHalfHeight - EggFloorProbeDown);
            FVector Center = Candidate + FVector(0.0f, 0.0f, EggHalfHeight + EggCapsuleFloorGap);
            if (World->SweepSingleByChannel(FloorHit, SweepStart, SweepEnd, FQuat::Identity, ECC_Pawn,
                FCollisionShape::MakeCapsule(EggRadius, EggHalfHeight), QueryParams))
            {
                if (FloorHit.bStartPenetrating || FloorHit.ImpactNormal.Z < 0.5f)
                {
                    continue;
                }
                Center = FloorHit.Location + FVector(0.0f, 0.0f, EggCapsuleFloorGap);
            }
            Candidate = Center;
        }
        else if (World->LineTraceSingleByChannel(FloorHit, TraceStart, TraceEnd, ECC_WorldStatic, QueryParams))
        {
            if (FloorHit.ImpactNormal.Z < 0.5f)
            {
                continue;
            }
            Candidate = FloorHit.ImpactPoint;
        }
        else if (!NavData)
        {
            continue;
        }

        bool bTooClose = false;
        for (const FVector& ExistingLocation : ExistingLocations)
        {
            if (FVector::DistSquared2D(Candidate, ExistingLocation) < MinSpacingSquared)
            {
                bTooClose = true;
                break;
            }
        }
        if (bTooClose)
        {
            continue;
        }

        if (PathFilter.IsValid())
        {
            if (++PathTests > EggMaxPathTests)
            {
                return false;
            }
            FPathFindingQuery Query(Monster, *NavData, CandidateNavLocation.Location, BossNavLocation.Location, PathFilter);
            Query.SetNavAgentProperties(Monster->GetNavAgentPropertiesRef()).SetAllowPartialPaths(false);
            if (!NavSys->TestPathSync(Query))
            {
                continue;
            }
        }

        OutLocation = Candidate;
        return true;
    }
    return false;
}

void UASBossSpiderEggSummonAbility::BeginEggSummonAction()
{
    if (!IsActive() || !bHasActiveConfig)
    {
        CancelEggSummon();
        return;
    }

    AASMonsterCharacter* Monster = Cast<AASMonsterCharacter>(GetOwnerCharacter());
    if (!IsValid(Monster))
    {
        CancelEggSummon();
        return;
    }

    StartActionPresentation();
    const float ActionDuration = FMath::Max(0.0f, ActiveConfig.ActionDuration);
    const float SpawnDelay = FMath::Clamp(ActiveConfig.ActionSpawnDelay, 0.0f, ActionDuration);
    if (SpawnDelay <= 0.0f)
    {
        SpawnEggs();
    }
    else
    {
        Monster->GetWorldTimerManager().SetTimer(ActionSpawnTimerHandle, this,
            &ThisClass::SpawnEggs, SpawnDelay, false);
    }

    if (ActionDuration <= 0.0f)
    {
        BeginRecovery();
        return;
    }

    Monster->GetWorldTimerManager().SetTimer(ActionDurationTimerHandle, this,
        &ThisClass::BeginRecovery, ActionDuration, false);
}

void UASBossSpiderEggSummonAbility::SpawnEggs()
{
    if (!IsActive() || !bHasActiveConfig || bEggsSpawned)
    {
        return;
    }

    bEggsSpawned = true;

    AASMonsterCharacter* Monster = Cast<AASMonsterCharacter>(GetOwnerCharacter());
    UWorld* World = Monster ? Monster->GetWorld() : nullptr;
    if (!IsValid(Monster) || !World)
    {
        CancelEggSummon();
        return;
    }

    const int32 DesiredCount = CalculateEggCount();
    TArray<FVector> SpawnLocations;
    SpawnLocations.Reserve(DesiredCount);
    // 찾은 자리가 알의 캡슐이 바닥 위에 선 중심이면(내비메시가 있는 맵) 엔진의 스폰 위치 보정 없이 그 자리에 놓는다.
    // 보정은 알을 옆으로 밀어 내비메시 밖에 놓거나, 실패해서 바닥에 묻힌 채로 두었다.
    bool bCapsuleCenters = false;
    for (int32 EggIndex = 0; EggIndex < DesiredCount; ++EggIndex)
    {
        FVector SpawnLocation;
        if (FindEggSpawnLocation(LockedTargetLocation, SpawnLocations, SpawnLocation, bCapsuleCenters))
        {
            SpawnLocations.Add(SpawnLocation);
        }
    }
    const ESpawnActorCollisionHandlingMethod CollisionHandling = bCapsuleCenters
        ? ESpawnActorCollisionHandlingMethod::AlwaysSpawn : ESpawnActorCollisionHandlingMethod::AdjustIfPossibleButAlwaysSpawn;

    int32 SpawnedEggCount = 0;
    for (const FVector& SpawnLocation : SpawnLocations)
    {
        const FTransform SpawnTransform(LockedFacing.Rotation(), SpawnLocation);
        AASBossSpiderEgg* Egg = World->SpawnActorDeferred<AASBossSpiderEgg>(ActiveConfig.EggActorClass,
            SpawnTransform, Monster, Monster, CollisionHandling);
        if (!Egg)
        {
            continue;
        }

        Egg->InitializeEgg(Monster, ActiveConfig);
        Egg->FinishSpawning(SpawnTransform);
        ++SpawnedEggCount;
    }

    OnEggsSpawned(SpawnedEggCount);
    FGameplayCueParameters CueParameters;
    CueParameters.Location = Monster->GetActorLocation();
    CueParameters.Normal = LockedFacing;
    CueParameters.RawMagnitude = static_cast<float>(SpawnedEggCount);
    ExecutePresentationCue(ASBossSpiderPresentationTags::Egg_Spawn, CueParameters);
}

void UASBossSpiderEggSummonAbility::BeginRecovery()
{
    AASMonsterCharacter* Monster = Cast<AASMonsterCharacter>(GetOwnerCharacter());
    if (!IsValid(Monster) || !bHasActiveConfig)
    {
        CancelEggSummon();
        return;
    }

    StartRecoveryPresentation();

    if (ActiveConfig.RecoveryTime <= 0.0f)
    {
        FinishEggSummon();
        return;
    }

    Monster->GetWorldTimerManager().SetTimer(RecoveryTimerHandle, this, &ThisClass::FinishEggSummon,
        ActiveConfig.RecoveryTime, false);
}

void UASBossSpiderEggSummonAbility::FinishEggSummon()
{
    if (IsActive())
    {
        FinishComboStep(false);
    }
}

void UASBossSpiderEggSummonAbility::CancelEggSummon()
{
    if (IsActive())
    {
        FinishComboStep(true);
    }
}

void UASBossSpiderEggSummonAbility::CleanupEggSummon(const bool bWasCancelled)
{
    if (bCleanupComplete)
    {
        return;
    }
    bCleanupComplete = true;

    if (AASMonsterCharacter* Monster = Cast<AASMonsterCharacter>(GetOwnerCharacter()))
    {
        if (UWorld* World = Monster->GetWorld())
        {
            World->GetTimerManager().ClearTimer(WindupTimerHandle);
            World->GetTimerManager().ClearTimer(ActionSpawnTimerHandle);
            World->GetTimerManager().ClearTimer(ActionDurationTimerHandle);
            World->GetTimerManager().ClearTimer(RecoveryTimerHandle);
            World->GetTimerManager().ClearTimer(FacingTimerHandle);
        }
    }

    RestoreCharacterMovement();
    RestoreAIFacing();
    bHasActiveConfig = false;
    bEggsSpawned = false;
    OnEggSummonFinished(bWasCancelled);
}

void UASBossSpiderEggSummonAbility::ApplyLockedFacing()
{
    if (AASMonsterCharacter* Monster = Cast<AASMonsterCharacter>(GetOwnerCharacter()))
    {
        Monster->RotateTowardFacing(LockedFacing);
    }
}

void UASBossSpiderEggSummonAbility::StopAIMovement()
{
    AASMonsterCharacter* Monster = Cast<AASMonsterCharacter>(GetOwnerCharacter());
    if (!IsValid(Monster) || bMovementModeChanged)
    {
        return;
    }
    if (AAIController* Controller = Cast<AAIController>(Monster->GetController()))
    {
        Controller->StopMovement();
    }
    if (UCharacterMovementComponent* Movement = Monster->GetCharacterMovement())
    {
        PreviousMovementMode = Movement->MovementMode;
        PreviousCustomMovementMode = Movement->CustomMovementMode;
        Movement->StopMovementImmediately();
        Movement->DisableMovement();
        bMovementModeChanged = true;
    }
}

void UASBossSpiderEggSummonAbility::RestoreAIFacing()
{
    AASMonsterCharacter* Monster = Cast<AASMonsterCharacter>(GetOwnerCharacter());
    AAIController* Controller = Monster ? Cast<AAIController>(Monster->GetController()) : nullptr;
    if (!Controller)
    {
        return;
    }
    UASMonsterTargetingComponent* Targeting = Monster->GetTargetingComponent();
    if (AActor* Target = Targeting ? Targeting->GetTargetActor() : nullptr)
    {
        Controller->SetFocus(Target);
    }
    else
    {
        Controller->ClearFocus(EAIFocusPriority::Gameplay);
    }
}

void UASBossSpiderEggSummonAbility::RestoreCharacterMovement()
{
    AASMonsterCharacter* Monster = Cast<AASMonsterCharacter>(GetOwnerCharacter());
    UCharacterMovementComponent* Movement = Monster ? Monster->GetCharacterMovement() : nullptr;
    if (Movement && bMovementModeChanged)
    {
        Movement->SetMovementMode(PreviousMovementMode, PreviousCustomMovementMode);
        bMovementModeChanged = false;
    }
}
