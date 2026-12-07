#pragma once

#include "CoreMinimal.h"
#include "CollisionQueryParams.h"

class AActor;
class UPrimitiveComponent;
class UWorld;

/** Identifies a verified surface for presentation, including an instance of a shared collision component. */
struct FASPoisonBeamSurface
{
	TWeakObjectPtr<UPrimitiveComponent> Component;
	int32 Item = INDEX_NONE;

	bool IsValid() const { return Component.IsValid(); }
	bool operator==(const FASPoisonBeamSurface&) const = default;
};

struct FASPoisonBeamPierce
{
	FIntPoint Cell = FIntPoint::ZeroValue;
	FVector EntryPoint = FVector::ZeroVector;
	FVector EntryNormal = FVector::ZeroVector;
	FVector ExitPoint = FVector::ZeroVector;
	FVector ExitNormal = FVector::ZeroVector;
	FASPoisonBeamSurface EntrySurface;
	FASPoisonBeamSurface ExitSurface;
};

struct FASPoisonBeamTraceParams
{
	FASPoisonBeamTraceParams();

	const UWorld* World = nullptr;
	const AActor* IgnoreActor = nullptr;
	FVector Start = FVector::ZeroVector;
	FVector Direction = FVector::ZeroVector;
	float MaxLength;
	float Width;
	float CellSize;
	float ExitProbeLength;
	float WalkableFloorZ;
	int32 MaxPierces;
	const TSet<FIntPoint>* PiercedCells = nullptr;
	FCollisionObjectQueryParams ObjectTypes;
};

struct FASPoisonBeamTraceResult
{
	float Length = 0.0f;
	bool bBlocked = false;
	FVector ImpactPoint = FVector::ZeroVector;
	FVector ImpactNormal = FVector::ZeroVector;
	FIntPoint ImpactCell = FIntPoint::ZeroValue;
	FASPoisonBeamSurface ImpactSurface;
	TArray<FASPoisonBeamPierce, TInlineAllocator<3>> Pierces;
};

/** Cell 하나의 관통 상태. 서로 다른 레이저 통과 횟수를 센다. */
struct FASPoisonCellCorrosion
{
	int32 Passes = 0;
	TMap<int32, double> LastTouchByBeam;
};

struct FASPoisonOrbBeamGeometry
{
	FVector OrbLocation;
	FVector BeamDirection;
	FVector TetherStart;
	FVector RadialDirection;
};

namespace FASBossSpiderPoisonBeamTrace
{
	FIntPoint CellOf(const FVector& Position, float CellSize);
	float FiringRange(float MaxLength, double FireElapsedTime, float ExtendTime);
	void TraceBeam(const FASPoisonBeamTraceParams& In, FASPoisonBeamTraceResult& Out);
	/**
	 * 레이저 BeamIndex가 Now에 Cell을 맞혔음을 기록한다. 같은 레이저의 마지막 접촉에서 RearmTime이 지났으면 새 통과로 센다.
	 * 이번 접촉으로 통과 횟수가 처음 PiercePassCount에 도달하면 true.
	 */
	bool RegisterCorrosionTouch(FASPoisonCellCorrosion& Cell, int32 BeamIndex, double Now, float RearmTime,
		int32 PiercePassCount);

	float InitialAngleDegrees(const FVector& Center, const FVector& Target, int32 OrbCount);
	float FireAngularVelocityDegrees(float FireElapsedTime, float SpinSign, float WindupYawRate,
		float FireYawRate, float YawRampTime, float ReverseAtFireTime, float ReverseBlendTime);
	FASPoisonOrbBeamGeometry OrbGeometry(const FVector& Center, float BeamZ, float CapsuleRadius,
		float OrbitRadius, float PinwheelAngleDegrees, int32 OrbCount, float AngleDegrees, int32 OrbIndex);
}
