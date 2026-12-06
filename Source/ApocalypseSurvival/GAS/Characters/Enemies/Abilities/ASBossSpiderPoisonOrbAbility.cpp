#include "GAS/Characters/Enemies/Abilities/ASBossSpiderPoisonOrbAbility.h"

#include "AIController.h"
#include "AbilitySystemComponent.h"
#include "Animation/AnimMontage.h"
#include "Characters/Enemy/ASMonsterAttackIndicatorActor.h"
#include "Characters/Enemy/ASMonsterCharacter.h"
#include "Characters/Enemy/ASMonsterSlowFieldActor.h"
#include "Characters/Enemy/BossSpider/ASBossSpiderPoisonBeamTrace.h"
#include "Characters/Enemy/BossSpider/ASBossSpiderPoisonOrbRig.h"
#include "Characters/Enemy/Components/ASMonsterTargetingComponent.h"
#include "Characters/Enemy/Data/ASMonsterDefinition.h"
#include "Components/CapsuleComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Core/Combat/ASCombatTargetSubsystem.h"
#include "DrawDebugHelpers.h"
#include "Engine/World.h"
#include "GAS/Attributes/ASCombatAttributeSet.h"
#include "GAS/Characters/Enemies/Abilities/ASBossSpiderPresentationTags.h"
#include "GameFramework/GameStateBase.h"
#include "GameplayAbilitySpec.h"
#include "GameplayEffect.h"
#include "HAL/IConsoleManager.h"
#include "Materials/MaterialInterface.h"
#include "Skills/ASSkillTags.h"

DEFINE_LOG_CATEGORY_STATIC(LogASBossSpiderPoisonOrb, Log, All);

namespace
{
	/** 메시 로컬 Bounds가 원점에서 XY로 뻗는 최대 거리 × 컴포넌트 스케일. 보스 회전과 무관하다. */
	float ResolveMeshFootprintRadius(const ACharacter& Character)
	{
		const USkeletalMeshComponent* Mesh = Character.GetMesh();
		if (!Mesh)
		{
			return 0.0f;
		}
		const FBoxSphereBounds LocalBounds = Mesh->CalcBounds(FTransform::Identity);
		const FVector Scale = Mesh->GetComponentScale().GetAbs();
		return FMath::Max((FMath::Abs(LocalBounds.Origin.X) + LocalBounds.BoxExtent.X) * Scale.X,
			(FMath::Abs(LocalBounds.Origin.Y) + LocalBounds.BoxExtent.Y) * Scale.Y);
	}

	TAutoConsoleVariable<int32> CVarPoisonOrbDebug(TEXT("as.BossSpider.PoisonOrb.Debug"), 0,
		TEXT("Draw server-side PoisonOrb puddle damage boundary, beams and corrosion, and log phases and hits when set to 1."));

	double GetServerTime(const UWorld& World)
	{
		const AGameStateBase* GameState = World.GetGameState();
		return GameState ? GameState->GetServerWorldTimeSeconds() : World.GetTimeSeconds();
	}

	float GetPoisonOrbCapsuleRadius(const AActor& Actor)
	{
		const ACharacter* Character = Cast<ACharacter>(&Actor);
		const UCapsuleComponent* Capsule = Character ? Character->GetCapsuleComponent() : nullptr;
		return Capsule ? Capsule->GetScaledCapsuleRadius() : 0.0f;
	}

	const FName PuddleContourBoundsParameter(TEXT("PuddleContourBounds"));
	const FName PuddleContourWaveParameters[] = {
		TEXT("PuddleContourWave1"), TEXT("PuddleContourWave2"), TEXT("PuddleContourWave3")
	};
	constexpr int32 DebugPuddleSegments = 96;
}

