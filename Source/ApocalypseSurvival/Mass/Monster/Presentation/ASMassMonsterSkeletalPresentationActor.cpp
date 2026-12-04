#include "Mass/Monster/Presentation/ASMassMonsterSkeletalPresentationActor.h"

#include "Animation/AnimSequence.h"
#include "Animation/AnimSingleNodeInstance.h"
#include "Components/SceneComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Engine/SkeletalMesh.h"
#include "Mass/Monster/Data/Combat/ASMassMonsterRangedFragments.h"
#include "Mass/Monster/Presentation/ASMassMonsterPresentationAnimInstance.h"
#include "Mass/Monster/Subsystems/ASMassMonsterPresentationSettingsSubsystem.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "NiagaraComponent.h"
#include "NiagaraFunctionLibrary.h"
#include "NiagaraSystem.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(ASMassMonsterSkeletalPresentationActor)

AASMassMonsterSkeletalPresentationActor::AASMassMonsterSkeletalPresentationActor()
{
	PrimaryActorTick.bCanEverTick = false;
	bReplicates = false;
	SetReplicateMovement(false);
	SetActorEnableCollision(false);

	SceneRoot = CreateDefaultSubobject<USceneComponent>(TEXT("Root"));
	SetRootComponent(SceneRoot);

	Mesh = CreateDefaultSubobject<USkeletalMeshComponent>(TEXT("SkeletalPresentation"));
	Mesh->SetupAttachment(SceneRoot);
	Mesh->SetHiddenInGame(true);
	Mesh->SetCastShadow(false);
	Mesh->bCastHiddenShadow = false;
	Mesh->SetAnimationMode(EAnimationMode::AnimationSingleNode);
	Mesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	Mesh->SetGenerateOverlapEvents(false);
	Mesh->SetReceivesDecals(false);
	Mesh->bEnableUpdateRateOptimizations = true;
	Mesh->VisibilityBasedAnimTickOption = EVisibilityBasedAnimTickOption::OnlyTickPoseWhenRendered;
}

void AASMassMonsterSkeletalPresentationActor::PostInitializeComponents()
{
	Super::PostInitializeComponents();

	if (UASMassMonsterPresentationSettingsSubsystem* Settings =
		UASMassMonsterPresentationSettingsSubsystem::GetForWorld(GetWorld()))
	{
		Settings->RegisterShadowCaster(*Mesh);
	}
}

void AASMassMonsterSkeletalPresentationActor::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	if (IsValid(RangedCharge))
	{
		RangedCharge->DestroyComponent();
		RangedCharge = nullptr;
	}
	if (UASMassMonsterPresentationSettingsSubsystem* Settings =
		UASMassMonsterPresentationSettingsSubsystem::GetForWorld(GetWorld()))
	{
		Settings->UnregisterShadowCaster(*Mesh);
	}

	Super::EndPlay(EndPlayReason);
}

