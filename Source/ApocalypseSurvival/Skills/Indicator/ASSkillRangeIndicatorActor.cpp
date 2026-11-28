#include "Skills/Indicator/ASSkillRangeIndicatorActor.h"

#include "Components/PostProcessComponent.h"
#include "Components/SceneComponent.h"
#include "Core/Combat/ASCombatTargetSubsystem.h"
#include "Characters/Enemy/ASMonsterIndicatorGroundProjection.h"
#include "Core/Framework/ASPlayerController.h"
#include "Engine/World.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/PlayerController.h"
#include "Materials/MaterialInstanceDynamic.h"

namespace ASSkillRangeIndicatorPrivate
{
	//M_PP_SkillIndicator 파라미터 이름
	const FName ShapeParam(TEXT("Shape"));
	const FName RadiusParam(TEXT("Radius"));
	const FName AngleParam(TEXT("Angle"));
	const FName LengthParam(TEXT("Length"));
	const FName HalfWidthParam(TEXT("HalfWidth"));
	const FName RingRadiusParam(TEXT("RingRadius"));
	const FName CenterParam(TEXT("Center"));
	const FName OriginParam(TEXT("Origin"));
	const FName ForwardParam(TEXT("Forward"));

	//머티리얼의 Shape 값 (0: 원, 1: 부채꼴, 2: 직선)
	float ToShapeValue(EASSkillIndicatorShape Shape)
	{
		switch (Shape)
		{
		case EASSkillIndicatorShape::Cone: return 1.0f;
		case EASSkillIndicatorShape::Line: return 2.0f;
		default: return 0.0f;
		}
	}

	//좌표·방향을 벡터 파라미터로 넘길 때 사용
	FLinearColor ToParam(const FVector& Vector)
	{
		return FLinearColor(static_cast<float>(Vector.X), static_cast<float>(Vector.Y), static_cast<float>(Vector.Z), 0.0f);
	}
}

AASSkillRangeIndicatorActor::AASSkillRangeIndicatorActor()
{
	PrimaryActorTick.bCanEverTick = true;
	//시전자 이동이 끝난 뒤 따라가도록
	PrimaryActorTick.TickGroup = TG_PostUpdateWork;

	bReplicates = false;
	SetCanBeDamaged(false);

	SceneRoot = CreateDefaultSubobject<USceneComponent>(TEXT("SceneRoot"));
	RootComponent = SceneRoot;

	//이 액터는 본인 화면에서만 생성되므로 범위 제한 없이 화면 전체에 적용
	PostProcess = CreateDefaultSubobject<UPostProcessComponent>(TEXT("PostProcess"));
	PostProcess->SetupAttachment(SceneRoot);
	PostProcess->bUnbound = true;
}

void AASSkillRangeIndicatorActor::InitIndicator(APawn* InCaster, const FASSkillIndicatorSettings& InSettings)
{
	Caster = InCaster;
	Settings = InSettings;

	if (IndicatorMaterial)
	{
		IndicatorMID = UMaterialInstanceDynamic::Create(IndicatorMaterial, this);
		PostProcess->Settings.AddBlendable(IndicatorMID, 1.0f);
		ApplyShapeParameters();
	}
	else
	{
		UE_LOG(LogTemp, Warning, TEXT("[SkillIndicator] %s에 IndicatorMaterial이 지정되지 않아 범위를 표시하지 않습니다."), *GetClass()->GetName());
	}

	UpdateIndicator();
	BP_OnIndicatorInitialized();
}

void AASSkillRangeIndicatorActor::ApplyShapeParameters()
{
	using namespace ASSkillRangeIndicatorPrivate;

	if (!IndicatorMID)
	{
		return;
	}

	//크기 보정은 데칼 시절과 같은 규칙 (DisplayScale)
	float Radius = Settings.Radius * CircleRadiusDisplayScale;
	float RingRadius = FMath::Max(0.0f, Settings.RangeRingRadius);

	if (Settings.Shape == EASSkillIndicatorShape::Cone)
	{
		Radius = Settings.Radius * ConeRadiusDisplayScale;
		RingRadius *= ConeRadiusDisplayScale;
	}
	else if (Settings.Shape == EASSkillIndicatorShape::Line)
	{
		RingRadius *= LineRadiusDisplayScale;
	}

	IndicatorMID->SetScalarParameterValue(ShapeParam, ToShapeValue(Settings.Shape));
	IndicatorMID->SetScalarParameterValue(RadiusParam, Radius);
	IndicatorMID->SetScalarParameterValue(AngleParam, Settings.Angle * ConeAngleDisplayScale);
	IndicatorMID->SetScalarParameterValue(LengthParam, Settings.Length * LineRadiusDisplayScale);
	IndicatorMID->SetScalarParameterValue(HalfWidthParam, Settings.Width * 0.5f * LineWidthDisplayScale);
	//0이면 머티리얼에서 사거리 원을 그리지 않음
	IndicatorMID->SetScalarParameterValue(RingRadiusParam, RingRadius);
}

