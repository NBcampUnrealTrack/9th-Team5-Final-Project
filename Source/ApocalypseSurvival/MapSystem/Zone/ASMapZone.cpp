#include "MapSystem/Zone/ASMapZone.h"

#include "MapSystem/Spawn/ASSpawnTypes.h"

#include "ApocalypseSurvival.h"
#include "Components/BoxComponent.h"
#include "Components/CapsuleComponent.h"
#include "Components/InstancedStaticMeshComponent.h"
#include "Components/SceneComponent.h"
#include "Components/SphereComponent.h"
#include "Engine/StaticMesh.h"
#include "Items/Loot/ASLootDefinition.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Materials/MaterialInterface.h"
#include "MapSystem/Shared/ASMapPolygonAreaComponent.h"
#include "MapSystem/Shared/ASMapShapeUtils.h"
#include "MapSystem/Zone/ASMapWorldSubsystem.h"
#include "UObject/ConstructorHelpers.h"

#if WITH_EDITORONLY_DATA
#include "MapSystem/Debug/ASZoneSpawnPointDebugComponent.h"
#endif

namespace
{
	// 경계선 폭 (cm). 높이와 불투명도는 구역 액터에서 설정한다.
	constexpr double BoundaryWidth = 30.0;
}

AASMapZone::AASMapZone()
{
	PrimaryActorTick.bCanEverTick = false;
	SetReplicates(false);
	SetCanBeDamaged(false);

	SceneRoot = CreateDefaultSubobject<USceneComponent>(TEXT("SceneRoot"));
	SetRootComponent(SceneRoot);

	MainPolygon = CreateDefaultSubobject<UASMapPolygonAreaComponent>(TEXT("MainPolygon"));
	MainPolygon->SetupAttachment(SceneRoot);

	static ConstructorHelpers::FObjectFinder<UStaticMesh> PlaneMeshFinder(TEXT("/Engine/BasicShapes/Plane.Plane"));
	BoundaryPlaneMesh = PlaneMeshFinder.Object;
	static ConstructorHelpers::FObjectFinder<UStaticMesh> CylinderMeshFinder(TEXT("/Engine/BasicShapes/Cylinder.Cylinder"));
	BoundaryCylinderMesh = CylinderMeshFinder.Object;
	static ConstructorHelpers::FObjectFinder<UMaterialInterface> BoundaryMaterialFinder(
		TEXT("/Game/ApocalypseSurvival/MapSystem/Zone/M_ZoneBoundary.M_ZoneBoundary"));
	BoundaryMaterial = BoundaryMaterialFinder.Object;

#if WITH_EDITORONLY_DATA
	// 구역 레지스트리를 위해 모든 구역을 항상 로드한다.
	bIsSpatiallyLoaded = false;
	SpawnPointDebugComponent = CreateEditorOnlyDefaultSubobject<UASZoneSpawnPointDebugComponent>(TEXT("SpawnPointDebugComponent"));
	if (SpawnPointDebugComponent)
	{
		SpawnPointDebugComponent->SetupAttachment(SceneRoot);
	}
#endif
}

bool AASMapZone::ContainsLocation(const FVector& Location) const
{
	RefreshAreaShapes();
	// 평면 맵이므로 높이를 무시해 점프나 경사로에서도 구역을 벗어나지 않는다.
	return ASMapShapeUtils::AnyShapeContainsLocation(CachedAreaShapes, Location, true);
}

const TArray<TArray<FVector2D>>& AASMapZone::GetAreaOutlines() const
{
	RefreshAreaShapes();
	return CachedOutlines;
}

FVector AASMapZone::GetZoneCenter() const
{
	RefreshAreaShapes();
	return CachedCenter;
}

