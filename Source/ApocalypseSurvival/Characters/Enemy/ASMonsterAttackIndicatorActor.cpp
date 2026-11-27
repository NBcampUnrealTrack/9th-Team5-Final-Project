#include "Characters/Enemy/ASMonsterAttackIndicatorActor.h"

#include "Components/SceneComponent.h"
#include "Components/DecalComponent.h"
#include "Characters/Enemy/ASMonsterIndicatorGroundProjection.h"
#include "Characters/Enemy/ASMonsterTelegraphMeshComponent.h"
#include "Characters/Enemy/Data/ASMonsterAttackIndicatorSettings.h"
#include "Engine/World.h"
#include "MapSystem/Vision/ASFogMaterialBinding.h"
#include "MaterialShared.h"
#include "Materials/Material.h"
#include "Materials/MaterialInterface.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "GameFramework/GameStateBase.h"
#include "Net/UnrealNetwork.h"
#include "NiagaraFunctionLibrary.h"
#include "NiagaraSystem.h"
#include "SceneInterface.h"
#include "ShaderCore.h"
#include "CollisionQueryParams.h"
#include "Engine/OverlapResult.h"
#include "AbilitySystemInterface.h"
#include "AbilitySystemComponent.h"
#include "Kismet/GameplayStatics.h"
#include "GameFramework/DamageType.h"

AASMonsterAttackIndicatorActor::AASMonsterAttackIndicatorActor()
{
    PrimaryActorTick.bCanEverTick = true;
    bReplicates = true;
    SetReplicateMovement(true);

    SceneRoot = CreateDefaultSubobject<USceneComponent>(TEXT("SceneRoot"));
    RootComponent = SceneRoot;

    IndicatorDecal = CreateDefaultSubobject<UDecalComponent>(TEXT("IndicatorDecal"));
    IndicatorDecal->SetupAttachment(SceneRoot);
    IndicatorDecal->SetRelativeRotation(FRotator(-90.0f, 0.0f, 0.0f));

    TelegraphMesh = CreateDefaultSubobject<UASMonsterTelegraphMeshComponent>(TEXT("TelegraphMesh"));
    TelegraphMesh->SetupAttachment(SceneRoot);
    SetActorEnableCollision(false);
}

void AASMonsterAttackIndicatorActor::PreRegisterAllComponents()
{
    Super::PreRegisterAllComponents();

    const UWorld* World = GetWorld();
    if (!bIndicatorInitialized && IndicatorDecal && World && World->IsGameWorld())
    {
        HideIndicatorVisual();
    }
}

void AASMonsterAttackIndicatorActor::BeginPlay()
{
    Super::BeginPlay();

    // 서버는 FinishSpawning 이후, 클라이언트는 복제값이 이미 도착한 경우에만 초기화한다.
    NotifyIndicatorInitialized();
}

void AASMonsterAttackIndicatorActor::Tick(float DeltaSeconds)
{
    Super::Tick(DeltaSeconds);

    if (bIndicatorInitialized && !bImpactFinished)
    {
       const float Progress = GetProgress();
       UpdateCommonIndicatorProgress(Progress);
       BP_OnIndicatorProgress(Progress);
       TryShowIndicatorVisual();
    }
}

void AASMonsterAttackIndicatorActor::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
    Super::GetLifetimeReplicatedProps(OutLifetimeProps);

    DOREPLIFETIME(AASMonsterAttackIndicatorActor, Shape);
    DOREPLIFETIME(AASMonsterAttackIndicatorActor, Radius);
    DOREPLIFETIME(AASMonsterAttackIndicatorActor, Length);
    DOREPLIFETIME(AASMonsterAttackIndicatorActor, Width);
    DOREPLIFETIME(AASMonsterAttackIndicatorActor, Duration);
    DOREPLIFETIME(AASMonsterAttackIndicatorActor, AngleDegrees);
    DOREPLIFETIME(AASMonsterAttackIndicatorActor, InnerRadius);
    DOREPLIFETIME(AASMonsterAttackIndicatorActor, StartServerTime);
}