void AASSkillRangeIndicatorActor::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);

	UpdateIndicator();
}

void AASSkillRangeIndicatorActor::UpdateIndicator()
{
	APawn* CasterPawn = Caster.Get();
	if (!IsValid(CasterPawn))
	{
		Destroy();
		return;
	}

	const FVector Origin = CasterPawn->GetActorLocation();
	SetActorLocation(Origin);

	const FVector GroundOrigin = ResolveTargetLocation(CasterPawn, Origin, 0.0f);

	FVector CursorLocation;
	if (GetCursorWorldLocation(CasterPawn, CursorLocation))
	{
		LastCursorLocation = CursorLocation;
		bHasCursorLocation = true;
	}

	const FVector Desired = bHasCursorLocation
		? LastCursorLocation
		: Origin + CasterPawn->GetActorForwardVector() * FMath::Max(Settings.MaxCastRange, 100.0f);

	const FVector ToDesired = (Desired - Origin).GetSafeNormal2D();
	if (!ToDesired.IsNearlyZero())
	{
		AimDirection = ToDesired;
	}

	switch (Settings.TargetingType)
	{
	case EASSkillTargetingType::Location:
	{
		//커서 근처 Actor 적에게 달라붙기 (스킬의 조준 계산과 같은 규칙)
		AActor* NewSnapTarget = nullptr;
		if (Settings.bSnapToActorTarget && bHasCursorLocation)
		{
			NewSnapTarget = FindSnapActor(CasterPawn, Desired, Settings.SnapRadius,
				Settings.MaxCastRange, Settings.bClampToRange, Settings.bSnapCanHitPlayers);
		}

		if (NewSnapTarget != SnapTarget.Get())
		{
			SnapTarget = NewSnapTarget;
			BP_OnSnapTargetChanged(NewSnapTarget);
		}

		const FVector AreaDesired = NewSnapTarget ? NewSnapTarget->GetActorLocation() : Desired;

		//걸어가서 시전 모드면 사거리 제한 없이 커서 위치 그대로 (바닥 높이만 맞춤)
		TargetLocation = ResolveTargetLocation(CasterPawn, AreaDesired, Settings.bClampToRange ? Settings.MaxCastRange : 0.0f);
		break;
	}
	case EASSkillTargetingType::Self:
		TargetLocation = GroundOrigin;
		break;
	default:
		TargetLocation = GroundOrigin + AimDirection * Settings.ForwardOffset;
		break;
	}

	FVector AreaLocation = TargetLocation;
	if (Settings.TargetingType == EASSkillTargetingType::Direction && Settings.Shape == EASSkillIndicatorShape::Line)
	{
		//직선은 중앙을 넘김 (시전자에서 조준 방향으로 뻗음)
		AreaLocation = GroundOrigin + AimDirection * (Settings.Length * 0.5f * LineRadiusDisplayScale);
	}

	if (IndicatorMID)
	{
		using namespace ASSkillRangeIndicatorPrivate;

		//Center = 실제 범위 중심, Origin = 사거리 원 중심, Forward = 조준 방향
		IndicatorMID->SetVectorParameterValue(CenterParam, ToParam(AreaLocation));
		IndicatorMID->SetVectorParameterValue(OriginParam, ToParam(GroundOrigin));
		IndicatorMID->SetVectorParameterValue(ForwardParam, ToParam(AimDirection));
	}
}

bool AASSkillRangeIndicatorActor::GetCursorWorldLocation(const APawn* InCaster, FVector& OutLocation)
{
	const APlayerController* PlayerController = InCaster ? Cast<APlayerController>(InCaster->GetController()) : nullptr;
	if (!PlayerController || !PlayerController->IsLocalController())
	{
		return false;
	}

	//팀 컨트롤러의 커서 트레이스(클릭 이동과 같은 채널)를 우선 사용
	if (const AASPlayerController* ASPlayerController = Cast<AASPlayerController>(PlayerController))
	{
		return ASPlayerController->GetCursorWorldLocation(OutLocation);
	}

	FHitResult Hit;
	if (PlayerController->GetHitResultUnderCursor(ECC_Visibility, true, Hit))
	{
		OutLocation = Hit.Location;
		return true;
	}

	return false;
}

