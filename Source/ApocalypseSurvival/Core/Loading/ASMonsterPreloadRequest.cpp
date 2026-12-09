#include "Core/Loading/ASMonsterPreloadRequest.h"

#include "Abilities/GameplayAbility.h"
#include "AbilitySystemGlobals.h"
#include "Animation/AnimSequenceBase.h"
#include "AssetRegistry/AssetRegistryModule.h"
#include "Characters/Enemy/ASMonsterCharacter.h"
#include "Characters/Enemy/BossSpider/ASBossSpiderEgg.h"
#include "Characters/Enemy/Data/ASMonsterAttackIndicatorSettings.h"
#include "Characters/Enemy/Data/ASMonsterDefinition.h"
#include "Characters/Enemy/Data/ASMonsterPatternSet.h"
#include "Components/ActorComponent.h"
#include "Components/SkinnedMeshComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Core/Framework/ASGameMode.h"
#include "Core/Loading/ASMonsterAssetPreloadDependencies.h"
#include "Core/Loading/ASMonsterAssetPreloadRoots.h"
#include "Core/Settings/ASFrontendSettings.h"
#include "Core/Spawn/ASMonsterSpawnPoint.h"
#include "Core/UI/ViewModels/ASStatusEffectListViewModel.h"
#include "Engine/AssetManager.h"
#include "Engine/BlueprintGeneratedClass.h"
#include "Engine/DataTable.h"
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
#include "MapSystem/Zone/ASMapZone.h"
#include "Mass/Monster/Audio/ASMonsterAudioSettings.h"
#include "Mass/Monster/Testing/ASMassMonsterFunctionalTestActor.h"
#include "MassEntityConfigAsset.h"
#include "MaterialShared.h"
#include "Materials/Material.h"
#include "Misc/App.h"
#include "NiagaraEmitterHandle.h"
#include "NiagaraRendererProperties.h"
#include "NiagaraSystem.h"
#include "PSOPrecache.h"
#include "PSOPrecacheMaterial.h"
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
	const AASGameMode* Mode = Cast<AASGameMode>(Destination.GetAuthGameMode());
	if (!Mode)
	{
		Mode = FindGameModeDefaults(Destination);
	}

	TSet<FSoftObjectPath> SpawnPaths;
	bool bHasLegacySpawnPoints = false;
	TSet<const ULevel*> Levels;
	for (const UWorld* World : Worlds)
	{
		if (!World) continue;
		Levels.Add(World->PersistentLevel);
		for (const ULevel* Level : World->GetLevels()) Levels.Add(Level);
	}
	for (const ULevel* Level : Levels)
	{
		if (!Level) continue;
		for (AActor* Actor : Level->Actors)
		{
			if (const AASMapZone* Zone = Cast<AASMapZone>(Actor))
			{
				ASMonsterAssetPreloadRoots::AppendCampTableRoots(Zone->GetCampTable(), SpawnPaths);
			}
			else if (const AASQuestMonsterSpawner* Spawner = Cast<AASQuestMonsterSpawner>(Actor))
			{
				SpawnPaths.Add(Spawner->MonsterClass.ToSoftObjectPath());
				OptionalPaths.Add(Spawner->QuestDefinition.ToSoftObjectPath());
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
			else if (const AASMassMonsterFunctionalTestActor* Test = Cast<AASMassMonsterFunctionalTestActor>(Actor))
			{
				SpawnPaths.Add(FSoftObjectPath(Test->GetEntityConfig()));
			}
		}
	}

	const UASMapDefinition* Map = ASMonsterAssetPreloadRoots::FindMapDefinition(Destination);
	const UASSpawnDefinition* Spawn = Map ? Map->SpawnDefinition.Get() : nullptr;
	if (Spawn) ASMonsterAssetPreloadRoots::AppendNightWaveTableRoots(Spawn->NightWaveTable, SpawnPaths);
	if (Mode)
	{
		// The match can fall back to legacy spawns if zone activation fails.
		Mode->GatherLegacyMonsterPreloadPaths(SpawnPaths, bHasLegacySpawnPoints);
	}

	StartMapAssets(Destination, Mode, MoveTemp(SpawnPaths));
}

