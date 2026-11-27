#pragma once

#include "CoreMinimal.h"
#include "Engine/DeveloperSettings.h"
#include "ASMonsterAttackIndicatorSettings.generated.h"

class AASMonsterAttackIndicatorActor;
class UMaterial;
class UMaterialInterface;

USTRUCT()
struct FASMonsterTelegraphMaterialPair
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, Category = "Overlay")
	TSoftObjectPtr<UMaterial> SourceMaterial;

	UPROPERTY(EditAnywhere, Category = "Overlay")
	TSoftObjectPtr<UMaterialInterface> OverlayMaterial;
};

UCLASS(Config = Game, DefaultConfig, meta = (DisplayName = "Monster Attack Indicators"))
class APOCALYPSESURVIVAL_API UASMonsterAttackIndicatorSettings : public UDeveloperSettings
{
	GENERATED_BODY()

public:
	/** Supplies materials for shapes that an indicator does not override in its own Blueprint. */
	UPROPERTY(Config, EditAnywhere, Category = "Defaults", meta = (AllowAbstract = "false"))
	TSoftClassPtr<AASMonsterAttackIndicatorActor> DefaultIndicatorClass;

	UPROPERTY(Config, EditAnywhere, Category = "Overlay", meta = (TitleProperty = "SourceMaterial"))
	TArray<FASMonsterTelegraphMaterialPair> OverlayMaterials;

	UPROPERTY(Config, EditAnywhere, Category = "Overlay")
	int16 OverlaySortPriority;

	UPROPERTY(Config, EditAnywhere, Category = "Overlay", meta = (ClampMin = "0.0", Units = "cm"))
	float OverlayGroundOffset;

	/** 기존 맵에서 TelegraphGround 채널과 동일하게 취급할 바닥 Static Mesh 패키지 경로 접두사. */
	UPROPERTY(Config, EditAnywhere, Category = "Ground Projection")
	TArray<FString> GroundMeshPackagePrefixes;
};
