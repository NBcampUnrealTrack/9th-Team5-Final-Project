#include "Characters/Enemy/ASMonsterTelegraphMeshComponent.h"

#include "Algo/AllOf.h"
#include "Characters/Enemy/ASMonsterIndicatorGroundProjection.h"
#include "Characters/Enemy/Data/ASMonsterAttackIndicatorSettings.h"
#include "Components/DecalComponent.h"
#include "Core/Rendering/ASIndicatorBuildingDepthSubsystem.h"
#include "Core/Rendering/ASOcclusionSilhouetteSubsystem.h"
#include "DynamicMesh/DynamicMesh3.h"
#include "DynamicMesh/DynamicMeshAttributeSet.h"
#include "DynamicMesh/MeshNormals.h"
#include "Engine/HitResult.h"
#include "Engine/World.h"
#include "Materials/Material.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "MaterialShared.h"
#include "NavMesh/RecastNavMesh.h"
#include "SceneInterface.h"
#include "ShaderCore.h"

namespace
{
	constexpr double GroundSampleSpacing = 50.0;
	constexpr int32 MaxSegmentsPerAxis = 48;
	// Limit the number of additional traces when a large footprint crosses broken terrain.
	constexpr int32 MaxRefinedCells = 256;
	constexpr int32 InitialCellSize = 16;
	constexpr int32 MinCellSize = 2;
	constexpr double ProjectionMovementTolerance = 1.0;
	constexpr double GroundRefreshInterval = 0.15;
	constexpr double GroundFitTolerance = 2.0;

	struct FGroundSample
	{
		FVector Position = FVector::ZeroVector;
		FVector Normal = FVector::UpVector;
		FVector2f UV = FVector2f::ZeroVector;
		int32 Vertex = INDEX_NONE;
		int32 UVElement = INDEX_NONE;
		bool bHit = false;
	};

	struct FGroundCell
	{
		FIntPoint Min;
		int32 Size;

		FIntPoint GetMiddle() const { return Min + FIntPoint(Size / 2, Size / 2); }
	};

	double GetExpectedRise(const FGroundSample& Sample, const FVector& Delta)
	{
		return -(Delta.X * Sample.Normal.X + Delta.Y * Sample.Normal.Y) / Sample.Normal.Z;
	}

	bool NeedsGroundRefinement(const FGroundSample& A, const FGroundSample& B)
	{
		const FVector Delta = B.Position - A.Position;
		return FMath::Abs(Delta.Z - GetExpectedRise(A, Delta)) > GroundFitTolerance
			|| FMath::Abs(Delta.Z - GetExpectedRise(B, Delta)) > GroundFitTolerance;
	}

	bool CanJoinGroundSamples(const FGroundSample& A, const FGroundSample& B, double MaxStepHeight, double MaxGroundSlope)
	{
		if (!A.bHit || !B.bHit)
		{
			return false;
		}

		const FVector Delta = B.Position - A.Position;
		if (FMath::Abs(Delta.Z) <= MaxStepHeight + UE_KINDA_SMALL_NUMBER)
		{
			return true;
		}

		const double RiseAtA = GetExpectedRise(A, Delta);
		const double RiseAtB = GetExpectedRise(B, Delta);
		return FMath::Abs(Delta.Z) <= Delta.Size2D() * MaxGroundSlope + GroundFitTolerance
			&& Delta.Z >= FMath::Min(RiseAtA, RiseAtB) - GroundFitTolerance
			&& Delta.Z <= FMath::Max(RiseAtA, RiseAtB) + GroundFitTolerance;
	}