void UASBossSpiderPoisonOrbAbility::ActivateAbility(const FGameplayAbilitySpecHandle Handle,
	const FGameplayAbilityActorInfo* ActorInfo, const FGameplayAbilityActivationInfo ActivationInfo,
	const FGameplayEventData* TriggerEventData)
{
	UGameplayAbility::ActivateAbility(Handle, ActorInfo, ActivationInfo, TriggerEventData);
	if (!HasSkillAuthority())
	{
		FinishComboStep(true);
		return;
	}

	AASMonsterCharacter* Monster = Cast<AASMonsterCharacter>(GetOwnerCharacter());
	const UASMonsterTargetingComponent* Targeting = Monster ? Monster->GetTargetingComponent() : nullptr;
	const AActor* Target = Targeting ? Targeting->GetTargetActor() : nullptr;
	UWorld* World = Monster ? Monster->GetWorld() : nullptr;
	const UCapsuleComponent* Capsule = Monster ? Monster->GetCapsuleComponent() : nullptr;
	const UCharacterMovementComponent* Movement = Monster ? Monster->GetCharacterMovement() : nullptr;
	FASBossSpiderPoisonOrbConfig Config;
	FASMonsterPatternEntry Pattern;
	if (!IsValid(Monster) || !IsValid(Target) || !World || !Capsule || !Movement
		|| !ResolvePoisonOrbConfig(*Monster, Config, Pattern) || !ValidateMontage(Config)
		|| Config.OrbCount < FASBossSpiderPoisonOrbConfig::MinOrbCount
		|| Config.OrbCount > FASBossSpiderPoisonOrbConfig::MaxOrbCount
		|| !IsTargetInActivationRange(*Monster, *Target, Pattern))
	{
		FinishComboStep(true);
		return;
	}
	if (!Config.PuddleFieldClass || Config.PuddleRadius < 1.0f || !Config.PuddleMaterial
		|| !ReadPuddleContour(*Config.PuddleMaterial))
	{
		UE_LOG(LogASBossSpiderPoisonOrb, Error, TEXT("[PoisonOrb] Missing or invalid puddle field contour configuration for %s"),
			*GetNameSafe(Config.PuddleMaterial.Get()));
		FinishComboStep(true);
		return;
	}

	const FVector InitialCenter = Monster->GetActorLocation();
	const FVector TargetLocation = Target->GetActorLocation();
	const double ActivationTime = GetServerTime(*World);
	if (!CommitAbility(Handle, ActorInfo, ActivationInfo))
	{
		FinishComboStep(true);
		return;
	}
	if (!IsActive())
	{
		return;
	}

	ActiveMonster = Monster;
	ActiveWorld = World;
	ActiveConfig = Config;
	Phase = EPhase::Windup;
	StartTime = ActivationTime;
	LastSimTime = StartTime;
	Center = InitialCenter;
	CapsuleRadius = Capsule->GetScaledCapsuleRadius();
	FeetZ = Center.Z - Capsule->GetScaledCapsuleHalfHeight();
	BeamZ = FeetZ + Config.BeamHeight;
	// 구슬이 보스 몸 · 다리에 가리지 않도록 메시 발자국(로컬 Bounds XY 반경) 바깥에 궤도를 둔다.
	OrbitRadius = FMath::Max(CapsuleRadius, ResolveMeshFootprintRadius(*Monster)) + Config.OrbitClearance;
	WalkableFloorZ = Movement->GetWalkableFloorZ();
	AngleDegrees = FASBossSpiderPoisonBeamTrace::InitialAngleDegrees(Center, TargetLocation, Config.OrbCount);
	SpinSign = Config.bRandomizeSpinDirection && FMath::FRand() >= 0.5f ? -1.0f : 1.0f;
	AngularVelocity = SpinSign * Config.WindupYawRate;

	StopAIMovement(*Monster);
	if (!IsActive())
	{
		return;
	}
	Monster->RotateTowardFacing((TargetLocation - Center).GetSafeNormal2D());
	if (!SpawnPuddleField(*Monster) || !SpawnRig(*Monster) || !SpawnIndicators(*Monster))
	{
		FinishComboStep(true);
		return;
	}
	LogPhase(TEXT("Windup"), StartTime);
	AddPresentationCue(ASBossSpiderPresentationTags::PoisonOrb_Windup, MakeCueParameters(Config.WindupTime));
	if (!IsActive())
	{
		return;
	}
	PlayPresentationAudio(ASBossSpiderAudioTags::PoisonOrb_WindupVoice);
	PlayPresentationMontage(Config.WindupSection);
	SetAbilityTimer(SimulationTimer, Config.SimulationInterval, &ThisClass::SimTick, true);
	SetAbilityTimer(PhaseTimer, Config.WindupTime, &ThisClass::BeginIgnite);
}

bool UASBossSpiderPoisonOrbAbility::ResolvePoisonOrbConfig(const AASMonsterCharacter& Monster,
	FASBossSpiderPoisonOrbConfig& OutConfig, FASMonsterPatternEntry& OutPattern) const
{
	const UASMonsterDefinition* Definition = Monster.GetMonsterDefinition();
	const FGameplayAbilitySpec* CurrentSpec = GetCurrentAbilitySpec();
	if (!Definition || !Definition->PatternSet || !CurrentSpec)
	{
		return false;
	}

	for (const FGameplayTag& PatternId : CurrentSpec->GetDynamicSpecSourceTags())
	{
		FASMonsterPatternEntry Pattern;
		if (Definition->PatternSet->ResolvePatternConfig(PatternId, Pattern))
		{
			if (const FASBossSpiderPoisonOrbConfig* Config = Pattern.RuntimeConfig.GetPtr<FASBossSpiderPoisonOrbConfig>())
			{
				OutConfig = *Config;
				OutPattern = MoveTemp(Pattern);
				return true;
			}
		}
	}
	return false;
}

bool UASBossSpiderPoisonOrbAbility::ValidateMontage(const FASBossSpiderPoisonOrbConfig& Config) const
{
	for (const FName Section : { Config.WindupSection, Config.ActionSection, Config.FireLoopSection, Config.RecoverySection })
	{
		if (!AnimMontage || AnimMontage->GetSectionIndex(Section) == INDEX_NONE)
		{
			UE_LOG(LogASBossSpiderPoisonOrb, Error, TEXT("[PoisonOrb] Montage %s is missing section %s"),
				*GetNameSafe(AnimMontage.Get()), *Section.ToString());
			return false;
		}
	}

	const float ActionLength = AnimMontage->GetSectionLength(AnimMontage->GetSectionIndex(Config.ActionSection));
	if (Config.ActionToLoopTime >= ActionLength)
	{
		UE_LOG(LogASBossSpiderPoisonOrb, Error,
			TEXT("[PoisonOrb] ActionToLoopTime %.3f must be shorter than %s section %.3f"),
			Config.ActionToLoopTime, *Config.ActionSection.ToString(), ActionLength);
		return false;
	}
	return true;
}

bool UASBossSpiderPoisonOrbAbility::IsTargetInActivationRange(const AASMonsterCharacter& Monster,
	const AActor& Target, const FASMonsterPatternEntry& Pattern) const
{
	const float SurfaceDistance = FVector::Dist2D(Monster.GetActorLocation(), Target.GetActorLocation())
		- GetPoisonOrbCapsuleRadius(Monster) - GetPoisonOrbCapsuleRadius(Target);
	const float MinRange = FMath::Max(0.0f, Pattern.MinRange);
	float MaxRange = FMath::Max(MinRange, Pattern.MaxRange);
	if (Pattern.MaxGuaranteedTargetSurfaceDistance > 0.0f)
	{
		MaxRange = FMath::Min(MaxRange, Pattern.MaxGuaranteedTargetSurfaceDistance);
	}
	return SurfaceDistance >= MinRange && SurfaceDistance <= MaxRange;
}

