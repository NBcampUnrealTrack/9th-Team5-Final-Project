#include "Core/Loading/ASMonsterPreloadRequest.h"

#include "Abilities/GameplayAbility.h"
#include "AbilitySystemGlobals.h"
#include "Animation/AnimSequenceBase.h"
#include "AssetRegistry/AssetRegistryModule.h"
#include "Characters/Enemy/ASMonsterCharacter.h"
#include "Characters/Enemy/Data/ASMonsterAttackIndicatorSettings.h"
#include "Characters/Enemy/Data/ASMonsterDefinition.h"
#include "Characters/Enemy/Data/ASMonsterPatternSet.h"
#include "Components/ActorComponent.h"
#include "Core/Framework/ASGameMode.h"
#include "Core/Loading/ASMonsterAssetPreloadDependencies.h"
#include "Core/Loading/ASMonsterAssetPreloadRoots.h"
#include "Core/Spawn/ASMonsterSpawnPoint.h"
#include "Engine/AssetManager.h"
#include "Engine/BlueprintGeneratedClass.h"
#include "Engine/Level.h"
#include "Engine/SCS_Node.h"
#include "Engine/StaticMesh.h"
#include "Engine/StreamableManager.h"
#include "Engine/World.h"
#include "GameFramework/WorldSettings.h"
#include "GameMapsSettings.h"
#include "GameplayCueManager.h"
#include "GameplayCueNotify_Actor.h"
#include "GameplayCueNotify_Static.h"
#include "GameplayCueSet.h"
#include "GameplayEffect.h"
#include "LocalVertexFactory.h"
#include "MapSystem/Spawn/ASSpawnDefinition.h"
#include "MapSystem/Spawn/ASSpawnTypes.h"
#include "MapSystem/Zone/ASMapDefinition.h"
#include "MapSystem/Zone/ASMapLevelValidation.h"
#include "MapSystem/Zone/ASMapZone.h"
#include "MassEntityConfigAsset.h"
#include "MaterialShared.h"
#include "Materials/Material.h"
#include "Misc/App.h"
#include "NiagaraEmitterHandle.h"
#include "NiagaraRendererProperties.h"
#include "NiagaraSystem.h"
#include "PSOPrecache.h"
#include "Quests/World/ASQuestMonsterSpawner.h"
#include "SceneInterface.h"
#include "ShaderCore.h"
#include "UObject/UnrealType.h"

DEFINE_LOG_CATEGORY_STATIC(LogASMonsterAssetPreload, Log, All);

namespace
{
	bool IsCombatClass(const UClass& Class)
	{
		return Class.IsChildOf<AActor>() || Class.IsChildOf<UGameplayAbility>()
			|| Class.IsChildOf<UGameplayEffect>() || Class.IsChildOf<UGameplayCueNotify_Static>();
	}
}

FASMonsterPreloadRequest::~FASMonsterPreloadRequest()
{
	for (const TSharedPtr<FStreamableHandle>& Handle : LoadHandles)
	{
		Handle->CancelHandle();
	}
}

const AASGameMode* FASMonsterPreloadRequest::FindGameModeDefaults(const UWorld& World)
{
	const AWorldSettings* Settings = World.GetWorldSettings(false, false);
	const UClass* ModeClass = Settings ? Settings->DefaultGameMode.Get() : nullptr;
	if (!ModeClass)
	{
		const FSoftObjectPath GlobalMode(UGameMapsSettings::GetGlobalDefaultGameMode());
		ModeClass = Cast<UClass>(GlobalMode.ResolveObject());
	}
	return ModeClass ? Cast<AASGameMode>(ModeClass->GetDefaultObject()) : nullptr;
}

