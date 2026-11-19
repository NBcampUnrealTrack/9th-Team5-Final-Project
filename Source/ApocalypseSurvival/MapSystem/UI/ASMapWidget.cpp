#include "MapSystem/UI/ASMapWidget.h"

#include "ProfilingDebugging/CpuProfilerTrace.h"
#include "Characters/Enemy/ASMonsterCharacter.h"
#include "Core/Framework/ASGameState.h"
#include "Engine/Texture2D.h"
#include "Engine/World.h"
#include "Fonts/FontMeasure.h"
#include "Framework/Application/SlateApplication.h"
#include "GameFramework/GameStateBase.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/PlayerState.h"
#include "MapSystem/Shared/ASMapAbilityUtils.h"
#include "MapSystem/Shared/ASMapCoords.h"
#include "MapSystem/Shared/ASMapShapeUtils.h"
#include "MapSystem/UI/ASMapViewModelSubsystem.h"
#include "MapSystem/Zone/ASMapDefinition.h"
#include "MapSystem/Zone/ASMapFunctionLibrary.h"
#include "MapSystem/Zone/ASMapStateComponent.h"
#include "MapSystem/Zone/ASMapWorldSubsystem.h"
#include "MapSystem/Vision/ASFogOfWarManager.h"
#include "MapSystem/Vision/ASVisibilityComponent.h"
#include "MapSystem/Vision/ASVisionFunctionLibrary.h"
#include "MapSystem/Vision/ASVisionWorldSubsystem.h"
#include "MapSystem/Zone/ASMapZone.h"
#include "Rendering/DrawElements.h"
#include "Rendering/RenderingCommon.h"
#include "Rendering/SlateRenderer.h"
#include "Styling/CoreStyle.h"

#define LOCTEXT_NAMESPACE "ASMapWidget"

namespace ASMapWidgetPrivate
{
	// MinimapViewRadius / MinimapZoomRadii의 ClampMin과 일치해야 한다.
	constexpr float MinMinimapViewRadius = 500.0f;

	bool StepMinimapZoom(const TArray<float>& Radii, float& ViewRadius, bool bZoomIn)
	{
		float NextRadius = ViewRadius;
		bool bFound = false;
		for (const float Radius : Radii)
		{
			if (Radius < MinMinimapViewRadius)
			{
				continue;
			}

			if ((bZoomIn ? Radius < ViewRadius : Radius > ViewRadius)
				&& (!bFound || (bZoomIn ? Radius > NextRadius : Radius < NextRadius)))
			{
				NextRadius = Radius;
				bFound = true;
			}
		}

		if (bFound)
		{
			ViewRadius = NextRadius;
		}
		return bFound;
	}

	FPaintGeometry MakeGeometry(const FGeometry& Geometry, const FVector2D& Position, const FVector2D& Size)
	{
		return Geometry.ToPaintGeometry(
			FVector2f(static_cast<float>(Size.X), static_cast<float>(Size.Y)),
			FSlateLayoutTransform(FVector2f(static_cast<float>(Position.X), static_cast<float>(Position.Y))));
	}

	void DrawRect(
		FSlateWindowElementList& Out,
		int32 Layer,
		const FGeometry& Geometry,
		const FSlateBrush* Brush,
		const FVector2D& Position,
		const FVector2D& Size,
		const FLinearColor& Color)
	{
		if (Size.X <= 0.0 || Size.Y <= 0.0)
		{
			return;
		}

		FSlateDrawElement::MakeBox(Out, Layer, MakeGeometry(Geometry, Position, Size), Brush, ESlateDrawEffect::None, Color);
	}

	void DrawTriangle(
		FSlateWindowElementList& Out,
		int32 Layer,
		const FGeometry& Geometry,
		const FSlateResourceHandle& ResourceHandle,
		const FVector2D& P0,
		const FVector2D& P1,
		const FVector2D& P2,
		const FLinearColor& Color)
	{
		const FVector2D Points[] = { P0, P1, P2 };
		const FColor VertexColor = Color.ToFColor(true);
		TArray<FSlateVertex> Vertices;
		Vertices.Reserve(3);
		for (const FVector2D& Point : Points)
		{
			Vertices.Add(FSlateVertex::Make<ESlateVertexRounding::Disabled>(
				Geometry.GetAccumulatedRenderTransform(),
				FVector2f(static_cast<float>(Point.X), static_cast<float>(Point.Y)),
				FVector2f(0.5f, 0.5f), VertexColor));
		}
		const TArray<SlateIndex> Indices = { 0, 1, 2 };
		FSlateDrawElement::MakeCustomVerts(Out, Layer, ResourceHandle, Vertices, Indices, nullptr, 0, 0);
	}