void UASBossSpiderPoisonOrbAbility::StopAIMovement(AASMonsterCharacter& Monster)
{
	if (AAIController* Controller = Cast<AAIController>(Monster.GetController()))
	{
		Controller->StopMovement();
	}
	if (UCharacterMovementComponent* Movement = Monster.GetCharacterMovement(); IsActive() && Movement)
	{
		PreviousMovementMode = Movement->MovementMode;
		PreviousCustomMovementMode = Movement->CustomMovementMode;
		bMovementModeChanged = true;
		Movement->StopMovementImmediately();
		Movement->DisableMovement();
	}
}

void UASBossSpiderPoisonOrbAbility::RestoreMovementAndFacing(AASMonsterCharacter& Monster)
{
	if (UCharacterMovementComponent* Movement = Monster.GetCharacterMovement(); Movement && bMovementModeChanged)
	{
		bMovementModeChanged = false;
		Movement->SetMovementMode(PreviousMovementMode, PreviousCustomMovementMode);
	}
	if (AAIController* Controller = Cast<AAIController>(Monster.GetController()))
	{
		const UASMonsterTargetingComponent* Targeting = Monster.GetTargetingComponent();
		if (AActor* Target = Targeting ? Targeting->GetTargetActor() : nullptr)
		{
			Controller->SetFocus(Target);
		}
		else
		{
			Controller->ClearFocus(EAIFocusPriority::Gameplay);
		}
	}
}

bool UASBossSpiderPoisonOrbAbility::SpawnPuddleField(AASMonsterCharacter& Monster)
{
	FGameplayEffectSpecHandle SlowSpec;
	if (ActiveConfig.PuddleSlowEffectClass)
	{
		SlowSpec = MakeOutgoingGameplayEffectSpec(ActiveConfig.PuddleSlowEffectClass, GetAbilityLevel());
	}
	FASSlowFieldProjectedPresentation Presentation;
	Presentation.Material = ActiveConfig.PuddleMaterial;
	Presentation.SpreadDuration = ActiveConfig.PuddleSpreadDuration;
	Presentation.FadeDuration = ActiveConfig.PuddleFadeDuration;
	const float Duration = ActiveConfig.WindupTime + ActiveConfig.IgniteDelay + ActiveConfig.FireDuration
		+ FMath::Max(ActiveConfig.BeamFadeOutTime, ActiveConfig.OrbDespawnTime) + Presentation.FadeDuration;
	const FTransform SpawnTransform(FRotator::ZeroRotator, FVector(Center.X, Center.Y, FeetZ));
	AASMonsterSlowFieldActor* Field = Monster.GetWorld()->SpawnActorDeferred<AASMonsterSlowFieldActor>(
		ActiveConfig.PuddleFieldClass, SpawnTransform, &Monster, &Monster, ESpawnActorCollisionHandlingMethod::AlwaysSpawn);
	if (!Field)
	{
		return false;
	}

	PuddleField = Field;
	Field->InitializeField(SlowSpec, &Monster, ActiveConfig.PuddleRadius, Duration, Presentation);
	Field->FinishSpawning(SpawnTransform);
	if (CVarPoisonOrbDebug.GetValueOnGameThread() == 1)
	{
		UE_LOG(LogASBossSpiderPoisonOrb, Log, TEXT("[PoisonOrb] Puddle radius=%.1f cm orbit=%.1f cm center=%s"),
			ActiveConfig.PuddleRadius, OrbitRadius, *SpawnTransform.GetLocation().ToCompactString());
	}
	return IsActive() && PuddleField.IsValid();
}

bool UASBossSpiderPoisonOrbAbility::ReadPuddleContour(const UMaterialInterface& Material)
{
	if (!Material.GetVectorParameterValue(FHashedMaterialParameterInfo(PuddleContourBoundsParameter), PuddleContourBounds)
		|| PuddleContourBounds.G < 0.0f || PuddleContourBounds.B <= 0.0f
		|| PuddleContourBounds.G > PuddleContourBounds.B)
	{
		return false;
	}
	for (int32 Wave = 0; Wave < UE_ARRAY_COUNT(PuddleContourWaveParameters); ++Wave)
	{
		if (!Material.GetVectorParameterValue(FHashedMaterialParameterInfo(PuddleContourWaveParameters[Wave]),
			PuddleContourWaves[Wave]))
		{
			return false;
		}
	}
	return true;
}

double UASBossSpiderPoisonOrbAbility::GetPuddleRadiusAtAngle(const double Angle) const
{
	// The projected material maps U and V to world X and Y and uses the same waves and bounds.
	double Edge = PuddleContourBounds.R;
	for (const FLinearColor& Wave : PuddleContourWaves)
	{
		Edge += Wave.G * FMath::Sin(Wave.R * Angle + Wave.B);
	}
	Edge = FMath::Clamp(Edge, static_cast<double>(PuddleContourBounds.G), static_cast<double>(PuddleContourBounds.B));
	return ActiveConfig.PuddleRadius * Edge / PuddleContourBounds.B;
}

void UASBossSpiderPoisonOrbAbility::DrawPuddleBoundary(UWorld& World) const
{
	const FVector Origin(Center.X, Center.Y, FeetZ);
	const auto BoundaryPoint = [this, &Origin](const double Angle)
	{
		return Origin + FVector(FMath::Cos(Angle), FMath::Sin(Angle), 0.0) * GetPuddleRadiusAtAngle(Angle);
	};
	FVector PreviousPoint = BoundaryPoint(0.0);
	for (int32 Segment = 1; Segment <= DebugPuddleSegments; ++Segment)
	{
		const FVector Point = BoundaryPoint(UE_DOUBLE_TWO_PI * Segment / DebugPuddleSegments);
		DrawDebugLine(&World, PreviousPoint, Point, FColor::Cyan, false, ActiveConfig.SimulationInterval);
		PreviousPoint = Point;
	}
}