void FASMonsterPreloadRequest::StartMapAssets(const UWorld& World, const AASGameMode* Mode,
	TSet<FSoftObjectPath> SpawnRoots)
{
	bPreparePresentation = World.GetNetMode() != NM_DedicatedServer;
	DestinationWorld = World.GetOutermost()->GetName();
	TSet<FSoftObjectPath> BossRoots;
	if (Mode) Mode->GatherBossPreloadPaths(BossRoots);
	SpawnRoots.Append(BossRoots);
	SpawnRoots.Remove(FSoftObjectPath());
	RegistryRoots = MoveTemp(SpawnRoots);
	for (const FSoftObjectPath& Root : RegistryRoots) QueuePath(Root);
	if (!RegistryRoots.IsEmpty())
	{
		VisitObject(GetDefault<UASMonsterAttackIndicatorSettings>());
		if (bPreparePresentation)
		{
			const UASMonsterAudioSettings* Audio = GetDefault<UASMonsterAudioSettings>();
			OptionalPaths.Add(Audio->DefaultExplosionSound.ToSoftObjectPath());
			OptionalPaths.Add(Audio->BedSound.ToSoftObjectPath());
			OptionalPaths.Add(Audio->ZombieBedSound.ToSoftObjectPath());
			OptionalPaths.Add(Audio->BedAttenuation.ToSoftObjectPath());
		}
	}
	if (bPreparePresentation && !RegistryRoots.IsEmpty())
	{
		// The monster audio director loads these synchronously when the game map world initializes.
		const UASMonsterAudioSettings* Audio = GetDefault<UASMonsterAudioSettings>();
		for (int32 Event = 0; Event < ASMassMonsterAudioEventCount; ++Event)
			OptionalPaths.Add(Audio->GetRule(static_cast<EASMassMonsterAudioEvent>(Event)).Concurrency.ToSoftObjectPath());
		for (const FASMonsterActorAudioBinding& Binding : Audio->ActorAudioProfiles)
		{
			OptionalPaths.Add(Binding.ActorClass.ToSoftObjectPath());
			OptionalPaths.Add(Binding.Profile.ToSoftObjectPath());
		}
		for (const FASMonsterMontageAudioEvent& Entry : Audio->MontageAudioEvents) OptionalPaths.Add(Entry.Montage.ToSoftObjectPath());
		OptionalPaths.Remove(FSoftObjectPath());
		// Audio profiles can name required monster classes; a failed required root must still fail the preload.
		for (const FSoftObjectPath& Root : RegistryRoots) OptionalPaths.Remove(Root);
	}
	if (!BossRoots.IsEmpty())
	{
		const UASFrontendSettings* Frontend = GetDefault<UASFrontendSettings>();
		if (bPreparePresentation) OptionalPaths.Add(Frontend->BossHealthBarWidgetClass.ToSoftObjectPath());
		OptionalPaths.Add(Frontend->StatusEffectIconTable.ToSoftObjectPath());
	}
	for (const FSoftObjectPath& Path : OptionalPaths) QueuePath(Path);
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
		if (Class->IsChildOf<AASBossSpiderEgg>())
		{
			TSet<FSoftObjectPath> Hatchlings;
			AASBossSpiderEgg::GatherHatchlingPreloadPaths(Hatchlings);
			RegistryRoots.Append(Hatchlings);
			for (const FSoftObjectPath& Path : Hatchlings) QueuePath(Path);
		}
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
	if (const UDataTable* Table = Cast<UDataTable>(Object);
		bPreparePresentation && Table && Table->GetRowStruct() == FASStatusEffectIconRow::StaticStruct())
	{
		Table->ForeachRow<FASStatusEffectIconRow>(TEXT("MatchMonsterPreload"),
			[this](const FName&, const FASStatusEffectIconRow& Row)
			{
				const FSoftObjectPath Icon = Row.Icon.ToSoftObjectPath();
				OptionalPaths.Add(Icon);
				QueuePath(Icon);
			});
		return;
	}
	if (bPreparePresentation && !RegistryRoots.IsEmpty()
		&& (Object->IsA<UStaticMeshComponent>() || Object->IsA<USkinnedMeshComponent>()))
	{
		UMeshComponent* MeshComponent = CastChecked<UMeshComponent>(const_cast<UObject*>(Object));
		MeshComponents.Add(MeshComponent);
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

void FASMonsterPreloadRequest::QueueRegistryDependencies()
{
	bRegistryDependenciesQueued = true;
	RegistryRoots.Append(CuePaths);
	IAssetRegistry& Registry = FModuleManager::LoadModuleChecked<FAssetRegistryModule>(TEXT("AssetRegistry")).Get();
	Registry.WaitForCompletion();
	const TArray<FSoftObjectPath> Roots = RegistryRoots.Array();
	TArray<FSoftObjectPath> Dependencies;
	ASMonsterAssetPreload::GatherDependencies(Registry, Roots, Dependencies);
	for (const FSoftObjectPath& Path : Dependencies) QueuePath(Path);
}

void FASMonsterPreloadRequest::LoadPendingPaths()
{
	if (PendingPaths.IsEmpty() && !RegistryRoots.IsEmpty() && !bRegistryDependenciesQueued)
	{
		QueueRegistryDependencies();
	}
	if (PendingPaths.IsEmpty())
	{
		if (RequestedPaths.IsEmpty() || !bPreparePresentation || !FApp::CanEverRender() || IsRunningDedicatedServer())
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
			if (bRegistryDependenciesQueued || OptionalPaths.Contains(Path))
			{
				UE_LOG(LogASMonsterAssetPreload, Warning, TEXT("Optional preload dependency unavailable: %s"), *Path.ToString());
				continue;
			}
			Finish(Path.ToString());
			return;
		}
		if (bRegistryDependenciesQueued) VisitPresentationReference(Object);
		else VisitObject(Object);
	}
	if (!bRegistryDependenciesQueued) QueueGameplayCues();
	LoadPendingPaths();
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

bool FASMonsterPreloadRequest::UpdatePresentationShaders(const UWorld& World)
{
	bool bCompiling = false;
#if WITH_EDITOR
	if (!bCollectedMeshMaterials)
	{
		for (const TWeakObjectPtr<UMeshComponent>& MeshComponent : MeshComponents)
		{
			const UMeshComponent* Component = MeshComponent.Get();
			bCompiling |= Component && Component->IsCompiling();
		}
		if (!bCompiling)
		{
			for (const TWeakObjectPtr<UMeshComponent>& MeshComponent : MeshComponents)
			{
				const UMeshComponent* Component = MeshComponent.Get();
				if (!Component) continue;
				TArray<UMaterialInterface*> UsedMaterials;
				Component->GetUsedMaterials(UsedMaterials);
				for (const UMaterialInterface* Material : UsedMaterials) VisitObject(Material);
			}
			bCollectedMeshMaterials = true;
		}
	}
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
				// Loaded systems queue at Medium; keep them ahead of the map's component PSOs.
				BoostPSOPriority(EPSOPrecachePriority::High, Asset->GetMaterialPSOPrecacheRequestIDs());
			}
		}
	}

