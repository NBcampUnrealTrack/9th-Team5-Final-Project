#include "Characters/Enemy/BossSpider/ASBossSpiderEgg.h"

#include "AbilitySystemBlueprintLibrary.h"
#include "AbilitySystemComponent.h"
#include "Characters/ASCharacterMovementComponent.h"
#include "Components/CapsuleComponent.h"
#include "Components/SplineMeshComponent.h"
#include "Engine/World.h"
#include "GAS/ASAbilityTags.h"
#include "GAS/Characters/Enemies/Abilities/ASBossSpiderPresentationTags.h"
#include "GameFramework/GameStateBase.h"
#include "Mass/Monster/Audio/ASMonsterAudioDirector.h"
#include "Net/UnrealNetwork.h"
#include "NiagaraFunctionLibrary.h"
#include "NiagaraSystem.h"
#include "TimerManager.h"

DEFINE_LOG_CATEGORY_STATIC(LogASBossSpiderEgg, Log, All);

namespace
{
    constexpr float EggHealthBarRevealDelay = 0.35f;
    constexpr float LandingWebHoldTime = 0.20f;
    constexpr float LandingWebRetractTime = 0.30f;
    constexpr float LandingWebTickInterval = 1.0f / 60.0f;
    constexpr float LandingEffectsMaxDelay = 0.50f;
}

AASBossSpiderEgg::AASBossSpiderEgg()
{
    bReplicates = true;
    SetReplicateMovement(true);
}

void AASBossSpiderEgg::GatherHatchlingPreloadPaths(TSet<FSoftObjectPath>& OutPaths)
{
    for (const TSoftClassPtr<AASMonsterCharacter>& HatchlingClass : GetDefault<AASBossSpiderEgg>()->HatchlingClasses)
    {
        if (!HatchlingClass.IsNull())
        {
            OutPaths.Add(HatchlingClass.ToSoftObjectPath());
        }
    }
}

void AASBossSpiderEgg::InitializeEgg(AASMonsterCharacter* InBossMonster,
    const FASBossSpiderEggSummonConfig& InConfig)
{
    if (!HasAuthority() || bInitialized || !IsValid(InBossMonster))
    {
        return;
    }

    bInitialized = true;
    BossMonster = InBossMonster;
    ActiveConfig = InConfig;

    // 알은 플레이어에게는 기존 Pawn 충돌을 유지하지만, 소환한 보스가 알에 막히지는 않게 한다.
    if (UCapsuleComponent* EggCapsule = GetCapsuleComponent())
    {
        EggCapsule->IgnoreActorWhenMoving(InBossMonster, true);
    }
    if (UCapsuleComponent* BossCapsule = InBossMonster->GetCapsuleComponent())
    {
        BossCapsule->IgnoreActorWhenMoving(this, true);
    }
}

void AASBossSpiderEgg::BeginPlay()
{
    Super::BeginPlay();

    if (!HasAuthority() || !bInitialized)
    {
        return;
    }

    AASMonsterCharacter* Boss = BossMonster.Get();
    if (!IsValid(Boss) || Boss->IsDead())
    {
        ExpireEgg();
        return;
    }

	if (UAbilitySystemComponent* BossASC = UAbilitySystemBlueprintLibrary::GetAbilitySystemComponent(Boss))
    {
		BossASC->AddLooseGameplayTag(ASGameplayTags::State_BossSpider_Egg_Active, 1,
			EGameplayTagReplicationState::TagAndCountToAll);
		bEggActiveTagRegistered = true;
    }

    const float DescentDuration = FMath::Max(0.0f, ActiveConfig.EggDescentDuration);
    SetDescentInvulnerable(true);
    SetCanBeDamaged(false);
    LandingEndServerTime = GetWorld()->GetTimeSeconds() + DescentDuration;
    HatchEndServerTime = 0.0f;
    OnRep_EggState();
    if (DescentDuration <= 0.0f)
    {
        LandEgg();
    }
    else
    {
        GetWorldTimerManager().SetTimer(LandingTimerHandle, this, &ThisClass::LandEgg,
            DescentDuration, false);
    }
    GetWorldTimerManager().SetTimer(BossMonitorTimerHandle, this, &ThisClass::MonitorBossLifetime, 0.1f, true);
    ForceNetUpdate();
}