void AASMassMonsterSkeletalPresentationActor::ApplyConfiguration(
	const FASMassMonsterPresentationConfigFragment& Config)
{
	const bool bMeshChanged = Mesh->GetSkeletalMeshAsset() != Config.SkeletalMesh;
	const bool bAnimationsChanged = IdleAnimation != Config.IdleAnimation
		|| WalkAnimation != Config.WalkAnimation
		|| AttackAnimation != Config.AttackAnimation
		|| DeathAnimation != Config.DeathAnimation;

	if (bMeshChanged)
	{
		Mesh->SetSkeletalMesh(Config.SkeletalMesh);
	}
	const bool bUseBlendedAnimation = Config.bUseExtendedVATCustomData && Config.VertexAnimation != nullptr;
	const bool bAnimationModeChanged = bUseBlendedAnimation
		? Mesh->GetAnimationMode() != EAnimationMode::AnimationBlueprint
		: Mesh->GetAnimationMode() != EAnimationMode::AnimationSingleNode;
	if (bAnimationModeChanged)
	{
		if (bUseBlendedAnimation)
		{
			Mesh->SetAnimInstanceClass(UASMassMonsterPresentationAnimInstance::StaticClass());
		}
		else
		{
			Mesh->SetAnimInstanceClass(nullptr);
			Mesh->SetAnimationMode(EAnimationMode::AnimationSingleNode);
		}
	}
	Mesh->SetRelativeTransform(Config.MeshRelativeTransform);

	IdleAnimation = Config.IdleAnimation;
	WalkAnimation = Config.WalkAnimation;
	AttackAnimation = Config.AttackAnimation;
	DeathAnimation = Config.DeathAnimation;
	WalkSpeedThreshold = FMath::Max(0.0f, Config.WalkSpeedThreshold);
	ColorParameter = Config.ColorParameter;
	BaseColor = Config.BaseColor;
	HitFlashColor = Config.HitFlashColor;
	HitFlashDuration = FMath::Max(0.0f, Config.HitFlashDuration);

	bool bMaterialRecreated = false;
	if (bMeshChanged || MaterialOverride != Config.OverrideMaterial || EnrageParameter != Config.EnrageParameter
		|| (Config.OverrideMaterial && !DynamicMaterial))
	{
		Mesh->EmptyOverrideMaterials();
		DynamicMaterial = nullptr;
		EnrageMaterials.Reset();
		MaterialOverride = Config.OverrideMaterial;
		EnrageParameter = Config.EnrageParameter;
		const int32 NumMaterials = Mesh->GetNumMaterials();
		if (NumMaterials > 0 && (MaterialOverride || !EnrageParameter.IsNone()))
		{
			DynamicMaterial = Mesh->CreateDynamicMaterialInstance(0, MaterialOverride);
			bMaterialRecreated = DynamicMaterial != nullptr;
		}
		if (!EnrageParameter.IsNone())
		{
			if (DynamicMaterial)
			{
				EnrageMaterials.Add(DynamicMaterial);
			}
			for (int32 Index = 1; Index < NumMaterials; ++Index)
			{
				if (UMaterialInstanceDynamic* Material = Mesh->CreateDynamicMaterialInstance(Index))
				{
					EnrageMaterials.Add(Material);
				}
			}
		}
	}
	if (DynamicMaterial && Config.DiffuseTexture && !Config.DiffuseTextureParameter.IsNone())
	{
		DynamicMaterial->SetTextureParameterValue(Config.DiffuseTextureParameter, Config.DiffuseTexture);
	}
	if (DynamicMaterial && bMaterialRecreated && !ColorParameter.IsNone())
	{
		DynamicMaterial->SetVectorParameterValue(ColorParameter, BaseColor);
	}

	if (bMeshChanged || bAnimationsChanged || bAnimationModeChanged)
	{
		ResetPresentationState();
	}
	const bool bMaterialReady = Config.OverrideMaterial == nullptr || DynamicMaterial != nullptr;
	const bool bDiffuseReady = Config.DiffuseTexture == nullptr
		|| (DynamicMaterial != nullptr && !Config.DiffuseTextureParameter.IsNone());
	const bool bAnimationReady = !bUseBlendedAnimation
		|| Cast<UASMassMonsterPresentationAnimInstance>(Mesh->GetAnimInstance()) != nullptr;
	bVisualConfigured = Config.SkeletalMesh != nullptr && bMaterialReady && bDiffuseReady && bAnimationReady;
}

