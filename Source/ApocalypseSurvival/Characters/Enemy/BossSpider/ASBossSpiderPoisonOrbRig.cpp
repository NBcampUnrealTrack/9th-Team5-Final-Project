#include "Characters/Enemy/BossSpider/ASBossSpiderPoisonOrbRig.h"

#include "Characters/Enemy/ASMonsterPoisonChargeActor.h"
#include "Components/DecalComponent.h"
#include "Components/SceneComponent.h"
#include "Engine/World.h"
#include "GAS/Characters/Enemies/Abilities/ASBossSpiderPresentationTags.h"
#include "GameFramework/GameStateBase.h"
#include "Kismet/GameplayStatics.h"
#include "Kismet/KismetMathLibrary.h"
#include "Mass/Monster/Audio/ASMonsterAudioDirector.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Materials/MaterialInterface.h"
#include "Net/UnrealNetwork.h"
#include "NiagaraComponent.h"
#include "NiagaraFunctionLibrary.h"
#include "NiagaraSystem.h"

namespace
{
    constexpr float MaxAngleExtrapolation = 0.25f;
    constexpr float DecalCleanupGrace = 0.1f;
    constexpr float RigCleanupGrace = 0.2f;
    constexpr float MaxCorrosionByte = TNumericLimits<uint8>::Max();
    // 0 스케일 Transform은 Niagara Local Space 계산을 깨뜨리므로 최소 길이를 둔다.
    constexpr float MinVisualBeamLength = 1.0f;

    const FName OrbAlphaParameter(TEXT("User.OrbAlpha"));
    const FName OrbWindupHotParameter(TEXT("User.OrbWindupHot"));
    const FName OrbRisingParameter(TEXT("User.OrbRising"));
    const FName OrbScaleParameter(TEXT("User.OrbScale"));
    const FName BeamStartParameter(TEXT("User.BeamStart"));
    const FName BeamEndParameter(TEXT("User.BeamEnd"));
    const FName BeamWidthParameter(TEXT("User.BeamWidth"));
    const FName BeamDurationParameter(TEXT("User.BeamDisplayDuration"));
    const FName BeamLengthParameter(TEXT("User.BeamLength"));
    const FName BeamFadeParameter(TEXT("User.BeamFade"));
    const FName WallLightEnabledParameter(TEXT("User.WallLightEnabled"));
    const FName DecalProgressParameter(TEXT("Progress"));
    const FName DecalStrokeLengthParameter(TEXT("StrokeLength"));
    const FName DecalTileLengthParameter(TEXT("TileLength"));
    const FName DecalTileOffsetParameter(TEXT("TileOffset"));
    const FName DecalEndFadeParameter(TEXT("EndFade"));
    const FName DecalStrokeAxisParameter(TEXT("StrokeAxis"));
    const FName DecalContactVParameter(TEXT("ContactV"));
    const FName DecalFlipVParameter(TEXT("FlipV"));
    // 구멍 줄은 부식 줄 위에 그린다.
    constexpr int32 ScorchDecalSortOrder = 0;
    constexpr int32 HoleDecalSortOrder = 1;

    float TimeProgress(const float Elapsed, const float Duration)
    {
        return Duration > 0.0f ? FMath::Clamp(Elapsed / Duration, 0.0f, 1.0f) : 1.0f;
    }

    float GetDecalCenterOffset(const UMaterialInterface* Material, const float HalfHeight)
    {
        float ContactV = 0.5f;
        float FlipV = 0.0f;
        if (Material)
        {
            Material->GetScalarParameterValue(FHashedMaterialParameterInfo(DecalContactVParameter), ContactV);
            Material->GetScalarParameterValue(FHashedMaterialParameterInfo(DecalFlipVParameter), FlipV);
        }
        ContactV = FMath::Clamp(ContactV, 0.0f, 1.0f);
        ContactV = FMath::Lerp(ContactV, 1.0f - ContactV, FMath::Clamp(FlipV, 0.0f, 1.0f));
        return (0.5f - ContactV) * 2.0f * HalfHeight;
    }

    /**
     * NS_VenomSpider_HighPressureJet은 User.BeamEnd/BeamWidth를 입자 생성 시점에만 읽는다 (단발 저격 빔용).
     * 그래서 기준 길이 · 폭으로 한 번만 시작하고, 이후 길이와 페이드는 Local Space 컴포넌트 스케일로 바꾼다.
     */
    void StartBeamEffect(UNiagaraComponent* Component, const float ReferenceLength, const float Width,
        const float Duration)
    {
        if (!Component)
        {
            return;
        }

        Component->SetVariableVec3(BeamStartParameter, FVector::ZeroVector);
        Component->SetVariableVec3(BeamEndParameter, FVector(ReferenceLength, 0.0f, 0.0f));
        Component->SetVariableFloat(BeamWidthParameter, Width);
        Component->SetVariableFloat(BeamDurationParameter, Duration);
        Component->Activate(true);
    }