void AASBossSpiderEgg::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
    GetWorldTimerManager().ClearTimer(LandingWebTimerHandle);
    UASMonsterAudioDirector::StopActorCueLoop(this, ASBossSpiderAudioTags::Egg_Incubate);
    UASMonsterAudioDirector::CancelPendingActorCues(this);
    if (HasAuthority())
    {
        GetWorldTimerManager().ClearTimer(LandingTimerHandle);
        GetWorldTimerManager().ClearTimer(HatchTimerHandle);
        GetWorldTimerManager().ClearTimer(BossMonitorTimerHandle);
        GetWorldTimerManager().ClearTimer(HealthBarRevealTimerHandle);
        SetDescentInvulnerable(false);
        ReleaseEggActiveTag();
    }
    Super::EndPlay(EndPlayReason);
}

void AASBossSpiderEgg::HandleDeath()
{
    if (HasAuthority())
    {
        GetWorldTimerManager().ClearTimer(LandingTimerHandle);
        GetWorldTimerManager().ClearTimer(HatchTimerHandle);
        GetWorldTimerManager().ClearTimer(BossMonitorTimerHandle);
        SetDescentInvulnerable(false);
        ReleaseEggActiveTag();
        SetEggState(EASBossSpiderEggState::Expired);
    }
    Super::HandleDeath();
}

void AASBossSpiderEgg::OnRep_EggState()
{
    const bool bShowHealthBar = EggState == EASBossSpiderEggState::Incubating;
    GetWorldTimerManager().ClearTimer(HealthBarRevealTimerHandle);
    if (!bShowHealthBar)
    {
        GetWorldTimerManager().ClearTimer(LandingWebTimerHandle);
        SetHealthBarVisible(false);
    }

    if (EggState == EASBossSpiderEggState::Descending && LandingEndServerTime > 0.0f)
    {
        ObservedDescentEndServerTime = LandingEndServerTime;
    }

    USplineMeshComponent* WebStrand = nullptr;
    FVector WebAnchor = FVector::ZeroVector;
    if (bShowHealthBar && ObservedDescentEndServerTime > 0.0f && GetNetMode() != NM_DedicatedServer)
    {
        WebStrand = FindObjectFast<USplineMeshComponent>(this, TEXT("EggWebStrand"));
        if (WebStrand)
        {
            WebAnchor = WebStrand->GetComponentTransform().TransformPosition(WebStrand->GetStartPosition());
        }
    }

    // Blueprint snaps the shell to its resting location and hides the strand.
    OnEggStateChanged(EggState);
    UpdateEggAudio();

    if (bShowHealthBar)
    {
        PlayLandingEffects(WebStrand, WebAnchor);
        GetWorldTimerManager().SetTimer(HealthBarRevealTimerHandle, this,
            &ThisClass::ShowHealthBarAfterLanding, EggHealthBarRevealDelay, false);
    }
}

void AASBossSpiderEgg::ShowHealthBarAfterLanding()
{
    if (EggState == EASBossSpiderEggState::Incubating)
    {
        SetHealthBarVisible(true);
    }
}

void AASBossSpiderEgg::OnRep_LandingEndServerTime()
{
    if (LandingEndServerTime > 0.0f && EggState == EASBossSpiderEggState::Descending)
    {
        ObservedDescentEndServerTime = LandingEndServerTime;
        OnEggStateChanged(EggState);
        UpdateEggAudio();
    }
}

