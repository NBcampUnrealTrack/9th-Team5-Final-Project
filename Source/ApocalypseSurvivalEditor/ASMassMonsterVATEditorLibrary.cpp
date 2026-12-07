#include "ASMassMonsterVATEditorLibrary.h"

#include "AnimToTextureDataAsset.h"
#include "Engine/StaticMesh.h"
#include "Engine/Texture2D.h"
#include "ImageCore.h"
#include "StaticMeshResources.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(ASMassMonsterVATEditorLibrary)

bool UASMassMonsterVATEditorLibrary::MeasureProneBounds(UAnimToTextureDataAsset* VAT, int32 DeathClipIndex,
	int32 DownedLoopClipIndex, int32 GetUpClipIndex, FBox& ProneBounds, FBox& GetUpBounds)
{
	ProneBounds.Init();
	GetUpBounds.Init();
	if (!VAT || VAT->Mode != EAnimToTextureMode::Vertex || VAT->VertexRowsPerFrame <= 0
		|| !VAT->Animations.IsValidIndex(DeathClipIndex))
	{
		return false;
	}

	const UStaticMesh* Mesh = VAT->GetStaticMesh();
	UTexture2D* Position = VAT->GetVertexPositionTexture();
	const FStaticMeshRenderData* RenderData = Mesh ? Mesh->GetRenderData() : nullptr;
	FImage Atlas;
	if (!RenderData || !RenderData->LODResources.IsValidIndex(VAT->StaticLODIndex)
		|| !Position || !Position->Source.GetMipImage(Atlas, 0)
		|| Atlas.SizeX <= 0 || Atlas.SizeY <= 0 || Atlas.NumSlices != 1)
	{
		return false;
	}

	const int32 FrameCount = Atlas.SizeY / VAT->VertexRowsPerFrame;
	const auto IsValidClip = [VAT, FrameCount](int32 ClipIndex)
	{
		if (!VAT->Animations.IsValidIndex(ClipIndex))
		{
			return false;
		}
		const FAnimToTextureAnimInfo& Clip = VAT->Animations[ClipIndex];
		return Clip.StartFrame >= 0 && Clip.EndFrame >= Clip.StartFrame && Clip.EndFrame < FrameCount;
	};
	if (!IsValidClip(DeathClipIndex)
		|| (DownedLoopClipIndex != INDEX_NONE && !IsValidClip(DownedLoopClipIndex))
		|| (GetUpClipIndex != INDEX_NONE && !IsValidClip(GetUpClipIndex)))
	{
		return false;
	}

	const FStaticMeshVertexBuffers& VertexBuffers = RenderData->LODResources[VAT->StaticLODIndex].VertexBuffers;
	const uint32 VertexCount = VertexBuffers.PositionVertexBuffer.GetNumVertices();
	if (!VertexCount || VertexCount != VertexBuffers.StaticMeshVertexBuffer.GetNumVertices()
		|| VAT->UVChannel < 0 || static_cast<uint32>(VAT->UVChannel) >= VertexBuffers.StaticMeshVertexBuffer.GetNumTexCoords())
	{
		return false;
	}

	TArray<FIntPoint> Texels;
	Texels.Reserve(VertexCount);
	for (uint32 VertexIndex = 0; VertexIndex < VertexCount; ++VertexIndex)
	{
		const FVector2f UV = VertexBuffers.StaticMeshVertexBuffer.GetVertexUV(VertexIndex, VAT->UVChannel);
		// The generated UV points at the center of this vertex's texel in frame zero.
		const FIntPoint Texel(FMath::FloorToInt(UV.X * Atlas.SizeX), FMath::FloorToInt(UV.Y * Atlas.SizeY));
		if (Texel.X < 0 || Texel.X >= Atlas.SizeX || Texel.Y < 0 || Texel.Y >= VAT->VertexRowsPerFrame)
		{
			return false;
		}
		Texels.Add(Texel);
	}

	// Position textures encode data directly, without a color transfer function.
	Atlas.GammaSpace = EGammaSpace::Linear;
	const auto AddFrames = [&](FBox& Bounds, const int32 FirstFrame, const int32 LastFrame)
	{
		for (int32 Frame = FirstFrame; Frame <= LastFrame; ++Frame)
		{
			const int32 FirstRow = Frame * VAT->VertexRowsPerFrame;
			for (uint32 VertexIndex = 0; VertexIndex < VertexCount; ++VertexIndex)
			{
				const FIntPoint Texel = Texels[VertexIndex];
				const FLinearColor Pixel = Atlas.GetOnePixelLinear(Texel.X, FirstRow + Texel.Y);
				const FVector3f Delta = VAT->VertexMinBBox + FVector3f(Pixel.R, Pixel.G, Pixel.B) * VAT->VertexSizeBBox;
				Bounds += FVector(VertexBuffers.PositionVertexBuffer.VertexPosition(VertexIndex) + Delta);
			}
		}
	};

	const FAnimToTextureAnimInfo& Death = VAT->Animations[DeathClipIndex];
	AddFrames(ProneBounds, Death.EndFrame, Death.EndFrame);
	if (DownedLoopClipIndex != INDEX_NONE)
	{
		const FAnimToTextureAnimInfo& Downed = VAT->Animations[DownedLoopClipIndex];
		AddFrames(ProneBounds, Downed.StartFrame, Downed.EndFrame);
	}
	GetUpBounds = ProneBounds;
	const FAnimToTextureAnimInfo& GetUp = GetUpClipIndex == INDEX_NONE ? Death : VAT->Animations[GetUpClipIndex];
	AddFrames(GetUpBounds, GetUp.StartFrame, GetUp.EndFrame);
	return ProneBounds.IsValid && GetUpBounds.IsValid;
}
