#include "Skills/ASSkillSoundNotify.h"

#include "Components/SkeletalMeshComponent.h"
#include "Core/Audio/ASSoundSubsystem.h"
#include "Engine/World.h"
#include "Kismet/GameplayStatics.h"
#include "Sound/SoundAttenuation.h"
#include "Sound/SoundBase.h"

void UASSkillSoundNotify::Notify(USkeletalMeshComponent* MeshComp, UAnimSequenceBase* Animation, const FAnimNotifyEventReference& EventReference)
{
	Super::Notify(MeshComp, Animation, EventReference);

	UWorld* World = MeshComp ? MeshComp->GetWorld() : nullptr;
	if (!World || !Sound)
	{
		return;
	}

	//몽타주 에디터 미리보기에서도 들리게
	if (World->WorldType == EWorldType::EditorPreview)
	{
		UGameplayStatics::PlaySound2D(World, Sound, VolumeMultiplier, PitchMultiplier);
		return;
	}

	const FVector Location = SocketName.IsNone() ? MeshComp->GetComponentLocation() : MeshComp->GetSocketLocation(SocketName);
	UASSoundSubsystem::PlayManagedSoundAtLocation(MeshComp, Sound, Location, FRotator::ZeroRotator,
		VolumeMultiplier, PitchMultiplier, 0.0f, Attenuation, nullptr, MeshComp->GetOwner());
}

FString UASSkillSoundNotify::GetNotifyName_Implementation() const
{
	return Sound ? FString::Printf(TEXT("Sound: %s"), *Sound->GetName()) : TEXT("AS Play Skill Sound");
}