void FASMonsterPreloadRequest::Start(const UWorld& Destination, TConstArrayView<UWorld*> Worlds, FOnFinished OnFinished)
{
	Completion = MoveTemp(OnFinished);
	const AASGameMode* Mode = FindGameModeDefaults(Destination);
	if (!Mode)
	{
		Finish(Destination.GetPathName());
		return;
	}

	TSet<FSoftObjectPath> SpawnPaths;
	TSet<FSoftObjectPath> ZonePaths;
	TArray<AASMapZone*> Zones;
	bool bHasLegacySpawnPoints = false;
	for (UWorld* World : Worlds)
	{
		if (!World || !World->PersistentLevel) continue;
		for (AActor* Actor : World->PersistentLevel->Actors)
		{
			if (AASMapZone* Zone = Cast<AASMapZone>(Actor))
			{
				Zones.Add(Zone);
				ASMonsterAssetPreloadRoots::AppendCampTableRoots(Zone->GetCampTable(), ZonePaths);
			}
			else if (const AASQuestMonsterSpawner* Spawner = Cast<AASQuestMonsterSpawner>(Actor))
			{
				SpawnPaths.Add(Spawner->MonsterClass.ToSoftObjectPath());
			}
			else if (const AASMonsterCharacter* Monster = Cast<AASMonsterCharacter>(Actor))
			{
				SpawnPaths.Add(FSoftObjectPath(Monster->GetClass()));
				SpawnPaths.Add(FSoftObjectPath(Monster->GetMonsterDefinition()));
			}
			else if (const AASMonsterSpawnPoint* SpawnPoint = Cast<AASMonsterSpawnPoint>(Actor))
			{
				bHasLegacySpawnPoints |= SpawnPoint->bEnabled;
			}
		}
	}

	const UASMapDefinition* Map = Mode->GetConfiguredMapDefinition();
	const UASSpawnDefinition* Spawn = Map ? Map->SpawnDefinition.Get() : nullptr;
	TArray<FString> Errors;
	TArray<FString> Warnings;
	const bool bUseZoneSpawn = Spawn && !Zones.IsEmpty() && Map->ValidateDefinition(Errors)
		&& ASMapLevelValidation::ValidateZones(Zones, Errors, Warnings) && Spawn->ValidateDefinition(Errors);
	if (Spawn) ASMonsterAssetPreloadRoots::AppendNightWaveTableRoots(Spawn->NightWaveTable, ZonePaths);
	ZonePaths.Remove(FSoftObjectPath());
	SpawnPaths.Append(ZonePaths);
	Mode->GatherMonsterPreloadPaths(SpawnPaths, !bUseZoneSpawn, bHasLegacySpawnPoints);
	if (bUseZoneSpawn)
	{
		ZoneSpawnRoots = MoveTemp(ZonePaths);
		ZoneWorld = Destination.GetOutermost()->GetName();
	}

	for (const FSoftObjectPath& Path : SpawnPaths) QueuePath(Path);
	if (!PendingPaths.IsEmpty())
	{
		VisitObject(GetDefault<UASMonsterAttackIndicatorSettings>());
	}
	LoadPendingPaths();
}

void FASMonsterPreloadRequest::StartZoneAssets(const UWorld& World, TSet<FSoftObjectPath> SpawnRoots)
{
	bPreparePresentation = false; // Read-ahead owns presentation preparation when there is a loading screen.
	ZoneSpawnRoots = MoveTemp(SpawnRoots);
	ZoneWorld = World.GetOutermost()->GetName();
	for (const FSoftObjectPath& Root : ZoneSpawnRoots) QueuePath(Root);
	VisitObject(GetDefault<UASMonsterAttackIndicatorSettings>());
	LoadPendingPaths();
}

void FASMonsterPreloadRequest::QueuePath(const FSoftObjectPath& Path)
{
	if (!Path.IsNull() && !RequestedPaths.Contains(Path))
	{
		RequestedPaths.Add(Path);
		PendingPaths.Add(Path);
	}
}

