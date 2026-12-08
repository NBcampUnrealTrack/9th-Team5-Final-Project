#include "Characters/Enemy/Components/ASMonsterHitPresentationComponent.h"

#include "Components/SkeletalMeshComponent.h"
#include "Core/Rendering/ASOcclusionSilhouetteSubsystem.h"
#include "Engine/World.h"
#include "GameFramework/Actor.h"
#include "MapSystem/Vision/ASVisibilityComponent.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "TimerManager.h"

namespace ASMonsterHitPresentationParameters
{
    const FName OutlineColor(TEXT("OutlineColor"));
    const FName OutlineWidth(TEXT("OutlineWidth"));
    const FName OutlineEmissiveStrength(TEXT("OutlineEmissiveStrength"));
}

UASMonsterHitPresentationComponent::UASMonsterHitPresentationComponent()
{
    PrimaryComponentTick.bCanEverTick = false;
    SetIsReplicatedByDefault(false);
}

void UASMonsterHitPresentationComponent::Initialize(
    USkeletalMeshComponent* InBodyMesh,
    const FASMonsterHitPresentationDefinition& InDefinition)
{
    ShutdownPresentation();

    BodyMesh = InBodyMesh;
    Definition = InDefinition;
    bInitialized = true;

    if (!CanCreatePresentation())
    {
        return;
    }

    CreateMaterialInstances();
    if (!IsValid(HitFlashMaterialInstance) || !IsValid(OutlineMaterialInstance))
    {
        ShutdownPresentation();
        return;
    }

    CreateOutlineMesh();
    if (!IsValid(OutlineMesh))
    {
        ShutdownPresentation();
        return;
    }

    ApplyNormalVisualState();
    RefreshOwnerVisibility();
}

void UASMonsterHitPresentationComponent::PlayDamageFlash()
{
    PlayDamageFlash(Definition.FlashDuration, 1.0f);
}

void UASMonsterHitPresentationComponent::PlayDamageFlash(const float DurationOverride, const float IntensityScale)
{
    if (!bInitialized || !Definition.bEnabled || GetNetMode() == NM_DedicatedServer
        || !IsValid(BodyMesh) || !IsValid(OutlineMesh)
        || !IsValid(HitFlashMaterialInstance) || !IsValid(OutlineMaterialInstance))
    {
        return;
    }

    ActiveFlashIntensityScale = bFlashActive
        ? FMath::Max(ActiveFlashIntensityScale, FMath::Max(0.0f, IntensityScale))
        : FMath::Max(0.0f, IntensityScale);
    ApplyHitVisualState();

    UWorld* World = GetWorld();
    if (!World)
    {
        StopDamageFlash();
        return;
    }

    World->GetTimerManager().ClearTimer(HitFlashTimerHandle);
    World->GetTimerManager().SetTimer(
        HitFlashTimerHandle,
        this,
        &UASMonsterHitPresentationComponent::StopDamageFlash,
        FMath::Max(0.01f, DurationOverride),
        false);
}

void UASMonsterHitPresentationComponent::ShutdownPresentation()
{
    if (UWorld* World = GetWorld())
    {
        World->GetTimerManager().ClearTimer(HitFlashTimerHandle);
    }
    HitFlashTimerHandle.Invalidate();

    if (IsValid(BodyMesh) && bFlashActive)
    {
        BodyMesh->SetOverlayMaterial(nullptr);
    }

    bFlashActive = false;
    ActiveFlashIntensityScale = 1.0f;

    if (IsValid(OutlineMesh))
    {
        OutlineMesh->SetLeaderPoseComponent(nullptr);
        OutlineMesh->DestroyComponent();
    }

    OutlineMesh = nullptr;
    HitFlashMaterialInstance = nullptr;
    OutlineMaterialInstance = nullptr;
    BodyMesh = nullptr;
    Definition = FASMonsterHitPresentationDefinition();
    bInitialized = false;
}

void UASMonsterHitPresentationComponent::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
    ShutdownPresentation();
    Super::EndPlay(EndPlayReason);
}

bool UASMonsterHitPresentationComponent::CanCreatePresentation() const
{
    return Definition.bEnabled
        && GetNetMode() != NM_DedicatedServer
        && IsValid(GetOwner())
        && IsValid(BodyMesh)
        && IsValid(BodyMesh->GetSkeletalMeshAsset())
        && IsValid(Definition.HitFlashOverlayMaterial)
        && IsValid(Definition.OutlineMaterial);
}

