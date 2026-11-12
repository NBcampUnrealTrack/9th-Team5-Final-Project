#include "MapSystem/Vision/ASFogDisplayComponent.h"

// UASFogDisplayComponent 구현: 시야 소스 래스터, 알파 계산과 흐림, Mass 거리 버퍼, 격자·타일 보조 함수.

#include "Engine/LocalPlayer.h"
#include "Engine/PostProcessVolume.h"
#include "Engine/Texture2D.h"
#include "Engine/World.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/PlayerController.h"
#include "MapSystem/Shared/ASMapCoords.h"
#include "MapSystem/Vision/ASVisionDefinition.h"
#include "MapSystem/Vision/ASFogMask.h"
#include "MapSystem/Vision/ASFogOfWarManager.h"
#include "MapSystem/Vision/ASVisionFunctionLibrary.h"
#include "MapSystem/Vision/ASVisionSourceComponent.h"
#include "MapSystem/Vision/ASVisionWorldSubsystem.h"
#include "MapSystem/Zone/ASMapFunctionLibrary.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "ProfilingDebugging/CpuProfilerTrace.h"
#include "RHI.h"
#include "TextureResource.h"

FIntRect UASFogDisplayComponent::RasterizeTeamSources(const UASVisionWorldSubsystem& Subsystem,
	const AASFogOfWarManager& Manager, const FLocalMaskContext& Context, bool bDisplayOnly)
{
	const FASVisionSettings& Settings = VisionDefinition->Settings;
	// 추가 표시 갱신은 마지막 UpdateHz의 팀원 마스크를 그대로 재사용한다.
	if (!bDisplayOnly)
	{
		for (const UASVisionSourceComponent* Source : Subsystem.GetVisionSources())
		{
			if (Source == Context.LocalSource || Source->GetTeamId() != Context.LocalTeam
				|| !Source->IsProvidingVision(VisionDefinition->DeadStateTag))
			{
				continue;
			}
			const FVector Origin = Manager.GetTraceLocation(Source->GetOwner());
			const float Radius = Source->GetVisionRadius(Settings, Context.NightAlpha);
			const FVector2D CenterGrid = WorldToGrid(Origin);
			if (!Context.bWallOcclusion)
			{
				const FVector2D Radii = ASMapCoords::WorldExtentToUV(Radius, Context.WorldSize) * FVector2D(ResolutionX, ResolutionY);
				RasterizeEllipse(OthersCells, CenterGrid, Radii);
				RasterizeEllipse(OthersVisibleCells, CenterGrid, Radii);
				continue;
			}
			TraceSource(Manager, Source, Origin, Radius, Radius, Context.LocalSource);
			for (int32 Index = 0; Index < OcclusionPoints.Num(); ++Index)
			{
				const int32 Next = (Index + 1) % OcclusionPoints.Num();
				RasterizeTriangle(OthersVisibleCells, CenterGrid, OcclusionPoints[Index], OcclusionPoints[Next]);
				RasterizeTriangle(OthersCells, CenterGrid, DisplayOcclusionPoints[Index], DisplayOcclusionPoints[Next]);
			}
		}
	}

	const FIntRect PreviousLocalRegion = LocalRegion;
	LocalRegion = FIntRect(0, 0, 0, 0);
	FVector2D LocalCenter = FVector2D::ZeroVector;
	FVector2D LocalRadii = FVector2D::ZeroVector;
	FVector2D DisplayRadii = FVector2D::ZeroVector;
	if (Context.LocalSource)
	{
		const FVector& Origin = Context.LocalOrigin;
		const float Radius = Context.LocalRadius;
		const float DisplayRadius = Radius + FMath::Max(0.0f, Settings.LocalVisionMargin);
		LocalCenter = WorldToGrid(Origin);
		LocalRadii = ASMapCoords::WorldExtentToUV(Radius, Context.WorldSize) * FVector2D(ResolutionX, ResolutionY);
		DisplayRadii = ASMapCoords::WorldExtentToUV(DisplayRadius, Context.WorldSize) * FVector2D(ResolutionX, ResolutionY);
		FVector2D Min = LocalCenter - DisplayRadii;
		FVector2D Max = LocalCenter + DisplayRadii;
		if (Context.bWallOcclusion)
		{
			TraceSource(Manager, Context.LocalSource, Origin, Radius, DisplayRadius, Context.LocalSource);
			Min = LocalCenter;
			Max = LocalCenter;
			for (const FVector2D& Point : ExtendedOcclusionPoints)
			{
				Min.X = FMath::Min(Min.X, Point.X);
				Min.Y = FMath::Min(Min.Y, Point.Y);
				Max.X = FMath::Max(Max.X, Point.X);
				Max.Y = FMath::Max(Max.Y, Point.Y);
			}
		}
		if (Context.bWallOcclusion || (DisplayRadii.X > 0.0 && DisplayRadii.Y > 0.0))
		{
			const int32 MinX = FMath::FloorToInt(Min.X);
			const int32 MinY = FMath::FloorToInt(Min.Y);
			const int32 MaxX = FMath::CeilToInt(Max.X);
			const int32 MaxY = FMath::CeilToInt(Max.Y);
			// 로컬 전용 타일도 복사 전에 표시한다.
			if (!bDisplayOnly)
			{
				MarkVisibleTiles(FMath::Max(0, MinX), FMath::Max(0, MinY), FMath::Min(ResolutionX - 1, MaxX), FMath::Min(ResolutionY - 1, MaxY));
			}
			const int32 Padding = Context.BlurRadius + 1;
			LocalRegion = FIntRect(FMath::Clamp(MinX - Padding, 0, ResolutionX), FMath::Clamp(MinY - Padding, 0, ResolutionY),
				FMath::Clamp(MaxX + 1 + Padding, 0, ResolutionX), FMath::Clamp(MaxY + 1 + Padding, 0, ResolutionY));
			if (LocalRegion.Width() <= 0 || LocalRegion.Height() <= 0)
			{
				LocalRegion = FIntRect(0, 0, 0, 0);
			}
		}
	}

	if (bDisplayOnly)
	{
		// A는 UpdateHz의 자기 시야를 포함한다. 이전 원도 G/R로 덮어
		// 대시나 반경 축소 뒤에 캐시된 A의 밝은 잔상이 드러나지 않게 한다.
		if (TeamLocalRegion.Width() > 0 && TeamLocalRegion.Height() > 0)
		{
			if (LocalRegion.Width() <= 0 || LocalRegion.Height() <= 0)
			{
				LocalRegion = TeamLocalRegion;
			}
			else
			{
				LocalRegion.Union(TeamLocalRegion);
			}
		}
		for (int32 Y = LocalRegion.Min.Y; Y < LocalRegion.Max.Y; ++Y)
		{
			const int32 Start = Y * ResolutionX + LocalRegion.Min.X;
			FMemory::Memcpy(DisplayCells.GetData() + Start, OthersCells.GetData() + Start, LocalRegion.Width());
		}
	}
	else
	{
		TeamLocalRegion = LocalRegion;
		for (int32 TileIndex = 0; TileIndex < CurrentVisibleTiles.Num(); ++TileIndex)
		{
			if (!CurrentVisibleTiles[TileIndex])
			{
				continue;
			}
			const FIntRect Region = TileRegion(TileIndex);
			for (int32 Y = Region.Min.Y; Y < Region.Max.Y; ++Y)
			{
				const int32 Start = Y * ResolutionX + Region.Min.X;
				FMemory::Memcpy(VisibleCells.GetData() + Start, OthersVisibleCells.GetData() + Start, Region.Width());
				FMemory::Memcpy(TeamDisplayCells.GetData() + Start, OthersCells.GetData() + Start, Region.Width());
				FMemory::Memcpy(DisplayCells.GetData() + Start, OthersCells.GetData() + Start, Region.Width());
			}
		}
	}
	if (Context.LocalSource)
	{
		if (!Context.bWallOcclusion)
		{
			if (!bDisplayOnly)
			{
				RasterizeEllipse(VisibleCells, LocalCenter, LocalRadii);
				RasterizeEllipse(TeamDisplayCells, LocalCenter, LocalRadii);
			}
			RasterizeEllipse(DisplayCells, LocalCenter, DisplayRadii, !bDisplayOnly);
		}
		else
		{
			for (int32 Index = 0; Index < OcclusionPoints.Num(); ++Index)
			{
				const int32 Next = (Index + 1) % OcclusionPoints.Num();
				if (!bDisplayOnly)
				{
					RasterizeTriangle(VisibleCells, LocalCenter, OcclusionPoints[Index], OcclusionPoints[Next]);
					RasterizeTriangle(TeamDisplayCells, LocalCenter, DisplayOcclusionPoints[Index], DisplayOcclusionPoints[Next]);
				}
				RasterizeTriangle(DisplayCells, LocalCenter, ExtendedOcclusionPoints[Index], ExtendedOcclusionPoints[Next], !bDisplayOnly);
			}
		}
	}
	return PreviousLocalRegion;
}

