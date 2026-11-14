#include "MapSystem/Debug/ASZoneSpawnPointDebugComponent.h"

#include "MapSystem/Zone/ASMapZone.h"

#if WITH_EDITOR
#include "Engine/DataTable.h"
#include "Engine/World.h"
#include "MapSystem/Spawn/ASSpawnTypes.h"
#endif

#if WITH_EDITOR
namespace ASZoneSpawnPointDebugPrivate
{
	constexpr float PointRadius = 40.0f;
	constexpr float PointArrowLength = 120.0f;
	constexpr float PointArrowHeadSize = 20.0f;
	constexpr float CampPoleHeight = 400.0f;
	constexpr float ChestPoleHeight = 200.0f;
	constexpr float ProblemLabelOffset = 80.0f;
	const FVector CampBoxExtent(100.0, 100.0, 60.0);
	const FVector ChestBoxExtent(60.0, 40.0, 30.0);
	const FColor ChestGroupColors[] =
	{
		FColor::Cyan, FColor(0, 128, 255), FColor::Magenta, FColor(160, 90, 255), FColor::Yellow, FColor::White
	};

	class FZoneSpawnPointSceneProxy : public FDebugRenderSceneProxy
	{
	public:
		FZoneSpawnPointSceneProxy(const UASZoneSpawnPointDebugComponent* Component, const AASMapZone* Zone)
			: FDebugRenderSceneProxy(Component)
		{
			// 기본 delegate helper가 이 이름을 복사해 에디터 텍스트 그리기를 등록한다.
			ViewFlagName = TEXT("Editor");
			ViewFlagIndex = uint32(FEngineShowFlags::FindIndexByName(TEXT("Editor")));

			const UDataTable* CampTable = Zone->GetCampTable();
			TArray<FString> Warnings;
			// 행 형식과 내용은 런타임 검증을 그대로 사용하고 경고를 출력하지 않는다.
			const bool bValidCampTable = CampTable && Zone->ValidateCampTable(Warnings);
			TSet<int32> CampRowIds;
			if (bValidCampTable)
			{
				TArray<FASZoneCampRow*> Rows;
				CampTable->GetAllRows(TEXT("ZoneSpawnPointDebug"), Rows);
				for (const FASZoneCampRow* Row : Rows)
				{
					CampRowIds.Add(Row->CampId);
				}
			}

			TSet<int32> CampIds;
			for (const FASZoneSpawnPointEntry& Point : Zone->GetSpawnPointEntries())
			{
				const FVector Location = Point.Transform.GetLocation();
				const bool bIsCamp = Point.CampId > 0;
				TArray<FString> Problems;
				if (!Zone->ContainsLocation(Location))
				{
					Problems.Add(TEXT("outside zone"));
				}
				if (bIsCamp)
				{
					if (!CampTable)
					{
						Problems.Add(TEXT("no CampTable"));
					}
					else if (!bValidCampTable)
					{
						Problems.Add(TEXT("invalid CampTable"));
					}
					else if (!CampRowIds.Contains(Point.CampId))
					{
						Problems.Add(FString::Printf(TEXT("no row for Camp %d"), Point.CampId));
					}
					if (CampIds.Contains(Point.CampId))
					{
						Problems.Add(FString::Printf(TEXT("duplicate Camp %d (ignored)"), Point.CampId));
					}
					// 영역 밖이거나 행이 없어도 첫 지점이 번호를 선점한다.
					CampIds.Add(Point.CampId);
				}
				const FColor Color = !Problems.IsEmpty() ? FColor::Red : (bIsCamp ? FColor::Orange : FColor::Green);

				if (bIsCamp)
				{
					// 표시 크기는 월드 단위로 고정하고 지점의 회전만 적용한다.
					const FTransform BoxTransform(Point.Transform.GetRotation(), Location);
					Boxes.Emplace(FBox(-CampBoxExtent, CampBoxExtent), Color, BoxTransform, WireMesh, 2.0f);

					const FVector PoleTop = Location + FVector(0.0, 0.0, CampPoleHeight);
					Lines.Emplace(Location, PoleTop, Color, 2.0f);
					// 엔진의 작은 글꼴에서 표시할 수 있도록 ASCII만 사용한다.
					Texts.Emplace(FString::Printf(TEXT("Camp %d"), Point.CampId), PoleTop, FLinearColor(Color));
				}
				else
				{
					Spheres.Emplace(PointRadius, Location, FLinearColor(Color), WireMesh);
				}

				ArrowLines.Emplace(Location, Location + Point.Transform.GetRotation().GetForwardVector() * PointArrowLength,
					Color, PointArrowHeadSize);

				if (!Problems.IsEmpty())
				{
					// 캠프 번호 위에 문제를 표시하고 일반 지점은 구 위에 표시한다.
					const FVector ProblemLabelLocation = Location + FVector(0.0, 0.0,
						(bIsCamp ? CampPoleHeight : PointRadius) + ProblemLabelOffset);
					Texts.Emplace(FString::Join(Problems, TEXT(", ")), ProblemLabelLocation, FLinearColor(FColor::Red));
				}
			}

			const UDataTable* ChestTable = Zone->GetChestTable();
			Warnings.Reset();
			const bool bValidChestTable = ChestTable && Zone->ValidateChestTable(Warnings);
			TMap<int32, FIntPoint> ChestGroupCounts;
			if (bValidChestTable)
			{
				TArray<FASZoneChestRow*> Rows;
				ChestTable->GetAllRows(TEXT("ZoneSpawnPointDebug"), Rows);
				for (const FASZoneChestRow* Row : Rows)
				{
					if (FIntPoint* Counts = ChestGroupCounts.Find(Row->GroupId))
					{
						Counts->X = FMath::Min(Counts->X, Row->MinCount);
						Counts->Y = FMath::Max(Counts->Y, Row->MaxCount);
					}
					else
					{
						ChestGroupCounts.Add(Row->GroupId, FIntPoint(Row->MinCount, Row->MaxCount));
					}
				}
			}

			for (const FASZoneChestPointEntry& Point : Zone->GetChestSpawnPointEntries())
			{
				const FVector Location = Point.Transform.GetLocation();
				TArray<FString> Problems;
				if (!Zone->ContainsLocation(Location))
				{
					Problems.Add(TEXT("outside zone"));
				}
				if (Point.GroupId < 1)
				{
					Problems.Add(TEXT("GroupId must be >= 1"));
				}
				if (!ChestTable)
				{
					Problems.Add(TEXT("no ChestTable"));
				}
				else if (!bValidChestTable)
				{
					Problems.Add(TEXT("invalid ChestTable"));
				}
				else if (!ChestGroupCounts.Contains(Point.GroupId))
				{
					Problems.Add(FString::Printf(TEXT("no row for G%d"), Point.GroupId));
				}
				const FColor Color = !Problems.IsEmpty() ? FColor::Red
					: ChestGroupColors[(Point.GroupId - 1) % UE_ARRAY_COUNT(ChestGroupColors)];

				// 월드 크기를 고정하고 상자 밑면을 지점에 맞춘다.
				const FTransform BoxTransform(Point.Transform.GetRotation(), Location + FVector(0.0, 0.0, ChestBoxExtent.Z));
				Boxes.Emplace(FBox(-ChestBoxExtent, ChestBoxExtent), Color, BoxTransform, WireMesh, 2.0f);

				const FVector PoleTop = Location + FVector(0.0, 0.0, ChestPoleHeight);
				Lines.Emplace(Location, PoleTop, Color, 2.0f);
				FString Label = FString::Printf(TEXT("Chest G%d"), Point.GroupId);
				if (const FIntPoint* Counts = ChestGroupCounts.Find(Point.GroupId))
				{
					Label += Counts->X == Counts->Y ? FString::Printf(TEXT(" x%d"), Counts->X)
						: FString::Printf(TEXT(" x%d-%d"), Counts->X, Counts->Y);
				}
				Texts.Emplace(Label, PoleTop, FLinearColor(Color));

				ArrowLines.Emplace(Location, Location + Point.Transform.GetRotation().GetForwardVector() * PointArrowLength,
					Color, PointArrowHeadSize);

				if (!Problems.IsEmpty())
				{
					const FVector ProblemLabelLocation = PoleTop + FVector(0.0, 0.0, ProblemLabelOffset);
					Texts.Emplace(FString::Join(Problems, TEXT(", ")), ProblemLabelLocation, FLinearColor(FColor::Red));
				}
			}
		}

