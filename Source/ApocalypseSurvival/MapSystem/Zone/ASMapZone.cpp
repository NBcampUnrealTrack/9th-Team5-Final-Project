#include "MapSystem/Zone/ASMapZone.h"

#include "MapSystem/Spawn/ASSpawnTypes.h"

#include "ApocalypseSurvival.h"
#include "Characters/Enemy/ASMonsterIndicatorGroundProjection.h"
#include "Components/BoxComponent.h"
#include "Components/CapsuleComponent.h"
#include "Components/InstancedStaticMeshComponent.h"
#include "Components/SceneComponent.h"
#include "Components/SphereComponent.h"
#include "Engine/HitResult.h"
#include "Engine/StaticMesh.h"
#include "Items/Loot/ASLootDefinition.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Materials/MaterialInterface.h"
#include "MapSystem/Shared/ASMapPolygonAreaComponent.h"
#include "MapSystem/Shared/ASMapShapeUtils.h"
#include "MapSystem/Zone/ASMapWorldSubsystem.h"
#include "NavigationData.h"
#include "NavigationSystem.h"
#include "NavMesh/RecastNavMesh.h"
#include "TimerManager.h"
#include "UObject/ConstructorHelpers.h"

#if WITH_EDITORONLY_DATA
#include "MapSystem/Debug/ASZoneSpawnPointDebugComponent.h"
#endif

namespace
{
	// 경계선 폭 (cm). 높이와 불투명도는 구역 액터에서 설정한다.
	constexpr double BoundaryWidth = 30.0;
	constexpr float TraceStartHeight = 3000.f;
	constexpr float TraceDepth = 3000.f;
	constexpr double BoundaryRunTolerance = 1.0;
	// 경계선 바닥 탐색 기준 높이를 바로 앞 바닥보다 이만큼 올린다 (cm).
	constexpr double GroundStepUp = 100.0;
	constexpr double NavQueryHalfHeight = 400.0;
	constexpr double NavGroundSlack = 30.0;
	constexpr double NavGroundTolerance = 100.0;
	// 내비메시 준비 확인 간격(초)과 횟수. 2분 안에 준비되지 않으면 처음 그린 경계선을 유지한다.
	constexpr float BoundaryNavPollInterval = 1.f;
	constexpr int32 BoundaryNavPollLimit = 120;
	constexpr int32 BoundaryNavStablePollsRequired = 3;
	// 내비메시는 층 고르기에만 쓰므로 벽·비탈 옆 경계에서도 닿도록 수평으로 넓게 찾는다 (cm).
	constexpr double NavQueryHalfWidth = 150.0;
	// 내비메시 높이를 그대로 쓰는 수평 거리 (cm). 더 멀면 층 고르기에만 쓴다.
	constexpr double NavOnPointRadius = 50.0;
	// 위에서 보이는 바닥을 고를 때 기준 높이(바로 앞 바닥)보다 이만큼까지 높은 면만 본다 (cm). 다리 상판은 들어온다.
	constexpr double SkyGroundMaxRise = 600.0;
	// 위에서 보이는 바닥이 걷는 바닥인지 볼 때 내비메시를 찾는 범위 (cm).
	// 내비메시는 가장자리에서 에이전트 반지름(최대 60 cm)만큼 안쪽에만 있으므로 수평은 그보다 넓게, 수직은 좁게 본다.
	const FVector SkyGroundNavExtent(100.0, 100.0, 60.0);
	// 이웃한 샘플의 높이 차가 이보다 크면 바뀌는 위치를 좁힌다 (cm). 4번이면 1 m 간격이 약 6 cm 로 줄어든다.
	constexpr double BoundaryStepRefineHeight = 50.0;
	constexpr int32 BoundaryStepRefineIterations = 4;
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
		// 구역 색은 지도 팔레트처럼 sRGB 값으로 정해 두었다. 그대로 넣으면 선형 값으로 읽혀 색이 빠져 보이므로 바꿔 넣는다.
		Material->SetVectorParameterValue(TEXT("Color"), FLinearColor::FromSRGBColor(BoundaryColor.ToFColor(false)));
		Material->SetScalarParameterValue(TEXT("Opacity"), BoundaryOpacity);
		Component->SetMaterial(0, Material);
		Component->RegisterComponent();
		return Component;
	};
	BoundaryComponent = CreateBoundaryComponent(TEXT("BoundaryComponent"), BoundaryPlaneMesh);
	BoundaryJointComponent = CreateBoundaryComponent(TEXT("BoundaryJointComponent"), BoundaryCylinderMesh);

	FillBoundaryInstances();

	// 내비게이션 시스템이 있으면 활성 타일과 빌드 상태를 주기적으로 확인한다.
	if (FNavigationSystem::GetCurrent<UNavigationSystemV1>(GetWorld()))
	{
		BoundaryNavPollCount = 0;
		GetWorldTimerManager().SetTimer(BoundaryNavPollTimerHandle, this, &ThisClass::PollBoundaryNavigation, BoundaryNavPollInterval, true);
	}
}

