#pragma once

#include "CoreMinimal.h"
#include "Subsystems/GameInstanceSubsystem.h"
#include "ASCharacterPreloadSubsystem.generated.h"

struct FStreamableHandle;

/**
 * 게임 실행 직후 로스터의 모든 캐릭터 외형(메시, 리타겟 애님 BP)을 비동기로 미리 불러 둔다.
 * 로비에서 캐릭터를 바꾸거나 게임 맵에 스폰될 때 외형이 늦게 보이지 않게 하려는 것이다.
 * 캐릭터에 외형을 입히는 건 기존처럼 캐릭터가 하고, 이 서브시스템은 메모리에 올려 두기만 한다.
 * 핸들은 게임이 끝날 때까지 보관한다.
 */
UCLASS()
class APOCALYPSESURVIVAL_API UASCharacterPreloadSubsystem : public UGameInstanceSubsystem
{
	GENERATED_BODY()

public:
	virtual bool ShouldCreateSubsystem(UObject* Outer) const override;
	virtual void Initialize(FSubsystemCollectionBase& Collection) override;
	virtual void Deinitialize() override;

	/** 모든 캐릭터 외형 로딩이 끝났는가. 나중에 로딩 화면에서 기다리게 할 때 쓴다. */
	UFUNCTION(BlueprintPure, Category = "Character|Preload")
	bool IsPreloadComplete() const { return bPreloadComplete; }

private:
	void OnPreloadFinished();

	TSharedPtr<FStreamableHandle> PreloadHandle;
	bool bPreloadComplete = false;
};