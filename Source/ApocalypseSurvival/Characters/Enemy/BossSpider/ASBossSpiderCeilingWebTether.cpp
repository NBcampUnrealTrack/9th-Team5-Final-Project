#include "Characters/Enemy/BossSpider/ASBossSpiderCeilingWebTether.h"

#include "Components/SceneComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Components/SplineMeshComponent.h"
#include "GameFramework/Character.h"
#include "Net/UnrealNetwork.h"

AASBossSpiderCeilingWebTether::AASBossSpiderCeilingWebTether()
{
    bReplicates = true;
    bAlwaysRelevant = true;
    SetReplicateMovement(false);
    PrimaryActorTick.bCanEverTick = true;

    SceneRoot = CreateDefaultSubobject<USceneComponent>(TEXT("SceneRoot"));
    SetRootComponent(SceneRoot);

    WebStrand = CreateDefaultSubobject<USplineMeshComponent>(TEXT("WebStrand"));
    WebStrand->SetupAttachment(SceneRoot);
    WebStrand->SetMobility(EComponentMobility::Movable);
    WebStrand->SetForwardAxis(ESplineMeshAxis::Z, false);
    WebStrand->SetCollisionEnabled(ECollisionEnabled::NoCollision);
    WebStrand->SetCanEverAffectNavigation(false);
    WebStrand->SetCastShadow(false);
    WebStrand->SetStartScale(FVector2D(0.055f), false);
    WebStrand->SetEndScale(FVector2D(0.045f), false);
    WebStrand->SetVisibility(false, true);
}

void AASBossSpiderCeilingWebTether::InitializeTether(ACharacter* InBossCharacter, const FVector& InCeilingAnchor)
{
    if (!HasAuthority() || !IsValid(InBossCharacter))
    {
        return;
    }

    BossCharacter = InBossCharacter;
    CeilingAnchor = InCeilingAnchor;
    ForceNetUpdate();
}

void AASBossSpiderCeilingWebTether::BeginPlay()
{
    Super::BeginPlay();
    UpdateWebStrand();
}

void AASBossSpiderCeilingWebTether::Tick(float DeltaSeconds)
{
    Super::Tick(DeltaSeconds);
    UpdateWebStrand();
}

void AASBossSpiderCeilingWebTether::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
    Super::GetLifetimeReplicatedProps(OutLifetimeProps);
    DOREPLIFETIME(AASBossSpiderCeilingWebTether, BossCharacter);
    DOREPLIFETIME(AASBossSpiderCeilingWebTether, CeilingAnchor);
}

void AASBossSpiderCeilingWebTether::OnRep_TetherData()
{
    UpdateWebStrand();
}

void AASBossSpiderCeilingWebTether::UpdateWebStrand()
{
    if (!WebStrand || !WebStrand->GetStaticMesh())
    {
        return;
    }

    ACharacter* Boss = BossCharacter.Get();
    if (!IsValid(Boss) || CeilingAnchor.IsNearlyZero())
    {
        WebStrand->SetVisibility(false, true);
        return;
    }

    FVector TailLocation = Boss->GetActorLocation();
    if (USkeletalMeshComponent* BossMesh = Boss->GetMesh(); BossMesh && BossMesh->DoesSocketExist(TEXT("VFX_WebTail")))
    {
        TailLocation = BossMesh->GetSocketLocation(TEXT("VFX_WebTail"));
    }

    const FVector TetherCenter = (TailLocation + CeilingAnchor) * 0.5f;
    SetActorLocation(TetherCenter, false, nullptr, ETeleportType::TeleportPhysics);

    const FVector LocalStart = TailLocation - TetherCenter;
    const FVector LocalEnd = CeilingAnchor - TetherCenter;
    const FVector Tangent = LocalEnd - LocalStart;
    if (Tangent.IsNearlyZero())
    {
        WebStrand->SetVisibility(false, true);
        return;
    }

    // Spline meshes build their cross-section from the tangent and up direction.
    const bool bNearVertical = FMath::Abs(Tangent.GetSafeNormal().Z) > 0.9;
    WebStrand->SetSplineUpDir(bNearVertical ? FVector::ForwardVector : FVector::UpVector, false);
    WebStrand->SetStartAndEnd(LocalStart, Tangent, LocalEnd, Tangent, true);
    WebStrand->SetVisibility(true, true);
}
