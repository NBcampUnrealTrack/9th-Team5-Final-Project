#include "Mass/Monster/Combat/ASMassMonsterProjectileMovement.h"

#include "CollisionQueryParams.h"
#include "Components/SphereComponent.h"
#include "Engine/World.h"
#include "GameFramework/Actor.h"
#include "HAL/IConsoleManager.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(ASMassMonsterProjectileMovement)

CSV_DEFINE_CATEGORY(MassMonsterProjectile, true);

namespace ASMassMonsterProjectileMovementCVars
{
	static int32 GroundFollow = 1;
	static FAutoConsoleVariableRef CVarGroundFollow(
		TEXT("as.Mass.VenomGroundFollow"),
		GroundFollow,
		TEXT("1: Mass ranged venom balls keep their launch height above the ground along their straight map line. 0: old straight flight."),
		ECVF_Default);

	static float WaterZ = -120.0f;
	static FAutoConsoleVariableRef CVarWaterZ(
		TEXT("as.Mass.VenomGroundFollow.WaterZ"),
		WaterZ,
		TEXT("Venom balls never follow the ground below this height (water surface, cm)."),
		ECVF_Default);

	static float SampleStep = 50.0f;
	static FAutoConsoleVariableRef CVarSampleStep(
		TEXT("as.Mass.VenomGroundFollow.SampleStep"),
		SampleStep,
		TEXT("Horizontal travel of one venom ball between two ground traces (cm)."),
		ECVF_Default);
}

UASMassMonsterProjectileMovement::UASMassMonsterProjectileMovement()
{
}

void UASMassMonsterProjectileMovement::RequestGroundFollow()
{
	bGroundFollowRequested = true;
	bGroundFollowActive = false;
}

void UASMassMonsterProjectileMovement::TickComponent(
	const float DeltaTime, const ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction)
{
	CSV_SCOPED_TIMING_STAT(MassMonsterProjectile, MovementTick);
	CSV_CUSTOM_STAT(MassMonsterProjectile, TickingBalls, 1, ECsvCustomStatOp::Accumulate);

	const AActor* Owner = GetOwner();
	if (ASMassMonsterProjectileMovementCVars::GroundFollow != 0
		&& DeltaTime > UE_SMALL_NUMBER
		&& Owner && Owner->HasAuthority()
		&& IsValid(UpdatedComponent)
		&& !HasStoppedSimulation())
	{
		if (bGroundFollowRequested)
		{
			bGroundFollowRequested = false;
			bGroundFollowActive = BeginGroundFollow(UpdatedComponent->GetComponentLocation(), Velocity);
		}
		if (bGroundFollowActive)
		{
			CSV_SCOPED_TIMING_STAT(MassMonsterProjectile, GroundFollow);
			UpdateGroundFollow(DeltaTime);
		}
	}

	Super::TickComponent(DeltaTime, TickType, ThisTickFunction);
}

bool UASMassMonsterProjectileMovement::WillFollowGround() const
{
	return bGroundFollowRequested && ASMassMonsterProjectileMovementCVars::GroundFollow != 0;
}

bool UASMassMonsterProjectileMovement::BeginPredictedGroundFollow(const FVector& Origin, const FVector& LaunchVelocity)
{
	bGroundFollowRequested = false;
	bGroundFollowActive = false;
	if (!IsValid(UpdatedComponent) || !BeginGroundFollow(Origin, LaunchVelocity))
	{
		return false;
	}
	PredictedOrigin2D = FVector2D(Origin);
	PredictedZ = static_cast<float>(Origin.Z);
	PredictedAge = 0.0;
	return true;
}

FVector UASMassMonsterProjectileMovement::PredictGroundFollowLocation(const double Age)
{
	CSV_SCOPED_TIMING_STAT(MassMonsterProjectile, PredictGroundFollow);

	// 서버와 같은 식: 수평은 발사 속력 그대로 직선, 높이는 앞쪽 바닥 + 발사 때의 땅 위 높이를 경사 제한 안에서 따라간다.
	const double ClampedAge = FMath::Max(Age, PredictedAge);
	const FVector2D Horizontal = PredictedOrigin2D + Direction2D * (HorizontalSpeed * ClampedAge);
	// 늦게 받은 공이나 프레임이 멈춘 뒤에는 한 번에 여러 걸음을 따라잡는다(비행 전체가 수십 걸음).
	const float Floor = AdvanceSamplesTo(Horizontal, 256);
	const float MaxStep = HorizontalSpeed * TanMaxSlope * static_cast<float>(ClampedAge - PredictedAge);
	PredictedZ = FMath::Clamp(Floor + HoverHeight, PredictedZ - MaxStep, PredictedZ + MaxStep);
	PredictedAge = ClampedAge;
	return FVector(Horizontal.X, Horizontal.Y, PredictedZ);
}