void AASMapZone::PollBoundaryNavigation()
{
	UNavigationSystemV1* NavSys = FNavigationSystem::GetCurrent<UNavigationSystemV1>(GetWorld());
	if (!NavSys || ++BoundaryNavPollCount > BoundaryNavPollLimit)
	{
		GetWorldTimerManager().ClearTimer(BoundaryNavPollTimerHandle);
		return;
	}
	// 동적 생성은 빌드 중 표시가 계속 켜져 있을 수 있다. 활성 타일 수가 몇 번 연속 그대로면 다 만들어진 것으로 본다.
	int32 TileCount = 0;
	for (const ANavigationData* NavData : NavSys->NavDataSet)
	{
		if (const ARecastNavMesh* NavMesh = Cast<ARecastNavMesh>(NavData))
		{
			TileCount += NavMesh->GetNumActiveTiles();
		}
	}
	const bool bStable = TileCount > 0 && TileCount == BoundaryNavTileCount;
	BoundaryNavStablePolls = bStable ? BoundaryNavStablePolls + 1 : 0;
	BoundaryNavTileCount = TileCount;
	if (TileCount == 0 || (NavSys->IsNavigationBuildInProgress() && BoundaryNavStablePolls < BoundaryNavStablePollsRequired))
	{
		return;
	}
	// 동적 타일이 나중에 다시 생성되어도 경계선은 이 한 번만 갱신한다.
	GetWorldTimerManager().ClearTimer(BoundaryNavPollTimerHandle);
	RebuildBoundaryInstances();
}

void AASMapZone::RebuildBoundaryInstances()
{
	if (!BoundaryComponent || !BoundaryJointComponent)
	{
		return;
	}
	BoundaryComponent->ClearInstances();
	BoundaryJointComponent->ClearInstances();
	FillBoundaryInstances();
}

