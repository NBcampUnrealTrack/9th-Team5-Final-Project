#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "Characters/Enemy/Data/ASMonsterDefinition.h"
#include "ASMonsterAttackIndicatorActor.generated.h"

class USceneComponent;
class UDecalComponent;
class UMaterialInterface;
class UMaterialInstanceDynamic;
class UASMonsterTelegraphMeshComponent;
class UNiagaraSystem;

/** 공격 직전 위험 범위를 표현하는 형태. 실제 피해 판정에는 사용하지 않는다. */
UENUM(BlueprintType)
enum class EASMonsterAttackIndicatorShape : uint8
{
    Circle,
    Rectangle,
    Sector,
    Ring
};

/**
 * 서버 Ability가 생성하는 복제형 선딜 인디케이터.
 * 시작 시각과 크기만 복제하고, 각 클라이언트가 서버 시간을 기준으로 진행률을 계산한다.
 * 지면 표시와 Shape별 Material 선택, 크기, 진행률을 이 Actor가 직접 관리한다.
 * Blueprint 이벤트는 추가 연출이 필요한 프로젝트 호환용 확장 지점으로만 남긴다.
 */
UCLASS(Blueprintable)
class APOCALYPSESURVIVAL_API AASMonsterAttackIndicatorActor : public AActor
{
    GENERATED_BODY()

public:
    AASMonsterAttackIndicatorActor();

    virtual void PreRegisterAllComponents() override;
    virtual void BeginPlay() override;
    virtual void Tick(float DeltaSeconds) override;
    virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;

    /** FinishSpawning 전에 서버가 한 번 호출한다. */
    void InitializeIndicator(EASMonsterAttackIndicatorShape InShape, float InRadius, float InLength, float InWidth,
        float InDuration, float InAngleDegrees = 0.0f, float InInnerRadius = 0.0f);

    /** Ends a server-owned telegraph and plays its optional impact at the same position. */
    void FinishWithImpact(UNiagaraSystem* ImpactVFX, TSubclassOf<AActor> ImpactVFXActorClass,
        float Scale, float ImpactVFXActorLifetime);

    /** Blueprint 능력이 이미 스폰된 인디케이터를 사각형 레인으로 초기화할 때 쓴다. 서버 전용. */
    UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category = "Enemy|Indicator")
    void InitializeRectangleIndicator(float InLength, float InWidth, float InDuration);

    // --- [추가 완료] 패턴 기반 장판 초기화 및 데미지 실행 함수 ---
    void InitializeTelegraph(const FASMonsterAttackPattern& Pattern, AActor* MonsterOwner);
    void ApplyDamageAndExecute(const FASMonsterAttackPattern& Pattern, AActor* MonsterOwner);

    UFUNCTION(BlueprintPure, Category = "Enemy|Indicator")
    float GetProgress() const;

    UFUNCTION(BlueprintPure, Category = "Enemy|Indicator")
    EASMonsterAttackIndicatorShape GetShape() const { return Shape; }

    UFUNCTION(BlueprintPure, Category = "Enemy|Indicator")
    float GetRadius() const { return Radius; }

    UFUNCTION(BlueprintPure, Category = "Enemy|Indicator")
    float GetLength() const { return Length; }

    UFUNCTION(BlueprintPure, Category = "Enemy|Indicator")
    float GetWidth() const { return Width; }

    UFUNCTION(BlueprintPure, Category = "Enemy|Indicator")
    float GetDuration() const { return Duration; }

    /** Sector 인디케이터의 전체 각도. Circle/Rectangle일 때는 0이다. */
    UFUNCTION(BlueprintPure, Category = "Enemy|Indicator")
    float GetAngleDegrees() const { return AngleDegrees; }

    /** Ring 인디케이터의 내곽 반경. 다른 Shape에서는 0이다. */
    UFUNCTION(BlueprintPure, Category = "Enemy|Indicator")
    float GetInnerRadius() const { return InnerRadius; }