		virtual FPrimitiveViewRelevance GetViewRelevance(const FSceneView* View) const override
		{
			FPrimitiveViewRelevance Result;
			Result.bDrawRelevance = IsShown(View) && View->Family->EngineShowFlags.Editor && !View->Family->EngineShowFlags.Game;
			Result.bDynamicRelevance = true;
			Result.bShadowRelevance = false;
			Result.bEditorPrimitiveRelevance = UseEditorCompositing(View);
			return Result;
		}
	};
}
#endif

UASZoneSpawnPointDebugComponent::UASZoneSpawnPointDebugComponent()
{
	bIsEditorOnly = true;
	SetHiddenInGame(true);
	SetCollisionEnabled(ECollisionEnabled::NoCollision);
	SetGenerateOverlapEvents(false);
	SetCanEverAffectNavigation(false);
	CastShadow = false;
	bSelectable = true;
	bUseEditorCompositing = true;
}

#if WITH_EDITOR
void UASZoneSpawnPointDebugComponent::OnRegister()
{
	Super::OnRegister();
	BindDataTableDelegates();
}

void UASZoneSpawnPointDebugComponent::OnUnregister()
{
	UnbindDataTableDelegates();
	Super::OnUnregister();
}

void UASZoneSpawnPointDebugComponent::BindDataTableDelegates()
{
	TArray<TWeakObjectPtr<UDataTable>> Tables;
	const AASMapZone* Zone = Cast<AASMapZone>(GetOwner());
	const UWorld* World = Zone ? Zone->GetWorld() : nullptr;
	if (World && !World->IsGameWorld())
	{
		if (const UDataTable* Table = Zone->GetCampTable())
		{
			Tables.AddUnique(const_cast<UDataTable*>(Table));
		}
		if (const UDataTable* Table = Zone->GetChestTable())
		{
			Tables.AddUnique(const_cast<UDataTable*>(Table));
		}
	}

	if (BoundTables == Tables)
	{
		return;
	}

	UnbindDataTableDelegates();
	BoundTables = MoveTemp(Tables);
	for (const TWeakObjectPtr<UDataTable>& Table : BoundTables)
	{
		if (UDataTable* DataTable = Table.Get())
		{
			DataTable->OnDataTableChanged().AddUObject(this, &UASZoneSpawnPointDebugComponent::OnDataTableChanged);
		}
	}
}