    void PlaceBeamEffect(UNiagaraComponent* Component, const FVector& Start, const FVector& Direction,
        const float LengthScale, const float WidthScale)
    {
        if (Component)
        {
            Component->SetWorldLocationAndRotation(Start, Direction.Rotation());
            Component->SetWorldScale3D(FVector(LengthScale, WidthScale, WidthScale));
        }
    }

    /** 보스 전용 빔: 스케일 1, 길이 · 페이드는 매 프레임 파라미터로. Niagara가 Particle Update에서 읽는다. */
    void PlaceParametricBeamEffect(UNiagaraComponent* Component, const FVector& Start, const FVector& Direction,
        const float Length, const float Fade)
    {
        if (Component)
        {
            Component->SetWorldLocationAndRotation(Start, Direction.Rotation());
            Component->SetWorldScale3D(FVector::OneVector);
            Component->SetVariableFloat(BeamLengthParameter, Length);
            Component->SetVariableFloat(BeamFadeParameter, Fade);
            Component->SetVariableVec3(BeamEndParameter, FVector(Length, 0.0f, 0.0f));
        }
    }

    void StopEffect(UNiagaraComponent* Component)
    {
        if (Component && Component->IsActive())
        {
            Component->DeactivateImmediate();
        }
    }
}

AASBossSpiderPoisonOrbRig::AASBossSpiderPoisonOrbRig()
{
    bReplicates = true;
    bAlwaysRelevant = true;
    SetReplicateMovement(false);
    SetNetUpdateFrequency(30.0f);
    PrimaryActorTick.bCanEverTick = true;

    SetRootComponent(CreateDefaultSubobject<USceneComponent>(TEXT("SceneRoot")));
}

void AASBossSpiderPoisonOrbRig::InitializeRig(const FASPoisonOrbRigSetup& InSetup)
{
    if (!HasAuthority())
    {
        return;
    }

    Setup = InSetup;
    PhaseStartServerTime = Setup.StartServerTime;
    AngleServerTime = Setup.StartServerTime;
    BeamCorrosionProgress.SetNum(Setup.OrbCount);
    OnRep_Setup();
}

void AASBossSpiderPoisonOrbRig::ServerSetAngle(const float Angle, const float Velocity, const float ServerTime)
{
    if (HasAuthority())
    {
        AngleDeg = Angle;
        AngularVelocityDeg = Velocity;
        AngleServerTime = ServerTime;
    }
}

void AASBossSpiderPoisonOrbRig::ServerSetPhase(const EASPoisonOrbRigPhase NewPhase, const float ServerTime)
{
    if (HasAuthority())
    {
        Phase = NewPhase;
        PhaseStartServerTime = ServerTime;
        ForceNetUpdate();
    }
}

void AASBossSpiderPoisonOrbRig::ServerAddPiercedCell(const FIntPoint Cell)
{
    if (!HasAuthority() || PiercedCellCache.Contains(Cell))
    {
        return;
    }

    PiercedCells.Add(Cell);
    PiercedCellCache.Add(Cell);
    ForceNetUpdate();
}

void AASBossSpiderPoisonOrbRig::ServerSetCorrosionProgress(const int32 BeamIndex, const FIntPoint Cell, const float Alpha01)
{
    if (HasAuthority() && BeamCorrosionProgress.IsValidIndex(BeamIndex))
    {
        FASPoisonOrbContactProgress& Progress = BeamCorrosionProgress[BeamIndex];
        Progress.Cell = Cell;
        Progress.Alpha = static_cast<uint8>(
            FMath::RoundToInt(FMath::Clamp(Alpha01, 0.0f, 1.0f) * MaxCorrosionByte));
    }
}

void AASBossSpiderPoisonOrbRig::ServerBeginEnd(const bool bImmediate)
{
    if (!HasAuthority() || Phase == EASPoisonOrbRigPhase::Ending)
    {
        return;
    }

    bImmediateEnd = bImmediate;
    ServerSetPhase(EASPoisonOrbRigPhase::Ending, GetSynchronizedWorldTime());
    StartDecalFades();
    if (bImmediateEnd)
    {
        StopLocalEffects();
    }
    SetLifeSpan(FMath::Max(Setup.BeamFadeOutTime, Setup.OrbDespawnTime) + RigCleanupGrace);
}

void AASBossSpiderPoisonOrbRig::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
    Super::GetLifetimeReplicatedProps(OutLifetimeProps);
    DOREPLIFETIME_CONDITION(AASBossSpiderPoisonOrbRig, Setup, COND_InitialOnly);
    DOREPLIFETIME(AASBossSpiderPoisonOrbRig, Phase);
    DOREPLIFETIME(AASBossSpiderPoisonOrbRig, PhaseStartServerTime);
    DOREPLIFETIME(AASBossSpiderPoisonOrbRig, AngleDeg);
    DOREPLIFETIME(AASBossSpiderPoisonOrbRig, AngularVelocityDeg);
    DOREPLIFETIME(AASBossSpiderPoisonOrbRig, AngleServerTime);
    DOREPLIFETIME(AASBossSpiderPoisonOrbRig, PiercedCells);
    DOREPLIFETIME(AASBossSpiderPoisonOrbRig, BeamCorrosionProgress);
    DOREPLIFETIME(AASBossSpiderPoisonOrbRig, bImmediateEnd);
}

