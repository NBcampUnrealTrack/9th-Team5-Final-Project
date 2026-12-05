#include "MapSystem/Vision/ASFogDisplayComponent.h"

#include "Engine/Texture2D.h"
#include "Engine/World.h"
#include "GameFramework/Pawn.h"
#include "MapSystem/Shared/ASMapCoords.h"
#include "MapSystem/Vision/ASVisionDefinition.h"
#include "MapSystem/Vision/ASFogMask.h"
#include "MapSystem/Vision/ASFogOfWarManager.h"
#include "MapSystem/Vision/ASVisionFunctionLibrary.h"
#include "MapSystem/Vision/ASVisionSourceComponent.h"
#include "MapSystem/Vision/ASVisionWorldSubsystem.h"
#include "MapSystem/Zone/ASMapFunctionLibrary.h"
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
		const uint8 Unexplored = VisionDefinition->UnexploredAlpha;
		TargetAlpha.Init(Unexplored, CellCount);
		ShownAlpha.Init(Unexplored, CellCount);
		FadeFromAlpha.Init(0, CellCount);
		DisplayRawAlpha.Init(0, CellCount);
		DisplayTargetAlpha.SetNumUninitialized(CellCount);
		DisplayShownAlpha.SetNumUninitialized(CellCount);
		OthersRawAlpha.Init(0, CellCount);
		OthersTargetAlpha.SetNumUninitialized(CellCount);
		OthersShownAlpha.SetNumUninitialized(CellCount);
		BlurScratch.Reset();
		TilesX = FMath::DivideAndRoundUp(ResolutionX, TileSize);
		TilesY = FMath::DivideAndRoundUp(ResolutionY, TileSize);
		PreviousVisibleTiles.Init(0, TilesX * TilesY);
		CurrentVisibleTiles.Init(0, TilesX * TilesY);
		PendingFadeTiles.Init(0, TilesX * TilesY);
		LocalRegion = FIntRect(0, 0, 0, 0);
		TeamLocalRegion = FIntRect(0, 0, 0, 0);
		LastFullLocalSource.Reset();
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

	UpdateStormFog(DeltaTime);
	UpdateEventScreen(DeltaTime);
	UpdateRadiationScreen(DeltaTime);

	const FASVisionSettings& Settings = VisionDefinition->Settings;
	const float LocalDisplayUpdateHz = Settings.GetLocalDisplayUpdateHz();
	const bool bDisplayOnly = LocalDisplayUpdateHz > Settings.UpdateHz;
	const bool bCanRefresh = !bDisplayOnly || (bHasLocalVisionMask && !bMaskDirty);
	if (bCanRefresh && bHasLocalVisionMask)
	{
		const UASVisionSourceComponent* LocalSource = GetLocalVisionSource();
		// 관전 전환 등으로 로컬 소스가 바뀌면 팀원 마스크도 다시 계산한다.
		const bool bLocalSourceChanged = !LastFullLocalSource.HasSameIndexAndSerialNumber(
			TWeakObjectPtr<const UASVisionSourceComponent>(LocalSource));
		const bool bLocalRefreshDue = bDisplayOnly
			&& GetWorld()->GetTimeSeconds() - LastLocalRebuildTime >= 1.0 / LocalDisplayUpdateHz;
		if (bLocalSourceChanged || NeedsLocalMaskRefresh(LocalSource, bLocalRefreshDue))
		{
			// 대시나 시야 반경 급변도 주기와 무관하게 즉시 반영한다.
			UpdateLocalMask(bDisplayOnly && !bLocalSourceChanged);
			return;
		}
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
		LastFullLocalSource = Context.LocalSource;
		RebuildMassVisibilityBuffer();
	}
	const bool bLocalRegionChanged = LocalRegion != PreviousLocalRegion;
	const bool bFullRecompute = RebuildRawAlpha(PreviousLocalRegion, bLocalRegionChanged, bDisplayOnly);
	if (!bFullRecompute && RawChangedRegions.IsEmpty() && !bLocalRegionChanged)
	{
		UploadLogicalChanges();
		// 래스터 결과가 동일한 경우에는 이 Snapshot도 같은 텍스처 상태로 취급할 수 있다.
		LocalVisionCenter = Context.LocalCenter;
		LastLocalTraceOrigin = Context.LocalOrigin;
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
	LastLocalTraceOrigin = Context.LocalOrigin;
	LocalVisionRadius = Context.LocalRadius;
	LocalVisionSoftness = FMath::Max(1.0f, VisionDefinition->Settings.LocalVisionSoftness);
	UpdateLocalVisionParameters();
}