	void DrawCenteredText(
		FSlateWindowElementList& Out,
		int32 Layer,
		const FGeometry& Geometry,
		const FText& Text,
		const FSlateFontInfo& Font,
		const FVector2D& TextSize,
		const FVector2D& Center,
		const FLinearColor& Color)
	{
		FSlateDrawElement::MakeText(
			Out,
			Layer,
			MakeGeometry(Geometry, Center - TextSize * 0.5, TextSize),
			Text,
			Font,
			ESlateDrawEffect::None,
			Color);
	}
}

UASMapWidget::UASMapWidget(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer)
{
	// 미니맵이 마우스 휠 이벤트를 받도록 한다.
	SetVisibilityInternal(ESlateVisibility::Visible);
}

TArray<FVector> UASMapWidget::GetMassEnemyMarkerLocations() const
{
	UASMapViewModelSubsystem* Subsystem = UASMapViewModelSubsystem::Get(this);
	return Subsystem ? Subsystem->GetMarkerData().MassEnemyMarkerLocations : TArray<FVector>();
}

TArray<FVector> UASMapWidget::GetLootChestMarkerLocations() const
{
	UASMapViewModelSubsystem* Subsystem = UASMapViewModelSubsystem::Get(this);
	return Subsystem ? Subsystem->GetMarkerData().LootChestMarkerLocations : TArray<FVector>();
}

TArray<FVector> UASMapWidget::GetQuestMarkerLocations() const
{
	UASMapViewModelSubsystem* Subsystem = UASMapViewModelSubsystem::Get(this);
	return Subsystem ? Subsystem->GetMarkerData().QuestMarkerLocations : TArray<FVector>();
}

TArray<FVector> UASMapWidget::GetCampMarkerLocations() const
{
	TArray<FVector> Locations;
	if (UASMapViewModelSubsystem* Subsystem = UASMapViewModelSubsystem::Get(this))
	{
		for (const UASMapViewModelSubsystem::FCampMarker& Marker : Subsystem->GetMarkerData().CampMarkers)
		{
			Locations.Add(Marker.Location);
		}
	}
	return Locations;
}

TArray<float> UASMapWidget::GetCampMarkerRespawnSeconds() const
{
	TArray<float> Seconds;
	if (UASMapViewModelSubsystem* Subsystem = UASMapViewModelSubsystem::Get(this))
	{
		for (const UASMapViewModelSubsystem::FCampMarker& Marker : Subsystem->GetMarkerData().CampMarkers)
		{
			Seconds.Add(Marker.RespawnRemainingSeconds);
		}
	}
	return Seconds;
}

bool UASMapWidget::ZoomMinimapIn()
{
	return ASMapWidgetPrivate::StepMinimapZoom(MinimapZoomRadii, MinimapViewRadius, true);
}

bool UASMapWidget::ZoomMinimapOut()
{
	return ASMapWidgetPrivate::StepMinimapZoom(MinimapZoomRadii, MinimapViewRadius, false);
}

FReply UASMapWidget::NativeOnMouseWheel(const FGeometry& InGeometry, const FPointerEvent& InMouseEvent)
{
	if (Mode != EASMapWidgetMode::Minimap)
	{
		return Super::NativeOnMouseWheel(InGeometry, InMouseEvent);
	}

	const float WheelDelta = InMouseEvent.GetWheelDelta();
	if (WheelDelta > 0.0f)
	{
		ZoomMinimapIn();
	}
	else if (WheelDelta < 0.0f)
	{
		ZoomMinimapOut();
	}
	return FReply::Handled();
}

FReply UASMapWidget::NativeOnMouseButtonDown(const FGeometry& InGeometry, const FPointerEvent& InMouseEvent)
{
	// 확장 맵 위의 클릭이 이동·공격으로 전달되지 않게 한다.
	if (Mode == EASMapWidgetMode::Expanded)
	{
		return FReply::Handled();
	}
	return Super::NativeOnMouseButtonDown(InGeometry, InMouseEvent);
}

