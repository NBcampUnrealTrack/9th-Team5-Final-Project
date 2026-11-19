#include "Mass/Monster/Presentation/ASMassMonsterRepresentationActorManagement.h"

#include "Engine/World.h"
#include "Mass/Monster/Presentation/ASMassMonsterSkeletalPresentationActor.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(ASMassMonsterRepresentationActorManagement)

bool UASMassMonsterRepresentationActorManagement::IsActorReadyForRepresentation(
	const AActor& Actor) const
{
	if (Actor.GetNetMode() == NM_DedicatedServer)
	{
		return true;
	}

	const AASMassMonsterSkeletalPresentationActor* PresentationActor =
		Cast<AASMassMonsterSkeletalPresentationActor>(&Actor);
	return !PresentationActor || PresentationActor->IsVisualReady();
}
