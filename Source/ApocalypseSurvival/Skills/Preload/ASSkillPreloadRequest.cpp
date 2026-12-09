#include "Skills/Preload/ASSkillPreloadRequest.h"

#include "Abilities/GameplayAbility.h"
#include "AbilitySystemGlobals.h"
#include "Animation/AnimNotifies/AnimNotify.h"
#include "Animation/AnimNotifies/AnimNotifyState.h"
#include "Animation/AnimSequenceBase.h"
#include "Characters/Player/Data/ASCharacterDefinition.h"
#include "Characters/Player/Data/ASCharacterRoster.h"
#include "Components/ActorComponent.h"
#include "Core/Loading/ASLoadingFlowSubsystem.h"
#include "Core/Settings/ASFrontendSettings.h"
#include "Engine/AssetManager.h"
#include "Engine/BlueprintGeneratedClass.h"
#include "Engine/SCS_Node.h"
#include "Engine/SimpleConstructionScript.h"
#include "Engine/StaticMesh.h"
#include "Engine/StreamableManager.h"
#include "Engine/World.h"
#include "GameFramework/Pawn.h"
#include "GameplayCueManager.h"
#include "GameplayCueNotify_Static.h"
#include "GameplayCueSet.h"
#include "GameplayEffect.h"
#include "GAS/ASAbilitySet.h"
#include "Items/Data/ASItemAssetLoading.h"
#include "LocalVertexFactory.h"
#include "MaterialShared.h"
#include "Materials/Material.h"
#include "Misc/App.h"
#include "NiagaraEmitterHandle.h"
#include "NiagaraRendererProperties.h"
#include "NiagaraSystem.h"
#include "Particles/ParticleSystem.h"
#include "PSOPrecache.h"
#include "PSOPrecacheMaterial.h"
#include "SceneInterface.h"
#include "ShaderCore.h"
#include "Skills/Preload/ASSkillPreloadSettings.h"
#include "UObject/UnrealType.h"

DEFINE_LOG_CATEGORY_STATIC(LogASSkillPreload, Log, All);

namespace ASSkillPreloadPrivate
{
	//따라갈 클래스 종류. 캐릭터(Pawn)는 제외해서 스킬이 시전자 클래스를 참조해도 캐릭터 메시까지 끌려오지 않게 함
	bool IsSkillClass(const UClass& Class)
	{
		if (Class.IsChildOf<APawn>()) return false;
		return Class.IsChildOf<AActor>() || Class.IsChildOf<UGameplayAbility>()
			|| Class.IsChildOf<UGameplayEffect>() || Class.IsChildOf<UGameplayCueNotify_Static>()
			|| Class.IsChildOf<UAnimNotify>() || Class.IsChildOf<UAnimNotifyState>();
	}
}

FASSkillPreloadRequest::~FASSkillPreloadRequest()
{
	Cancel();
}

void FASSkillPreloadRequest::Start(UASLoadingFlowSubsystem* Flow, UObject* TaskOwner)
{
	LoadingFlow = Flow;
	Owner = TaskOwner;

	if (State == EState::Idle)
	{
		//로딩 작업 등록은 비동기 로드 시작 전에 해야 함
		RegisterLoadingTask();
		BeginRun();
		return;
	}

	if (State == EState::Finished)
	{
		//처음 돌 때 큐 매니저가 아직 비어 있었을 수 있어서, 새로 찾은 큐가 있으면 그것만 추가 로드
		QueueGameplayCues();
		if (PendingPaths.IsEmpty()) return;

		RegisterLoadingTask();
		RunStartTime = FPlatformTime::Seconds();
		State = EState::Loading;
		EnsureTicker();
		LoadPendingPaths();
		return;
	}

	//이미 뒤에서 돌고 있으면 로딩 화면이 끝날 때까지 기다리도록 작업만 등록
	RegisterLoadingTask();
}

void FASSkillPreloadRequest::Cancel()
{
	CompleteLoadingTasks();

	for (const TSharedPtr<FStreamableHandle>& Handle : LoadHandles)
	{
		if (Handle.IsValid()) Handle->CancelHandle();
	}
	LoadHandles.Reset();

	if (TickerHandle.IsValid())
	{
		FTSTicker::GetCoreTicker().RemoveTicker(TickerHandle);
		TickerHandle.Reset();
	}
	State = EState::Idle;
}

