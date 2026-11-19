#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "ASBossSpiderCeilingWebTether.generated.h"

class ACharacter;
class USceneComponent;
class USplineMeshComponent;

/**
 * 보스의 꼬리 소켓과 천장 앵커를 연결하는 순수 연출용 거미줄이다.
 * 서버에서 한 번 생성하고, 복제된 보스/앵커 정보를 각 클라이언트에서 갱신한다.
 */
UCLASS(Blueprintable)
class APOCALYPSESURVIVAL_API AASBossSpiderCeilingWebTether : public AActor
{
    GENERATED_BODY()

public:
    AASBossSpiderCeilingWebTether();

    void InitializeTether(ACharacter* InBossCharacter, const FVector& InCeilingAnchor);

protected:
    virtual void BeginPlay() override;
    virtual void Tick(float DeltaSeconds) override;
    virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;

private:
    UFUNCTION()
    void OnRep_TetherData();

    void UpdateWebStrand();

    UPROPERTY(VisibleAnywhere, Category = "Components")
    TObjectPtr<USceneComponent> SceneRoot;

    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Components", meta = (AllowPrivateAccess = "true"))
    TObjectPtr<USplineMeshComponent> WebStrand;

    UPROPERTY(ReplicatedUsing = OnRep_TetherData)
    TObjectPtr<ACharacter> BossCharacter;

    UPROPERTY(ReplicatedUsing = OnRep_TetherData)
    FVector CeilingAnchor = FVector::ZeroVector;
};
