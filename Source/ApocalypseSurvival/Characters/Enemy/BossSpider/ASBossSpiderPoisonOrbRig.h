#pragma once

#include "CoreMinimal.h"
#include "Characters/Enemy/BossSpider/ASBossSpiderPoisonBeamTrace.h"
#include "Engine/EngineTypes.h"
#include "GameFramework/Actor.h"
#include "ASBossSpiderPoisonOrbRig.generated.h"

class UDecalComponent;
class UMaterialInterface;
class UNiagaraComponent;
class UNiagaraSystem;

UENUM()
enum class EASPoisonOrbRigPhase : uint8
{
    Windup,
    Firing,
    Ending
};

USTRUCT()
struct FASPoisonOrbContactProgress
{
    GENERATED_BODY()

    UPROPERTY()
    FIntPoint Cell = FIntPoint::ZeroValue;

    UPROPERTY()
    uint8 Alpha = 0;
};

USTRUCT()
struct FASPoisonOrbRigSetup
{
    GENERATED_BODY()

    UPROPERTY()
    int32 OrbCount = 0;

    UPROPERTY()
    FVector Center = FVector::ZeroVector;

    UPROPERTY()
    float CapsuleRadius = 0.0f;

    UPROPERTY()
    float OrbitRadius = 0.0f;

    UPROPERTY()
    float BeamZ = 0.0f;

    UPROPERTY()
    float BeamWidth = 0.0f;

    UPROPERTY()
    float BeamMaxLength = 0.0f;

    UPROPERTY()
    float PinwheelAngle = 0.0f;

    UPROPERTY()
    TArray<TEnumAsByte<EObjectTypeQuery>> BlockingObjectTypes;

    UPROPERTY()
    float CellSize = 0.0f;

    UPROPERTY()
    float ExitProbeLength = 0.0f;

    UPROPERTY()
    float WalkableFloorZ = 0.0f;

    UPROPERTY()
    int32 MaxPierces = 0;

    UPROPERTY()
    int32 PiercePassCount = 1;

    UPROPERTY()
    float OrbSpawnTime = 0.0f;

    UPROPERTY()
    float OrbDespawnTime = 0.0f;

    UPROPERTY()
    float FireDuration = 0.0f;

    /** 구슬 충전 곡선 길이 (WindupTime + IgniteDelay). 엘리트 빔의 Tracking + Lock 충전과 같은 역할. */
    UPROPERTY()
    float ChargeDuration = 0.0f;

    UPROPERTY()
    float OrbWindupHotTime = 0.0f;

    /** 웅덩이 표면 높이 (보스 발 높이). 구슬은 여기서 BeamZ까지 떠오른다. */
    UPROPERTY()
    float FeetZ = 0.0f;

    UPROPERTY()
    float OrbRiseDelay = 0.0f;

    UPROPERTY()
    float OrbRiseTime = 0.0f;


    UPROPERTY()
    float BeamFadeOutTime = 0.0f;

    UPROPERTY()
    bool bBeamVFXReadsLengthEveryFrame = false;

    UPROPERTY()
    float BeamExtendTime = 0.0f;

    UPROPERTY()
    float OrbScale = 0.0f;

    UPROPERTY()
    TObjectPtr<UNiagaraSystem> OrbVFX;

    UPROPERTY()
    TObjectPtr<UNiagaraSystem> BeamVFX;

    UPROPERTY()
    TObjectPtr<UNiagaraSystem> WallBurnVFX;

    UPROPERTY()
    TObjectPtr<UNiagaraSystem> WallImpactVFX;

    UPROPERTY()
    TObjectPtr<UNiagaraSystem> PierceBurstVFX;

    UPROPERTY()
    TObjectPtr<UMaterialInterface> ScorchDecalMaterial;

    UPROPERTY()
    TObjectPtr<UMaterialInterface> HoleDecalMaterial;

    UPROPERTY()
    float ScorchDecalHalfHeight = 0.0f;

    UPROPERTY()
    float ScorchTileLength = 0.0f;

    UPROPERTY()
    float ScorchEndFade = 0.0f;

    UPROPERTY()
    float ScorchMaxStrokeLength = 0.0f;

    UPROPERTY()
    float ScorchMaxGap = 0.0f;

    UPROPERTY()
    float ScorchPlaneTolerance = 0.0f;

    UPROPERTY()
    float ScorchNormalDot = 1.0f;

    UPROPERTY()
    float HoleDecalHalfSize = 0.0f;

    UPROPERTY()
    float HoleTileLength = 0.0f;

    UPROPERTY()
    float HoleEndFade = 0.0f;

    UPROPERTY()
    float DecalDepth = 0.0f;


    UPROPERTY()
    float DecalLingerTime = 0.0f;

    UPROPERTY()
    float DecalFadeTime = 0.0f;

    UPROPERTY()
    float DecalFadeStaggerTime = 0.0f;

    UPROPERTY()
    int32 MaxScorchDecals = 0;

    UPROPERTY()
    float StartServerTime = 0.0f;
};

/** Owns the replicated presentation state and renders the local poison orb effects. */
UCLASS(Blueprintable)
class APOCALYPSESURVIVAL_API AASBossSpiderPoisonOrbRig : public AActor
{
    GENERATED_BODY()

public:
    AASBossSpiderPoisonOrbRig();

