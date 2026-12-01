#include "Characters/Enemy/ASMonsterBeamTelegraphActor.h"

#include "Components/SceneComponent.h"
#include "Components/DecalComponent.h"
#include "Characters/Enemy/ASMonsterAttackIndicatorActor.h"
#include "Characters/Enemy/ASMonsterTelegraphMeshComponent.h"
#include "Engine/World.h"
#include "GameFramework/GameStateBase.h"
#include "MapSystem/Vision/ASFogMaterialBinding.h"
#include "Mass/Monster/Audio/ASMonsterAudioDirector.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Net/UnrealNetwork.h"
#include "NiagaraComponent.h"
#include "NiagaraFunctionLibrary.h"
#include "TimerManager.h"

AASMonsterBeamTelegraphActor::AASMonsterBeamTelegraphActor()
{
	bReplicates = true;
	SetReplicateMovement(true);
	PrimaryActorTick.bCanEverTick = true;

	SceneRoot = CreateDefaultSubobject<USceneComponent>(TEXT("SceneRoot"));
	RootComponent = SceneRoot;

	TelegraphMesh = CreateDefaultSubobject<UASMonsterTelegraphMeshComponent>(TEXT("TelegraphMesh"));
	TelegraphMesh->SetupAttachment(SceneRoot);
}

void AASMonsterBeamTelegraphActor::BeginPlay()
{
	Super::BeginPlay();
	NotifyBeamInitialized();
}

void AASMonsterBeamTelegraphActor::Tick(const float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	if (bInitialized)
	{
		BP_OnBeamProgress(GetProgress());
		UpdateGroundProjection();
	}
}

void AASMonsterBeamTelegraphActor::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);
	DOREPLIFETIME(AASMonsterBeamTelegraphActor, Length);
	DOREPLIFETIME(AASMonsterBeamTelegraphActor, Width);
	DOREPLIFETIME(AASMonsterBeamTelegraphActor, TotalDuration);
	DOREPLIFETIME(AASMonsterBeamTelegraphActor, TrackingDuration);
	DOREPLIFETIME(AASMonsterBeamTelegraphActor, StartServerTime);
	DOREPLIFETIME(AASMonsterBeamTelegraphActor, Phase);
}

void AASMonsterBeamTelegraphActor::InitializeBeam(const FVector& InStartLocation, const FVector& InDirection,
	const float InLength, const float InWidth, const float InTotalDuration, const float InTrackingDuration)
{
	if (!HasAuthority())
	{
		return;
	}

	Length = FMath::Max(1.0f, InLength);
	Width = FMath::Max(1.0f, InWidth);
	TotalDuration = FMath::Max(0.01f, InTotalDuration);
	TrackingDuration = FMath::Clamp(InTrackingDuration, 0.0f, TotalDuration);
	StartServerTime = GetWorld() ? GetWorld()->GetTimeSeconds() : 0.0f;
	Phase = EASMonsterBeamTelegraphPhase::Tracking;
	SetActorLocationAndRotation(InStartLocation, InDirection.GetSafeNormal2D().Rotation());
	SetLifeSpan(TotalDuration + 0.3f);
	ForceNetUpdate();
}

void AASMonsterBeamTelegraphActor::UpdateBeamTransform(const FVector& InStartLocation,
	const FVector& InDirection, const float InLength)
{
	if (!HasAuthority() || bFiredFeedbackPlayed)
	{
		return;
	}

	const float NewLength = FMath::Max(1.0f, InLength);
	const FRotator NewRotation = InDirection.GetSafeNormal2D().Rotation();
	if (FMath::IsNearlyEqual(Length, NewLength) && GetActorLocation().Equals(InStartLocation)
		&& GetActorRotation().Equals(NewRotation))
	{
		return;
	}
	Length = NewLength;
	SetActorLocationAndRotation(InStartLocation, NewRotation);
	ForceNetUpdate();
}