bool AASMapZone::ValidateArea(TArray<FString>& OutErrors) const
{
	RefreshAreaShapes();
	const int32 InitialErrorCount = OutErrors.Num();
	for (const TWeakObjectPtr<UPrimitiveComponent>& Component : CachedAreaShapes)
	{
		const UPrimitiveComponent* AreaComponent = Component.Get();
		if (!AreaComponent || AreaComponent->ComponentHasTag(TEXT("NotArea")))
		{
			continue;
		}
		const FVector Scale = AreaComponent->GetComponentTransform().GetScale3D();
		if (FMath::IsNearlyZero(FMath::Abs(Scale.X)) || FMath::IsNearlyZero(FMath::Abs(Scale.Y)))
		{
			OutErrors.Add(FString::Printf(TEXT("Zone '%s', component '%s': World X and Y scale must not be nearly zero."),
				*ZoneId.ToString(), *AreaComponent->GetName()));
		}
		bool bInvalidSize = false;
		if (const UBoxComponent* Box = Cast<UBoxComponent>(AreaComponent))
		{
			const FVector Extent = Box->GetUnscaledBoxExtent();
			bInvalidSize = Extent.X <= 0.0 || Extent.Y <= 0.0;
		}
		else if (const USphereComponent* Sphere = Cast<USphereComponent>(AreaComponent))
		{
			bInvalidSize = Sphere->GetUnscaledSphereRadius() <= 0.0f;
		}
		else if (const UCapsuleComponent* Capsule = Cast<UCapsuleComponent>(AreaComponent))
		{
			bInvalidSize = Capsule->GetUnscaledCapsuleRadius() <= 0.0f;
		}
		if (bInvalidSize)
		{
			OutErrors.Add(FString::Printf(TEXT("Zone '%s', component '%s': Unscaled box X/Y extent or sphere/capsule radius must be greater than zero."),
				*ZoneId.ToString(), *AreaComponent->GetName()));
		}
		if (!ASMapShapeUtils::HasFlatRotation(AreaComponent))
		{
			OutErrors.Add(FString::Printf(TEXT("Zone '%s', component '%s': World Pitch and Roll must be within 0.1 degrees of zero."),
				*ZoneId.ToString(), *AreaComponent->GetName()));
		}
		if (const UASMapPolygonAreaComponent* Polygon = Cast<UASMapPolygonAreaComponent>(AreaComponent))
		{
			FString Error;
			if (!Polygon->ValidateArea(Error))
			{
				OutErrors.Add(FString::Printf(TEXT("Zone '%s', component '%s': %s"),
					*ZoneId.ToString(), *Polygon->GetName(), *Error));
			}
		}
	}
	return OutErrors.Num() == InitialErrorCount;
}

TArray<FTransform> AASMapZone::GetSpawnTransforms() const
{
	TArray<FTransform> Result;
	for (const FASZoneSpawnPointEntry& Point : ZoneSpawnPoints)
	{
		Result.Add(Point.Transform * GetActorTransform());
	}
	return Result;
}

TArray<FASZoneSpawnPointEntry> AASMapZone::GetSpawnPointEntries() const
{
	TArray<FASZoneSpawnPointEntry> Result = ZoneSpawnPoints;
	for (FASZoneSpawnPointEntry& Point : Result)
	{
		Point.Transform = Point.Transform * GetActorTransform();
	}
	return Result;
}

TArray<FASZoneChestPointEntry> AASMapZone::GetChestSpawnPointEntries() const
{
	TArray<FASZoneChestPointEntry> Result = ChestSpawnPoints;
	for (FASZoneChestPointEntry& Point : Result)
	{
		Point.Transform = Point.Transform * GetActorTransform();
	}
	return Result;
}

void AASMapZone::ValidateZone(TArray<FString>& OutErrors, TArray<FString>& OutWarnings) const
{
	if (ZoneId.IsNone())
	{
		OutErrors.Add(FString::Printf(TEXT("Zone actor %s has no ZoneId."), *GetName()));
	}
	if (InitialDangerLevel < ASMap::MinDangerLevel || InitialDangerLevel > ASMap::MaxDangerLevel)
	{
		OutErrors.Add(FString::Printf(TEXT("Zone actor %s: InitialDangerLevel is outside 1..5."), *GetName()));
	}
	if (!HasAreaShapes())
	{
		OutErrors.Add(FString::Printf(TEXT("Zone actor %s (%s) has no area shapes."), *GetName(), *ZoneId.ToString()));
	}
	ValidateArea(OutErrors);
	ValidateSpawnPoints(OutWarnings);
	ValidateChestSpawnPoints(OutWarnings);
}

