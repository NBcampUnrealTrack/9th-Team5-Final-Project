#include "Characters/Enemy/ASMonsterIndicatorGroundProjection.h"

#include "CollisionQueryParams.h"
#include "Components/DecalComponent.h"
#include "Components/PrimitiveComponent.h"
#include "Engine/World.h"
#include "GameFramework/Actor.h"
#include "GameFramework/Pawn.h"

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
		bool bPawnOwned = false;
		for (const AActor* Owner = Hit.GetActor(); Owner; Owner = Owner->GetOwner())
		{
			if (Owner->IsA<APawn>())
			{
				bPawnOwned = true;
				break;
			}
		}
		if (Surface && !bPawnOwned && Hit.ImpactNormal.Z >= 0.5f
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

bool FASMonsterIndicatorGroundProjection::PositionDecal(AActor& Indicator, UDecalComponent& Decal,
	const FVector& SampleLocation, FHitResult& OutGround, const float ProjectionDepth,
	const float TraceStartHeight, const float TraceDepth, const float SurfaceAllowance)
{
	if (!FindGround(Indicator, SampleLocation, OutGround, TraceStartHeight, TraceDepth)) return false;
	// X는 투영 상자의 반 깊이다. 바닥 위의 얕은 상자만 캐릭터 아래에 둔다.
	Decal.DecalSize.X = FMath::Max(0.1f, ProjectionDepth);
	const float Allowance = FMath::Clamp(SurfaceAllowance, 0.0f, Decal.DecalSize.X);
	Decal.SetWorldLocation(OutGround.ImpactPoint + FVector::UpVector * Allowance);
	return true;
}