void UASZoneSpawnPointDebugComponent::UnbindDataTableDelegates()
{
	for (const TWeakObjectPtr<UDataTable>& Table : BoundTables)
	{
		if (UDataTable* DataTable = Table.Get())
		{
			DataTable->OnDataTableChanged().RemoveAll(this);
		}
	}
	BoundTables.Reset();
}

void UASZoneSpawnPointDebugComponent::OnDataTableChanged()
{
	UpdateBounds();
	MarkRenderStateDirty();
}
#endif

FBoxSphereBounds UASZoneSpawnPointDebugComponent::CalcBounds(const FTransform& LocalToWorld) const
{
#if WITH_EDITOR
	if (const AASMapZone* Zone = Cast<AASMapZone>(GetOwner()))
	{
		// 구역 중심이 화면 밖에 있어도 각 지점의 도형과 기둥·라벨 위치를 포함한다.
		FBox SpawnBounds(ForceInit);
		const FVector SphereExtent(ASZoneSpawnPointDebugPrivate::PointRadius);
		// 회전된 화살표 머리의 네 모서리까지 보수적으로 포함한다.
		const FVector ArrowExtent(ASZoneSpawnPointDebugPrivate::PointArrowHeadSize * 2.0f);
		const FVector LabelExtent(100.0);

		for (const FASZoneSpawnPointEntry& Point : Zone->GetSpawnPointEntries())
		{
			const FVector Location = Point.Transform.GetLocation();
			const FVector ArrowEnd = Location + Point.Transform.GetRotation().GetForwardVector() * ASZoneSpawnPointDebugPrivate::PointArrowLength;
			SpawnBounds += Location;
			SpawnBounds += FBox(ArrowEnd - ArrowExtent, ArrowEnd + ArrowExtent);

			// 문제 유무와 무관하게 추가 라벨의 기준점 주변을 보수적으로 포함한다.
			const FVector ProblemLabelLocation = Location + FVector(0.0, 0.0,
				(Point.CampId > 0 ? ASZoneSpawnPointDebugPrivate::CampPoleHeight : ASZoneSpawnPointDebugPrivate::PointRadius)
				+ ASZoneSpawnPointDebugPrivate::ProblemLabelOffset);
			SpawnBounds += FBox(ProblemLabelLocation - LabelExtent, ProblemLabelLocation + LabelExtent);

			if (Point.CampId > 0)
			{
				const FTransform BoxTransform(Point.Transform.GetRotation(), Location);
				SpawnBounds += FBox(-ASZoneSpawnPointDebugPrivate::CampBoxExtent, ASZoneSpawnPointDebugPrivate::CampBoxExtent).TransformBy(BoxTransform);

				const FVector PoleTop = Location + FVector(0.0, 0.0, ASZoneSpawnPointDebugPrivate::CampPoleHeight);
				// 기둥 끝의 라벨 기준점 주변에도 여유를 둔다.
				SpawnBounds += FBox(PoleTop - LabelExtent, PoleTop + LabelExtent);
			}
			else
			{
				SpawnBounds += FBox(Location - SphereExtent, Location + SphereExtent);
			}
		}

		for (const FASZoneChestPointEntry& Point : Zone->GetChestSpawnPointEntries())
		{
			const FVector Location = Point.Transform.GetLocation();
			const FVector ArrowEnd = Location + Point.Transform.GetRotation().GetForwardVector() * ASZoneSpawnPointDebugPrivate::PointArrowLength;
			SpawnBounds += Location;
			SpawnBounds += FBox(ArrowEnd - ArrowExtent, ArrowEnd + ArrowExtent);

			const FTransform BoxTransform(Point.Transform.GetRotation(), Location + FVector(0.0, 0.0, ASZoneSpawnPointDebugPrivate::ChestBoxExtent.Z));
			SpawnBounds += FBox(-ASZoneSpawnPointDebugPrivate::ChestBoxExtent, ASZoneSpawnPointDebugPrivate::ChestBoxExtent).TransformBy(BoxTransform);

			const FVector PoleTop = Location + FVector(0.0, 0.0, ASZoneSpawnPointDebugPrivate::ChestPoleHeight);
			SpawnBounds += FBox(PoleTop - LabelExtent, PoleTop + LabelExtent);
			const FVector ProblemLabelLocation = PoleTop + FVector(0.0, 0.0, ASZoneSpawnPointDebugPrivate::ProblemLabelOffset);
			SpawnBounds += FBox(ProblemLabelLocation - LabelExtent, ProblemLabelLocation + LabelExtent);
		}

		if (SpawnBounds.IsValid)
		{
			return FBoxSphereBounds(SpawnBounds.ExpandBy(2.0));
		}
	}
#endif
	return FBoxSphereBounds(LocalToWorld.GetLocation(), FVector(2.0), 2.0);
}

void UASZoneSpawnPointDebugComponent::OnUpdateTransform(EUpdateTransformFlags UpdateTransformFlags, ETeleportType Teleport)
{
	Super::OnUpdateTransform(UpdateTransformFlags, Teleport);
	MarkRenderStateDirty();
}

FDebugRenderSceneProxy* UASZoneSpawnPointDebugComponent::CreateDebugSceneProxy()
{
#if WITH_EDITOR
	// 구역 속성 편집으로 프록시를 다시 만들 때 테이블 교체도 반영한다.
	BindDataTableDelegates();
	if (const AASMapZone* Zone = Cast<AASMapZone>(GetOwner()))
	{
		// 텍스트 delegate도 생성되지 않도록 PIE·게임 월드에서는 프록시를 만들지 않는다.
		const UWorld* World = Zone->GetWorld();
		if (World && !World->IsGameWorld())
		{
			return new ASZoneSpawnPointDebugPrivate::FZoneSpawnPointSceneProxy(this, Zone);
		}
	}
#endif
	return nullptr;
}