	void BuildGroundMesh(UE::Geometry::FDynamicMesh3& Geometry, int32 SegmentsU, int32 SegmentsV,
		double GroundOffset, TFunctionRef<FGroundSample(float, float)> SampleGround)
	{
		using namespace UE::Geometry;

		const ARecastNavMesh* NavSettings = GetDefault<ARecastNavMesh>();
		const double MaxStepHeight = NavSettings->GetAgentMaxStepHeight(ENavigationDataResolution::Default);
		const double MaxGroundSlope = FMath::Tan(FMath::DegreesToRadians(double(NavSettings->AgentMaxSlope)));
		// Integer grid positions let adjacent cells reuse the same projected samples.
		const FIntPoint GridSize(SegmentsU * InitialCellSize, SegmentsV * InitialCellSize);
		TMap<FIntPoint, int32> SampleIndices;
		TArray<FGroundSample> Samples;
		const int32 BaseSampleCount = SegmentsU * SegmentsV + (SegmentsU + 1) * (SegmentsV + 1);
		SampleIndices.Reserve(BaseSampleCount);
		Samples.Reserve(BaseSampleCount);
		const auto FindOrSample = [&](const FIntPoint& Point)
		{
			if (const int32* Sample = SampleIndices.Find(Point))
			{
				return *Sample;
			}
			const int32 Index = Samples.Add(SampleGround(float(Point.X) / GridSize.X, float(Point.Y) / GridSize.Y));
			SampleIndices.Add(Point, Index);
			return Index;
		};

		TArray<FGroundCell> PendingCells;
		PendingCells.Reserve(SegmentsU * SegmentsV);
		for (int32 V = 0; V < SegmentsV; ++V)
		{
			for (int32 U = 0; U < SegmentsU; ++U)
			{
				PendingCells.Add({FIntPoint(U, V) * InitialCellSize, InitialCellSize});
			}
		}

		TArray<FGroundCell> DrawableCells;
		TSet<FIntPoint> CellCorners;
		int32 RefinedCells = 0;
		for (int32 Index = 0; Index < PendingCells.Num(); ++Index)
		{
			const FGroundCell Cell = PendingCells[Index];
			const FIntPoint Corners[] = {Cell.Min, Cell.Min + FIntPoint(0, Cell.Size),
				Cell.Min + FIntPoint(Cell.Size, Cell.Size), Cell.Min + FIntPoint(Cell.Size, 0)};
			const int32 MiddleIndex = FindOrSample(Cell.GetMiddle());
			int32 CornerIndices[UE_ARRAY_COUNT(Corners)];
			int32 GroundedCorners = 0;
			for (int32 Corner = 0; Corner < UE_ARRAY_COUNT(Corners); ++Corner)
			{
				CornerIndices[Corner] = FindOrSample(Corners[Corner]);
				GroundedCorners += Samples[CornerIndices[Corner]].bHit;
			}

			const FGroundSample& Middle = Samples[MiddleIndex];
			if (!Middle.bHit && GroundedCorners == 0)
			{
				continue;
			}
			bool bNeedsRefinement = !Middle.bHit || GroundedCorners < UE_ARRAY_COUNT(Corners);
			if (!bNeedsRefinement)
			{
				for (int32 Corner = 0; Corner < UE_ARRAY_COUNT(Corners); ++Corner)
				{
					const FGroundSample& A = Samples[CornerIndices[Corner]];
					const FGroundSample& B = Samples[CornerIndices[(Corner + 1) % UE_ARRAY_COUNT(Corners)]];
					if (NeedsGroundRefinement(A, Middle) || NeedsGroundRefinement(A, B))
					{
						bNeedsRefinement = true;
						break;
					}
				}
			}

			if (bNeedsRefinement && Cell.Size > MinCellSize && RefinedCells < MaxRefinedCells)
			{
				const int32 Half = Cell.Size / 2;
				PendingCells.Add({Cell.Min, Half});
				PendingCells.Add({Cell.Min + FIntPoint(Half, 0), Half});
				PendingCells.Add({Cell.Min + FIntPoint(0, Half), Half});
				PendingCells.Add({Cell.GetMiddle(), Half});
				++RefinedCells;
			}
			else if (Middle.bHit)
			{
				DrawableCells.Add(Cell);
				for (const FIntPoint& Corner : Corners)
				{
					CellCorners.Add(Corner);
				}
			}
		}

		FDynamicMeshUVOverlay* UVOverlay = Geometry.Attributes()->PrimaryUV();
		const auto AddVertex = [&](FGroundSample& Sample)
		{
			if (Sample.Vertex == INDEX_NONE)
			{
				Sample.Vertex = Geometry.AppendVertex(Sample.Position + FVector::UpVector * GroundOffset);
				Sample.UVElement = UVOverlay->AppendElement(Sample.UV);
			}
		};
		const auto AddTriangle = [&](FGroundSample& A, FGroundSample& B, FGroundSample& Middle)
		{
			if (!CanJoinGroundSamples(A, B, MaxStepHeight, MaxGroundSlope)
				|| !CanJoinGroundSamples(B, Middle, MaxStepHeight, MaxGroundSlope)
				|| !CanJoinGroundSamples(Middle, A, MaxStepHeight, MaxGroundSlope))
			{
				return;
			}
			AddVertex(A);
			AddVertex(B);
			AddVertex(Middle);
			const int32 Triangle = Geometry.AppendTriangle(A.Vertex, B.Vertex, Middle.Vertex);
			if (Triangle >= 0)
			{
				UVOverlay->SetTriangle(Triangle, FIndex3i(A.UVElement, B.UVElement, Middle.UVElement));
			}
		};

		for (const FGroundCell& Cell : DrawableCells)
		{
			const FIntPoint Corners[] = {Cell.Min, Cell.Min + FIntPoint(0, Cell.Size),
				Cell.Min + FIntPoint(Cell.Size, Cell.Size), Cell.Min + FIntPoint(Cell.Size, 0)};
			FGroundSample& Middle = Samples[SampleIndices.FindChecked(Cell.GetMiddle())];
			for (int32 Edge = 0; Edge < UE_ARRAY_COUNT(Corners); ++Edge)
			{
				const FIntPoint Step = (Corners[(Edge + 1) % UE_ARRAY_COUNT(Corners)] - Corners[Edge]) / Cell.Size;
				FIntPoint Last = Corners[Edge];
				for (int32 Distance = MinCellSize; Distance <= Cell.Size; Distance += MinCellSize)
				{
					const FIntPoint Point = Corners[Edge] + Step * Distance;
					if (CellCorners.Contains(Point))
					{
						// Share the finer neighbor's edge vertices to keep the surface watertight.
						AddTriangle(Samples[SampleIndices.FindChecked(Last)], Samples[SampleIndices.FindChecked(Point)], Middle);
						Last = Point;
					}
				}
			}
		}
	}
}