void AASMapZone::ValidateSpawnPoints(TArray<FString>& OutWarnings) const
{
	TSet<int32> CampIds;
	for (int32 Index = 0; Index < ZoneSpawnPoints.Num(); ++Index)
	{
		const FASZoneSpawnPointEntry& Point = ZoneSpawnPoints[Index];
		if (!ContainsLocation((Point.Transform * GetActorTransform()).GetLocation()))
		{
			OutWarnings.Add(FString::Printf(TEXT("Zone '%s': ZoneSpawnPoints[%d] is outside the zone area."),
				*ZoneId.ToString(), Index));
		}
		if (Point.CampId < 0)
		{
			OutWarnings.Add(FString::Printf(TEXT("Zone '%s': ZoneSpawnPoints[%d] CampId must be >= 0."),
				*ZoneId.ToString(), Index));
		}
		else if (Point.CampId > 0)
		{
			if (CampIds.Contains(Point.CampId))
			{
				OutWarnings.Add(FString::Printf(TEXT("Zone '%s': duplicate CampId %d."),
					*ZoneId.ToString(), Point.CampId));
			}
			CampIds.Add(Point.CampId);
		}
	}
}

void AASMapZone::ValidateChestSpawnPoints(TArray<FString>& OutWarnings) const
{
	for (int32 Index = 0; Index < ChestSpawnPoints.Num(); ++Index)
	{
		const FASZoneChestPointEntry& Point = ChestSpawnPoints[Index];
		if (!ContainsLocation((Point.Transform * GetActorTransform()).GetLocation()))
		{
			OutWarnings.Add(FString::Printf(TEXT("Zone '%s': ChestSpawnPoints[%d] is outside the zone area."),
				*ZoneId.ToString(), Index));
		}
		if (Point.GroupId < 1)
		{
			OutWarnings.Add(FString::Printf(TEXT("Zone '%s': ChestSpawnPoints[%d] GroupId must be >= 1."),
				*ZoneId.ToString(), Index));
		}
	}
}

bool AASMapZone::ValidateCampTable(TArray<FString>& OutWarnings) const
{
	const int32 InitialWarningCount = OutWarnings.Num();
	if (!CampTable || CampTable->GetRowStruct() != FASZoneCampRow::StaticStruct())
	{
		OutWarnings.Add(FString::Printf(TEXT("Zone '%s': CampTable must use FASZoneCampRow; this zone's camps are disabled."),
			*ZoneId.ToString()));
		return false;
	}
	for (const auto& Pair : CampTable->GetRowMap())
	{
		const FASZoneCampRow* Row = reinterpret_cast<const FASZoneCampRow*>(Pair.Value);
		if (!Row || Row->CampId < 1 || Row->MinDanger < ASMap::MinDangerLevel || Row->MaxDanger > ASMap::MaxDangerLevel || Row->MinDanger > Row->MaxDanger
			|| !FMath::IsFinite(Row->Weight) || Row->Weight < 0.0f
			|| !FMath::IsFinite(Row->RespawnSeconds) || Row->RespawnSeconds < 0.0f || Row->Units.IsEmpty())
		{
			OutWarnings.Add(FString::Printf(TEXT("Zone '%s': invalid CampTable row '%s' (CampId >= 1, danger 1..5, Min <= Max, finite Weight/RespawnSeconds >= 0, non-empty Units required); this zone's camps are disabled."),
				*ZoneId.ToString(), *Pair.Key.ToString()));
		}
		else if (Row->Weight > 0.0f && !Row->Units.ContainsByPredicate([](const FASMonsterSpawnGroupUnitEntry& Unit)
		{
			return Unit.Count > 0 && !Unit.GetSpawnAssetPath().IsNull();
		}))
		{
			OutWarnings.Add(FString::Printf(TEXT("Zone '%s': CampTable row '%s' with positive Weight needs at least one unit with Count > 0 and a spawn asset for its backend; this zone's camps are disabled."),
				*ZoneId.ToString(), *Pair.Key.ToString()));
		}
	}
	return OutWarnings.Num() == InitialWarningCount;
}

