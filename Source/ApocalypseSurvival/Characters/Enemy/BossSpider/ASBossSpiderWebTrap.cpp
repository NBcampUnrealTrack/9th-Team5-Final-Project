#include "Characters/Enemy/BossSpider/ASBossSpiderWebTrap.h"

#include "AbilitySystemBlueprintLibrary.h"
#include "AbilitySystemComponent.h"
#include "Characters/Enemy/AI/ASMonsterAIController.h"
#include "Characters/Enemy/AI/StateTree/ASBossSpiderStateTreeTypes.h"
#include "Characters/Enemy/ASMonsterCharacter.h"
#include "Characters/Enemy/ASMonsterGroundFieldMeshComponent.h"
#include "Characters/Player/ASPlayerCharacter.h"
#include "Components/DecalComponent.h"
#include "Components/SceneComponent.h"
#include "Components/StateTreeAIComponent.h"
#include "EngineUtils.h"
#include "Engine/World.h"
#include "GAS/ASAbilityTags.h"
#include "GAS/Characters/Enemies/Abilities/ASBossSpiderPresentationTags.h"
#include "Mass/Monster/Audio/ASMonsterAudioDirector.h"
#include "GameplayEffect.h"
#include "Materials/Material.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Net/UnrealNetwork.h"
#include "StateTreeEvents.h"
#include "StructUtils/StructView.h"
#include "TimerManager.h"
#include "UObject/ConstructorHelpers.h"

AASBossSpiderWebTrap::AASBossSpiderWebTrap()
{
    bReplicates = true;
    SetReplicateMovement(true);
    PrimaryActorTick.bCanEverTick = false;

    SceneRoot = CreateDefaultSubobject<USceneComponent>(TEXT("SceneRoot"));
    RootComponent = SceneRoot;

    GroundFieldMesh = CreateDefaultSubobject<UASMonsterGroundFieldMeshComponent>(TEXT("GroundFieldMesh"));
    GroundFieldMesh->SetupAttachment(SceneRoot);

    static ConstructorHelpers::FObjectFinderOptional<UMaterialInterface> WebGroundSurface(
        TEXT("/Game/ApocalypseSurvival/Characters/Enemy/Spider/VFX/Web/M_BossSpider_WebGround_Surface.M_BossSpider_WebGround_Surface"));
    GroundFieldMaterial = WebGroundSurface.Get();
}

void AASBossSpiderWebTrap::InitializeTrap(AASMonsterCharacter* InBossMonster,
    const FASBossSpiderWebTrapConfig& InConfig)
{
    if (!HasAuthority() || bInitialized || !IsValid(InBossMonster))
    {
        return;
    }

    bInitialized = true;
    BossMonster = InBossMonster;
    ActiveConfig = InConfig;
    TrapRadius = FMath::Max(1.0f, ActiveConfig.TrapRadius);
    RequiredEscapeInputs = FMath::Max(1, ActiveConfig.RequiredEscapeInputs);
    SetTrapState(EASBossSpiderWebTrapState::Arming);
}

void AASBossSpiderWebTrap::BeginPlay()
{
    Super::BeginPlay();

    if (!HasAuthority() || !bInitialized)
    {
        RefreshGroundFieldVisual();
        return;
    }

    const double CurrentTime = GetWorldTimeSeconds();
    // 착지한 프레임부터 함정 판정은 활성이다. ArmTime은 게임플레이 지연에 사용하지 않는다.
    ArmEndServerTime = static_cast<float>(CurrentTime);
    // 서버는 RepNotify를 받지 않으므로, BP Cosmetic 자식도 Arming 상태를 즉시 표현하게 한다.
    OnRep_TrapState();
    OnRep_EscapeProgress();
    GetWorldTimerManager().SetTimer(ExpireTimerHandle, this, &ThisClass::ExpireTrap,
        FMath::Max(0.1f, ActiveConfig.Lifetime), false);
    BeginArmedState();
}

