#include "Core/Rendering/ASBakedLightScaler.h"

#include "Components/DirectionalLightComponent.h"
#include "Components/SceneComponent.h"
#include "Engine/DirectionalLight.h"
#include "Engine/PostProcessVolume.h"
#include "Engine/World.h"
#include "EngineUtils.h"

AASBakedLightScaler::AASBakedLightScaler()
{
	PrimaryActorTick.bCanEverTick = true;
	// 낮밤 조명 액터의 타임라인이 이번 프레임의 태양 값을 정한 뒤에 읽는다.
	PrimaryActorTick.TickGroup = TG_PostUpdateWork;

	RootComponent = CreateDefaultSubobject<USceneComponent>(TEXT("Root"));

	bReplicates = false;
	SetCanBeDamaged(false);
}

void AASBakedLightScaler::BeginPlay()
{
	Super::BeginPlay();

	// 화면이 없는 전용 서버에서는 할 일이 없다.
	if (GetNetMode() == NM_DedicatedServer)
	{
		SetActorTickEnabled(false);
		return;
	}

	if (TargetVolume)
	{
		const FPostProcessSettings& Settings = TargetVolume->Settings;
		BaseColor = Settings.bOverride_IndirectLightingColor ? Settings.IndirectLightingColor : FLinearColor::White;
		BaseIntensity = Settings.bOverride_IndirectLightingIntensity ? Settings.IndirectLightingIntensity : 1.0f;
	}

	Apply(true);
}

void AASBakedLightScaler::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	Apply(false);
}

void AASBakedLightScaler::Apply(bool bForce)
{
	if (!TargetVolume)
	{
		return;
	}

	if (!SunComponent.IsValid())
	{
		ADirectionalLight* Light = Sun.Get();
		if (!Light)
		{
			for (TActorIterator<ADirectionalLight> It(GetWorld()); It; ++It)
			{
				Light = *It;
				break;
			}
		}
		SunComponent = Light ? Cast<UDirectionalLightComponent>(Light->GetLightComponent()) : nullptr;
		if (!SunComponent.IsValid())
		{
			return;
		}
	}

	const UDirectionalLightComponent* Light = SunComponent.Get();
	const FLinearColor Now = Light->GetLightColor() * Light->Intensity;
	const FLinearColor Baked = BakedSunColor * FMath::Max(BakedSunIntensity, 0.01f);

	const FLinearColor Scale(
		Now.R / FMath::Max(Baked.R, UE_KINDA_SMALL_NUMBER),
		Now.G / FMath::Max(Baked.G, UE_KINDA_SMALL_NUMBER),
		Now.B / FMath::Max(Baked.B, UE_KINDA_SMALL_NUMBER),
		1.0f);

	if (!bForce && Scale.Equals(LastScale, 0.002f))
	{
		return;
	}
	LastScale = Scale;

	// 세기에는 가장 큰 채널을, 색에는 그 값으로 나눈 비율을 넣는다. 색을 0~1 범위로 유지하려는 것이다.
	const float Strength = FMath::Max3(Scale.R, Scale.G, Scale.B);
	const FLinearColor Tint = Strength > UE_KINDA_SMALL_NUMBER
		? FLinearColor(Scale.R / Strength, Scale.G / Strength, Scale.B / Strength, 1.0f)
		: FLinearColor::Black;

	FPostProcessSettings& Settings = TargetVolume->Settings;
	Settings.bOverride_IndirectLightingColor = true;
	Settings.bOverride_IndirectLightingIntensity = true;
	Settings.IndirectLightingColor = FLinearColor(BaseColor.R * Tint.R, BaseColor.G * Tint.G, BaseColor.B * Tint.B, 1.0f);
	Settings.IndirectLightingIntensity = BaseIntensity * Strength;
}
