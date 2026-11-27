#pragma once

#include "CoreMinimal.h"
#include "Engine/DeveloperSettings.h"
#include "ASOcclusionSilhouetteSettings.generated.h"

class UMaterialInterface;

/**
 * 가려진 캐릭터 실루엣 설정 (프로젝트 설정 > Game > Occlusion Silhouette).
 * 실제 동작은 UASOcclusionSilhouetteSubsystem 이 한다.
 */
UCLASS(Config = Game, DefaultConfig, meta = (DisplayName = "Occlusion Silhouette"))
class APOCALYPSESURVIVAL_API UASOcclusionSilhouetteSettings : public UDeveloperSettings
{
	GENERATED_BODY()

public:
	/** 끄면 실루엣을 그리지 않는다. 실행 중에는 콘솔 변수 as.OcclusionSilhouette 0/1 로도 끌 수 있다. */
	UPROPERTY(Config, EditAnywhere, Category = "Silhouette")
	bool bEnabled = true;

	/**
	 * 실루엣을 그리는 포스트 프로세스 머티리얼.
	 * 파라미터 AllyColor, EnemyColor, Opacity, DepthBias 를 받아야 한다.
	 */
	UPROPERTY(Config, EditAnywhere, Category = "Silhouette", meta = (AllowedClasses = "/Script/Engine.MaterialInterface"))
	TSoftObjectPtr<UMaterialInterface> SilhouetteMaterial;

	/** 로컬 플레이어와 같은 팀(자신 포함)의 실루엣 색. */
	UPROPERTY(Config, EditAnywhere, Category = "Silhouette")
	FLinearColor AllyColor = FLinearColor(0.02f, 0.13f, 0.55f, 1.0f);

	/** 다른 팀(몬스터)의 실루엣 색. */
	UPROPERTY(Config, EditAnywhere, Category = "Silhouette")
	FLinearColor EnemyColor = FLinearColor(0.55f, 0.03f, 0.03f, 1.0f);

	/** 실루엣이 뒤의 화면을 덮는 정도. 1 이면 단색으로 완전히 덮는다. */
	UPROPERTY(Config, EditAnywhere, Category = "Silhouette", meta = (ClampMin = "0.0", ClampMax = "1.0"))
	float Opacity = 0.9f;

	/** 캐릭터 앞에 이 거리(cm)보다 가까이 붙은 물체는 가린 것으로 보지 않는다. 발밑 바닥이나 손에 든 무기가 실루엣으로 번지는 것을 막는다. */
	UPROPERTY(Config, EditAnywhere, Category = "Silhouette", meta = (ClampMin = "0.0", Units = "cm"))
	float DepthBias = 30.0f;

	/** 실루엣 대상 메시를 다시 찾는 간격. 외형 메시와 무기는 나중에 붙으므로 주기적으로 다시 찾는다. */
	UPROPERTY(Config, EditAnywhere, Category = "Silhouette", meta = (ClampMin = "0.05", Units = "s"))
	float ScanInterval = 0.25f;

	/** 레벨에서 건물 액터 또는 건물 메시 컴포넌트에 붙이는 태그. */
	UPROPERTY(Config, EditAnywhere, Category = "Indicator Occlusion")
	FName BuildingOccluderTag;

	/** 가림에 포함할 건물 Blueprint 패키지의 접두사. */
	UPROPERTY(Config, EditAnywhere, Category = "Indicator Occlusion")
	TArray<FString> BuildingActorPackagePrefixes;

	/** 레벨에 직접 배치한 건물 메시 패키지의 접두사. */
	UPROPERTY(Config, EditAnywhere, Category = "Indicator Occlusion")
	TArray<FString> BuildingMeshPackagePrefixes;
};