void AASBossSpiderWebTrap::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
    if (HasAuthority())
    {
        ReleaseCapture(true);
    }
    Super::EndPlay(EndPlayReason);
}

void AASBossSpiderWebTrap::PostRepNotifies()
{
    Super::PostRepNotifies();

    if (HasActorBegunPlay())
    {
        // The Blueprint updates the decal parameters in its own variant RepNotify.
        RefreshGroundFieldVisual();
    }
}

void AASBossSpiderWebTrap::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
    Super::GetLifetimeReplicatedProps(OutLifetimeProps);
    DOREPLIFETIME(AASBossSpiderWebTrap, TrapState);
    DOREPLIFETIME(AASBossSpiderWebTrap, TrapRadius);
    DOREPLIFETIME(AASBossSpiderWebTrap, ArmEndServerTime);
    DOREPLIFETIME(AASBossSpiderWebTrap, EscapeInputCount);
    DOREPLIFETIME(AASBossSpiderWebTrap, RequiredEscapeInputs);
    DOREPLIFETIME(AASBossSpiderWebTrap, EscapeEndServerTime);
}

bool AASBossSpiderWebTrap::ServerRegisterBreakFreeInput(AASPlayerCharacter* Player)
{
    if (!HasAuthority() || TrapState != EASBossSpiderWebTrapState::Triggered
        || CapturedPlayer.Get() != Player || !IsValid(Player) || !Player->IsWebBound())
    {
        return false;
    }

    if (GetWorldTimeSeconds() > EscapeEndServerTime + FMath::Max(0.0f, ActiveConfig.EscapeInputGrace))
    {
        return false;
    }

    EscapeInputCount = FMath::Min(RequiredEscapeInputs, EscapeInputCount + 1);
    OnRep_EscapeProgress();
    ForceNetUpdate();
    if (EscapeInputCount < RequiredEscapeInputs)
    {
        return true;
    }

    ReleaseCapture(true);
    SetTrapState(EASBossSpiderWebTrapState::Released);
    SetLifeSpan(0.2f);
    return true;
}

void AASBossSpiderWebTrap::ReleaseCapturedPlayer(AASPlayerCharacter* Player)
{
    if (!HasAuthority() || CapturedPlayer.Get() != Player || !IsValid(Player))
    {
        return;
    }

    ReleaseCapture(true);
    SetTrapState(EASBossSpiderWebTrapState::Released);
    SetLifeSpan(0.2f);
}

void AASBossSpiderWebTrap::OnRep_TrapState()
{
    OnTrapStateChanged(TrapState);
    PlayTrapStateAudio();
    if (HasAuthority())
    {
        RefreshGroundFieldVisual();
    }
}

void AASBossSpiderWebTrap::RefreshGroundFieldVisual()
{
    if (GetNetMode() == NM_DedicatedServer || !GroundFieldMaterial)
    {
        return;
    }

    UDecalComponent* Decal = WebGroundDecal.Get();
    if (!Decal)
    {
        static const FName WebGroundMaterialName(TEXT("M_BossSpider_WebGround"));
        TInlineComponentArray<UDecalComponent*> Decals(this);
        for (UDecalComponent* Candidate : Decals)
        {
            const UMaterialInterface* Material = Candidate->GetDecalMaterial();
            const UMaterial* BaseMaterial = Material ? Material->GetMaterial() : nullptr;
            if (BaseMaterial && BaseMaterial->GetFName() == WebGroundMaterialName)
            {
                Decal = Candidate;
                WebGroundDecal = Candidate;
                break;
            }
        }
    }

    UMaterialInterface* DecalMaterial = Decal ? Decal->GetDecalMaterial() : nullptr;
    if (!DecalMaterial || !Decal->GetVisibleFlag() || TrapRadius <= 0.0f
        || TrapState == EASBossSpiderWebTrapState::Released || TrapState == EASBossSpiderWebTrapState::Expired)
    {
        GroundFieldMesh->ClearGroundField();
        return;
    }

    if (!GroundFieldMID)
    {
        UMaterialInstanceDynamic* MID = UMaterialInstanceDynamic::Create(GroundFieldMaterial, this);
        if (!MID || !GroundFieldMesh->SetGroundFieldMaterial(MID))
        {
            return;
        }
        GroundFieldMID = MID;
    }

    if (AppliedDecalMaterial.Get() != DecalMaterial)
    {
        GroundFieldMID->CopyMaterialUniformParameters(DecalMaterial);
        AppliedDecalMaterial = DecalMaterial;
    }

    // Keep the decal as the Blueprint's parameter source without submitting it for rendering.
    Decal->SetHiddenInGame(true);
    GroundFieldMesh->UpdateGroundField(*Decal, GetActorLocation());
}