UASMonsterTelegraphMeshComponent::UASMonsterTelegraphMeshComponent()
{
	// Regenerate in world space when the attack moves. Old samples must not move with its root.
	SetAbsolute(true, true, true);
	SetCollisionEnabled(ECollisionEnabled::NoCollision);
	SetCanEverAffectNavigation(false);
	SetCastShadow(false);
	SetReceivesDecals(false);
	SetRenderInDepthPass(false);
	SetVisibility(false);
}

UMaterialInstanceDynamic* UASMonsterTelegraphMeshComponent::SetTelegraphMaterial(UMaterialInterface* SourceMaterial)
{
	SetVisibility(false);
	const UASMonsterAttackIndicatorSettings* Settings = GetDefault<UASMonsterAttackIndicatorSettings>();
	const UMaterial* BaseMaterial = SourceMaterial ? SourceMaterial->GetMaterial() : nullptr;
	const FASMonsterTelegraphMaterialPair* Pair = Settings->OverlayMaterials.FindByPredicate(
		[BaseMaterial](const FASMonsterTelegraphMaterialPair& Entry)
		{
			return BaseMaterial && Entry.SourceMaterial.Get() == BaseMaterial;
		});
	UMaterialInterface* Overlay = Pair ? Pair->OverlayMaterial.LoadSynchronous() : nullptr;
	if (!Overlay)
	{
		SetMaterial(0, nullptr);
		return nullptr;
	}

	SetTranslucentSortPriority(Settings->OverlaySortPriority);
	UMaterialInstanceDynamic* MID = UMaterialInstanceDynamic::Create(Overlay, this);
	MID->CopyMaterialUniformParameters(SourceMaterial);
	UASOcclusionSilhouetteSubsystem::SetIndicatorOcclusionParameters(*MID);
	if (UASIndicatorBuildingDepthSubsystem* BuildingDepth = UWorld::GetSubsystem<UASIndicatorBuildingDepthSubsystem>(GetWorld()))
	{
		BuildingDepth->BindIndicator(*this, *MID);
	}
	SetMaterial(0, MID);
	return MID;
}

bool UASMonsterTelegraphMeshComponent::UpdateGroundProjection(const UDecalComponent& Decal, const FVector& Center,
	const float TraceStartHeight, const float TraceDepth)
{
	// Decal local Z/Y define the forward/side footprint and the overlay's U/V axes.
	const FTransform& DecalTransform = Decal.GetComponentTransform();
	const FVector Forward = DecalTransform.GetUnitAxis(EAxis::Z).GetSafeNormal2D();
	const FVector DecalExtent = Decal.DecalSize * DecalTransform.GetScale3D().GetAbs();
	return UpdateGroundProjection(Center, Forward * DecalExtent.Z,
		FVector::CrossProduct(FVector::UpVector, Forward) * DecalExtent.Y, TraceStartHeight, TraceDepth);
}

