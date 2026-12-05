#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "MapSystem/Zone/ASMapTypes.h"
#include "MapSystem/Zone/Effects/ASZoneEffectDefinition.h"
#include "ASFogDisplayComponent.generated.h"

class APawn;
class APostProcessVolume;
class UASVisionDefinition;
class AASFogOfWarManager;
class UASVisionSourceComponent;
class UASVisionWorldSubsystem;
class UMaterialInstanceDynamic;
class UTexture2D;

/** FogTexture를 다른 렌더링 시스템에 바인딩할 때 필요한 월드별 상태다. */
struct FASFogMaterialState
{
	UTexture2D* FogTexture = nullptr;
	FVector2D MapWorldMin = FVector2D::ZeroVector;
	FVector2D MapWorldSize = FVector2D(1.0, 1.0);
	FVector2D LocalVisionCenter = FVector2D::ZeroVector;
	float LocalVisionRadius = 0.0f;
	float LocalVisionSoftness = 90.0f;
	bool bHasLocalVisionMask = false;

	bool operator==(const FASFogMaterialState& Other) const = default;
};

/** 로컬 CPU 시야/탐색 마스크, 안개 텍스처, 월드 포스트 프로세스. */
UCLASS(ClassGroup = (AS))
class APOCALYPSESURVIVAL_API UASFogDisplayComponent : public UActorComponent
{
	GENERATED_BODY()

public:
	UASFogDisplayComponent();

	virtual void TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction) override;

	void Configure(UASVisionDefinition* Definition, const FVector2D& WorldMin, const FVector2D& WorldMax);
	UTexture2D* GetFogTexture() const { return FogTexture; }
	FASFogMaterialState GetMaterialState() const;

	/** 로컬 월드 안개의 현재 폭풍 안개 강도를 반환한다. */
	UFUNCTION(BlueprintPure, Category = "AS|Vision")
	float GetStormFogAlpha() const { return StormAlpha; }
	/** 로컬 팀 시야 마스크가 적어도 한 번 갱신됐는지 반환한다. */
	bool HasLocalVisionMask() const { return bDebugMapRevealed || bHasLocalVisionMask; }
	void SetDebugMapRevealed(bool bEnabled);
	bool IsLocationExplored(const FVector& Location) const;
	bool IsLocationVisibleLocally(const FVector& Location) const;
	const UASVisionSourceComponent* GetLocalVisionSource() const;
	/** 현재 로컬 팀 시야 주변의 Mass ISM 유지 Buffer에 위치하는지 반환한다. */
	bool IsLocationInLocalVisionBuffer(const FVector& Location) const;
	bool IsLocationSeenForSpawning(const FVector& Location) const;
	void ResetExplored();
	/** bDisplayOnly는 마지막 팀 마스크를 유지하고 로컬 표시 Snapshot만 갱신한다. */
	void UpdateLocalMask(bool bDisplayOnly = false);

	/** 제한 영역이 없는 로컬 전용 포스트 프로세스 볼륨으로 안개 텍스처를 적용한다. */
	void UpdateWorldFog();
	void RemoveWorldFog();
	void SetBossIntroActive(bool bActive, const FVector& BossLocation = FVector::ZeroVector, float Radius = 600.0f);

