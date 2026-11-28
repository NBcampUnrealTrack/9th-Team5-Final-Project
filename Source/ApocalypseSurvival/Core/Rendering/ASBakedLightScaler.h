#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "ASBakedLightScaler.generated.h"

class ADirectionalLight;
class APostProcessVolume;
class UDirectionalLightComponent;

/**
 * 구운 조명(라이트맵)과 리플렉션 캡처의 밝기·색을 태양을 따라가게 한다.
 *
 * 조명을 구운 맵에서 튕긴 빛과 캡처 사진은 구운 순간의 태양 밝기로 고정된다. 이 게임의 낮밤은
 * 태양의 방향은 그대로 두고 세기와 색만 바꾸므로, 밤의 구운 빛은 낮의 구운 빛에 일정한 배율을
 * 곱한 것과 같다. 그래서 두 벌을 굽지 않고, 지금 태양 값과 구울 때 태양 값의 비율을 후처리 설정
 * (Indirect Lighting Color / Intensity)에 매 프레임 써 넣는다. 엔진은 이 값을 라이트맵과
 * 리플렉션 캡처에 곱한다.
 *
 * 낮밤 조명 액터가 태양을 어떻게 바꾸든(전환 시간, 값) 그대로 따라가므로 그쪽은 고칠 필요가 없다.
 * 맵에 놓은 인스턴스에서만 동작하므로, 놓지 않은 맵에는 영향이 없다.
 */
UCLASS()
class APOCALYPSESURVIVAL_API AASBakedLightScaler : public AActor
{
	GENERATED_BODY()

public:
	AASBakedLightScaler();

	virtual void Tick(float DeltaSeconds) override;

protected:
	virtual void BeginPlay() override;

	/** 값을 써 넣을 후처리 볼륨. 맵 전체에 걸리는(Infinite Extent) 볼륨이어야 한다. */
	UPROPERTY(EditAnywhere, Category = "Baked Lighting")
	TObjectPtr<APostProcessVolume> TargetVolume;

	/** 따라갈 태양. 비워 두면 월드에서 처음 찾은 디렉셔널 라이트를 쓴다. */
	UPROPERTY(EditAnywhere, Category = "Baked Lighting")
	TObjectPtr<ADirectionalLight> Sun;

	/** 조명을 구울 때의 태양 세기. 지금 세기가 이 값과 같으면 배율은 1 이다. 다시 구우면 이 값도 맞춘다. */
	UPROPERTY(EditAnywhere, Category = "Baked Lighting", meta = (ClampMin = "0.01"))
	float BakedSunIntensity = 6.0f;

	/** 조명을 구울 때의 태양 색. */
	UPROPERTY(EditAnywhere, Category = "Baked Lighting")
	FLinearColor BakedSunColor = FLinearColor::White;

private:
	void Apply(bool bForce);

	TWeakObjectPtr<UDirectionalLightComponent> SunComponent;

	/** 볼륨에 원래 들어 있던 값. 배율은 여기에 곱한다. */
	FLinearColor BaseColor = FLinearColor::White;
	float BaseIntensity = 1.0f;

	FLinearColor LastScale = FLinearColor(-1.0f, -1.0f, -1.0f, 1.0f);
};
