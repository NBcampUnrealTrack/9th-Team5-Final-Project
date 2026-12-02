#include "Characters/Enemy/Animation/ASAnimNotify_MonsterFootstep.h"

#include "Characters/Enemy/ASMonsterCharacter.h"
#include "Components/CapsuleComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Engine/World.h"
#include "Mass/Monster/Audio/ASMonsterAudioDirector.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(ASAnimNotify_MonsterFootstep)

UASAnimNotify_MonsterFootstep::UASAnimNotify_MonsterFootstep()
{
	AudioTag = ASMonsterAudioTags::Body_Footstep;
}

void UASAnimNotify_MonsterFootstep::Notify(USkeletalMeshComponent* MeshComp, UAnimSequenceBase* Animation,
	const FAnimNotifyEventReference& EventReference)
{
	Super::Notify(MeshComp, Animation, EventReference);

	AActor* Owner = MeshComp ? MeshComp->GetOwner() : nullptr;
	const UWorld* World = Owner ? Owner->GetWorld() : nullptr;
	if (!World || !World->IsGameWorld() || Owner->IsHidden())
	{
		return;
	}
	const AASMonsterCharacter* Monster = Cast<AASMonsterCharacter>(Owner);
	if (Monster && Monster->IsDead())
	{
		return;
	}

	FVector Location = Owner->GetActorLocation();
	if (Monster && Monster->GetCapsuleComponent())
	{
		Location.Z -= Monster->GetCapsuleComponent()->GetScaledCapsuleHalfHeight();
	}
	UASMonsterAudioDirector::PlayActorCue(Owner, AudioTag, Location);
}

FString UASAnimNotify_MonsterFootstep::GetNotifyName_Implementation() const
{
	return TEXT("Monster Footstep");
}