bool AASMapZone::ValidateChestTable(TArray<FString>& OutWarnings) const
{
	if (!ChestTable || ChestTable->GetRowStruct() != FASZoneChestRow::StaticStruct())
	{
		OutWarnings.Add(FString::Printf(TEXT("Zone '%s': ChestTable must use FASZoneChestRow; this zone's chests are disabled."),
			*ZoneId.ToString()));
		return false;
	}
	bool bDisabled = false;
	for (const auto& Pair : ChestTable->GetRowMap())
	{
		const FASZoneChestRow* Row = reinterpret_cast<const FASZoneChestRow*>(Pair.Value);
		if (!Row || Row->GroupId < 1 || Row->MinDanger < ASMap::MinDangerLevel || Row->MaxDanger > ASMap::MaxDangerLevel || Row->MinDanger > Row->MaxDanger
			|| !FMath::IsFinite(Row->Weight) || Row->Weight < 0.0f || Row->MinCount < 0 || Row->MaxCount < Row->MinCount)
		{
			OutWarnings.Add(FString::Printf(TEXT("Zone '%s': invalid ChestTable row '%s' (GroupId >= 1, danger 1..5, Min <= Max, finite Weight >= 0, 0 <= MinCount <= MaxCount required); this zone's chests are disabled."),
				*ZoneId.ToString(), *Pair.Key.ToString()));
			bDisabled = true;
		}
		if (!Row)
		{
			continue;
		}
		const FASLootChestPresetRow* Preset = nullptr;
		if (IsValid(Row->LootPreset.DataTable) && !Row->LootPreset.RowName.IsNone()
			&& Row->LootPreset.DataTable->GetRowStruct() == FASLootChestPresetRow::StaticStruct())
		{
			Preset = Row->LootPreset.DataTable->FindRow<FASLootChestPresetRow>(Row->LootPreset.RowName, TEXT("ZoneChestTable"), false);
		}
		FString Error = TEXT("select a FASLootChestPresetRow table row");
		if (!Preset || !Preset->Validate(Error))
		{
			OutWarnings.Add(FString::Printf(TEXT("Zone '%s': ChestTable row '%s' has an invalid LootPreset (%s); this zone's chests are disabled."),
				*ZoneId.ToString(), *Pair.Key.ToString(), *Error));
			bDisabled = true;
		}
	}
	if (bDisabled)
	{
		return false;
	}

	TMap<int32, int32> PointCounts;
	for (const FASZoneChestPointEntry& Point : ChestSpawnPoints)
	{
		if (Point.GroupId >= 1)
		{
			++PointCounts.FindOrAdd(Point.GroupId);
		}
	}
	TSet<int32> RowGroups;
	for (const auto& Pair : ChestTable->GetRowMap())
	{
		const FASZoneChestRow* Row = reinterpret_cast<const FASZoneChestRow*>(Pair.Value);
		RowGroups.Add(Row->GroupId);
		const int32 PointCount = PointCounts.FindRef(Row->GroupId);
		if (PointCount == 0)
		{
			OutWarnings.Add(FString::Printf(TEXT("Zone '%s': ChestTable row '%s' GroupId %d has no ChestSpawnPoints."),
				*ZoneId.ToString(), *Pair.Key.ToString(), Row->GroupId));
		}
		else if (Row->MaxCount > PointCount)
		{
			OutWarnings.Add(FString::Printf(TEXT("Zone '%s': ChestTable row '%s' MaxCount %d exceeds %d points in GroupId %d; extra chests are skipped."),
				*ZoneId.ToString(), *Pair.Key.ToString(), Row->MaxCount, PointCount, Row->GroupId));
		}
	}
	TArray<int32> PointGroups;
	PointCounts.GetKeys(PointGroups);
	PointGroups.Sort();
	for (int32 GroupId : PointGroups)
	{
		if (!RowGroups.Contains(GroupId))
		{
			OutWarnings.Add(FString::Printf(TEXT("Zone '%s': chest GroupId %d has points but no ChestTable row."),
				*ZoneId.ToString(), GroupId));
		}
	}
	return !bDisabled;
}

