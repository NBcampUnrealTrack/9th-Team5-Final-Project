#include "MapSystem/Vision/ASFogDisplayComponent.h"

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

UASFogDisplayComponent::UASFogDisplayComponent()
{
	PrimaryComponentTick.bCanEverTick = true;
	PrimaryComponentTick.TickGroup = TG_PostUpdateWork;
	PrimaryComponentTick.bStartWithTickEnabled = false;
	PrimaryComponentTick.bAllowTickOnDedicatedServer = false;
	SetIsReplicatedByDefault(false);
}

void UASFogDisplayComponent::Configure(UASVisionDefinition* Definition, const FVector2D& WorldMin, const FVector2D& WorldMax)
{
	const FIntPoint WantedResolution = ASFogMask::ComputeResolution(
		(WorldMax - WorldMin).ComponentMax(FVector2D(1.0, 1.0)), Definition->Settings.MaskResolution);
	if (Definition != VisionDefinition || WantedResolution.X != ResolutionX || WantedResolution.Y != ResolutionY
		|| WorldMin != FogWorldMin || WorldMax != FogWorldMax)
	{
		VisionDefinition = Definition;
		ResolutionX = WantedResolution.X;
		ResolutionY = WantedResolution.Y;
		FogWorldMin = WorldMin;
		FogWorldMax = WorldMax;

		const int32 CellCount = ResolutionX * ResolutionY;
		VisibleCells.Init(0, CellCount);
		UploadedVisibleCells.Init(0, CellCount);
		MassVisibilityBufferCells.Init(0, CellCount);
		MassVisibilityDistanceScratch.Reset();
		DisplayCells.Init(0, CellCount);
		TeamDisplayCells.Init(0, CellCount);
		OthersCells.Init(0, CellCount);
		OthersVisibleCells.Init(0, CellCount);
		ExploredCells.Init(0, CellCount);
		RawAlpha.Init(0, CellCount);
		TargetAlpha.SetNumUninitialized(CellCount);
		ShownAlpha.SetNumUninitialized(CellCount);
		FadeFromAlpha.Init(0, CellCount);
		DisplayRawAlpha.Init(0, CellCount);
		DisplayTargetAlpha.SetNumUninitialized(CellCount);
		DisplayShownAlpha.SetNumUninitialized(CellCount);
		DisplayFadeFromAlpha.Init(0, CellCount);
		OthersRawAlpha.Init(0, CellCount);
		OthersTargetAlpha.SetNumUninitialized(CellCount);
		OthersShownAlpha.SetNumUninitialized(CellCount);
		OthersFadeFromAlpha.Init(0, CellCount);
		BlurScratch.Reset();
		TilesX = FMath::DivideAndRoundUp(ResolutionX, TileSize);
		TilesY = FMath::DivideAndRoundUp(ResolutionY, TileSize);
		PreviousVisibleTiles.Init(0, TilesX * TilesY);
		CurrentVisibleTiles.Init(0, TilesX * TilesY);
		PendingFadeTiles.Init(0, TilesX * TilesY);
		LocalRegion = FIntRect(0, 0, 0, 0);
		TeamLocalRegion = FIntRect(0, 0, 0, 0);
		RawChangedRegions.Reset();
		RawChangedRegions.Reserve(TilesX * TilesY);
		LogicalChangedRegions.Reset();
		LogicalChangedRegions.Reserve(TilesX * TilesY);
		ShownChangedRegions.Reset();
		ShownChangedRegions.Reserve(TilesX * TilesY);
		OcclusionPoints.Reserve(512);
		DisplayOcclusionPoints.Reserve(512);
		ExtendedOcclusionPoints.Reserve(512);
		bMaskDirty = true;
		bHasLocalVisionMask = false;
		bInitializeShownAlpha = true;
		bHasPendingFade = false;
		LastLocalRebuildTime = 0.0;

		if (GetNetMode() != NM_DedicatedServer)
		{
			FogTexture = UTexture2D::CreateTransient(ResolutionX, ResolutionY, PF_B8G8R8A8);
			if (FogTexture)
			{
				FogTexture->SRGB = false;
				FogTexture->Filter = TF_Bilinear;
				FogTexture->AddressX = TA_Clamp;
				FogTexture->AddressY = TA_Clamp;
				const uint8 Unexplored = VisionDefinition->UnexploredAlpha;
				FTexture2DMipMap& Mip = FogTexture->GetPlatformData()->Mips[0];
				uint8* Pixels = static_cast<uint8*>(Mip.BulkData.Lock(LOCK_READ_WRITE));
				for (int32 Index = 0; Index < CellCount; ++Index)
				{
					Pixels[Index * 4] = 0;
					Pixels[Index * 4 + 1] = Unexplored;
					Pixels[Index * 4 + 2] = Unexplored;
					Pixels[Index * 4 + 3] = Unexplored;
				}
				Mip.BulkData.Unlock();
				FogTexture->UpdateResource();
			}
		}
	}
	SetComponentTickEnabled(HasLocalPlayer());
}