FReply UASMapWidget::NativeOnMouseButtonDoubleClick(const FGeometry& InGeometry, const FPointerEvent& InMouseEvent)
{
	if (Mode == EASMapWidgetMode::Expanded)
	{
		return FReply::Handled();
	}
	return Super::NativeOnMouseButtonDoubleClick(InGeometry, InMouseEvent);
}

void UASMapWidget::NativeConstruct()
{
	Super::NativeConstruct();
	SetClipping(EWidgetClipping::ClipToBounds);
}

void UASMapWidget::NativeTick(const FGeometry& MyGeometry, float InDeltaTime)
{
	Super::NativeTick(MyGeometry, InDeltaTime);

	// NativePaint가 const이므로 브러시 리소스를 여기서 할당한다.
	const UASMapDefinition* Definition = UASMapFunctionLibrary::GetMapDefinition(this);
	UTexture2D* MapTexture = Definition ? Definition->MapTexture.Get() : nullptr;
	if (MapTextureBrush.GetResourceObject() != MapTexture)
	{
		MapTextureBrush.SetResourceObject(MapTexture);
		if (MapTexture)
		{
			MapTextureBrush.ImageSize = FVector2D(MapTexture->GetSizeX(), MapTexture->GetSizeY());
		}
	}

	const UASVisionWorldSubsystem* Subsystem = UASVisionWorldSubsystem::Get(this);
	const AASFogOfWarManager* FogManager = Subsystem ? Subsystem->GetFogOfWarManager() : nullptr;
	UTexture2D* FogTexture = FogManager ? FogManager->GetFogTexture() : nullptr;
	if (FogBrush.GetResourceObject() != FogTexture)
	{
		FogBrush.SetResourceObject(FogTexture);
		if (FogTexture)
		{
			FogBrush.ImageSize = FVector2D(FogTexture->GetSizeX(), FogTexture->GetSizeY());
		}
	}
}

bool UASMapWidget::ComputeView(const FVector2D& LocalSize, const UASMapDefinition* Definition, FMapView& OutView) const
{
	if (!Definition || LocalSize.X <= 1.0 || LocalSize.Y <= 1.0)
	{
		return false;
	}

	const FVector2D WorldSize = Definition->GetMapWorldSize();

	if (Mode == EASMapWidgetMode::Minimap)
	{
		FVector2D CenterUV(0.5, 0.5);
		if (const APawn* Pawn = UASMapFunctionLibrary::GetLocalPlayerPawn(this))
		{
			CenterUV = Definition->WorldToMapUV(Pawn->GetActorLocation());
		}

		const FVector2D HalfUV = ASMapCoords::WorldExtentToUV(MinimapViewRadius, WorldSize);
		const double WidgetAspect = LocalSize.X / LocalSize.Y;
		OutView.UVMin = CenterUV - FVector2D(HalfUV.X * WidgetAspect, HalfUV.Y);
		OutView.UVMax = CenterUV + FVector2D(HalfUV.X * WidgetAspect, HalfUV.Y);
		OutView.Position = FVector2D::ZeroVector;
		OutView.Size = LocalSize;
		return true;
	}

	// 확장 맵: 월드 비율을 유지하며 전체 맵을 맞춘다.
	const double MapAspect = WorldSize.Y / WorldSize.X;
	FVector2D Size = LocalSize;
	if (LocalSize.X / LocalSize.Y > MapAspect)
	{
		Size.X = LocalSize.Y * MapAspect;
	}
	else
	{
		Size.Y = LocalSize.X / MapAspect;
	}

	OutView.UVMin = FVector2D::ZeroVector;
	OutView.UVMax = FVector2D::UnitVector;
	OutView.Position = (LocalSize - Size) * 0.5;
	OutView.Size = Size;
	return true;
}

FLinearColor UASMapWidget::GetMarkerColor(uint8 MarkerType) const
{
	switch (static_cast<EASMapMarkerType>(MarkerType))
	{
	case EASMapMarkerType::Elite:
		return EliteColor;
	case EASMapMarkerType::Objective:
		return ObjectiveColor;
	case EASMapMarkerType::Interactable:
		return InteractableColor;
	default:
		return EnemyColor;
	}
}

