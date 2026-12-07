#pragma once

#include "CoreMinimal.h"
#include "Engine/TimerHandle.h"
#include "Subsystems/WorldSubsystem.h"
#include "ASLevelDecorSubsystem.generated.h"

class AActor;
class ULevel;

/**
 * 맵에 놓인 장식(에셋 팩 건물의 문, 연기·먼지 효과)이 아무도 보지 않는 동안에도 매 프레임 비용을 내는 것을 막는다.
 * 맵 파일과 팩 에셋은 바꾸지 않고, 게임이 시작될 때 한 번씩만 손댄다.
 *
 * 1. 팩 건물의 문(BP_P_Door 계열)을 잠근다.
 *    이 문은 경첩 물리로 흔들리는 장식이다. 문짝이 옆 건물 벽이나 바위와 겹친 자리에서는 물리가 잠들지 못해 매 프레임
 *    떨리고, 문짝이 내비메시에 영향을 주는 물체라서 떨릴 때마다 두 내비메시가 그 자리 타일을 다시 만든다.
 *    (2026-12-04 Map_Ruins3 측정: 문 2개 때문에 3초 동안 갱신 표시 3,300줄, 게임 스레드 0.8~0.97 ms +
 *    작업 스레드 26~35 ms / 프레임.) 복제되지 않는 물리라서 서버와 클라이언트의 문 자세가 서로 달라질 수도 있다.
 *    팩이 제공하는 잠금 변수(IsLocked)를 켜고 물리를 꺼서, 에디터에서 보이는 닫힌 자세로 고정한다.
 *
 * 2. 맵에 놓인 반복 재생 캐스케이드 효과가 화면 밖에서 잠들 수 있게 한다.
 *    엔진은 "한 번이라도 그려진 뒤 일정 시간 동안 그려지지 않은" 효과만 계산을 멈춘다
 *    (UParticleSystemComponent::CanConsiderInvisible). 맵과 함께 시작한 효과는 월드 시간 0 에 켜지기 때문에
 *    "그려진 적 없음"으로 남아서, 플레이어가 가 보지 않은 구역의 효과가 경기 내내 계산된다.
 *    (같은 날 측정: 연기 18개, 입자 약 13,600개, 게임 스레드 약 1.0 ms / 프레임.)
 *    효과가 다 피어오를 시간을 준 뒤, 아직 그려진 적 없는 효과에 "방금 그려짐" 표시를 한 번 한다. 그 뒤로는 엔진의
 *    기존 규칙대로 화면 밖에서는 멈추고, 화면에 들어오면 멈춘 모습에서 이어서 움직인다(한 번 본 효과가 지금도 그렇다).
 *
 * 같은 빌드에서 두 기능을 끈 실행과 비교한 값(2026-12-04, Map_Ruins3, 1920x1080): 밤 2 시작(몬스터 수 같음)에서
 * 게임 스레드 13.3 → 10.6 ms / 프레임, 72.7 → 91.8 fps. 몬스터가 없는 낮은 그래픽카드가 한계라 거의 그대로다.
 *
 * as.LevelDecor.LockPackDoors / as.LevelDecor.SleepUnseenEffects 를 0 으로 두고 맵을 열면 원래대로 동작한다.
 */
UCLASS()
class UASLevelDecorSubsystem : public UWorldSubsystem
{
	GENERATED_BODY()

public:
	virtual bool ShouldCreateSubsystem(UObject* Outer) const override;
	virtual void OnWorldBeginPlay(UWorld& InWorld) override;
	virtual void Deinitialize() override;

private:
	/** 나중에 스트리밍으로 들어온 레벨의 문도 잠근다. */
	void HandleLevelAdded(ULevel* Level, UWorld* World);

	/** Level 이 null 이면 월드 전체. */
	void LockPackDoors(const ULevel* Level);

	void LetUnseenEffectsSleep();

	FDelegateHandle LevelAddedHandle;
	FTimerHandle EffectSleepTimer;
};
