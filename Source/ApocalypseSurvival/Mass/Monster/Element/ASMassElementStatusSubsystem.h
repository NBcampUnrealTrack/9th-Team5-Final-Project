#pragma once

#include "CoreMinimal.h"
#include "Mass/EntityHandle.h"
#include "MassEntityTypes.h"
#include "Subsystems/WorldSubsystem.h"
#include "ASMassElementStatusSubsystem.generated.h"

/**
 * Mass 몬스터 화상 주기 피해 (서버).
 * Mass 처리 중에는 피해를 줄 수 없어서, 화상이 걸린 개체만 등록해 두고 Mass 처리 밖(Tick)에서 피해를 준다.
 */
UCLASS()
class APOCALYPSESURVIVAL_API UASMassElementStatusSubsystem : public UTickableWorldSubsystem
{
	GENERATED_BODY()

public:
	/** 화상이 걸린 개체를 등록한다. ASElementStatusLibrary에서 호출한다. */
	void RegisterBurningEntity(const FMassEntityHandle& Entity);

	virtual void Tick(float DeltaTime) override;
	virtual TStatId GetStatId() const override;

protected:
	virtual bool DoesSupportWorldType(const EWorldType::Type WorldType) const override;

private:
	TSet<FMassEntityHandle> BurningEntities;
};