    virtual void Tick(float DeltaSeconds) override;
    virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;
    virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;

    void InitializeRig(const FASPoisonOrbRigSetup& InSetup);
    void ServerSetAngle(float Angle, float Velocity, float ServerTime);
    void ServerSetPhase(EASPoisonOrbRigPhase NewPhase, float ServerTime);
    void ServerAddPiercedCell(FIntPoint Cell);
    void ServerSetCorrosionProgress(int32 BeamIndex, FIntPoint Cell, float Alpha01);
    void ServerBeginEnd(bool bImmediate);

    EASPoisonOrbRigPhase GetPhase() const { return Phase; }

private:
    enum class EWallStrokeKind : uint8
    {
        Scorch,
        Hole
    };

    /**
     * 벽면 하나에 가로로 이어지는 자국 줄 (데칼 하나).
     * 줄 위치 = Origin + Axis * t, t ∈ [TMin, TMax]. Axis는 벽 법선만으로 정해지는 수평 방향이라
     * 같은 벽면의 줄은 레이저와 상관없이 같은 축을 쓴다.
     */
    struct FWallStroke
    {
        TWeakObjectPtr<UDecalComponent> Component;
        EWallStrokeKind Kind = EWallStrokeKind::Scorch;
        FASPoisonBeamSurface Surface;
        FVector Origin = FVector::ZeroVector;
        FVector Normal = FVector::ZeroVector;
        FVector Axis = FVector::ZeroVector;
        float TMin = 0.0f;
        float TMax = 0.0f;
        float Progress = 0.0f;
        float TileOffset = 0.0f;
        float LastTouchServerTime = 0.0f;
    };

    UFUNCTION()
    void OnRep_Setup();

    UFUNCTION()
    void OnRep_PiercedCells();

    UNiagaraComponent* CreateEffectComponent(UNiagaraSystem* Effect);
    void StopLocalEffects();
    void PaintWallStroke(EWallStrokeKind Kind, const FASPoisonBeamSurface& Surface, const FVector& Point,
        const FVector& WallNormal, float Progress, float ServerNow, const FVector* PreviousContact = nullptr);
    void ApplyWallStroke(const FWallStroke& Stroke) const;
    bool IsSameWallLine(const FWallStroke& Stroke, EWallStrokeKind Kind, const FASPoisonBeamSurface& Surface,
        const FVector& Point, const FVector& WallNormal) const;
    void UpdateWallContact(int32 BeamIndex, const FASPoisonBeamTraceResult& Trace, float ServerNow);
    void ClearWallContact(int32 BeamIndex);
    static FVector MakeWallStrokeAxis(const FVector& WallNormal);
    static FRotator MakeWallDecalRotation(const FVector& WallNormal, const FVector& AlongWall);
    void RenderPierceBurst(const FASPoisonBeamPierce& Pierce);
    UDecalComponent* SpawnDecal(UMaterialInterface* Material, float HalfWidth, float HalfHeight,
        const FVector& Location, const FRotator& Rotation, float Progress);
    void StartDecalFades();
    float GetSynchronizedWorldTime() const;

    UPROPERTY(ReplicatedUsing = OnRep_Setup)
    FASPoisonOrbRigSetup Setup;

    UPROPERTY(Replicated)
    EASPoisonOrbRigPhase Phase = EASPoisonOrbRigPhase::Windup;

    UPROPERTY(Replicated)
    float PhaseStartServerTime = 0.0f;

    UPROPERTY(Replicated)
    float AngleDeg = 0.0f;

    UPROPERTY(Replicated)
    float AngularVelocityDeg = 0.0f;

    UPROPERTY(Replicated)
    float AngleServerTime = 0.0f;

    UPROPERTY(ReplicatedUsing = OnRep_PiercedCells)
    TArray<FIntPoint> PiercedCells;

    UPROPERTY(Replicated)
    TArray<FASPoisonOrbContactProgress> BeamCorrosionProgress;

    UPROPERTY(Replicated)
    bool bImmediateEnd = false;

    UPROPERTY(Transient)
    TArray<TObjectPtr<UNiagaraComponent>> OrbComponents;

    UPROPERTY(Transient)
    TArray<TObjectPtr<UNiagaraComponent>> BeamComponents;

    UPROPERTY(Transient)
    TArray<TObjectPtr<UNiagaraComponent>> WallBurnComponents;

    TSet<FIntPoint> PiercedCellCache;
    TSet<FIntPoint> HoleFxCells;
    /** The preceding verified contact, used only for a continuous sweep across the same wall. */
    struct FBeamImpactMemory
    {
        FASPoisonBeamSurface Surface;
        FVector Point = FVector::ZeroVector;
        FVector Normal = FVector::ZeroVector;
        bool bValid = false;
    };

    TArray<FBeamImpactMemory> LastScorchImpacts;

    TArray<FWallStroke> WallStrokes;
    float ScorchDecalCenterOffset = 0.0f;
    float HoleDecalCenterOffset = 0.0f;

    bool bVisualsInitialized = false;
    bool bOrbVisualsStarted = false;
    bool bBeamVisualsStarted = false;
    bool bDecalFadesStarted = false;
};