void AASMassMonsterSkeletalPresentationActor::UpdatePresentation(
	const FASMassMonsterPresentationConfigFragment& Config,
	const EASMassMonsterState BehaviorState,
	const EASMassMonsterAttackState AttackState,
	const uint8 AttackSequence,
	const double AttackStartServerTimeSeconds,
	const EASResolvedHitReaction HitReaction,
	const uint8 HitReactionSequence,
	const float CurrentHealth,
	const bool bDead,
	const FVector& EntityLocation,
	const double CurrentServerTimeSeconds,
	const float DeltaTime,
	const FASMassMonsterVATPlaybackFragment* VATPlayback)
{
	const bool bReceivedDamage = bHasPreviousHealth && CurrentHealth < PreviousHealth - UE_SMALL_NUMBER;
	PreviousHealth = CurrentHealth;
	bHasPreviousHealth = true;

	const bool bReceivedControlImpact = bHasHitReactionSequence
		&& HitReactionSequence != PreviousHitReactionSequence
		&& HitReaction != EASResolvedHitReaction::VisualOnly
		&& HitReaction != EASResolvedHitReaction::None;
	PreviousHitReactionSequence = HitReactionSequence;
	bHasHitReactionSequence = true;
	if (bReceivedDamage || bReceivedControlImpact)
	{
		HitFlashTimeRemaining = HitFlashDuration;
		if (bReceivedControlImpact)
		{
			AttackTimeRemaining = 0.0f;
		}
	}
	else
	{
		HitFlashTimeRemaining = FMath::Max(0.0f, HitFlashTimeRemaining - FMath::Max(0.0f, DeltaTime));
	}
	if (DynamicMaterial && !ColorParameter.IsNone())
	{
		DynamicMaterial->SetVectorParameterValue(
			ColorParameter,
			HitFlashTimeRemaining > 0.0f ? HitFlashColor : BaseColor);
	}
	SetEnrageAmount(VATPlayback ? VATPlayback->EnrageAmount : 0.0f);

	if (VATPlayback)
	{
		ApplyVATPlayback(Config, *VATPlayback);
		return;
	}

	if (bDead)
	{
		PlayState(EAnimationState::Dead);
		PreviousAttackSequence = AttackSequence;
		bHasAttackSequence = true;
		return;
	}

	const float AttackLength = AttackAnimation ? AttackAnimation->GetPlayLength() : 0.0f;
	const float AttackElapsed = static_cast<float>(FMath::Max(
		0.0,
		CurrentServerTimeSeconds - AttackStartServerTimeSeconds));
	const bool bAttackActive = AttackState == EASMassMonsterAttackState::Windup
		|| AttackState == EASMassMonsterAttackState::Executing;
	const bool bAttackStarted = !bReceivedControlImpact && (bHasAttackSequence
		? AttackSequence != PreviousAttackSequence
		: (AttackStartServerTimeSeconds > 0.0 || bAttackActive) && AttackElapsed < AttackLength);
	PreviousAttackSequence = AttackSequence;
	bHasAttackSequence = true;

	if (bAttackStarted)
	{
		CurrentAnimationState = EAnimationState::None;
		PlayState(EAnimationState::Attack);
		if (AttackAnimation && AttackElapsed < AttackLength)
		{
			Mesh->SetPosition(AttackElapsed, false);
			AttackTimeRemaining = AttackLength - AttackElapsed;
		}
		else
		{
			AttackTimeRemaining = 0.0f;
		}
	}
	if (CurrentAnimationState == EAnimationState::Attack && AttackTimeRemaining > 0.0f)
	{
		AttackTimeRemaining = FMath::Max(0.0f, AttackTimeRemaining - FMath::Max(0.0f, DeltaTime));
		PreviousEntityLocation = EntityLocation;
		bHasPreviousEntityLocation = true;
		return;
	}

	float EstimatedSpeed = 0.0f;
	if (bHasPreviousEntityLocation && DeltaTime > UE_SMALL_NUMBER)
	{
		EstimatedSpeed = FVector::Dist2D(PreviousEntityLocation, EntityLocation) / DeltaTime;
	}
	PreviousEntityLocation = EntityLocation;
	bHasPreviousEntityLocation = true;

	const bool bBehaviorMoving = BehaviorState == EASMassMonsterState::Chase
		|| BehaviorState == EASMassMonsterState::ReturnHome;
	PlayState((bBehaviorMoving || EstimatedSpeed >= WalkSpeedThreshold)
		? EAnimationState::Walk
		: EAnimationState::Idle);
}

