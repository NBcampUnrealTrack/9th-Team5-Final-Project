#pragma once

#include "CoreMinimal.h"
#include "Subsystems/GameInstanceSubsystem.h"
#include "ASMassMonsterPresentationSettingsSubsystem.generated.h"

class UPrimitiveComponent;
class UWorld;

UCLASS(BlueprintType)
class APOCALYPSESURVIVAL_API UASMassMonsterPresentationSettingsSubsystem : public UGameInstanceSubsystem
{
	GENERATED_BODY()

public:
	/** 현재 게임 인스턴스의 일반 Mass 몬스터 그림자를 즉시 변경한다. */
	UFUNCTION(BlueprintCallable, Category = "Mass|Monster|Presentation")
	void SetMassMonsterShadowsEnabled(bool bEnabled);

	UFUNCTION(BlueprintPure, Category = "Mass|Monster|Presentation")
	bool IsMassMonsterShadowsEnabled() const { return bMassMonsterShadowsEnabled; }

	static UASMassMonsterPresentationSettingsSubsystem* GetForWorld(const UWorld* World);
	void RegisterShadowCaster(UPrimitiveComponent& Component);
	void UnregisterShadowCaster(UPrimitiveComponent& Component);

private:
	TSet<TWeakObjectPtr<UPrimitiveComponent>> ShadowCasters;
	bool bMassMonsterShadowsEnabled = false;
};