bool UASBossSpiderPoisonOrbAbility::SpawnRig(AASMonsterCharacter& Monster)
{
	const TSubclassOf<AASBossSpiderPoisonOrbRig> RigClass = ActiveConfig.RigClass
		? ActiveConfig.RigClass : TSubclassOf<AASBossSpiderPoisonOrbRig>(AASBossSpiderPoisonOrbRig::StaticClass());
	const FTransform SpawnTransform(Center);
	AASBossSpiderPoisonOrbRig* NewRig = Monster.GetWorld()->SpawnActorDeferred<AASBossSpiderPoisonOrbRig>(
		RigClass, SpawnTransform, &Monster, nullptr, ESpawnActorCollisionHandlingMethod::AlwaysSpawn);
	if (!NewRig)
	{
		return false;
	}

	FASPoisonOrbRigSetup Setup;
	Setup.OrbCount = ActiveConfig.OrbCount;
	Setup.Center = Center;
	Setup.CapsuleRadius = CapsuleRadius;
	Setup.OrbitRadius = OrbitRadius;
	Setup.BeamZ = BeamZ;
	Setup.BeamWidth = ActiveConfig.BeamWidth;
	Setup.BeamMaxLength = ActiveConfig.BeamMaxLength;
	Setup.PinwheelAngle = ActiveConfig.PinwheelAngleDegrees;
	Setup.CellSize = ActiveConfig.CorrosionCellSize;
	Setup.ExitProbeLength = ActiveConfig.ExitProbeLength;
	Setup.WalkableFloorZ = WalkableFloorZ;
	Setup.MaxPierces = ActiveConfig.MaxPiercesPerBeam;
	Setup.PiercePassCount = ActiveConfig.PiercePassCount;
	Setup.BlockingObjectTypes = ActiveConfig.BlockingObjectTypes;
	Setup.OrbSpawnTime = ActiveConfig.OrbSpawnTime;
	Setup.OrbDespawnTime = ActiveConfig.OrbDespawnTime;
	Setup.BeamFadeOutTime = ActiveConfig.BeamFadeOutTime;
	Setup.OrbScale = ActiveConfig.OrbScale;
	Setup.FireDuration = ActiveConfig.FireDuration;
	Setup.ChargeDuration = ActiveConfig.WindupTime + ActiveConfig.IgniteDelay;
	Setup.OrbWindupHotTime = ActiveConfig.OrbWindupHotTime;
	Setup.FeetZ = FeetZ;
	Setup.OrbRiseDelay = ActiveConfig.OrbRiseDelay;
	Setup.OrbRiseTime = ActiveConfig.OrbRiseTime;
	Setup.OrbVFX = ActiveConfig.OrbVFX;
	Setup.BeamVFX = ActiveConfig.BeamVFX;
	Setup.bBeamVFXReadsLengthEveryFrame = ActiveConfig.bBeamVFXReadsLengthEveryFrame;
	Setup.BeamExtendTime = ActiveConfig.BeamExtendTime;
	Setup.WallBurnVFX = ActiveConfig.WallBurnVFX;
	Setup.WallImpactVFX = ActiveConfig.WallImpactVFX;
	Setup.PierceBurstVFX = ActiveConfig.PierceBurstVFX;
	Setup.ScorchDecalMaterial = ActiveConfig.ScorchDecalMaterial;
	Setup.HoleDecalMaterial = ActiveConfig.HoleDecalMaterial;
	Setup.ScorchDecalHalfHeight = ActiveConfig.ScorchDecalHalfHeight;
	Setup.ScorchTileLength = ActiveConfig.ScorchTileLength;
	Setup.ScorchEndFade = ActiveConfig.ScorchEndFade;
	Setup.ScorchMaxStrokeLength = ActiveConfig.ScorchMaxStrokeLength;
	Setup.ScorchMaxGap = ActiveConfig.ScorchMaxGap;
	Setup.ScorchPlaneTolerance = ActiveConfig.ScorchPlaneTolerance;
	Setup.ScorchNormalDot = FMath::Cos(FMath::DegreesToRadians(ActiveConfig.ScorchNormalTolerance));
	Setup.HoleDecalHalfSize = ActiveConfig.HoleDecalHalfSize;
	Setup.HoleTileLength = ActiveConfig.HoleTileLength;
	Setup.HoleEndFade = ActiveConfig.HoleEndFade;
	Setup.DecalDepth = ActiveConfig.DecalDepth;
	Setup.DecalLingerTime = ActiveConfig.DecalLingerTime;
	Setup.DecalFadeTime = ActiveConfig.DecalFadeTime;
	Setup.DecalFadeStaggerTime = ActiveConfig.DecalFadeStaggerTime;
	Setup.MaxScorchDecals = ActiveConfig.MaxScorchDecals;
	Setup.StartServerTime = StartTime;
	Rig = NewRig;
	NewRig->InitializeRig(Setup);
	NewRig->ServerSetAngle(AngleDegrees, AngularVelocity, StartTime);
	NewRig->FinishSpawning(SpawnTransform);
	return IsActive() && Rig.IsValid();
}