void UASFogDisplayComponent::TraceSource(const AASFogOfWarManager& Manager, const UASVisionSourceComponent* Source,
	const FVector& Origin, float Radius, float DisplayRadius, const UASVisionSourceComponent* LocalSource)
{
	const FASVisionSettings& Settings = VisionDefinition->Settings;
	const int32 RayCount = FMath::Clamp(Settings.OcclusionRayCount, 16, 512);
	OcclusionPoints.Reset();
	DisplayOcclusionPoints.Reset();
	ExtendedOcclusionPoints.Reset();
	for (int32 RayIndex = 0; RayIndex < RayCount; ++RayIndex)
	{
		const float Angle = 2.0f * UE_PI * static_cast<float>(RayIndex) / static_cast<float>(RayCount);
		const FVector Direction(FMath::Cos(Angle), FMath::Sin(Angle), 0.0f);
		const FVector End = Origin + Direction * DisplayRadius;
		// 확장 반경까지 한 번만 추적한다.
		FHitResult Hit;
		float Distance = Radius;
		float DisplayDistance = DisplayRadius;
		if (Manager.TraceVisionWall(Hit, Origin, End, Source->GetOwner()))
		{
			Distance = FMath::Min(Radius, static_cast<float>(Hit.Distance));
			DisplayDistance = FMath::Min(DisplayRadius, static_cast<float>(Hit.Distance) + Settings.WallRevealPadding);
		}
		OcclusionPoints.Add(WorldToGrid(Origin + Direction * Distance));
		DisplayOcclusionPoints.Add(WorldToGrid(Origin + Direction * FMath::Min(Radius, DisplayDistance)));
		if (Source == LocalSource)
		{
			ExtendedOcclusionPoints.Add(WorldToGrid(Origin + Direction * DisplayDistance));
		}
	}
}