UASMapWidget::FZoneAreaCache& UASMapWidget::GetCachedZoneArea(const AASMapZone* Zone) const
{
	const bool bNewEntry = !ZoneAreaCache.Contains(TWeakObjectPtr<const AASMapZone>(Zone));
	FZoneAreaCache& Cache = ZoneAreaCache.FindOrAdd(TWeakObjectPtr<const AASMapZone>(Zone));
	if (bNewEntry)
	{
		const TArray<TArray<FVector2D>>& Outlines = Zone->GetAreaOutlines();
		Cache.WorldTriangles.Reset(Outlines.Num());
		TArray<TArray<FVector2D>> ValidOutlines;
		for (const TArray<FVector2D>& Outline : Outlines)
		{
			TArray<FVector2D>& Triangles = Cache.WorldTriangles.AddDefaulted_GetRef();
			FString Error;
			if (ASMapShapeUtils::ValidatePolygon(Outline, Error))
			{
				ASMapShapeUtils::TriangulatePolygon(Outline, Triangles);
				ValidOutlines.Add(Outline);
			}
		}
		// 월드의 경계 리본과 같이 도형 합집합의 바깥 구간만 경계선으로 쓴다.
		Cache.WorldBorderSegments.Reset();
		for (int32 OutlineIndex = 0; OutlineIndex < ValidOutlines.Num(); ++OutlineIndex)
		{
			const TArray<FVector2D>& Outline = ValidOutlines[OutlineIndex];
			for (const ASMapShapeUtils::FBoundarySegment& Segment : ASMapShapeUtils::CollectUnionBoundarySegments(ValidOutlines, OutlineIndex))
			{
				const FVector2D& EdgeStart = Outline[Segment.EdgeIndex];
				const FVector2D& EdgeEnd = Outline[(Segment.EdgeIndex + 1) % Outline.Num()];
				Cache.WorldBorderSegments.Add(FMath::Lerp(EdgeStart, EdgeEnd, Segment.StartAlpha));
				Cache.WorldBorderSegments.Add(FMath::Lerp(EdgeStart, EdgeEnd, Segment.EndAlpha));
			}
		}
	}
	return Cache;
}

struct UASMapWidget::FPaintContext
{
	const FGeometry& Geometry;
	FSlateWindowElementList& Out;
	const FMapView& View;
	const UASMapDefinition& Definition;
	FLinearColor ColorAndOpacityTint;
	FSlateFontInfo Font;
	/** Slate가 초기화되지 않으면 사용자 정점(구역 채우기, 화살표)을 그릴 수 없다. */
	bool bCanDrawCustomVerts;
	FSlateResourceHandle SolidResource;

	FVector2D WorldToLocal(const FVector& Location) const
	{
		return View.UVToLocal(Definition.WorldToMapUV(Location));
	}
};