void FASSkillPreloadRequest::BeginRun()
{
	RunStartTime = FPlatformTime::Seconds();
	FailedCount = 0;
	State = EState::Loading;

	for (const FGameplayTag& Root : GetDefault<UASSkillPreloadSettings>()->ExtraCueRoots)
	{
		if (Root.IsValid()) CueRoots.Add(Root);
	}

	// The loading flow pins item dependencies. Walk the grenade definition here to also warm its rendering assets.
	QueuePath(ASItemAssetLoading::GetGrenadeDefinitionPath());

	//캐릭터 선택 화면과 같은 로스터를 사용 (참가자만이 아니라 전체 캐릭터)
	const FSoftObjectPath RosterPath = GetDefault<UASFrontendSettings>()->CharacterRoster.ToSoftObjectPath();
	if (RosterPath.IsNull())
	{
		UE_LOG(LogASSkillPreload, Warning, TEXT("[SkillPreload] Frontend 설정의 CharacterRoster가 비어 있어서 스킬 프리로드를 건너뜀"));
	}
	QueuePath(RosterPath);
	EnsureTicker();
	LoadPendingPaths();
}

void FASSkillPreloadRequest::RegisterLoadingTask()
{
	UASLoadingFlowSubsystem* Flow = LoadingFlow.Get();
	if (!Flow || !Flow->IsPreparingInLoadingLevel()) return;
	//로비와 게임 맵 로딩 화면 모두 프리로드가 끝날 때까지 기다림
	//로딩 화면 문구는 통일된 메시지를 쓰므로 스킬 전용 문구는 넣지 않음
	const FGuid TaskId = Flow->BeginTask(FText::GetEmpty(), Owner.Get());
	if (!TaskId.IsValid()) return;

	if (LoadingTaskIds.IsEmpty()) LoadingTaskStartTime = FPlatformTime::Seconds();
	LoadingTaskIds.Add(TaskId);
}

void FASSkillPreloadRequest::CompleteLoadingTasks()
{
	//경고만 하고 진행하는 정책이라 실패해도 항상 Complete
	if (UASLoadingFlowSubsystem* Flow = LoadingFlow.Get())
	{
		for (const FGuid& TaskId : LoadingTaskIds) Flow->CompleteTask(TaskId);
	}
	LoadingTaskIds.Reset();
}

void FASSkillPreloadRequest::EnsureTicker()
{
	if (TickerHandle.IsValid()) return;
	TickerHandle = FTSTicker::GetCoreTicker().AddTicker(
		FTickerDelegate::CreateSP(AsShared(), &FASSkillPreloadRequest::Tick), 0.0f);
}

bool FASSkillPreloadRequest::Tick(float DeltaTime)
{
	if (!LoadingTaskIds.IsEmpty())
	{
		const float Timeout = GetDefault<UASSkillPreloadSettings>()->LoadingScreenTimeout;
		if (FPlatformTime::Seconds() - LoadingTaskStartTime > Timeout)
		{
			UE_LOG(LogASSkillPreload, Error, TEXT("[SkillPreload] 게임 맵 로딩 화면의 안전 제한 시간(%.0f초)에 도달함. 남은 로드는 백그라운드에서 계속 (PSO 대기 %d)"),
				Timeout, PresentationPSOEvents.Num());
			CompleteLoadingTasks();
		}
	}

	if (State == EState::WaitingForShaders)
	{
		if (UpdatePresentationShaders()) return true;
		PrecachePresentationPSOs();
		State = EState::WaitingForPSOs;
	}

	if (State == EState::WaitingForPSOs)
	{
		PresentationPSOEvents.RemoveAll([](const FGraphEventRef& Event) { return !Event || Event->IsComplete(); });
		if (PresentationPSOEvents.IsEmpty()) Finish();
	}

	if (State == EState::Finished || State == EState::Idle)
	{
		TickerHandle.Reset();
		return false;
	}
	return true;
}

void FASSkillPreloadRequest::QueuePath(const FSoftObjectPath& Path)
{
	if (!Path.IsNull() && !RequestedPaths.Contains(Path))
	{
		RequestedPaths.Add(Path);
		PendingPaths.Add(Path);
	}
}

