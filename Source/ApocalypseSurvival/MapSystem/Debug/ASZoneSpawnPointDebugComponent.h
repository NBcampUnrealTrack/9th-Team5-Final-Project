#pragma once

#include "CoreMinimal.h"
#include "Debug/DebugDrawComponent.h"
#include "ASZoneSpawnPointDebugComponent.generated.h"

class UDataTable;

/**
 * 레벨 편집 중 선택 여부와 무관하게 구역 스폰 지점을 표시한다.
 * 일반 지점은 초록색 구, 캠프는 주황색 회전 박스·기둥·번호로 구분한다.
 * 상자 지점은 그룹별 색상 박스와 "Chest G#" 라벨로 구분한다.
 * 모든 지점에 전방 화살표를 표시하며 게임 뷰에서는 숨긴다.
 */
UCLASS()
class APOCALYPSESURVIVAL_API UASZoneSpawnPointDebugComponent : public UDebugDrawComponent
{
	GENERATED_BODY()

public:
	UASZoneSpawnPointDebugComponent();
	virtual FBoxSphereBounds CalcBounds(const FTransform& LocalToWorld) const override;

protected:
#if WITH_EDITOR
	virtual void OnRegister() override;
	virtual void OnUnregister() override;
#endif
	virtual FDebugRenderSceneProxy* CreateDebugSceneProxy() override;
	/** 프록시가 월드 좌표를 미리 계산하므로 Details 입력처럼 액터 알림 없이 움직여도 다시 만든다. */
	virtual void OnUpdateTransform(EUpdateTransformFlags UpdateTransformFlags, ETeleportType Teleport) override;

#if WITH_EDITOR
private:
	void BindDataTableDelegates();
	void UnbindDataTableDelegates();
	void OnDataTableChanged();

	TArray<TWeakObjectPtr<UDataTable>> BoundTables;
#endif
};