int32 UASMapWidget::NativePaint(
	const FPaintArgs& Args,
	const FGeometry& AllottedGeometry,
	const FSlateRect& MyCullingRect,
	FSlateWindowElementList& OutDrawElements,
	int32 LayerId,
	const FWidgetStyle& InWidgetStyle,
	bool bParentEnabled) const
{
	using namespace ASMapWidgetPrivate;
	TRACE_CPUPROFILER_EVENT_SCOPE(ASMapWidget_Paint);

	int32 Layer = Super::NativePaint(Args, AllottedGeometry, MyCullingRect, OutDrawElements, LayerId, InWidgetStyle, bParentEnabled);
	const FLinearColor ColorAndOpacityTint = InWidgetStyle.GetColorAndOpacityTint() * GetColorAndOpacity();

	const FVector2D LocalSize = FVector2D(AllottedGeometry.GetLocalSize());
	const UASMapDefinition* Definition = UASMapFunctionLibrary::GetMapDefinition(this);
	const UASMapStateComponent* MapState = UASMapFunctionLibrary::GetMapStateComponent(this);
	const UASMapWorldSubsystem* Subsystem = UASMapWorldSubsystem::Get(this);
	const UASVisionWorldSubsystem* VisionSubsystem = UASVisionWorldSubsystem::Get(this);
	const UWorld* World = GetWorld();

	DrawRect(OutDrawElements, ++Layer, AllottedGeometry, &SolidBrush, FVector2D::ZeroVector, LocalSize, BackgroundColor * ColorAndOpacityTint);

	FMapView View;
	if (!ComputeView(LocalSize, Definition, View) || !MapState || !Subsystem || !VisionSubsystem || !World)
	{
		return Layer;
	}

	const bool bCanDrawCustomVerts = FSlateApplication::IsInitialized();
	const FPaintContext Context{
		AllottedGeometry,
		OutDrawElements,
		View,
		*Definition,
		ColorAndOpacityTint,
		LabelFont.HasValidFont() ? LabelFont : FCoreStyle::GetDefaultFontStyle("Bold", 9),
		bCanDrawCustomVerts,
		bCanDrawCustomVerts ? FSlateApplication::Get().GetRenderer()->GetResourceHandle(SolidBrush) : FSlateResourceHandle()};
	const FVector2D MapTopLeft = View.UVToLocal(FVector2D::ZeroVector);
	const FVector2D MapSize = View.UVToLocal(FVector2D::UnitVector) - MapTopLeft;

	// 1. 배경 이미지.
	if (MapTextureBrush.GetResourceObject())
	{
		DrawRect(OutDrawElements, ++Layer, AllottedGeometry, &MapTextureBrush, MapTopLeft, MapSize, ColorAndOpacityTint);
	}

	// 2. 전장의 안개는 지형만 어둡게 한다. 구역 상태는 공유 맵 데이터이므로 그 위에서 읽을 수 있다.
	const AASFogOfWarManager* FogManager = VisionSubsystem->GetFogOfWarManager();
	const UASVisionDefinition* VisionDefinition = FogManager ? FogManager->GetVisionDefinition() : nullptr;
	if (bShowFog && VisionDefinition && FogBrush.GetResourceObject())
	{
		DrawRect(OutDrawElements, ++Layer, AllottedGeometry, &FogBrush, MapTopLeft, MapSize, FLinearColor(0, 0, 0, 1) * ColorAndOpacityTint);
	}

	// 3. 구역: 공유 위험도 채우기, 경계선, 구역 액터의 이름.
	const int32 FillLayer = ++Layer;
	const int32 BorderLayer = ++Layer;
	++Layer; // BorderLayer + 1: 예고 구역 경계선은 이웃 구역 경계선 위에 그린다.
	const int32 LabelLayer = ++Layer;
	DrawZones(Context, *MapState, *Subsystem, FillLayer, BorderLayer, LabelLayer);

	// 4. 모든 요소 위에 마커를 표시한다. 적은 안개 텍스처가 아닌 팀 시야로 필터링한다.
	const UASMapViewModelSubsystem::FMarkerData EmptyMarkerData;
	UASMapViewModelSubsystem* ViewModelSubsystem = UASMapViewModelSubsystem::Get(this);
	const UASMapViewModelSubsystem::FMarkerData& MarkerData = ViewModelSubsystem ? ViewModelSubsystem->GetMarkerData() : EmptyMarkerData;
	Layer = LabelLayer + 1;
	DrawCampMarkers(Context, Layer);
	Layer += 3;
	DrawLocationMarkers(Context, MarkerData.LootChestMarkerLocations, InteractableColor, Layer);
	++Layer;
	DrawVisibilityMarkers(Context, *VisionSubsystem, Layer);
	DrawLocationMarkers(Context, MarkerData.MassEnemyMarkerLocations, EnemyColor, Layer);
	DrawQuestMarkers(Context, ++Layer);
	DrawPlayers(Context, *World, Layer + 2);
	return Layer + 5;
}