bool AASMapZone::HasAreaShapes() const
{
	RefreshAreaShapes();
	return CachedAreaShapes.Num() > 0;
}

void AASMapZone::BeginPlay()
{
	Super::BeginPlay();

	bAreaShapesCached = false;
	RefreshAreaShapes();
	ASMapShapeUtils::DisableAreaShapeCollision(CachedAreaShapes);
	BuildBoundary();

	if (UASMapWorldSubsystem* Subsystem = UASMapWorldSubsystem::Get(this))
	{
		Subsystem->RegisterZone(this);
	}
}

void AASMapZone::BuildBoundary()
{
	if (!bShowBoundary || GetNetMode() == NM_DedicatedServer)
	{
		return;
	}
	if (!IsValid(BoundaryMaterial))
	{
		UE_LOG(LogApocalypseSurvival, Warning, TEXT("Zone '%s': M_ZoneBoundary is missing; boundary is disabled."), *ZoneId.ToString());
		return;
	}
	if (!IsValid(BoundaryPlaneMesh) || !IsValid(BoundaryCylinderMesh))
	{
		return;
	}

	const auto CreateBoundaryComponent = [this](const FName Name, UStaticMesh* Mesh)
	{
		UInstancedStaticMeshComponent* Component = NewObject<UInstancedStaticMeshComponent>(this, Name, RF_Transient);
		Component->SetupAttachment(RootComponent);
		// 액터의 위치, 회전, 스케일과 무관하게 인스턴스 변환을 월드 좌표로 사용한다.
		Component->SetAbsolute(true, true, true);
		Component->SetWorldTransform(FTransform::Identity);
		Component->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		Component->SetGenerateOverlapEvents(false);
		Component->SetCastShadow(false);
		Component->bReceivesDecals = false;
		Component->SetCanEverAffectNavigation(false);
		Component->SetStaticMesh(Mesh);
		UMaterialInstanceDynamic* Material = UMaterialInstanceDynamic::Create(BoundaryMaterial, Component);
		Material->SetVectorParameterValue(TEXT("Color"), BoundaryColor);
		Material->SetScalarParameterValue(TEXT("Opacity"), BoundaryOpacity);
		Component->SetMaterial(0, Material);
		Component->RegisterComponent();
		return Component;
	};
	BoundaryComponent = CreateBoundaryComponent(TEXT("BoundaryComponent"), BoundaryPlaneMesh);
	BoundaryJointComponent = CreateBoundaryComponent(TEXT("BoundaryJointComponent"), BoundaryCylinderMesh);

	TArray<TArray<FVector2D>> Outlines;
	for (const TArray<FVector2D>& Outline : GetAreaOutlines())
	{
		TArray<FVector2D> Vertices;
		if (ASMapShapeUtils::ComputeInsetOutline(Outline, 0.0, Vertices))
		{
			Outlines.Add(MoveTemp(Vertices));
		}
	}
	const double BoundaryZ = GetActorLocation().Z + BoundaryHeight;
	const double HalfWidth = BoundaryWidth * 0.5;
	const FVector JointScale(BoundaryWidth / 100.0, BoundaryWidth / 100.0, 0.002);
	// 피벗 위치와 무관하게 원판 윗면을 리본과 같은 액터 기준 높이에 맞춘다.
	const FBoxSphereBounds CylinderBounds = BoundaryCylinderMesh->GetBounds();
	const double JointTopOffset = (CylinderBounds.Origin.Z + CylinderBounds.BoxExtent.Z) * JointScale.Z;
	TArray<FVector2D> InsetVertices;
	for (int32 OutlineIndex = 0; OutlineIndex < Outlines.Num(); ++OutlineIndex)
	{
		// 리본 중심선이 구역 안쪽에 오도록 폭의 절반만큼 민다.
		if (!ASMapShapeUtils::ComputeInsetOutline(Outlines[OutlineIndex], HalfWidth, InsetVertices))
		{
			continue;
		}
		TArray<FVector2D> JointVertices;
		if (Outlines.Num() == 1)
		{
			JointVertices = InsetVertices;
		}
		const TArray<ASMapShapeUtils::FBoundarySegment> Segments = ASMapShapeUtils::CollectUnionBoundarySegments(Outlines, OutlineIndex);
		for (const ASMapShapeUtils::FBoundarySegment& Segment : Segments)
		{
			const FVector2D& InsetStart = InsetVertices[Segment.EdgeIndex];
			const FVector2D& InsetEnd = InsetVertices[(Segment.EdgeIndex + 1) % InsetVertices.Num()];
			const FVector2D Start = Segment.StartAlpha == 0.0 ? InsetStart : FMath::Lerp(InsetStart, InsetEnd, Segment.StartAlpha);
			const FVector2D End = Segment.EndAlpha == 1.0 ? InsetEnd : FMath::Lerp(InsetStart, InsetEnd, Segment.EndAlpha);
			JointVertices.AddUnique(Start);
			JointVertices.AddUnique(End);
			const FVector2D Edge = End - Start;
			const double EdgeLength = Edge.Size();
			if (EdgeLength <= UE_KINDA_SMALL_NUMBER)
			{
				continue;
			}
			const FVector2D Direction = Edge / EdgeLength;
			const FRotator Rotation(0.0, FMath::RadiansToDegrees(FMath::Atan2(Direction.Y, Direction.X)), 0.0);
			const FVector2D Center = Start + Edge * 0.5;
			const FVector Location(Center.X, Center.Y, BoundaryZ);
			const FVector Scale(EdgeLength / 100.0, BoundaryWidth / 100.0, 1.0);
			BoundaryComponent->AddInstance(FTransform(Rotation, Location, Scale));
		}
		for (const FVector2D& Vertex : JointVertices)
		{
			const FVector JointLocation(Vertex.X, Vertex.Y, BoundaryZ - JointTopOffset);
			BoundaryJointComponent->AddInstance(FTransform(FRotator::ZeroRotator, JointLocation, JointScale));
		}
	}
}