void AASBossSpiderEgg::UpdateEggAudio()
{
    // 클라이언트는 기본값과 같은 Descending의 OnRep를 받지 못하므로, 하강 소리는 하강 종료 시간이 온 뒤에 낸다.
    if (GetNetMode() == NM_DedicatedServer || (LastAudioEggState.IsSet() && LastAudioEggState.GetValue() == EggState)
        || (EggState == EASBossSpiderEggState::Descending && LandingEndServerTime <= 0.0f))
    {
        return;
    }
    LastAudioEggState = EggState;
    const FVector Location = GetActorLocation();
    switch (EggState)
    {
    case EASBossSpiderEggState::Descending:
        UASMonsterAudioDirector::PlayActorCue(this, ASBossSpiderAudioTags::Egg_Descend, Location);
        break;
    case EASBossSpiderEggState::Incubating:
    {
        UASMonsterAudioDirector::PlayActorCue(this, ASBossSpiderAudioTags::Egg_Land, Location);
        UASMonsterAudioDirector::StartActorCueLoop(this, ASBossSpiderAudioTags::Egg_Incubate);
        // 균열 소리는 부화 순간에 끝나도록 남은 시간을 넘긴다.
        const AGameStateBase* GameState = GetWorld() ? GetWorld()->GetGameState() : nullptr;
        const float SecondsUntilHatch = GameState && HatchEndServerTime > 0.0f
            ? HatchEndServerTime - static_cast<float>(GameState->GetServerWorldTimeSeconds()) : 0.0f;
        if (SecondsUntilHatch > 0.0f)
        {
            UASMonsterAudioDirector::PlayActorCue(this, ASBossSpiderPresentationTags::Egg_Crack, Location,
                SecondsUntilHatch);
        }
        break;
    }
    case EASBossSpiderEggState::Hatched:
        UASMonsterAudioDirector::StopActorCueLoop(this, ASBossSpiderAudioTags::Egg_Incubate);
        UASMonsterAudioDirector::PlayActorCue(this, ASBossSpiderPresentationTags::Egg_Hatch, Location);
        break;
    case EASBossSpiderEggState::Expired:
        // 부화 전에 깨지면 부화 순간에 맞춰 예약된 균열 소리를 지운다.
        UASMonsterAudioDirector::CancelPendingActorCues(this);
        UASMonsterAudioDirector::StopActorCueLoop(this, ASBossSpiderAudioTags::Egg_Incubate);
        UASMonsterAudioDirector::PlayActorCue(this, ASBossSpiderPresentationTags::Egg_Destroy, Location);
        break;
    }
}