void UASMapWidget::DrawZones(const FPaintContext& Context, const UASMapStateComponent& MapState, const UASMapWorldSubsystem& Subsystem,
	int32 FillLayer, int32 BorderLayer, int32 LabelLayer) const
{
	using namespace ASMapWidgetPrivate;

	const TArray<AASMapZone*>& Zones = Subsystem.GetZones();
	for (auto It = ZoneAreaCache.CreateIterator(); It; ++It)
	{
		if (!It.Key().IsValid() || !Zones.Contains(It.Key().Get()))
		{
			It.RemoveCurrent();
		}
	}

	const FASMapStateSnapshot& Snapshot = MapState.GetSnapshot();
	const float Pulse = Context.bCanDrawCustomVerts
		? static_cast<float>(0.5 + 0.5 * FMath::Sin(UE_DOUBLE_TWO_PI * FSlateApplication::Get().GetCurrentTime()
			/ FMath::Max(PendingRisePulseSeconds, 0.1f)))
		: 1.0f;
	for (const AASMapZone* Zone : Zones)
	{
		const FASZoneRuntimeState* State = Snapshot.FindZone(Zone->GetZoneId());
		const int32 Danger = State ? State->DangerLevel : ASMap::MinDangerLevel;
		const bool bRisePending = State && State->bDangerRisePending;
		const FLinearColor DangerColor = Context.Definition.GetDangerColor(Danger);

		FZoneAreaCache& Area = GetCachedZoneArea(Zone);
		FLinearColor Fill = bRisePending
			? FMath::Lerp(DangerColor, Context.Definition.GetDangerColor(Danger + 1), Pulse)
			: DangerColor;
		Fill.A = ZoneFillOpacity;
		const FColor VertexColor = (Fill * Context.ColorAndOpacityTint).ToFColor(true);
		if (Context.bCanDrawCustomVerts)
		{
			for (const TArray<FVector2D>& Triangles : Area.WorldTriangles)
			{
				if (Triangles.IsEmpty())
				{
					continue;
				}
				TArray<FSlateVertex> Vertices;
				TArray<SlateIndex> Indices;
				Vertices.Reserve(Triangles.Num());
				Indices.Reserve(Triangles.Num());
				for (int32 Index = 0; Index < Triangles.Num(); ++Index)
				{
					const FVector2D Local = Context.WorldToLocal(FVector(Triangles[Index], 0.0));
					Vertices.Add(FSlateVertex::Make<ESlateVertexRounding::Disabled>(
						Context.Geometry.GetAccumulatedRenderTransform(),
						FVector2f(static_cast<float>(Local.X), static_cast<float>(Local.Y)),
						FVector2f(0.5f, 0.5f), VertexColor));
					Indices.Add(static_cast<SlateIndex>(Index));
				}
				FSlateDrawElement::MakeCustomVerts(Context.Out, FillLayer, Context.SolidResource,
					Vertices, Indices, nullptr, 0, 0);
			}
		}

		if (ZoneBorderThickness > 0.0f && ZoneBorderOpacity > 0.0f)
		{
			FLinearColor Border = bRisePending ? PendingRiseColor : DangerColor;
			// 예고 경계선은 이웃 구역 경계선을 덮도록 불투명도를 유지하고 굵기로 깜빡인다.
			Border.A = ZoneBorderOpacity;
			const float BorderThickness = bRisePending ? ZoneBorderThickness * FMath::Lerp(1.5f, 2.5f, Pulse) : ZoneBorderThickness;
			const int32 SegmentLayer = bRisePending ? BorderLayer + 1 : BorderLayer;
			for (int32 Index = 0; Index + 1 < Area.WorldBorderSegments.Num(); Index += 2)
			{
				const TArray<FVector2f> Points = {
					FVector2f(Context.WorldToLocal(FVector(Area.WorldBorderSegments[Index], 0.0))),
					FVector2f(Context.WorldToLocal(FVector(Area.WorldBorderSegments[Index + 1], 0.0))) };
				FSlateDrawElement::MakeLines(Context.Out, SegmentLayer, Context.Geometry.ToPaintGeometry(), Points,
					ESlateDrawEffect::None, Border * Context.ColorAndOpacityTint, true, BorderThickness);
			}
		}

		if (bShowZoneLabels)
		{
			const FVector2D Center = Context.WorldToLocal(Zone->GetZoneCenter());
			const FText DisplayName = Zone->GetDisplayName();
			const bool bLabelChanged = Area.DangerLevel != Danger || Area.bRisePending != bRisePending
				|| !Area.DisplayName.EqualTo(DisplayName);
			if (bLabelChanged)
			{
				Area.DangerLevel = Danger;
				Area.bRisePending = bRisePending;
				Area.DisplayName = DisplayName;
				Area.Label = bRisePending
					? FText::Format(LOCTEXT("ZoneLabelPending", "{0} [{1}→{2}]"), DisplayName, FText::AsNumber(Danger),
						FText::AsNumber(FMath::Min(Danger + 1, ASMap::MaxDangerLevel)))
					: FText::Format(LOCTEXT("ZoneLabel", "{0} [{1}]"), DisplayName, FText::AsNumber(Danger));
			}
			if (bLabelChanged || !Area.Font.IsIdenticalTo(Context.Font))
			{
				Area.Font = Context.Font;
				Area.LabelSize = Context.bCanDrawCustomVerts
					? FVector2D(FSlateApplication::Get().GetRenderer()->GetFontMeasureService()->Measure(Area.Label, Context.Font))
					: FVector2D(120.0, 16.0);
			}

			DrawCenteredText(Context.Out, LabelLayer, Context.Geometry, Area.Label, Context.Font, Area.LabelSize, Center, Context.ColorAndOpacityTint);
		}
	}
}