void AASBossSpiderPoisonOrbRig::OnRep_Setup()
{
    if (GetNetMode() == NM_DedicatedServer || bVisualsInitialized || Setup.OrbCount <= 0 || !Setup.OrbVFX || !Setup.BeamVFX)
    {
        return;
    }

    OrbComponents.Reserve(Setup.OrbCount);
    BeamComponents.Reserve(Setup.OrbCount);
    WallBurnComponents.Reserve(Setup.OrbCount);
    LastScorchImpacts.SetNum(Setup.OrbCount);
    ScorchDecalCenterOffset = GetDecalCenterOffset(Setup.ScorchDecalMaterial, Setup.ScorchDecalHalfHeight);
    HoleDecalCenterOffset = GetDecalCenterOffset(Setup.HoleDecalMaterial, Setup.HoleDecalHalfSize);
    for (int32 Index = 0; Index < Setup.OrbCount; ++Index)
    {
        OrbComponents.Add(CreateEffectComponent(Setup.OrbVFX));
        BeamComponents.Add(CreateEffectComponent(Setup.BeamVFX));
        WallBurnComponents.Add(CreateEffectComponent(Setup.WallBurnVFX));
    }
    bVisualsInitialized = true;
}

void AASBossSpiderPoisonOrbRig::OnRep_PiercedCells()
{
    PiercedCellCache.Reset();
    PiercedCellCache.Reserve(PiercedCells.Num());
    for (const FIntPoint& Cell : PiercedCells)
    {
        PiercedCellCache.Add(Cell);
    }
}

UNiagaraComponent* AASBossSpiderPoisonOrbRig::CreateEffectComponent(UNiagaraSystem* Effect)
{
    if (!Effect)
    {
        return nullptr;
    }

    UNiagaraComponent* Component = NewObject<UNiagaraComponent>(this);
    Component->SetAutoActivate(false);
    Component->SetAutoDestroy(false);
    Component->SetAsset(Effect);
    AddInstanceComponent(Component);
    Component->SetupAttachment(GetRootComponent());
    Component->RegisterComponent();
    return Component;
}