void AASBossSpiderEgg::PlayLandingEffects(USplineMeshComponent* WebStrand, const FVector& WebAnchor)
{
    const float DescentEndTime = ObservedDescentEndServerTime;
    ObservedDescentEndServerTime = 0.0f;
    if (DescentEndTime <= 0.0f || GetNetMode() == NM_DedicatedServer)
    {
        return;
    }

    UWorld* World = GetWorld();
    const AGameStateBase* GameState = World->GetGameState();
    const double ServerTime = GameState ? GameState->GetServerWorldTimeSeconds() : World->GetTimeSeconds();
    if (ServerTime - DescentEndTime > LandingEffectsMaxDelay)
    {
        return;
    }

    if (LandingDustSystem)
    {
        const FVector Location = GetActorLocation();
        FHitResult FloorHit;
        const FCollisionQueryParams FloorQuery(SCENE_QUERY_STAT(BossSpiderEggLanding), false, this);
        const bool bHitFloor = World->LineTraceSingleByChannel(FloorHit, Location + FVector(0, 0, 30),
            Location - FVector(0, 0, 150), ECC_WorldStatic, FloorQuery);
        const FVector GroundNormal = bHitFloor ? FVector(FloorHit.ImpactNormal) : FVector::UpVector;
        const FVector DustLocation = (bHitFloor ? FVector(FloorHit.ImpactPoint) : Location) + GroundNormal * 5.0f;
        UNiagaraFunctionLibrary::SpawnSystemAtLocation(this, LandingDustSystem, DustLocation,
            FRotationMatrix::MakeFromZ(GroundNormal).Rotator(), FVector(0.55f), true, true, ENCPoolMethod::AutoRelease);
    }

    if (!IsValid(WebStrand))
    {
        return;
    }

    const FVector Top = WebStrand->GetComponentTransform().InverseTransformPosition(WebAnchor);
    const FVector Bottom = WebStrand->GetEndPosition();
    const FVector Tangent = Bottom - Top;
    if (Tangent.IsNearlyZero())
    {
        return;
    }
    WebStrand->SetStartAndEnd(Top, Tangent, Bottom, Tangent);
    WebStrand->SetVisibility(true);

    const double RetractStartTime = World->GetTimeSeconds() + LandingWebHoldTime;
    FTimerDelegate RetractWeb = FTimerDelegate::CreateWeakLambda(this,
        [this, WeakStrand = TWeakObjectPtr<USplineMeshComponent>(WebStrand), Top, Bottom, RetractStartTime]()
        {
            USplineMeshComponent* Strand = WeakStrand.Get();
            if (!Strand)
            {
                GetWorldTimerManager().ClearTimer(LandingWebTimerHandle);
                return;
            }

            const double Alpha = (GetWorld()->GetTimeSeconds() - RetractStartTime) / LandingWebRetractTime;
            if (Alpha >= 1.0)
            {
                Strand->SetVisibility(false);
                GetWorldTimerManager().ClearTimer(LandingWebTimerHandle);
                return;
            }

            const FVector End = FMath::Lerp(Bottom, Top, FMath::Square(FMath::Max(0.0, Alpha)));
            const FVector RetractTangent = End - Top;
            Strand->SetStartAndEnd(Top, RetractTangent, End, RetractTangent);
        });
    GetWorldTimerManager().SetTimer(LandingWebTimerHandle, RetractWeb, LandingWebTickInterval, true,
        LandingWebHoldTime);
}

void AASBossSpiderEgg::LandEgg()
{
    if (!HasAuthority() || EggState != EASBossSpiderEggState::Descending)
    {
        return;
    }

    GetWorldTimerManager().ClearTimer(LandingTimerHandle);
    SetDescentInvulnerable(false);
    SetCanBeDamaged(true);
    LandingEndServerTime = 0.0f;
    HatchEndServerTime = GetWorld()->GetTimeSeconds() + FMath::Max(0.05f, ActiveConfig.HatchDelay);
    SetEggState(EASBossSpiderEggState::Incubating);
    GetWorldTimerManager().SetTimer(HatchTimerHandle, this, &ThisClass::HatchEgg,
        FMath::Max(0.05f, ActiveConfig.HatchDelay), false);
}

void AASBossSpiderEgg::HatchEgg()
{
    if (!HasAuthority() || EggState != EASBossSpiderEggState::Incubating || bHatchStarted)
    {
        return;
    }

    bHatchStarted = true;
    if (!BossMonster.IsValid() || BossMonster->IsDead() || !SpawnEliteMinion())
    {
        ExpireEgg();
        return;
    }

    GetWorldTimerManager().ClearTimer(BossMonitorTimerHandle);
    ReleaseEggActiveTag();
    SetEggState(EASBossSpiderEggState::Hatched);
    if (ActiveConfig.HatchDespawnDelay <= 0.0f)
    {
        Destroy();
    }
    else
    {
        SetLifeSpan(ActiveConfig.HatchDespawnDelay);
    }
}

void AASBossSpiderEgg::MonitorBossLifetime()
{
    if (!HasAuthority())
    {
        return;
    }

    if (!BossMonster.IsValid() || BossMonster->IsDead())
    {
        ExpireEgg();
    }
}