void UASFogDisplayComponent::TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction)
{
	Super::TickComponent(DeltaTime, TickType, ThisTickFunction);

	if (!VisionDefinition || !HasLocalPlayer())
	{
		SetComponentTickEnabled(false);
		return;
	}

	const FASVisionSettings& Settings = VisionDefinition->Settings;
	const float LocalDisplayUpdateHz = Settings.GetLocalDisplayUpdateHz();
	const bool bDisplayOnly = LocalDisplayUpdateHz > Settings.UpdateHz;
	const bool bCanRefresh = !bDisplayOnly || (bHasLocalVisionMask && !bMaskDirty);
	const bool bLocalRefreshDue = bDisplayOnly && bCanRefresh
		&& GetWorld()->GetTimeSeconds() - LastLocalRebuildTime >= 1.0 / LocalDisplayUpdateHz;
	if (bCanRefresh && (NeedsImmediateLocalMaskRefresh() || bLocalRefreshDue))
	{
		// 대시나 시야 반경 급변은 주기와 무관하게 즉시 반영한다.
		// 추가 갱신도 FogTexture와 Material Snapshot을 한 번에 갱신한다.
		UpdateLocalMask(bDisplayOnly);
		return;
	}

	AdvancePendingFade();
}

void UASFogDisplayComponent::UpdateLocalMask(bool bDisplayOnly)
{
	TRACE_CPUPROFILER_EVENT_SCOPE(ASFogOfWar_LocalMask);

	if (!HasLocalPlayer())
	{
		SetComponentTickEnabled(false);
		return;
	}

	const UASVisionWorldSubsystem* Subsystem = UASVisionWorldSubsystem::Get(this);
	const AASFogOfWarManager* Manager = Cast<AASFogOfWarManager>(GetOwner());
	if (!Subsystem || !Manager || !VisionDefinition || ResolutionX <= 0 || ResolutionY <= 0)
	{
		return;
	}

	// 전체 마스크가 준비되거나 초기화될 때까지 기존 타이머를 기다린다.
	if (bDisplayOnly && (!bHasLocalVisionMask || bMaskDirty))
	{
		return;
	}

	FLocalMaskContext Context{
		Manager->IsWallOcclusionEnabled(), Manager->GetNightAlpha(),
		UASVisionFunctionLibrary::GetLocalTeamId(this), GetFogWorldSize(),
		FMath::Clamp(VisionDefinition->Settings.FogEdgeBlurTexels, 0, 8), GetLocalVisionSource()
	};
	if (Context.LocalSource)
	{
		Context.LocalOrigin = Manager->GetTraceLocation(Context.LocalSource->GetOwner());
		Context.LocalCenter = FVector2D(Context.LocalOrigin.X, Context.LocalOrigin.Y);
		Context.LocalRadius = Context.LocalSource->GetVisionRadius(VisionDefinition->Settings, Context.NightAlpha);
	}
	LastLocalRebuildTime = GetWorld()->GetTimeSeconds();
	AdvancePendingFade();
	if (!bDisplayOnly)
	{
		ClearPreviousVisibleCells();
	}
	const FIntRect PreviousLocalRegion = RasterizeTeamSources(*Subsystem, *Manager, Context, bDisplayOnly);
	if (!bDisplayOnly)
	{
		// VisibleCells는 여기부터 현재 로컬 팀 시야를 나타낸다. 초기 빈 배열을 표현 컬링에 쓰지 않는다.
		bHasLocalVisionMask = true;
		RebuildMassVisibilityBuffer();
	}
	const bool bLocalRegionChanged = LocalRegion != PreviousLocalRegion;
	const bool bFullRecompute = RebuildRawAlpha(PreviousLocalRegion, bLocalRegionChanged, bDisplayOnly);
	if (!bFullRecompute && RawChangedRegions.IsEmpty() && !bLocalRegionChanged)
	{
		UploadLogicalChanges();
		// 래스터 결과가 동일한 경우에는 이 Snapshot도 같은 텍스처 상태로 취급할 수 있다.
		LocalVisionCenter = Context.LocalCenter;
		LocalVisionRadius = Context.LocalRadius;
		LocalVisionSoftness = FMath::Max(1.0f, VisionDefinition->Settings.LocalVisionSoftness);
		UpdateLocalVisionParameters();
		return;
	}
	// B 채널은 페이드된 월드 안개가 아니라 현재 논리 시야 자체를 기록한다.
	// 시야가 바뀐 타일은 다음 페이드 Tick을 기다리지 않고 즉시 반영한다.
	if (!bDisplayOnly && !bFullRecompute && !RawChangedRegions.IsEmpty())
	{
		UploadTexture(RawChangedRegions);
	}
	BlurChangedRegions(bFullRecompute, bLocalRegionChanged, Context.BlurRadius, bDisplayOnly);

	// 현재 시야는 부드러운 탐색 안개와 달리 즉시 표시해야 한다. 이전 로컬 영역에서
	// 빠져나온 셀은 A 채널에 남아 있던 밝은 Fade 값을 목표값으로 확정해 잔상을 제거한다.
	TArray<FIntRect> ImmediateUploadRegions;
	if (bLocalRegionChanged)
	{
		ResolveExitedLocalRegion(PreviousLocalRegion, ImmediateUploadRegions);
	}
	if (LocalRegion.Width() > 0 && LocalRegion.Height() > 0)
	{
		CommitLocalMaterialChannels(LocalRegion);
		ImmediateUploadRegions.Add(LocalRegion);
	}
	if (!ImmediateUploadRegions.IsEmpty())
	{
		UploadTexture(ImmediateUploadRegions);
	}
	if (!bDisplayOnly)
	{
		// 로컬 표시 갱신으로 팀 안개의 진행 중인 Fade를 다시 시작하지 않는다.
		StartTeamFogFade(VisionDefinition->Settings.FogFadeSeconds);
	}
	UploadLogicalChanges();

	// 위에서 업로드한 FogTexture와 완전히 같은 시점의 원점/반경만 Material에 전달한다.
	LocalVisionCenter = Context.LocalCenter;
	LocalVisionRadius = Context.LocalRadius;
	LocalVisionSoftness = FMath::Max(1.0f, VisionDefinition->Settings.LocalVisionSoftness);
	UpdateLocalVisionParameters();
}