void AASMapZone::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	if (UASMapWorldSubsystem* Subsystem = UASMapWorldSubsystem::Get(this))
	{
		Subsystem->UnregisterZone(this);
	}

	Super::EndPlay(EndPlayReason);
}

#if WITH_EDITOR
void AASMapZone::PostEditMove(bool bFinished)
{
	Super::PostEditMove(bFinished);
	bAreaShapesCached = false;
	RefreshDebugComponents();
}

void AASMapZone::PostEditChangeProperty(FPropertyChangedEvent& PropertyChangedEvent)
{
	Super::PostEditChangeProperty(PropertyChangedEvent);
	bAreaShapesCached = false;
	RefreshDebugComponents();
}

void AASMapZone::PostEditUndo()
{
	Super::PostEditUndo();
	bAreaShapesCached = false;
	RefreshDebugComponents();
}

void AASMapZone::RefreshDebugComponents()
{
#if WITH_EDITORONLY_DATA
	if (SpawnPointDebugComponent)
	{
		SpawnPointDebugComponent->UpdateBounds();
		SpawnPointDebugComponent->MarkRenderStateDirty();
	}
#endif
}
#endif

void AASMapZone::RefreshAreaShapes() const
{
	if (bAreaShapesCached && !CachedAreaShapes.ContainsByPredicate([](const TWeakObjectPtr<UPrimitiveComponent>& Shape) { return !Shape.IsValid(); }))
	{
		return;
	}

	ASMapShapeUtils::GatherAreaComponents(this, CachedAreaShapes);
	ASMapShapeUtils::GetAreaOutlines(CachedAreaShapes, CachedOutlines);
	FBox2D OutlineBounds(ForceInit);
	for (const TArray<FVector2D>& Outline : CachedOutlines)
	{
		for (const FVector2D& Point : Outline)
		{
			OutlineBounds += Point;
		}
	}
	CachedCenter = GetActorLocation();
	if (OutlineBounds.bIsValid)
	{
		const FVector2D Center = OutlineBounds.GetCenter();
		CachedCenter = FVector(Center.X, Center.Y, CachedCenter.Z);
	}

	// 플레이 시작 후에만 캐시한다. 에디터 인스턴스는 아직 컴포넌트를 추가 중일 수 있다.
	bAreaShapesCached = HasActorBegunPlay();
}