float UASMassMonsterProjectileMovement::AdvanceSamplesTo(const FVector2D& Horizontal, const int32 MaxSteps)
{
	// 이번에 갈 수평 위치까지 측정 지점을 앞으로 옮긴다(한 걸음에 땅 높이 한 번).
	const float MaxRise = StepLength * TanMaxSlope;
	float Along = static_cast<float>(FVector2D::DotProduct(Horizontal - SampleOrigin, Direction2D));
	for (int32 Guard = 0; Along > StepLength && Guard < MaxSteps; ++Guard)
	{
		SampleOrigin += Direction2D * StepLength;
		GroundAtOrigin = GroundAhead;
		float Ahead = 0.0f;
		GroundAhead = SampleGround(SampleOrigin + Direction2D * StepLength, GroundAtOrigin, MaxRise, Ahead)
			? Ahead : GroundAtOrigin;
		Along -= StepLength;
	}

	const float Alpha = FMath::Clamp(Along / StepLength, 0.0f, 1.0f);
	return FMath::Max(FMath::Lerp(GroundAtOrigin, GroundAhead, Alpha), ASMassMonsterProjectileMovementCVars::WaterZ);
}

bool UASMassMonsterProjectileMovement::BeginGroundFollow(const FVector& Location, const FVector& LaunchVelocity)
{
	const FVector2D Horizontal(LaunchVelocity.X, LaunchVelocity.Y);
	if (Horizontal.IsNearlyZero())
	{
		return false;
	}

	// 지도 위 방향만 남기고, 발사 속력은 그대로 수평 속력으로 쓴다.
	HorizontalSpeed = static_cast<float>(LaunchVelocity.Size());
	Direction2D = Horizontal.GetSafeNormal();
	StepLength = FMath::Clamp(ASMassMonsterProjectileMovementCVars::SampleStep, 10.0f, 500.0f);
	TanMaxSlope = FMath::Tan(FMath::DegreesToRadians(FMath::Clamp(MaxSlopeDegrees, 5.0f, 80.0f)));

	// 발사 지점: 공보다 높은 곳은 보지 않는다. 발밑 땅을 못 찾으면(공이 무언가 속에서 시작 등) 예전처럼 직선으로 난다.
	float LaunchGround = 0.0f;
	const float WaterZ = ASMassMonsterProjectileMovementCVars::WaterZ;
	if (!SampleGround(FVector2D(Location), static_cast<float>(Location.Z), 0.0f, LaunchGround))
	{
		return false;
	}

	float MinHover = MinHoverHeight;
	if (const USphereComponent* Sphere = Cast<USphereComponent>(UpdatedComponent))
	{
		MinHover = FMath::Max(MinHover, Sphere->GetScaledSphereRadius() + 15.0f);
	}
	const float LaunchFloor = FMath::Max(LaunchGround, WaterZ);
	HoverHeight = FMath::Clamp(static_cast<float>(Location.Z) - LaunchFloor, MinHover, FMath::Max(MinHover, MaxHoverHeight));

	SampleOrigin = FVector2D(Location);
	GroundAtOrigin = LaunchGround;
	float Ahead = 0.0f;
	GroundAhead = SampleGround(SampleOrigin + Direction2D * StepLength, GroundAtOrigin, StepLength * TanMaxSlope, Ahead)
		? Ahead : GroundAtOrigin;

	// 힘이 없는 직선 비행이라 속력 상한이 필요 없다. 오르막에서 수평 속력이 줄지 않게 끈다.
	MaxSpeed = 0.0f;
	return true;
}

void UASMassMonsterProjectileMovement::UpdateGroundFollow(const float DeltaTime)
{
	const FVector Location = UpdatedComponent->GetComponentLocation();
	const FVector2D Next = FVector2D(Location) + Direction2D * (HorizontalSpeed * DeltaTime);
	const float Floor = AdvanceSamplesTo(Next, 16);
	const float MaxVerticalSpeed = HorizontalSpeed * TanMaxSlope;
	const float VerticalSpeed = FMath::Clamp(
		(Floor + HoverHeight - static_cast<float>(Location.Z)) / DeltaTime, -MaxVerticalSpeed, MaxVerticalSpeed);
	Velocity = FVector(Direction2D.X * HorizontalSpeed, Direction2D.Y * HorizontalSpeed, VerticalSpeed);
}

bool UASMassMonsterProjectileMovement::SampleGround(
	const FVector2D& Point, const float ReferenceZ, const float MaxRise, float& OutZ) const
{
	UWorld* World = GetWorld();
	if (!World)
	{
		return false;
	}

	CSV_CUSTOM_STAT(MassMonsterProjectile, GroundTraces, 1, ECsvCustomStatOp::Accumulate);

	// 시작점을 "오를 수 있는 높이 + 25 cm"에 둔다. 그보다 높은 면(벽, 지붕, 다리 상판 아래를 지날 때의 상판)은 보지 않는다.
	const FVector Start(Point.X, Point.Y, ReferenceZ + MaxRise + 25.0f);
	const FVector End(Point.X, Point.Y, ReferenceZ - GroundTraceDepth);
	static const FName TraceTag(TEXT("MassVenomGround"));
	const FCollisionQueryParams Params(TraceTag, false, GetOwner());
	FHitResult Hit;
	if (!World->LineTraceSingleByObjectType(Hit, Start, End, FCollisionObjectQueryParams(ECC_WorldStatic), Params)
		|| Hit.bStartPenetrating)
	{
		return false;
	}

	const float HitZ = static_cast<float>(Hit.ImpactPoint.Z);
	if (HitZ - ReferenceZ > MaxRise)
	{
		return false;
	}
	OutZ = HitZ;
	return true;
}