bool UASFogDisplayComponent::NeedsImmediateLocalMaskRefresh() const
{
	if (!bHasLocalVisionMask || !VisionDefinition || ResolutionX <= 0 || ResolutionY <= 0)
	{
		return false;
	}

	const AASFogOfWarManager* Manager = Cast<AASFogOfWarManager>(GetOwner());
	const UASVisionSourceComponent* Source = GetLocalVisionSource();
	if (!Manager || !Source)
	{
		return LocalVisionRadius > 0.0f;
	}

	const FVector Center = Manager->GetTraceLocation(Source->GetOwner());
	const FVector2D CurrentCenter(Center.X, Center.Y);
	const float CurrentRadius = Source->GetVisionRadius(VisionDefinition->Settings, Manager->GetNightAlpha());
	const float TexelWorldSize = ASMapCoords::GridCellWorldSize(GetFogWorldSize(), ResolutionX, ResolutionY);
	const float RefreshThreshold = FMath::Max(1.0f, TexelWorldSize);

	return FVector2D::Distance(CurrentCenter, LocalVisionCenter) >= RefreshThreshold
		|| FMath::Abs(CurrentRadius - LocalVisionRadius) >= RefreshThreshold;
}

bool UASFogDisplayComponent::HasLocalPlayer() const
{
	const UWorld* World = GetWorld();
	return GetNetMode() != NM_DedicatedServer && World && World->GetFirstLocalPlayerFromController() != nullptr;
}

