#include "GAS/GameplayCues/ASHumanoidBossGroundImpactCue.h"

#include "Engine/World.h"
#include "NiagaraComponent.h"
#include "NiagaraFunctionLibrary.h"
#include "NiagaraSystem.h"
#include "Kismet/GameplayStatics.h"
#include "Particles/ParticleSystem.h"
#include "Particles/ParticleSystemComponent.h"

bool UASHumanoidBossGroundImpactCue::OnExecute_Implementation(AActor* MyTarget, const FGameplayCueParameters& Parameters) const
{
	UWorld* World = GetWorld();
	if (!World || (!ImpactSystem && !CascadeSystem)) return false;
	const float Radius = Parameters.RawMagnitude > 0.0f ? Parameters.RawMagnitude : ReferenceRadius;
	FVector Base = Parameters.Location;
	if (bSnapToGround)
	{
		FHitResult Hit;
		FCollisionQueryParams Query(SCENE_QUERY_STAT(HumanoidBossGroundImpact), false, MyTarget);
		if (World->LineTraceSingleByChannel(Hit, Base + FVector(0.0f, 0.0f, GroundTraceUp), Base - FVector(0.0f, 0.0f, GroundTraceDown), ECC_Visibility, Query))
		{
			Base.Z = Hit.ImpactPoint.Z;
		}
	}
	const FVector Center = Base + FVector(0.0f, 0.0f, ZOffset);
	if (SpawnCount <= 1)
	{
		const float Scale = FMath::Clamp(Radius / ReferenceRadius, MinScale, MaxScale);
		FRandomStream Single(GetTypeHash(Center.GridSnap(1.0f)));
		FRotator Rotation = FRotator::ZeroRotator;
		if (bOrientToDirection && !Parameters.Normal.IsNearlyZero()) Rotation.Yaw = Parameters.Normal.Rotation().Yaw + DirectionYawOffset;
		const float TimeDilation = (PathDuration > 0.0f && Parameters.NormalizedMagnitude > 0.0f) ? PathDuration / Parameters.NormalizedMagnitude : 1.0f;
		SpawnCopy(World, Center, Rotation, Scale, Single, TimeDilation);
		return true;
	}
	// Cosmetic only: each machine places its own copies, seeded by the location so they look alike.
	// Copies sit on a sunflower spiral so the whole area gets the same density, with a small random jitter.
	FRandomStream Random(GetTypeHash(Center.GridSnap(1.0f)));
	const float GoldenAngle = 2.39996323f;
	const float StartAngle = Random.FRandRange(0.0f, UE_TWO_PI);
	const float Area = Radius * SpreadRadiusFraction;
	const float Jitter = Area / FMath::Sqrt(static_cast<float>(SpawnCount)) * SpreadJitter;
	for (int32 Index = 0; Index < SpawnCount; ++Index)
	{
		const float Distance = FMath::Sqrt((Index + 0.5f) / SpawnCount) * Area;
		const float Angle = StartAngle + Index * GoldenAngle;
		const FVector Offset = FVector(FMath::Cos(Angle), FMath::Sin(Angle), 0.0f) * Distance
			+ FVector(Random.FRandRange(-Jitter, Jitter), Random.FRandRange(-Jitter, Jitter), 0.0f);
		SpawnCopy(World, Center + Offset, FRotator(0.0f, Random.FRandRange(0.0f, 360.0f), 0.0f), SpreadInstanceScale, Random);
	}
	return true;
}

void UASHumanoidBossGroundImpactCue::SpawnCopy(UWorld* World, const FVector& Location, const FRotator& Rotation, float Scale, FRandomStream& Random, float TimeDilation) const
{
	if (CascadeSystem)
	{
		UParticleSystemComponent* Particles = UGameplayStatics::SpawnEmitterAtLocation(World, CascadeSystem, Location, Rotation, FVector(Scale), true);
		if (Particles && TimeDilation > 0.0f) Particles->CustomTimeDilation = TimeDilation;
		return;
	}
	// Start inactive so the counts are in place before the system's first update.
	UNiagaraComponent* Copy = UNiagaraFunctionLibrary::SpawnSystemAtLocation(World, ImpactSystem, Location, Rotation, FVector(Scale), true, false);
	if (!Copy) return;
	if (MaxPiecesPerCopy > 0 && !PieceCountParameter.IsNone())
	{
		const int32 Pieces = Random.RandRange(FMath::Min(MinPiecesPerCopy, MaxPiecesPerCopy), MaxPiecesPerCopy);
		Copy->SetVariableInt(PieceCountParameter, Pieces);
		Copy->SetVariableInt(TEXT("Spawn Grid Y Count"), 1);
		Copy->SetVariableInt(TEXT("Spawn Grid Z Count"), 1);
	}
	if (PuffCount >= 0) Copy->SetVariableInt(TEXT("Spawn Count Puff"), PuffCount);
	if (SparkCount >= 0) Copy->SetVariableInt(TEXT("Spawn Count Sparks"), SparkCount);
	if (LightCount >= 0) Copy->SetVariableInt(TEXT("Spawn Count Light"), LightCount);
	Copy->Activate(true);
}