void AASBossSpiderPoisonOrbRig::Tick(const float DeltaSeconds)
{
    Super::Tick(DeltaSeconds);
    if (!bVisualsInitialized)
    {
        return;
    }

    const bool bEnding = Phase == EASPoisonOrbRigPhase::Ending;
    if (bEnding)
    {
        StartDecalFades();
    }
    if (bImmediateEnd)
    {
        StopLocalEffects();
        return;
    }

    const float ServerNow = GetSynchronizedWorldTime();
    const float VisualAngle = AngleDeg + AngularVelocityDeg
        * FMath::Clamp(ServerNow - AngleServerTime, 0.0f, MaxAngleExtrapolation);
    const float PhaseElapsed = FMath::Max(0.0f, ServerNow - PhaseStartServerTime);
    const float SinceStart = ServerNow - Setup.StartServerTime;
    // 웅덩이 표면에서 구슬이 맺힌 다음 빔 발사 높이까지 올라간다.
    const float SinceOrbSpawn = SinceStart - Setup.OrbRiseDelay;
    const float SinceRise = SinceOrbSpawn - Setup.OrbSpawnTime;
    const float ChargeProgress = TimeProgress(SinceOrbSpawn, Setup.ChargeDuration - Setup.OrbRiseDelay);
    const float RiseAlpha = static_cast<float>(UKismetMathLibrary::Ease(0.0, 1.0,
        TimeProgress(SinceRise, Setup.OrbRiseTime), EEasingFunc::EaseOut));
    const float OrbSpawnAlpha = SinceOrbSpawn > 0.0f ? TimeProgress(SinceOrbSpawn, Setup.OrbSpawnTime) : 0.0f;
    const float OrbAlpha = bEnding
        ? 1.0f - TimeProgress(PhaseElapsed, Setup.OrbDespawnTime)
        : static_cast<float>(UKismetMathLibrary::Ease(0.0, 1.0, OrbSpawnAlpha, EEasingFunc::EaseOut));
    const bool bWindup = Phase == EASPoisonOrbRigPhase::Windup;
    const bool bOrbRising = bWindup && SinceRise >= 0.0f && SinceRise < Setup.OrbRiseTime;
    const float OrbWindupHotTime = FMath::Min(Setup.OrbWindupHotTime, Setup.ChargeDuration);
    const float OrbWindupHot = bWindup && OrbWindupHotTime > 0.0f
        ? TimeProgress(SinceStart - (Setup.ChargeDuration - OrbWindupHotTime), OrbWindupHotTime) : 0.0f;
    const float OrbScale = Setup.OrbScale * OrbAlpha;
    const float BeamFade = bEnding ? 1.0f - TimeProgress(PhaseElapsed, Setup.BeamFadeOutTime) : 1.0f;
    const bool bShowBeams = !bWindup && BeamFade > 0.0f;
    const float BeamDuration = Setup.FireDuration + Setup.BeamFadeOutTime;

    FASPoisonBeamTraceParams TraceParams;
    if (bShowBeams)
    {
        TraceParams.World = GetWorld();
        TraceParams.IgnoreActor = GetOwner();
        TraceParams.MaxLength = Setup.BeamMaxLength;
        TraceParams.Width = Setup.BeamWidth;
        TraceParams.CellSize = Setup.CellSize;
        TraceParams.ExitProbeLength = Setup.ExitProbeLength;
        TraceParams.WalkableFloorZ = Setup.WalkableFloorZ;
        TraceParams.MaxPierces = Setup.MaxPierces;
        TraceParams.PiercedCells = &PiercedCellCache;
        TraceParams.ObjectTypes = FCollisionObjectQueryParams(Setup.BlockingObjectTypes);
    }

    for (int32 Index = 0; Index < Setup.OrbCount; ++Index)
    {
        const FASPoisonOrbBeamGeometry Geometry = FASBossSpiderPoisonBeamTrace::OrbGeometry(Setup.Center,
            Setup.BeamZ, Setup.CapsuleRadius, Setup.OrbitRadius, Setup.PinwheelAngle, Setup.OrbCount, VisualAngle, Index);
        if (UNiagaraComponent* Orb = OrbComponents[Index])
        {
            // 엘리트 독액처럼 발사 방향으로 늘어난 목 형태를 소진 중에도 유지한다.
            const FVector OrbShape = bWindup
                ? AASMonsterPoisonChargeActor::ComputeChargeScale3D(ChargeProgress)
                : FVector(AASMonsterPoisonChargeActor::BeamSourceNeckStretch, 1.0f, 1.0f);
            const float HeightAlpha = bWindup ? RiseAlpha : 1.0f;
            FVector OrbLocation = Geometry.OrbLocation;
            OrbLocation.Z = FMath::Lerp(Setup.FeetZ, Setup.BeamZ, HeightAlpha);
            Orb->SetWorldLocationAndRotation(OrbLocation, Geometry.BeamDirection.Rotation());
            Orb->SetWorldScale3D(OrbShape * OrbScale);
            Orb->SetVariableFloat(OrbAlphaParameter, OrbAlpha);
            Orb->SetVariableFloat(OrbWindupHotParameter, OrbWindupHot);
            Orb->SetVariableFloat(OrbRisingParameter, bOrbRising ? 1.0f : 0.0f);
            Orb->SetVariableFloat(OrbScaleParameter, OrbScale);
            // OrbVFX는 보스 전용 루프 이펙트(NS_BossSpider_PoisonOrbCharge)라 한 번 켜면 정지할 때까지 유지된다.
            if (!Orb->IsActive() && OrbAlpha > 0.0f && !bEnding)
            {
                Orb->Activate(true);
            }
            if (bEnding && OrbAlpha <= 0.0f)
            {
                StopEffect(Orb);
            }
        }

        if (!bShowBeams)
        {
            StopEffect(BeamComponents[Index]);
            ClearWallContact(Index);
            continue;
        }

        TraceParams.Start = Geometry.OrbLocation;
        TraceParams.Direction = Geometry.BeamDirection;
        FASPoisonBeamTraceResult TraceResult;
        FASBossSpiderPoisonBeamTrace::TraceBeam(TraceParams, TraceResult);
        if (!bBeamVisualsStarted)
        {
            StartBeamEffect(BeamComponents[Index], Setup.BeamMaxLength, Setup.BeamWidth, BeamDuration);
            if (Setup.bBeamVFXReadsLengthEveryFrame && BeamComponents[Index])
            {
                // 첫 프레임 입자가 최대 길이로 번쩍이지 않게 0에서 시작한다.
                BeamComponents[Index]->SetVariableFloat(BeamLengthParameter, MinVisualBeamLength);
                BeamComponents[Index]->SetVariableFloat(BeamFadeParameter, BeamFade);
            }
        }
        // 벽 접점 조준은 빔에만 적용하고, 구슬은 기본 발사 방향을 유지한다.
        const FVector BeamDelta = TraceResult.ImpactSurface.IsValid()
            ? TraceResult.ImpactPoint - Geometry.OrbLocation : Geometry.BeamDirection * TraceResult.Length;
        // 발사 직후에는 빔이 구슬에서 뻗어 나간다 (표시만). 막힌 지점보다 길어지지는 않는다.
        const float ExtendAlpha = Phase == EASPoisonOrbRigPhase::Firing
            ? TimeProgress(PhaseElapsed, Setup.BeamExtendTime) : 1.0f;
        const float VisualLength = FMath::Max(FMath::Min(static_cast<float>(BeamDelta.Size()),
            Setup.BeamMaxLength * ExtendAlpha), MinVisualBeamLength);
        const FVector BeamDirection = BeamDelta.GetSafeNormal(UE_SMALL_NUMBER, Geometry.BeamDirection);
        if (Setup.bBeamVFXReadsLengthEveryFrame)
        {
            PlaceParametricBeamEffect(BeamComponents[Index], Geometry.OrbLocation, BeamDirection, VisualLength, BeamFade);
        }
        else
        {
            PlaceBeamEffect(BeamComponents[Index], Geometry.OrbLocation, BeamDirection,
                VisualLength / FMath::Max(Setup.BeamMaxLength, MinVisualBeamLength), BeamFade);
        }
        // 빔 끝이 아직 벽까지 뻗지 않았으면 물보라 · 자국도 아직 만들지 않는다 (표시 접점과 연출 시점 일치).
        const bool bBeamReachedSurface = VisualLength + 1.0f >= BeamDelta.Size();
        if (Phase != EASPoisonOrbRigPhase::Firing || !bBeamReachedSurface)
        {
            ClearWallContact(Index);
            continue;
        }

        UpdateWallContact(Index, TraceResult, ServerNow);

        for (const FASPoisonBeamPierce& Pierce : TraceResult.Pierces)
        {
            PaintWallStroke(EWallStrokeKind::Hole, Pierce.EntrySurface, Pierce.EntryPoint, Pierce.EntryNormal,
                1.0f, ServerNow);
            PaintWallStroke(EWallStrokeKind::Hole, Pierce.ExitSurface, Pierce.ExitPoint, Pierce.ExitNormal,
                1.0f, ServerNow);
            if (Pierce.ExitSurface.IsValid() && !HoleFxCells.Contains(Pierce.Cell))
            {
                RenderPierceBurst(Pierce);
                UASMonsterAudioDirector::PlayActorCue(this, ASBossSpiderAudioTags::PoisonOrb_Pierce, Pierce.ExitPoint);
                HoleFxCells.Add(Pierce.Cell);
            }
        }
    }

    bOrbVisualsStarted = true;
    bBeamVisualsStarted |= bShowBeams;
}