void AASMassMonsterSkeletalPresentationActor::ApplyVATPlayback(
	const FASMassMonsterPresentationConfigFragment& Config, const FASMassMonsterVATPlaybackFragment& Playback)
{
	if (auto* Instance = Cast<UASMassMonsterPresentationAnimInstance>(Mesh->GetAnimInstance()))
	{
		Instance->SetPose(Config.GetAnimation(Playback.Clip), Playback.PlaybackTime,
			Playback.PreviousWeight > 0.0f ? Config.GetAnimation(Playback.PreviousClip) : nullptr,
			Playback.PreviousPlaybackTime, Playback.PreviousWeight);
		return;
	}

	switch (Playback.Clip)
	{
	case EASMassMonsterVATClip::Idle:
		PlayState(EAnimationState::Idle);
		break;
	case EASMassMonsterVATClip::Walk:
		PlayState(EAnimationState::Walk);
		break;
	case EASMassMonsterVATClip::Attack:
		PlayState(EAnimationState::Attack);
		break;
	case EASMassMonsterVATClip::Death:
		PlayState(EAnimationState::Dead);
		break;
	default:
		if (UAnimSequence* Animation = Config.GetAnimation(Playback.Clip))
		{
			CurrentAnimationState = EAnimationState::None;
			const UAnimSingleNodeInstance* Player = Mesh->GetSingleNodeInstance();
			if (!Player || Player->GetAnimationAsset() != Animation)
			{
				const bool bLoop = Playback.Clip == EASMassMonsterVATClip::Run
					|| Playback.Clip == EASMassMonsterVATClip::DownedLoop;
				Mesh->PlayAnimation(Animation, bLoop);
			}
		}
		break;
	}

	if (UAnimSingleNodeInstance* Player = Mesh->GetSingleNodeInstance())
	{
		Player->SetPlaying(false);
		Mesh->SetPosition(Playback.PlaybackTime, false);
	}
}

void AASMassMonsterSkeletalPresentationActor::SetEnrageAmount(const float Amount)
{
	for (UMaterialInstanceDynamic* Material : EnrageMaterials)
	{
		Material->SetScalarParameterValue(EnrageParameter, Amount);
	}
}

void AASMassMonsterSkeletalPresentationActor::PreparePresentationPose()
{
	const USkeletalMesh* Asset = Mesh->GetSkeletalMeshAsset();
	if (bHasPreparedPose || !bVisualConfigured || !Mesh->IsRegistered()
		|| !Asset || !Asset->GetResourceForRendering())
	{
		return;
	}

	EvaluatePresentationPose();
	bHasPreparedPose = !Mesh->GetComponentSpaceTransforms().IsEmpty();
}

bool AASMassMonsterSkeletalPresentationActor::IsVisualReady() const
{
	return bVisualConfigured && bHasPreparedPose && Mesh->IsRegistered();
}

void AASMassMonsterSkeletalPresentationActor::SetPresentationVisible(const bool bVisible)
{
	if (bVisible && Mesh->bHiddenInGame)
	{
		// 처음 표시하는 포즈를 이번 프레임의 재생 시각으로 맞춘다.
		EvaluatePresentationPose();
	}
	Mesh->SetHiddenInGame(!bVisible);
	if (!bVisible && IsValid(RangedCharge) && RangedCharge->IsActive())
	{
		RangedCharge->DeactivateImmediate();
	}
}

void AASMassMonsterSkeletalPresentationActor::UpdateRangedCharge(
	const FASMassMonsterRangedConfigFragment* Config, const uint8 AttackSequence, const float ElapsedSeconds,
	const bool bCharging)
{
	if (!bCharging || !Config || !Config->ProjectileVFX || ElapsedSeconds >= Config->Windup)
	{
		if (IsValid(RangedCharge) && RangedCharge->IsActive())
		{
			RangedCharge->DeactivateImmediate();
		}
		return;
	}

	const FVector MuzzleLocation = Config->GetMuzzleLocation(GetActorTransform());
	if (!IsValid(RangedCharge))
	{
		// The component belongs to the world so a projectile can take it from a pooled presentation actor.
		RangedCharge = UNiagaraFunctionLibrary::SpawnSystemAtLocation(this, Config->ProjectileVFX,
			MuzzleLocation, GetActorRotation(), FVector::OneVector, false, false);
		if (!RangedCharge)
		{
			return;
		}
	}
	if (RangedCharge->GetAsset() != Config->ProjectileVFX)
	{
		RangedCharge->SetAsset(Config->ProjectileVFX);
	}
	RangedChargeAttackSequence = AttackSequence;
	RangedCharge->SetWorldLocationAndRotation(MuzzleLocation, GetActorRotation());
	const float Progress = FMath::Clamp(ElapsedSeconds / Config->Windup, 0.0f, 1.0f);
	const float Scale = Config->ProjectileScale * FMath::Lerp(0.35f, 1.0f, FMath::SmoothStep(0.0f, 0.75f, Progress));
	RangedCharge->SetWorldScale3D(FVector(Scale));
	if (!RangedCharge->IsActive())
	{
		RangedCharge->Activate(true);
	}
}