void AASBossSpiderWebTrap::OnRep_EscapeProgress()
{
    OnEscapeProgressChanged(EscapeInputCount, RequiredEscapeInputs, EscapeEndServerTime);
    // 입력마다 피치가 조금씩 올라가 풀려 가는 느낌을 준다(태그 소리의 인덱스 피치).
    if (EscapeInputCount > LastAudioEscapeInputCount)
    {
        UASMonsterAudioDirector::PlayActorCue(this, ASBossSpiderAudioTags::WebTrap_Struggle, GetActorLocation(), 0.0f,
            EscapeInputCount);
    }
    LastAudioEscapeInputCount = EscapeInputCount;
}

void AASBossSpiderWebTrap::PlayTrapStateAudio()
{
    if (GetNetMode() == NM_DedicatedServer
        || (LastAudioTrapState.IsSet() && LastAudioTrapState.GetValue() == TrapState))
    {
        return;
    }
    LastAudioTrapState = TrapState;
    switch (TrapState)
    {
    case EASBossSpiderWebTrapState::Triggered:
        UASMonsterAudioDirector::PlayActorCue(this, ASBossSpiderPresentationTags::WebTrap_Capture, GetActorLocation());
        break;
    case EASBossSpiderWebTrapState::Released:
        UASMonsterAudioDirector::PlayActorCue(this, ASBossSpiderPresentationTags::WebTrap_Break, GetActorLocation());
        break;
    case EASBossSpiderWebTrapState::Expired:
        UASMonsterAudioDirector::PlayActorCue(this, ASBossSpiderAudioTags::WebTrap_Expire, GetActorLocation());
        break;
    default:
        break;
    }
}

void AASBossSpiderWebTrap::BeginArmedState()
{
    if (!HasAuthority() || TrapState != EASBossSpiderWebTrapState::Arming)
    {
        return;
    }

    if (!BossMonster.IsValid() || BossMonster->IsDead())
    {
        ExpireTrap();
        return;
    }

    SetTrapState(EASBossSpiderWebTrapState::Armed);
    GetWorldTimerManager().SetTimer(MonitorTimerHandle, this, &ThisClass::MonitorTrap, 0.05f, true);
    MonitorTrap();
}

void AASBossSpiderWebTrap::MonitorTrap()
{
    if (!HasAuthority())
    {
        return;
    }

    if (!BossMonster.IsValid() || BossMonster->IsDead())
    {
        ExpireTrap();
        return;
    }

    if (TrapState == EASBossSpiderWebTrapState::Triggered)
    {
        AASPlayerCharacter* Player = CapturedPlayer.Get();
        if (!IsValid(Player) || Player->IsDead() || Player->IsDowned() || !Player->IsWebBound())
        {
            ReleaseCapture(true);
            SetTrapState(EASBossSpiderWebTrapState::Released);
            SetLifeSpan(0.2f);
        }
        return;
    }

    if (TrapState != EASBossSpiderWebTrapState::Armed)
    {
        return;
    }

    TryCaptureEligiblePlayerInRadius();
}

