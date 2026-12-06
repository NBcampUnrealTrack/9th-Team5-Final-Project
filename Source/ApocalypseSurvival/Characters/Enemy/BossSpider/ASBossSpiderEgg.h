#pragma once

#include "CoreMinimal.h"
#include "Characters/Enemy/ASMonsterCharacter.h"
#include "Characters/Enemy/Data/ASBossSpiderPatternSet.h"
#include "UObject/SoftObjectPtr.h"
#include "ASBossSpiderEgg.generated.h"

class UNiagaraSystem;
class USplineMeshComponent;

UENUM(BlueprintType)
enum class EASBossSpiderEggState : uint8
{
    Descending,
    Incubating,
    Hatched,
    Expired
};

/**
 * 보스 알의 서버 Gameplay 수명주기다. BP 자식은 Mesh, 균열, 부화 연출만 구현한다.
 * 체력과 피격/사망은 AASMonsterCharacter의 공통 경로를 그대로 사용한다.
 */
UCLASS(Abstract, Blueprintable, Config = Game, DefaultConfig)
class APOCALYPSESURVIVAL_API AASBossSpiderEgg : public AASMonsterCharacter
{
    GENERATED_BODY()

public:
    AASBossSpiderEgg();

    static void GatherHatchlingPreloadPaths(TSet<FSoftObjectPath>& OutPaths);
    void InitializeEgg(AASMonsterCharacter* InBossMonster, const FASBossSpiderEggSummonConfig& InConfig);

    UFUNCTION(BlueprintPure, Category = "Boss Spider|Egg")
    EASBossSpiderEggState GetEggState() const { return EggState; }

    UFUNCTION(BlueprintPure, Category = "Boss Spider|Egg")
    float GetHatchEndServerTime() const { return HatchEndServerTime; }

    UFUNCTION(BlueprintPure, Category = "Boss Spider|Egg")
    float GetLandingEndServerTime() const { return LandingEndServerTime; }

protected:
    virtual void BeginPlay() override;
    virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;
    virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;
    virtual void HandleDeath() override;

    UFUNCTION(BlueprintImplementableEvent, Category = "Boss Spider|Egg|Cosmetic")
    void OnEggStateChanged(EASBossSpiderEggState NewState);

    UPROPERTY(EditDefaultsOnly, Category = "Boss Spider|Egg|Cosmetic")
    TObjectPtr<UNiagaraSystem> LandingDustSystem;

private:
    UFUNCTION()
    void OnRep_EggState();

    UFUNCTION()
    void OnRep_LandingEndServerTime();

    void LandEgg();
    void HatchEgg();
    void MonitorBossLifetime();
    void ExpireEgg();
    bool SpawnEliteMinion();
    void ReleaseEggActiveTag();
    void SetDescentInvulnerable(bool bInvulnerable);
    void SetEggState(EASBossSpiderEggState NewState);
    void ShowHealthBarAfterLanding();
    void PlayLandingEffects(USplineMeshComponent* WebStrand, const FVector& WebAnchor);
    /** 상태가 바뀐 모든 머신에서 한 번씩 알 소리를 낸다(하강 · 착지 · 부화 대기 Loop · 균열 · 부화 · 파괴). */
    void UpdateEggAudio();

    UPROPERTY(ReplicatedUsing = OnRep_EggState)
    EASBossSpiderEggState EggState = EASBossSpiderEggState::Descending;

    UPROPERTY(ReplicatedUsing = OnRep_LandingEndServerTime)
    float LandingEndServerTime = 0.0f;

    UPROPERTY(Replicated)
    float HatchEndServerTime = 0.0f;

    /** 서버가 부화할 때 같은 확률로 고르는 엘리트 클래스 후보들이다. */
    UPROPERTY(GlobalConfig)
    TArray<TSoftClassPtr<AASMonsterCharacter>> HatchlingClasses;

    FASBossSpiderEggSummonConfig ActiveConfig;
    TWeakObjectPtr<AASMonsterCharacter> BossMonster;
    FTimerHandle LandingTimerHandle;
    FTimerHandle LandingWebTimerHandle;
    FTimerHandle HatchTimerHandle;
    FTimerHandle BossMonitorTimerHandle;
    FTimerHandle HealthBarRevealTimerHandle;
    float ObservedDescentEndServerTime = 0.0f;
    /** 마지막으로 소리를 낸 상태. 같은 상태의 OnRep가 다시 와도 소리를 겹치지 않는다. */
    TOptional<EASBossSpiderEggState> LastAudioEggState;
    bool bInitialized = false;
    bool bHatchStarted = false;
	bool bEggActiveTagRegistered = false;
    bool bDescentInvulnerable = false;
};