void AASBossSpiderPoisonOrbRig::StopLocalEffects()
{
    for (int32 Index = 0; Index < OrbComponents.Num(); ++Index)
    {
        StopEffect(OrbComponents[Index]);
        StopEffect(BeamComponents[Index]);
        if (UNiagaraComponent* WallBurn = WallBurnComponents[Index]; WallBurn && WallBurn->IsActive())
        {
            WallBurn->SetVariableFloat(WallLightEnabledParameter, 0.0f);
            WallBurn->DeactivateImmediate();
        }
    }
}

void AASBossSpiderPoisonOrbRig::PaintWallStroke(const EWallStrokeKind Kind, const FASPoisonBeamSurface& Surface,
    const FVector& Point, const FVector& WallNormal, const float Progress, const float ServerNow,
    const FVector* PreviousContact)
{
    UMaterialInterface* Material = Kind == EWallStrokeKind::Scorch ? Setup.ScorchDecalMaterial : Setup.HoleDecalMaterial;
    const FVector Normal = WallNormal.GetSafeNormal();
    if (!Material || Setup.MaxScorchDecals <= 0 || !Surface.IsValid() || Normal.IsNearlyZero())
    {
        return;
    }

    // 1) 같은 벽면 · 같은 높이의 줄을 찾아 늘린다. 어느 레이저가 그렸는지는 상관없다.
    bool bHasAdjacent = false;
    FWallStroke Adjacent;
    float SharedTileOffset = -1.0f;
    for (FWallStroke& Stroke : WallStrokes)
    {
        if (!Stroke.Component.IsValid() || !IsSameWallLine(Stroke, Kind, Surface, Point, Normal))
        {
            continue;
        }

        SharedTileOffset = Stroke.TileOffset;
        const float T = FVector::DotProduct(Point - Stroke.Origin, Stroke.Axis);
        if (T >= Stroke.TMin && T <= Stroke.TMax)
        {
            Stroke.LastTouchServerTime = ServerNow;
            // 이미 덮인 자리. 부식 진행도만 올린다 (줄은 줄어들지 않는다).
            if (Progress > Stroke.Progress)
            {
                Stroke.Progress = Progress;
                ApplyWallStroke(Stroke);
            }
            return;
        }

        const float Gap = T < Stroke.TMin ? Stroke.TMin - T : T - Stroke.TMax;
        if (Gap > Setup.ScorchMaxGap)
        {
            continue;
        }

        if (Kind == EWallStrokeKind::Scorch)
        {
            // Extend only from the preceding confirmed hit. Nearby disconnected hits start their own mark.
            if (!PreviousContact)
            {
                continue;
            }
            const float PreviousT = FVector::DotProduct(*PreviousContact - Stroke.Origin, Stroke.Axis);
            if (PreviousT < Stroke.TMin || PreviousT > Stroke.TMax)
            {
                continue;
            }
        }

        const float NewMin = FMath::Min(Stroke.TMin, T);
        const float NewMax = FMath::Max(Stroke.TMax, T);
        if (NewMax - NewMin <= Setup.ScorchMaxStrokeLength)
        {
            Stroke.TMin = NewMin;
            Stroke.TMax = NewMax;
            Stroke.Progress = FMath::Max(Stroke.Progress, Progress);
            Stroke.LastTouchServerTime = ServerNow;
            ApplyWallStroke(Stroke);
            return;
        }

        // 최대 길이에 닿은 줄. 바로 옆에 이어 붙일 새 줄의 기준으로 쓴다.
        if (!bHasAdjacent)
        {
            bHasAdjacent = true;
            Adjacent = Stroke;
        }
    }

    // Keep visible marks until their fade, even when all projector slots are occupied.
    if (WallStrokes.Num() >= Setup.MaxScorchDecals)
    {
        WallStrokes.RemoveAll([](const FWallStroke& Stroke) { return !Stroke.Component.IsValid(); });
        if (WallStrokes.Num() >= Setup.MaxScorchDecals)
        {
            return;
        }
    }

    FWallStroke NewStroke;
    NewStroke.Kind = Kind;
    NewStroke.Surface = Surface;
    NewStroke.Progress = Progress;
    NewStroke.LastTouchServerTime = ServerNow;
    NewStroke.TileOffset = SharedTileOffset >= 0.0f ? SharedTileOffset : FMath::FRand();
    if (bHasAdjacent)
    {
        // 꽉 찬 줄의 끝에서 이어 시작한다. 양쪽 끝 페이드 구간이 겹쳐 이음매 없이 이어진다.
        NewStroke.TileOffset = Adjacent.TileOffset;
        NewStroke.Origin = Adjacent.Origin;
        NewStroke.Normal = Adjacent.Normal;
        NewStroke.Axis = Adjacent.Axis;
        const float T = FVector::DotProduct(Point - Adjacent.Origin, Adjacent.Axis);
        NewStroke.TMin = T > Adjacent.TMax ? Adjacent.TMax : T;
        NewStroke.TMax = T > Adjacent.TMax ? T : Adjacent.TMin;
    }
    else
    {
        NewStroke.Origin = Point;
        NewStroke.Normal = Normal;
        NewStroke.Axis = MakeWallStrokeAxis(Normal);
    }

    const bool bScorch = Kind == EWallStrokeKind::Scorch;
    UDecalComponent* Decal = SpawnDecal(Material,
        (bScorch ? Setup.ScorchEndFade : Setup.HoleEndFade) * 0.5f,
        bScorch ? Setup.ScorchDecalHalfHeight : Setup.HoleDecalHalfSize,
        Point, MakeWallDecalRotation(NewStroke.Normal, NewStroke.Axis), Progress);
    if (!Decal)
    {
        return;
    }
    Decal->SetSortOrder(bScorch ? ScorchDecalSortOrder : HoleDecalSortOrder);
    NewStroke.Component = Decal;
    WallStrokes.Add(NewStroke);
    ApplyWallStroke(NewStroke);
}