bool AASBossSpiderWebTrap::TryCaptureEligiblePlayerInRadius()
{
    AASPlayerCharacter* BestCandidate = nullptr;
    float BestDistanceSquared = FMath::Square(TrapRadius);
    for (TActorIterator<AASPlayerCharacter> It(GetWorld()); It; ++It)
    {
        AASPlayerCharacter* Candidate = *It;
        if (!IsPlayerEligible(*Candidate))
        {
            continue;
        }

        const float DistanceSquared = FVector::DistSquared2D(GetActorLocation(), Candidate->GetActorLocation());
        if (DistanceSquared <= BestDistanceSquared)
        {
            BestDistanceSquared = DistanceSquared;
            BestCandidate = Candidate;
        }
    }

    if (BestCandidate)
    {
        return TryCapturePlayer(*BestCandidate);
    }

    return false;
}

void AASBossSpiderWebTrap::ExpireTrap()
{
    if (!HasAuthority() || TrapState == EASBossSpiderWebTrapState::Expired)
    {
        return;
    }

    GetWorldTimerManager().ClearTimer(ArmTimerHandle);
    GetWorldTimerManager().ClearTimer(MonitorTimerHandle);
    GetWorldTimerManager().ClearTimer(ExpireTimerHandle);
    ReleaseCapture(true);
    SetTrapState(EASBossSpiderWebTrapState::Expired);
    SetLifeSpan(0.2f);
}

bool AASBossSpiderWebTrap::TryCapturePlayer(AASPlayerCharacter& Player)
{
    AASMonsterCharacter* Boss = BossMonster.Get();
    UAbilitySystemComponent* SourceASC = Boss ? UAbilitySystemBlueprintLibrary::GetAbilitySystemComponent(Boss) : nullptr;
    UAbilitySystemComponent* TargetASC = UAbilitySystemBlueprintLibrary::GetAbilitySystemComponent(&Player);
    if (!SourceASC || !TargetASC || !ActiveConfig.WebBoundEffectClass
		|| SourceASC->HasMatchingGameplayTag(ASGameplayTags::State_BossSpider_Capture_Active))
    {
        return false;
    }

    FGameplayEffectContextHandle Context = SourceASC->MakeEffectContext();
    Context.AddSourceObject(this);
    FGameplayEffectSpecHandle Spec = SourceASC->MakeOutgoingSpec(ActiveConfig.WebBoundEffectClass, 1.0f, Context);
    if (!Spec.IsValid())
    {
        return false;
    }

    Spec.Data->SetDuration(FMath::Max(0.1f, ActiveConfig.BoundDuration), true);
    BoundEffectHandle = TargetASC->ApplyGameplayEffectSpecToSelf(*Spec.Data.Get());
    if (!BoundEffectHandle.IsValid() || !TargetASC->HasMatchingGameplayTag(ASGameplayTags::State_WebBound))
    {
        BoundEffectHandle.Invalidate();
        return false;
    }

    CapturedPlayer = &Player;
    Player.SetActiveWebTrap(this);
    EscapeInputCount = 0;
    EscapeEndServerTime = static_cast<float>(GetWorldTimeSeconds() + FMath::Max(0.05f, ActiveConfig.EscapeInputWindow));
	RegisterBossCaptureState();
    SetTrapState(EASBossSpiderWebTrapState::Triggered);
    OnRep_EscapeProgress();
    ForceNetUpdate();
	SendCaptureStateTreeEvent(ASGameplayTags::StateTreeEvent_BossSpider_CaptureReady, &Player);
    return true;
}