bool UASBossSpiderPoisonOrbAbility::SpawnIndicators(AASMonsterCharacter& Monster)
{
	if (!ActiveConfig.IndicatorClass)
	{
		return false;
	}
	const float Duration = ActiveConfig.WindupTime + ActiveConfig.IgniteDelay;
	for (int32 Index = 0; Index < ActiveConfig.OrbCount; ++Index)
	{
		const FTransform Transform = GetIndicatorTransform(Index);
		AASMonsterAttackIndicatorActor* Indicator = Monster.GetWorld()->SpawnActorDeferred<AASMonsterAttackIndicatorActor>(
			ActiveConfig.IndicatorClass, Transform, &Monster, nullptr, ESpawnActorCollisionHandlingMethod::AlwaysSpawn);
		if (!Indicator)
		{
			return false;
		}
		Indicators.Add(Indicator);
		Indicator->InitializeIndicator(EASMonsterAttackIndicatorShape::Rectangle, 0.0f,
			ActiveConfig.BeamMaxLength, ActiveConfig.BeamWidth, Duration);
		Indicator->FinishSpawning(Transform);
		if (!IsActive())
		{
			return false;
		}
	}
	return true;
}

FTransform UASBossSpiderPoisonOrbAbility::GetIndicatorTransform(const int32 OrbIndex) const
{
	const FASPoisonOrbBeamGeometry Geometry = FASBossSpiderPoisonBeamTrace::OrbGeometry(Center, BeamZ, CapsuleRadius,
		OrbitRadius, ActiveConfig.PinwheelAngleDegrees, ActiveConfig.OrbCount, AngleDegrees, OrbIndex);
	FVector Position = Geometry.OrbLocation + Geometry.BeamDirection * (ActiveConfig.BeamMaxLength * 0.5f);
	Position.Z = FeetZ;
	return FTransform(Geometry.BeamDirection.Rotation(), Position);
}

void UASBossSpiderPoisonOrbAbility::DestroyIndicators()
{
	const TArray<TWeakObjectPtr<AASMonsterAttackIndicatorActor>> SpawnedIndicators = MoveTemp(Indicators);
	for (const TWeakObjectPtr<AASMonsterAttackIndicatorActor>& Indicator : SpawnedIndicators)
	{
		if (AASMonsterAttackIndicatorActor* Actor = Indicator.Get())
		{
			Actor->Destroy();
		}
	}
}

FGameplayCueParameters UASBossSpiderPoisonOrbAbility::MakeCueParameters(const float Duration) const
{
	FGameplayCueParameters Parameters;
	Parameters.Location = FVector(Center.X, Center.Y, BeamZ);
	Parameters.RawMagnitude = Duration;
	Parameters.NormalizedMagnitude = static_cast<float>(ActiveConfig.OrbCount) / FASBossSpiderPoisonOrbConfig::MaxOrbCount;
	return Parameters;
}

void UASBossSpiderPoisonOrbAbility::SetAbilityTimer(FTimerHandle& Handle, const float Delay,
	const FPhaseCallback Callback, const bool bLoop)
{
	UWorld* World = ActiveWorld.Get();
	if (!IsActive() || !World)
	{
		return;
	}
	if (!bLoop && Delay <= 0.0f)
	{
		(this->*Callback)();
		return;
	}
	World->GetTimerManager().SetTimer(Handle, FTimerDelegate::CreateWeakLambda(this, [this, Callback]()
	{
		if (IsActive())
		{
			(this->*Callback)();
		}
	}), Delay, bLoop);
}

void UASBossSpiderPoisonOrbAbility::BeginIgnite()
{
	UWorld* World = ActiveWorld.Get();
	if (!World || !Rig.IsValid())
	{
		FinishComboStep(true);
		return;
	}
	Phase = EPhase::Ignite;
	LogPhase(TEXT("Ignite"), GetServerTime(*World));
	DestroyIndicators();
	RemovePresentationCue(ASBossSpiderPresentationTags::PoisonOrb_Windup);
	JumpPresentationMontageSection(ActiveConfig.ActionSection);
	SetAbilityTimer(PhaseTimer, ActiveConfig.IgniteDelay, &ThisClass::BeginFire);
	SetAbilityTimer(FireLoopTimer, ActiveConfig.ActionToLoopTime, &ThisClass::JumpToFireLoop);
}

void UASBossSpiderPoisonOrbAbility::BeginFire()
{
	UWorld* World = ActiveWorld.Get();
	AASBossSpiderPoisonOrbRig* ActiveRig = Rig.Get();
	if (!World || !ActiveRig)
	{
		FinishComboStep(true);
		return;
	}
	Phase = EPhase::Firing;
	FireStartTime = GetServerTime(*World);
	ActiveRig->ServerSetPhase(EASPoisonOrbRigPhase::Firing, FireStartTime);
	LogPhase(TEXT("Firing"), FireStartTime);
	PlayPresentationAudio(ASBossSpiderAudioTags::PoisonOrb_Ignite);
	AddPresentationCue(ASBossSpiderPresentationTags::PoisonOrb_Fire, MakeCueParameters(ActiveConfig.FireDuration));
	SetAbilityTimer(PhaseTimer, ActiveConfig.FireDuration, &ThisClass::BeginEnd);
}

void UASBossSpiderPoisonOrbAbility::JumpToFireLoop()
{
	if (Phase == EPhase::Ignite || Phase == EPhase::Firing)
	{
		JumpPresentationMontageSection(ActiveConfig.FireLoopSection);
	}
}