void UASFogDisplayComponent::RasterizeEllipse(TArray<uint8>& Cells, const FVector2D& Center, const FVector2D& Radii, bool bMarkTiles)
{
	FIntRect Bounds;
	if (ASFogMask::RasterizeEllipse(Cells, ResolutionX, ResolutionY, Center, Radii, Bounds) && bMarkTiles)
	{
		MarkVisibleTiles(Bounds.Min.X, Bounds.Min.Y, Bounds.Max.X, Bounds.Max.Y);
	}
}

void UASFogDisplayComponent::RasterizeTriangle(TArray<uint8>& Cells, const FVector2D& A, const FVector2D& B, const FVector2D& C, bool bMarkTiles)
{
	FIntRect Bounds;
	if (ASFogMask::RasterizeTriangle(Cells, ResolutionX, ResolutionY, A, B, C, Bounds) && bMarkTiles)
	{
		MarkVisibleTiles(Bounds.Min.X, Bounds.Min.Y, Bounds.Max.X, Bounds.Max.Y);
	}
}

bool UASFogDisplayComponent::RebuildRawAlpha(const FIntRect& PreviousLocalRegion, bool bLocalRegionChanged, bool bDisplayOnly)
{
	RawChangedRegions.Reset();
	LogicalChangedRegions.Reset();
	const uint8 Explored = VisionDefinition->ExploredAlpha;
	const uint8 Unexplored = VisionDefinition->UnexploredAlpha;
	for (int32 TileIndex = 0; TileIndex < PreviousVisibleTiles.Num(); ++TileIndex)
	{
		const FIntRect Region = TileRegion(TileIndex);
		FIntRect LocalTileRegion = Region;
		LocalTileRegion.Clip(LocalRegion);
		const bool bLocalTile = LocalTileRegion.Width() > 0 && LocalTileRegion.Height() > 0;
		if ((bDisplayOnly && !bLocalTile)
			|| (!bMaskDirty && !PreviousVisibleTiles[TileIndex] && !CurrentVisibleTiles[TileIndex] && !bLocalTile))
		{
			continue;
		}
		bool bLogicalChanged = false;
		int32 ChangedMinX = Region.Max.X;
		int32 ChangedMinY = Region.Max.Y;
		int32 ChangedMaxX = Region.Min.X;
		int32 ChangedMaxY = Region.Min.Y;
		for (int32 Y = Region.Min.Y; Y < Region.Max.Y; ++Y)
		{
			for (int32 X = Region.Min.X; X < Region.Max.X; ++X)
			{
				const int32 Index = Y * ResolutionX + X;
				if (!bDisplayOnly && CurrentVisibleTiles[TileIndex])
				{
					ExploredCells[Index] |= TeamDisplayCells[Index];
				}
				bLogicalChanged |= !bDisplayOnly && UploadedVisibleCells[Index] != VisibleCells[Index];
				const uint8 BaseAlpha = ExploredCells[Index] ? Explored : Unexplored;
				const uint8 Alpha = TeamDisplayCells[Index] ? 0 : BaseAlpha;
				bool bLocalChanged = false;
				if (X >= LocalTileRegion.Min.X && X < LocalTileRegion.Max.X && Y >= LocalTileRegion.Min.Y && Y < LocalTileRegion.Max.Y)
				{
					const uint8 DisplayAlpha = DisplayCells[Index] ? 0 : BaseAlpha;
					const uint8 OthersAlpha = OthersCells[Index] ? 0 : BaseAlpha;
					bLocalChanged = DisplayRawAlpha[Index] != DisplayAlpha || OthersRawAlpha[Index] != OthersAlpha;
					DisplayRawAlpha[Index] = DisplayAlpha;
					OthersRawAlpha[Index] = OthersAlpha;
				}
				if (!bMaskDirty && ((!bDisplayOnly && RawAlpha[Index] != Alpha) || bLocalChanged))
				{
					ChangedMinX = FMath::Min(ChangedMinX, X);
					ChangedMinY = FMath::Min(ChangedMinY, Y);
					ChangedMaxX = FMath::Max(ChangedMaxX, X + 1);
					ChangedMaxY = FMath::Max(ChangedMaxY, Y + 1);
				}
				if (!bDisplayOnly)
				{
					RawAlpha[Index] = Alpha;
				}
			}
		}
		if (bLogicalChanged)
		{
			LogicalChangedRegions.Add(Region);
		}
		if (ChangedMinX < ChangedMaxX && ChangedMinY < ChangedMaxY)
		{
			RawChangedRegions.Add(FIntRect(ChangedMinX, ChangedMinY, ChangedMaxX, ChangedMaxY));
		}
	}

	const bool bFullRecompute = !bDisplayOnly && bMaskDirty;
	if (!bDisplayOnly)
	{
		Swap(PreviousVisibleTiles, CurrentVisibleTiles);
		FMemory::Memzero(CurrentVisibleTiles.GetData(), CurrentVisibleTiles.Num());
		bMaskDirty = false;
	}
	if (bLocalRegionChanged)
	{
		if (!bInitializeShownAlpha)
		{
			// 새로 들어온 셀은 현재 A에서 시작한다.
			CopyLocalAlphaOutsideRegion(DisplayShownAlpha, OthersShownAlpha, ShownAlpha, LocalRegion, PreviousLocalRegion);
		}
		if (!bDisplayOnly)
		{
			MarkPendingTiles(LocalRegion);
			MarkPendingTiles(PreviousLocalRegion);
		}
	}
	return bFullRecompute;
}