void FASSkillPreloadRequest::VisitObject(const UObject* Object)
{
	if (!IsValid(Object) || VisitedObjects.Contains(FObjectKey(Object))) return;
	VisitedObjects.Add(FObjectKey(Object));

	if (const UClass* Class = Cast<UClass>(Object))
	{
		if (!ASSkillPreloadPrivate::IsSkillClass(*Class)) return;
		if (UObject* Defaults = Class->GetDefaultObject())
		{
			VisitObject(Defaults);
			TArray<UObject*> DefaultSubobjects;
			Defaults->GetDefaultSubobjects(DefaultSubobjects);
			for (const UObject* Subobject : DefaultSubobjects) VisitObject(Subobject);
		}
		VisitBlueprintFunctions(*Class);
		return;
	}

	//BP로 만든 노티파이(AN_SpawnSkillDecal 등)는 클래스 그래프 안에도 에셋이 들어 있음
	if (Cast<UBlueprintGeneratedClass>(Object->GetClass())) VisitObject(Object->GetClass());

	if (const UASCharacterRoster* Roster = Cast<UASCharacterRoster>(Object))
	{
		//캐릭터 BP(CharacterClass)는 따라가지 않고 스킬 세트만 봄
		for (const TObjectPtr<const UASCharacterDefinition>& Definition : Roster->Characters)
		{
			if (Definition && Definition->CharacterAbilitySet) VisitAbilitySet(*Definition->CharacterAbilitySet.Get());
		}
		return;
	}
	if (UMaterialInterface* Material = Cast<UMaterialInterface>(const_cast<UObject*>(Object)))
	{
		Materials.Add(Material);
		return;
	}
	if (UNiagaraSystem* System = Cast<UNiagaraSystem>(const_cast<UObject*>(Object)))
	{
		NiagaraSystems.Add(System);
		for (const FNiagaraEmitterHandle& Emitter : System->GetEmitterHandles())
		{
			if (!Emitter.GetIsEnabled()) continue;
			Emitter.ForEachEnabledRendererWithIndex([this](const UNiagaraRendererProperties* Renderer, int32)
			{
				TArray<UMaterialInterface*> UsedMaterials;
				Renderer->GetUsedMaterials(nullptr, UsedMaterials);
				for (const UMaterialInterface* UsedMaterial : UsedMaterials) VisitObject(UsedMaterial);
			});
		}
		return;
	}
	if (const UStaticMesh* Mesh = Cast<UStaticMesh>(Object))
	{
		for (const FStaticMaterial& Slot : Mesh->GetStaticMaterials()) VisitObject(Slot.MaterialInterface);
		return;
	}

	//나머지(스킬 GA/GE CDO, 액터 컴포넌트, 몽타주와 노티파이, 캐스케이드 등)는 프로퍼티를 따라감
	VisitProperties(*Object->GetClass(), Object, *Object);
}

void FASSkillPreloadRequest::VisitAbilitySet(const UASAbilitySet& AbilitySet)
{
	if (VisitedObjects.Contains(FObjectKey(&AbilitySet))) return;
	VisitedObjects.Add(FObjectKey(&AbilitySet));

	for (const FASAbilitySet_GameplayAbility& Entry : AbilitySet.GetGrantedAbilities())
	{
		VisitObject(Entry.Ability.Get());
	}
	for (const FASAbilitySet_GameplayEffect& Entry : AbilitySet.GetGrantedEffects())
	{
		VisitObject(Entry.GameplayEffect.Get());
	}
}

void FASSkillPreloadRequest::VisitBlueprintFunctions(const UClass& Class)
{
	UBlueprintGeneratedClass* ActualClass = Cast<UBlueprintGeneratedClass>(const_cast<UClass*>(&Class));
	if (!ActualClass) return;

	for (const UClass* Parent = &Class; Parent; Parent = Parent->GetSuperClass())
	{
		const UBlueprintGeneratedClass* BlueprintClass = Cast<UBlueprintGeneratedClass>(Parent);
		if (!BlueprintClass) continue;

		for (TFieldIterator<UFunction> It(BlueprintClass, EFieldIteratorFlags::ExcludeSuper); It; ++It)
		{
			//BP 노드에 직접 넣은 에셋 (SpawnSystemAttached, SetDecalMaterial, SpawnActor 클래스 등)
			for (const UObject* Reference : It->ScriptAndPropertyObjectReferences)
			{
				if (const UClass* ReferencedClass = Cast<UClass>(Reference)) VisitObject(ReferencedClass);
				else VisitPresentationReference(Reference);
			}
		}

		for (const UActorComponent* Template : BlueprintClass->ComponentTemplates) VisitObject(Template);
		if (!BlueprintClass->SimpleConstructionScript) continue;
		for (const USCS_Node* Node : BlueprintClass->SimpleConstructionScript->GetAllNodes())
		{
			if (Node) VisitObject(Node->GetActualComponentTemplate(ActualClass));
		}
	}
}

void FASSkillPreloadRequest::VisitPresentationReference(const UObject* Object)
{
	if (Object && (Object->IsA<UMaterialInterface>() || Object->IsA<UNiagaraSystem>()
		|| Object->IsA<UStaticMesh>() || Object->IsA<UParticleSystem>()))
	{
		VisitObject(Object);
	}
}