void AASBossSpiderPoisonOrbRig::UpdateWallContact(const int32 BeamIndex, const FASPoisonBeamTraceResult& Trace,
    const float ServerNow)
{
    if (!Trace.ImpactSurface.IsValid())
    {
        ClearWallContact(BeamIndex);
        return;
    }

    // The audio profile rate-limits this cue while the beam remains in contact.
    UASMonsterAudioDirector::PlayActorCue(this, ASBossSpiderAudioTags::PoisonOrb_WallBurn, Trace.ImpactPoint);

    FBeamImpactMemory& Last = LastScorchImpacts[BeamIndex];
    const FVector Normal = Trace.ImpactNormal.GetSafeNormal();
    const bool bSameSurface = Last.bValid && Last.Surface == Trace.ImpactSurface
        && FVector::DotProduct(Last.Normal, Normal) >= Setup.ScorchNormalDot
        && FMath::Abs(FVector::DotProduct(Trace.ImpactPoint - Last.Point, Normal)) <= Setup.ScorchPlaneTolerance;
    if (!bSameSurface && Setup.WallImpactVFX)
    {
        UNiagaraFunctionLibrary::SpawnSystemAtLocation(GetWorld(), Setup.WallImpactVFX, Trace.ImpactPoint,
            Normal.Rotation());
    }

    if (UNiagaraComponent* WallBurn = WallBurnComponents[BeamIndex])
    {
        WallBurn->SetWorldLocationAndRotation(Trace.ImpactPoint, Normal.Rotation());
        if (!Last.bValid || !WallBurn->IsActive())
        {
            WallBurn->SetVariableFloat(WallLightEnabledParameter, 1.0f);
            WallBurn->Activate(true);
        }
    }

    const bool bContinuous = bSameSurface
        && FVector::DistSquared(Last.Point, Trace.ImpactPoint) <= FMath::Square(Setup.ScorchMaxGap);
    float Progress = 1.0f / FMath::Max(1, Setup.PiercePassCount);
    if (BeamCorrosionProgress.IsValidIndex(BeamIndex))
    {
        const FASPoisonOrbContactProgress& ServerProgress = BeamCorrosionProgress[BeamIndex];
        if (ServerProgress.Cell == Trace.ImpactCell)
        {
            Progress = FMath::Max(Progress, ServerProgress.Alpha / MaxCorrosionByte);
        }
    }

    PaintWallStroke(EWallStrokeKind::Scorch, Trace.ImpactSurface, Trace.ImpactPoint, Normal,
        Progress, ServerNow, bContinuous ? &Last.Point : nullptr);
    Last.Surface = Trace.ImpactSurface;
    Last.Point = Trace.ImpactPoint;
    Last.Normal = Normal;
    Last.bValid = true;
}