void UASFogDisplayComponent::CopyLocalAlphaOutsideRegion(TArray<uint8>& Display, TArray<uint8>& Others,
	const TArray<uint8>& Alpha, const FIntRect& Region, const FIntRect& Excluded)
{
	for (int32 Y = Region.Min.Y; Y < Region.Max.Y; ++Y)
	{
		const int32 Row = Y * ResolutionX;
		auto CopySpan = [&](int32 MinX, int32 MaxX)
		{
			if (MinX < MaxX)
			{
				FMemory::Memcpy(Display.GetData() + Row + MinX, Alpha.GetData() + Row + MinX, MaxX - MinX);
				FMemory::Memcpy(Others.GetData() + Row + MinX, Alpha.GetData() + Row + MinX, MaxX - MinX);
			}
		};
		if (Y < Excluded.Min.Y || Y >= Excluded.Max.Y)
		{
			CopySpan(Region.Min.X, Region.Max.X);
		}
		else
		{
			CopySpan(Region.Min.X, FMath::Min(Region.Max.X, Excluded.Min.X));
			CopySpan(FMath::Max(Region.Min.X, Excluded.Max.X), Region.Max.X);
		}
	}
}

void UASFogDisplayComponent::BlurChangedRegions(bool bFullRecompute, bool bLocalRegionChanged, int32 BlurRadius, bool bDisplayOnly)
{
	if (bDisplayOnly)
	{
		BlurLocalAlpha(LocalRegion, BlurRadius);
		return;
	}

	if (bFullRecompute)
	{
		ASFogMask::BlurAlphaRegion(RawAlpha, TargetAlpha, ResolutionX, ResolutionY, BlurRadius, FIntRect(0, 0, ResolutionX, ResolutionY), BlurScratch);
		BlurLocalAlpha(LocalRegion, BlurRadius);
		FMemory::Memset(PendingFadeTiles.GetData(), 1, PendingFadeTiles.Num());
	}
	else
	{
		for (const FIntRect& Changed : RawChangedRegions)
		{
			// 두 흐림 패스의 영향 범위.
			const FIntRect Region(FMath::Max(0, Changed.Min.X - BlurRadius), FMath::Max(0, Changed.Min.Y - BlurRadius),
				FMath::Min(ResolutionX, Changed.Max.X + BlurRadius), FMath::Min(ResolutionY, Changed.Max.Y + BlurRadius));
			ASFogMask::BlurAlphaRegion(RawAlpha, TargetAlpha, ResolutionX, ResolutionY, BlurRadius, Region, BlurScratch);
			if (!bLocalRegionChanged)
			{
				BlurLocalAlpha(Region, BlurRadius);
			}
			MarkPendingTiles(Region);
		}
	}
	if (!bFullRecompute && bLocalRegionChanged)
	{
		BlurLocalAlpha(LocalRegion, BlurRadius);
	}
}