const UASVisionSourceComponent* UASFogDisplayComponent::GetLocalVisionSource() const
{
	const APawn* Pawn = UASMapFunctionLibrary::GetLocalPlayerPawn(this);
	const UASVisionWorldSubsystem* Subsystem = UASVisionWorldSubsystem::Get(this);
	if (!Pawn || !Subsystem || !VisionDefinition)
	{
		return nullptr;
	}
	// 등록된 소스 중 로컬 팀이면서 사망·비활성이 아닌 것만 쓴다.
	const int32 LocalTeam = UASVisionFunctionLibrary::GetLocalTeamId(this);
	for (const UASVisionSourceComponent* Source : Subsystem->GetVisionSources())
	{
		if (Source->GetOwner() == Pawn && Source->GetTeamId() == LocalTeam
			&& Source->IsProvidingVision(VisionDefinition->DeadStateTag))
		{
			return Source;
		}
	}
	return nullptr;
}

FASFogMaterialState UASFogDisplayComponent::GetMaterialState() const
{
	FASFogMaterialState State;
	State.FogTexture = FogTexture;
	State.MapWorldMin = FogWorldMin;
	State.MapWorldSize = GetFogWorldSize();
	State.LocalVisionCenter = LocalVisionCenter;
	State.LocalVisionRadius = LocalVisionRadius;
	State.LocalVisionSoftness = LocalVisionSoftness;
	State.bHasLocalVisionMask = HasLocalVisionMask();
	return State;
}

bool UASFogDisplayComponent::IsLocationExplored(const FVector& Location) const
{
	if (bDebugMapRevealed) return true;
	const int32 Index = GridIndexAt(Location);
	return ExploredCells.IsValidIndex(Index) && ExploredCells[Index] != 0;
}

bool UASFogDisplayComponent::IsLocationVisibleLocally(const FVector& Location) const
{
	if (bDebugMapRevealed) return true;
	const int32 Index = GridIndexAt(Location);
	return VisibleCells.IsValidIndex(Index) && VisibleCells[Index] != 0;
}

bool UASFogDisplayComponent::IsLocationInLocalVisionBuffer(const FVector& Location) const
{
	if (bDebugMapRevealed) return true;
	const int32 Index = GridIndexAt(Location);
	return MassVisibilityBufferCells.IsValidIndex(Index) && MassVisibilityBufferCells[Index] != 0;
}

void UASFogDisplayComponent::SetDebugMapRevealed(bool bEnabled)
{
	if (bDebugMapRevealed == bEnabled) return;
	bDebugMapRevealed = bEnabled;
	// Only override the uploaded texture; keep the real exploration and visibility masks intact.
	UploadTexture({FIntRect(0, 0, ResolutionX, ResolutionY)});
}

void UASFogDisplayComponent::SetBossIntroActive(bool bActive, const FVector& BossLocation, float Radius)
{
	if (bBossIntroActive == bActive) return;
	bBossIntroActive = bActive;
	BossIntroCenter = FVector2D(BossLocation.X, BossLocation.Y);
	BossIntroRadius = FMath::Max(0.0f, Radius);
	// Only the uploaded display pixels change. Logical vision and exploration stay untouched.
	UploadTexture({FIntRect(0, 0, ResolutionX, ResolutionY)});
}

float UASFogDisplayComponent::GetBossIntroFogOpacityScale(const FVector2D& WorldLocation) const
{
	if (!bBossIntroActive || BossIntroRadius <= 0.0f) return 1.0f;
	const double DistanceSquared = FVector2D::DistSquared(WorldLocation, BossIntroCenter);
	if (DistanceSquared >= FMath::Square(BossIntroRadius)) return 1.0f;
	const float SoftEdge = FMath::Min(100.0f, BossIntroRadius * 0.2f);
	return FMath::SmoothStep(BossIntroRadius - SoftEdge, BossIntroRadius, static_cast<float>(FMath::Sqrt(DistanceSquared)));
}

void UASFogDisplayComponent::ResetExplored()
{
	FMemory::Memzero(ExploredCells.GetData(), ExploredCells.Num());
	bMaskDirty = true;
}
