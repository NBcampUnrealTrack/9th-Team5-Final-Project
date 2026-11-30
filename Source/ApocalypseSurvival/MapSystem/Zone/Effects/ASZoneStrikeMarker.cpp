#include "MapSystem/Zone/Effects/ASZoneStrikeMarker.h"

#include "Components/DecalComponent.h"
#include "Components/PointLightComponent.h"
#include "Components/SceneComponent.h"
#include "Engine/World.h"
#include "GameFramework/GameStateBase.h"
#include "Kismet/GameplayStatics.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Misc/PackageName.h"
#include "Net/UnrealNetwork.h"
#include "NiagaraComponent.h"
#include "NiagaraFunctionLibrary.h"
#include "NiagaraSystem.h"
#include "Sound/SoundBase.h"

namespace ASZoneStrikeMarkerPrivate
{
	template<typename T>
	T* LoadOptional(const TSoftObjectPtr<T>& Asset)
	{
		if (T* Loaded = Asset.Get())
		{
			return Loaded;
		}
		return !Asset.IsNull() && FPackageName::DoesPackageExist(Asset.ToSoftObjectPath().GetLongPackageName())
			? Cast<T>(Asset.ToSoftObjectPath().TryLoad(nullptr, LOAD_NoWarn)) : nullptr;
	}
}

AASZoneStrikeMarker::AASZoneStrikeMarker()
{
	bReplicates = true;
	bAlwaysRelevant = true;
	PrimaryActorTick.bCanEverTick = true;
	PrimaryActorTick.bAllowTickOnDedicatedServer = false;
	SetActorEnableCollision(false);

	SetRootComponent(CreateDefaultSubobject<USceneComponent>(TEXT("Root")));
	Decal = CreateDefaultSubobject<UDecalComponent>(TEXT("Decal"));
	Decal->SetupAttachment(GetRootComponent());
	Decal->SetRelativeRotation(FRotator(-90.0, 0.0, 0.0));
	Decal->SetFadeScreenSize(0.0f);
	Decal->SetVisibility(false);

	FlashLight = CreateDefaultSubobject<UPointLightComponent>(TEXT("FlashLight"));
	FlashLight->SetupAttachment(GetRootComponent());
	FlashLight->SetMobility(EComponentMobility::Movable);
	FlashLight->SetRelativeLocation(FVector(0.0, 0.0, 150.0));
	FlashLight->SetIntensityUnits(ELightUnits::Lumens);
	FlashLight->SetCastShadows(false);
	FlashLight->SetVisibility(false);
}

void AASZoneStrikeMarker::InitializeMarker(double Start, double Strike, const FASZoneStrikeSettings& Settings)
{
	StrikeSettings = Settings;
	StartServerTime = Start;
	StrikeServerTime = Strike;
	Radius = Settings.StrikeRadius;
}

void AASZoneStrikeMarker::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);
	DOREPLIFETIME_CONDITION(AASZoneStrikeMarker, StartServerTime, COND_InitialOnly);
	DOREPLIFETIME_CONDITION(AASZoneStrikeMarker, StrikeServerTime, COND_InitialOnly);
	DOREPLIFETIME_CONDITION(AASZoneStrikeMarker, Radius, COND_InitialOnly);
}

void AASZoneStrikeMarker::BeginPlay()
{
	Super::BeginPlay();
	if (GetNetMode() != NM_DedicatedServer && RingMaterial)
	{
		RingMID = UMaterialInstanceDynamic::Create(RingMaterial, this);
		RingMID->SetScalarParameterValue(TEXT("Flash"), 0.0f);
		Decal->SetDecalMaterial(RingMID);
	}
}

void AASZoneStrikeMarker::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	if (FlashStartTime >= 0.0)
	{
		UpdateStrikeFlash(GetWorld()->GetTimeSeconds() - FlashStartTime);
		return;
	}

	const AGameStateBase* State = GetWorld()->GetGameState();
	if (!State || !RingMID || StrikeServerTime <= StartServerTime || Radius <= 0.0f)
	{
		return;
	}

	const double Progress = (State->GetServerWorldTimeSeconds() - StartServerTime) / (StrikeServerTime - StartServerTime);
	RingMID->SetScalarParameterValue(TEXT("Progress"), static_cast<float>(FMath::Clamp(Progress, 0.0, 1.0)));
	ShowRingDecal();
}

void AASZoneStrikeMarker::ShowRingDecal()
{
	// 첫 예고 틱 전에 타격을 받아도 반경을 먼저 적용한다.
	const FVector DecalSize(Radius, Radius, Radius);
	if (Decal->DecalSize != DecalSize)
	{
		Decal->DecalSize = DecalSize;
		Decal->MarkRenderStateDirty();
	}
	RingMID->SetScalarParameterValue(TEXT("Radius"), Radius);
	Decal->SetVisibility(true);
}

void AASZoneStrikeMarker::UpdateStrikeFlash(double ElapsedSeconds)
{
	if (StrikeVFXComponent && ElapsedSeconds >= StrikeVFXSeconds)
	{
		StrikeVFXComponent->DeactivateImmediate();
		StrikeVFXComponent = nullptr;
	}

	const bool bFlashing = ElapsedSeconds < FlashSeconds;
	const float Strength = bFlashing ? static_cast<float>(FMath::Square(1.0 - ElapsedSeconds / FlashSeconds)) : 0.0f;

	if (RingMID && Radius > 0.0f)
	{
		RingMID->SetScalarParameterValue(TEXT("Progress"), 1.0f);
		RingMID->SetScalarParameterValue(TEXT("Flash"), Strength);
		if (bFlashing)
		{
			ShowRingDecal();
		}
	}

	FlashLight->SetIntensity(FlashLightIntensity * Strength);
	FlashLight->SetVisibility(bFlashing);
	if (!bFlashing)
	{
		Decal->SetVisibility(false);
		if (!StrikeVFXComponent)
		{
			SetActorTickEnabled(false);
		}
	}
}

void AASZoneStrikeMarker::MulticastStrike_Implementation(const TSoftObjectPtr<UNiagaraSystem>& VFX,
	const TSoftObjectPtr<USoundBase>& Sound, float Scale)
{
	if (HasAuthority())
	{
		SetLifeSpan(FMath::Max(FlashSeconds, StrikeVFXSeconds) + 0.3f);
	}
	if (GetNetMode() == NM_DedicatedServer)
	{
		return;
	}

	FlashStartTime = GetWorld()->GetTimeSeconds();
	FlashLight->SetAttenuationRadius(Radius * FlashLightRadiusScale);
	FlashLight->SetLightColor(FlashLightColor);
	SetActorTickEnabled(true);
	UpdateStrikeFlash(0.0);

	if (UNiagaraSystem* System = ASZoneStrikeMarkerPrivate::LoadOptional(VFX))
	{
		// 마커에 붙여 두고 StrikeVFXSeconds 뒤에 끈다. 마커가 사라질 때도 함께 정리된다.
		StrikeVFXComponent = UNiagaraFunctionLibrary::SpawnSystemAttached(System, GetRootComponent(), NAME_None,
			FVector::ZeroVector, FRotator::ZeroRotator, FVector(Scale), EAttachLocation::KeepRelativeOffset, true,
			ENCPoolMethod::None);
	}
	if (USoundBase* ImpactSound = ASZoneStrikeMarkerPrivate::LoadOptional(Sound))
	{
		UGameplayStatics::PlaySoundAtLocation(this, ImpactSound, GetActorLocation());
	}
}