void UASBossSpiderPoisonOrbAbility::BeginEnd()
{
	UWorld* World = ActiveWorld.Get();
	AASBossSpiderPoisonOrbRig* ActiveRig = Rig.Get();
	if (!World || !ActiveRig)
	{
		FinishComboStep(true);
		return;
	}
	Phase = EPhase::Ending;
	EndStartTime = GetServerTime(*World);
	World->GetTimerManager().ClearTimer(FireLoopTimer);
	ActiveRig->ServerBeginEnd(false);
	if (AASMonsterSlowFieldActor* Field = PuddleField.Get())
	{
		Field->ScheduleProjectedFade(EndStartTime + FMath::Max(ActiveConfig.OrbDespawnTime, ActiveConfig.BeamFadeOutTime));
	}
	LogPhase(TEXT("Ending"), EndStartTime);
	RemovePresentationCue(ASBossSpiderPresentationTags::PoisonOrb_Fire);
	ExecutePresentationCue(ASBossSpiderPresentationTags::PoisonOrb_End, MakeCueParameters(ActiveConfig.BeamFadeOutTime));
	JumpPresentationMontageSection(ActiveConfig.RecoverySection);
	if (IsActive() && ActiveConfig.BeamFadeOutTime <= 0.0f)
	{
		SimTick();
	}
	SetAbilityTimer(PhaseTimer, FMath::Max(ActiveConfig.RecoveryTime, ActiveConfig.OrbDespawnTime), &ThisClass::FinishRecovery);
}

void UASBossSpiderPoisonOrbAbility::FinishRecovery()
{
	if (const UWorld* World = ActiveWorld.Get())
	{
		LogPhase(TEXT("Finished"), GetServerTime(*World));
	}
	FinishComboStep(false);
}

void UASBossSpiderPoisonOrbAbility::SimTick()
{
	UWorld* World = ActiveWorld.Get();
	AASMonsterCharacter* Monster = ActiveMonster.Get();
	AASBossSpiderPoisonOrbRig* ActiveRig = Rig.Get();
	if (!World || !Monster || !ActiveRig)
	{
		FinishComboStep(true);
		return;
	}

	const double Now = GetServerTime(*World);
	const double StopTime = EndStartTime + ActiveConfig.BeamFadeOutTime;
	const bool bStopSimulation = Phase == EPhase::Ending && Now >= StopTime;
	const double SimTime = bStopSimulation ? StopTime : Now;
	const float DeltaSeconds = static_cast<float>(FMath::Max(0.0, SimTime - LastSimTime));
	LastSimTime = SimTime;
	if (Phase == EPhase::Firing)
	{
		AngularVelocity = FASBossSpiderPoisonBeamTrace::FireAngularVelocityDegrees(Now - FireStartTime, SpinSign,
			ActiveConfig.WindupYawRate, ActiveConfig.FireYawRate, ActiveConfig.YawRampTime,
			ActiveConfig.ReverseAtFireTime, ActiveConfig.ReverseBlendTime);
	}
	AngleDegrees += AngularVelocity * DeltaSeconds;
	ActiveRig->ServerSetAngle(AngleDegrees, bStopSimulation ? 0.0f : AngularVelocity, SimTime);

	if (bStopSimulation)
	{
		World->GetTimerManager().ClearTimer(SimulationTimer);
	}
	else if (Phase == EPhase::Windup)
	{
		for (int32 Index = 0; Index < Indicators.Num(); ++Index)
		{
			if (AASMonsterAttackIndicatorActor* Indicator = Indicators[Index].Get())
			{
				const FTransform Transform = GetIndicatorTransform(Index);
				Indicator->SetActorLocationAndRotation(Transform.GetLocation(), Transform.GetRotation());
			}
		}
	}
	else if (Phase == EPhase::Firing)
	{
		SimulateFire(*Monster, *ActiveRig, DeltaSeconds, Now);
	}
}

