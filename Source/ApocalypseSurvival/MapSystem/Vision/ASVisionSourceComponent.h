#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "MapSystem/Vision/ASVisionTypes.h"
#include "ASVisionSourceComponent.generated.h"

/**
 * 팀에 시야를 제공한다. 플레이어 캐릭터에 추가하고 추후 시야 장치에도 추가한다.
 * 서버가 대상 가시성을 판정하고 모든 머신이 같은 소스로 팀 안개를 그리므로
 * 런타임 활성 상태 (bVisionActive)를 복제한다.
 * 팀과 기본 반경은 에디터 기본값이며, 실제 반경은 낮과 밤에 따라 부드럽게 전환한다.
 */
UCLASS(ClassGroup = (AS), meta = (BlueprintSpawnableComponent))
class APOCALYPSESURVIVAL_API UASVisionSourceComponent : public UActorComponent
{
	GENERATED_BODY()

public:
	UASVisionSourceComponent();

	UFUNCTION(BlueprintPure, Category = "AS|Vision")
	int32 GetTeamId() const { return TeamId; }

	/** cm 단위 실제 반경. 낮/밤 기본 반경이 각각 0 이하이면 시야 정의의 값을 사용하고, 구역 효과의 시야 배율(UASVisionAttributeSet)을 곱한다. */
	UFUNCTION(BlueprintPure, Category = "AS|Vision")
	float GetVisionRadius(const FASVisionSettings& Settings, float NightAlpha) const;

	/** 구역 배율과 낮·밤을 모두 고려한 이 시야 소스의 최대 반경. */
	float GetMaxVisionRadius(const FASVisionSettings& Settings) const;

	virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;

	/** 서버 전용. 클라이언트가 서버 판정과 같은 시야를 그리도록 복제한다. */
	UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category = "AS|Vision")
	void SetVisionActive(bool bActive);

	/** 활성 상태이고 소유자가 표시되며 사망 태그가 없어야 한다. GAS 액터는 ASC 준비 후 시야를 제공한다. */
	bool IsProvidingVision() const;

protected:
	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;

private:
	float GetBlendedVisionMultiplier(float TargetMultiplier, float BlendSeconds) const;

	// 서버와 클라이언트에서 각 월드 시간으로 배율을 평가한다.
	mutable double VisionMultiplierBlendStartTime = 0.0;
	mutable float VisionMultiplierBlendFrom = 1.0f;
	mutable float VisionMultiplierBlendTarget = 1.0f;
	mutable bool bHasVisionMultiplier = false;

	/** 협동 모드에서 모든 플레이어는 팀 0을 공유한다. UASVisibilityComponent 팀 마스크의 비트 인덱스 (0..7). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Vision", meta = (AllowPrivateAccess = "true", ClampMin = "0", ClampMax = "7"))
	int32 TeamId = 0;

	/** 자체 낮 반경. 0 이하이면 시야 정의의 낮 반경을 사용한다. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Vision", meta = (AllowPrivateAccess = "true", Units = "cm"))
	float DayVisionRadius = 0.0f;

	/** 자체 밤 반경. 0 이하이면 시야 정의의 밤 반경을 사용한다. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Vision", meta = (AllowPrivateAccess = "true", Units = "cm"))
	float NightVisionRadius = 0.0f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Replicated, Category = "Vision", meta = (AllowPrivateAccess = "true"))
	bool bVisionActive = true;

	/**
	 * 서버: 거리에 관계없이 소유자를 모든 클라이언트에 복제해, 각
	 * 팀원이 이 소스의 공유 시야와 맵 위치를 그릴 수 있게 한다.
	 */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Vision", meta = (AllowPrivateAccess = "true"))
	bool bMakeOwnerAlwaysRelevant = true;
};