private:
	friend class FASDebugRevealMapTest;
	bool bDebugMapRevealed = false;
	friend class FASBossIntroFogTest;
	float GetBossIntroFogOpacityScale(const FVector2D& WorldLocation) const;
	FVector2D BossIntroCenter = FVector2D::ZeroVector;
	float BossIntroRadius = 0.0f;
	bool bBossIntroActive = false;
	struct FLocalMaskContext
	{
		bool bWallOcclusion;
		float NightAlpha;
		int32 LocalTeam;
		FVector2D WorldSize;
		int32 BlurRadius;
		const UASVisionSourceComponent* LocalSource;
		FVector LocalOrigin = FVector::ZeroVector;
		FVector2D LocalCenter = FVector2D::ZeroVector;
		float LocalRadius = 0.0f;
	};
	void AdvancePendingFade();
	void ClearPreviousVisibleCells();
	bool NeedsLocalMaskRefresh(const UASVisionSourceComponent* Source, bool bDisplayRefreshDue) const;
	void TraceSource(const AASFogOfWarManager& Manager, const UASVisionSourceComponent* Source,
		const FVector& Origin, float Radius, float DisplayRadius, const UASVisionSourceComponent* LocalSource);
	FIntRect RasterizeTeamSources(const UASVisionWorldSubsystem& Subsystem,
		const AASFogOfWarManager& Manager, const FLocalMaskContext& Context, bool bDisplayOnly);
	bool RebuildRawAlpha(const FIntRect& PreviousLocalRegion, bool bLocalRegionChanged, bool bDisplayOnly);
	void CopyLocalAlphaOutsideRegion(TArray<uint8>& Display, TArray<uint8>& Others,
		const TArray<uint8>& Alpha, const FIntRect& Region, const FIntRect& Excluded);
	void BlurLocalAlpha(const FIntRect& Region, int32 BlurRadius);
	void BlurChangedRegions(bool bFullRecompute, bool bLocalRegionChanged, int32 BlurRadius, bool bDisplayOnly);
	void CommitLocalMaterialChannels(const FIntRect& Region);
	void ResolveExitedLocalRegion(const FIntRect& PreviousLocalRegion, TArray<FIntRect>& OutUploadRegions);
	void StartTeamFogFade(float FadeSeconds);

	FVector2D GetFogWorldSize() const { return (FogWorldMax - FogWorldMin).ComponentMax(FVector2D(1.0, 1.0)); }
	FVector2D WorldToGrid(const FVector& Location) const;
	int32 GridIndexAt(const FVector& Location) const;
	bool IsLocationInLocalVisionBufferCell(const FVector& Location) const;
	void RasterizeEllipse(TArray<uint8>& Cells, const FVector2D& Center, const FVector2D& Radii, bool bMarkTiles = true);
	void RasterizeTriangle(TArray<uint8>& Cells, const FVector2D& A, const FVector2D& B, const FVector2D& C, bool bMarkTiles = true);
	bool HasLocalPlayer() const;
	void UpdateLocalVisionParameters();
	void RefreshWorldFogBlendables();
	const UASZoneEffectDefinition* GetViewZoneEventStatuses(TArray<FASZoneEventStatus>& OutStatuses) const;
	const UASZoneEffectDefinition* GetZoneEventStatusesAt(const FVector& Location, TArray<FASZoneEventStatus>& OutStatuses) const;
	const FASZoneEventSettings* GetStormFogTarget(float& OutAlpha) const;
	void ApplyStormFogParameters();
	void UpdateStormFog(float DeltaTime);
	void ApplyEventScreenParameters(bool bInitializeDustTime);
	void UpdateEventScreen(float DeltaTime);
	void ApplyRadiationScreenParameters();
	void UpdateRadiationScreen(float DeltaTime);
	/** 폰이 방사능을 쌓는 구역 이벤트가 진행 중인 구역 안에 있으면 true. */
	bool IsInActiveRadiationEvent(const APawn* Pawn) const;
	void UpdateShownAlpha(float Fraction);
	void RebuildMassVisibilityBuffer();
	void UploadLogicalChanges();
	void UploadTexture(const TArray<FIntRect>& DirtyRegions);
	FIntRect TileRegion(int32 TileIndex) const;
	/** Min 포함, Max 제외인 Region과 겹치는 시야 타일을 표시한다. */
	void MarkVisibleTiles(const FIntRect& Region);
	void MarkPendingTiles(const FIntRect& Region);

	UPROPERTY(Transient)
	TObjectPtr<UTexture2D> FogTexture;

	UPROPERTY(Transient)
	TObjectPtr<UASVisionDefinition> VisionDefinition;

	UPROPERTY(Transient)
	TObjectPtr<UMaterialInstanceDynamic> WorldFogMaterial;

	UPROPERTY(Transient)
	TObjectPtr<UMaterialInstanceDynamic> EventScreenMID;

	UPROPERTY(Transient)
	TObjectPtr<APostProcessVolume> WorldFogVolume;

	TArray<uint8> VisibleCells;
	/** 알파가 그대로여도 논리 시야 변경을 업로드한다. */
	TArray<uint8> UploadedVisibleCells;
	/** VisibleCells를 MassVisibilityBufferDistance만큼 확장한 로컬 표현 유지 영역. */
	TArray<uint8> MassVisibilityBufferCells;
	/** Mass Visibility Buffer를 선형 시간에 확장하기 위한 3-4 chamfer 거리 필드. */
	TArray<int32> MassVisibilityDistanceScratch;
	TArray<uint8> DisplayCells;
	/** 기존 안개 알파와 탐색 기록에는 벽 표면 패딩을 유지한다. */
	TArray<uint8> TeamDisplayCells;
	TArray<uint8> OthersCells;
	TArray<uint8> OthersVisibleCells;
	TArray<uint8> ExploredCells;
	TArray<uint8> RawAlpha;
	TArray<uint8> TargetAlpha;
	TArray<uint8> ShownAlpha;
	TArray<uint8> FadeFromAlpha;
	TArray<uint8> DisplayRawAlpha;
	TArray<uint8> DisplayTargetAlpha;
	TArray<uint8> DisplayShownAlpha;
	TArray<uint8> OthersRawAlpha;
	TArray<uint8> OthersTargetAlpha;
	TArray<uint8> OthersShownAlpha;
	TArray<uint8> BlurScratch;
	TArray<FVector2D> OcclusionPoints;
	TArray<FVector2D> DisplayOcclusionPoints;
	TArray<FVector2D> ExtendedOcclusionPoints;
	/** 래스터 경계를 기록하고 변경과 페이드를 16셀 단위로 추적한다. */
	static constexpr int32 TileSize = 16;
	int32 TilesX = 0;
	int32 TilesY = 0;
	TArray<uint8> PreviousVisibleTiles;
	TArray<uint8> CurrentVisibleTiles;
	TArray<uint8> PendingFadeTiles;
	/** G/R이 A와 달라지는 로컬 영역이다. */
	FIntRect LocalRegion = FIntRect(0, 0, 0, 0);
	/** 마지막 전체 갱신의 자기 시야도 G/R로 덮어 A에 남은 밝은 잔상을 가린다. */
	FIntRect TeamLocalRegion = FIntRect(0, 0, 0, 0);
	/** 마지막 전체 갱신에서 팀원 마스크 계산 시 제외한 로컬 시야 소스다. */
	TWeakObjectPtr<const UASVisionSourceComponent> LastFullLocalSource;
	/** 타이머와 로컬 표시 Tick이 같은 갱신 간격을 공유한다. */
	double LastLocalRebuildTime = 0.0;
	float FadeStartTime = 0.0f;
	bool bHasPendingFade = false;
	/** 타일 안에서 원본 알파가 실제로 바뀐 셀의 최소 사각형을 패스마다 재사용한다. */
	TArray<FIntRect> RawChangedRegions;
	TArray<FIntRect> LogicalChangedRegions;
	TArray<FIntRect> ShownChangedRegions;
	/** U는 월드 Y를, V는 월드 X를 따른다. */
	int32 ResolutionX = 0;
	int32 ResolutionY = 0;
	FVector2D FogWorldMin = FVector2D::ZeroVector;
	FVector2D FogWorldMax = FVector2D::ZeroVector;
	FVector2D LocalVisionCenter = FVector2D::ZeroVector;
	FVector LastLocalTraceOrigin = FVector::ZeroVector;
	float LocalVisionRadius = 0.0f;
	float LocalVisionSoftness = 90.0f;
	FName DisplayedFogEventId;
	FLinearColor DisplayedFogColor = FLinearColor::White;
	float DisplayedFogHaze = 0.0f;
	float StormAlpha = 0.0f;
	float StormNightAlpha = 0.0f;
	float EventDarkness = 0.0f;
	float EventVignette = 0.0f;
	float EventRain = 0.0f;
	float EventDust = 0.0f;
	FASZoneEventStatus EventDustStatus;
	FASZoneEventWindSettings EventDustWindSettings;
	double EventDustTime = 0.0;
	FVector2f EventDustWind = FVector2f(1.0f, 0.3f);
	float EventDustSpeed = 1.0f;
	float EventGlitch = 0.0f;
	bool bEventScreenFlicker = false;
	bool bGlitchFlicker = false;
	float RadiationAmount = 0.0f;
	float RadiationPulse = 0.0f;
	bool bMaskDirty = true;
	/** 첫 RasterizeTeamSources 전에는 VisibleCells가 모두 0이므로 표현 컬링에 사용하면 안 된다. */
	bool bHasLocalVisionMask = false;
	/** 첫 표시와 텍스처 재생성은 페이드 없이 현재 목표 전체를 업로드한다. */
	bool bInitializeShownAlpha = true;
};
