#pragma once

#include "CoreMinimal.h"

/**
 * 지도와 안개가 공유하는 월드 <-> UV 좌표 규칙.
 * U는 월드 Y를, V는 1 - 월드 X를 따른다(지도 위쪽이 월드 +X).
 * 안개 머티리얼의 MapWorldMin/MapWorldSize 파라미터도 같은 규칙을 쓰므로 바꾸면 머티리얼도 함께 바꿔야 한다.
 * Size는 호출자가 0보다 크게 보장한다.
 */
namespace ASMapCoords
{
	inline FVector2D WorldToUV(const FVector2D& WorldXY, const FVector2D& Min, const FVector2D& Size)
	{
		return FVector2D((WorldXY.Y - Min.Y) / Size.Y, 1.0 - (WorldXY.X - Min.X) / Size.X);
	}

	inline FVector2D UVToWorld(const FVector2D& UV, const FVector2D& Min, const FVector2D& Size)
	{
		return FVector2D(Min.X + (1.0 - UV.Y) * Size.X, Min.Y + UV.X * Size.Y);
	}

	/** 월드 거리(cm)를 U(월드 Y축)와 V(월드 X축) 방향 UV 길이로 바꾼다. */
	inline FVector2D WorldExtentToUV(double Extent, const FVector2D& Size)
	{
		return FVector2D(Extent / Size.Y, Extent / Size.X);
	}

	/** 격자 한 칸이 덮는 월드 길이 중 긴 쪽(cm). 격자 X는 U, Y는 V를 따른다. */
	inline double GridCellWorldSize(const FVector2D& Size, int32 ResolutionX, int32 ResolutionY)
	{
		return FMath::Max(Size.Y / ResolutionX, Size.X / ResolutionY);
	}
}