void AASMonsterAttackIndicatorActor::InitializeIndicator(EASMonsterAttackIndicatorShape InShape, float InRadius,
    float InLength, float InWidth, float InDuration, float InAngleDegrees, float InInnerRadius)
{
    if (!HasAuthority())
    {
       return;
    }

    Shape = InShape;
    Radius = FMath::Max(0.0f, InRadius);
    Length = FMath::Max(0.0f, InLength);
    Width = FMath::Max(0.0f, InWidth);
    Duration = FMath::Max(0.01f, InDuration);
    AngleDegrees = FMath::Clamp(InAngleDegrees, 0.0f, 360.0f);
    InnerRadius = InShape == EASMonsterAttackIndicatorShape::Ring
        ? FMath::Clamp(InInnerRadius, 0.0f, Radius)
        : 0.0f;
    StartServerTime = GetWorld() ? GetWorld()->GetTimeSeconds() : 0.0f;
    SetLifeSpan(Duration + 0.2f);
    ForceNetUpdate();
    NotifyIndicatorInitialized();
}

void AASMonsterAttackIndicatorActor::FinishWithImpact(
    UNiagaraSystem* ImpactVFX, TSubclassOf<AActor> ImpactVFXActorClass,
    const float Scale, const float ImpactVFXActorLifetime)
{
    if (HasAuthority() && !bImpactFinished)
    {
        MulticastFinishWithImpact(ImpactVFX, ImpactVFXActorClass, Scale, ImpactVFXActorLifetime);
        SetLifeSpan(0.2f);
    }
}

void AASMonsterAttackIndicatorActor::MulticastFinishWithImpact_Implementation(
    UNiagaraSystem* ImpactVFX, TSubclassOf<AActor> ImpactVFXActorClass,
    const float Scale, const float ImpactVFXActorLifetime)
{
    bImpactFinished = true;
    if (GetNetMode() == NM_DedicatedServer)
    {
        return;
    }

    UpdateCommonIndicatorProgress(1.0f);
    BP_OnIndicatorProgress(1.0f);
    if (ImpactVFXActorClass)
    {
        FActorSpawnParameters SpawnParameters;
        SpawnParameters.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
        const FTransform ImpactTransform(GetActorRotation(), GetActorLocation(), FVector(Scale));
        if (AActor* ImpactActor = GetWorld()->SpawnActor<AActor>(ImpactVFXActorClass, ImpactTransform, SpawnParameters))
        {
            // A Blueprint-created root can keep its template scale during construction.
            ImpactActor->SetActorScale3D(FVector(Scale));
            ImpactActor->SetLifeSpan(FMath::Max(0.01f, ImpactVFXActorLifetime));
            HideIndicatorVisual();
            return;
        }
    }
    if (ImpactVFX)
    {
        HideIndicatorVisual();
        UNiagaraFunctionLibrary::SpawnSystemAtLocation(this, ImpactVFX, GetActorLocation(),
            GetActorRotation(), FVector(Scale));
    }
}

// --- 패턴 기반 장판 초기화 및 데미지 타격 구현 ---
void AASMonsterAttackIndicatorActor::InitializeRectangleIndicator(float InLength, float InWidth, float InDuration)
{
    if (!HasAuthority())
    {
       return;
    }

    InitializeIndicator(EASMonsterAttackIndicatorShape::Rectangle, 0.0f, InLength, InWidth, InDuration);
}

void AASMonsterAttackIndicatorActor::InitializeTelegraph(const FASMonsterAttackPattern& Pattern, AActor* MonsterOwner)
{
    if (!HasAuthority())
    {
       return;
    }

    EASMonsterAttackIndicatorShape IndicatorShape = EASMonsterAttackIndicatorShape::Rectangle;
    if (Pattern.ShapeType == ETelegraphShape::Radial)
    {
       IndicatorShape = EASMonsterAttackIndicatorShape::Circle;
    }
    else if (Pattern.ShapeType == ETelegraphShape::Sector)
    {
       IndicatorShape = EASMonsterAttackIndicatorShape::Sector;
    }

    float InLength = Pattern.BoxExtent.X * 2.0f;
    float InWidth = Pattern.BoxExtent.Y * 2.0f;
    const float InRadius = Pattern.ShapeType == ETelegraphShape::Sector ? Pattern.SectorRadius : Pattern.BoxExtent.X;

    InitializeIndicator(IndicatorShape, InRadius, InLength, InWidth, Pattern.TelegraphDuration,
       Pattern.SectorAngleDegrees);
}