void AASBossSpiderPoisonOrbRig::ClearWallContact(const int32 BeamIndex)
{
    FBeamImpactMemory& Last = LastScorchImpacts[BeamIndex];
    if (!Last.bValid)
    {
        return;
    }
    if (UNiagaraComponent* WallBurn = WallBurnComponents[BeamIndex])
    {
        // Stop emitting at once and let already emitted droplets finish.
        WallBurn->SetVariableFloat(WallLightEnabledParameter, 0.0f);
        WallBurn->Deactivate();
    }
    Last = {};
}

bool AASBossSpiderPoisonOrbRig::IsSameWallLine(const FWallStroke& Stroke, const EWallStrokeKind Kind,
    const FASPoisonBeamSurface& Surface, const FVector& Point, const FVector& WallNormal) const
{
    if (Stroke.Kind != Kind || Stroke.Surface != Surface
        || FVector::DotProduct(Stroke.Normal, WallNormal) < Setup.ScorchNormalDot)
    {
        return false;
    }

    const FVector Offset = Point - Stroke.Origin;
    if (FMath::Abs(FVector::DotProduct(Offset, Stroke.Normal)) > Setup.ScorchPlaneTolerance)
    {
        return false;
    }

    // 같은 높이 띠인지: 벽면 위 세로 방향 거리가 줄 반높이의 절반 안이어야 한다.
    const float HalfHeight = Kind == EWallStrokeKind::Scorch ? Setup.ScorchDecalHalfHeight : Setup.HoleDecalHalfSize;
    const FVector WallVertical = FVector::CrossProduct(Stroke.Normal, Stroke.Axis);
    return FMath::Abs(FVector::DotProduct(Offset, WallVertical)) <= HalfHeight * 0.5f;
}

void AASBossSpiderPoisonOrbRig::ApplyWallStroke(const FWallStroke& Stroke) const
{
    UDecalComponent* Decal = Stroke.Component.Get();
    if (!Decal)
    {
        return;
    }

    const bool bScorch = Stroke.Kind == EWallStrokeKind::Scorch;
    const float EndFade = bScorch ? Setup.ScorchEndFade : Setup.HoleEndFade;
    const float HalfHeight = bScorch ? Setup.ScorchDecalHalfHeight : Setup.HoleDecalHalfSize;
    const float TileLength = bScorch ? Setup.ScorchTileLength : Setup.HoleTileLength;
    const float HalfLength = FMath::Max((Stroke.TMax - Stroke.TMin) * 0.5f + EndFade * 0.5f, 1.0f);

    const float CenterOffset = bScorch ? ScorchDecalCenterOffset : HoleDecalCenterOffset;
    Decal->SetWorldLocation(Stroke.Origin + Stroke.Axis * ((Stroke.TMin + Stroke.TMax) * 0.5f)
        + Decal->GetRightVector() * CenterOffset);
    // 데칼 로컬 Z = 줄 방향 (텍스처 U), 로컬 Y = 세로 (텍스처 V).
    Decal->DecalSize = FVector(Setup.DecalDepth, HalfHeight, HalfLength);
    Decal->MarkRenderStateDirty();

    if (UMaterialInstanceDynamic* Material = Cast<UMaterialInstanceDynamic>(Decal->GetDecalMaterial()))
    {
        Material->SetScalarParameterValue(DecalProgressParameter, Stroke.Progress);
        Material->SetScalarParameterValue(DecalStrokeLengthParameter, HalfLength * 2.0f);
        Material->SetScalarParameterValue(DecalTileLengthParameter, TileLength);
        Material->SetScalarParameterValue(DecalTileOffsetParameter, Stroke.TileOffset);
        // An initial contact has no traveled length. Keep its center visible at first-pass progress.
        Material->SetScalarParameterValue(DecalEndFadeParameter, FMath::Min(EndFade, HalfLength));
        // 무늬를 월드 좌표(벽 방향 거리)에 고정한다 → 줄이 늘어나도 무늬가 미끄러지지 않고, 이어진 줄끼리 이음매가 없다.
        Material->SetVectorParameterValue(DecalStrokeAxisParameter, FLinearColor(Stroke.Axis));
    }
}

FVector AASBossSpiderPoisonOrbRig::MakeWallStrokeAxis(const FVector& WallNormal)
{
    // 벽 법선만으로 정해지는 수평 방향 (= 데칼 로컬 Z). 같은 벽면의 줄은 항상 같은 축을 쓴다.
    return FRotationMatrix(MakeWallDecalRotation(WallNormal, FVector::ZeroVector)).GetUnitAxis(EAxis::Z);
}