void AASBossSpiderEgg::ExpireEgg()
{
    if (!HasAuthority() || EggState == EASBossSpiderEggState::Expired)
    {
        return;
    }

    GetWorldTimerManager().ClearTimer(LandingTimerHandle);
    GetWorldTimerManager().ClearTimer(HatchTimerHandle);
    GetWorldTimerManager().ClearTimer(BossMonitorTimerHandle);
    SetDescentInvulnerable(false);
    ReleaseEggActiveTag();
    SetEggState(EASBossSpiderEggState::Expired);
    SetLifeSpan(0.2f);
}

bool AASBossSpiderEgg::SpawnEliteMinion()
{
    UWorld* World = GetWorld();
    AASMonsterCharacter* Boss = BossMonster.Get();
    if (!World || !IsValid(Boss))
    {
        return false;
    }

    TSubclassOf<AASMonsterCharacter> MinionClass = ActiveConfig.EliteMinionClass;
    if (!HatchlingClasses.IsEmpty())
    {
        TArray<UClass*> LoadedClasses;
        LoadedClasses.Reserve(HatchlingClasses.Num());
        for (const TSoftClassPtr<AASMonsterCharacter>& HatchlingClass : HatchlingClasses)
        {
            if (UClass* LoadedClass = HatchlingClass.Get())
            {
                LoadedClasses.Add(LoadedClass);
            }
            else if (!HatchlingClass.IsNull())
            {
                UE_LOG(LogASBossSpiderEgg, Warning, TEXT("Hatchling class was not preloaded: %s"), *HatchlingClass.ToString());
            }
        }
        if (LoadedClasses.IsEmpty())
        {
            return false;
        }
        MinionClass = LoadedClasses[FMath::RandHelper(LoadedClasses.Num())];
    }
    if (!MinionClass)
    {
        return false;
    }

    // 새끼는 알이 선 자리(알을 놓을 때 내비메시 위인지 확인한 자리)에 그대로 세운다: 알 밑의 바닥을 찾아 새끼의 캡슐을 그 위에 놓는다.
    // 예전에는 엔진의 스폰 위치 보정(AdjustIfPossibleButAlwaysSpawn)에 맡겼는데, 보정이 새끼를 알의 몸 밖으로 1m 넘게
    // 밀어내면서 내비메시 밖에 세우는 일이 있었다. 바닥을 못 찾으면 예전처럼 보정에 맡긴다.
    FVector SpawnLocation = GetActorLocation();
    UCapsuleComponent* EggCapsule = GetCapsuleComponent();
    const ACharacter* MinionDefaults = MinionClass->GetDefaultObject<ACharacter>();
    const UCapsuleComponent* MinionCapsule = MinionDefaults ? MinionDefaults->GetCapsuleComponent() : nullptr;
    bool bPlacedOnFloor = false;
    if (EggCapsule && MinionCapsule)
    {
        const float EggHalfHeight = EggCapsule->GetScaledCapsuleHalfHeight();
        const float MinionHalfHeight = MinionCapsule->GetUnscaledCapsuleHalfHeight()
            * static_cast<float>(MinionCapsule->GetRelativeScale3D().GetAbsMin());
        FHitResult Floor;
        FCollisionQueryParams FloorQuery(SCENE_QUERY_STAT(BossSpiderEggHatch), false, this);
        // 보스는 알에 막히지 않아서 알 위에 서 있을 수 있다. 보스의 몸을 바닥으로 보지 않는다.
        FloorQuery.AddIgnoredActor(Boss);
        if (MinionHalfHeight > 0.0f && World->LineTraceSingleByChannel(Floor, SpawnLocation + FVector(0.0f, 0.0f, EggHalfHeight),
            SpawnLocation - FVector(0.0f, 0.0f, EggHalfHeight + 50.0f), ECC_WorldStatic, FloorQuery) && Floor.ImpactNormal.Z >= 0.5f)
        {
            SpawnLocation.Z = Floor.ImpactPoint.Z + MinionHalfHeight + 2.0f;
            bPlacedOnFloor = true;
        }
    }
    const FTransform SpawnTransform(GetActorRotation(), SpawnLocation);
    AASMonsterCharacter* EliteMinion = World->SpawnActorDeferred<AASMonsterCharacter>(MinionClass, SpawnTransform, Boss, Boss,
        bPlacedOnFloor ? ESpawnActorCollisionHandlingMethod::AlwaysSpawn
            : ESpawnActorCollisionHandlingMethod::AdjustIfPossibleButAlwaysSpawn);
    if (!EliteMinion)
    {
        return false;
    }

    EliteMinion->SetCountsTowardNightWave(false);
    if (bPlacedOnFloor)
    {
        // 알은 부화한 뒤에도 잠깐 남는다(HatchDespawnDelay). 그동안 알의 몸이 그 안에 선 새끼를 막거나 밀어내지 않게 한다.
        EggCapsule->IgnoreActorWhenMoving(EliteMinion, true);
        if (UCapsuleComponent* NewCapsule = EliteMinion->GetCapsuleComponent())
        {
            NewCapsule->IgnoreActorWhenMoving(this, true);
        }
    }
    EliteMinion->FinishSpawning(SpawnTransform);
    // 마지막 안전망: 그래도 내비메시 밖에 서 있으면(바닥을 못 찾아 보정에 맡긴 경우 등) 가장 가까운 내비메시 위 자리로 바로 옮긴다.
    // 거기서는 길찾기가 시작되지 않는다.
    if (UASCharacterMovementComponent* Movement = Cast<UASCharacterMovementComponent>(EliteMinion->GetCharacterMovement()))
    {
        // 내비메시 위에 서도 다른 몬스터의 몸과 겹쳐 태어났으면(알끼리 가깝거나 누가 그 자리에 서 있을 때) 가장 가까운 빈 자리로 옮긴다.
        // 겹친 채 두면 벽 옆에서 서로 끼어 못 움직이는 일이 있었다.
        Movement->SnapToNavigation(true);
    }
    return true;
}