protected:
    /** All monster indicators use this border thickness in world centimetres. */
    UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Enemy|Indicator|Style", meta = (ClampMin = "1.0"))
    float WorldBorderWidth = 18.0f;

    /** Anti-aliasing softness expressed in world centimetres, not UV scale. */
    UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Enemy|Indicator|Style", meta = (ClampMin = "0.1"))
    float WorldEdgeSoftness = 3.0f;

    /** Ground decal projection depth in world centimetres. */
    UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Enemy|Indicator|Style", meta = (ClampMin = "1.0"))
    float ProjectionDepth = 8.0f;

    /** Height above the actor used to begin the floor-only projection trace. */
    UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Enemy|Indicator|Ground Projection", meta = (ClampMin = "0.0", Units = "cm"))
    float GroundTraceStartHeight = 500.0f;

    /** Distance searched below the actor for a WorldStatic floor. */
    UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Enemy|Indicator|Ground Projection", meta = (ClampMin = "1.0", Units = "cm"))
    float GroundTraceDepth = 3000.0f;

    /** Only this much of the decal projection volume is allowed above the floor. */
    UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Enemy|Indicator|Ground Projection", meta = (ClampMin = "0.0", Units = "cm"))
    float GroundSurfaceAllowance = 2.0f;

    UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Enemy|Indicator|Material")
    TObjectPtr<UMaterialInterface> CircleMaterial;

    UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Enemy|Indicator|Material")
    TObjectPtr<UMaterialInterface> RectangleMaterial;

    UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Enemy|Indicator|Material")
    TObjectPtr<UMaterialInterface> SectorMaterial;

    UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Enemy|Indicator|Material")
    TObjectPtr<UMaterialInterface> RingMaterial;

    /** Blueprint에서 Mesh/Decal/Niagara의 모양과 크기를 초기화한다. */
    UFUNCTION(BlueprintImplementableEvent, Category = "Enemy|Indicator")
    void BP_OnIndicatorInitialized();

    /** Blueprint에서 Material Parameter 등의 진행률을 갱신한다. */
    UFUNCTION(BlueprintImplementableEvent, Category = "Enemy|Indicator")
    void BP_OnIndicatorProgress(float Progress);

private:
    UFUNCTION(NetMulticast, Reliable)
    void MulticastFinishWithImpact(UNiagaraSystem* ImpactVFX, TSubclassOf<AActor> ImpactVFXActorClass,
        float Scale, float ImpactVFXActorLifetime);

    UFUNCTION()
    void OnRep_IndicatorConfig();

    void NotifyIndicatorInitialized();
    UMaterialInterface* GetShapeMaterial(EASMonsterAttackIndicatorShape InShape) const;
    void ConfigureCommonIndicatorVisual();
    void TryShowIndicatorVisual();
    void HideIndicatorVisual();
    void UpdateCommonIndicatorProgress(float Progress);
    void ApplyCommonIndicatorMaterialParameters();
    float GetMaterialReferenceExtent() const;
    float GetSynchronizedWorldTime() const;

    UPROPERTY(VisibleAnywhere, Category = "Components")
    TObjectPtr<USceneComponent> SceneRoot;

    UPROPERTY(VisibleAnywhere, Category = "Components")
    TObjectPtr<UDecalComponent> IndicatorDecal;

    UPROPERTY(VisibleAnywhere, Category = "Components")
    TObjectPtr<UASMonsterTelegraphMeshComponent> TelegraphMesh;

    UPROPERTY(Transient)
    TObjectPtr<UMaterialInstanceDynamic> IndicatorMID;

    UPROPERTY(ReplicatedUsing = OnRep_IndicatorConfig)
    EASMonsterAttackIndicatorShape Shape = EASMonsterAttackIndicatorShape::Circle;

    UPROPERTY(ReplicatedUsing = OnRep_IndicatorConfig)
    float Radius = 0.0f;

    UPROPERTY(ReplicatedUsing = OnRep_IndicatorConfig)
    float Length = 0.0f;

    UPROPERTY(ReplicatedUsing = OnRep_IndicatorConfig)
    float Width = 0.0f;

    UPROPERTY(ReplicatedUsing = OnRep_IndicatorConfig)
    float Duration = 0.0f;

    UPROPERTY(ReplicatedUsing = OnRep_IndicatorConfig)
    float AngleDegrees = 0.0f;

    UPROPERTY(ReplicatedUsing = OnRep_IndicatorConfig)
    float InnerRadius = 0.0f;

    UPROPERTY(ReplicatedUsing = OnRep_IndicatorConfig)
    float StartServerTime = 0.0f;

    bool bIndicatorInitialized = false;
    bool bImpactFinished = false;
};
