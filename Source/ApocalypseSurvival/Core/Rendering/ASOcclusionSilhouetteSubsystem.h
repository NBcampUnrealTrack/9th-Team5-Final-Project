#pragma once

#include "CoreMinimal.h"
#include "Subsystems/WorldSubsystem.h"
#include "ASOcclusionSilhouetteSubsystem.generated.h"

class AActor;
class APostProcessVolume;
class ULevel;
class UMaterialInstanceDynamic;
class UPrimitiveComponent;

/**
 * 건물, 담장, 나무 같은 것에 가려진 캐릭터를 단색 실루엣으로 보여 준다 (이터널 리턴과 같은 표시).
 *
 * 방법: 캐릭터 메시를 Custom Depth 에 그리고 스텐실 값으로 편을 표시한다. 포스트 프로세스 머티리얼이
 * 화면의 깊이와 비교해서, 캐릭터가 다른 물체 뒤에 있는 픽셀만 팀 색으로 칠한다.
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

	/** 게임 스레드에서 별도 건물 깊이 패스에 넘길 메시 목록을 반환한다. */
	const TArray<TWeakObjectPtr<UPrimitiveComponent>>& GetIndicatorBuildingOccluders();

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

	void QueueBuildingActor(AActor* Actor);
	void RegisterBuildingActor(AActor* Actor);
	void UnregisterBuildingActor(AActor* Actor);
	void HandleBuildingLevelAdded(ULevel* Level, UWorld* World);
	void HandleBuildingLevelRemoved(ULevel* Level, UWorld* World);

	/** 표시해 둔 메시를 원래대로 돌린다. */
	void ClearTargets();

	/** 로컬 플레이어가 속한 팀. 폰이 아직 없으면 플레이어 팀으로 본다. */
	uint8 GetLocalTeamId() const;

	UPROPERTY(Transient)
	TObjectPtr<APostProcessVolume> PostProcessVolume;

	UPROPERTY(Transient)
	TObjectPtr<UMaterialInstanceDynamic> SilhouetteMaterial;

	TMap<TWeakObjectPtr<UPrimitiveComponent>, FCustomDepthState> MarkedComponents;
	TMap<TWeakObjectPtr<AActor>, TArray<TWeakObjectPtr<UPrimitiveComponent>>> BuildingSources;
	TSet<TWeakObjectPtr<AActor>> PendingBuildingActors;
	TArray<TWeakObjectPtr<UPrimitiveComponent>> BuildingOccluders;
	FDelegateHandle BuildingSpawnHandle;
	FDelegateHandle BuildingDestroyHandle;
	bool bBuildingOccludersDirty = false;
	float ScanTimer = 0.0f;
	bool bWarnedMissingMaterial = false;
	bool bWarnedCustomDepth = false;
};