void AASMonsterBeamTelegraphActor::SetPhase(const EASMonsterBeamTelegraphPhase InPhase)
{
	if (!HasAuthority())
	{
		return;
	}

	Phase = InPhase;
	ForceNetUpdate();
}

void AASMonsterBeamTelegraphActor::NotifyBeamFired(UNiagaraSystem* BeamVFX, const float Duration)
{
	if (!HasAuthority() || bFiredFeedbackPlayed) return;
	MulticastBeamFired(GetActorLocation(), GetActorRotation(), Length, Width, BeamVFX, Duration);
}

void AASMonsterBeamTelegraphActor::MulticastBeamFired_Implementation(const FVector_NetQuantize Location,
	const FRotator Rotation, const float FinalLength, const float FinalWidth,
	UNiagaraSystem* BeamVFX, const float Duration)
{
	if (bFiredFeedbackPlayed) return;
	bFiredFeedbackPlayed = true;
	bKeepCompletedWarning = BeamVFX != nullptr;
	if (GetNetMode() == NM_DedicatedServer) return;
	// The final tracking movement may not have replicated before this event.
	SetActorLocationAndRotation(Location, Rotation);
	UASMonsterAudioDirector::PlayActorEvent(this, EASMassMonsterAudioEvent::BeamFire, Location);
	Length = FinalLength;
	Width = FinalWidth;
	// 마지막 Tick이 100% 미만이어도 발사 프레임은 반드시 완료 상태로 표시한다.
	BP_OnBeamProgress(1.0f);
	UpdateGroundProjection();
	if (BeamVFX)
	{
		// 예고 Actor가 숨겨져도 발사 이펙트는 정해진 시간 동안 독립적으로 남는다.
		UNiagaraComponent* Beam = UNiagaraFunctionLibrary::SpawnSystemAtLocation(GetWorld(),
			BeamVFX, Location, Rotation, FVector::OneVector, true, false);
		if (Beam)
		{
			// BeamEmitterSetup이 시스템 Transform으로 변환한다. 월드 위치를 Vec3로 넣지 않는다.
			Beam->SetVariableVec3(TEXT("User.BeamStart"), FVector::ZeroVector);
			Beam->SetVariableVec3(TEXT("User.BeamEnd"), FVector(Length, 0.0f, 0.0f));
			Beam->SetVariableFloat(TEXT("User.BeamWidth"), Width);
			// 구체와 물기둥의 종료 수축이 같은 표시 시간을 사용한다.
			Beam->SetVariableFloat(TEXT("User.BeamDisplayDuration"), FMath::Max(0.02f, Duration));
			Beam->Activate(true);
			FTimerHandle Cleanup;
			GetWorldTimerManager().SetTimer(Cleanup, [WeakBeam = TWeakObjectPtr<UNiagaraComponent>(Beam)]
			{
				if (UNiagaraComponent* Component = WeakBeam.Get()) Component->DestroyComponent();
			}, FMath::Max(0.02f, Duration), false);
		}
	}
	else BP_OnBeamFired();
}

void AASMonsterBeamTelegraphActor::ReleaseAfterFeedback()
{
	if (!HasAuthority()) return;
	if (bFiredFeedbackPlayed)
	{
		SetActorTickEnabled(false);
		if (bKeepCompletedWarning)
		{
			// 피해/발사 시점은 유지하고, 완전히 찬 예고선만 발사 첫 프레임에 남긴다.
			SetLifeSpan(0.05f);
			ForceNetUpdate();
			return;
		}
		SetActorHiddenInGame(true);
		ForceNetUpdate();
		SetLifeSpan(0.2f);
	}
	else
	{
		Destroy();
	}
}

float AASMonsterBeamTelegraphActor::GetProgress() const
{
	if (bFiredFeedbackPlayed) return 1.0f;
	return TotalDuration > 0.0f
		? FMath::Clamp((GetSynchronizedWorldTime() - StartServerTime) / TotalDuration, 0.0f, 1.0f)
		: 1.0f;
}