void AASMonsterAttackIndicatorActor::ApplyDamageAndExecute(const FASMonsterAttackPattern& Pattern, AActor* MonsterOwner)
{
    if (!HasAuthority() || !MonsterOwner)
    {
       return;
    }

    UWorld* World = GetWorld();
    if (!World)
    {
       return;
    }

    FVector CenterLocation = GetActorLocation();
    FQuat Rotation = GetActorQuat();

    TArray<FOverlapResult> OverlapResults;
    FCollisionQueryParams QueryParams;
    QueryParams.AddIgnoredActor(this);
    QueryParams.AddIgnoredActor(MonsterOwner);

    bool bHit = false;
    if (Pattern.ShapeType == ETelegraphShape::Rectangle)
    {
       FCollisionShape CollisionBox = FCollisionShape::MakeBox(Pattern.BoxExtent);
       bHit = World->OverlapMultiByChannel(OverlapResults, CenterLocation, Rotation, ECC_Pawn, CollisionBox, QueryParams);
    }
    else if (Pattern.ShapeType == ETelegraphShape::Radial)
    {
       FCollisionShape CollisionSphere = FCollisionShape::MakeSphere(Pattern.BoxExtent.X);
       bHit = World->OverlapMultiByChannel(OverlapResults, CenterLocation, Rotation, ECC_Pawn, CollisionSphere, QueryParams);
    }
    else if (Pattern.ShapeType == ETelegraphShape::Sector)
    {
       FCollisionShape CollisionSphere = FCollisionShape::MakeSphere(FMath::Max(0.0f, Pattern.SectorRadius));
       bHit = World->OverlapMultiByChannel(OverlapResults, CenterLocation, Rotation, ECC_Pawn, CollisionSphere, QueryParams);
    }

    if (bHit)
    {
       for (const FOverlapResult& Result : OverlapResults)
       {
          AActor* HitActor = Result.GetActor();
          if (!IsValid(HitActor) || HitActor == MonsterOwner)
          {
             continue;
          }

          if (Pattern.ShapeType == ETelegraphShape::Sector)
          {
             const FVector DirectionToTarget = (HitActor->GetActorLocation() - CenterLocation).GetSafeNormal2D();
             const FVector ForwardDirection = MonsterOwner->GetActorForwardVector().GetSafeNormal2D();
             const float HalfAngleRadians = FMath::DegreesToRadians(FMath::Clamp(Pattern.SectorAngleDegrees, 1.0f, 360.0f) * 0.5f);
             if (FVector::DotProduct(ForwardDirection, DirectionToTarget) < FMath::Cos(HalfAngleRadians))
             {
                continue;
             }
          }

          if (IAbilitySystemInterface* ASCInterface = Cast<IAbilitySystemInterface>(HitActor))
          {
             if (ASCInterface->GetAbilitySystemComponent())
             {
                UGameplayStatics::ApplyDamage(HitActor, Pattern.BaseDamage, MonsterOwner->GetInstigatorController(), MonsterOwner, UDamageType::StaticClass());
             }
          }
       }
    }
}

float AASMonsterAttackIndicatorActor::GetProgress() const
{
    if (Duration <= 0.0f)
    {
       return 1.0f;
    }

    return FMath::Clamp((GetSynchronizedWorldTime() - StartServerTime) / Duration, 0.0f, 1.0f);
}

void AASMonsterAttackIndicatorActor::OnRep_IndicatorConfig()
{
    NotifyIndicatorInitialized();
}

