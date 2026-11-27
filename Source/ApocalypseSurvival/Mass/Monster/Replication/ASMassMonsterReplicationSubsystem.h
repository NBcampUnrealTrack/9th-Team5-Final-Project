#pragma once

#include "CoreMinimal.h"
#include "Subsystems/WorldSubsystem.h"
#include "ASMassMonsterReplicationSubsystem.generated.h"

class APlayerController;
struct FMassEntityHandle;

/**
 * Mass 몬스터용 client bubble class를 MassReplication에 등록한다.
 * NetDriver가 붙기 전에도 BubbleInfoClass를 등록해야 하므로 모든 게임 월드에 존재한다.
 * 클라이언트가 seamless travel로 월드를 떠날 때 client bubble 액터를 정리하는 일도 맡는다.
 */
UCLASS()
class APOCALYPSESURVIVAL_API UASMassMonsterReplicationSubsystem : public UWorldSubsystem
{
	GENERATED_BODY()

public:
	virtual bool ShouldCreateSubsystem(UObject* Outer) const override;
	virtual void Initialize(FSubsystemCollectionBase& Collection) override;
	virtual void PostInitialize() override;
	virtual void OnWorldBeginPlay(UWorld& InWorld) override;
	virtual void Deinitialize() override;

	/** 원격 플레이어의 Mass 복제 버블이 이 몬스터를 포함하는지 조회한다. */
	bool IsMonsterRelevantToPlayer(FMassEntityHandle Entity, const APlayerController& Player) const;

private:
	void RegisterClientEntityTemplates();

	/** 클라이언트가 seamless travel로 이 월드를 떠나기 직전에 client bubble 액터를 정리한다. */
	void HandleSeamlessTravelTransition(UWorld* TravelingWorld);

	bool bClientEntityTemplatesRegistered = false;
	FDelegateHandle SeamlessTravelTransitionHandle;
};