void AASMonsterBeamTelegraphActor::OnRep_BeamConfig()
{
	NotifyBeamInitialized();
}

void AASMonsterBeamTelegraphActor::NotifyBeamInitialized()
{
	if (TotalDuration <= 0.0f)
	{
		return;
	}

	bInitialized = true;
	if (!bChargeSoundPlayed && !bFiredFeedbackPlayed && StartServerTime > 0.0f && GetNetMode() != NM_DedicatedServer)
	{
		// The build-up ends on the shot even when this machine sees the telegraph late.
		bChargeSoundPlayed = true;
		UASMonsterAudioDirector::PlayActorEventEndingIn(this, EASMassMonsterAudioEvent::BeamCharge, GetActorLocation(),
			TotalDuration * (1.0f - GetProgress()));
	}
	BP_OnBeamInitialized();
	BP_OnBeamProgress(GetProgress());
	UpdateGroundProjection();
}

void AASMonsterBeamTelegraphActor::UpdateGroundProjection()
{
	if (GetNetMode() == NM_DedicatedServer) return;
	if (!GroundDecal.IsValid()) GroundDecal = FindComponentByClass<UDecalComponent>();
	if (UDecalComponent* Decal = GroundDecal.Get())
	{
		// Blueprint가 예고선 MID를 생성하거나 바꾸면 현재 재질에 안개를 연결한다.
		UMaterialInterface* Material = Decal->GetDecalMaterial();
		if (Material != LastGroundDecalMaterial.Get() || !TelegraphMID)
		{
			if (ASFogMaterialBinding::SupportsFog(Material))
			{
				UMaterialInstanceDynamic* MID = Cast<UMaterialInstanceDynamic>(Material);
				if (!MID)
				{
					MID = Decal->CreateDynamicMaterialInstance();
				}
				if (MID)
				{
					ASFogMaterialBinding::Register(*this, *MID, true);
				}
			}
			Material = Decal->GetDecalMaterial();
			LastGroundDecalMaterial = Material;
			TelegraphMID = TelegraphMesh->SetTelegraphMaterial(Material);
			if (!TelegraphMID)
			{
				TelegraphMID = TelegraphMesh->SetTelegraphMaterial(
					AASMonsterAttackIndicatorActor::GetDefaultShapeMaterial(EASMonsterAttackIndicatorShape::Rectangle));
			}
			if (ASFogMaterialBinding::SupportsFog(TelegraphMID))
			{
				ASFogMaterialBinding::Register(*this, *TelegraphMID, true);
			}
		}

		// Draw the same rectangle the server uses for hit detection, even if the BP decal is stale.
		const FVector HalfForward = GetActorForwardVector() * (Length * 0.5f);
		const FVector HalfRight = GetActorRightVector() * (Width * 0.5f);
		const bool bShowOverlay = TelegraphMID
			&& TelegraphMesh->UpdateGroundProjection(GetActorLocation() + HalfForward, HalfForward, HalfRight)
			&& (TelegraphMesh->GetVisibleFlag() || TelegraphMesh->IsTelegraphMaterialReady());
		if (bShowOverlay)
		{
			if (UMaterialInstanceDynamic* SourceMID = Cast<UMaterialInstanceDynamic>(Material))
			{
				TelegraphMID->CopyInterpParameters(SourceMID);
				UASMonsterTelegraphMeshComponent::ApplyInteriorOpacityScale(*TelegraphMID, *SourceMID);
			}
			UASMonsterTelegraphMeshComponent::ApplyOutlineParameters(*TelegraphMID, Width);
			TelegraphMID->SetScalarParameterValue(TEXT("AspectRatio"), Length / Width);
		}
		TelegraphMesh->SetVisibility(bShowOverlay);
		Decal->SetVisibility(false);
	}
	else
	{
		TelegraphMesh->SetVisibility(false);
	}
}

float AASMonsterBeamTelegraphActor::GetSynchronizedWorldTime() const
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
