#pragma once

#include "CoreMinimal.h"
#include "ASMonsterVisualTypes.generated.h"

class UMaterialInterface;

/** Actor 기반 몬스터의 피격 플래시와 상시 아웃라인 설정. */
USTRUCT(BlueprintType)
struct APOCALYPSESURVIVAL_API FASMonsterHitPresentationDefinition
{
    GENERATED_BODY()

    /** 꺼져 있으면 시각 컴포넌트가 런타임 렌더링 객체를 만들지 않는다. */
    UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Hit Presentation")
    bool bEnabled = false;

    /** 피격 중 본체 Mesh의 Overlay Material로 사용할 Unlit Translucent 머티리얼. */
    UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Hit Presentation",
        meta = (EditCondition = "bEnabled", EditConditionHides))
    TObjectPtr<UMaterialInterface> HitFlashOverlayMaterial;

    /** 본체와 같은 포즈를 사용하는 Inverted Hull 프록시에 적용할 머티리얼. */
    UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Hit Presentation",
        meta = (EditCondition = "bEnabled", EditConditionHides))
    TObjectPtr<UMaterialInterface> OutlineMaterial;

    /** 마지막 피해 이후 흰색 플래시를 유지할 시간. */
    UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Hit Presentation",
        meta = (EditCondition = "bEnabled", EditConditionHides, ClampMin = "0.01", Units = "s"))
    float FlashDuration = 0.12f;

    /** Outline 머티리얼의 OutlineWidth 파라미터에 전달할 월드 공간 확장 폭. */
    UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Hit Presentation",
        meta = (EditCondition = "bEnabled", EditConditionHides, ClampMin = "0.0", Units = "cm"))
    float OutlineWidth = 2.0f;

    UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Hit Presentation",
        meta = (EditCondition = "bEnabled", EditConditionHides))
    FLinearColor NormalOutlineColor = FLinearColor::Black;

    UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Hit Presentation",
        meta = (EditCondition = "bEnabled", EditConditionHides))
    FLinearColor HitOutlineColor = FLinearColor::White;

    UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Hit Presentation",
        meta = (EditCondition = "bEnabled", EditConditionHides, ClampMin = "0.0"))
    float NormalOutlineEmissiveStrength = 1.0f;

    UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Hit Presentation",
        meta = (EditCondition = "bEnabled", EditConditionHides, ClampMin = "0.0"))
    float HitOutlineEmissiveStrength = 2.5f;
};
