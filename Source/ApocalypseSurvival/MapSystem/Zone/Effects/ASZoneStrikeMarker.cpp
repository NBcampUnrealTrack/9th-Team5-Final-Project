#include "MapSystem/Zone/Effects/ASZoneStrikeMarker.h"

#include "Components/DecalComponent.h"
#include "Components/PointLightComponent.h"
#include "Components/SceneComponent.h"
#include "Core/Audio/ASSoundSubsystem.h"
#include "Engine/AssetManager.h"
#include "Engine/GameInstance.h"
#include "Engine/StreamableManager.h"
#include "Engine/World.h"
#include "GameFramework/GameStateBase.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Misc/PackageName.h"
#include "Net/UnrealNetwork.h"
#include "NiagaraComponent.h"
#include "NiagaraFunctionLibrary.h"
#include "NiagaraSystem.h"
#include "Sound/SoundAttenuation.h"
#include "Sound/SoundBase.h"

namespace ASZoneStrikeMarkerPrivate
{
	/** git에 없는 FAB 팩일 수 있으므로 패키지가 있을 때만 불러온다. */
	template<typename T>
	void AddLoadablePath(const TSoftObjectPtr<T>& Asset, TArray<FSoftObjectPath>& OutPaths)
	{
		if (!Asset.IsNull() && FPackageName::DoesPackageExist(Asset.ToSoftObjectPath().GetLongPackageName()))
		{
			OutPaths.Add(Asset.ToSoftObjectPath());
		}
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
	StrikeVFX = Settings.StrikeVFX;
	StrikeSounds = Settings.StrikeSounds;
	StrikeSoundStartSeconds = Settings.StrikeSoundStartSeconds;
	StrikeVolume = Settings.StrikeVolume;
	PlayerHitSound = Settings.PlayerHitSound;
	PlayerHitVolume = Settings.PlayerHitVolume;
	StrikeVFXScale = Settings.StrikeVFXScale;
}

void AASZoneStrikeMarker::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);
	DOREPLIFETIME_CONDITION(AASZoneStrikeMarker, StartServerTime, COND_InitialOnly);
	DOREPLIFETIME_CONDITION(AASZoneStrikeMarker, StrikeServerTime, COND_InitialOnly);
	DOREPLIFETIME_CONDITION(AASZoneStrikeMarker, Radius, COND_InitialOnly);
	DOREPLIFETIME_CONDITION(AASZoneStrikeMarker, StrikeVFX, COND_InitialOnly);
	DOREPLIFETIME_CONDITION(AASZoneStrikeMarker, StrikeSounds, COND_InitialOnly);
	DOREPLIFETIME_CONDITION(AASZoneStrikeMarker, StrikeSoundStartSeconds, COND_InitialOnly);
	DOREPLIFETIME_CONDITION(AASZoneStrikeMarker, StrikeVolume, COND_InitialOnly);
	DOREPLIFETIME_CONDITION(AASZoneStrikeMarker, PlayerHitSound, COND_InitialOnly);
	DOREPLIFETIME_CONDITION(AASZoneStrikeMarker, PlayerHitVolume, COND_InitialOnly);
	DOREPLIFETIME_CONDITION(AASZoneStrikeMarker, StrikeVFXScale, COND_InitialOnly);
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
	if (GetNetMode() != NM_DedicatedServer)
	{
		// 타격 순간에 동기 로딩으로 멈추지 않도록 예고하는 동안 비동기로 불러 두고, 마커가 있는 동안 붙잡아 둔다.
		TArray<FSoftObjectPath> Paths;
		ASZoneStrikeMarkerPrivate::AddLoadablePath(StrikeVFX, Paths);
		for (const TSoftObjectPtr<USoundBase>& Sound : StrikeSounds)
		{
			ASZoneStrikeMarkerPrivate::AddLoadablePath(Sound, Paths);
		}
		ASZoneStrikeMarkerPrivate::AddLoadablePath(PlayerHitSound, Paths);
		if (!Paths.IsEmpty())
		{
			PresentationLoad = UAssetManager::GetStreamableManager().RequestAsyncLoad(MoveTemp(Paths));
		}
	}
}

void AASZoneStrikeMarker::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	if (PresentationLoad.IsValid())
	{
		PresentationLoad->CancelHandle();
		PresentationLoad.Reset();
	}
	Super::EndPlay(EndPlayReason);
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

void AASZoneStrikeMarker::MulticastStrike_Implementation(const TArray<FVector_NetQuantize>& PlayerHitLocations)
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

	// 아직 다 불러오지 못했으면 이번 낙뢰는 데칼과 조명만 보인다.
	if (UNiagaraSystem* System = StrikeVFX.Get())
	{
		// 마커에 붙여 두고 StrikeVFXSeconds 뒤에 끈다. 마커가 사라질 때도 함께 정리된다.
		StrikeVFXComponent = UNiagaraFunctionLibrary::SpawnSystemAttached(System, GetRootComponent(), NAME_None,
			FVector::ZeroVector, FRotator::ZeroRotator, FVector(StrikeVFXScale), EAttachLocation::KeepRelativeOffset, true,
			ENCPoolMethod::None);
	}
	UGameInstance* GameInstance = GetGameInstance();
	UASSoundSubsystem* Audio = GameInstance ? GameInstance->GetSubsystem<UASSoundSubsystem>() : nullptr;
	if (!Audio)
	{
		return;
	}

	// 불러온 낙하음과 그 시작 위치를 같은 순서로 모은다.
	TArray<TPair<USoundBase*, float>> LoadedStrikeSounds;
	if (StrikeVolume > 0.0f)
	{
		for (int32 Index = 0; Index < StrikeSounds.Num(); ++Index)
		{
			if (USoundBase* LoadedSound = StrikeSounds[Index].Get())
			{
				const float StartSeconds = StrikeSoundStartSeconds.IsValidIndex(Index) ? StrikeSoundStartSeconds[Index] : 0.0f;
				LoadedStrikeSounds.Emplace(LoadedSound, FMath::Max(0.0f, StartSeconds));
			}
		}
	}
	USoundBase* HitSound = PlayerHitVolume > 0.0f && !PlayerHitLocations.IsEmpty() ? PlayerHitSound.Get() : nullptr;
	if (LoadedStrikeSounds.IsEmpty() && !HitSound)
	{
		return;
	}

	// 타격 지점 근처에서는 또렷하게 들리고, 약 40m 밖에서는 들리지 않는다.
	USoundAttenuation* Attenuation = NewObject<USoundAttenuation>(this);
	Attenuation->Attenuation.AttenuationShapeExtents = FVector(350.0);
	Attenuation->Attenuation.FalloffDistance = 3650.0f;
	if (!LoadedStrikeSounds.IsEmpty())
	{
		const TPair<USoundBase*, float>& Selected = LoadedStrikeSounds[FMath::RandRange(0, LoadedStrikeSounds.Num() - 1)];
		Audio->PlayWorldSound(Selected.Key, GetActorLocation(), StrikeVolume, 1.0f, Attenuation, nullptr,
			FRotator::ZeroRotator, Selected.Value);
	}
	if (HitSound)
	{
		for (const FVector_NetQuantize& Location : PlayerHitLocations)
		{
			Audio->PlayWorldSound(HitSound, Location, PlayerHitVolume, 1.0f, Attenuation);
		}
	}
}