void UASBossSpiderPoisonOrbAbility::SimulateFire(AASMonsterCharacter& Monster, AASBossSpiderPoisonOrbRig& ActiveRig,
	const float DeltaSeconds, const double Now)
{
	struct FOrbTrace
	{
		FASPoisonOrbBeamGeometry Geometry;
		FASPoisonBeamTraceResult Trace;
	};
	TArray<FOrbTrace, TInlineAllocator<FASBossSpiderPoisonOrbConfig::MaxOrbCount>> Orbs;
	Orbs.SetNum(ActiveConfig.OrbCount);
	UWorld* World = Monster.GetWorld();
	FASPoisonBeamTraceParams Params;
	Params.World = World;
	Params.IgnoreActor = &Monster;
	Params.MaxLength = FASBossSpiderPoisonBeamTrace::FiringRange(ActiveConfig.BeamMaxLength,
		Now - FireStartTime, ActiveConfig.BeamExtendTime);
	Params.Width = ActiveConfig.BeamWidth;
	Params.CellSize = ActiveConfig.CorrosionCellSize;
	Params.ExitProbeLength = ActiveConfig.ExitProbeLength;
	Params.WalkableFloorZ = WalkableFloorZ;
	Params.MaxPierces = ActiveConfig.MaxPiercesPerBeam;
	Params.PiercedCells = &PiercedCells;
	Params.ObjectTypes = FCollisionObjectQueryParams(ActiveConfig.BlockingObjectTypes);

	// Every beam traces against the set from the start of this simulation step.
	for (int32 Index = 0; Index < Orbs.Num(); ++Index)
	{
		FOrbTrace& Orb = Orbs[Index];
		Orb.Geometry = FASBossSpiderPoisonBeamTrace::OrbGeometry(Center, BeamZ, CapsuleRadius, OrbitRadius,
			ActiveConfig.PinwheelAngleDegrees, ActiveConfig.OrbCount, AngleDegrees, Index);
		Params.Start = Orb.Geometry.OrbLocation;
		Params.Direction = Orb.Geometry.BeamDirection;
		FASBossSpiderPoisonBeamTrace::TraceBeam(Params, Orb.Trace);
	}

	const UASCombatTargetSubsystem* CombatTargets = World->GetSubsystem<UASCombatTargetSubsystem>();
	const bool bDebug = CVarPoisonOrbDebug.GetValueOnGameThread() == 1;
	TMap<TWeakObjectPtr<AActor>, FASCombatImpactContext> Targets;
	for (int32 Index = 0; Index < Orbs.Num(); ++Index)
	{
		const FOrbTrace& Orb = Orbs[Index];
		const FASPoisonBeamTraceResult& Trace = Orb.Trace;
		float CorrosionAlpha = 0.0f;
		if (Trace.bBlocked)
		{
			const FIntPoint Cell = Trace.ImpactCell;
			FASPoisonCellCorrosion& Corrosion = CellCorrosion.FindOrAdd(Cell);
			const int32 PassCount = FMath::Max(1, ActiveConfig.PiercePassCount);
			if (FASBossSpiderPoisonBeamTrace::RegisterCorrosionTouch(Corrosion, Index, Now,
					ActiveConfig.PierceRearmTime, PassCount)
				&& !PiercedCells.Contains(Cell))
			{
				PiercedCells.Add(Cell);
				ActiveRig.ServerAddPiercedCell(Cell);
				UE_LOG(LogASBossSpiderPoisonOrb, Log, TEXT("[PoisonOrb] Pierce cell=(%d,%d) beam=%d t=%.3f"),
					Cell.X, Cell.Y, Index, Now - StartTime);
			}
			CorrosionAlpha = FMath::Clamp(static_cast<float>(Corrosion.Passes) / PassCount, 0.0f, 1.0f);
		}
		ActiveRig.ServerSetCorrosionProgress(Index, Trace.ImpactCell, CorrosionAlpha);

		const FASPoisonOrbBeamGeometry& Geometry = Orb.Geometry;
		if (CombatTargets)
		{
			CollectTargets(*CombatTargets, Monster, Geometry.OrbLocation, Geometry.BeamDirection,
				Trace.Length, Trace.bBlocked, Targets);
		}
		if (bDebug)
		{
			DrawDebugLine(World, Geometry.OrbLocation, Geometry.OrbLocation + Geometry.BeamDirection * Trace.Length,
				Trace.bBlocked ? FColor::Red : FColor::Green, false, ActiveConfig.SimulationInterval);
		}
	}

	if (CombatTargets)
	{
		CollectPuddleTargets(*CombatTargets, Monster, Targets);
	}

	if (bDebug)
	{
		DrawPuddleBoundary(*World);
		const float CellSize = ActiveConfig.CorrosionCellSize;
		const float HalfCellSize = CellSize * 0.5f;
		for (const TPair<FIntPoint, FASPoisonCellCorrosion>& Pair : CellCorrosion)
		{
			const FVector CellCenter(Pair.Key.X * CellSize + HalfCellSize, Pair.Key.Y * CellSize + HalfCellSize, BeamZ);
			if (PiercedCells.Contains(Pair.Key))
			{
				DrawDebugBox(World, CellCenter, FVector(HalfCellSize), FColor::Purple, false, ActiveConfig.SimulationInterval);
			}
			else
			{
				DrawDebugString(World, CellCenter, FString::Printf(TEXT("%d"), Pair.Value.Passes), nullptr,
					FColor::White, ActiveConfig.SimulationInterval);
			}
		}
	}

	ApplyDamage(Monster, Targets, Now);
}

void UASBossSpiderPoisonOrbAbility::CollectTargets(const UASCombatTargetSubsystem& CombatTargets,
	const AASMonsterCharacter& Monster, const FVector& Start, const FVector& Direction, const float Length,
	const bool bWallClipped, TMap<TWeakObjectPtr<AActor>, FASCombatImpactContext>& OutTargets) const
{
	if (Length <= 0.0f)
	{
		return;
	}
	FASCombatTargetQuery Query;
	Query.Shape = EASCombatTargetShape::Box;
	Query.SearchOrigin = Start + Direction * (Length * 0.5f);
	Query.Direction = Direction;
	Query.BoxHalfExtent = FVector(Length * 0.5f, ActiveConfig.BeamWidth * 0.5f, ActiveConfig.DamageBroadphaseHalfHeight);
	Query.Instigator = &Monster;
	Query.Domain = EASCombatTargetDomain::ActorOnly;
	Query.bCanHitPlayers = true;
	for (AActor* Target : CombatTargets.FindActorTargets(Query))
	{
		const double AlongSegment = FVector::DotProduct(Target->GetActorLocation() - Start, Direction);
		const TWeakObjectPtr<AActor> TargetKey(Target);
		if ((bWallClipped && AlongSegment > Length) || OutTargets.Contains(TargetKey))
		{
			continue;
		}
		FASCombatImpactContext& Impact = OutTargets.Add(TargetKey);
		Impact.Preset = ActiveConfig.ImpactPreset;
		Impact.HitLocation = Start + Direction * FMath::Clamp(AlongSegment, 0.0, static_cast<double>(Length));
		Impact.HitDirection = Direction;
	}
}

void UASBossSpiderPoisonOrbAbility::CollectPuddleTargets(const UASCombatTargetSubsystem& CombatTargets,
	const AASMonsterCharacter& Monster, TMap<TWeakObjectPtr<AActor>, FASCombatImpactContext>& OutTargets) const
{
	// 먼저 웅덩이 최대 범위를 조회하고 그 방향의 표시 경계로 XY 피해 범위를 검사한다.
	const float PuddleRadius = ActiveConfig.PuddleRadius;
	FASCombatTargetQuery Query;
	Query.Shape = EASCombatTargetShape::Box;
	Query.SearchOrigin = FVector(Center.X, Center.Y, BeamZ);
	Query.Direction = FVector::ForwardVector;
	Query.BoxHalfExtent = FVector(PuddleRadius, PuddleRadius, ActiveConfig.DamageBroadphaseHalfHeight);
	Query.Instigator = &Monster;
	Query.Domain = EASCombatTargetDomain::ActorOnly;
	Query.bCanHitPlayers = true;
	for (AActor* Target : CombatTargets.FindActorTargets(Query))
	{
		const TWeakObjectPtr<AActor> TargetKey(Target);
		const FVector Offset = Target->GetActorLocation() - Center;
		if (OutTargets.Contains(TargetKey)
			|| Offset.SizeSquared2D() > FMath::Square(GetPuddleRadiusAtAngle(FMath::Atan2(Offset.Y, Offset.X))))
		{
			continue;
		}
		FASCombatImpactContext& Impact = OutTargets.Add(TargetKey);
		Impact.Preset = ActiveConfig.ImpactPreset;
		Impact.HitLocation = FVector(Target->GetActorLocation().X, Target->GetActorLocation().Y, FeetZ);
		Impact.HitDirection = (Target->GetActorLocation() - Center).GetSafeNormal2D();
	}
}