void AASBossSpiderEgg::ReleaseEggActiveTag()
{
	if (!bEggActiveTagRegistered)
    {
        return;
    }
	bEggActiveTagRegistered = false;

    if (AASMonsterCharacter* Boss = BossMonster.Get())
    {
		if (UAbilitySystemComponent* BossASC = UAbilitySystemBlueprintLibrary::GetAbilitySystemComponent(Boss))
        {
			BossASC->RemoveLooseGameplayTag(ASGameplayTags::State_BossSpider_Egg_Active, 1,
				EGameplayTagReplicationState::TagAndCountToAll);
        }
    }
}

void AASBossSpiderEgg::SetDescentInvulnerable(const bool bInvulnerable)
{
    if (bDescentInvulnerable == bInvulnerable)
    {
        return;
    }

    UAbilitySystemComponent* ASC = GetAbilitySystemComponent();
    if (!ASC)
    {
        return;
    }

    bDescentInvulnerable = bInvulnerable;
    if (bInvulnerable)
    {
        ASC->AddLooseGameplayTag(ASGameplayTags::State_Invulnerable, 1,
            EGameplayTagReplicationState::TagAndCountToAll);
    }
    else
    {
        ASC->RemoveLooseGameplayTag(ASGameplayTags::State_Invulnerable, 1,
            EGameplayTagReplicationState::TagAndCountToAll);
    }
}

void AASBossSpiderEgg::SetEggState(const EASBossSpiderEggState NewState)
{
    EggState = NewState;
    if (HasActorBegunPlay())
    {
        OnRep_EggState();
    }
    ForceNetUpdate();
}

void AASBossSpiderEgg::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
    Super::GetLifetimeReplicatedProps(OutLifetimeProps);
    DOREPLIFETIME(AASBossSpiderEgg, EggState);
    DOREPLIFETIME(AASBossSpiderEgg, LandingEndServerTime);
    DOREPLIFETIME(AASBossSpiderEgg, HatchEndServerTime);
}
