#include "MapSystem/UI/ASMapWidget.h"

#include "ProfilingDebugging/CpuProfilerTrace.h"
#include "Brushes/SlateRoundedBoxBrush.h"
#include "Camera/PlayerCameraManager.h"
#include "Characters/Enemy/ASMonsterCharacter.h"
#include "Characters/Player/Data/ASCharacterDefinition.h"
#include "Core/Framework/ASGameState.h"
#include "Core/Framework/ASPlayerCameraManager.h"
#include "Core/Framework/ASPlayerState.h"
#include "Engine/AssetManager.h"
#include "Engine/StreamableManager.h"
#include "Engine/Texture2D.h"
#include "Engine/World.h"
#include "Fonts/FontMeasure.h"
#include "Framework/Application/SlateApplication.h"
#include "Framework/Application/SlateUser.h"
#include "GameFramework/GameStateBase.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/PlayerController.h"
#include "GameFramework/PlayerState.h"
#include "MapSystem/Ping/ASPingSubsystem.h"
#include "MapSystem/Shared/ASMapAbilityUtils.h"
#include "MapSystem/Shared/ASMapCoords.h"
#include "MapSystem/Shared/ASMapShapeUtils.h"
#include "MapSystem/Spawn/ASSpawnDefinition.h"
#include "MapSystem/UI/ASMapViewModel.h"
#include "MapSystem/UI/ASMapViewModelSubsystem.h"
#include "MapSystem/UI/ASZoneHudViewModel.h"
#include "MapSystem/Zone/ASMapDefinition.h"
#include "MapSystem/Zone/ASMapFunctionLibrary.h"
#include "MapSystem/Zone/ASMapStateComponent.h"
#include "MapSystem/Zone/ASMapWorldSubsystem.h"
#include "MapSystem/Vision/ASFogOfWarManager.h"
#include "MapSystem/Vision/ASVisibilityComponent.h"
#include "MapSystem/Vision/ASVisionFunctionLibrary.h"
#include "MapSystem/Vision/ASVisionWorldSubsystem.h"
#include "MapSystem/Zone/ASMapZone.h"
#include "MapSystem/Zone/Effects/ASZoneEffectDefinition.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Math/RandomStream.h"
#include "Rendering/DrawElements.h"
#include "Rendering/RenderingCommon.h"
#include "Rendering/SlateRenderer.h"
#include "Styling/CoreStyle.h"
#include "Widgets/SWidget.h"

#define LOCTEXT_NAMESPACE "ASMapWidget"

namespace ASMapWidgetPrivate
{
	// MinimapViewRadius / MinimapZoomRadii의 ClampMin과 일치해야 한다.
	constexpr float MinMinimapViewRadius = 500.0f;

	enum class EVisibilityMarkerRank : int32
	{
		Interactable,
		Enemy,
		Objective,
		Elite,
		Count
	};

	constexpr int32 VisibilityMarkerLayersPerType = 2;
	constexpr int32 VisibilityMarkerLayerCount = VisibilityMarkerLayersPerType * static_cast<int32>(EVisibilityMarkerRank::Count);
	constexpr int32 DeathMarkerLayerOffset = 7;
	constexpr int32 PlayerLayerCount = DeathMarkerLayerOffset + 2;

	EVisibilityMarkerRank GetVisibilityMarkerRank(EASMapMarkerType MarkerType)
	{
		switch (MarkerType)
		{
		case EASMapMarkerType::Interactable:
			return EVisibilityMarkerRank::Interactable;
		case EASMapMarkerType::Objective:
			return EVisibilityMarkerRank::Objective;
		case EASMapMarkerType::Elite:
			return EVisibilityMarkerRank::Elite;
		default:
			return EVisibilityMarkerRank::Enemy;
		}
	}

	/** 한 구역 경계선에 적용할 통로 원. 건너편 구역 외곽선과 맞닿은 구간만 자른다. */
	struct FPassageCut
	{
		FVector2D Center = FVector2D::ZeroVector;
		double Radius = 0.0;
		const TArray<TArray<FVector2D>>* OtherOutlines = nullptr;
	};

	/** 이 거리 안에 건너편 구역 외곽선이 있으면 두 구역이 맞닿은 경계로 본다(cm). */
	constexpr double SharedBorderTolerance = 150.0;

	bool IsNearOutlines(const FVector2D& Point, const TArray<TArray<FVector2D>>& Outlines, double Tolerance)
	{
		for (const TArray<FVector2D>& Outline : Outlines)
		{
			for (int32 Index = 0; Index < Outline.Num(); ++Index)
			{
				const FVector2D Closest = FMath::ClosestPointOnSegment2D(Point, Outline[Index], Outline[(Index + 1) % Outline.Num()]);
				if (FVector2D::DistSquared(Point, Closest) <= FMath::Square(Tolerance))
				{
					return true;
				}
			}
		}
		return false;
	}

	/** 열린 선 하나를 통로 원 밖(OutOutside)과 안(OutInside) 조각으로 나눈다. 원 경계를 넘을 때마다 새 조각을 시작한다. */
	void SplitPolyline(const TArray<FVector2D>& Chain, const TArray<FPassageCut>& Passages,
		TArray<TArray<FVector2D>>& OutOutside, TArray<TArray<FVector2D>>& OutInside)
	{
		const auto Flush = [](TArray<FVector2D>& Current, TArray<TArray<FVector2D>>& Out)
		{
			if (Current.Num() >= 2)
			{
				Out.Add(Current);
			}
			Current.Reset();
		};

		TArray<FVector2D> Outside;
		TArray<FVector2D> Inside;
		for (int32 Index = 0; Index + 1 < Chain.Num(); ++Index)
		{
			const FVector2D Start = Chain[Index];
			const FVector2D Delta = Chain[Index + 1] - Start;
			const double LengthSquared = Delta.SizeSquared();

			// 선분 위 매개변수 [0,1]에서 원 안에 드는 구간들을 겹치지 않게 합친다.
			TArray<FVector2D, TInlineAllocator<4>> Cuts;
			if (LengthSquared > UE_SMALL_NUMBER)
			{
				for (const FPassageCut& Passage : Passages)
				{
					const FVector2D Offset = Start - Passage.Center;
					const double B = 2.0 * FVector2D::DotProduct(Offset, Delta);
					const double C = Offset.SizeSquared() - FMath::Square(Passage.Radius);
					const double Discriminant = B * B - 4.0 * LengthSquared * C;
					if (Discriminant <= 0.0)
					{
						continue;
					}
					const double Root = FMath::Sqrt(Discriminant);
					const double Enter = FMath::Max(0.0, (-B - Root) / (2.0 * LengthSquared));
					const double Exit = FMath::Min(1.0, (-B + Root) / (2.0 * LengthSquared));
					// 원 안에 든 다른 구역과의 경계(세 구역이 만나는 곳 등)는 자르지 않는다.
					if (Enter < Exit && IsNearOutlines(Start + Delta * ((Enter + Exit) * 0.5), *Passage.OtherOutlines, SharedBorderTolerance))
					{
						Cuts.Add(FVector2D(Enter, Exit));
					}
				}
				Cuts.Sort([](const FVector2D& Left, const FVector2D& Right) { return Left.X < Right.X; });
				for (int32 CutIndex = 1; CutIndex < Cuts.Num();)
				{
					if (Cuts[CutIndex].X <= Cuts[CutIndex - 1].Y)
					{
						Cuts[CutIndex - 1].Y = FMath::Max(Cuts[CutIndex - 1].Y, Cuts[CutIndex].Y);
						Cuts.RemoveAt(CutIndex);
					}
					else
					{
						++CutIndex;
					}
				}
			}

			// 원 안 구간이 선분 시작에서 이어지지 않으면 앞 선분에서 이어 온 안쪽 조각을 끝낸다.
			if (Cuts.IsEmpty() || Cuts[0].X > 0.0)
			{
				Flush(Inside, OutInside);
			}
			double Drawn = 0.0;
			for (const FVector2D& Cut : Cuts)
			{
				if (Cut.X > Drawn)
				{
					if (Outside.IsEmpty())
					{
						Outside.Add(Start + Delta * Drawn);
					}
					Outside.Add(Start + Delta * Cut.X);
				}
				Flush(Outside, OutOutside);
				if (Inside.IsEmpty())
				{
					Inside.Add(Start + Delta * Cut.X);
				}
				Inside.Add(Start + Delta * Cut.Y);
				if (Cut.Y < 1.0)
				{
					Flush(Inside, OutInside);
				}
				Drawn = Cut.Y;
			}
			if (Drawn < 1.0)
			{
				if (Outside.IsEmpty())
				{
					Outside.Add(Start + Delta * Drawn);
				}
				Outside.Add(Chain[Index + 1]);
			}
		}
		Flush(Outside, OutOutside);
		Flush(Inside, OutInside);
	}

	/**
	 * 경계선을 통로 원 밖(OutOutside)과 안(OutInside) 조각으로 나눈다.
	 * 닫힌 선은 Slate 이음용으로 끝에 덧붙인 둘째 점을 떼고, 모든 원 밖에 있는 꼭짓점에서 시작하도록 돌려 자른 뒤
	 * 그 꼭짓점에서 만나는 첫·마지막 바깥 조각을 잇는다. 잘린 곳이 없는 닫힌 선은 그대로 둔다.
	 */
	void SplitBorderChains(const TArray<TArray<FVector2D>>& Chains, const TArray<FPassageCut>& Passages, double ChainTolerance,
		TArray<TArray<FVector2D>>& OutOutside, TArray<TArray<FVector2D>>& OutInside)
	{
		OutOutside.Reset();
		OutInside.Reset();
		for (const TArray<FVector2D>& Chain : Chains)
		{
			const int32 Num = Chain.Num();
			const bool bClosed = Num >= 4 && Chain.Last().Equals(Chain[1], ChainTolerance) && Chain[Num - 2].Equals(Chain[0], ChainTolerance);
			if (!bClosed)
			{
				SplitPolyline(Chain, Passages, OutOutside, OutInside);
				continue;
			}

			const int32 VertexCount = Num - 2;
			const int32 StartIndex = [&]()
			{
				for (int32 Index = 0; Index < VertexCount; ++Index)
				{
					if (!Passages.ContainsByPredicate([&](const FPassageCut& Passage)
						{ return FVector2D::DistSquared(Chain[Index], Passage.Center) <= FMath::Square(Passage.Radius); }))
					{
						return Index;
					}
				}
				return 0;
			}();
			TArray<FVector2D> Loop;
			Loop.Reserve(VertexCount + 1);
			for (int32 Offset = 0; Offset <= VertexCount; ++Offset)
			{
				Loop.Add(Chain[(StartIndex + Offset) % VertexCount]);
			}

			const int32 OutsideBefore = OutOutside.Num();
			const int32 InsideBefore = OutInside.Num();
			SplitPolyline(Loop, Passages, OutOutside, OutInside);
			if (OutInside.Num() == InsideBefore)
			{
				OutOutside.SetNum(OutsideBefore);
				OutOutside.Add(Chain);
			}
			else if (OutOutside.Num() - OutsideBefore >= 2 && OutOutside.Last().Last().Equals(OutOutside[OutsideBefore][0], ChainTolerance))
			{
				const TArray<FVector2D> First = OutOutside[OutsideBefore];
				OutOutside.Last().Append(&First[1], First.Num() - 1);
				OutOutside.RemoveAt(OutsideBefore);
			}
		}
	}

	/** 선마다 길이를 Spacing에 가장 가까운 간격으로 나눠, 각 칸 가운데에 점을 놓는다(입력과 같은 좌표계). */
	TArray<FVector2D> MakeDots(const TArray<TArray<FVector2D>>& Chains, double Spacing)
	{
		TArray<FVector2D> Dots;
		Spacing = FMath::Max(Spacing, 1.0);
		for (const TArray<FVector2D>& Chain : Chains)
		{
			double Length = 0.0;
			for (int32 Index = 0; Index + 1 < Chain.Num(); ++Index)
			{
				Length += FVector2D::Distance(Chain[Index], Chain[Index + 1]);
			}
			if (Length <= UE_KINDA_SMALL_NUMBER)
			{
				continue;
			}

			const int32 Count = FMath::Max(1, FMath::RoundToInt(Length / Spacing));
			const double Step = Length / Count;
			double Next = Step * 0.5;
			double Walked = 0.0;
			for (int32 Index = 0; Index + 1 < Chain.Num(); ++Index)
			{
				const FVector2D From = Chain[Index];
				const FVector2D To = Chain[Index + 1];
				const double SegmentLength = FVector2D::Distance(From, To);
				while (SegmentLength > UE_KINDA_SMALL_NUMBER && Next <= Walked + SegmentLength)
				{
					Dots.Add(From + (To - From) * ((Next - Walked) / SegmentLength));
					Next += Step;
				}
				Walked += SegmentLength;
			}
		}
		return Dots;
	}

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

	void DrawFacingCone(
		FSlateWindowElementList& Out,
		int32 Layer,
		const FGeometry& Geometry,
		const FSlateResourceHandle& ResourceHandle,
		const FVector2D& Center,
		const FVector2D& Direction,
		float HalfAngle,
		float Length,
		const FLinearColor& Color)
	{
		constexpr int32 SegmentCount = 10;
		const FColor VertexColor = Color.ToFColor(true);
		const auto MakeVertex = [&](const FVector2D& Point)
		{
			return FSlateVertex::Make<ESlateVertexRounding::Disabled>(Geometry.GetAccumulatedRenderTransform(),
				FVector2f(Point), FVector2f(0.5f, 0.5f), VertexColor);
		};

		TArray<FSlateVertex> Vertices;
		TArray<SlateIndex> Indices;
		Vertices.Reserve(SegmentCount + 2);
		Indices.Reserve(SegmentCount * 3);
		Vertices.Add(MakeVertex(Center));
		for (int32 Index = 0; Index <= SegmentCount; ++Index)
		{
			const float Angle = FMath::Lerp(-HalfAngle, HalfAngle, static_cast<float>(Index) / SegmentCount);
			Vertices.Add(MakeVertex(Center + Direction.GetRotated(Angle) * Length));
		}
		for (int32 Index = 1; Index <= SegmentCount; ++Index)
		{
			Indices.Add(0);
			Indices.Add(static_cast<SlateIndex>(Index));
			Indices.Add(static_cast<SlateIndex>(Index + 1));
		}
		FSlateDrawElement::MakeCustomVerts(Out, Layer, ResourceHandle, Vertices, Indices, nullptr, 0, 0);
	}

