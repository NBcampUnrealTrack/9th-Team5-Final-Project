#pragma once

#include "CoreMinimal.h"
#include "Engine/NetSerialization.h"
#include "GameFramework/Actor.h"
#include "MapSystem/Zone/Effects/ASZoneEffectDefinition.h"
#include "ASZoneStrikeMarker.generated.h"

class UDecalComponent;
class UMaterialInstanceDynamic;
class UMaterialInterface;
class UNiagaraComponent;
class UNiagaraSystem;
class UPointLightComponent;
class USoundBase;
struct FStreamableHandle;

/** 서버가 정한 위치와 시각에 맞춰 낙뢰를 예고한다. */
UCLASS(Blueprintable)
class APOCALYPSESURVIVAL_API AASZoneStrikeMarker : public AActor
{
	GENERATED_BODY()

public:
	AASZoneStrikeMarker();
	void InitializeMarker(double Start, double Strike, const FASZoneStrikeSettings& Settings);
	const FASZoneStrikeSettings& GetStrikeSettings() const { return StrikeSettings; }
	virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;

	UFUNCTION(NetMulticast, Reliable)
	void MulticastStrike(const TArray<FVector_NetQuantize>& PlayerHitLocations);

protected:
	UPROPERTY(EditDefaultsOnly, Category = "Zone Strike")
	TObjectPtr<UMaterialInterface> RingMaterial;

	UPROPERTY(EditDefaultsOnly, Category = "Zone Strike", meta = (ClampMin = "0.0"))
	float FlashSeconds = 0.35f;

	/** 낙뢰 이펙트를 남겨 두는 시간. 반복하는 FAB 이펙트도 이 시간 뒤에 바로 끈다. */
	UPROPERTY(EditDefaultsOnly, Category = "Zone Strike", meta = (ClampMin = "0.0"))
	float StrikeVFXSeconds = 0.4f;

	/** 포인트 라이트의 타격 순간 광량(루멘). */
	UPROPERTY(EditDefaultsOnly, Category = "Zone Strike", meta = (ClampMin = "0.0"))
	float FlashLightIntensity = 80000.0f;

	UPROPERTY(EditDefaultsOnly, Category = "Zone Strike", meta = (ClampMin = "0.0"))
	float FlashLightRadiusScale = 4.0f;

	UPROPERTY(EditDefaultsOnly, Category = "Zone Strike")
	FLinearColor FlashLightColor = FLinearColor(0.6f, 0.8f, 1.0f);

	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;
	virtual void Tick(float DeltaSeconds) override;

private:
	void ShowRingDecal();
	void UpdateStrikeFlash(double ElapsedSeconds);

	/** 예고할 때의 반경과 효과를 타격까지 서버에 보관한다. */
	UPROPERTY(Transient)
	FASZoneStrikeSettings StrikeSettings;

	UPROPERTY(VisibleAnywhere, Category = "Zone Strike")
	TObjectPtr<UDecalComponent> Decal;

	UPROPERTY(VisibleAnywhere, Category = "Zone Strike")
	TObjectPtr<UPointLightComponent> FlashLight;

	UPROPERTY(Transient)
	TObjectPtr<UNiagaraComponent> StrikeVFXComponent;

	UPROPERTY(Transient)
	TObjectPtr<UMaterialInstanceDynamic> RingMID;

	UPROPERTY(Replicated)
	double StartServerTime = 0.0;

	UPROPERTY(Replicated)
	double StrikeServerTime = 0.0;

	UPROPERTY(Replicated)
	float Radius = 0.0f;

	/** 예고하는 동안 클라이언트가 미리 불러 두고, 타격 때는 불러 둔 것만 재생한다. */
	UPROPERTY(Replicated)
	TSoftObjectPtr<UNiagaraSystem> StrikeVFX;

	UPROPERTY(Replicated)
	TArray<TSoftObjectPtr<USoundBase>> StrikeSounds;

	UPROPERTY(Replicated)
	TArray<float> StrikeSoundStartSeconds;

	UPROPERTY(Replicated)
	float StrikeVolume = 0.8f;

	UPROPERTY(Replicated)
	TSoftObjectPtr<USoundBase> PlayerHitSound;

	UPROPERTY(Replicated)
	float PlayerHitVolume = 0.7f;

	UPROPERTY(Replicated)
	float StrikeVFXScale = 1.0f;

	/** 마커가 있는 동안 이펙트와 소리를 메모리에 붙잡아 둔다. */
	TSharedPtr<FStreamableHandle> PresentationLoad;

	double FlashStartTime = -1.0;
};