void FASSkillPreloadRequest::VisitProperties(const UStruct& Struct, const void* Data, const UObject& PropertyOwner)
{
	const FGameplayTag GameplayCueBase = UGameplayCueSet::BaseGameplayCueTag();
	for (FPropertyValueIterator It(FProperty::StaticClass(), &Struct, Data); It; ++It)
	{
		const FProperty* Property = It.Key();
		const void* Value = It.Value();
		if (Property->HasAnyPropertyFlags(CPF_Transient | CPF_EditorOnly | CPF_SkipSerialization))
		{
			It.SkipRecursiveProperty();
			continue;
		}

		if (const FSoftObjectProperty* Soft = CastField<FSoftObjectProperty>(Property))
		{
			QueuePath(Soft->GetPropertyValue(Value).ToSoftObjectPath());
		}
		else if (const FStructProperty* Nested = CastField<FStructProperty>(Property))
		{
			//GE의 큐 태그, GA에 적어둔 큐 태그
			if (Nested->Struct == FGameplayTag::StaticStruct())
			{
				const FGameplayTag Tag = *static_cast<const FGameplayTag*>(Value);
				if (Tag.MatchesTag(GameplayCueBase)) CueTags.Add(Tag);
				It.SkipRecursiveProperty();
			}
			else if (Nested->Struct == FSoftObjectPath::StaticStruct())
			{
				QueuePath(*static_cast<const FSoftObjectPath*>(Value));
				It.SkipRecursiveProperty();
			}
			else if (Nested->Struct == FSoftClassPath::StaticStruct())
			{
				QueuePath(*static_cast<const FSoftClassPath*>(Value));
				It.SkipRecursiveProperty();
			}
		}
		else if (const FObjectProperty* Hard = CastField<FObjectProperty>(Property))
		{
			const UObject* Referenced = Hard->GetObjectPropertyValue(Value);
			if (!Referenced) continue;

			//같은 에셋 안의 서브오브젝트, 몽타주(노티파이 포함), 클래스는 안으로 따라감. 그 외에는 화면용 에셋만 수집
			if (Referenced->GetPackage() == PropertyOwner.GetPackage()
				|| Referenced->IsA<UAnimSequenceBase>() || Referenced->IsA<UClass>())
			{
				VisitObject(Referenced);
			}
			else
			{
				VisitPresentationReference(Referenced);
			}
		}
	}
}

void FASSkillPreloadRequest::QueueGameplayCues()
{
	if (CueTags.IsEmpty() && CueRoots.IsEmpty()) return;

	UGameplayCueManager* Manager = UAbilitySystemGlobals::Get().GetGameplayCueManager();
	const UGameplayCueSet* CueSet = Manager ? Manager->GetRuntimeCueSet() : nullptr;
	if (!CueSet) return;

	for (const FGameplayCueNotifyData& Cue : CueSet->GameplayCueData)
	{
		for (const FGameplayTag& Tag : CueTags)
		{
			if (Tag.MatchesTag(Cue.GameplayCueTag)) QueuePath(Cue.GameplayCueNotifyObj);
		}
		for (const FGameplayTag& Root : CueRoots)
		{
			if (Cue.GameplayCueTag.MatchesTag(Root)) QueuePath(Cue.GameplayCueNotifyObj);
		}
	}
}

void FASSkillPreloadRequest::LoadPendingPaths()
{
	if (State != EState::Loading) return;

	if (PendingPaths.IsEmpty())
	{
		//데디 서버나 렌더링 없는 실행은 셰이더/PSO 준비가 필요 없음
		if (!FApp::CanEverRender() || IsRunningDedicatedServer())
		{
			Finish();
			return;
		}
		State = EState::WaitingForShaders;
		EnsureTicker();
		return;
	}

	TArray<FSoftObjectPath> Paths = MoveTemp(PendingPaths);
	PendingPaths.Reset();

	TSharedPtr<FStreamableHandle> Handle = UAssetManager::GetStreamableManager().RequestAsyncLoad(
		Paths, FStreamableDelegate::CreateSP(AsShared(), &FASSkillPreloadRequest::HandleLoaded, Paths),
		FStreamableManager::DefaultAsyncLoadPriority, false, true, TEXT("SkillPreload"));
	if (!Handle)
	{
		//핸들이 안 나오면 이미 로드됐거나 잘못된 경로. HandleLoaded에서 실패만 골라 경고
		HandleLoaded(MoveTemp(Paths));
		return;
	}
	LoadHandles.Add(Handle);
	Handle->StartStalledHandle();
}

