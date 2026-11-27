#pragma once

#include "CoreMinimal.h"
#include "Subsystems/WorldSubsystem.h"
#include "ASOcclusionSilhouetteSubsystem.generated.h"

class AActor;
class AASCharacterBase;
class APostProcessVolume;
class ULevel;
class UMaterialInstanceDynamic;
class UPrimitiveComponent;
struct FHitResult;

/**
 * 건물, 담장, 나무 같은 것에 가려진 캐릭터를 단색 실루엣으로 보여 준다 (이터널 리턴과 같은 표시).
 *
 * 방법: 캐릭터 메시를 Custom Depth 에 그리고 스텐실 값으로 편을 표시한다. 포스트 프로세스 머티리얼이
 * 화면의 깊이와 비교해서, 캐릭터가 다른 물체 뒤에 있는 픽셀만 팀 색으로 칠한다.
 *
 * 큰 물체만 (2026-11-27): 가로등, 전선, 울타리, 차 같은 작은 물체에도 실루엣이 떠서 지저분했다. 규칙 둘로 거른다.
 *  1. 몸 판정 (IsHiddenByLargeOccluder): 캐릭터마다 몸에서 카메라로 선을 그어, 몸 폭 전체가 가슴 높이까지 가려졌는지 본다.
 *     가려진 캐릭터의 자리(캡슐 중심과 반지름)를 머티리얼에 넘기고 (HiddenSphere0~7, 매 프레임 갱신), 머티리얼은 그 안에 든
 *     캐릭터 픽셀이 가려져 있으면 모두 칠한다 (벽에 바짝 붙어 있어도, 건물 안에 있어도).
 *  2. 높이 판정 (머티리얼): 그 밖의 캐릭터 픽셀은, 가리는 면이 몸의 그 부분보다 훨씬 위에 있고 가늘지 않을 때만 칠한다.
 *     건물 모서리, 처마, 나무 잎, 충돌이 없는 지붕에 일부만 가려졌을 때가 여기에 든다.
 *     차, 울타리, 풀처럼 낮은 것과 가로등, 전봇대, 표지판처럼 가는 것은 칠하지 않는다.
 * Mass 몬스터(인스턴스 메시와 가까이 있을 때의 스켈레탈 표시 액터)는 캡슐이 없어 몸 판정을 하지 않고 2 번 규칙만 쓴다.
 *
 * 두 규칙의 기준은 Map_Ruins3 전체를 칸별로 재서 정했다 (Saved/Scripts/sil_depth_eval.py, 결과는 그 스크립트의 출력 참고).
 *
 * 스텐실 값은 아군 1, 적 2 둘뿐이다. 몬스터 예고선(인디케이터) 재질이 캐릭터에 가려지는 판정에 이 두 값을 그대로 읽으므로
 * (SetIndicatorOcclusionParameters, 재질은 값 세 개까지만 본다) 몸 판정 결과를 스텐실 값으로 나누지 않고 위치로 넘긴다.
 * 같은 이유로 실루엣 표시를 꺼도 스텐실은 계속 건다.
 *
 * - 화면 표시만 바꾼다. 각 머신이 자기 화면에서만 처리하고 복제하지 않는다.
 * - 시야 밖의 적은 시야 시스템이 메시를 숨기므로 실루엣도 나오지 않는다.
 * - 프로젝트 설정 r.CustomDepth=3 (스텐실 포함)이 필요하다. DefaultEngine.ini 에 들어 있다.
 * - 수치와 머티리얼은 UASOcclusionSilhouetteSettings 에서 바꾼다.
 */
UCLASS()
class APOCALYPSESURVIVAL_API UASOcclusionSilhouetteSubsystem : public UTickableWorldSubsystem
{
	GENERATED_BODY()

public:
	/** 포스트 프로세스 머티리얼이 읽는 스텐실 값. 머티리얼(M_OcclusionSilhouette)의 값과 같아야 한다. */
	static constexpr int32 AllyStencil = 1;
	static constexpr int32 EnemyStencil = 2;

	static void SetIndicatorOcclusionParameters(UMaterialInstanceDynamic& Material);
	static void ExcludeVisualEffect(UPrimitiveComponent& Component);

	virtual bool ShouldCreateSubsystem(UObject* Outer) const override;
	virtual void OnWorldBeginPlay(UWorld& InWorld) override;
	virtual void Deinitialize() override;
	virtual void Tick(float DeltaTime) override;
	virtual TStatId GetStatId() const override { RETURN_QUICK_DECLARE_CYCLE_STAT(UASOcclusionSilhouetteSubsystem, STATGROUP_Tickables); }

	/** 지금 실루엣 대상으로 표시해 둔 메시 수 (디버그용). */
	int32 GetMarkedComponentCount() const { return MarkedComponents.Num(); }

	/** 게임 스레드에서 인디케이터 깊이 패스에 넘길 환경 메시 목록을 반환한다. */
	const TArray<TWeakObjectPtr<UPrimitiveComponent>>& GetIndicatorOccluders();

	/**
	 * (검사용) 캡슐이 이 자리에, 카메라가 저 자리에 있다고 할 때 몸 폭 전체가 가려진 높이의 수 (0~4). 월드에 이 서브시스템이 없으면 -1.
	 * 맵을 칸별로 훑어 규칙을 확인하는 스크립트(Saved/Scripts/gp_sil_probe.py)가 부른다. 게임 로직에서는 쓰지 않는다.
	 */
	UFUNCTION(BlueprintCallable, Category = "Occlusion Silhouette|Debug", meta = (WorldContext = "WorldContextObject"))
	static int32 DebugCountHiddenRows(const UObject* WorldContextObject, FVector CapsuleCenter, float CapsuleHalfHeight,
		float CapsuleRadius, FVector CameraLocation);

private:
	struct FCustomDepthState
	{
		int32 OriginalStencil;
		bool bOriginallyEnabled;
		int32 AssignedStencil;
	};

