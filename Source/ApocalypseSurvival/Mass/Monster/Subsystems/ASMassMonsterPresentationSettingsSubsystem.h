#pragma once

#include "CoreMinimal.h"
#include "Subsystems/GameInstanceSubsystem.h"
#include "ASMassMonsterPresentationSettingsSubsystem.generated.h"

class UPrimitiveComponent;
class UStaticMesh;
class UWorld;

UCLASS(BlueprintType, Config = Game, DefaultConfig)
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
	bool ExcludesFromDynamicIndirectLighting(const UStaticMesh& Mesh) const;
	void RegisterShadowCaster(UPrimitiveComponent& Component);
	void UnregisterShadowCaster(UPrimitiveComponent& Component);

private:
	/** Mass ISM 메시 중 Lumen의 동적 간접광 계산에서 제외할 대상. */
	UPROPERTY(Config)
	TArray<FSoftObjectPath> MeshesExcludedFromDynamicIndirectLighting;

	TSet<TWeakObjectPtr<UPrimitiveComponent>> ShadowCasters;
	bool bMassMonsterShadowsEnabled = true;
};