void UASBossSpiderPoisonOrbAbility::ApplyDamage(const AASMonsterCharacter& Monster,
	const TMap<TWeakObjectPtr<AActor>, FASCombatImpactContext>& Targets, const double Now)
{
	if (Targets.IsEmpty())
	{
		return;
	}

	const UAbilitySystemComponent* ASC = Monster.GetAbilitySystemComponent();
	const float AttackPower = ASC ? ASC->GetNumericAttribute(UASCombatAttributeSet::GetAttackPowerAttribute()) : 0.0f;
	const float Damage = FMath::Max(0.0f, ActiveConfig.BaseDamage + AttackPower * ActiveConfig.AttackPowerScale);
	TArray<FGameplayEffectSpecHandle, TInlineAllocator<2>> EffectSpecs;
	if (ActiveConfig.DamageEffectClass)
	{
		FGameplayEffectSpecHandle Spec = MakeOutgoingGameplayEffectSpec(ActiveConfig.DamageEffectClass, GetAbilityLevel());
		if (Spec.IsValid())
		{
			Spec.Data->SetSetByCallerMagnitude(ASGameplayTags::Data_Damage, -Damage);
			EffectSpecs.Add(MoveTemp(Spec));
		}
	}
	if (ActiveConfig.OnHitStatusEffectClass)
	{
		FGameplayEffectSpecHandle Spec = MakeOutgoingGameplayEffectSpec(ActiveConfig.OnHitStatusEffectClass, GetAbilityLevel());
		if (Spec.IsValid())
		{
			EffectSpecs.Add(MoveTemp(Spec));
		}
	}
	if (EffectSpecs.IsEmpty())
	{
		return;
	}

	for (const TPair<TWeakObjectPtr<AActor>, FASCombatImpactContext>& Pair : Targets)
	{
		if (!IsActive())
		{
			return;
		}
		AActor* Target = Pair.Key.Get();
		const double* LastHit = LastHitTime.Find(Pair.Key);
		if (!Target || (LastHit && Now - *LastHit < ActiveConfig.HitInterval))
		{
			continue;
		}
		LastHitTime.Add(Pair.Key, Now);
		const int32 Applied = UASCombatTargetSubsystem::ApplyEffectSpecsToActor(MakeArrayView(EffectSpecs), Target, Pair.Value);
		if (Applied > 0 && CVarPoisonOrbDebug.GetValueOnGameThread() == 1)
		{
			UE_LOG(LogASBossSpiderPoisonOrb, Log, TEXT("[PoisonOrb] Hit target=%s dmg=%.2f t=%.3f"),
				*GetNameSafe(Target), Damage, Now - StartTime);
		}
	}
}

void UASBossSpiderPoisonOrbAbility::LogPhase(const TCHAR* PhaseName, const double ServerTime) const
{
	if (CVarPoisonOrbDebug.GetValueOnGameThread() == 1)
	{
		const UWorld* World = ActiveWorld.Get();
		const float DeltaSeconds = World ? World->GetDeltaSeconds() : 0.0f;
		UE_LOG(LogASBossSpiderPoisonOrb, Log, TEXT("[PoisonOrb] Phase=%s t=%.3f dt=%.3f"),
			PhaseName, ServerTime - StartTime, DeltaSeconds);
	}
}

void UASBossSpiderPoisonOrbAbility::EndAbility(const FGameplayAbilitySpecHandle Handle,
	const FGameplayAbilityActorInfo* ActorInfo, const FGameplayAbilityActivationInfo ActivationInfo,
	const bool bReplicatedEndAbility, const bool bWasCancelled)
{
	if (UWorld* World = ActiveWorld.Get())
	{
		FTimerManager& Timers = World->GetTimerManager();
		Timers.ClearTimer(PhaseTimer);
		Timers.ClearTimer(FireLoopTimer);
		Timers.ClearTimer(SimulationTimer);
	}
	DestroyIndicators();
	if (AASBossSpiderPoisonOrbRig* ActiveRig = Rig.Get(); ActiveRig && ActiveRig->GetPhase() != EASPoisonOrbRigPhase::Ending)
	{
		ActiveRig->ServerBeginEnd(bWasCancelled);
	}
	if (AASMonsterCharacter* Monster = ActiveMonster.Get())
	{
		RestoreMovementAndFacing(*Monster);
	}
	bMovementModeChanged = false;
	ActiveWorld.Reset();
	ActiveMonster.Reset();
	Rig.Reset();
	CellCorrosion.Reset();
	if (AASMonsterSlowFieldActor* Field = PuddleField.Get(); Field && (bWasCancelled || Phase != EPhase::Ending))
	{
		Field->Destroy();
	}
	PuddleField.Reset();
	PiercedCells.Reset();
	LastHitTime.Reset();
	ActiveConfig = FASBossSpiderPoisonOrbConfig();
	Super::EndAbility(Handle, ActorInfo, ActivationInfo, bReplicatedEndAbility, bWasCancelled);
}