void AASMapZone::FillBoundaryInstances()
{
	const double ActorZ = GetActorLocation().Z;
	const double SampleSpacing = FMath::Max(25.0, static_cast<double>(BoundarySampleSpacing));
	UNavigationSystemV1* NavSys = FNavigationSystem::GetCurrent<UNavigationSystemV1>(GetWorld());
	// 맵에 에이전트별 내비메시가 여럿 있을 수 있다(플레이어, 기본). 차례로 투영해 처음 닿는 것을 쓴다.
	TArray<const ANavigationData*, TInlineAllocator<4>> NavDatas;
	if (NavSys)
	{
		for (const ANavigationData* NavData : NavSys->NavDataSet)
		{
			if (IsValid(NavData))
			{
				NavDatas.Add(NavData);
			}
		}
	}
	// 빌드 중이어도 이미 만들어진 타일에는 투영된다.
	const bool bCanUseNav = NavDatas.Num() > 0;
	int32 NavSampleCount = 0;
	const auto AboveWater = [this](const double Z)
	{
		return bBoundaryAboveWater ? FMath::Max(Z, static_cast<double>(BoundaryWaterSurfaceZ)) : Z;
	};
	const auto FindGroundHeight = [this, NavSys, &NavDatas, bCanUseNav, &AboveWater, &NavSampleCount](
		const FVector2D& Point, const double ReferenceZ, double& GroundZ)
	{
		// 위에서 내려다볼 때 처음 닿는 면이 바닥으로 표시된 면이고 그 높이에 내비메시가 있으면 그 면에 둔다 (다리 상판처럼 걷는 길).
		// 지붕·바위 아래 바닥은 위에서 먼저 막히고, 건물 사이 통로처럼 갈 수 없는 높은 바닥은 내비메시가 없어 여기서 고르지 않는다.
		if (bCanUseNav)
		{
			FHitResult SkyHit;
			FCollisionQueryParams SkyQuery(SCENE_QUERY_STAT(ASZoneBoundarySkyGround), false, this);
			const FVector SkyStart(Point.X, Point.Y, ReferenceZ + SkyGroundMaxRise + TraceStartHeight);
			const FVector SkyEnd(Point.X, Point.Y, ReferenceZ - TraceDepth);
			if (GetWorld()->LineTraceSingleByChannel(SkyHit, SkyStart, SkyEnd, ECC_Visibility, SkyQuery)
				&& SkyHit.GetComponent() && SkyHit.ImpactNormal.Z >= 0.5
				&& SkyHit.ImpactPoint.Z <= ReferenceZ + SkyGroundMaxRise
				&& FASMonsterIndicatorGroundProjection::IsTelegraphGround(*SkyHit.GetComponent()))
			{
				FNavLocation SkyNav;
				const bool bWalkable = NavDatas.ContainsByPredicate([&](const ANavigationData* NavData)
				{
					return NavSys->ProjectPointToNavigation(SkyHit.ImpactPoint, SkyNav, SkyGroundNavExtent, NavData);
				});
				if (bWalkable)
				{
					GroundZ = AboveWater(SkyHit.ImpactPoint.Z);
					return true;
				}
			}
		}

		FNavLocation NavLocation;
		bool bProjected = false;
		for (int32 Index = 0; bCanUseNav && !bProjected && Index < NavDatas.Num(); ++Index)
		{
			bProjected = NavSys->ProjectPointToNavigation(
				FVector(Point.X, Point.Y, ReferenceZ), NavLocation, FVector(NavQueryHalfWidth, NavQueryHalfWidth, NavQueryHalfHeight), NavDatas[Index]);
		}
		// 내비메시로 바닥 층을 고르고, 투영 결과를 쓸 수 없으면 바로 앞 바닥을 기준으로 삼는다.
		const double SampleZ = bProjected ? NavLocation.Location.Z + NavGroundSlack : ReferenceZ + GroundStepUp;
		FHitResult Hit;
		bool bFoundGround = FASMonsterIndicatorGroundProjection::FindTelegraphGround(
			*this, FVector(Point.X, Point.Y, SampleZ), Hit, TraceStartHeight, TraceDepth);
		if (bProjected)
		{
			const double NavZ = NavLocation.Location.Z;
			const bool bHitNearNav = bFoundGround && FMath::Abs(Hit.ImpactPoint.Z - NavZ) <= NavGroundTolerance;
			// 옆의 다리 상판처럼 떨어진 내비메시 높이를 그대로 쓰면 떠 보인다. 바로 아래 내비메시일 때만 높이로 쓴다.
			const bool bNavUnderPoint = FVector2D::DistSquared(FVector2D(NavLocation.Location), Point) <= FMath::Square(NavOnPointRadius);
			if (bHitNearNav || bNavUnderPoint)
			{
				++NavSampleCount;
				GroundZ = AboveWater(bHitNearNav ? Hit.ImpactPoint.Z : NavZ);
				return true;
			}
			bFoundGround = FASMonsterIndicatorGroundProjection::FindTelegraphGround(
				*this, FVector(Point.X, Point.Y, ReferenceZ + GroundStepUp), Hit, TraceStartHeight, TraceDepth);
		}
		if (bFoundGround)
		{
			GroundZ = AboveWater(Hit.ImpactPoint.Z);
			return true;
		}
		return false;
	};

	int32 SampleCount = 0;
	int32 MissedCount = 0;
	// 변 끝점의 바닥 높이. 이웃한 변과 꼭짓점 원판이 같은 높이를 쓴다.
	TMap<FVector2D, double> VertexGroundZ;
	TArray<TArray<FVector2D>> Outlines;
	for (const TArray<FVector2D>& Outline : GetAreaOutlines())
	{
		TArray<FVector2D> Vertices;
		if (ASMapShapeUtils::ComputeInsetOutline(Outline, 0.0, Vertices))
		{
			Outlines.Add(MoveTemp(Vertices));
		}
	}
	const double HalfWidth = BoundaryWidth * 0.5;
	const FVector JointScale(BoundaryWidth / 100.0, BoundaryWidth / 100.0, 0.002);
	// 피벗 위치와 무관하게 원판 윗면이 바닥 기준 높이에 오도록 보정한다.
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
			const int32 StepCount = FMath::CeilToInt32(EdgeLength / SampleSpacing);
			TArray<FVector> Samples;
			Samples.Reserve(StepCount + 1);
			int32 FirstGroundIndex = INDEX_NONE;
			const double* StartGroundZ = VertexGroundZ.Find(Start);
			const double* EndGroundZ = VertexGroundZ.Find(End);
			double PreviousGroundZ = StartGroundZ ? *StartGroundZ : ActorZ;
			for (int32 Index = 0; Index <= StepCount; ++Index)
			{
				const FVector2D Point = Index == StepCount ? End : Start + Edge * (static_cast<double>(Index) / StepCount);
				if (Index == 0 && StartGroundZ)
				{
					FirstGroundIndex = 0;
				}
				else if (Index == StepCount && EndGroundZ)
				{
					PreviousGroundZ = *EndGroundZ;
					if (FirstGroundIndex == INDEX_NONE)
					{
						FirstGroundIndex = Index;
					}
				}
				else if (!FindGroundHeight(Point, PreviousGroundZ, PreviousGroundZ))
				{
					++MissedCount;
				}
				else if (FirstGroundIndex == INDEX_NONE)
				{
					FirstGroundIndex = Index;
				}
				Samples.Emplace(Point.X, Point.Y, AboveWater(PreviousGroundZ));
			}
			SampleCount += Samples.Num();

			// 앞쪽 누락은 처음 찾은 바닥 높이로 채운다.
			for (int32 Index = 0; Index < FirstGroundIndex; ++Index)
			{
				Samples[Index].Z = Samples[FirstGroundIndex].Z;
			}
			if (FirstGroundIndex != INDEX_NONE)
			{
				if (!VertexGroundZ.Contains(Start))
				{
					VertexGroundZ.Add(Start, Samples[0].Z);
				}
				if (!VertexGroundZ.Contains(End))
				{
					VertexGroundZ.Add(End, Samples.Last().Z);
				}
			}

			// 다리 상판 가장자리처럼 이웃한 두 점 사이에서 높이가 크게 바뀌면 바뀌는 곳을 반으로 나눠 좁힌다.
			// 그대로 두면 두 점을 잇는 비스듬한 조각이 상판 밑으로 들어간다.
			for (int32 Index = 1; Index < Samples.Num(); ++Index)
			{
				const FVector Low = Samples[Index - 1];
				const FVector High = Samples[Index];
				if (FMath::Abs(High.Z - Low.Z) <= BoundaryStepRefineHeight)
				{
					continue;
				}
				FVector2D Near(Low);
				FVector2D Far(High);
				bool bSkipRefinement = false;
				for (int32 Step = 0; Step < BoundaryStepRefineIterations && !bSkipRefinement; ++Step)
				{
					const FVector2D Mid = (Near + Far) * 0.5;
					double MidZ = Low.Z;
					if (!FindGroundHeight(Mid, Low.Z, MidZ))
					{
						bSkipRefinement = true;
						break;
					}
					const double ToLow = FMath::Abs(MidZ - Low.Z);
					const double ToHigh = FMath::Abs(MidZ - High.Z);
					// 중간 높이가 나오면 끊긴 단차가 아니라 이어진 비탈이다. 비탈은 계단으로 만들지 않는다.
					bSkipRefinement = FMath::Min(ToLow, ToHigh) > FMath::Abs(High.Z - Low.Z) * 0.25;
					(ToLow <= ToHigh ? Near : Far) = Mid;
				}
				if (bSkipRefinement)
				{
					continue;
				}
				Samples.Insert(FVector(Far.X, Far.Y, High.Z), Index);
				Samples.Insert(FVector(Near.X, Near.Y, Low.Z), Index);
				Index += 2;
			}

			const double Yaw = FMath::RadiansToDegrees(FMath::Atan2(Edge.Y, Edge.X));
			const int32 SegmentCount = Samples.Num() - 1;
			for (int32 RunStart = 0; RunStart < SegmentCount;)
			{
				int32 RunEnd = RunStart + 1;
				while (RunEnd < SegmentCount)
				{
					const FVector& CandidateEnd = Samples[RunEnd + 1];
					bool bFits = true;
					for (int32 Index = RunStart + 1; Index <= RunEnd; ++Index)
					{
						const FVector Closest = FMath::ClosestPointOnSegment(Samples[Index], Samples[RunStart], CandidateEnd);
						if (FVector::DistSquared(Samples[Index], Closest) > FMath::Square(BoundaryRunTolerance))
						{
							bFits = false;
							break;
						}
					}
					if (!bFits)
					{
						break;
					}
					++RunEnd;
				}

				const FVector Delta = Samples[RunEnd] - Samples[RunStart];
				const double Pitch = FMath::RadiansToDegrees(FMath::Atan2(Delta.Z, Delta.Size2D()));
				FVector Location = Samples[RunStart] + Delta * 0.5;
				Location.Z += BoundaryHeight;
				const FVector Scale(Delta.Size() / 100.0, BoundaryWidth / 100.0, 1.0);
				BoundaryComponent->AddInstance(FTransform(FRotator(Pitch, Yaw, 0.0), Location, Scale));
				RunStart = RunEnd;
			}
		}
		for (const FVector2D& Vertex : JointVertices)
		{
			double GroundZ = AboveWater(ActorZ);
			if (const double* VertexZ = VertexGroundZ.Find(Vertex))
			{
				GroundZ = *VertexZ;
			}
			else
			{
				FindGroundHeight(Vertex, ActorZ, GroundZ);
			}
			const FVector JointLocation(Vertex.X, Vertex.Y, GroundZ + BoundaryHeight - JointTopOffset);
			BoundaryJointComponent->AddInstance(FTransform(FRotator::ZeroRotator, JointLocation, JointScale));
		}
	}

	UE_LOG(LogApocalypseSurvival, Verbose, TEXT("Zone '%s': boundary ribbons=%d, samples=%d, missed=%d, nav=%d."),
		*ZoneId.ToString(), BoundaryComponent->GetInstanceCount(), SampleCount, MissedCount, NavSampleCount);
}

void AASMapZone::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	GetWorldTimerManager().ClearTimer(BoundaryNavPollTimerHandle);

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
