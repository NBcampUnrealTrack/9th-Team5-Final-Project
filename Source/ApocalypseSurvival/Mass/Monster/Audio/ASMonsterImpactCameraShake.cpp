#include "Mass/Monster/Audio/ASMonsterImpactCameraShake.h"

#include "Shakes/PerlinNoiseCameraShakePattern.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(ASMonsterImpactCameraShake)

UASMonsterImpactCameraShake::UASMonsterImpactCameraShake(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer.SetDefaultSubobjectClass<UPerlinNoiseCameraShakePattern>(TEXT("RootShakePattern")))
{
	bSingleInstance = true;
}
