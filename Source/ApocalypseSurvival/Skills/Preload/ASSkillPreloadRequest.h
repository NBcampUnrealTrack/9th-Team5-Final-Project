#pragma once

#include "CoreMinimal.h"
#include "Async/TaskGraphInterfaces.h"
#include "Containers/Ticker.h"
#include "GameplayTagContainer.h"
#include "Templates/SharedPointer.h"
#include "UObject/ObjectKey.h"
#include "UObject/SoftObjectPath.h"
#include "UObject/WeakObjectPtrTemplates.h"

struct FStreamableHandle;
class UASAbilitySet;
class UASLoadingFlowSubsystem;
class UMaterialInterface;
class UNiagaraSystem;

/*
 * 스킬 에셋 프리로드
 * 로스터 전체 캐릭터의 AbilitySet -> 스킬 GA -> 몽타주, 인디케이터, 투사체/범위 액터, GE, 게임플레이 큐, VFX 순으로 따라가며 로드
 * 클라이언트 화면용이라 셰이더(에디터)와 PSO까지 미리 준비
 * 실패해도 경고만 남기고 끝냄 (첫 시전이 조금 늦어지는 정도라 로딩을 막지 않음)
 * 로드한 핸들은 이 객체가 살아있는 동안 유지 (보유자가 맵 이동에도 유지되는 LocalPlayer 서브시스템)
 */
class FASSkillPreloadRequest : public TSharedFromThis<FASSkillPreloadRequest>
{
public:
	~FASSkillPreloadRequest();

	//로딩 화면 준비 중이면 Flow에 작업으로 등록, 아니면 뒤에서 진행. 이미 끝났으면 새로 찾은 큐만 추가 로드
	void Start(UASLoadingFlowSubsystem* Flow, UObject* TaskOwner);

	//보유자가 사라질 때 호출. 등록한 로딩 작업은 완료 처리하고 진행 중인 로드는 취소
	void Cancel();

	bool IsRunning() const { return State != EState::Idle && State != EState::Finished; }
	bool IsFinished() const { return State == EState::Finished; }

private:
	enum class EState : uint8
	{
		Idle,
		Loading,
		WaitingForShaders,
		WaitingForPSOs,
		Finished
	};

	void BeginRun();
	void RegisterLoadingTask();
	void CompleteLoadingTasks();
	void EnsureTicker();
	bool Tick(float DeltaTime);

	void QueuePath(const FSoftObjectPath& Path);
	void VisitObject(const UObject* Object);
	void VisitAbilitySet(const UASAbilitySet& AbilitySet);
	void VisitBlueprintFunctions(const UClass& Class);
	void VisitProperties(const UStruct& Struct, const void* Data, const UObject& Owner);
	void VisitPresentationReference(const UObject* Object);
	void QueueGameplayCues();
	void LoadPendingPaths();
	void HandleLoaded(TArray<FSoftObjectPath> Paths);

	bool UpdatePresentationShaders() const;
	void PrecachePresentationPSOs();
	void Finish();

	TSet<FObjectKey> VisitedObjects;
	TSet<FSoftObjectPath> RequestedPaths;
	TArray<FSoftObjectPath> PendingPaths;
	TSet<FGameplayTag> CueTags;
	TSet<FGameplayTag> CueRoots;
	TArray<TWeakObjectPtr<UMaterialInterface>> Materials;
	TArray<TWeakObjectPtr<UNiagaraSystem>> NiagaraSystems;
	FGraphEventArray PresentationPSOEvents;

	//나중에 비동기 로드로 바꿀 때 참가자 캐릭터 것만 남기고 나머지는 여기서 놓아주면 됨
	TArray<TSharedPtr<FStreamableHandle>> LoadHandles;

	TWeakObjectPtr<UASLoadingFlowSubsystem> LoadingFlow;
	TWeakObjectPtr<UObject> Owner;
	TArray<FGuid> LoadingTaskIds;
	FTSTicker::FDelegateHandle TickerHandle;

	EState State = EState::Idle;
	double RunStartTime = 0.0;
	double LoadingTaskStartTime = 0.0;
	int32 FailedCount = 0;
};