void UASMonsterHitPresentationComponent::CreateMaterialInstances()
{
    HitFlashMaterialInstance = UMaterialInstanceDynamic::Create(
        Definition.HitFlashOverlayMaterial, this);
    OutlineMaterialInstance = UMaterialInstanceDynamic::Create(
        Definition.OutlineMaterial, this);

    if (IsValid(OutlineMaterialInstance))
    {
        OutlineMaterialInstance->SetScalarParameterValue(
            ASMonsterHitPresentationParameters::OutlineWidth,
            FMath::Max(0.0f, Definition.OutlineWidth));
    }
}

void UASMonsterHitPresentationComponent::CreateOutlineMesh()
{
    AActor* Owner = GetOwner();
    if (!IsValid(Owner) || !IsValid(BodyMesh) || !IsValid(OutlineMaterialInstance))
    {
        return;
    }

    OutlineMesh = NewObject<USkeletalMeshComponent>(Owner, TEXT("HitOutlineMesh"));
    if (!IsValid(OutlineMesh))
    {
        return;
    }

    Owner->AddInstanceComponent(OutlineMesh);
    OutlineMesh->SetupAttachment(BodyMesh);
    OutlineMesh->SetRelativeTransform(FTransform::Identity);
    OutlineMesh->SetSkeletalMesh(BodyMesh->GetSkeletalMeshAsset());
    OutlineMesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
    OutlineMesh->SetGenerateOverlapEvents(false);
    OutlineMesh->SetCanEverAffectNavigation(false);
    OutlineMesh->SetCastShadow(false);
    OutlineMesh->SetReceivesDecals(false);
    OutlineMesh->SetRenderCustomDepth(false);
    UASOcclusionSilhouetteSubsystem::ExcludeVisualEffect(*OutlineMesh);
    OutlineMesh->SetBoundsScale(1.05f);

    const int32 MaterialCount = OutlineMesh->GetNumMaterials();
    for (int32 MaterialIndex = 0; MaterialIndex < MaterialCount; ++MaterialIndex)
    {
        OutlineMesh->SetMaterial(MaterialIndex, OutlineMaterialInstance);
    }

    OutlineMesh->RegisterComponent();
    OutlineMesh->SetLeaderPoseComponent(BodyMesh);
    OutlineMesh->SetComponentTickEnabled(false);
}

void UASMonsterHitPresentationComponent::ApplyNormalVisualState()
{
    if (IsValid(BodyMesh) && bFlashActive)
    {
        BodyMesh->SetOverlayMaterial(nullptr);
    }

    if (IsValid(OutlineMaterialInstance))
    {
        OutlineMaterialInstance->SetVectorParameterValue(
            ASMonsterHitPresentationParameters::OutlineColor,
            Definition.NormalOutlineColor);
        OutlineMaterialInstance->SetScalarParameterValue(
            ASMonsterHitPresentationParameters::OutlineEmissiveStrength,
            FMath::Max(0.0f, Definition.NormalOutlineEmissiveStrength));
    }

    bFlashActive = false;
    ActiveFlashIntensityScale = 1.0f;
}

void UASMonsterHitPresentationComponent::ApplyHitVisualState()
{
    BodyMesh->SetOverlayMaterial(HitFlashMaterialInstance);
    OutlineMaterialInstance->SetVectorParameterValue(
        ASMonsterHitPresentationParameters::OutlineColor,
        Definition.HitOutlineColor);
    OutlineMaterialInstance->SetScalarParameterValue(
        ASMonsterHitPresentationParameters::OutlineEmissiveStrength,
        FMath::Max(0.0f, Definition.HitOutlineEmissiveStrength) * ActiveFlashIntensityScale);
    bFlashActive = true;
    RefreshOwnerVisibility();
}

void UASMonsterHitPresentationComponent::StopDamageFlash()
{
    if (UWorld* World = GetWorld())
    {
        World->GetTimerManager().ClearTimer(HitFlashTimerHandle);
    }
    HitFlashTimerHandle.Invalidate();
    ApplyNormalVisualState();
    RefreshOwnerVisibility();
}

void UASMonsterHitPresentationComponent::RefreshOwnerVisibility() const
{
    const AActor* Owner = GetOwner();
    if (!Owner)
    {
        return;
    }

    if (UASVisibilityComponent* Visibility = Owner->FindComponentByClass<UASVisibilityComponent>())
    {
        Visibility->RefreshLocalPresentation();
    }
}