void FASMonsterPreloadRequest::VisitObject(const UObject* Object)
{
	if (!IsValid(Object) || VisitedObjects.Contains(FObjectKey(Object))) return;
	VisitedObjects.Add(FObjectKey(Object));

	if (const UClass* Class = Cast<UClass>(Object))
	{
		if (!IsCombatClass(*Class)) return;
		if (UObject* Defaults = Class->GetDefaultObject())
		{
			VisitObject(Defaults);
			TArray<UObject*> DefaultSubobjects;
			Defaults->GetDefaultSubobjects(DefaultSubobjects);
			for (const UObject* Subobject : DefaultSubobjects) VisitObject(Subobject);
		}
		if (UBlueprintGeneratedClass* ActualClass = Cast<UBlueprintGeneratedClass>(const_cast<UClass*>(Class)))
		{
			for (const UClass* Parent = Class; Parent; Parent = Parent->GetSuperClass())
			{
				const UBlueprintGeneratedClass* BlueprintClass = Cast<UBlueprintGeneratedClass>(Parent);
				if (!BlueprintClass) continue;
				const bool bIsGameplayCue = BlueprintClass->IsChildOf<UGameplayCueNotify_Static>()
					|| BlueprintClass->IsChildOf<AGameplayCueNotify_Actor>();
				for (TFieldIterator<UFunction> It(BlueprintClass, EFieldIteratorFlags::ExcludeSuper); It; ++It)
				{
					// Blueprint nodes can embed assets directly, for example SetDecalMaterial and SpawnSystemAtLocation.
					for (const UObject* Reference : It->ScriptAndPropertyObjectReferences)
					{
						VisitPresentationReference(Reference);
						if (bIsGameplayCue && Reference && Reference->IsA<UBlueprintGeneratedClass>()) VisitObject(Reference);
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
		return;
	}

	if (const UMassEntityConfigAsset* Config = Cast<UMassEntityConfigAsset>(Object)) MassConfigs.AddUnique(Config);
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
				for (const UMaterialInterface* Material : UsedMaterials) VisitObject(Material);
			});
		}
		return;
	}
	if (const UStaticMesh* Mesh = Cast<UStaticMesh>(Object))
	{
		for (const FStaticMaterial& Slot : Mesh->GetStaticMaterials()) VisitObject(Slot.MaterialInterface);
		return;
	}
	if (const UASMonsterPatternSet* PatternSet = Cast<UASMonsterPatternSet>(Object))
	{
		const FGameplayTag GameplayCueBase = UGameplayCueSet::BaseGameplayCueTag();
		for (const FName RootName : PatternSet->GetNativePreloadCueRoots())
		{
			const FGameplayTag Root = FGameplayTag::RequestGameplayTag(RootName, false);
			if (Root.MatchesTag(GameplayCueBase)) CueRoots.Add(Root);
		}
	}
	VisitProperties(*Object->GetClass(), Object, *Object);
}

void FASMonsterPreloadRequest::VisitPresentationReference(const UObject* Object)
{
	if (Object && (Object->IsA<UMaterialInterface>() || Object->IsA<UNiagaraSystem>() || Object->IsA<UStaticMesh>()))
	{
		VisitObject(Object);
	}
}