UNiagaraComponent* AASMassMonsterSkeletalPresentationActor::TakeRangedCharge(const uint8 AttackSequence)
{
	if (RangedChargeAttackSequence != AttackSequence || !IsValid(RangedCharge) || !RangedCharge->IsActive())
	{
		return nullptr;
	}

	UNiagaraComponent* Charge = RangedCharge.Get();
	RangedCharge = nullptr;
	return Charge;
}

bool AASMassMonsterSkeletalPresentationActor::CanBePooled_Implementation()
{
	return true;
}

void AASMassMonsterSkeletalPresentationActor::PrepareForPooling_Implementation()
{
	SetPresentationVisible(false);
	bVisualConfigured = false;
	ResetPresentationState();
	Mesh->SetComponentTickEnabled(false);
}

void AASMassMonsterSkeletalPresentationActor::PrepareForGame_Implementation()
{
	SetPresentationVisible(false);
	bVisualConfigured = false;
	ResetPresentationState();
	Mesh->SetComponentTickEnabled(true);
}

void AASMassMonsterSkeletalPresentationActor::PlayState(const EAnimationState NewState)
{
	if (CurrentAnimationState == NewState)
	{
		return;
	}

	UAnimSequence* Animation = nullptr;
	bool bLoop = false;
	switch (NewState)
	{
	case EAnimationState::Idle:
		Animation = IdleAnimation;
		bLoop = true;
		break;
	case EAnimationState::Walk:
		Animation = WalkAnimation;
		bLoop = true;
		break;
	case EAnimationState::Attack:
		Animation = AttackAnimation;
		break;
	case EAnimationState::Dead:
		Animation = DeathAnimation;
		break;
	case EAnimationState::None:
	default:
		break;
	}

	CurrentAnimationState = NewState;
	if (Animation)
	{
		Mesh->PlayAnimation(Animation, bLoop);
	}
	else
	{
		Mesh->Stop();
	}
}

void AASMassMonsterSkeletalPresentationActor::EvaluatePresentationPose()
{
	// 전환 프레임에는 이전에 캐시한 포즈 대신 현재 재생 시각의 포즈를 평가한다.
	const bool bWasOptimizing = Mesh->bEnableUpdateRateOptimizations;
	Mesh->bEnableUpdateRateOptimizations = false;
	Mesh->TickAnimation(0.0f, false);
	Mesh->RefreshBoneTransforms();
	Mesh->bEnableUpdateRateOptimizations = bWasOptimizing;
}

void AASMassMonsterSkeletalPresentationActor::ResetPresentationState()
{
	if (auto* Instance = Cast<UASMassMonsterPresentationAnimInstance>(Mesh->GetAnimInstance()))
	{
		Instance->SetPose(nullptr, 0.0f, nullptr, 0.0f, 0.0f);
	}
	else
	{
		Mesh->Stop();
	}
	bHasPreparedPose = false;
	CurrentAnimationState = EAnimationState::None;
	PreviousAttackSequence = 0;
	PreviousHitReactionSequence = 0;
	PreviousEntityLocation = FVector::ZeroVector;
	PreviousHealth = 0.0f;
	AttackTimeRemaining = 0.0f;
	HitFlashTimeRemaining = 0.0f;
	bHasPreviousEntityLocation = false;
	bHasAttackSequence = false;
	bHasHitReactionSequence = false;
	bHasPreviousHealth = false;
	if (DynamicMaterial && !ColorParameter.IsNone())
	{
		DynamicMaterial->SetVectorParameterValue(ColorParameter, BaseColor);
	}
	SetEnrageAmount(0.0f);
}