	bool IsFeatureEnabled() const;

	/** 포스트 프로세스 볼륨과 머티리얼을 만들고 설정 값을 넣는다. 준비되면 true. */
	bool EnsurePostProcess();
	void RemovePostProcess();

	/** 캐릭터와 Mass 몬스터의 메시에 Custom Depth 와 스텐실 값을 건다. */
	void RefreshTargets();
	void MarkActor(AActor* Actor, int32 StencilValue, TSet<TWeakObjectPtr<UPrimitiveComponent>>& OutSeen);
	void MarkComponent(UPrimitiveComponent* Component, int32 StencilValue, TSet<TWeakObjectPtr<UPrimitiveComponent>>& OutSeen);
	static void RestoreComponent(UPrimitiveComponent* Component, const FCustomDepthState& State);

	void QueueOccluderActor(AActor* Actor);
	void RegisterOccluderActor(AActor* Actor, bool bLevelPlaced);
	void UnregisterOccluderActor(AActor* Actor);
	void HandleOccluderLevelAdded(ULevel* Level, UWorld* World);
	void HandleOccluderLevelRemoved(ULevel* Level, UWorld* World);

	/** 표시해 둔 메시를 원래대로 돌린다. */
	void ClearTargets();

	/** 몸 판정에 든 캐릭터의 지금 자리를 머티리얼에 넘긴다 (캐릭터가 움직이므로 매 프레임). */
	void UpdateHiddenSpheres();

	/** 작은 물체(가로등, 울타리 등)는 가린 것으로 보지 않는 설정인지. 콘솔 변수가 프로젝트 설정보다 먼저다. */
	bool ShouldIgnoreSmallOccluders() const;

	/** 이 머신의 화면을 찍는 카메라 위치. */
	bool GetLocalCameraLocation(FVector& OutLocation) const;

	/**
	 * 캐릭터가 건물이나 높은 담 같은 큰 물체에 가려져 있는지 (몸 판정).
	 * 무릎, 골반, 가슴, 머리 네 높이에서 몸의 왼쪽 끝, 가운데, 오른쪽 끝 세 곳씩 카메라로 선을 긋는다.
	 * 한 높이의 세 선이 모두 막히면 그 높이는 '몸 폭 전체가 가려진 것'이다. 이런 높이가 설정한 수(기본 3) 이상이면 가려진 것으로 본다.
	 * 가로등이나 나무 줄기는 가운데 선만 막고, 차나 낮은 울타리는 아래 한두 높이만 막으므로 여기에 들지 않는다.
	 * 이미 가려진 것으로 보고 있던 캐릭터는 조건을 한 단계 낮춰서 본다 (경계에서 깜빡이지 않게).
	 */
	bool IsHiddenByLargeOccluder(const AASCharacterBase* Character, const FVector& CameraLocation, bool bWasHidden) const;

	/**
	 * 몸 폭 전체가 가려진 높이의 수를 센다.
	 * @param IgnoredActor 선이 무시할 액터 (판정하는 캐릭터 자신. 붙어 있는 무기도 함께 무시한다)
	 * @param bRelaxed     가운데와 한쪽만 막혀도 그 높이를 센다
	 * @param StopAtRows   이 수에 닿거나 닿을 수 없게 되면 거기서 그만 센다. 0 이면 네 높이를 다 센다
	 */
	int32 CountHiddenRows(const FVector& CapsuleCenter, float CapsuleHalfHeight, float CapsuleRadius, const FVector& CameraLocation,
		const AActor* IgnoredActor, bool bRelaxed, int32 StopAtRows) const;

	/** 선에 걸린 것이 화면에서 실제로 캐릭터를 가리는 물체인지. 숨긴 지붕, 보이지 않는 충돌체, 다른 캐릭터는 아니다. */
	static bool IsVisibleOccluder(const FHitResult& Hit);

	/** 로컬 플레이어가 속한 팀. 폰이 아직 없으면 플레이어 팀으로 본다. */
	uint8 GetLocalTeamId() const;

	UPROPERTY(Transient)
	TObjectPtr<APostProcessVolume> PostProcessVolume;

	UPROPERTY(Transient)
	TObjectPtr<UMaterialInstanceDynamic> SilhouetteMaterial;

	TMap<TWeakObjectPtr<UPrimitiveComponent>, FCustomDepthState> MarkedComponents;
	/** 지난 검사에서 큰 물체에 가려진 것으로 본 캐릭터. */
	TSet<TWeakObjectPtr<const AActor>> HiddenCharacters;
	/** 머티리얼에 마지막으로 넘긴 자리 (xyz = 중심, w = 반지름). 값이 같으면 다시 넘기지 않는다. */
	TArray<FLinearColor> SentHiddenSpheres;
	TMap<TWeakObjectPtr<AActor>, TArray<TWeakObjectPtr<UPrimitiveComponent>>> OccluderSources;
	TSet<TWeakObjectPtr<AActor>> PendingOccluderActors;
	TArray<TWeakObjectPtr<UPrimitiveComponent>> IndicatorOccluders;
	FDelegateHandle OccluderSpawnHandle;
	FDelegateHandle OccluderDestroyHandle;
	bool bIndicatorOccludersDirty = false;
	float ScanTimer = 0.0f;
	bool bWarnedMissingMaterial = false;
	bool bWarnedCustomDepth = false;
};