void AASMonsterAttackIndicatorActor::NotifyIndicatorInitialized()
{
    if (!HasActorBegunPlay() || bImpactFinished || Duration <= 0.0f)
    {
       return;
    }

    bIndicatorInitialized = true;
    ConfigureCommonIndicatorVisual();
    BP_OnIndicatorInitialized();
    ApplyCommonIndicatorMaterialParameters();
    const float Progress = GetProgress();
    UpdateCommonIndicatorProgress(Progress);
    BP_OnIndicatorProgress(Progress);
    TryShowIndicatorVisual();
}

void AASMonsterAttackIndicatorActor::HideIndicatorVisual()
{
    IndicatorDecal->SetVisibility(false);
    TelegraphMesh->SetVisibility(false);
}

void AASMonsterAttackIndicatorActor::TryShowIndicatorVisual()
{
    if (bImpactFinished || !IsValid(IndicatorMID) || !IsValid(IndicatorDecal))
    {
        return;
    }

    if (TelegraphMesh->GetMaterial(0) == IndicatorMID)
    {
        if (!TelegraphMesh->GetVisibleFlag() && TelegraphMesh->IsTelegraphMaterialReady())
        {
            TelegraphMesh->SetVisibility(true);
        }
        return;
    }
    if (IndicatorDecal->GetVisibleFlag())
    {
        return;
    }

    const UWorld* World = GetWorld();
    const FSceneInterface* Scene = World ? World->Scene : nullptr;
    FMaterialResource* Resource = Scene ? IndicatorMID->GetMaterialResource(Scene->GetShaderPlatform()) : nullptr;
    // The renderer substitutes a rectangular fallback decal while the actual shader is unavailable.
    if (Resource && Resource->IsGameThreadShaderMapComplete())
    {
        IndicatorDecal->SetVisibility(true);
    }
#if WITH_EDITOR
    else if (Resource)
    {
        // Direct PIE sessions can spawn a telegraph without going through the loading flow.
        Resource->SubmitCompileJobs_GameThread(EShaderCompileJobPriority::Normal);
    }
#endif
}

UMaterialInterface* AASMonsterAttackIndicatorActor::GetShapeMaterial(EASMonsterAttackIndicatorShape InShape) const
{
    switch (InShape)
    {
    case EASMonsterAttackIndicatorShape::Circle: return CircleMaterial.Get();
    case EASMonsterAttackIndicatorShape::Rectangle: return RectangleMaterial.Get();
    case EASMonsterAttackIndicatorShape::Sector: return SectorMaterial.Get();
    case EASMonsterAttackIndicatorShape::Ring: return RingMaterial.Get();
    default: return nullptr;
    }
}