bool UASMonsterTelegraphMeshComponent::UpdateGroundProjection(const FVector& Center, const FVector& HalfForward,
	const FVector& HalfRight, const float TraceStartHeight, const float TraceDepth)
{
	using namespace UE::Geometry;

	const AActor* Indicator = GetOwner();
	const UWorld* World = GetWorld();
	if (!Indicator || !World)
	{
		return false;
	}

	const double Now = World->GetTimeSeconds();
	if (Now < NextGroundRefreshTime
		&& Center.Equals(ProjectedCenter, ProjectionMovementTolerance)
		&& HalfForward.Equals(ProjectedHalfForward, ProjectionMovementTolerance)
		&& HalfRight.Equals(ProjectedHalfRight, ProjectionMovementTolerance)
		&& Algo::AllOf(ProjectedSurfaces, [](const auto& Entry)
		{
			const UPrimitiveComponent* Surface = Entry.Key.Get();
			return Surface && Surface->IsRegistered()
				&& Surface->GetComponentTransform().Equals(Entry.Value, UE_KINDA_SMALL_NUMBER);
		}))
	{
		return bHasGroundTriangles;
	}

	ProjectedCenter = Center;
	ProjectedHalfForward = HalfForward;
	ProjectedHalfRight = HalfRight;
	ProjectedSurfaces.Reset();

	FDynamicMesh3 Geometry;
	Geometry.EnableAttributes();
	bool bMissingGround = false;
	const auto SampleGround = [&](float U, float V)
	{
		FGroundSample Sample;
		Sample.UV = FVector2f(U, V);
		const FVector Point = Center + HalfForward * (2.0f * U - 1.0f) + HalfRight * (2.0f * V - 1.0f);
		FHitResult Hit;
		Sample.bHit = FASMonsterIndicatorGroundProjection::FindTelegraphGround(
			*Indicator, Point, Hit, TraceStartHeight, TraceDepth);
		if (Sample.bHit)
		{
			Sample.Position = Hit.ImpactPoint - Center;
			Sample.Normal = Hit.ImpactNormal;
			UPrimitiveComponent* Surface = Hit.GetComponent();
			ProjectedSurfaces.FindOrAdd(Surface) = Surface->GetComponentTransform();
		}
		else
		{
			bMissingGround = true;
		}
		return Sample;
	};

	const double GroundOffset = GetDefault<UASMonsterAttackIndicatorSettings>()->OverlayGroundOffset;
	if (!HalfForward.IsNearlyZero() && !HalfRight.IsNearlyZero())
	{
		const int32 SegmentsU = FMath::Clamp(FMath::CeilToInt(2.0 * HalfForward.Size2D() / GroundSampleSpacing), 1, MaxSegmentsPerAxis);
		const int32 SegmentsV = FMath::Clamp(FMath::CeilToInt(2.0 * HalfRight.Size2D() / GroundSampleSpacing), 1, MaxSegmentsPerAxis);
		BuildGroundMesh(Geometry, SegmentsU, SegmentsV, GroundOffset, SampleGround);
	}

	const bool bHadGroundTriangles = bHasGroundTriangles;
	bHasGroundTriangles = Geometry.TriangleCount() > 0;
	if (bHasGroundTriangles)
	{
		FMeshNormals::InitializeOverlayToPerVertexNormals(Geometry.Attributes()->PrimaryNormals(), false);
		SetWorldTransform(FTransform(Center));
	}
	if (bHasGroundTriangles || bHadGroundTriangles)
	{
		SetMesh(MoveTemp(Geometry));
	}
	// Retry missing/streamed terrain without re-tracing complete stationary footprints.
	NextGroundRefreshTime = bMissingGround ? Now + GroundRefreshInterval : TNumericLimits<double>::Max();
	return bHasGroundTriangles;
}

bool UASMonsterTelegraphMeshComponent::IsTelegraphMaterialReady() const
{
	UMaterialInterface* Material = GetMaterial(0);
	const UWorld* World = GetWorld();
	const FSceneInterface* Scene = World ? World->Scene : nullptr;
	FMaterialResource* Resource = Material && Scene
		? Material->GetMaterialResource(Scene->GetShaderPlatform())
		: nullptr;
	if (!Resource)
	{
		return false;
	}
	if (Resource->IsGameThreadShaderMapComplete())
	{
		return true;
	}
#if WITH_EDITOR
	Resource->SubmitCompileJobs_GameThread(EShaderCompileJobPriority::Normal);
#endif
	return false;
}