void FASSkillPreloadRequest::HandleLoaded(TArray<FSoftObjectPath> Paths)
{
	if (State != EState::Loading) return;

	const FStreamableManager& Streamable = UAssetManager::GetStreamableManager();
	for (const FSoftObjectPath& Path : Paths)
	{
		UObject* Object = Streamable.ResolveRedirects(Path).ResolveObject();
		if (!Object)
		{
			++FailedCount;
			UE_LOG(LogASSkillPreload, Warning, TEXT("[SkillPreload] 로드 실패, 무시하고 진행 (첫 사용 때 로드됨): %s"), *Path.ToString());
			continue;
		}
		UE_LOG(LogASSkillPreload, Verbose, TEXT("[SkillPreload] 로드: %s"), *Path.ToString());
		VisitObject(Object);
	}

	QueueGameplayCues();
	LoadPendingPaths();
}

bool FASSkillPreloadRequest::UpdatePresentationShaders() const
{
	bool bCompiling = false;

#if WITH_EDITOR
	const UObject* OwnerObject = Owner.Get();
	const UWorld* World = OwnerObject ? OwnerObject->GetWorld() : nullptr;
	if (const FSceneInterface* Scene = World ? World->Scene : nullptr)
	{
		for (const TWeakObjectPtr<UMaterialInterface>& Material : Materials)
		{
			UMaterialInterface* Asset = Material.Get();
			FMaterialResource* Resource = Asset ? Asset->GetMaterialResource(Scene->GetShaderPlatform()) : nullptr;
			if (Resource && !Resource->IsGameThreadShaderMapComplete())
			{
				Resource->SubmitCompileJobs_GameThread(EShaderCompileJobPriority::Normal);
				bCompiling |= !Resource->IsCompilationFinished();
			}
		}
	}
#endif

#if WITH_EDITORONLY_DATA
	for (const TWeakObjectPtr<UNiagaraSystem>& System : NiagaraSystems)
	{
		if (UNiagaraSystem* Asset = System.Get(); Asset && Asset->HasOutstandingCompilationRequests(true))
		{
			Asset->PollForCompilationComplete();
			bCompiling |= Asset->HasOutstandingCompilationRequests(true);
		}
	}
#endif

	return bCompiling;
}

void FASSkillPreloadRequest::PrecachePresentationPSOs()
{
	for (const TWeakObjectPtr<UNiagaraSystem>& System : NiagaraSystems)
	{
		if (UNiagaraSystem* Asset = System.Get())
		{
			Asset->PrecacheAssetPSOs();
			if (const FGraphEventRef& Event = Asset->GetPrecachePSOsEvent(); Event && !Event->IsComplete())
			{
				PresentationPSOEvents.Add(Event);
				//로드 시점에 보통 우선순위로 들어간 요청이라 맵 PSO 뒤로 밀리지 않게 올려줌
				BoostPSOPriority(EPSOPrecachePriority::High, Asset->GetMaterialPSOPrecacheRequestIDs());
			}
		}
	}

#if UE_WITH_PSO_PRECACHING
	if (IsComponentPSOPrecachingEnabled())
	{
		//스킬 인디케이터(MI_SkillIndicator_*)와 데칼 노티파이 머티리얼. UDecalComponent::PrecachePSOs와 같은 방식
		FPSOPrecacheVertexFactoryDataList VertexFactories;
		VertexFactories.Emplace(&FLocalVertexFactory::StaticType);
		const FPSOPrecacheParams Params;
		for (const TWeakObjectPtr<UMaterialInterface>& Material : Materials)
		{
			UMaterialInterface* Asset = Material.Get();
			const UMaterial* BaseMaterial = Asset ? Asset->GetMaterial() : nullptr;
			if (!BaseMaterial || Asset->HasAnyFlags(RF_NeedPostLoad) || BaseMaterial->MaterialDomain != MD_DeferredDecal) continue;
			TArray<FMaterialPSOPrecacheRequestID> RequestIds;
			PresentationPSOEvents.Append(Asset->PrecachePSOs(VertexFactories, Params, EPSOPrecachePriority::High, RequestIds));
		}
	}
#endif
}

void FASSkillPreloadRequest::Finish()
{
	State = EState::Finished;
	UE_LOG(LogASSkillPreload, Log, TEXT("[SkillPreload] 완료: 에셋 %d, 머티리얼 %d, 나이아가라 %d, 큐 태그 %d, 실패 %d, %.2f초"),
		RequestedPaths.Num(), Materials.Num(), NiagaraSystems.Num(), CueTags.Num(), FailedCount,
		FPlatformTime::Seconds() - RunStartTime);
	CompleteLoadingTasks();
}