void UASFogDisplayComponent::BlurLocalAlpha(const FIntRect& Region, int32 BlurRadius)
{
	FIntRect LocalTileRegion = Region;
	LocalTileRegion.Clip(LocalRegion);
	if (LocalTileRegion.Width() <= 0 || LocalTileRegion.Height() <= 0)
	{
		return;
	}
	const FIntRect Samples(FMath::Max(0, LocalTileRegion.Min.X - BlurRadius), FMath::Max(0, LocalTileRegion.Min.Y - BlurRadius),
		FMath::Min(ResolutionX, LocalTileRegion.Max.X + BlurRadius), FMath::Min(ResolutionY, LocalTileRegion.Max.Y + BlurRadius));
	// 흐림이 읽는 바깥 여백은 A의 원본과 같다.
	CopyLocalAlphaOutsideRegion(DisplayRawAlpha, OthersRawAlpha, RawAlpha, Samples, LocalRegion);
	ASFogMask::BlurAlphaRegion(DisplayRawAlpha, DisplayTargetAlpha, ResolutionX, ResolutionY, BlurRadius, LocalTileRegion, BlurScratch);
	ASFogMask::BlurAlphaRegion(OthersRawAlpha, OthersTargetAlpha, ResolutionX, ResolutionY, BlurRadius, LocalTileRegion, BlurScratch);
}

void UASFogDisplayComponent::ClearPreviousVisibleCells()
{
	for (int32 TileIndex = 0; TileIndex < PreviousVisibleTiles.Num(); ++TileIndex)
	{
		if (!PreviousVisibleTiles[TileIndex])
		{
			continue;
		}
		const FIntRect Region = TileRegion(TileIndex);
		for (int32 Y = Region.Min.Y; Y < Region.Max.Y; ++Y)
		{
			const int32 Start = Y * ResolutionX + Region.Min.X;
			FMemory::Memzero(VisibleCells.GetData() + Start, Region.Width());
			FMemory::Memzero(DisplayCells.GetData() + Start, Region.Width());
			FMemory::Memzero(TeamDisplayCells.GetData() + Start, Region.Width());
			FMemory::Memzero(OthersCells.GetData() + Start, Region.Width());
			FMemory::Memzero(OthersVisibleCells.GetData() + Start, Region.Width());
		}
	}
}