void UASMapWidget::DrawVisibilityMarkers(const FPaintContext& Context, const UASVisionWorldSubsystem& VisionSubsystem, int32 Layer) const
{
	using namespace ASMapWidgetPrivate;

	const int32 LocalTeam = UASVisionFunctionLibrary::GetLocalTeamId(this);
	for (const UASVisibilityComponent* Target : VisionSubsystem.GetVisibilityTargets())
	{
		const AActor* Owner = Target->GetOwner();
		if (!Owner || !Target->ShouldShowOnMap() || !Target->IsVisibleToTeam(LocalTeam))
		{
			continue;
		}

		if (const AASMonsterCharacter* Monster = Cast<AASMonsterCharacter>(Owner); Monster && Monster->IsDead())
		{
			continue;
		}

		const FVector2D Position = Context.WorldToLocal(Owner->GetActorLocation());
		const FVector2D Size(MarkerSize, MarkerSize);
		DrawRect(Context.Out, Layer, Context.Geometry, &SolidBrush, Position - Size * 0.5, Size,
			GetMarkerColor(static_cast<uint8>(Target->GetMarkerType())) * Context.ColorAndOpacityTint);
	}
}

void UASMapWidget::DrawLocationMarkers(const FPaintContext& Context, const TArray<FVector>& Locations, const FLinearColor& Color, int32 Layer) const
{
	using namespace ASMapWidgetPrivate;

	const FVector2D Size(MarkerSize, MarkerSize);
	for (const FVector& Location : Locations)
	{
		const FVector2D Position = Context.WorldToLocal(Location);
		DrawRect(Context.Out, Layer, Context.Geometry, &SolidBrush, Position - Size * 0.5, Size, Color * Context.ColorAndOpacityTint);
	}
}

void UASMapWidget::DrawQuestMarkers(const FPaintContext& Context, int32 Layer) const
{
	const float Size = FMath::Max(2.0f, QuestMarkerSize);
	for (const FVector& Location : GetQuestMarkerLocations())
	{
		const FVector2D Position = Context.WorldToLocal(Location);
		// Both map modes share this layer: a small fixed-size yellow mark with a dark outline.
		ASMapWidgetPrivate::DrawRect(Context.Out, Layer, Context.Geometry, &SolidBrush,
			Position - FVector2D(Size + 2.0f) * 0.5, FVector2D(Size + 2.0f), FLinearColor(0, 0, 0, 0.85f) * Context.ColorAndOpacityTint);
		ASMapWidgetPrivate::DrawRect(Context.Out, Layer + 1, Context.Geometry, &SolidBrush,
			Position - FVector2D(Size) * 0.5, FVector2D(Size), QuestMarkerColor * Context.ColorAndOpacityTint);
	}
}

