#include "Characters/Enemy/ASMonsterAttackIndicatorActor.h"

#include "Components/SceneComponent.h"
#include "Components/DecalComponent.h"
#include "UObject/ConstructorHelpers.h"
#include "Materials/MaterialInterface.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "GameFramework/GameStateBase.h"
#include "Net/UnrealNetwork.h"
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
    SetActorEnableCollision(false);

    static ConstructorHelpers::FObjectFinder<UMaterialInterface> CircleMaterialFinder(
        TEXT("/Game/ApocalypseSurvival/Characters/Enemy/Indicators/Materials/MI_Telegraph_Radial.MI_Telegraph_Radial"));
    static ConstructorHelpers::FObjectFinder<UMaterialInterface> RectangleMaterialFinder(
        TEXT("/Game/ApocalypseSurvival/Characters/Enemy/Indicators/Materials/MI_Telegraph_Charge.MI_Telegraph_Charge"));
    static ConstructorHelpers::FObjectFinder<UMaterialInterface> SectorMaterialFinder(
        TEXT("/Game/ApocalypseSurvival/Characters/Enemy/Indicators/Materials/M_Telegraph_Sector.M_Telegraph_Sector"));
    static ConstructorHelpers::FObjectFinder<UMaterialInterface> RingMaterialFinder(
        TEXT("/Game/ApocalypseSurvival/Characters/Enemy/Indicators/Materials/M_Telegraph_Ring.M_Telegraph_Ring"));

    CircleMaterial = CircleMaterialFinder.Object;
    RectangleMaterial = RectangleMaterialFinder.Object;
    SectorMaterial = SectorMaterialFinder.Object;
    RingMaterial = RingMaterialFinder.Object;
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

    if (bIndicatorInitialized)
    {
       const float Progress = GetProgress();
       UpdateCommonIndicatorProgress(Progress);
       BP_OnIndicatorProgress(Progress);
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
}

// --- 패턴 기반 장판 초기화 및 데미지 타격 구현 ---
void AASMonsterAttackIndicatorActor::InitializeRectangleIndicator(float InLength, float InWidth, float InDuration)
{
    if (!HasAuthority())
    {
       return;
    }

    InitializeIndicator(EASMonsterAttackIndicatorShape::Rectangle, 0.0f, InLength, InWidth, InDuration);
    // 서버는 OnRep이 호출되지 않으므로 BeginPlay 이후 초기화한 경우 직접 시각 초기화를 알린다.
    NotifyIndicatorInitialized();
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
    if (Duration <= 0.0f)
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
}

void AASMonsterAttackIndicatorActor::ConfigureCommonIndicatorVisual()
{
    if (!IsValid(IndicatorDecal))
    {
        return;
    }

    UMaterialInterface* SelectedMaterial = nullptr;
    FVector DecalSize(ProjectionDepth, 1.0f, 1.0f);

    switch (Shape)
    {
    case EASMonsterAttackIndicatorShape::Circle:
        SelectedMaterial = CircleMaterial;
        DecalSize.Y = FMath::Max(Radius, 1.0f);
        DecalSize.Z = FMath::Max(Radius, 1.0f);
        break;

    case EASMonsterAttackIndicatorShape::Rectangle:
        SelectedMaterial = RectangleMaterial;
        DecalSize.Y = FMath::Max(Width * 0.5f, 1.0f);
        DecalSize.Z = FMath::Max(Length * 0.5f, 1.0f);
        break;

    case EASMonsterAttackIndicatorShape::Sector:
        SelectedMaterial = SectorMaterial;
        DecalSize.Y = FMath::Max(Radius, 1.0f);
        DecalSize.Z = FMath::Max(Radius, 1.0f);
        break;

    case EASMonsterAttackIndicatorShape::Ring:
        SelectedMaterial = RingMaterial;
        DecalSize.Y = FMath::Max(Radius, 1.0f);
        DecalSize.Z = FMath::Max(Radius, 1.0f);
        break;

    default:
        break;
    }

    IndicatorDecal->DecalSize = DecalSize;
    const bool bGrounded = PositionIndicatorOnGround();
    IndicatorDecal->SetVisibility(SelectedMaterial != nullptr && bGrounded);

    if (!SelectedMaterial || !bGrounded)
    {
        IndicatorMID = nullptr;
        return;
    }

    IndicatorDecal->SetDecalMaterial(SelectedMaterial);
    IndicatorMID = IndicatorDecal->CreateDynamicMaterialInstance();
    if (!IndicatorMID)
    {
        return;
    }

    IndicatorMID->SetScalarParameterValue(TEXT("AngleDegrees"), AngleDegrees);
    IndicatorMID->SetScalarParameterValue(TEXT("AspectRatio"), Width > KINDA_SMALL_NUMBER ? Length / Width : 1.0f);
    IndicatorMID->SetScalarParameterValue(TEXT("InnerRadiusRatio"),
        Radius > KINDA_SMALL_NUMBER ? InnerRadius / Radius : 0.0f);
}

bool AASMonsterAttackIndicatorActor::PositionIndicatorOnGround()
{
    UWorld* World = GetWorld();
    if (!World || !IsValid(IndicatorDecal))
    {
        return false;
    }

    const FVector ActorLocation = GetActorLocation();
    const FVector TraceStart = ActorLocation + FVector::UpVector * GroundTraceStartHeight;
    const FVector TraceEnd = ActorLocation - FVector::UpVector * GroundTraceDepth;

    FHitResult GroundHit;
    FCollisionQueryParams QueryParams(SCENE_QUERY_STAT(MonsterIndicatorGround), false, this);
    if (const AActor* IndicatorOwner = GetOwner())
    {
        QueryParams.AddIgnoredActor(IndicatorOwner);
    }

    FCollisionObjectQueryParams ObjectQueryParams;
    ObjectQueryParams.AddObjectTypesToQuery(ECC_WorldStatic);
    ObjectQueryParams.AddObjectTypesToQuery(ECC_WorldDynamic);
    if (!World->LineTraceSingleByObjectType(GroundHit, TraceStart, TraceEnd, ObjectQueryParams, QueryParams))
    {
        return false;
    }

    // DecalSize.X is the half depth of the projection box. The projector must stay
    // just above the receiving surface and face down; placing it below the floor
    // makes the one-way decal projection miss the floor entirely. A shallow box
    // prevents it from reaching character meshes above the surface.
    const float SurfaceAllowance = FMath::Clamp(GroundSurfaceAllowance, 0.0f, ProjectionDepth);
    const FVector ProjectionCenter = GroundHit.ImpactPoint + FVector::UpVector * SurfaceAllowance;
    IndicatorDecal->SetWorldLocation(ProjectionCenter);
    return true;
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