void UASFogDisplayComponent::RebuildMassVisibilityBuffer()
{
	if (MassVisibilityBufferCells.Num() != VisibleCells.Num())
	{
		MassVisibilityBufferCells.Init(0, VisibleCells.Num());
	}
	else
	{
		FMemory::Memzero(MassVisibilityBufferCells.GetData(), MassVisibilityBufferCells.Num());
	}

	if (!VisionDefinition || ResolutionX <= 0 || ResolutionY <= 0)
	{
		return;
	}

	const float CellSize = FMath::Max(1.0f, static_cast<float>(ASMapCoords::GridCellWorldSize(GetFogWorldSize(), ResolutionX, ResolutionY)));
	const int32 BufferRadiusCells = FMath::CeilToInt(
		FMath::Max(0.0f, VisionDefinition->Settings.MassVisibilityBufferDistance) / CellSize);
	int32 MinTileX = TilesX;
	int32 MinTileY = TilesY;
	int32 MaxTileX = 0;
	int32 MaxTileY = 0;
	for (int32 TileIndex = 0; TileIndex < CurrentVisibleTiles.Num(); ++TileIndex)
	{
		if (!CurrentVisibleTiles[TileIndex])
		{
			continue;
		}
		const int32 TileX = TileIndex % TilesX;
		const int32 TileY = TileIndex / TilesX;
		MinTileX = FMath::Min(MinTileX, TileX);
		MinTileY = FMath::Min(MinTileY, TileY);
		MaxTileX = FMath::Max(MaxTileX, TileX + 1);
		MaxTileY = FMath::Max(MaxTileY, TileY + 1);
	}
	if (MinTileX == TilesX)
	{
		return;
	}

	// 단계 비용이 3 이상이고 최단 경로는 양 끝의 경계 사각형 안에 있어 반경+1 확장 영역만으로 정확하다.
	const int32 Padding = BufferRadiusCells + 1;
	const FIntRect Region(FMath::Max(0, MinTileX * TileSize - Padding), FMath::Max(0, MinTileY * TileSize - Padding),
		FMath::Min(ResolutionX, MaxTileX * TileSize + Padding), FMath::Min(ResolutionY, MaxTileY * TileSize + Padding));
	ASFogMask::BuildDistanceBuffer(VisibleCells, MassVisibilityBufferCells, ResolutionX, ResolutionY,
		BufferRadiusCells, Region, MassVisibilityDistanceScratch);
}

FVector2D UASFogDisplayComponent::WorldToGrid(const FVector& Location) const
{
	if (!VisionDefinition)
	{
		return FVector2D::ZeroVector;
	}
	const FVector2D UV = ASMapCoords::WorldToUV(FVector2D(Location), FogWorldMin, GetFogWorldSize());
	return FVector2D(UV.X * ResolutionX, UV.Y * ResolutionY);
}

int32 UASFogDisplayComponent::GridIndexAt(const FVector& Location) const
{
	if (ResolutionX <= 0 || ResolutionY <= 0)
	{
		return INDEX_NONE;
	}

	const FVector2D Grid = WorldToGrid(Location);
	const int32 X = FMath::FloorToInt(Grid.X);
	const int32 Y = FMath::FloorToInt(Grid.Y);
	if (X < 0 || Y < 0 || X >= ResolutionX || Y >= ResolutionY)
	{
		return INDEX_NONE;
	}

	return Y * ResolutionX + X;
}

FIntRect UASFogDisplayComponent::TileRegion(int32 TileIndex) const
{
	const int32 MinX = (TileIndex % TilesX) * TileSize;
	const int32 MinY = (TileIndex / TilesX) * TileSize;
	return FIntRect(MinX, MinY, FMath::Min(MinX + TileSize, ResolutionX), FMath::Min(MinY + TileSize, ResolutionY));
}

void UASFogDisplayComponent::MarkVisibleTiles(int32 MinX, int32 MinY, int32 MaxX, int32 MaxY)
{
	if (MinX > MaxX || MinY > MaxY)
	{
		return;
	}
	for (int32 Y = MinY / TileSize; Y <= MaxY / TileSize; ++Y)
	{
		for (int32 X = MinX / TileSize; X <= MaxX / TileSize; ++X)
		{
			CurrentVisibleTiles[Y * TilesX + X] = 1;
		}
	}
}

void UASFogDisplayComponent::MarkPendingTiles(const FIntRect& Region)
{
	if (Region.Width() <= 0 || Region.Height() <= 0)
	{
		return;
	}
	for (int32 Y = Region.Min.Y / TileSize; Y <= (Region.Max.Y - 1) / TileSize; ++Y)
	{
		for (int32 X = Region.Min.X / TileSize; X <= (Region.Max.X - 1) / TileSize; ++X)
		{
			PendingFadeTiles[Y * TilesX + X] = 1;
		}
	}
}