FVector AASSkillRangeIndicatorActor::ResolveTargetLocation(const AActor* InCaster, const FVector& DesiredLocation, float MaxCastRange)
{
	if (!InCaster)
	{
		return DesiredLocation;
	}

	const FVector Origin = InCaster->GetActorLocation();

	FVector Offset = DesiredLocation - Origin;
	Offset.Z = 0.0f;
	if (MaxCastRange > 0.0f)
	{
		Offset = Offset.GetClampedToMaxSize2D(MaxCastRange);
	}

	FVector Result = Origin + Offset;

	//바닥 높이에 맞춤 (몬스터·캐릭터에 걸리지 않게 지형만 검사)
	if (const UWorld* World = InCaster->GetWorld())
	{
		//1) 걷는 바닥으로 표시된 면(랜드스케이프, WalkableGround 프리셋) 우선: 지붕·소품·땅에 묻힌 충돌체를 건너뜀
		//   겹친 바닥(다리 위·아래 등)은 원하는 위치(커서가 닿은 땅) 높이 바로 아래 면을 고름
		constexpr float IndicatorMarkedGroundSlack = 50.0f;
		const FVector GroundSample(Result.X, Result.Y, DesiredLocation.Z + IndicatorMarkedGroundSlack);
		FHitResult MarkedGround;
		FHitResult Hit;
		FCollisionQueryParams Params(SCENE_QUERY_STAT(ASSkillIndicatorGround), false, InCaster);
		const FVector Start = Result + FVector(0.0f, 0.0f, 500.0f);
		const FVector End = Result - FVector(0.0f, 0.0f, 1000.0f);

		if (FASMonsterIndicatorGroundProjection::FindTelegraphGround(*InCaster, GroundSample, MarkedGround,
			500.0f, 1000.0f + IndicatorMarkedGroundSlack))
		{
			Result.Z = MarkedGround.ImpactPoint.Z;
		}
		//2) 표시된 바닥이 없는 맵·위치는 기존처럼 처음 닿은 WorldStatic
		else if (World->LineTraceSingleByObjectType(Hit, Start, End, FCollisionObjectQueryParams(ECC_WorldStatic), Params))
		{
			Result.Z = Hit.ImpactPoint.Z;
		}
		else
		{
			//바닥(WorldStatic)을 못 찾으면 캐릭터 발밑 높이로 (캡슐 중심 = 허리 높이에 생기지 않게)
			Result.Z = Origin.Z - InCaster->GetSimpleCollisionHalfHeight();
		}
	}

	return Result;
}

AActor* AASSkillRangeIndicatorActor::FindSnapActor(const AActor* InCaster, const FVector& CursorLocation, float SnapRadius,
	float MaxCastRange, bool bRequireInRange, bool bCanHitPlayers)
{
	const UWorld* World = InCaster ? InCaster->GetWorld() : nullptr;
	const UASCombatTargetSubsystem* CombatTargets = World ? World->GetSubsystem<UASCombatTargetSubsystem>() : nullptr;
	if (!CombatTargets || SnapRadius <= 0.0f)
	{
		return nullptr;
	}

	//커서에 가장 가까운 Actor 적 (Mass 제외)
	FASCombatTargetQuery Query;
	Query.SearchOrigin = CursorLocation;
	Query.SearchRadius = SnapRadius;
	Query.PriorityLocation = CursorLocation;
	Query.SortPolicy = EASCombatTargetSortPolicy::NearestToPriorityLocation;
	Query.Domain = EASCombatTargetDomain::ActorOnly;
	Query.Instigator = InCaster;
	Query.bCanHitPlayers = bCanHitPlayers;

	FASCombatTargetRef Target;
	if (!CombatTargets->FindBestTarget(Query, Target))
	{
		return nullptr;
	}

	AActor* TargetActor = Target.GetActor();
	if (!TargetActor)
	{
		return nullptr;
	}

	//사거리 밖이면 달라붙지 않음 (걸어가서 시전 모드는 제외)
	if (bRequireInRange
		&& FVector::DistSquared2D(InCaster->GetActorLocation(), TargetActor->GetActorLocation()) > FMath::Square(MaxCastRange))
	{
		return nullptr;
	}

	return TargetActor;
}