void UASMapWidget::DrawCampMarkers(const FPaintContext& Context, int32 Layer) const
{
	using namespace ASMapWidgetPrivate;

	UASMapViewModelSubsystem* Subsystem = UASMapViewModelSubsystem::Get(this);
	if (!Subsystem)
	{
		return;
	}
	const float Half = MarkerSize * 0.75f;
	const FLinearColor OutlineColor = FLinearColor(0.0f, 0.0f, 0.0f, 0.8f) * Context.ColorAndOpacityTint;
	// 밤에는 캠프가 다시 나오지 않으므로 웨이브 마커를 가리지 않도록 남은 시간을 숨긴다.
	const AASGameState* GameState = GetWorld() ? GetWorld()->GetGameState<AASGameState>() : nullptr;
	const bool bShowRespawnTime = !GameState || GameState->GetCurrentPhase() != EGamePhase::Night;
	for (const UASMapViewModelSubsystem::FCampMarker& Marker : Subsystem->GetMarkerData().CampMarkers)
	{
		const FVector2D Position = Context.WorldToLocal(Marker.Location);
		const bool bCleared = Marker.RespawnRemainingSeconds >= 0.0f;
		const FLinearColor Color = (bCleared ? ClearedCampColor : CampColor) * Context.ColorAndOpacityTint;
		if (Context.bCanDrawCustomVerts)
		{
			// 사각형 마커(상자·적)와 구분되도록 테두리가 있는 마름모로 그린다.
			const auto DrawDiamond = [&Context, &Position](float Radius, const FLinearColor& DrawColor, int32 DrawLayer)
			{
				const FVector2D Up(0.0, -Radius);
				const FVector2D Right(Radius, 0.0);
				DrawTriangle(Context.Out, DrawLayer, Context.Geometry, Context.SolidResource, Position + Up, Position + Right, Position - Up, DrawColor);
				DrawTriangle(Context.Out, DrawLayer, Context.Geometry, Context.SolidResource, Position + Up, Position - Right, Position - Up, DrawColor);
			};
			DrawDiamond(Half + 1.5f, OutlineColor, Layer);
			DrawDiamond(Half, Color, Layer + 1);
		}
		else
		{
			DrawRect(Context.Out, Layer + 1, Context.Geometry, &SolidBrush, Position - FVector2D(Half, Half), FVector2D(Half, Half) * 2.0, Color);
		}

		const int32 Seconds = FMath::CeilToInt(Marker.RespawnRemainingSeconds);
		if (!bCleared || Seconds <= 0 || !bShowRespawnTime)
		{
			continue;
		}
		const FText Text = FText::AsNumber(Seconds);
		const FVector2D TextSize = Context.bCanDrawCustomVerts
			? FVector2D(FSlateApplication::Get().GetRenderer()->GetFontMeasureService()->Measure(Text, Context.Font))
			: FVector2D(24.0, 12.0);
		DrawCenteredText(Context.Out, Layer + 2, Context.Geometry, Text, Context.Font, TextSize,
			Position - FVector2D(0.0, Half + 2.0 + TextSize.Y * 0.5), FLinearColor::White * Context.ColorAndOpacityTint);
	}
}

void UASMapWidget::DrawPlayers(const FPaintContext& Context, const UWorld& World, int32 Layer) const
{
	using namespace ASMapWidgetPrivate;

	const AGameStateBase* GameState = World.GetGameState();
	if (!GameState)
	{
		return;
	}

	const APawn* LocalPawn = UASMapFunctionLibrary::GetLocalPlayerPawn(this);
	for (const APlayerState* PlayerState : GameState->PlayerArray)
	{
		const APawn* Pawn = PlayerState ? PlayerState->GetPawn() : nullptr;
		if (!IsValid(Pawn))
		{
			continue;
		}

		if (ASMapAbilityUtils::HasDeadTag(Pawn))
		{
			if (DeadPlayerColor.A > 0.0f)
			{
				const FVector2D Position = Context.WorldToLocal(Pawn->GetActorLocation());
				const FVector2D Size(MarkerSize, MarkerSize);
				DrawRect(Context.Out, Layer, Context.Geometry, &SolidBrush,
					Position - Size * 0.5, Size, DeadPlayerColor * Context.ColorAndOpacityTint);
			}
			continue;
		}

		const bool bLocal = Pawn == LocalPawn;
		const float Size = bLocal ? MarkerSize * 1.6f : MarkerSize * 1.2f;
		const FVector2D Position = Context.WorldToLocal(Pawn->GetActorLocation());
		const int32 MarkerLayer = Layer + (bLocal ? 2 : 1);
		const FLinearColor Color = (bLocal ? LocalPlayerColor : AllyColor) * Context.ColorAndOpacityTint;
		if (!Context.bCanDrawCustomVerts)
		{
			DrawRect(Context.Out, MarkerLayer, Context.Geometry, &SolidBrush,
				Position - FVector2D(Size, Size) * 0.5, FVector2D(Size, Size), Color);
			continue;
		}

		FVector Forward = Pawn->GetActorForwardVector();
		Forward.Z = 0.0;
		FVector2D Direction = Context.WorldToLocal(Pawn->GetActorLocation() + Forward * 100.0) - Position;
		if (!Direction.Normalize())
		{
			Direction = FVector2D(0.0, -1.0);
		}
		const FVector2D HalfLength = Direction * (Size * 0.5);
		const FVector2D HalfWidth = FVector2D(-Direction.Y, Direction.X) * (Size * 0.4);
		DrawTriangle(Context.Out, MarkerLayer, Context.Geometry, Context.SolidResource,
			Position + HalfLength, Position - HalfLength + HalfWidth, Position - HalfLength - HalfWidth, Color);
	}
}

#undef LOCTEXT_NAMESPACE