void AASMonsterAttackIndicatorActor::ConfigureCommonIndicatorVisual()
{
    if (GetNetMode() == NM_DedicatedServer || !IsValid(IndicatorDecal))
    {
        return;
    }

    HideIndicatorVisual();
    IndicatorMID = nullptr;

    UMaterialInterface* SelectedMaterial = GetShapeMaterial(Shape);
    if (!SelectedMaterial)
    {
        const UASMonsterAttackIndicatorSettings* Settings = GetDefault<UASMonsterAttackIndicatorSettings>();
        if (const UClass* DefaultClass = Settings->DefaultIndicatorClass.LoadSynchronous())
        {
            const AASMonsterAttackIndicatorActor* Defaults = DefaultClass->GetDefaultObject<AASMonsterAttackIndicatorActor>();
            SelectedMaterial = Defaults->GetShapeMaterial(Shape);
        }
    }
    FVector DecalSize(ProjectionDepth, 1.0f, 1.0f);

    switch (Shape)
    {
    case EASMonsterAttackIndicatorShape::Circle:
    case EASMonsterAttackIndicatorShape::Sector:
    case EASMonsterAttackIndicatorShape::Ring:
        DecalSize.Y = FMath::Max(Radius, 1.0f);
        DecalSize.Z = DecalSize.Y;
        break;

    case EASMonsterAttackIndicatorShape::Rectangle:
        DecalSize.Y = FMath::Max(Width * 0.5f, 1.0f);
        DecalSize.Z = FMath::Max(Length * 0.5f, 1.0f);
        break;

    default:
        break;
    }

    IndicatorDecal->DecalSize = DecalSize;
    FHitResult Ground;
    if (!SelectedMaterial || SelectedMaterial->GetMaterial()->MaterialDomain != MD_DeferredDecal
        || !FASMonsterIndicatorGroundProjection::PositionDecal(*this, *IndicatorDecal, GetActorLocation(), Ground,
            ProjectionDepth, GroundTraceStartHeight, GroundTraceDepth, GroundSurfaceAllowance))
    {
        return;
    }

    IndicatorMID = TelegraphMesh->SetTelegraphMaterial(SelectedMaterial);
    if (IndicatorMID)
    {
        TelegraphMesh->AlignToGround(*IndicatorDecal, Ground);
    }
    else
    {
        IndicatorMID = UMaterialInstanceDynamic::Create(SelectedMaterial, IndicatorDecal);
        if (!IndicatorMID)
        {
            return;
        }
        IndicatorDecal->SetDecalMaterial(IndicatorMID);
    }

    IndicatorMID->SetScalarParameterValue(TEXT("AngleDegrees"), AngleDegrees);
    IndicatorMID->SetScalarParameterValue(TEXT("AspectRatio"), Width > KINDA_SMALL_NUMBER ? Length / Width : 1.0f);
    IndicatorMID->SetScalarParameterValue(TEXT("InnerRadiusRatio"),
        Radius > KINDA_SMALL_NUMBER ? InnerRadius / Radius : 0.0f);
    if (ASFogMaterialBinding::SupportsFog(IndicatorMID))
    {
        // 공격 예고는 안개 속에서도 표시한다.
        ASFogMaterialBinding::Register(*this, *IndicatorMID, true);
    }
}

void AASMonsterAttackIndicatorActor::UpdateCommonIndicatorProgress(float Progress)
{
    if (IndicatorMID)
    {
        IndicatorMID->SetScalarParameterValue(TEXT("Progress"), FMath::Clamp(Progress, 0.0f, 1.0f));
    }
}

void AASMonsterAttackIndicatorActor::ApplyCommonIndicatorMaterialParameters()
{
    const float ReferenceExtent = GetMaterialReferenceExtent();
    if (ReferenceExtent <= KINDA_SMALL_NUMBER)
    {
        return;
    }

    const float NormalizedBorderWidth = WorldBorderWidth / ReferenceExtent;
    const float NormalizedEdgeSoftness = WorldEdgeSoftness / ReferenceExtent;

    if (!IndicatorMID)
    {
        return;
    }

    IndicatorMID->SetScalarParameterValue(TEXT("OutlineWidth"), NormalizedBorderWidth);
    IndicatorMID->SetScalarParameterValue(TEXT("EdgeSoftness"), NormalizedEdgeSoftness);

    // Legacy concentric materials also receive the common world-space thickness.
    IndicatorMID->SetScalarParameterValue(TEXT("InnerOutlineWidth"), NormalizedBorderWidth);
}

float AASMonsterAttackIndicatorActor::GetMaterialReferenceExtent() const
{
    switch (Shape)
    {
    case EASMonsterAttackIndicatorShape::Circle:
    case EASMonsterAttackIndicatorShape::Sector:
    case EASMonsterAttackIndicatorShape::Ring:
        // Circle/sector shaders map normalized radius 1.0 to Radius centimetres.
        return FMath::Max(Radius, 0.0f);

    case EASMonsterAttackIndicatorShape::Rectangle:
        // M_Telegraph_Charge uses Width as its SDF reference axis and compensates
        // the length axis with AspectRatio = Length / Width.
        return FMath::Max(Width, 0.0f);

    default:
        return 0.0f;
    }
}

float AASMonsterAttackIndicatorActor::GetSynchronizedWorldTime() const
{
    const UWorld* World = GetWorld();
    if (!World)
    {
       return 0.0f;
    }

    if (const AGameStateBase* GameState = World->GetGameState())
    {
       return GameState->GetServerWorldTimeSeconds();
    }

    return World->GetTimeSeconds();
}