	void DrawRing(
		FSlateWindowElementList& Out,
		int32 Layer,
		const FGeometry& Geometry,
		const FVector2D& Center,
		float Radius,
		float Progress,
		float Thickness,
		const FLinearColor& Color)
	{
		if (Progress <= 0.0f)
		{
			return;
		}

		constexpr int32 CircleSegments = 20;
		const int32 SegmentCount = FMath::CeilToInt(Progress * CircleSegments);
		const FVector2f RingCenter(Center);
		TArray<FVector2f> Points;
		Points.Reserve(SegmentCount + 1);
		for (int32 Index = 0; Index <= SegmentCount; ++Index)
		{
			const float Angle = UE_TWO_PI * Progress * Index / SegmentCount;
			float Sin;
			float Cos;
			FMath::SinCos(&Sin, &Cos, Angle);
			Points.Add(RingCenter + FVector2f(Sin, -Cos) * Radius);
		}
		if (Progress == 1.0f)
		{
			Points.Last() = Points[0];
		}
		FSlateDrawElement::MakeLines(Out, Layer, Geometry.ToPaintGeometry(), MoveTemp(Points),
			ESlateDrawEffect::None, Color, true, Thickness);
	}

	float GetCampRespawnProgress(const UASMapViewModelSubsystem::FCampMarker& Marker)
	{
		if (Marker.RespawnRemainingSeconds < 0.0f)
		{
			return -1.0f;
		}
		return Marker.RespawnTotalSeconds > 0.0f
			? FMath::Clamp(1.0f - Marker.RespawnRemainingSeconds / Marker.RespawnTotalSeconds, 0.0f, 1.0f)
			: 1.0f; // 남은 시간 0으로 처음 본 캠프는 곧 다시 나온다.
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
	, LootChestRarityColors{
		{ EASLootRarity::Uncommon, FLinearColor::FromSRGBColor(FColor(0xE6, 0xE6, 0xE6)) },
		{ EASLootRarity::Rare, FLinearColor::FromSRGBColor(FColor(0x4D, 0x8B, 0xFF)) },
		{ EASLootRarity::Epic, FLinearColor::FromSRGBColor(FColor(0xB5, 0x66, 0xFF)) },
		{ EASLootRarity::Legendary, FLinearColor::FromSRGBColor(FColor(0xFF, 0x4D, 0x6A)) }
	}
	, ZoneEventPatternMaterial(FSoftObjectPath(TEXT("/Game/ApocalypseSurvival/MapSystem/UI/MapEvent/M_MapZoneEventPattern.M_MapZoneEventPattern")))
	, JamDropoutLabelText(LOCTEXT("JammedMapDropoutLabel", "신호 없음"))
	, JamLabelText(LOCTEXT("JammedMapLabel", "전파 방해"))
{
	// 미니맵이 마우스 휠 이벤트를 받도록 한다.
	SetVisibilityInternal(ESlateVisibility::Visible);

	CircleBrush.DrawAs = ESlateBrushDrawType::RoundedBox;
	CircleBrush.OutlineSettings.RoundingType = ESlateBrushRoundingType::HalfHeightRadius;
	CircleBrush.OutlineSettings.Width = 0.0f;
	CircleBrush.TintColor = FLinearColor::White;
}

void UASMapWidget::SetVisibility(ESlateVisibility InVisibility)
{
	if (InVisibility != ESlateVisibility::Visible)
	{
		PaintedDefinition.Reset();
		DrawnPingCount = 0;
		if (bDraggingCamera)
		{
			bDraggingCamera = false;
			// 드래그 도중 맵을 닫으면 이 위젯의 마우스 캡처를 바로 해제한다.
			if (FSlateApplication::IsInitialized())
			{
				if (const TSharedPtr<FSlateUser> User = FSlateApplication::Get().GetCursorUser();
					User && User->DoesWidgetHaveCursorCapture(GetCachedWidget()))
				{
					User->ReleaseCursorCapture();
				}
			}
		}
	}
	Super::SetVisibility(InVisibility);
}

bool UASMapWidget::IsInsideExpandedMapContent(const FVector2D& Local) const
{
	FVector World;
	if (!ExpandedLocalToWorld(Local, World))
	{
		return false;
	}
	// 구역 밖은 지도에서 투명하게 그려지므로 클릭을 월드로 넘긴다.
	const UASMapWorldSubsystem* Subsystem = UASMapWorldSubsystem::Get(this);
	return !Subsystem || Subsystem->IsInsidePlayArea(World);
}

bool UASMapWidget::ExpandedLocalToWorld(FVector2D Local, FVector& OutWorld) const
{
	return Mode == EASMapWidgetMode::Expanded && MapLocalToWorld(Local, OutWorld);
}

bool UASMapWidget::MapLocalToWorld(FVector2D Local, FVector& OutWorld) const
{
	const UASMapDefinition* Definition = PaintedDefinition.Get();
	if (Mode != PaintedMode || !IsVisible() || !Definition || Local.ContainsNaN())
	{
		return false;
	}

	// 회전하는 미니맵의 뷰가 위젯보다 크므로 실제로 보이는 직사각형을 사용한다.
	const FVector2D Clamped = Mode == EASMapWidgetMode::Minimap
		? Local.ComponentMax(FVector2D::ZeroVector).ComponentMin(PaintedLocalSize)
		: PaintedView.ClampToBounds(Local);
	if (Local != Clamped)
	{
		return false;
	}

	const FVector2D UV = PaintedView.LocalToUV(Local);
	OutWorld = FVector(ASMapCoords::UVToWorld(UV, Definition->MapWorldMin, Definition->GetMapWorldSize()), 0.0);
	return true;
}

bool UASMapWidget::WorldToExpandedLocal(const FVector& World, FVector2D& OutLocal) const
{
	const UASMapDefinition* Definition = PaintedDefinition.Get();
	if (Mode != EASMapWidgetMode::Expanded || PaintedMode != Mode || !IsVisible() || !Definition)
	{
		return false;
	}

	const FVector2D Local = PaintedView.UVToLocal(Definition->WorldToMapUV(World));
	const FVector2D Clamped = PaintedView.ClampToBounds(Local);
	if (!Local.Equals(Clamped))
	{
		return false;
	}

	// 경계의 월드 좌표를 왕복할 때 생기는 오차를 없앤다.
	OutLocal = Clamped;
	return true;
}

TArray<FVector> UASMapWidget::GetMassEnemyMarkerLocations() const
{
	UASMapViewModelSubsystem* Subsystem = UASMapViewModelSubsystem::Get(this);
	return Subsystem ? Subsystem->GetMarkerData().MassEnemyMarkerLocations : TArray<FVector>();
}

TArray<FVector> UASMapWidget::GetLootChestMarkerLocations() const
{
	UASMapViewModelSubsystem* Subsystem = UASMapViewModelSubsystem::Get(this);
	const UASMapViewModel* ViewModel = Subsystem ? Subsystem->GetMapViewModel() : nullptr;
	TArray<FVector> Locations;
	if (ViewModel)
	{
		const TArray<FASLootChestMapMarker>& Markers = ViewModel->GetLootChestMarkers();
		Locations.Reserve(Markers.Num());
		for (const FASLootChestMapMarker& Marker : Markers)
		{
			Locations.Add(Marker.Location);
		}
	}
	return Locations;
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

TArray<bool> UASMapWidget::GetCampMarkerAwakened() const
{
	TArray<bool> Awakened;
	if (UASMapViewModelSubsystem* Subsystem = UASMapViewModelSubsystem::Get(this))
	{
		for (const UASMapViewModelSubsystem::FCampMarker& Marker : Subsystem->GetMarkerData().CampMarkers)
		{
			Awakened.Add(Marker.bAwakened);
		}
	}
	return Awakened;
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

TArray<float> UASMapWidget::GetCampMarkerRespawnProgress() const
{
	TArray<float> Progress;
	if (UASMapViewModelSubsystem* Subsystem = UASMapViewModelSubsystem::Get(this))
	{
		for (const UASMapViewModelSubsystem::FCampMarker& Marker : Subsystem->GetMarkerData().CampMarkers)
		{
			Progress.Add(ASMapWidgetPrivate::GetCampRespawnProgress(Marker));
		}
	}
	return Progress;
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
	if (Mode == EASMapWidgetMode::Expanded)
	{
		const FVector2D Local = InGeometry.AbsoluteToLocal(InMouseEvent.GetScreenSpacePosition());
		if (!IsInsideExpandedMapContent(Local))
		{
			return FReply::Unhandled();
		}

		if (InMouseEvent.GetEffectingButton() == EKeys::LeftMouseButton && !InMouseEvent.IsTouchEvent() && !InMouseEvent.IsAltDown())
		{
			const TSharedPtr<SWidget> SlateWidget = GetCachedWidget();
			if (SlateWidget && MoveCameraToExpandedLocal(Local))
			{
				bDraggingCamera = true;
				return FReply::Handled().CaptureMouse(SlateWidget.ToSharedRef());
			}
		}
		return FReply::Handled();
	}
	return Super::NativeOnMouseButtonDown(InGeometry, InMouseEvent);
}

FReply UASMapWidget::NativeOnMouseButtonDoubleClick(const FGeometry& InGeometry, const FPointerEvent& InMouseEvent)
{
	if (Mode == EASMapWidgetMode::Expanded)
	{
		return NativeOnMouseButtonDown(InGeometry, InMouseEvent);
	}
	return Super::NativeOnMouseButtonDoubleClick(InGeometry, InMouseEvent);
}

FReply UASMapWidget::NativeOnMouseButtonUp(const FGeometry& InGeometry, const FPointerEvent& InMouseEvent)
{
	const bool bLeftMouse = InMouseEvent.GetEffectingButton() == EKeys::LeftMouseButton && !InMouseEvent.IsTouchEvent();
	if (bDraggingCamera && bLeftMouse)
	{
		bDraggingCamera = false;
		return FReply::Handled().ReleaseMouseCapture();
	}
	if (Mode == EASMapWidgetMode::Expanded)
	{
		const FVector2D Local = InGeometry.AbsoluteToLocal(InMouseEvent.GetScreenSpacePosition());
		if (!IsInsideExpandedMapContent(Local))
		{
			return FReply::Unhandled();
		}
		if (bLeftMouse)
		{
			return FReply::Handled();
		}
	}
	return Super::NativeOnMouseButtonUp(InGeometry, InMouseEvent);
}

FReply UASMapWidget::NativeOnMouseMove(const FGeometry& InGeometry, const FPointerEvent& InMouseEvent)
{
	if (bDraggingCamera && !InMouseEvent.IsTouchEvent())
	{
		if (!InMouseEvent.IsMouseButtonDown(EKeys::LeftMouseButton) || Mode != EASMapWidgetMode::Expanded)
		{
			bDraggingCamera = false;
			return FReply::Handled().ReleaseMouseCapture();
		}

		const FVector2D Local = InGeometry.AbsoluteToLocal(InMouseEvent.GetScreenSpacePosition());
		MoveCameraToExpandedLocal(PaintedView.ClampToBounds(Local));
		return FReply::Handled();
	}
	return Super::NativeOnMouseMove(InGeometry, InMouseEvent);
}

void UASMapWidget::NativeOnMouseCaptureLost(const FCaptureLostEvent& CaptureLostEvent)
{
	bDraggingCamera = false;
	Super::NativeOnMouseCaptureLost(CaptureLostEvent);
}

bool UASMapWidget::MoveCameraToExpandedLocal(FVector2D Local)
{
	const UASMapDefinition* Definition = PaintedDefinition.Get();
	FVector World;
	if (!Definition || !ExpandedLocalToWorld(Local, World))
	{
		return false;
	}
	World.X = FMath::Clamp(World.X, Definition->MapWorldMin.X, Definition->MapWorldMax.X);
	World.Y = FMath::Clamp(World.Y, Definition->MapWorldMin.Y, Definition->MapWorldMax.Y);

	const APlayerController* Controller = GetOwningPlayer();
	AASPlayerCameraManager* Camera = Controller ? Cast<AASPlayerCameraManager>(Controller->PlayerCameraManager) : nullptr;
	return Camera && Camera->SetFreeFocusLocation(World);
}

void UASMapWidget::NativeConstruct()
{
	Super::NativeConstruct();
	PaintedDefinition.Reset();
	DrawnPingCount = 0;
	bDraggingCamera = false;
	SetClipping(EWidgetClipping::ClipToBounds);
	if (!IsDesignTime() && Mode == EASMapWidgetMode::Expanded && !ZoneEventPatternMaterial.IsNull())
	{
		ZoneEventPatternLoad = UAssetManager::GetStreamableManager().RequestAsyncLoad(ZoneEventPatternMaterial.ToSoftObjectPath());
	}
}

void UASMapWidget::NativeDestruct()
{
	BindMarkerViewModel(nullptr);
	for (const auto& Entry : PlayerPortraitLoadHandles)
	{
		if (Entry.Value)
		{
			Entry.Value->CancelHandle();
		}
	}
	PlayerPortraitLoadHandles.Reset();
	PlayerPortraitBrushes.Reset();
	ZoneEventPatternBrushes.Reset();
	ZoneEventPatternInstances.Reset();
	CachedZoneEffects.Reset();
	ZoneEventPatternLoad.Reset();
	JamNoiseCache = FJamNoiseCache{};

	Super::NativeDestruct();
}

void UASMapWidget::RefreshZoneEventBrushes(const UASZoneEffectDefinition* Effects)
{
	if (CachedZoneEffects.Get() == Effects)
	{
		return;
	}
	ZoneEventPatternBrushes.Reset();
	ZoneEventPatternInstances.Reset();
	UMaterialInterface* Material = Effects ? ZoneEventPatternMaterial.Get() : nullptr;
	CachedZoneEffects = Material ? Effects : nullptr;
	if (!Material)
	{
		return;
	}

	for (const FASZoneEventSettings& Event : Effects->Events)
	{
		UMaterialInstanceDynamic* Instance = UMaterialInstanceDynamic::Create(Material, this);
		if (Event.MapPatternTexture)
		{
			Instance->SetTextureParameterValue(TEXT("PatternTexture"), Event.MapPatternTexture);
		}
		Instance->SetVectorParameterValue(TEXT("Scroll"),
			FLinearColor(static_cast<float>(Event.MapPatternScroll.X), static_cast<float>(Event.MapPatternScroll.Y), 0.0f, 0.0f));
		Instance->SetScalarParameterValue(TEXT("PulseAmplitude"), Event.MapPatternPulseAmplitude);
		Instance->SetScalarParameterValue(TEXT("FlickerAmount"), Event.MapPatternFlickerAmount);
		ZoneEventPatternInstances.Add(Instance);
		ZoneEventPatternBrushes.Add(Event.EventId).SetResourceObject(Instance);
	}
}

void UASMapWidget::BindMarkerViewModel(UASMapViewModel* ViewModel)
{
	if (MarkerViewModel.Get() == ViewModel)
	{
		return;
	}
	if (UASMapViewModel* Previous = MarkerViewModel.Get())
	{
		Previous->RemoveAllFieldValueChangedDelegates(this);
	}
	MarkerViewModel = ViewModel;
	if (ViewModel)
	{
		ViewModel->AddFieldValueChangedDelegate(UASMapViewModel::FFieldNotificationClassDescriptor::LootChestMarkers,
			INotifyFieldValueChanged::FFieldValueChangedDelegate::CreateWeakLambda(this,
				[this](UObject*, UE::FieldNotification::FFieldId) { InvalidateMarkerPaint(); }));
	}
	InvalidateMarkerPaint();
}

void UASMapWidget::InvalidateMarkerPaint()
{
	if (const TSharedPtr<SWidget> SlateWidget = GetCachedWidget())
	{
		SlateWidget->Invalidate(EInvalidateWidgetReason::Paint);
	}
}

void UASMapWidget::NativeTick(const FGeometry& MyGeometry, float InDeltaTime)
{
	Super::NativeTick(MyGeometry, InDeltaTime);

	const UASMapViewModelSubsystem* ViewModelSubsystem = UASMapViewModelSubsystem::Get(this);
	UASMapViewModel* ViewModel = ViewModelSubsystem ? ViewModelSubsystem->GetMapViewModel() : nullptr;
	BindMarkerViewModel(ViewModel);
	if (Mode == EASMapWidgetMode::Expanded && ViewModel)
	{
		ViewModel->SetExpandedMapContentSize(PaintedDefinition.IsValid() ? PaintedView.Size : FVector2D::ZeroVector);
	}

	// 이벤트가 움직이는 동안과 마지막 표시가 사라질 때도 다시 그린다.
	const bool bHasZoneEvents = Mode == EASMapWidgetMode::Expanded && ViewModel && !ViewModel->GetZoneEventMapEntries().IsEmpty();
	const UASPingSubsystem* PingSubsystem = UASPingSubsystem::Get(this);
	const bool bHasJammedAllies = ViewModelSubsystem && !ViewModelSubsystem->GetJammedAllyGhosts().IsEmpty();
	const bool bHasJamWarning = Mode == EASMapWidgetMode::Minimap && ViewModel && ViewModel->IsLocalJamWarning();
	const UWorld* World = GetWorld();
	const AASGameState* RingGameState = World && ViewModelSubsystem && ViewModelSubsystem->IsNightSpawnRingShown()
		? World->GetGameState<AASGameState>() : nullptr;
	const bool bShowNightSpawnRings = RingGameState && RingGameState->GetCurrentPhase() == EGamePhase::Night;
	if ((ViewModel && ViewModel->IsLocalJammed()) || bPaintedLocalJammed || bHasJammedAllies || bPaintedJammedAllies
		|| bHasZoneEvents || bPaintedZoneEvents || bHasJamWarning || bPaintedJamWarning
		|| bShowNightSpawnRings || bPaintedNightSpawnRings
		|| DrawnPingCount > 0 || (PingSubsystem && !PingSubsystem->GetActivePings().IsEmpty()))
	{
		if (const TSharedPtr<SWidget> SlateWidget = GetCachedWidget())
		{
			SlateWidget->Invalidate(EInvalidateWidgetReason::Paint);
		}
	}

	// NativePaint가 const이므로 브러시 리소스를 여기서 할당한다.
	const UASMapDefinition* Definition = UASMapFunctionLibrary::GetMapDefinition(this);
	if (Mode == EASMapWidgetMode::Expanded)
	{
		RefreshZoneEventBrushes(Definition ? Definition->ZoneEffectDefinition.Get() : nullptr);
	}
	UTexture2D* MapTexture = Definition ? Definition->MapTexture.Get() : nullptr;
	if (Mode == EASMapWidgetMode::Minimap && Definition && Definition->MinimapTexture)
	{
		MapTexture = Definition->MinimapTexture.Get();
	}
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

	const AGameStateBase* GameState = World ? World->GetGameState() : nullptr;
	if (!GameState)
	{
		return;
	}

	const auto InvalidatePaint = [this]()
	{
		if (const TSharedPtr<SWidget> SlateWidget = GetCachedWidget())
		{
			SlateWidget->Invalidate(EInvalidateWidgetReason::Paint);
		}
	};

	for (const APlayerState* PlayerState : GameState->PlayerArray)
	{
		const AASPlayerState* ASPlayerState = Cast<AASPlayerState>(PlayerState);
		const UASCharacterDefinition* CharacterDefinition = ASPlayerState ? ASPlayerState->GetCharacterDefinition() : nullptr;
		if (!CharacterDefinition || CharacterDefinition->Icon.IsNull())
		{
			continue;
		}

		if (UTexture2D* Portrait = CharacterDefinition->Icon.Get())
		{
			if (!PlayerPortraitBrushes.Contains(Portrait))
			{
				FSlateBrush& Brush = PlayerPortraitBrushes.Add(Portrait, CircleBrush);
				Brush.SetResourceObject(Portrait);
				Brush.ImageSize = FVector2D(Portrait->GetSizeX(), Portrait->GetSizeY());
				InvalidatePaint();
			}
		}
		else
		{
			const FSoftObjectPath& Path = CharacterDefinition->Icon.ToSoftObjectPath();
			if (!PlayerPortraitLoadHandles.Contains(Path))
			{
				// 로드가 끝나면 다음 틱에서 브러시를 만들고 다시 그린다.
				PlayerPortraitLoadHandles.Add(Path, UAssetManager::GetStreamableManager().RequestAsyncLoad(Path));
			}
		}
	}
}

bool UASMapWidget::ComputeView(const FVector2D& LocalSize, const UASMapDefinition* Definition, double CameraYaw, FMapView& OutView) const
{
	if (!Definition || LocalSize.X <= 1.0 || LocalSize.Y <= 1.0)
	{
		return false;
	}

	const FVector2D WorldSize = Definition->GetMapWorldSize();
	OutView.Pivot = LocalSize * 0.5;
	// +U는 월드 +Y, +V는 월드 -X이므로 화면 위쪽을 맞추려면 -Yaw만큼 돌린다.
	FMath::SinCos(&OutView.RotationSin, &OutView.RotationCos, FMath::DegreesToRadians(-CameraYaw));

	if (Mode == EASMapWidgetMode::Minimap)
	{
		FVector2D CenterUV(0.5, 0.5);
		if (const APawn* Pawn = UASMapFunctionLibrary::GetLocalViewPawn(this))
		{
			CenterUV = Definition->WorldToMapUV(Pawn->GetActorLocation());
		}

		// 회전한 창이 위젯 모서리까지 덮도록 넓히고, 높이 기준 월드 배율은 유지한다.
		const FVector2D ViewSize = CameraYaw != 0.0 ? FVector2D(LocalSize.Size()) : LocalSize;
		const FVector2D HalfUV = ASMapCoords::WorldExtentToUV(MinimapViewRadius, WorldSize) * (ViewSize / LocalSize.Y);
		OutView.UVMin = CenterUV - HalfUV;
		OutView.UVMax = CenterUV + HalfUV;
		OutView.Position = (LocalSize - ViewSize) * 0.5;
		OutView.Size = ViewSize;
		return true;
	}

	// 맵 중심을 기준으로 UV를 월드 길이로 바꾼 뒤 회전한 축에서 구역 범위를 구한다.
	const FVector2D UVWorldSize(WorldSize.Y, WorldSize.X);
	const FVector2D MapCenterUV(0.5);
	const FVector2D MapHalfSize = UVWorldSize * 0.5;
	const double AbsCos = FMath::Abs(OutView.RotationCos);
	const double AbsSin = FMath::Abs(OutView.RotationSin);
	const FVector2D RotatedMapHalfSize(AbsCos * MapHalfSize.X + AbsSin * MapHalfSize.Y,
		AbsSin * MapHalfSize.X + AbsCos * MapHalfSize.Y);
	FBox2D Bounds(ForceInit);
	if (const UASMapWorldSubsystem* MapWorld = UASMapWorldSubsystem::Get(this))
	{
		for (const AASMapZone* Zone : MapWorld->GetZones())
		{
			for (const TArray<FVector2D>& Outline : Zone->GetAreaOutlines())
			{
				for (const FVector2D& Point : Outline)
				{
					const FVector2D UV = Definition->WorldToMapUV(FVector(Point, 0.0));
					Bounds += OutView.Rotate((UV - MapCenterUV) * UVWorldSize);
				}
			}
		}
	}
	// 여백은 전체 맵 범위까지 표시한다. 구역이 없으면 전체 맵을 맞춘다.
	FVector2D BoundsMin = -RotatedMapHalfSize;
	FVector2D BoundsMax = RotatedMapHalfSize;
	if (Bounds.bIsValid)
	{
		Bounds = Bounds.ExpandBy(ExpandedMapZonePadding);
		BoundsMin = FVector2D::Max(BoundsMin, Bounds.Min);
		BoundsMax = FVector2D::Min(BoundsMax, Bounds.Max);
	}
	const FVector2D UVSize = ((BoundsMax - BoundsMin) / UVWorldSize).ComponentMax(FVector2D(UE_KINDA_SMALL_NUMBER, UE_KINDA_SMALL_NUMBER));
	const FVector2D BoundsSize = UVSize * UVWorldSize;
	const double MapAspect = BoundsSize.X / BoundsSize.Y;
	FVector2D Size = LocalSize;
	if (LocalSize.X / LocalSize.Y > MapAspect)
	{
		Size.X = LocalSize.Y * MapAspect;
	}
	else
	{
		Size.Y = LocalSize.X / MapAspect;
	}

	// 맞춘 범위의 중심을 역회전해 위젯 중심에 놓일 UV를 구한다.
	const FVector2D CenterUV = MapCenterUV + OutView.Rotate((BoundsMin + BoundsMax) * 0.5, true) / UVWorldSize;
	OutView.UVMin = CenterUV - UVSize * 0.5;
	OutView.UVMax = CenterUV + UVSize * 0.5;
	OutView.Position = (LocalSize - Size) * 0.5;
	OutView.Size = Size;
	return true;
}

float UASMapWidget::GetZoneFillOpacity(int32 Danger) const
{
	const int32 Index = Danger - ASMap::MinDangerLevel;
	return ZoneFillOpacityByDanger.IsValidIndex(Index) ? ZoneFillOpacityByDanger[Index] : ZoneFillOpacity;
}

FLinearColor UASMapWidget::GetMarkerColor(uint8 MarkerType, EASMapIconType& OutIconType) const
{
	switch (static_cast<EASMapMarkerType>(MarkerType))
	{
	case EASMapMarkerType::Elite:
		OutIconType = EASMapIconType::Elite;
		return EliteColor;
	case EASMapMarkerType::Boss:
		OutIconType = EASMapIconType::Boss;
		return BossColor;
	case EASMapMarkerType::Objective:
		OutIconType = EASMapIconType::Objective;
		return ObjectiveColor;
	case EASMapMarkerType::Interactable:
		OutIconType = EASMapIconType::LootChest;
		return InteractableColor;
	default:
		OutIconType = EASMapIconType::Enemy;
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
		Cache.WorldBorderChains.Reset();
		constexpr double ChainTolerance = 1.0;
		for (int32 OutlineIndex = 0; OutlineIndex < ValidOutlines.Num(); ++OutlineIndex)
		{
			const TArray<FVector2D>& Outline = ValidOutlines[OutlineIndex];
			const int32 FirstChain = Cache.WorldBorderChains.Num();
			for (const ASMapShapeUtils::FBoundarySegment& Segment : ASMapShapeUtils::CollectUnionBoundarySegments(ValidOutlines, OutlineIndex))
			{
				const FVector2D& EdgeStart = Outline[Segment.EdgeIndex];
				const FVector2D& EdgeEnd = Outline[(Segment.EdgeIndex + 1) % Outline.Num()];
				const FVector2D Start = FMath::Lerp(EdgeStart, EdgeEnd, Segment.StartAlpha);
				const FVector2D End = FMath::Lerp(EdgeStart, EdgeEnd, Segment.EndAlpha);
				Cache.WorldBorderSegments.Add(Start);
				Cache.WorldBorderSegments.Add(End);
				// 이어지는 구간은 한 선으로 묶어 Slate가 꺾이는 곳을 끊기지 않게 잇도록 한다.
				if (Cache.WorldBorderChains.Num() == FirstChain || !Cache.WorldBorderChains.Last().Last().Equals(Start, ChainTolerance))
				{
					Cache.WorldBorderChains.Add({ Start });
				}
				Cache.WorldBorderChains.Last().Add(End);
			}

			// 도형의 첫 구간이 마지막 구간에 이어지면 한 선으로 합친다. 닫힌 선은 둘째 점을 덧붙여 시작점도 잇는다.
			const int32 ChainCount = Cache.WorldBorderChains.Num() - FirstChain;
			if (ChainCount > 1 && Cache.WorldBorderChains.Last().Last().Equals(Cache.WorldBorderChains[FirstChain][0], ChainTolerance))
			{
				TArray<FVector2D>& LastChain = Cache.WorldBorderChains.Last();
				LastChain.Append(&Cache.WorldBorderChains[FirstChain][1], Cache.WorldBorderChains[FirstChain].Num() - 1);
				Cache.WorldBorderChains.RemoveAt(FirstChain);
			}
			else if (ChainCount == 1)
			{
				TArray<FVector2D>& Chain = Cache.WorldBorderChains.Last();
				if (Chain.Num() > 2 && Chain.Last().Equals(Chain[0], ChainTolerance))
				{
					const FVector2D Second = Chain[1];
					Chain.Add(Second);
				}
			}
		}

		// 이웃 구역으로 걸어서 넘어갈 수 있는 곳은 실선 대신 둥근 점으로 그린다.
		const UASMapDefinition* Definition = UASMapFunctionLibrary::GetMapDefinition(this);
		const UASMapWorldSubsystem* Subsystem = UASMapWorldSubsystem::Get(this);
		if (Definition && Subsystem)
		{
			TArray<ASMapWidgetPrivate::FPassageCut> Passages;
			for (const FASZonePassage& Passage : Definition->ZonePassages)
			{
				const bool bIsA = Passage.ZoneA == Zone->GetZoneId();
				if (Passage.Radius <= 0.0f || (!bIsA && Passage.ZoneB != Zone->GetZoneId()))
				{
					continue;
				}
				// 건너편 구역이 레벨에 없으면(ID 오타 등) 어떤 경계도 자르지 않는다.
				const FName OtherId = bIsA ? Passage.ZoneB : Passage.ZoneA;
				if (AASMapZone* const* Other = Subsystem->GetZones().FindByPredicate([OtherId](const AASMapZone* Candidate)
					{ return Candidate && Candidate->GetZoneId() == OtherId; }))
				{
					Passages.Add({ Passage.Center, static_cast<double>(Passage.Radius), &(*Other)->GetAreaOutlines() });
				}
			}
			if (!Passages.IsEmpty())
			{
				TArray<TArray<FVector2D>> Solid;
				TArray<TArray<FVector2D>> PassageChains;
				ASMapWidgetPrivate::SplitBorderChains(Cache.WorldBorderChains, Passages, ChainTolerance, Solid, PassageChains);
				Cache.WorldBorderChains = MoveTemp(Solid);
				Cache.WorldPassageChains = MoveTemp(PassageChains);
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

bool UASMapWidget::DrawIcon(const FPaintContext& Context, EASMapIconType Type, const FVector2D& Center, float DefaultSize,
	const FLinearColor& Color, int32 Layer, bool bForceTint) const
{
	if (!Context.bCanDrawCustomVerts)
	{
		return false;
	}

	const FASMapMarkerStyle* Style = MarkerStyles.Find(Type);
	if (!Style || Style->Icon.DrawAs == ESlateBrushDrawType::NoDrawType
		|| (!Style->Icon.GetResourceObject() && Style->Icon.GetResourceName().IsNone()))
	{
		return false;
	}

	const float Size = Style->Size > 0.0f ? Style->Size : DefaultSize;
	if (Size <= 0.0f || !Style->Icon.GetRenderingResource(FVector2f(Size), Context.Geometry.GetAccumulatedLayoutTransform().GetScale()).IsValid())
	{
		return false;
	}

	const FPaintGeometry Geometry = ASMapWidgetPrivate::MakeGeometry(Context.Geometry, Center - FVector2D(Size) * 0.5, FVector2D(Size));
	const bool bTintIcon = bForceTint || Style->bTintIcon;
	const FLinearColor Tint = (bTintIcon ? Color : FLinearColor::White) * Context.ColorAndOpacityTint;
	const auto DrawBrush = [&](const FPaintGeometry& DrawGeometry, int32 DrawLayer, const FLinearColor& DrawTint)
	{
		FSlateDrawElement::MakeBox(Context.Out, DrawLayer, DrawGeometry, &Style->Icon, ESlateDrawEffect::None, DrawTint);
	};
	if (bTintIcon && MarkerOutlineThickness > 0.0f)
	{
		// 흰 실루엣 아이콘은 조금 크게 어둡게 한 번 더 그려 테두리로 쓴다(밝은 지도 위 가독성).
		const float OutlineSize = Size + 2.0f * MarkerOutlineThickness;
		DrawBrush(ASMapWidgetPrivate::MakeGeometry(Context.Geometry, Center - FVector2D(OutlineSize) * 0.5, FVector2D(OutlineSize)),
			Layer - 1, MarkerOutlineColor * FLinearColor(1.0f, 1.0f, 1.0f, Color.A) * Context.ColorAndOpacityTint);
	}
	DrawBrush(Geometry, Layer, Tint);
	return true;
}

void UASMapWidget::DrawMarker(const FPaintContext& Context, EASMapIconType Type, const FVector2D& Center, float Size,
	const FLinearColor& Color, int32 Layer) const
{
	using namespace ASMapWidgetPrivate;

	const bool bIsLootChest = Type == EASMapIconType::LootChest || Type == EASMapIconType::LootChestOpened;
	if (DrawIcon(Context, Type, Center, Size, Color, Layer + 1) || Size <= 0.0f)
	{
		return;
	}

	const bool bCircleMarker = Type == EASMapIconType::Enemy || Type == EASMapIconType::MassEnemy;
	const FSlateBrush* MarkerBrush = bCircleMarker ? &CircleBrush : &SolidBrush;
	if (MarkerOutlineThickness > 0.0f)
	{
		const FVector2D OutlineSize(Size + 2.0f * MarkerOutlineThickness);
		FLinearColor OutlineColor = MarkerOutlineColor;
		OutlineColor.A *= bIsLootChest ? Color.A : 1.0f;
		DrawRect(Context.Out, Layer, Context.Geometry, MarkerBrush, Center - OutlineSize * 0.5, OutlineSize,
			OutlineColor * Context.ColorAndOpacityTint);
	}
	const FVector2D FillSize(Size);
	DrawRect(Context.Out, Layer + 1, Context.Geometry, MarkerBrush, Center - FillSize * 0.5, FillSize,
		Color * Context.ColorAndOpacityTint);
}

int32 UASMapWidget::DrawExpandedMap(const FPaintContext& Context, const UASMapWorldSubsystem& Subsystem, bool bDrawFog, int32 Layer) const
{
	// 구역 경계에 선을 긋고 지도 그림을 위에 올려 구역 바깥쪽 절반만 남긴다.
	const double OutlineWidth = (Context.WorldToLocal(FVector(0.0, FMath::Max(0.0f, ExpandedMapZonePadding), 0.0))
		- Context.WorldToLocal(FVector::ZeroVector)).Size();
	// Slate 선 두께는 화면 픽셀 단위이므로 위젯 배율을 적용한다.
	const float OutlineThickness = static_cast<float>(2.0 * FMath::Max(2.0, OutlineWidth))
		* Context.Geometry.GetAccumulatedLayoutTransform().GetScale();
	const FLinearColor OutlineColor = ExpandedMapOutlineColor * Context.ColorAndOpacityTint;
	const FPaintGeometry OutlineGeometry = Context.Geometry.ToPaintGeometry();
	const int32 OutlineLayer = ++Layer;

	// 선분 끝마다 선 두께만 한 원을 찍어 꺾이는 곳을 둥글게 잇는다.
	const float JoinRadius = static_cast<float>(FMath::Max(2.0, OutlineWidth));
	const FColor JoinColor = OutlineColor.ToFColor(true);
	TSet<FIntPoint> JoinPoints;
	TArray<FSlateVertex> JoinVertices;
	TArray<SlateIndex> JoinIndices;
	const auto AddJoin = [&](const FVector2f& Center)
	{
		bool bAlreadyAdded = false;
		JoinPoints.Add(FIntPoint(FMath::RoundToInt(Center.X), FMath::RoundToInt(Center.Y)), &bAlreadyAdded);
		if (bAlreadyAdded)
		{
			return;
		}
		constexpr int32 JoinSides = 12;
		const SlateIndex CenterIndex = static_cast<SlateIndex>(JoinVertices.Num());
		JoinVertices.Add(FSlateVertex::Make<ESlateVertexRounding::Disabled>(
			Context.Geometry.GetAccumulatedRenderTransform(), Center, FVector2f(0.5f, 0.5f), JoinColor));
		for (int32 Side = 0; Side < JoinSides; ++Side)
		{
			const float Angle = UE_TWO_PI * Side / JoinSides;
			JoinVertices.Add(FSlateVertex::Make<ESlateVertexRounding::Disabled>(Context.Geometry.GetAccumulatedRenderTransform(),
				Center + FVector2f(FMath::Cos(Angle), FMath::Sin(Angle)) * JoinRadius, FVector2f(0.5f, 0.5f), JoinColor));
			JoinIndices.Append({ CenterIndex, static_cast<SlateIndex>(CenterIndex + 1 + Side),
				static_cast<SlateIndex>(CenterIndex + 1 + (Side + 1) % JoinSides) });
		}
	};

	TArray<FSlateVertex> Vertices;
	TArray<SlateIndex> Indices;
	const FColor MapColor = Context.ColorAndOpacityTint.ToFColor(true);
	for (const AASMapZone* Zone : Subsystem.GetZones())
	{
		const FZoneAreaCache& Area = GetCachedZoneArea(Zone);
		for (int32 Index = 0; Index + 1 < Area.WorldBorderSegments.Num(); Index += 2)
		{
			const TArray<FVector2f> Points = {
				FVector2f(Context.WorldToLocal(FVector(Area.WorldBorderSegments[Index], 0.0))),
				FVector2f(Context.WorldToLocal(FVector(Area.WorldBorderSegments[Index + 1], 0.0))) };
			FSlateDrawElement::MakeLines(Context.Out, OutlineLayer, OutlineGeometry, Points,
				ESlateDrawEffect::None, OutlineColor, true, OutlineThickness);
			AddJoin(Points[0]);
			AddJoin(Points[1]);
		}

		for (const TArray<FVector2D>& Triangles : Area.WorldTriangles)
		{
			for (const FVector2D& Point : Triangles)
			{
				const FVector WorldPoint(Point, 0.0);
				Indices.Add(static_cast<SlateIndex>(Vertices.Num()));
				Vertices.Add(FSlateVertex::Make<ESlateVertexRounding::Disabled>(
					Context.Geometry.GetAccumulatedRenderTransform(), FVector2f(Context.WorldToLocal(WorldPoint)),
					FVector2f(Context.Definition.WorldToMapUV(WorldPoint)), MapColor));
			}
		}
	}

	if (!JoinVertices.IsEmpty())
	{
		FSlateDrawElement::MakeCustomVerts(Context.Out, OutlineLayer, Context.SolidResource, JoinVertices, JoinIndices, nullptr, 0, 0);
	}
	if (Vertices.IsEmpty())
	{
		return Layer;
	}

	// 지도 그림과 안개에 같은 구역 삼각형과 UV를 쓴다.
	FSlateRenderer* Renderer = FSlateApplication::Get().GetRenderer();
	if (MapTextureBrush.GetResourceObject())
	{
		FSlateDrawElement::MakeCustomVerts(Context.Out, ++Layer, Renderer->GetResourceHandle(MapTextureBrush),
			Vertices, Indices, nullptr, 0, 0);
	}
	if (bDrawFog)
	{
		const FColor FogColor = (FLinearColor::Black * Context.ColorAndOpacityTint).ToFColor(true);
		for (FSlateVertex& Vertex : Vertices)
		{
			Vertex.Color = FogColor;
		}
		FSlateDrawElement::MakeCustomVerts(Context.Out, ++Layer, Renderer->GetResourceHandle(FogBrush),
			Vertices, Indices, nullptr, 0, 0);
	}
	return Layer;
}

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
	bPaintedNightSpawnRings = false;

	int32 Layer = Super::NativePaint(Args, AllottedGeometry, MyCullingRect, OutDrawElements, LayerId, InWidgetStyle, bParentEnabled);
	const FLinearColor ColorAndOpacityTint = InWidgetStyle.GetColorAndOpacityTint() * GetColorAndOpacity();

	const FVector2D LocalSize = FVector2D(AllottedGeometry.GetLocalSize());
	const UASMapDefinition* Definition = UASMapFunctionLibrary::GetMapDefinition(this);
	const UASMapStateComponent* MapState = UASMapFunctionLibrary::GetMapStateComponent(this);
	const UASMapWorldSubsystem* Subsystem = UASMapWorldSubsystem::Get(this);
	const UASVisionWorldSubsystem* VisionSubsystem = UASVisionWorldSubsystem::Get(this);
	const UWorld* World = GetWorld();

	DrawRect(OutDrawElements, ++Layer, AllottedGeometry, &SolidBrush, FVector2D::ZeroVector, LocalSize, BackgroundColor * ColorAndOpacityTint);

	const APlayerController* Controller = nullptr;
	if (World && (bRotateWithCamera || bShowCameraView))
	{
		for (FConstPlayerControllerIterator It = World->GetPlayerControllerIterator(); It; ++It)
		{
			if (const APlayerController* Candidate = It->Get(); Candidate && Candidate->IsLocalController())
			{
				Controller = Candidate;
				break;
			}
		}
	}
	const double CameraYaw = bRotateWithCamera && Controller && Controller->PlayerCameraManager
		? FRotator::NormalizeAxis(Controller->PlayerCameraManager->GetCameraRotation().Yaw) : 0.0;
	FMapView View;
	if (!ComputeView(LocalSize, Definition, CameraYaw, View) || !MapState || !Subsystem || !VisionSubsystem || !World)
	{
		PaintedDefinition.Reset();
		DrawnPingCount = 0;
		DrawnPassageDotCount = 0;
		bPaintedZoneEvents = false;
		bPaintedLocalJammed = false;
		bPaintedJamWarning = false;
		bPaintedJammedAllies = false;
		return Layer;
	}
	PaintedView = View;
	PaintedDefinition = Definition;
	PaintedLocalSize = LocalSize;
	PaintedMode = Mode;

	// 확장 맵은 여백을 포함한 뷰 범위로 그리기를 제한한다.
	const bool bClipToView = Mode == EASMapWidgetMode::Expanded;
	if (bClipToView)
	{
		OutDrawElements.PushClip(FSlateClippingZone(MakeGeometry(AllottedGeometry, View.Position, View.Size)));
	}

	FSlateRenderer* Renderer = FSlateApplication::IsInitialized() ? FSlateApplication::Get().GetRenderer() : nullptr;
	const bool bCanDrawCustomVerts = Renderer != nullptr;
	const FPaintContext Context{
		AllottedGeometry,
		OutDrawElements,
		View,
		*Definition,
		ColorAndOpacityTint,
		// 폰트 에셋을 비워 두고 크기만 지정해도 그 크기의 기본 굵은 폰트를 쓴다.
		LabelFont.HasValidFont() ? LabelFont : FCoreStyle::GetDefaultFontStyle("Bold", LabelFont.Size > 0.0f ? LabelFont.Size : 11.0f),
		bCanDrawCustomVerts,
		Renderer ? Renderer->GetResourceHandle(SolidBrush) : FSlateResourceHandle()};

	// 1~2. 지도 그림과 전장의 안개. 구역 상태는 안개 위에 그린다.
	const AASFogOfWarManager* FogManager = VisionSubsystem->GetFogOfWarManager();
	const UASVisionDefinition* VisionDefinition = FogManager ? FogManager->GetVisionDefinition() : nullptr;
	const bool bDrawFog = bShowFog && VisionDefinition && FogBrush.GetResourceObject();
	if (bClipToView && bCanDrawCustomVerts)
	{
		Layer = DrawExpandedMap(Context, *Subsystem, bDrawFog, Layer);
	}
	else
	{
		const auto DrawMapBrush = [&](const FSlateBrush& Brush, const FLinearColor& Tint)
		{
			++Layer;
			if (Renderer && CameraYaw != 0.0)
			{
				const FSlateResourceHandle Resource = Renderer->GetResourceHandle(Brush);
				if (Resource.IsValid())
				{
					const FVector2D Corners[] = {
						FVector2D::ZeroVector, FVector2D(1.0, 0.0), FVector2D::UnitVector, FVector2D(0.0, 1.0) };
					const FColor VertexColor = Tint.ToFColor(true);
					TArray<FSlateVertex> Vertices;
					Vertices.Reserve(UE_ARRAY_COUNT(Corners));
					for (const FVector2D& UV : Corners)
					{
						Vertices.Add(FSlateVertex::Make<ESlateVertexRounding::Disabled>(
							AllottedGeometry.GetAccumulatedRenderTransform(), FVector2f(View.UVToLocal(UV)),
							FVector2f(UV), VertexColor));
					}
					const TArray<SlateIndex> Indices = { 0, 1, 2, 0, 2, 3 };
					FSlateDrawElement::MakeCustomVerts(OutDrawElements, Layer, Resource, Vertices, Indices, nullptr, 0, 0);
					return;
				}
			}

			const FVector2D MapTopLeft = View.UVToLocal(FVector2D::ZeroVector, false);
			const FVector2D MapSize = View.UVToLocal(FVector2D::UnitVector, false) - MapTopLeft;
			DrawRect(OutDrawElements, Layer, AllottedGeometry, &Brush, MapTopLeft, MapSize, Tint);
		};
		if (MapTextureBrush.GetResourceObject())
		{
			DrawMapBrush(MapTextureBrush, ColorAndOpacityTint);
		}
		if (bDrawFog)
		{
			DrawMapBrush(FogBrush, FLinearColor::Black * ColorAndOpacityTint);
		}
	}

	// 구역 채우기와 경계선 사이에 확장 맵 이벤트 무늬를 그린다.
	UASMapViewModelSubsystem* ViewModelSubsystem = UASMapViewModelSubsystem::Get(this);
	const UASMapViewModel* ViewModel = ViewModelSubsystem ? ViewModelSubsystem->GetMapViewModel() : nullptr;
	const TConstArrayView<FASZoneEventMapEntry> ZoneEvents = Mode == EASMapWidgetMode::Expanded && ViewModel
		? MakeArrayView(ViewModel->GetZoneEventMapEntries()) : TConstArrayView<FASZoneEventMapEntry>();
	bPaintedZoneEvents = !ZoneEvents.IsEmpty();
	const int32 FillLayer = ++Layer;
	const int32 PatternLayer = Mode == EASMapWidgetMode::Expanded ? ++Layer : FillLayer;
	const int32 BorderLayer = ++Layer;
	++Layer; // BorderLayer + 1: 예고 구역 경계선은 이웃 구역 경계선 위에 그린다.
	const int32 LabelLayer = ++Layer;
	DrawZones(Context, *MapState, *Subsystem, ZoneEvents, FillLayer, PatternLayer, BorderLayer, LabelLayer);
	if (Controller)
	{
		DrawCameraView(Context, *Controller, LabelLayer + 3); // 이름표 글자 위에 그린다.
	}

	// 4. 캠프, 상자, Mass 적, 시야 대상, 보스, 퀘스트, 플레이어 순으로 그린다.
	const bool bLocalJammed = ViewModel && ViewModel->IsLocalJammed();
	bPaintedLocalJammed = bLocalJammed;
	bPaintedJamWarning = Mode == EASMapWidgetMode::Minimap && !bLocalJammed && ViewModel && ViewModel->IsLocalJamWarning();
	bPaintedJammedAllies = ViewModelSubsystem && !ViewModelSubsystem->GetJammedAllyGhosts().IsEmpty();
	Layer = LabelLayer + 4;
	const UASMapViewModelSubsystem::FMarkerData EmptyMarkerData;
	const UASMapViewModelSubsystem::FMarkerData& MarkerData = !bLocalJammed && ViewModelSubsystem
		? ViewModelSubsystem->GetMarkerData() : EmptyMarkerData;
	if (!bLocalJammed)
	{
		DrawCampMarkers(Context, Layer);
		Layer += 3;
		if (ViewModel)
		{
			for (const FASLootChestMapMarker& Chest : ViewModel->GetLootChestMarkers())
			{
				const EASMapIconType Type = Chest.bOpened ? EASMapIconType::LootChestOpened : EASMapIconType::LootChest;
				const FLinearColor* RarityColor = LootChestRarityColors.Find(Chest.Rarity);
				FLinearColor Color = RarityColor ? *RarityColor : InteractableColor;
				if (Chest.bOpened)
				{
					Color.A *= OpenedLootChestOpacity;
				}
				DrawMarker(Context, Type, Context.WorldToLocal(Chest.Location), MarkerSize, Color, Layer);
			}
		}
		Layer += 2;
		DrawLocationMarkers(Context, MarkerData.MassEnemyMarkerLocations, EASMapIconType::MassEnemy, EnemyColor, Layer);
		Layer += 2;
	}
	DrawVisibilityMarkers(Context, *VisionSubsystem, Layer, bLocalJammed);
	Layer += VisibilityMarkerLayerCount;
	if (!bLocalJammed)
	{
		DrawBossMarkers(Context, *VisionSubsystem, Layer);
		Layer += 2;
	}
	DrawQuestMarkers(Context, Layer);
	Layer += 3; // 플레이어 마커 바로 아래 레이어는 밤 스폰 링에 쓴다.

	constexpr int32 JammingLayerCount = 3;
	const int32 JammingLayer = Layer + PlayerLayerCount;
	const int32 LocalPlayerBaseLayer = bLocalJammed ? JammingLayer + JammingLayerCount : Layer;
	DrawPlayers(Context, *World, ViewModelSubsystem, Layer, LocalPlayerBaseLayer);
	Layer = LocalPlayerBaseLayer + PlayerLayerCount + (bPaintedJamWarning ? JammingLayerCount : 0);

	double MinimapHeaderHeight = 0.0;
	if (Mode == EASMapWidgetMode::Minimap && bShowMinimapHeader)
	{
		MinimapHeaderHeight = DrawMinimapHeader(Context, *MapState, Layer);
		Layer += 3;
	}
	if (bLocalJammed || bPaintedJamWarning)
	{
		DrawJammingOverlay(Context, *Subsystem, *World, JammingLayer, MinimapHeaderHeight, bPaintedJamWarning);
	}
	DrawPings(Context, Layer);
	if (DrawnPingCount > 0)
	{
		Layer += 2;
	}
	if (bClipToView)
	{
		OutDrawElements.PopClip();
	}
	return Layer;
}

void UASMapWidget::DrawJammingOverlay(const FPaintContext& Context, const UASMapWorldSubsystem& Subsystem, const UWorld& World,
	int32 Layer, double MinimapHeaderHeight, bool bWarningPreview) const
{
	using namespace ASMapWidgetPrivate;

	const double RealTime = World.GetRealTimeSeconds();
	bool bDropout = false;
	if (bWarningPreview)
	{
		if (FMath::Fmod(RealTime, FMath::Max<double>(0.01, JamWarningBurstInterval)) >= JamWarningBurstSeconds)
		{
			return;
		}
	}
	else
	{
		// 각 구간에서 신호가 끊기는 시점을 구간 번호로 정한다.
		const float SlotSeconds = FMath::Max(0.01f, JamDropoutIntervalSeconds);
		const float DropoutSeconds = FMath::Clamp(JamDropoutSeconds, 0.0f, SlotSeconds);
		const int32 SlotIndex = FMath::FloorToInt32(RealTime / SlotSeconds);
		const float DropoutStart = FRandomStream(SlotIndex).FRandRange(0.0f, SlotSeconds - DropoutSeconds);
		const double SlotTime = FMath::Fmod(RealTime, static_cast<double>(SlotSeconds));
		bDropout = SlotTime >= DropoutStart && SlotTime < DropoutStart + DropoutSeconds;
	}

	const bool bExpanded = Mode == EASMapWidgetMode::Expanded;
	const FVector2D Position = bExpanded ? Context.View.Position : FVector2D::ZeroVector;
	const FVector2D Size = bExpanded ? Context.View.Size : FVector2D(Context.Geometry.GetLocalSize());
	FLinearColor OverlayColor = (bDropout ? JamDropoutColor : JamOverlayColor) * Context.ColorAndOpacityTint;
	if (bWarningPreview)
	{
		OverlayColor.A *= 0.5f;
	}
	TArray<FLocalZoneTriangle> LocalZoneTriangles;
	FBox2D ZoneBounds(ForceInit);
	if (bExpanded)
	{
		TArray<FSlateVertex> Vertices;
		TArray<SlateIndex> Indices;
		const FColor VertexColor = OverlayColor.ToFColor(true);
		for (const AASMapZone* Zone : Subsystem.GetZones())
		{
			for (const TArray<FVector2D>& Triangles : GetCachedZoneArea(Zone).WorldTriangles)
			{
				for (int32 Index = 0; Index + 2 < Triangles.Num(); Index += 3)
				{
					FLocalZoneTriangle& Triangle = LocalZoneTriangles.AddDefaulted_GetRef();
					for (int32 Corner = 0; Corner < 3; ++Corner)
					{
						const FVector2D Local = Context.WorldToLocal(FVector(Triangles[Index + Corner], 0.0));
						Triangle.Points[Corner] = Local;
						Triangle.Bounds += Local;
						ZoneBounds += Local;
						if (Context.bCanDrawCustomVerts)
						{
							Indices.Add(static_cast<SlateIndex>(Vertices.Num()));
							Vertices.Add(FSlateVertex::Make<ESlateVertexRounding::Disabled>(
								Context.Geometry.GetAccumulatedRenderTransform(), FVector2f(Local),
								FVector2f(0.5f, 0.5f), VertexColor));
						}
					}
				}
			}
		}
		if (!ZoneBounds.bIsValid)
		{
			return;
		}
		if (!Vertices.IsEmpty())
		{
			FSlateDrawElement::MakeCustomVerts(Context.Out, Layer, Context.SolidResource,
				Vertices, Indices, nullptr, 0, 0);
		}
	}
	else
	{
		DrawRect(Context.Out, Layer, Context.Geometry, &SolidBrush, Position, Size, OverlayColor);
	}

	if (!bDropout)
	{
		// 그릴 때 쓴 로컬 삼각형으로 구역 안인지 검사한다.
		const auto IsInsideZone = [&LocalZoneTriangles](const FVector2D& Point)
		{
			for (const FLocalZoneTriangle& Triangle : LocalZoneTriangles)
			{
				const FBox2D& Bounds = Triangle.Bounds;
				if (Point.X < Bounds.Min.X || Point.X > Bounds.Max.X ||
					Point.Y < Bounds.Min.Y || Point.Y > Bounds.Max.Y)
				{
					continue;
				}

				const FVector2D& A = Triangle.Points[0];
				const FVector2D& B = Triangle.Points[1];
				const FVector2D& C = Triangle.Points[2];
				const double AB = (B - A) ^ (Point - A);
				const double BC = (C - B) ^ (Point - B);
				const double CA = (A - C) ^ (Point - C);
				if ((AB >= 0.0 && BC >= 0.0 && CA >= 0.0) ||
					(AB <= 0.0 && BC <= 0.0 && CA <= 0.0))
				{
					return true;
				}
			}
			return false;
		};

		// 삼각형을 띠의 위아래 경계로 자른다.
		const auto ClipBandEdge = [](TArrayView<const FVector2D> Points, double EdgeY, double InsideSign)
		{
			TArray<FVector2D, TInlineAllocator<5>> Clipped;
			if (Points.IsEmpty())
			{
				return Clipped;
			}

			FVector2D Previous = Points[Points.Num() - 1];
			double PreviousDistance = (Previous.Y - EdgeY) * InsideSign;
			for (const FVector2D& Point : Points)
			{
				const double Distance = (Point.Y - EdgeY) * InsideSign;
				if ((PreviousDistance < 0.0 && Distance > 0.0) || (PreviousDistance > 0.0 && Distance < 0.0))
				{
					const double Alpha = PreviousDistance / (PreviousDistance - Distance);
					Clipped.Emplace(FMath::Lerp(Previous.X, Point.X, Alpha), EdgeY);
				}
				if (Distance >= 0.0)
				{
					Clipped.Add(Point);
				}
				Previous = Point;
				PreviousDistance = Distance;
			}
			return Clipped;
		};

		const FVector2D BandMin = bExpanded
			? FVector2D(FMath::Max(Position.X, ZoneBounds.Min.X), FMath::Max(Position.Y, ZoneBounds.Min.Y)) : Position;
		const FVector2D BandMax = bExpanded
			? FVector2D(FMath::Min(Position.X + Size.X, ZoneBounds.Max.X), FMath::Min(Position.Y + Size.Y, ZoneBounds.Max.Y))
			: Position + Size;
		const double BandHalfHeight = (BandMax.Y - BandMin.Y) * JamBandHeightRatio * 0.5;
		const double BandCycle = FMath::Fmod(RealTime / FMath::Max(0.01f, JamBandPeriodSeconds), 1.0);
		const FLinearColor BandColor = JamBandColor * Context.ColorAndOpacityTint;
		for (int32 Index = 0; Index < JamBandCount; ++Index)
		{
			const double Phase = FMath::Fmod(BandCycle + static_cast<double>(Index) / JamBandCount, 1.0);
			const double Center = FMath::Lerp(BandMin.Y, BandMax.Y, Phase);
			const double Top = FMath::Max(BandMin.Y, Center - BandHalfHeight);
			const double Bottom = FMath::Min(BandMax.Y, Center + BandHalfHeight);
			if (!bExpanded)
			{
				DrawRect(Context.Out, Layer + 1, Context.Geometry, &SolidBrush, FVector2D(BandMin.X, Top),
					FVector2D(BandMax.X - BandMin.X, Bottom - Top), BandColor);
				continue;
			}

			if (Top >= Bottom || BandMin.X >= BandMax.X)
			{
				continue;
			}
			if (Context.bCanDrawCustomVerts)
			{
				TArray<FSlateVertex> BandVertices;
				TArray<SlateIndex> BandIndices;
				const FColor BandVertexColor = BandColor.ToFColor(true);
				for (const FLocalZoneTriangle& Triangle : LocalZoneTriangles)
				{
					if (Triangle.Bounds.Max.Y <= Top || Triangle.Bounds.Min.Y >= Bottom)
					{
						continue;
					}

					const auto TopClipped = ClipBandEdge(MakeArrayView(Triangle.Points), Top, 1.0);
					const auto Polygon = ClipBandEdge(MakeArrayView(TopClipped), Bottom, -1.0);
					if (Polygon.Num() < 3)
					{
						continue;
					}

					const int32 FirstVertex = BandVertices.Num();
					for (const FVector2D& Point : Polygon)
					{
						BandVertices.Add(FSlateVertex::Make<ESlateVertexRounding::Disabled>(
							Context.Geometry.GetAccumulatedRenderTransform(), FVector2f(Point),
							FVector2f(0.5f, 0.5f), BandVertexColor));
					}
					for (int32 Corner = 1; Corner + 1 < Polygon.Num(); ++Corner)
					{
						BandIndices.Add(static_cast<SlateIndex>(FirstVertex));
						BandIndices.Add(static_cast<SlateIndex>(FirstVertex + Corner));
						BandIndices.Add(static_cast<SlateIndex>(FirstVertex + Corner + 1));
					}
				}
				if (!BandIndices.IsEmpty())
				{
					FSlateDrawElement::MakeCustomVerts(Context.Out, Layer + 1, Context.SolidResource,
						BandVertices, BandIndices, nullptr, 0, 0);
				}
				continue;
			}

			// 커스텀 정점을 쓸 수 없으면 띠 조각을 이어 그린다.
			constexpr double SegmentWidth = 6.0;
			const double BandY = (Top + Bottom) * 0.5;
			double RunStart = BandMin.X;
			for (double Left = BandMin.X; Left < BandMax.X;)
			{
				const double Right = FMath::Min(Left + SegmentWidth, BandMax.X);
				const bool bInside = IsInsideZone(FVector2D((Left + Right) * 0.5, BandY));
				if (!bInside || Right == BandMax.X)
				{
					const double RunEnd = bInside ? Right : Left;
					if (RunEnd > RunStart)
					{
						DrawRect(Context.Out, Layer + 1, Context.Geometry, &SolidBrush, FVector2D(RunStart, Top),
							FVector2D(RunEnd - RunStart, Bottom - Top), BandColor);
					}
					RunStart = Right;
				}
				Left = Right;
			}
		}

		constexpr int32 MaxNoiseCount = 900;
		const FVector2D NoiseOrigin = bExpanded ? ZoneBounds.Min : Position;
		const FVector2D NoiseSize = bExpanded ? ZoneBounds.GetSize() : Size;
		const double NoiseCountForArea = NoiseSize.X * NoiseSize.Y * JamNoiseDensity / 10000.0;
		const int32 NoiseCount = FMath::FloorToInt32(FMath::Clamp(NoiseCountForArea, 0.0, static_cast<double>(MaxNoiseCount)));
		const int32 FrameIndex = FMath::FloorToInt32(RealTime / FMath::Max(0.01f, JamNoiseFrameSeconds));
		const FMapView& View = Context.View;
		FJamNoiseCache& Cache = JamNoiseCache;
		const bool bViewChanged = bExpanded && (Cache.View.Position != View.Position || Cache.View.Size != View.Size
			|| Cache.View.UVMin != View.UVMin || Cache.View.UVMax != View.UVMax || Cache.View.Pivot != View.Pivot
			|| Cache.View.RotationCos != View.RotationCos || Cache.View.RotationSin != View.RotationSin);
		if (Cache.FrameIndex != FrameIndex || Cache.Count != NoiseCount || Cache.Origin != NoiseOrigin
			|| Cache.Size != NoiseSize || bViewChanged || Cache.ZoneTriangles != LocalZoneTriangles)
		{
			Cache.FrameIndex = FrameIndex;
			Cache.Count = NoiseCount;
			Cache.Origin = NoiseOrigin;
			Cache.Size = NoiseSize;
			Cache.View = View;
			Cache.ZoneTriangles = LocalZoneTriangles;
			Cache.Streaks.Reset(NoiseCount);

			FRandomStream Random(FrameIndex);
			for (int32 Index = 0; Index < NoiseCount; ++Index)
			{
				const double X = Random.FRand() * NoiseSize.X;
				const double Y = Random.FRand() * NoiseSize.Y;
				const double Width = FMath::Min<double>(Random.FRandRange(2.0f, 16.0f), NoiseSize.X - X);
				const double Height = FMath::Min<double>(Random.FRandRange(1.0f, 3.0f), NoiseSize.Y - Y);
				const FVector2D StreakPosition = NoiseOrigin + FVector2D(X, Y);
				const FVector2D StreakSize(Width, Height);
				const float Opacity = Random.FRandRange(0.4f, 1.0f);
				// 줄무늬 중심이 구역과 지도 표시 범위 안에 들어올 때만 저장한다.
				const FVector2D StreakCenter = StreakPosition + StreakSize * 0.5;
				if (!bExpanded || (IsInsideZone(StreakCenter) && IsInsideExpandedMapContent(StreakCenter)))
				{
					Cache.Streaks.Add({StreakPosition, StreakSize, Opacity});
				}
			}
		}

		const FLinearColor NoiseColor = JamNoiseColor * Context.ColorAndOpacityTint;
		for (const FJamNoiseStreak& Streak : Cache.Streaks)
		{
			FLinearColor StreakColor = NoiseColor;
			StreakColor.A *= Streak.Opacity;
			DrawRect(Context.Out, Layer + 1, Context.Geometry, &SolidBrush, Streak.Position, Streak.Size, StreakColor);
		}
	}

	if (bWarningPreview)
	{
		return;
	}

	const FText& LabelText = bDropout ? JamDropoutLabelText : JamLabelText;
	const FVector2D TextSize = Context.bCanDrawCustomVerts
		? FVector2D(FSlateApplication::Get().GetRenderer()->GetFontMeasureService()->Measure(LabelText, Context.Font))
		: FVector2D(80.0, 12.0);
	const FVector2D LabelTop = bExpanded ? FVector2D(ZoneBounds.GetCenter().X, ZoneBounds.Min.Y)
		: Position + FVector2D(Size.X * 0.5, MinimapHeaderHeight);
	const FVector2D LabelCenter = LabelTop + FVector2D(0.0, JamLabelTopPadding + TextSize.Y * 0.5);
	DrawCenteredText(Context.Out, Layer + 2, Context.Geometry, LabelText, Context.Font, TextSize,
		LabelCenter, JamLabelColor * Context.ColorAndOpacityTint);
}

void UASMapWidget::DrawPings(const FPaintContext& Context, int32 Layer) const
{
	using namespace ASMapWidgetPrivate;
	DrawnPingCount = 0;
	const UASPingSubsystem* Subsystem = UASPingSubsystem::Get(this);
	if (!Subsystem)
	{
		return;
	}
	const TArray<FASPingState> Pings = Subsystem->GetActivePings();
	FSlateRenderer* Renderer = FSlateApplication::IsInitialized() ? FSlateApplication::Get().GetRenderer() : nullptr;
	if (Pings.IsEmpty() || !Renderer)
	{
		return;
	}

	const FVector2D LocalSize = Context.Geometry.GetLocalSize();
	const FSlateFontInfo Font = FCoreStyle::GetDefaultFontStyle(TEXT("Bold"), 9);
	const TSharedRef<FSlateFontMeasure> FontMeasure = Renderer->GetFontMeasureService();
	constexpr float Radius = 9.0f;
	const FVector2D Diameter(Radius * 2.0);
	for (const FASPingState& Ping : Pings)
	{
		const FVector2D Position = Context.WorldToLocal(Ping.Location);
		const FVector2D Clamped = Mode == EASMapWidgetMode::Minimap
			? Position.ComponentMax(FVector2D::ZeroVector).ComponentMin(LocalSize)
			: Context.View.ClampToBounds(Position);
		if (!Position.Equals(Clamped))
		{
			continue;
		}

		const float Age = FMath::Max(0.0f, UASPingSubsystem::GetPingAge(this, Ping));
		const float Fade = FMath::Clamp(ASPing::DurationSeconds - Age, 0.0f, 1.0f);
		FLinearColor Color = UASPingSubsystem::GetTypeColor(Ping.Type) * Context.ColorAndOpacityTint;
		Color.A *= Fade;
		if (Color.A <= 0.0f)
		{
			continue;
		}
		FLinearColor Outline = UASPingSubsystem::GetPlayerColor(Ping.Owner.Get()) * Context.ColorAndOpacityTint;
		Outline.A *= Fade;

		if (Age < 1.0f)
		{
			const FLinearColor Pulse = Color.CopyWithNewOpacity(Color.A * (1.0f - Age));
			DrawRing(Context.Out, Layer, Context.Geometry, Position, Radius + 2.0f + 16.0f * Age, 1.0f, 1.5f, Pulse);
		}
		const FSlateRoundedBoxBrush Disc(FLinearColor::White, Outline, 2.0f);
		DrawRect(Context.Out, Layer + 1, Context.Geometry, &Disc, Position - FVector2D(Radius), Diameter, Color);

		const FLinearColor TextColor = (Color.GetLuminance() > 0.35f ? FLinearColor::Black : FLinearColor::White)
			.CopyWithNewOpacity(Color.A);
		const FSlateBrush* Icon = PingIcons.Find(Ping.Type);
		if (Icon && (Icon->GetResourceObject() || !Icon->GetResourceName().IsNone()))
		{
			const FVector2D IconSize(Radius * 1.4f);
			DrawRect(Context.Out, Layer + 2, Context.Geometry, Icon, Position - IconSize * 0.5, IconSize, TextColor);
		}
		else
		{
			const TCHAR* Glyph = TEXT("•");
			switch (Ping.Type)
			{
			case EASPingType::Danger: Glyph = TEXT("!"); break;
			case EASPingType::OnMyWay: Glyph = TEXT("→"); break;
			case EASPingType::Help: Glyph = TEXT("?"); break;
			case EASPingType::Enemy: Glyph = TEXT("×"); break;
			default: break;
			}
			const FText Text = FText::AsCultureInvariant(Glyph);
			DrawCenteredText(Context.Out, Layer + 2, Context.Geometry, Text, Font, FontMeasure->Measure(Text, Font),
				Position, TextColor);
		}
		++DrawnPingCount;
	}
}

float UASMapWidget::GetPendingPulse(bool bCanDrawCustomVerts) const
{
	// 예고 구역은 밤 내내 고정 표시(중간값)하고, 낮이 오기 전 마지막 PendingRisePulseLastSeconds초만 깜빡인다.
	if (!bCanDrawCustomVerts)
	{
		return 1.0f;
	}
	const AASGameState* GameState = GetWorld() ? GetWorld()->GetGameState<AASGameState>() : nullptr;
	const bool bPulseNow = PendingRisePulseLastSeconds <= 0.0f || !GameState
		|| GameState->GetPhaseRemainingTime() <= PendingRisePulseLastSeconds;
	return bPulseNow
		? static_cast<float>(0.5 + 0.5 * FMath::Sin(UE_DOUBLE_TWO_PI * FSlateApplication::Get().GetCurrentTime()
			/ FMath::Max(PendingRisePulseSeconds, 0.1f)))
		: 0.5f;
}

double UASMapWidget::DrawMinimapHeader(const FPaintContext& Context, const UASMapStateComponent& MapState, int32 Layer) const
{
	using namespace ASMapWidgetPrivate;

	// 구역 HUD 뷰모델 값(경계에서 잠깐 유지하는 처리 포함)을 그대로 보여 준다.
	const UASMapViewModelSubsystem* Subsystem = UASMapViewModelSubsystem::Get(this);
	const UASZoneHudViewModel* ZoneHud = Subsystem ? Subsystem->GetZoneHudViewModel() : nullptr;
	if (!ZoneHud)
	{
		return 0.0;
	}
	const FASZoneHudInfo& Info = ZoneHud->GetInfo();
	const FVector2D LocalSize = FVector2D(Context.Geometry.GetLocalSize());
	const FText Name = Info.bInZone ? Info.DisplayName : LOCTEXT("MinimapHeaderOutside", "구역 밖");
	const bool bMeasure = Context.bCanDrawCustomVerts;
	const auto Measure = [&Context, bMeasure](const FText& Text)
	{
		return bMeasure
			? FVector2D(FSlateApplication::Get().GetRenderer()->GetFontMeasureService()->Measure(Text, Context.Font))
			: FVector2D(80.0, 12.0);
	};
	const FVector2D NameSize = Measure(Name);
	// 띠 높이는 글자 크기를 따라간다.
	const double Height = FMath::Max(22.0, FMath::RoundToDouble(NameSize.Y + 8.0));
	DrawRect(Context.Out, Layer, Context.Geometry, &SolidBrush, FVector2D::ZeroVector, FVector2D(LocalSize.X, Height),
		FLinearColor(0.0f, 0.0f, 0.0f, 0.7f) * Context.ColorAndOpacityTint);

	const double CenterY = Height * 0.5;
	double X = 4.0;
	if (MinimapHeaderAccentColor.A > 0.0f)
	{
		constexpr double AccentWidth = 3.0;
		DrawRect(Context.Out, Layer + 1, Context.Geometry, &SolidBrush, FVector2D(X, CenterY - 7.0),
			FVector2D(AccentWidth, 14.0), MinimapHeaderAccentColor * Context.ColorAndOpacityTint);
		X += AccentWidth + 5.0;
	}
	if (Info.bInZone)
	{
		const FASZoneRuntimeState* State = MapState.GetSnapshot().FindZone(Info.ZoneId);
		const int32 Danger = Info.DangerLevel;
		const int32 PendingDelta = State ? State->GetPendingDangerDelta() : 0;
		const bool bPending = PendingDelta != 0;
		const int32 NextDanger = FMath::Clamp(Danger + PendingDelta, ASMap::MinDangerLevel, ASMap::MaxDangerLevel);
		const FText Badge = bPending
			? FText::Format(LOCTEXT("ZoneBadgePending", "{0}→{1}"), FText::AsNumber(Danger), FText::AsNumber(NextDanger))
			: FText::AsNumber(Danger);
		const FVector2D BadgeTextSize = Measure(Badge);
		const FVector2D BadgeSize(BadgeTextSize.X + 8.0, Height - 4.0);
		const FVector2D BadgePos(X, 2.0);
		FLinearColor BadgeColor = bPending
			? FMath::Lerp(Context.Definition.GetDangerColor(Danger), Context.Definition.GetDangerColor(NextDanger),
				GetPendingPulse(Context.bCanDrawCustomVerts))
			: Context.Definition.GetDangerColor(Danger);
		BadgeColor.A = 1.0f;
		if (bPending)
		{
			// 다음 낮 예고는 구역 테두리와 같은 색으로 배지를 두른다.
			const FLinearColor PendingColor = PendingDelta > 0 ? PendingRiseColor : PendingDropColor;
			DrawRect(Context.Out, Layer + 1, Context.Geometry, &SolidBrush, BadgePos - FVector2D(1.5, 1.5),
				BadgeSize + FVector2D(3.0, 3.0), PendingColor * Context.ColorAndOpacityTint);
		}
		DrawRect(Context.Out, Layer + 1, Context.Geometry, &SolidBrush, BadgePos, BadgeSize, BadgeColor * Context.ColorAndOpacityTint);
		const FLinearColor BadgeTextColor = BadgeColor.GetLuminance() > 0.5f ? FLinearColor(0.05f, 0.05f, 0.05f, 1.0f) : FLinearColor::White;
		DrawCenteredText(Context.Out, Layer + 2, Context.Geometry, Badge, Context.Font, BadgeTextSize,
			BadgePos + BadgeSize * 0.5, BadgeTextColor * Context.ColorAndOpacityTint);
		X += BadgeSize.X + 5.0;
	}
	DrawCenteredText(Context.Out, Layer + 2, Context.Geometry, Name, Context.Font, NameSize,
		FVector2D(X + NameSize.X * 0.5, CenterY), FLinearColor::White * Context.ColorAndOpacityTint);
	return Height;
}

void UASMapWidget::DrawZones(const FPaintContext& Context, const UASMapStateComponent& MapState, const UASMapWorldSubsystem& Subsystem,
	TConstArrayView<FASZoneEventMapEntry> ZoneEvents, int32 FillLayer, int32 PatternLayer, int32 BorderLayer, int32 LabelLayer) const
{
	using namespace ASMapWidgetPrivate;

	DrawnPassageDotCount = 0;
	const TArray<AASMapZone*>& Zones = Subsystem.GetZones();
	for (auto It = ZoneAreaCache.CreateIterator(); It; ++It)
	{
		if (!It.Key().IsValid() || !Zones.Contains(It.Key().Get()))
		{
			It.RemoveCurrent();
		}
	}

	const bool bUseLabelPlate = bShowZoneLabelPlates && Context.bCanDrawCustomVerts;
	const UASZoneEffectDefinition* Effects = Context.Definition.ZoneEffectDefinition.Get();
	const FASMapStateSnapshot& Snapshot = MapState.GetSnapshot();
	const float Pulse = GetPendingPulse(Context.bCanDrawCustomVerts);
	for (const AASMapZone* Zone : Zones)
	{
		const FASZoneRuntimeState* State = Snapshot.FindZone(Zone->GetZoneId());
		const int32 Danger = State ? State->DangerLevel : ASMap::MinDangerLevel;
		const int32 PendingDelta = State ? State->GetPendingDangerDelta() : 0;
		const bool bPending = PendingDelta != 0;
		const int32 NextDanger = FMath::Clamp(Danger + PendingDelta, ASMap::MinDangerLevel, ASMap::MaxDangerLevel);
		const FLinearColor DangerColor = Context.Definition.GetDangerColor(Danger);
		const FLinearColor ZoneColor = bPending
			? FMath::Lerp(DangerColor, Context.Definition.GetDangerColor(NextDanger), Pulse)
			: DangerColor;

		FZoneAreaCache& Area = GetCachedZoneArea(Zone);
		FLinearColor Fill = ZoneColor;
		const float Opacity = GetZoneFillOpacity(Danger);
		Fill.A = bPending ? FMath::Lerp(Opacity, GetZoneFillOpacity(NextDanger), Pulse) : Opacity;
		Fill *= Context.ColorAndOpacityTint;
		const auto DrawZoneArea = [&](int32 Layer, const FSlateResourceHandle& Resource, const FColor& VertexColor, float TileSize)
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
					const FVector2D& Point = Triangles[Index];
					const FVector2f Local(Context.WorldToLocal(FVector(Point, 0.0)));
					const FVector2f UV = TileSize > 0.0f
						// 지도 회전을 같이 적용해 무늬 방향을 화면에 맞춘다(빗줄기·주사선이 기울지 않게).
						? FVector2f(Context.View.Rotate(FVector2D(Point.Y, -Point.X)) / TileSize) : FVector2f(0.5f, 0.5f);
					Vertices.Add(FSlateVertex::Make<ESlateVertexRounding::Disabled>(
						Context.Geometry.GetAccumulatedRenderTransform(), Local, UV, VertexColor));
					Indices.Add(static_cast<SlateIndex>(Index));
				}
				FSlateDrawElement::MakeCustomVerts(Context.Out, Layer, Resource, Vertices, Indices, nullptr, 0, 0);
			}
		};
		if (Context.bCanDrawCustomVerts && Fill.A > 0.0f)
		{
			DrawZoneArea(FillLayer, Context.SolidResource, Fill.ToFColor(true), 0.0f);
		}

		const FASZoneEventMapEntry* Entry = ZoneEvents.FindByPredicate([Zone](const FASZoneEventMapEntry& Candidate)
		{
			return Candidate.ZoneId == Zone->GetZoneId();
		});
		const FASZoneEventSettings* Event = Entry && Effects ? Effects->FindEvent(Entry->EventId) : nullptr;
		const bool bShowEvent = Event && Event->MapPatternColor.A > 0.0f;
		if (bShowEvent && Context.bCanDrawCustomVerts)
		{
			FLinearColor PatternColor = Event->MapPatternColor * Context.ColorAndOpacityTint;
			if (!Entry->bActive)
			{
				const double Phase = UE_DOUBLE_TWO_PI * ZoneEventWarningPulseHz * FSlateApplication::Get().GetCurrentTime();
				PatternColor.A *= ZoneEventWarningOpacity * static_cast<float>(0.5 + 0.5 * FMath::Sin(Phase));
			}
			const FSlateBrush* Brush = ZoneEventPatternBrushes.Find(Event->EventId);
			const FSlateResourceHandle PatternResource = Brush
				? FSlateApplication::Get().GetRenderer()->GetResourceHandle(*Brush) : FSlateResourceHandle();
			DrawZoneArea(PatternLayer, PatternResource.IsValid() ? PatternResource : Context.SolidResource,
				PatternColor.ToFColor(true), PatternResource.IsValid() ? Event->MapPatternTileSize : 0.0f);
		}

		if (ZoneBorderThickness > 0.0f && ZoneBorderOpacity > 0.0f)
		{
			const FLinearColor PendingColor = PendingDelta > 0 ? PendingRiseColor : PendingDropColor;
			FLinearColor Border = bPending ? PendingColor : DangerColor;
			// 예고 경계선은 이웃 구역 경계선을 덮도록 불투명도를 유지하고 굵기로 깜빡인다.
			Border.A = ZoneBorderOpacity;
			// 기본 굵기 기준으로 조금만 부풀려 통로 점과 지도를 가리지 않게 한다.
			const float BorderThickness = bPending ? ZoneBorderThickness * FMath::Lerp(1.0f, 1.5f, Pulse) : ZoneBorderThickness;
			const int32 SegmentLayer = bPending ? BorderLayer + 1 : BorderLayer;
			for (const TArray<FVector2D>& Chain : Area.WorldBorderChains)
			{
				TArray<FVector2f> Points;
				Points.Reserve(Chain.Num());
				for (const FVector2D& Point : Chain)
				{
					Points.Add(FVector2f(Context.WorldToLocal(FVector(Point, 0.0))));
				}
				FSlateDrawElement::MakeLines(Context.Out, SegmentLayer, Context.Geometry.ToPaintGeometry(), Points,
					ESlateDrawEffect::None, Border * Context.ColorAndOpacityTint, true, BorderThickness);
			}
			// 통로 자리는 둥근 점으로 잇는다. 선 굵기는 화면 픽셀이므로 위젯 배율로 나눠 로컬 지름을 맞춘다.
			const float LayoutScale = FMath::Max(Context.Geometry.GetAccumulatedLayoutTransform().GetScale(), UE_KINDA_SMALL_NUMBER);
			const FVector2D DotSize(BorderThickness * PassageDotScale / LayoutScale);
			// 간격은 깜빡이지 않는 기본 굵기로 정해 예고 중에도 점 개수와 위치가 바뀌지 않게 한다.
			const double DotSpacing = ZoneBorderThickness * PassageDotScale / LayoutScale * PassageDotSpacing;
			if (DotSize.X > 0.0)
			{
				// 점 간격은 화면 기준(지름의 배수)이라 확장 맵과 확대한 미니맵에서 같은 밀도로 보인다.
				TArray<TArray<FVector2D>> LocalChains;
				LocalChains.Reserve(Area.WorldPassageChains.Num());
				for (const TArray<FVector2D>& Chain : Area.WorldPassageChains)
				{
					TArray<FVector2D>& Local = LocalChains.AddDefaulted_GetRef();
					Local.Reserve(Chain.Num());
					for (const FVector2D& Point : Chain)
					{
						Local.Add(Context.WorldToLocal(FVector(Point, 0.0)));
					}
				}
				const TArray<FVector2D> Dots = MakeDots(LocalChains, DotSpacing);
				DrawnPassageDotCount += Dots.Num();
				for (const FVector2D& Dot : Dots)
				{
					DrawRect(Context.Out, SegmentLayer, Context.Geometry, &CircleBrush, Dot - DotSize * 0.5, DotSize,
						Border * Context.ColorAndOpacityTint);
				}
			}
		}

		if (bShowZoneLabels)
		{
			const FVector2D Center = Context.WorldToLocal(Zone->GetZoneCenter());
			const FText DisplayName = Zone->GetDisplayName();
			const bool bLabelChanged = Area.DangerLevel != Danger || Area.PendingDelta != PendingDelta
				|| Area.bUseLabelPlate != bUseLabelPlate || !Area.DisplayName.EqualTo(DisplayName);
			if (bLabelChanged)
			{
				Area.DangerLevel = Danger;
				Area.PendingDelta = PendingDelta;
				Area.bUseLabelPlate = bUseLabelPlate;
				Area.DisplayName = DisplayName;
				const FText DangerText = FText::AsNumber(Danger);
				if (bUseLabelPlate)
				{
					Area.Label = DisplayName;
					Area.BadgeText = bPending
						? FText::Format(LOCTEXT("ZoneBadgePending", "{0}→{1}"), DangerText, FText::AsNumber(NextDanger))
						: DangerText;
				}
				else
				{
					Area.Label = bPending
						? FText::Format(LOCTEXT("ZoneLabelPending", "{0} [{1}→{2}]"), DisplayName, DangerText, FText::AsNumber(NextDanger))
						: FText::Format(LOCTEXT("ZoneLabel", "{0} [{1}]"), DisplayName, DangerText);
				}
			}
			if (bLabelChanged || !Area.Font.IsIdenticalTo(Context.Font))
			{
				Area.Font = Context.Font;
				if (Context.bCanDrawCustomVerts)
				{
					const TSharedRef<FSlateFontMeasure> Measure = FSlateApplication::Get().GetRenderer()->GetFontMeasureService();
					Area.LabelSize = FVector2D(Measure->Measure(Area.Label, Context.Font));
					if (bUseLabelPlate)
					{
						Area.BadgeSize = FVector2D(Measure->Measure(Area.BadgeText, Context.Font));
					}
				}
				else
				{
					Area.LabelSize = FVector2D(120.0, 16.0);
				}
			}

			constexpr double PaddingX = 4.0;
			constexpr double PaddingY = 2.0;
			constexpr double Gap = 3.0;
			const double BadgeWidth = Area.BadgeSize.X + 6.0;
			const FVector2D PlateSize = bUseLabelPlate
				? FVector2D(BadgeWidth + Gap + Area.LabelSize.X + 2.0 * PaddingX,
					FMath::Max(Area.LabelSize.Y, Area.BadgeSize.Y) + 2.0 * PaddingY)
				: Area.LabelSize;
			const FVector2D PlatePosition = Center - PlateSize * 0.5;
			if (bShowEvent && Entry->bActive)
			{
				const FVector2D BarPosition = PlatePosition + FVector2D(0.0, PlateSize.Y + ZoneEventProgressGap);
				DrawRect(Context.Out, LabelLayer + 1, Context.Geometry, &SolidBrush, BarPosition,
					FVector2D(PlateSize.X, ZoneEventProgressHeight), ZoneEventProgressBackColor * Context.ColorAndOpacityTint);
				FLinearColor BarColor = Event->MapPatternColor;
				BarColor.A = 1.0f;
				DrawRect(Context.Out, LabelLayer + 2, Context.Geometry, &SolidBrush, BarPosition,
					FVector2D(PlateSize.X * Entry->RemainingRatio, ZoneEventProgressHeight), BarColor * Context.ColorAndOpacityTint);
			}

			if (!bUseLabelPlate)
			{
				DrawCenteredText(Context.Out, LabelLayer, Context.Geometry, Area.Label, Context.Font, Area.LabelSize,
					Center, Context.ColorAndOpacityTint);
				continue;
			}

			const FVector2D BadgePosition = PlatePosition + FVector2D(PaddingX, 0.0);
			FLinearColor BadgeColor = ZoneColor;
			BadgeColor.A = 1.0f;
			const FLinearColor BadgeTextColor = BadgeColor.GetLuminance() > 0.5f
				? FLinearColor(0.05f, 0.05f, 0.05f, 1.0f)
				: FLinearColor::White;

			DrawRect(Context.Out, LabelLayer, Context.Geometry, &SolidBrush, PlatePosition, PlateSize,
				ZoneLabelPlateColor * Context.ColorAndOpacityTint);
			DrawRect(Context.Out, LabelLayer + 1, Context.Geometry, &SolidBrush, BadgePosition, FVector2D(BadgeWidth, PlateSize.Y),
				BadgeColor * Context.ColorAndOpacityTint);
			DrawCenteredText(Context.Out, LabelLayer + 2, Context.Geometry, Area.BadgeText, Context.Font, Area.BadgeSize,
				FVector2D(BadgePosition.X + BadgeWidth * 0.5, Center.Y), BadgeTextColor * Context.ColorAndOpacityTint);
			DrawCenteredText(Context.Out, LabelLayer + 2, Context.Geometry, Area.Label, Context.Font, Area.LabelSize,
				FVector2D(BadgePosition.X + BadgeWidth + Gap + Area.LabelSize.X * 0.5, Center.Y), Context.ColorAndOpacityTint);
		}
	}
}

void UASMapWidget::DrawCameraView(const FPaintContext& Context, const APlayerController& Controller, int32 Layer) const
{
	if (!bShowCameraView || CameraViewThickness <= 0.0f || CameraViewMaxDistance <= 0.0f)
	{
		return;
	}

	int32 Width, Height;
	Controller.GetViewportSize(Width, Height);
	if (Width <= 0 || Height <= 0)
	{
		return;
	}

	double GroundZ;
	if (const APawn* ViewPawn = UASMapFunctionLibrary::GetLocalViewPawn(this))
	{
		GroundZ = ViewPawn->GetActorLocation().Z;
	}
	else
	{
		// 시점 폰이 없으면 카메라 아래 10m를 기준 평면으로 쓴다.
		FVector CameraLocation;
		FRotator CameraRotation;
		Controller.GetPlayerViewPoint(CameraLocation, CameraRotation);
		GroundZ = CameraLocation.Z - 1000.0;
	}

	const FVector2f ViewportSize(static_cast<float>(Width), static_cast<float>(Height));
	const FVector2f Corners[] = {
		FVector2f::ZeroVector, FVector2f(ViewportSize.X, 0.0f), ViewportSize, FVector2f(0.0f, ViewportSize.Y) };
	TArray<FVector2f> Points;
	Points.Reserve(UE_ARRAY_COUNT(Corners) + 1);
	for (const FVector2f& Corner : Corners)
	{
		FVector RayOrigin, RayDirection;
		if (!Controller.DeprojectScreenPositionToWorld(Corner.X, Corner.Y, RayOrigin, RayDirection))
		{
			return;
		}

		const double HitDistance = FMath::Abs(RayDirection.Z) > UE_SMALL_NUMBER ? (GroundZ - RayOrigin.Z) / RayDirection.Z : -1.0;
		// 교차점이 없거나 수평으로 최대 거리보다 멀면 광선의 수평 방향으로 최대 거리까지만 그린다.
		const FVector Hit = RayOrigin + RayDirection * HitDistance;
		FVector GroundPoint = HitDistance >= 0.0 && FVector::Dist2D(RayOrigin, Hit) <= CameraViewMaxDistance
			? Hit
			: RayOrigin + RayDirection.GetSafeNormal2D() * CameraViewMaxDistance;
		GroundPoint.Z = GroundZ;
		Points.Add(FVector2f(Context.WorldToLocal(GroundPoint)));
	}
	if (bRotateWithCamera && Controller.PlayerCameraManager)
	{
		// 화면 위쪽과 아래쪽 변의 높이, 두 변의 평균 너비로 직사각형을 그린다.
		const float TopY = (Points[0].Y + Points[1].Y) * 0.5f;
		const float BottomY = (Points[2].Y + Points[3].Y) * 0.5f;
		const float CenterX = (Points[0].X + Points[1].X + Points[2].X + Points[3].X) * 0.25f;
		const float HalfWidth = (FMath::Abs(Points[1].X - Points[0].X) + FMath::Abs(Points[2].X - Points[3].X)) * 0.25f;
		Points[0] = FVector2f(CenterX - HalfWidth, TopY);
		Points[1] = FVector2f(CenterX + HalfWidth, TopY);
		Points[2] = FVector2f(CenterX + HalfWidth, BottomY);
		Points[3] = FVector2f(CenterX - HalfWidth, BottomY);
	}
	Points.Add(FVector2f(Points[0]));

	const float Thickness = CameraViewThickness * Context.Geometry.GetAccumulatedLayoutTransform().GetScale();
	FSlateDrawElement::MakeLines(Context.Out, Layer, Context.Geometry.ToPaintGeometry(), MoveTemp(Points),
		ESlateDrawEffect::None, CameraViewColor * Context.ColorAndOpacityTint, true, Thickness);
}

void UASMapWidget::DrawVisibilityMarkers(const FPaintContext& Context, const UASVisionWorldSubsystem& VisionSubsystem,
	int32 Layer, bool bLocalJammed) const
{
	using namespace ASMapWidgetPrivate;

	const int32 LocalTeam = UASVisionFunctionLibrary::GetLocalTeamId(this);
	const AASFogOfWarManager* FogManager = VisionSubsystem.GetFogOfWarManager();
	for (const UASVisibilityComponent* Target : VisionSubsystem.GetVisibilityTargets())
	{
		const AActor* Owner = Target->GetOwner();
		const EASMapMarkerType MarkerType = Target->GetMarkerType();
		// 보스는 DrawBossMarkers가 따로 그린다.
		if (!Owner || !Target->ShouldShowOnMap() || MarkerType == EASMapMarkerType::Boss
			|| (bLocalJammed && (MarkerType == EASMapMarkerType::Enemy || MarkerType == EASMapMarkerType::Elite
				|| MarkerType == EASMapMarkerType::Interactable))
			|| (FogManager ? !FogManager->IsTargetVisibleOnLocalMap(Target) : !Target->IsVisibleToTeam(LocalTeam)))
		{
			continue;
		}

		if (const AASMonsterCharacter* Monster = Cast<AASMonsterCharacter>(Owner); Monster && Monster->IsDead())
		{
			continue;
		}

		EASMapIconType IconType;
		const FLinearColor Color = GetMarkerColor(static_cast<uint8>(MarkerType), IconType);
		const int32 Rank = static_cast<int32>(GetVisibilityMarkerRank(MarkerType));
		DrawMarker(Context, IconType, Context.WorldToLocal(Owner->GetActorLocation()), MarkerSize, Color,
			Layer + VisibilityMarkerLayersPerType * Rank);
	}
}

void UASMapWidget::DrawBossMarkers(const FPaintContext& Context, const UASVisionWorldSubsystem& VisionSubsystem, int32 Layer) const
{
	EASMapIconType IconType;
	const FLinearColor Color = GetMarkerColor(static_cast<uint8>(EASMapMarkerType::Boss), IconType);
	for (const UASVisibilityComponent* Target : VisionSubsystem.GetVisibilityTargets())
	{
		const AASMonsterCharacter* Monster = Cast<AASMonsterCharacter>(Target->GetOwner());
		if (!Monster || Monster->IsDead() || !Target->ShouldShowOnMap() || Target->GetMarkerType() != EASMapMarkerType::Boss)
		{
			continue;
		}
		DrawMarker(Context, IconType, Context.WorldToLocal(Monster->GetActorLocation()), BossMarkerSize, Color, Layer);
	}
}

void UASMapWidget::DrawLocationMarkers(const FPaintContext& Context, const TArray<FVector>& Locations, EASMapIconType Type,
	const FLinearColor& Color, int32 Layer) const
{
	for (const FVector& Location : Locations)
	{
		DrawMarker(Context, Type, Context.WorldToLocal(Location), MarkerSize, Color, Layer);
	}
}

void UASMapWidget::DrawQuestMarkers(const FPaintContext& Context, int32 Layer) const
{
	const float Size = FMath::Max(2.0f, QuestMarkerSize);
	for (const FVector& Location : GetQuestMarkerLocations())
	{
		DrawMarker(Context, EASMapIconType::Quest, Context.WorldToLocal(Location), Size, QuestMarkerColor, Layer);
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
	const FLinearColor OutlineColor = MarkerOutlineColor * Context.ColorAndOpacityTint;
	// 밤에는 캠프가 다시 나오지 않으므로 웨이브 마커를 가리지 않도록 남은 시간을 숨긴다.
	const AASGameState* GameState = GetWorld() ? GetWorld()->GetGameState<AASGameState>() : nullptr;
	const bool bShowRespawnTime = !GameState || GameState->GetCurrentPhase() != EGamePhase::Night;
	for (const UASMapViewModelSubsystem::FCampMarker& Marker : Subsystem->GetMarkerData().CampMarkers)
	{
		const FVector2D Position = Context.WorldToLocal(Marker.Location);
		const bool bCleared = Marker.RespawnRemainingSeconds >= 0.0f;
		const bool bAwakened = !bCleared && Marker.bAwakened;
		const EASMapIconType IconType = bAwakened ? EASMapIconType::AlertCamp
			: (bCleared ? EASMapIconType::ClearedCamp : EASMapIconType::Camp);
		const FLinearColor& Color = bAwakened ? AlertCampColor : (bCleared ? ClearedCampColor : CampColor);
		if (!Context.bCanDrawCustomVerts)
		{
			DrawMarker(Context, IconType, Position, Half * 2.0f, Color, Layer);
		}
		else if (!DrawIcon(Context, IconType, Position, Half * 2.0f, Color, Layer + 1)
			&& !(bAwakened && DrawIcon(Context, EASMapIconType::Camp, Position, Half * 2.0f, Color, Layer + 1, true)))
		{
			// 상자·적 마커와 구분되도록 테두리가 있는 마름모로 그린다.
			const auto DrawDiamond = [&Context, &Position](float Radius, const FLinearColor& DrawColor, int32 DrawLayer)
			{
				const FVector2D Up(0.0, -Radius);
				const FVector2D Right(Radius, 0.0);
				DrawTriangle(Context.Out, DrawLayer, Context.Geometry, Context.SolidResource, Position + Up, Position + Right, Position - Up, DrawColor);
				DrawTriangle(Context.Out, DrawLayer, Context.Geometry, Context.SolidResource, Position + Up, Position - Right, Position - Up, DrawColor);
			};
			if (MarkerOutlineThickness > 0.0f)
			{
				DrawDiamond(Half + MarkerOutlineThickness, OutlineColor, Layer);
			}
			DrawDiamond(Half, Color * Context.ColorAndOpacityTint, Layer + 1);
		}

		if (!bCleared || !bShowRespawnTime)
		{
			continue;
		}
		if (Context.bCanDrawCustomVerts && CampRingThickness > 0.0f)
		{
			FLinearColor RingBackground = ClearedCampColor * Context.ColorAndOpacityTint;
			RingBackground.A *= 0.35f;
			const float RingRadius = Half + 3.0f;
			DrawRing(Context.Out, Layer + 2, Context.Geometry, Position, RingRadius, 1.0f, CampRingThickness, RingBackground);
			DrawRing(Context.Out, Layer + 2, Context.Geometry, Position, RingRadius, GetCampRespawnProgress(Marker),
				CampRingThickness, CampColor * Context.ColorAndOpacityTint);
		}

		const int32 Seconds = FMath::CeilToInt(Marker.RespawnRemainingSeconds);
		if (!bShowCampRespawnNumber || Seconds <= 0)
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

void UASMapWidget::DrawPlayers(const FPaintContext& Context, const UWorld& World, const UASMapViewModelSubsystem* ViewModelSubsystem,
	int32 Layer, int32 LocalPlayerBaseLayer) const
{
	using namespace ASMapWidgetPrivate;

	const AGameStateBase* GameState = World.GetGameState();
	if (!GameState)
	{
		return;
	}

	const AASGameState* RingGameState = ViewModelSubsystem && ViewModelSubsystem->IsNightSpawnRingShown()
		&& NightSpawnRingThickness > 0.0f ? Cast<AASGameState>(GameState) : nullptr;
	const UASSpawnDefinition* SpawnDefinition = RingGameState && RingGameState->GetCurrentPhase() == EGamePhase::Night
		? Context.Definition.SpawnDefinition.Get() : nullptr;
	const float NightSpawnRadius = SpawnDefinition ? SpawnDefinition->NightCircleRadius : 0.0f;
	const int32 NightSpawnRingLayer = Layer - 1;

	const int32 ConeLayer = LocalPlayerBaseLayer + 2;
	const int32 AllyLayer = Layer + 3;
	const int32 LocalLayer = LocalPlayerBaseLayer + 5;
	const APawn* LocalPawn = UASMapFunctionLibrary::GetLocalPlayerPawn(this);
	const double Now = World.GetTimeSeconds();
	const UASMapStateComponent* MapState = GameState->FindComponentByClass<UASMapStateComponent>();
	for (const APlayerState* PlayerState : GameState->PlayerArray)
	{
		if (!IsValid(PlayerState))
		{
			continue;
		}

		const AASPlayerState* ASPlayerState = Cast<AASPlayerState>(PlayerState);
		const APawn* Pawn = PlayerState->GetPawn();
		FVector DeathLocation = FVector::ZeroVector;
		const bool bHasDeathLocation = MapState && MapState->GetDeathLocation(PlayerState, DeathLocation);
		if (bHasDeathLocation || (IsValid(Pawn) && ASMapAbilityUtils::HasDeadTag(Pawn)))
		{
			if (DeadPlayerColor.A > 0.0f)
			{
				const FVector Location = bHasDeathLocation ? DeathLocation : Pawn->GetActorLocation();
				// 겹친 초상화 위에 사망 아이콘을 그리되 전파 방해 레이어 아래로 둔다.
				DrawMarker(Context, EASMapIconType::DeadPlayer, Context.WorldToLocal(Location),
					MarkerSize, DeadPlayerColor, Layer + DeathMarkerLayerOffset);
			}
			continue;
		}
		if (!IsValid(Pawn))
		{
			continue;
		}

		const bool bLocal = Pawn == LocalPawn;
		const FVector Location = Pawn->GetActorLocation();
		const FVector2D Position = Context.WorldToLocal(Location);
		// 서버 스폰·캠프 깨우기와 같게 죽지 않은 플레이어마다 그린다(위에서 사망은 걸렀다).
		if (NightSpawnRadius > 0.0f)
		{
			const FVector2D Edge = Context.WorldToLocal(Location + FVector(NightSpawnRadius, 0.0, 0.0));
			const float Radius = static_cast<float>(FVector2D::Distance(Position, Edge));
			const FLinearColor& Color = bLocal ? NightSpawnRingColor : NightSpawnRingAllyColor;
			DrawRing(Context.Out, NightSpawnRingLayer, Context.Geometry, Position, Radius, 1.0f,
				NightSpawnRingThickness, Color * Context.ColorAndOpacityTint);
			bPaintedNightSpawnRings = true;
		}

		if (!bLocal && ASMapAbilityUtils::HasJammedTag(Pawn))
		{
			const UASMapViewModelSubsystem::FJammedAllyGhost* Ghost = ViewModelSubsystem
				? ViewModelSubsystem->GetJammedAllyGhosts().Find(TWeakObjectPtr<const APawn>(Pawn)) : nullptr;
			if (!Ghost)
			{
				continue;
			}

			const double Pulse = 0.5 + 0.5 * FMath::Sin(Now * (2.0 * UE_DOUBLE_PI) * JammedAllyBlinkHz);
			const float Alpha = FMath::Lerp(JammedAllyMinAlpha, 1.0f, static_cast<float>(Pulse));
			const FLinearColor Color = AllyColor.CopyWithNewOpacity(AllyColor.A * Alpha) * Context.ColorAndOpacityTint;
			const float Size = MarkerSize * 1.2f;
			DrawRing(Context.Out, AllyLayer, Context.Geometry, Context.WorldToLocal(Ghost->Location),
				Size * 0.75f + 2.0f, 1.0f, AllyRingThickness > 0.0f ? AllyRingThickness : 2.0f, Color);
			continue;
		}

		const int32 MarkerLayer = bLocal ? LocalLayer : AllyLayer;
		if (bLocal && Context.bCanDrawCustomVerts
			&& LocalFacingConeLength > 0.0f && LocalFacingConeAngle > 0.0f && LocalFacingConeColor.A > 0.0f)
		{
			FVector Forward = Pawn->GetActorForwardVector();
			Forward.Z = 0.0;
			FVector2D Direction = Context.WorldToLocal(Location + Forward * 100.0) - Position;
			if (!Direction.Normalize())
			{
				Direction = FVector2D(0.0, -1.0);
			}
			const float HalfAngle = FMath::Min(LocalFacingConeAngle, 180.0f) * 0.5f;
			DrawFacingCone(Context.Out, ConeLayer, Context.Geometry, Context.SolidResource, Position, Direction,
				HalfAngle, LocalFacingConeLength, LocalFacingConeColor * Context.ColorAndOpacityTint);
		}

		const UASCharacterDefinition* CharacterDefinition = ASPlayerState ? ASPlayerState->GetCharacterDefinition() : nullptr;
		UTexture2D* Portrait = CharacterDefinition ? CharacterDefinition->Icon.Get() : nullptr;
		const FSlateBrush* PortraitBrush = Context.bCanDrawCustomVerts && Portrait ? PlayerPortraitBrushes.Find(Portrait) : nullptr;
		FSlateBrush MarkerBrush = PortraitBrush ? *PortraitBrush : CircleBrush;
		const float RingThickness = FMath::Max(PortraitRingThickness, 0.0f);
		if (RingThickness > 0.0f)
		{
			MarkerBrush.OutlineSettings.Width = RingThickness;
			MarkerBrush.OutlineSettings.Color = (bLocal ? LocalPlayerColor : AllyColor) * Context.ColorAndOpacityTint;
		}

		const float Diameter = FMath::Max(PortraitSize, 4.0f);
		const FVector2D MarkerSizeWithRing(Diameter + 2.0f * RingThickness);
		if (MarkerOutlineThickness > 0.0f)
		{
			const FVector2D OutlineSize = MarkerSizeWithRing + FVector2D(2.0f * MarkerOutlineThickness);
			DrawRect(Context.Out, MarkerLayer, Context.Geometry, &CircleBrush, Position - OutlineSize * 0.5,
				OutlineSize, MarkerOutlineColor * Context.ColorAndOpacityTint);
		}

		const FLinearColor Fill = PortraitBrush ? FLinearColor::White : FLinearColor::Black;
		DrawRect(Context.Out, MarkerLayer + 1, Context.Geometry, &MarkerBrush, Position - MarkerSizeWithRing * 0.5,
			MarkerSizeWithRing, Fill * Context.ColorAndOpacityTint);
	}
}

#undef LOCTEXT_NAMESPACE
