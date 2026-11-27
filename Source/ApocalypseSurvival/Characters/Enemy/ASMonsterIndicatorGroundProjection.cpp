#include "Characters/Enemy/ASMonsterIndicatorGroundProjection.h"

#include "Characters/Enemy/Data/ASMonsterAttackIndicatorSettings.h"
#include "CollisionQueryParams.h"
#include "Components/PrimitiveComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "GameFramework/Actor.h"
#include "GameFramework/Pawn.h"
#include "LandscapeComponent.h"
#include "LandscapeHeightfieldCollisionComponent.h"
#include "LandscapeNaniteComponent.h"
#include "UObject/Package.h"

namespace
{
	bool IsOwnedByPawn(const AActor* Actor)
	{
		for (const AActor* Owner = Actor; Owner; Owner = Owner->GetOwner())
		{
			if (Owner->IsA<APawn>())
			{
				return true;
			}
		}
		return false;
	}
}

bool FASMonsterIndicatorGroundProjection::IsTelegraphGround(const UPrimitiveComponent& Surface)
{
	if (IsOwnedByPawn(Surface.GetOwner()))
	{
		return false;
	}
	if (Surface.GetCollisionResponseToChannel(GroundTraceChannel) == ECR_Block
		|| Surface.IsA<ULandscapeHeightfieldCollisionComponent>() || Surface.IsA<ULandscapeComponent>()
		|| Surface.IsA<ULandscapeNaniteComponent>())
	{
		return true;
	}

	const UStaticMeshComponent* MeshComponent = Cast<UStaticMeshComponent>(&Surface);
	const UStaticMesh* Mesh = MeshComponent ? MeshComponent->GetStaticMesh() : nullptr;
	if (!Mesh)
	{
		return false;
	}

	const FString PackageName = Mesh->GetPackage()->GetName();
	const TArray<FString>& Prefixes = GetDefault<UASMonsterAttackIndicatorSettings>()->GroundMeshPackagePrefixes;
	return Prefixes.ContainsByPredicate([&PackageName](const FString& Prefix)
	{
		return !Prefix.IsEmpty() && PackageName.StartsWith(Prefix);
	});
}

bool FASMonsterIndicatorGroundProjection::FindTelegraphGround(const AActor& Source, const FVector& SampleLocation,
	FHitResult& OutGround, const float TraceStartHeight, const float TraceDepth)
{
	OutGround = FHitResult();
	const UWorld* World = Source.GetWorld();
	if (!World)
	{
		return false;
	}

	FCollisionQueryParams Query(SCENE_QUERY_STAT(MonsterTelegraphGround), true, &Source);
	if (const AActor* Owner = Source.GetOwner())
	{
		Query.AddIgnoredActor(Owner);
	}
	const FCollisionObjectQueryParams Objects(FCollisionObjectQueryParams::AllObjects);
	const FVector Start = SampleLocation + FVector::UpVector * TraceStartHeight;
	const FVector End = SampleLocation - FVector::UpVector * TraceDepth;
	TArray<FHitResult> Hits;
	World->LineTraceMultiByObjectType(Hits, Start, End, Objects, Query);

	const FHitResult* NearestUpperGround = nullptr;
	for (const FHitResult& Hit : Hits)
	{
		const UPrimitiveComponent* Surface = Hit.GetComponent();
		if (!Surface || Hit.bStartPenetrating || Hit.ImpactNormal.Z < 0.5f || !IsTelegraphGround(*Surface))
		{
			continue;
		}

		// The hits are sorted top-down. Prefer the floor under the sample in stacked geometry.
		if (Hit.ImpactPoint.Z <= SampleLocation.Z + 2.0)
		{
			OutGround = Hit;
			return true;
		}
		NearestUpperGround = &Hit;
	}

	if (NearestUpperGround)
	{
		OutGround = *NearestUpperGround;
		return true;
	}
	return false;
}

bool FASMonsterIndicatorGroundProjection::FindGround(const AActor& Source, const FVector& SampleLocation,
	FHitResult& OutGround, const float TraceStartHeight, const float TraceDepth)
{
	OutGround = FHitResult();
	UWorld* World = Source.GetWorld();
	if (!World) return false;

	FCollisionQueryParams Query(SCENE_QUERY_STAT(MonsterIndicatorGround), false, &Source);
	if (const AActor* Owner = Source.GetOwner()) Query.AddIgnoredActor(Owner);
	FCollisionObjectQueryParams Objects;
	Objects.AddObjectTypesToQuery(ECC_WorldStatic);
	Objects.AddObjectTypesToQuery(ECC_WorldDynamic);
	const FVector Start = SampleLocation + FVector::UpVector * TraceStartHeight;
	const FVector End = SampleLocation - FVector::UpVector * TraceDepth;
	// Object Trace는 Visibility를 Ignore하는 장판 트리거도 반환한다. 첫 충돌을 바닥으로 쓰지 않는다.
	for (int32 Attempt = 0; Attempt < 32; ++Attempt)
	{
		FHitResult Hit;
		if (!World->LineTraceSingleByObjectType(Hit, Start, End, Objects, Query)) return false;
		UPrimitiveComponent* Surface = Hit.GetComponent();
		if (Surface && !IsOwnedByPawn(Hit.GetActor()) && Hit.ImpactNormal.Z >= 0.5f
			&& Surface->GetCollisionResponseToChannel(ECC_Visibility) == ECR_Block)
		{
			OutGround = Hit;
			return true;
		}
		if (!Surface) return false;
		Query.AddIgnoredComponent(Surface);
	}
	return false;
}
