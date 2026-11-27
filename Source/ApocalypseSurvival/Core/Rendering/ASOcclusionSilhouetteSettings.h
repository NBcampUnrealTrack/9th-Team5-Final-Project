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
	 * 파라미터 AllyColor, EnemyColor, Opacity, DepthBias, FarGap, SmallWidth, SmallThickness 를 받아야 한다.
	 * 스텐실 값은 UASOcclusionSilhouetteSubsystem 의 상수와 같아야 한다 (1 = 아군, 2 = 적). 그 밖에 PixelRule, HiddenSphere0~7 을 받는다.
	 * 머티리얼은 Saved/Scripts/make_silhouette_mat.py 로 만든다 (에디터를 끄고 헤드리스로 실행).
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

	/**
	 * 켜면 건물이나 높은 담처럼 큰 물체에 가려졌을 때만 실루엣이 나온다. 가로등, 전선, 울타리, 차, 풀, 표지판 같은
	 * 작은 물체 뒤에서는 나오지 않는다. 끄면 무엇에 가려지든 나온다 (예전 방식).
	 * 실행 중에는 as.OcclusionSilhouette.SmallOccluders 0/1 로도 바꾼다 (0 = 작은 물체 무시, 1 = 예전 방식).
	 *
	 * 규칙은 둘이다.
	 *  1. 몸 판정 ("Large Occluders"): 캐릭터마다 몸에서 카메라로 선을 그어, 몸 폭 전체가 가슴 높이까지 가려졌는지 본다.
	 *     가려졌으면 그 캐릭터의 가려진 부분을 모두 칠한다 (건물 안, 벽 바로 뒤). 선은 충돌에 걸린다.
	 *  2. 높이 판정 ("Far Occluders"): 1 에 들지 않은 캐릭터는 화면의 픽셀마다 본다. 가리는 면이 몸의 그 부분보다 훨씬 위에 있고
	 *     가늘지 않을 때만 칠한다 (건물 모서리, 처마, 나무 잎, 충돌이 없는 지붕). 차, 울타리, 풀처럼 낮은 것과
	 *     가로등, 전봇대처럼 가는 것은 칠하지 않는다.
	 * Mass 몬스터는 한 메시의 모든 개체가 같은 스텐실 값을 써서 개체별로 판정할 수 없다. 그래서 2 번만 쓴다.
	 */
	UPROPERTY(Config, EditAnywhere, Category = "Silhouette")
	bool bIgnoreSmallOccluders = true;

	/**
	 * (몸 판정) 캐릭터를 '큰 물체에 가려졌다'고 보려면 몸 폭 전체가 가려진 높이가 몇 군데여야 하는지 (무릎, 골반, 가슴, 머리 네 군데 중).
	 * 3 이면 가슴 높이까지 가려져야 한다 (차나 낮은 울타리 뒤는 들지 않는다). 4 면 머리까지 다 가려져야 한다.
	 */
	UPROPERTY(Config, EditAnywhere, Category = "Silhouette|Large Occluders", meta = (ClampMin = "1", ClampMax = "4"))
	int32 HiddenBodyRows = 3;

	/**
	 * (몸 판정) 몸 폭으로 보는 너비 (캡슐 반지름에 곱하는 값). 가운데와 양옆 이만큼 떨어진 곳이 모두 가려져야 그 높이가 가려진 것이다.
	 * 줄이면 좁은 기둥 뒤에서도 판정에 들고, 1 에 가까우면 몸보다 넓은 물체 뒤에서만 든다.
	 */
	UPROPERTY(Config, EditAnywhere, Category = "Silhouette|Large Occluders", meta = (ClampMin = "0.1", ClampMax = "1.0"))
	float BodyWidthScale = 0.85f;

	/**
	 * (높이 판정) 가리는 면이 몸의 그 부분보다 이 거리(cm) 이상 카메라 쪽에 있어야 가린 것으로 본다.
	 * 내려다보는 화면이라 이 거리의 0.8 배쯤이 높이 차이다. 200 이면 몸의 그 부분보다 1.6 m 넘게 위에 있는 면만 가린 것이 된다.
	 * 차(1.5 m)와 풀은 들지 않고, 사람 키를 넘는 담, 건물, 나무 잎은 든다. 키우면 자잘한 실루엣이 더 줄지만,
	 * 낮은 나무나 담 뒤에서 캐릭터가 실루엣 없이 가려지는 일이 늘어난다 (Map_Ruins3 에서 잰 값은 sil_depth_eval.py 의 출력 참고).
	 */
	UPROPERTY(Config, EditAnywhere, Category = "Silhouette|Far Occluders", meta = (ClampMin = "0.0", Units = "cm"))
	float FarOccluderGap = 200.0f;

	/** (높이 판정) 화면에서 좌우 폭이 이보다 좁은 물체는 가린 것으로 보지 않는다 (가로등 기둥과 등, 나무 줄기, 표지판). 캐릭터가 있는 거리에서 잰 폭이다. */
	UPROPERTY(Config, EditAnywhere, Category = "Silhouette|Far Occluders", meta = (ClampMin = "0.0", Units = "cm"))
	float SmallOccluderWidth = 200.0f;

	/** (높이 판정) 화면에서 이보다 얇게 보이는 물체는 가린 것으로 보지 않는다 (전선, 나뭇가지, 난간). */
	UPROPERTY(Config, EditAnywhere, Category = "Silhouette|Far Occluders", meta = (ClampMin = "0.0", Units = "cm"))
	float SmallOccluderThickness = 90.0f;

	/**
	 * 실루엣 대상 메시를 다시 찾고, 캐릭터가 큰 물체에 가려졌는지(몸 판정) 다시 보는 간격.
	 * 외형 메시와 무기는 나중에 붙으므로 주기적으로 다시 찾는다. 길게 잡으면 건물 뒤로 들어갔을 때 실루엣이 그만큼 늦게 뜬다.
	 */
	UPROPERTY(Config, EditAnywhere, Category = "Silhouette", meta = (ClampMin = "0.05", Units = "s"))
	float ScanInterval = 0.1f;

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
