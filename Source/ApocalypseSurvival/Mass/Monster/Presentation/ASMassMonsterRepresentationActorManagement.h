#pragma once

#include "CoreMinimal.h"
#include "MassRepresentationActorManagement.h"
#include "ASMassMonsterRepresentationActorManagement.generated.h"

/** Skeletal 리소스 적용이 끝날 때까지 기존 ISM을 유지한다. */
UCLASS()
class APOCALYPSESURVIVAL_API UASMassMonsterRepresentationActorManagement final
	: public UMassRepresentationActorManagement
{
	GENERATED_BODY()

public:
	virtual bool IsActorReadyForRepresentation(const AActor& Actor) const override;
};