void AASBossSpiderWebTrap::ReleaseCapture(const bool bRemoveBoundEffect)
{
    AASPlayerCharacter* Player = CapturedPlayer.Get();
	if (bBossCaptureStateRegistered)
	{
		SendCaptureStateTreeEvent(ASGameplayTags::StateTreeEvent_BossSpider_CaptureCancelled, Player);
	}
    if (IsValid(Player))
    {
        if (bRemoveBoundEffect)
        {
            if (UAbilitySystemComponent* PlayerASC = UAbilitySystemBlueprintLibrary::GetAbilitySystemComponent(Player))
            {
                PlayerASC->RemoveActiveGameplayEffect(BoundEffectHandle);
            }
        }
        Player->ClearActiveWebTrap(this);
    }

	ReleaseBossCaptureState();
    CapturedPlayer.Reset();
    BoundEffectHandle.Invalidate();
    EscapeInputCount = 0;
    EscapeEndServerTime = 0.0f;
    OnRep_EscapeProgress();
}

bool AASBossSpiderWebTrap::IsCaptureActiveFor(const AActor* Target) const
{
	return HasAuthority()
		&& TrapState == EASBossSpiderWebTrapState::Triggered
		&& IsValid(Target)
		&& CapturedPlayer.Get() == Target
		&& bBossCaptureStateRegistered;
}

void AASBossSpiderWebTrap::SendCaptureStateTreeEvent(const FGameplayTag& EventTag, AActor* Target) const
{
	const AASMonsterCharacter* Boss = BossMonster.Get();
	const AASMonsterAIController* Controller = Boss ? Cast<AASMonsterAIController>(Boss->GetController()) : nullptr;
	UStateTreeAIComponent* StateTree = Controller ? Controller->GetStateTreeAIComponent() : nullptr;
	if (!HasAuthority() || !EventTag.IsValid() || !IsValid(StateTree) || !StateTree->IsRunning())
	{
		return;
	}

	FASBossSpiderCaptureEventPayload Payload;
	Payload.Target = Target;
	Payload.SourceTrap = const_cast<AASBossSpiderWebTrap*>(this);
	StateTree->SendStateTreeEvent(EventTag, FConstStructView::Make(Payload), GetFName());
}

void AASBossSpiderWebTrap::RegisterBossCaptureState()
{
	if (bBossCaptureStateRegistered)
	{
		return;
	}

	AASMonsterCharacter* Boss = BossMonster.Get();
	UAbilitySystemComponent* BossASC = Boss ? UAbilitySystemBlueprintLibrary::GetAbilitySystemComponent(Boss) : nullptr;
	if (IsValid(BossASC))
	{
		BossASC->AddLooseGameplayTag(ASGameplayTags::State_BossSpider_Capture_Active, 1,
			EGameplayTagReplicationState::TagAndCountToAll);
		bBossCaptureStateRegistered = true;
	}
}

void AASBossSpiderWebTrap::ReleaseBossCaptureState()
{
	if (!bBossCaptureStateRegistered)
	{
		return;
	}
	bBossCaptureStateRegistered = false;

	AASMonsterCharacter* Boss = BossMonster.Get();
	UAbilitySystemComponent* BossASC = Boss ? UAbilitySystemBlueprintLibrary::GetAbilitySystemComponent(Boss) : nullptr;
	if (IsValid(BossASC))
	{
		BossASC->RemoveLooseGameplayTag(ASGameplayTags::State_BossSpider_Capture_Active, 1,
			EGameplayTagReplicationState::TagAndCountToAll);
	}
}

void AASBossSpiderWebTrap::SetTrapState(const EASBossSpiderWebTrapState NewState)
{
    TrapState = NewState;
    if (HasActorBegunPlay())
    {
        OnRep_TrapState();
    }
    ForceNetUpdate();
}

bool AASBossSpiderWebTrap::IsPlayerEligible(const AASPlayerCharacter& Player) const
{
    return !Player.IsDead() && !Player.IsDowned() && !Player.IsWebBound();
}

double AASBossSpiderWebTrap::GetWorldTimeSeconds() const
{
    const UWorld* World = GetWorld();
    return World ? World->GetTimeSeconds() : 0.0;
}
