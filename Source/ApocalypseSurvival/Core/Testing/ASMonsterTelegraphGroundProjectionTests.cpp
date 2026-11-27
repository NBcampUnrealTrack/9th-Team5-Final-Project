#if WITH_DEV_AUTOMATION_TESTS

#include "Characters/Enemy/ASMonsterAttackIndicatorActor.h"
#include "Characters/Enemy/ASMonsterIndicatorGroundProjection.h"
#include "Characters/Enemy/ASMonsterTelegraphMeshComponent.h"
#include "Characters/Enemy/Data/ASMonsterAttackIndicatorSettings.h"
#include "Components/DecalComponent.h"
#include "Components/StaticMeshComponent.h"
#include "DynamicMesh/DynamicMesh3.h"
#include "DynamicMesh/DynamicMeshAttributeSet.h"
#include "Engine/HitResult.h"
#include "Engine/StaticMesh.h"
#include "Engine/StaticMeshActor.h"
#include "Engine/World.h"
#include "Misc/AutomationTest.h"
#include "Misc/ScopeExit.h"
#include "UDynamicMesh.h"

namespace
{
	AStaticMeshActor* SpawnTelegraphTestSurface(UWorld& World, UStaticMesh& Cube, const FVector& Location,
		const FRotator& Rotation, const FVector& Scale, ECollisionResponse ProjectionResponse)
	{
		AStaticMeshActor* Actor = World.SpawnActor<AStaticMeshActor>(Location, Rotation);
		if (!Actor) return nullptr;
		UStaticMeshComponent* Surface = Actor->GetStaticMeshComponent();
		Surface->SetMobility(EComponentMobility::Movable);
		Surface->SetStaticMesh(&Cube);
		Surface->SetCollisionProfileName(TEXT("BlockAll"));
		Surface->SetCollisionResponseToChannel(FASMonsterIndicatorGroundProjection::GroundTraceChannel, ProjectionResponse);
		Actor->SetActorScale3D(Scale);
		return Actor;
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FASMonsterTelegraphGroundProjectionTest,
	"ApocalypseSurvival.Monster.Telegraph.GroundProjection",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FASMonsterTelegraphGroundProjectionTest::RunTest(const FString& Parameters)
{
	UWorld* World = UWorld::CreateWorld(EWorldType::Game, false);
	if (!TestNotNull(TEXT("Test world"), World)) return false;
	ON_SCOPE_EXIT { World->DestroyWorld(false); };

	UStaticMesh* Cube = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Cube.Cube"));
	if (!TestNotNull(TEXT("Fixture cube"), Cube)) return false;

	const FRotator SlopeRotation(15.0f, 0.0f, 0.0f);
	const FVector SlopeNormal = SlopeRotation.RotateVector(FVector::UpVector);
	const FVector SlopeTop(200.0f, 0.0f, 130.0f);
	const FVector FloorScale(2.4f, 4.0f, 0.2f);
	const AStaticMeshActor* Flat = SpawnTelegraphTestSurface(*World, *Cube, FVector(-200.0f, 0.0f, -10.0f),
		FRotator::ZeroRotator, FloorScale, ECR_Block);
	const AStaticMeshActor* Slope = SpawnTelegraphTestSurface(*World, *Cube, SlopeTop - SlopeNormal * 10.0f,
		SlopeRotation, FloorScale, ECR_Block);
	const AStaticMeshActor* Prop = SpawnTelegraphTestSurface(*World, *Cube, FVector(-190.0f, 0.0f, 10.0f), FRotator::ZeroRotator,
		FVector(1.3f, 2.0f, 0.6f), ECR_Ignore);
	if (!TestNotNull(TEXT("Flat ground"), Flat) || !TestNotNull(TEXT("Sloped ground"), Slope)
		|| !TestNotNull(TEXT("Embedded prop"), Prop)) return false;

	const FVector Center(0.0f, 0.0f, 100.0f);
	AASMonsterAttackIndicatorActor* Indicator = World->SpawnActor<AASMonsterAttackIndicatorActor>(Center, FRotator::ZeroRotator);
	if (!TestNotNull(TEXT("Indicator actor"), Indicator)) return false;
	UDecalComponent* Decal = Indicator->FindComponentByClass<UDecalComponent>();
	UASMonsterTelegraphMeshComponent* TelegraphMesh = Indicator->FindComponentByClass<UASMonsterTelegraphMeshComponent>();
	if (!TestNotNull(TEXT("Source footprint"), Decal) || !TestNotNull(TEXT("Projected mesh"), TelegraphMesh)) return false;
	Decal->DecalSize = FVector(8.0f, 175.0f, 320.0f);

	FHitResult LegacyGround;
	const bool bLegacyGround = FASMonsterIndicatorGroundProjection::FindGround(
		*Indicator, FVector(-190.0f, 0.0f, 100.0f), LegacyGround);
	TestTrue(TEXT("The fixture prop can intercept a generic ground trace"), bLegacyGround && LegacyGround.GetActor() == Prop);

	if (!TestTrue(TEXT("Ground projects on both sides of a gap at the footprint center"),
		TelegraphMesh->UpdateGroundProjection(*Decal, Center))) return false;

	const UE::Geometry::FDynamicMesh3* Geometry = TelegraphMesh->GetDynamicMesh()->GetMeshPtr();
	const UE::Geometry::FDynamicMeshUVOverlay* UVs = Geometry->Attributes()->PrimaryUV();
	const FTransform MeshToWorld = TelegraphMesh->GetComponentTransform();
	const double Offset = GetDefault<UASMonsterAttackIndicatorSettings>()->OverlayGroundOffset;
	bool bFoundFlat = false;
	bool bFoundSlope = false;
	bool bFoundGroundUnderProp = false;
	bool bAllVerticesFollowGround = true;
	bool bTrianglesStayOnOneSide = true;
	bool bFootprintUVsPreserved = true;
	bool bFrontFacesUp = true;
	for (const int32 TriangleId : Geometry->TriangleIndicesItr())
	{
		FVector Corners[3];
		Geometry->GetTriVertices(TriangleId, Corners[0], Corners[1], Corners[2]);
		const FVector FaceNormal = FVector::CrossProduct(Corners[2] - Corners[0], Corners[1] - Corners[0]);
		bFrontFacesUp &= MeshToWorld.TransformVectorNoScale(FaceNormal).Z > 0.0;
		const UE::Geometry::FIndex3i TriangleUVs = UVs->GetTriangle(TriangleId);
		const bool bOnFlat = MeshToWorld.TransformPosition(Corners[0]).X < 0.0;
		for (int32 CornerIndex = 0; CornerIndex < 3; ++CornerIndex)
		{
			const FVector Point = MeshToWorld.TransformPosition(Corners[CornerIndex]);
			const bool bFlatPoint = Point.X < 0.0;
			bTrianglesStayOnOneSide &= bFlatPoint == bOnFlat;
			bFoundFlat |= bFlatPoint;
			bFoundSlope |= !bFlatPoint;
			bFoundGroundUnderProp |= bFlatPoint && FMath::Abs(Point.X + 190.0) < 60.0 && FMath::Abs(Point.Y) < 90.0;
			const double GroundDistance = bFlatPoint ? Point.Z : FVector::DotProduct(Point - SlopeTop, SlopeNormal);
			bAllVerticesFollowGround &= FMath::IsNearlyEqual(GroundDistance, Offset, 0.3);
			const FVector2f ExpectedUV(Point.X / 640.0 + 0.5, Point.Y / 350.0 + 0.5);
			bFootprintUVsPreserved &= UVs->GetElement(TriangleUVs[CornerIndex]).Equals(ExpectedUV, UE_KINDA_SMALL_NUMBER);
		}
	}
	TestTrue(TEXT("Both separated floor surfaces contribute triangles"), bFoundFlat && bFoundSlope);
	TestTrue(TEXT("Triangles fit the flat floor and the slope heights"), bAllVerticesFollowGround);
	TestTrue(TEXT("The embedded prop does not replace the ground beneath it"), bFoundGroundUnderProp);
	TestTrue(TEXT("No triangle bridges the unsupported gap"), bTrianglesStayOnOneSide);
	TestTrue(TEXT("The projected mesh retains the attack footprint UV orientation"), bFootprintUVsPreserved);
	TestTrue(TEXT("The overlay keeps upward front faces for a single-sided material"), bFrontFacesUp);

	const FVector MovedCenter = Center + FVector(1200.0f, 0.0f, 0.0f);
	Indicator->SetActorLocation(MovedCenter);
	TestFalse(TEXT("A moved footprint without ground has no projected mesh"),
		TelegraphMesh->UpdateGroundProjection(*Decal, MovedCenter));
	TestEqual(TEXT("Moving off ground clears stale triangles"), TelegraphMesh->GetDynamicMesh()->GetMeshPtr()->TriangleCount(), 0);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FASMonsterTelegraphWalkableGroundTest,
	"ApocalypseSurvival.Monster.Telegraph.WalkableGround",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FASMonsterTelegraphWalkableGroundTest::RunTest(const FString& Parameters)
{
	UWorld* World = UWorld::CreateWorld(EWorldType::Game, false);
	if (!TestNotNull(TEXT("Test world"), World)) return false;
	ON_SCOPE_EXIT { World->DestroyWorld(false); };

	UStaticMesh* Cube = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Cube.Cube"));
	if (!TestNotNull(TEXT("Fixture cube"), Cube)) return false;

	// Both 39-degree slopes are walkable, with each complete rise or fall between two coarse samples.
	const FVector Profile[] = {
		FVector(-160, 0, 0), FVector(8, 0, 0), FVector(42, 0, 28),
		FVector(58, 0, 28), FVector(92, 0, 0), FVector(160, 0, 0),
	};
	for (int32 Index = 1; Index < UE_ARRAY_COUNT(Profile); ++Index)
	{
		const FVector& Start = Profile[Index - 1];
		const FVector& End = Profile[Index];
		const FRotator Rotation = (End - Start).Rotation();
		const FVector Normal = Rotation.RotateVector(FVector::UpVector);
		const FVector TopCenter = (Start + End) * 0.5;
		// Thin fixtures overlap at the seams so a seam cannot masquerade as missing floor.
		const FVector Scale((FVector::Dist(Start, End) + 0.5) / 100.0, 4.0, 0.02);
		if (!TestNotNull(TEXT("Walkable floor segment"), SpawnTelegraphTestSurface(
			*World, *Cube, TopCenter - Normal, Rotation, Scale, ECR_Block))) return false;
	}

	const FVector Center(0, 0, 50);
	AASMonsterAttackIndicatorActor* Indicator = World->SpawnActor<AASMonsterAttackIndicatorActor>(Center, FRotator::ZeroRotator);
	if (!TestNotNull(TEXT("Indicator actor"), Indicator)) return false;
	UDecalComponent* Decal = Indicator->FindComponentByClass<UDecalComponent>();
	UASMonsterTelegraphMeshComponent* Telegraph = Indicator->FindComponentByClass<UASMonsterTelegraphMeshComponent>();
	if (!TestNotNull(TEXT("Source footprint"), Decal) || !TestNotNull(TEXT("Projected mesh"), Telegraph)) return false;
	Decal->DecalSize = FVector(8, 100, 100);
	if (!TestTrue(TEXT("The berm has projected geometry"), Telegraph->UpdateGroundProjection(*Decal, Center))) return false;

	const UE::Geometry::FDynamicMesh3* Geometry = Telegraph->GetDynamicMesh()->GetMeshPtr();
	const FTransform MeshToWorld = Telegraph->GetComponentTransform();
	const double Offset = GetDefault<UASMonsterAttackIndicatorSettings>()->OverlayGroundOffset;
	const FVector HeightChecks[] = { FVector(8, 0, 0), FVector(42, 0, 28), FVector(58, 0, 28), FVector(92, 0, 0) };
	double HeightError[UE_ARRAY_COUNT(HeightChecks)];
	for (double& Error : HeightError) Error = TNumericLimits<double>::Max();
	double ProjectedArea = 0.0;
	for (const int32 Triangle : Geometry->TriangleIndicesItr())
	{
		FVector A, B, C;
		Geometry->GetTriVertices(Triangle, A, B, C);
		A = MeshToWorld.TransformPosition(A);
		B = MeshToWorld.TransformPosition(B);
		C = MeshToWorld.TransformPosition(C);
		const double DoubleArea = FVector::CrossProduct(B - A, C - A).Z;
		ProjectedArea += FMath::Abs(DoubleArea) * 0.5;
		if (FMath::IsNearlyZero(DoubleArea)) continue;
		for (int32 Index = 0; Index < UE_ARRAY_COUNT(HeightChecks); ++Index)
		{
			const FVector Relative = HeightChecks[Index] - A;
			const double WeightB = FVector::CrossProduct(Relative, C - A).Z / DoubleArea;
			const double WeightC = FVector::CrossProduct(B - A, Relative).Z / DoubleArea;
			if (WeightB >= -UE_KINDA_SMALL_NUMBER && WeightC >= -UE_KINDA_SMALL_NUMBER
				&& WeightB + WeightC <= 1.0 + UE_KINDA_SMALL_NUMBER)
			{
				const double OverlayHeight = A.Z + WeightB * (B.Z - A.Z) + WeightC * (C.Z - A.Z);
				HeightError[Index] = FMath::Min(HeightError[Index], FMath::Abs(OverlayHeight - Offset - HeightChecks[Index].Z));
			}
		}
	}
	TestTrue(TEXT("The original 200 x 200 cm footprint stays filled over the berm"),
		FMath::IsNearlyEqual(ProjectedArea, 40000.0, 4.0));
	for (const double Error : HeightError)
	{
		TestTrue(TEXT("The overlay follows the foot and crest of the walkable slopes"), Error <= 5.0);
	}
	return true;
}

#endif
