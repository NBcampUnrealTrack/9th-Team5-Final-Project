#pragma once

#include "CoreMinimal.h"
#include "Characters/Enemy/Data/ASMonsterVisualTypes.h"
#include "Components/ActorComponent.h"
#include "ASMonsterHitPresentationComponent.generated.h"

class UMaterialInstanceDynamic;
class USkeletalMeshComponent;

/**
 * Actor 기반 몬스터의 본체 피격 플래시와 아웃라인 색상 전환을 로컬에서 관리한다.
 * 피해 판정이나 복제는 소유하지 않고 AASMonsterCharacter가 전달한 Health 감소만 표현한다.
 */
UCLASS(ClassGroup = (AS))
class APOCALYPSESURVIVAL_API UASMonsterHitPresentationComponent : public UActorComponent
{
    GENERATED_BODY()

public:
    UASMonsterHitPresentationComponent();

    /** 모든 머신에서 호출한다. Dedicated Server와 비활성 설정에서는 렌더링 객체를 만들지 않는다. */
    void Initialize(USkeletalMeshComponent* InBodyMesh,
        const FASMonsterHitPresentationDefinition& InDefinition);

    /** 실제 Health가 감소했을 때 호출한다. 진행 중이면 마지막 피해 시점부터 지속 시간을 다시 센다. */
    void PlayDamageFlash();

    /** Plays the flash for an explicit duration and intensity scale. */
    void PlayDamageFlash(float DurationOverride, float IntensityScale);

    /** 타이머와 런타임 렌더링 객체를 안전하게 정리한다. 여러 번 호출해도 안전하다. */
    void ShutdownPresentation();

protected:
    virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;

private:
    bool CanCreatePresentation() const;
    void CreateMaterialInstances();
    void CreateOutlineMesh();
    void ApplyNormalVisualState();
    void ApplyHitVisualState();
    void StopDamageFlash();
    void RefreshOwnerVisibility() const;

    UPROPERTY(Transient)
    TObjectPtr<USkeletalMeshComponent> BodyMesh;

    UPROPERTY(Transient)
    TObjectPtr<USkeletalMeshComponent> OutlineMesh;

    UPROPERTY(Transient)
    TObjectPtr<UMaterialInstanceDynamic> HitFlashMaterialInstance;

    UPROPERTY(Transient)
    TObjectPtr<UMaterialInstanceDynamic> OutlineMaterialInstance;

    UPROPERTY(Transient)
    FASMonsterHitPresentationDefinition Definition;

    FTimerHandle HitFlashTimerHandle;
    float ActiveFlashIntensityScale = 1.0f;
    bool bInitialized = false;
    bool bFlashActive = false;
};