FRotator AASBossSpiderPoisonOrbRig::MakeWallDecalRotation(const FVector& WallNormal, const FVector& AlongWall)
{
    // 데칼 머티리얼 UV: U = 로컬 Z, V = 로컬 Y (Decal01 PIE 실측).
    // X = 벽 안쪽, Z = 벽을 따라 (줄 방향), Y = 아래쪽이 되도록 Z 부호를 고른다 → 흘러내림이 항상 같은 쪽.
    const FVector X = -WallNormal.GetSafeNormal();
    FVector Z = AlongWall - X * FVector::DotProduct(AlongWall, X);
    if (!Z.Normalize())
    {
        Z = FVector::CrossProduct(FVector::UpVector, X);
        if (!Z.Normalize())
        {
            Z = FVector::CrossProduct(FVector::ForwardVector, X).GetSafeNormal();
        }
    }
    if (FVector::CrossProduct(Z, X).Z > 0.0f)
    {
        Z = -Z;
    }
    return FRotationMatrix::MakeFromXZ(X, Z).Rotator();
}

void AASBossSpiderPoisonOrbRig::RenderPierceBurst(const FASPoisonBeamPierce& Pierce)
{
    // 구멍 자국은 PaintWallStroke(Hole)이 줄로 그린다. 여기서는 새로 뚫린 칸마다 터지는 이펙트만 낸다.
    if (Setup.PierceBurstVFX)
    {
        UNiagaraFunctionLibrary::SpawnSystemAtLocation(GetWorld(), Setup.PierceBurstVFX, Pierce.ExitPoint,
            Pierce.ExitNormal.Rotation());
    }
}

UDecalComponent* AASBossSpiderPoisonOrbRig::SpawnDecal(UMaterialInterface* Material, const float HalfWidth,
    const float HalfHeight,
    const FVector& Location, const FRotator& Rotation, const float Progress)
{
    if (!Material)
    {
        return nullptr;
    }

    UDecalComponent* Decal = UGameplayStatics::SpawnDecalAtLocation(this, Material,
        // MakeWallDecalRotation 기준: 로컬 Y가 세로, 로컬 Z가 가로다.
        FVector(Setup.DecalDepth, HalfHeight, HalfWidth), Location, Rotation);
    if (Decal)
    {
        // 기본 FadeScreenSize(0.01)면 가는 줄이 쿼터뷰 거리에서 화면 크기 기준으로 사라진다.
        Decal->SetFadeScreenSize(0.0f);
        if (UMaterialInstanceDynamic* DynamicMaterial = Decal->CreateDynamicMaterialInstance())
        {
            DynamicMaterial->SetScalarParameterValue(DecalProgressParameter, Progress);
        }
    }
    return Decal;
}

void AASBossSpiderPoisonOrbRig::StartDecalFades()
{
    if (bDecalFadesStarted)
    {
        return;
    }

    bDecalFadesStarted = true;
    if (WallStrokes.IsEmpty())
    {
        return;
    }

    float Oldest = TNumericLimits<float>::Max();
    float Newest = -TNumericLimits<float>::Max();
    for (const FWallStroke& Stroke : WallStrokes)
    {
        if (Stroke.Component.IsValid())
        {
            Oldest = FMath::Min(Oldest, Stroke.LastTouchServerTime);
            Newest = FMath::Max(Newest, Stroke.LastTouchServerTime);
        }
    }

    const float Now = GetSynchronizedWorldTime();
    const float EndTime = Phase == EASPoisonOrbRigPhase::Ending ? PhaseStartServerTime : Now;
    for (const FWallStroke& Stroke : WallStrokes)
    {
        if (UDecalComponent* Decal = Stroke.Component.Get())
        {
            const float AgeOrder = Newest > Oldest
                ? TimeProgress(Stroke.LastTouchServerTime - Oldest, Newest - Oldest) : 0.0f;
            const float Delay = EndTime - Now + Setup.DecalLingerTime + AgeOrder * Setup.DecalFadeStaggerTime;
            Decal->SetFadeOut(Delay, Setup.DecalFadeTime, false);
            const float RemainingLife = Decal->GetFadeStartDelay() + Decal->GetFadeDuration() + DecalCleanupGrace;
            if (RemainingLife > 0.0f)
            {
                Decal->SetLifeSpan(RemainingLife);
            }
            else
            {
                Decal->DestroyComponent();
            }
        }
    }
}

float AASBossSpiderPoisonOrbRig::GetSynchronizedWorldTime() const
{
    if (const UWorld* World = GetWorld())
    {
        if (const AGameStateBase* GameState = World->GetGameState())
        {
            return GameState->GetServerWorldTimeSeconds();
        }
        return World->GetTimeSeconds();
    }
    return 0.0f;
}

void AASBossSpiderPoisonOrbRig::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
    StopLocalEffects();
    StartDecalFades();
    Super::EndPlay(EndPlayReason);
}