#if UE_WITH_PSO_PRECACHING
	if (IsComponentPSOPrecachingEnabled())
	{
		for (const TWeakObjectPtr<UMeshComponent>& MeshComponent : MeshComponents)
		{
			UMeshComponent* Component = MeshComponent.Get();
			if (!Component) continue;
			FPSOPrecacheParams Params;
			FMaterialInterfacePSOPrecacheParamsList MeshParams;
			Component->SetupPrecachePSOParams(Params);
			Component->CollectPSOPrecacheData(Params, MeshParams);
			TArray<FMaterialPSOPrecacheRequestID> RequestIds;
			PrecacheMaterialPSOs(MeshParams, RequestIds, PresentationPSOEvents);
			BoostPSOPriority(EPSOPrecachePriority::High, RequestIds);
		}

		// Match UDecalComponent::PrecachePSOs, including Blueprint-supplied trap decals.
		FPSOPrecacheVertexFactoryDataList VertexFactories;
		VertexFactories.Emplace(&FLocalVertexFactory::StaticType);
		const FPSOPrecacheParams Params;
		for (const TWeakObjectPtr<UMaterialInterface>& Material : Materials)
		{
			UMaterialInterface* Asset = Material.Get();
			if (!Asset || Asset->HasAnyFlags(RF_NeedPostLoad) || Asset->GetMaterial()->MaterialDomain != MD_DeferredDecal) continue;
			TArray<FMaterialPSOPrecacheRequestID> RequestIds;
			PresentationPSOEvents.Append(Asset->PrecachePSOs(
				VertexFactories, Params, EPSOPrecachePriority::High, RequestIds));
		}
	}
#endif
}

void FASMonsterPreloadRequest::Finish(const FString& FailedAsset)
{
	if (!FailedAsset.IsEmpty())
	{
		UE_LOG(LogASMonsterAssetPreload, Warning, TEXT("Could not preload %s for %s"), *FailedAsset, *DestinationWorld);
	}
	bReady = FailedAsset.IsEmpty();
	PresentationState = EPresentationState::Finished;
	FOnFinished Callback = MoveTemp(Completion);
	Callback.ExecuteIfBound(FailedAsset);
}