bool UASFogDisplayComponent::NeedsLocalMaskRefresh(const UASVisionSourceComponent* Source, bool bDisplayRefreshDue) const
{
	if (!VisionDefinition || ResolutionX <= 0 || ResolutionY <= 0)
	{
		return false;
	}

	const AASFogOfWarManager* Manager = Cast<AASFogOfWarManager>(GetOwner());
	if (!Manager || !Source)
	{
		return LocalVisionRadius > 0.0f;
	}

	const FVector CurrentOrigin = Manager->GetTraceLocation(Source->GetOwner());
	const float CurrentRadius = Source->GetVisionRadius(VisionDefinition->Settings, Manager->GetNightAlpha());
	const float TexelWorldSize = ASMapCoords::GridCellWorldSize(GetFogWorldSize(), ResolutionX, ResolutionY);
	// 추가 표시 갱신은 움직인 시야만 따라간다. 정지 중 차폐물 변화는 기존 팀 시야 타이머가 반영한다.
	const float RefreshThreshold = bDisplayRefreshDue ? 1.0f : FMath::Max(1.0f, TexelWorldSize);
	return FVector::DistSquared(CurrentOrigin, LastLocalTraceOrigin) >= FMath::Square(RefreshThreshold)
		|| FMath::Abs(CurrentRadius - LocalVisionRadius) >= RefreshThreshold;
}

bool UASFogDisplayComponent::HasLocalPlayer() const
{
	const UWorld* World = GetWorld();
	return GetNetMode() != NM_DedicatedServer && World && World->GetFirstLocalPlayerFromController() != nullptr;
}

const UASVisionSourceComponent* UASFogDisplayComponent::GetLocalVisionSource() const
{
	const UASVisionWorldSubsystem* Subsystem = UASVisionWorldSubsystem::Get(this);
	if (!Subsystem || !VisionDefinition)
	{
		return nullptr;
	}
	// 관전 중이면 카메라가 따라가는 팀원을, 아니면 내 폰을 쓴다. 등록된 소스 중 로컬 팀이면서 사망·비활성이 아닌 것만 쓴다.
	const int32 LocalTeam = UASVisionFunctionLibrary::GetLocalTeamId(this);
	for (const APawn* Pawn : { UASMapFunctionLibrary::GetLocalViewPawn(this), UASMapFunctionLibrary::GetLocalPlayerPawn(this) })
	{
		if (!Pawn)
		{
			continue;
		}
		for (const UASVisionSourceComponent* Source : Subsystem->GetVisionSources())
		{
			if (Source->GetOwner() == Pawn && Source->GetTeamId() == LocalTeam
				&& Source->IsProvidingVision())
			{
				return Source;
			}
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
	return bDebugMapRevealed || IsLocationInLocalVisionBufferCell(Location);
}

bool UASFogDisplayComponent::IsLocationSeenForSpawning(const FVector& Location) const
{
	// 실제 마스크가 준비되기 전에는 생성을 기다린다.
	return !bHasLocalVisionMask || IsLocationInLocalVisionBufferCell(Location);
}

bool UASFogDisplayComponent::IsLocationInLocalVisionBufferCell(const FVector& Location) const
{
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

	// 월드가 멈춰도 구역 화면 연출을 즉시 끈다.
	if (bActive)
	{
		EventDarkness = 0.0f;
		EventVignette = 0.0f;
		EventRain = 0.0f;
		EventDust = 0.0f;
		EventGlitch = 0.0f;
		RadiationAmount = 0.0f;
		RadiationPulse = 0.0f;
		StormAlpha = 0.0f;
		ApplyEventScreenParameters(false);
		ApplyRadiationScreenParameters();
		ApplyStormFogParameters();
	}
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