void FASMonsterPreloadRequest::VisitProperties(const UStruct& Struct, const void* Data, const UObject& Owner)
{
	const FGameplayTag GameplayCueBase = UGameplayCueSet::BaseGameplayCueTag();
	// The engine's iterator also unwraps FInstancedStruct, used by pattern runtime configs.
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
			if (Nested->Struct == FASMonsterPatternEntry::StaticStruct()
				&& !static_cast<const FASMonsterPatternEntry*>(Value)->bEnabled)
			{
				It.SkipRecursiveProperty();
			}
			else if (Nested->Struct == FGameplayTag::StaticStruct())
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
			if (Referenced->IsIn(&Owner) || Referenced->IsA<UASMonsterDefinition>()
				|| Referenced->IsA<UASMonsterPatternSet>() || Referenced->IsA<UMassEntityConfigAsset>()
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

void FASMonsterPreloadRequest::QueueGameplayCues()
{
	if (CueTags.IsEmpty() && CueRoots.IsEmpty()) return;
	UGameplayCueManager* Manager = UAbilitySystemGlobals::Get().GetGameplayCueManager();
	const UGameplayCueSet* CueSet = Manager ? Manager->GetRuntimeCueSet() : nullptr;
	if (!CueSet) return;
	for (const FGameplayCueNotifyData& Cue : CueSet->GameplayCueData)
	{
		const auto QueueCue = [this, &Cue]
		{
			if (!Cue.GameplayCueNotifyObj.IsNull()) CuePaths.Add(Cue.GameplayCueNotifyObj);
			QueuePath(Cue.GameplayCueNotifyObj);
		};
		for (const FGameplayTag& Tag : CueTags)
		{
			if (Tag.MatchesTag(Cue.GameplayCueTag)) QueueCue();
		}
		for (const FGameplayTag& Root : CueRoots)
		{
			if (Cue.GameplayCueTag.MatchesTag(Root)) QueueCue();
		}
	}
}

void FASMonsterPreloadRequest::QueueZoneDependencies()
{
	bZoneDependenciesQueued = true;
	TArray<FSoftObjectPath> Roots = ZoneSpawnRoots.Array();
	for (const FSoftObjectPath& Cue : CuePaths) Roots.AddUnique(Cue);
	IAssetRegistry& Registry = FModuleManager::LoadModuleChecked<FAssetRegistryModule>(TEXT("AssetRegistry")).Get();
	Registry.WaitForCompletion();
	TArray<FSoftObjectPath> ZoneAssetPaths;
	ASMonsterAssetPreload::GatherDependencies(Registry, Roots, ZoneAssetPaths);
	for (const FSoftObjectPath& Path : ZoneAssetPaths) QueuePath(Path);
}

void FASMonsterPreloadRequest::LoadPendingPaths()
{
	if (PendingPaths.IsEmpty() && HasZoneAssetPreload() && !bZoneDependenciesQueued)
	{
		QueueZoneDependencies();
	}
	if (PendingPaths.IsEmpty())
	{
		if (!bPreparePresentation || !FApp::CanEverRender() || IsRunningDedicatedServer())
		{
			Finish();
			return;
		}
		PresentationState = EPresentationState::WaitingForShaders;
		return;
	}
	InFlightPaths = MoveTemp(PendingPaths);
	const int32 BatchId = ++LastBatchId;
	TSharedPtr<FStreamableHandle> Handle = UAssetManager::GetStreamableManager().RequestAsyncLoad(
		InFlightPaths, FStreamableDelegate::CreateSP(AsShared(), &FASMonsterPreloadRequest::HandleLoaded, BatchId),
		FStreamableManager::DefaultAsyncLoadPriority, false, true, TEXT("MatchMonsterPreload"));
	if (!Handle)
	{
		const FString FailedAsset = InFlightPaths[0].ToString();
		InFlightPaths.Reset();
		Finish(FailedAsset);
		return;
	}
	LoadHandles.Add(Handle);
	Handle->StartStalledHandle();
}

void FASMonsterPreloadRequest::HandleLoaded(int32 BatchId)
{
	if (BatchId != LastBatchId || InFlightPaths.IsEmpty()) return;
	const TArray<FSoftObjectPath> Paths = MoveTemp(InFlightPaths);
	const FStreamableManager& Streamable = UAssetManager::GetStreamableManager();
	for (const FSoftObjectPath& Path : Paths)
	{
		UObject* Object = Streamable.ResolveRedirects(Path).ResolveObject();
		if (!Object)
		{
			if (bZoneDependenciesQueued)
			{
				UE_LOG(LogASMonsterAssetPreload, Warning, TEXT("Registry dependency unavailable: %s"), *Path.ToString());
				continue;
			}
			Finish(Path.ToString());
			return;
		}
		if (bZoneDependenciesQueued) VisitPresentationReference(Object);
		else VisitObject(Object);
	}
	if (!bZoneDependenciesQueued) QueueGameplayCues();
	LoadPendingPaths();
}

void FASMonsterPreloadRequest::FinishAssetLoadsBeforeGameplay()
{
	if (InFlightPaths.IsEmpty()) return;
	while (!InFlightPaths.IsEmpty())
	{
		const TSharedPtr<FStreamableHandle> Handle = LoadHandles.Last();
		const int32 BatchId = LastBatchId;
		Handle->WaitUntilComplete();
		// The async completion delegate may be deferred by the StreamableManager.
		HandleLoaded(BatchId);
	}
}

void FASMonsterPreloadRequest::TickPresentation(const UWorld& World)
{
	if (PresentationState == EPresentationState::WaitingForShaders)
	{
		if (UpdatePresentationShaders(World)) return;
		PrecachePresentationPSOs();
		PresentationState = EPresentationState::WaitingForPSOs;
	}
	if (PresentationState != EPresentationState::WaitingForPSOs) return;

	PresentationPSOEvents.RemoveAll([](const FGraphEventRef& Event) { return !Event || Event->IsComplete(); });
	if (PresentationPSOEvents.IsEmpty()) Finish();
}

bool FASMonsterPreloadRequest::UpdatePresentationShaders(const UWorld& World) const
{
	bool bCompiling = false;
#if WITH_EDITOR
	if (const FSceneInterface* Scene = World.Scene)
	{
		for (const TWeakObjectPtr<UMaterialInterface>& Material : Materials)
		{
			UMaterialInterface* Asset = Material.Get();
			FMaterialResource* Resource = Asset ? Asset->GetMaterialResource(Scene->GetShaderPlatform()) : nullptr;
			if (Resource && !Resource->IsGameThreadShaderMapComplete())
			{
				// The engine deduplicates submissions of the same priority for on-demand shader jobs.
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
			// Poll also submits compilation deferred by Niagara's on-demand loading.
			Asset->PollForCompilationComplete();
			bCompiling |= Asset->HasOutstandingCompilationRequests(true);
		}
	}
#endif
	return bCompiling;
}

void FASMonsterPreloadRequest::PrecachePresentationPSOs()
{
	for (const TWeakObjectPtr<UNiagaraSystem>& System : NiagaraSystems)
	{
		if (UNiagaraSystem* Asset = System.Get())
		{
			Asset->PrecacheAssetPSOs();
			if (const FGraphEventRef& Event = Asset->GetPrecachePSOsEvent(); Event && !Event->IsComplete())
			{
				PresentationPSOEvents.Add(Event);
			}
		}
	}

#if UE_WITH_PSO_PRECACHING
	if (IsComponentPSOPrecachingEnabled())
	{
		// Match UDecalComponent::PrecachePSOs, including Blueprint-supplied trap decals.
		FPSOPrecacheVertexFactoryDataList VertexFactories;
		VertexFactories.Emplace(&FLocalVertexFactory::StaticType);
		const FPSOPrecacheParams Params;
		for (const TWeakObjectPtr<UMaterialInterface>& Material : Materials)
		{
			UMaterialInterface* Asset = Material.Get();
			if (!Asset || Asset->HasAnyFlags(RF_NeedPostLoad) || Asset->GetMaterial()->MaterialDomain != MD_DeferredDecal) continue;
			TArray<FMaterialPSOPrecacheRequestID> RequestIds;
			PresentationPSOEvents.Append(Asset->PrecachePSOs(VertexFactories, Params, EPSOPrecachePriority::High, RequestIds));
		}
	}
#endif
}

void FASMonsterPreloadRequest::Finish(const FString& FailedAsset)
{
	if (HasZoneAssetPreload() && !FailedAsset.IsEmpty())
	{
		UE_LOG(LogASMonsterAssetPreload, Warning, TEXT("Could not preload %s for %s"), *FailedAsset, *ZoneWorld);
	}
	bReady = FailedAsset.IsEmpty();
	PresentationState = EPresentationState::Finished;
	FOnFinished Callback = MoveTemp(Completion);
	Callback.ExecuteIfBound(FailedAsset);
}
