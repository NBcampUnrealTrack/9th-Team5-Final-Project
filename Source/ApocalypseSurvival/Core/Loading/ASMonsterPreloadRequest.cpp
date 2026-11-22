#include "Core/Loading/ASMonsterPreloadRequest.h"

#include "Abilities/GameplayAbility.h"
#include "AbilitySystemGlobals.h"
#include "Animation/AnimSequenceBase.h"
#include "Characters/Enemy/ASMonsterCharacter.h"
#include "Characters/Enemy/Data/ASMonsterAttackIndicatorSettings.h"
#include "Characters/Enemy/Data/ASMonsterDefinition.h"
#include "Characters/Enemy/Data/ASMonsterPatternSet.h"
#include "Components/ActorComponent.h"
#include "Core/Framework/ASGameMode.h"
#include "Core/Spawn/ASMonsterSpawnPoint.h"
#include "Engine/AssetManager.h"
#include "Engine/BlueprintGeneratedClass.h"
#include "Engine/Level.h"
#include "Engine/SCS_Node.h"
#include "Engine/StreamableManager.h"
#include "Engine/World.h"
#include "GameFramework/WorldSettings.h"
#include "GameMapsSettings.h"
#include "GameplayCueManager.h"
#include "GameplayCueNotify_Static.h"
#include "GameplayCueSet.h"
#include "GameplayEffect.h"
#include "MapSystem/Spawn/ASSpawnDefinition.h"
#include "MapSystem/Spawn/ASSpawnTypes.h"
#include "MapSystem/Zone/ASMapDefinition.h"
#include "MapSystem/Zone/ASMapLevelValidation.h"
#include "MapSystem/Zone/ASMapZone.h"
#include "MassEntityConfigAsset.h"
#include "Quests/World/ASQuestMonsterSpawner.h"
#include "UObject/UnrealType.h"

#include <type_traits>

namespace
{
	template <typename TRow>
	void GatherSpawnTable(const UDataTable* Table, TSet<FSoftObjectPath>& OutPaths)
	{
		if (!Table || Table->GetRowStruct() != TRow::StaticStruct()) return;
		Table->ForeachRow<TRow>(TEXT("MonsterPreload"), [&OutPaths](const FName&, const TRow& Row)
		{
			if constexpr (std::is_same_v<TRow, FASZoneCampRow>)
			{
				if (Row.Weight <= 0.f) return;
			}
			for (const FASMonsterSpawnGroupUnitEntry& Unit : Row.Units)
			{
				if (Unit.Count > 0) OutPaths.Add(Unit.GetSpawnAssetPath());
			}
		});
	}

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
				GatherSpawnTable<FASZoneCampRow>(Zone->GetCampTable(), SpawnPaths);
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
	if (Spawn) GatherSpawnTable<FASZoneNightWaveRow>(Spawn->NightWaveTable, SpawnPaths);
	Mode->GatherMonsterPreloadPaths(SpawnPaths, !bUseZoneSpawn, bHasLegacySpawnPoints);

	for (const FSoftObjectPath& Path : SpawnPaths) QueuePath(Path);
	if (!PendingPaths.IsEmpty())
	{
		QueuePath(GetDefault<UASMonsterAttackIndicatorSettings>()->DefaultIndicatorClass.ToSoftObjectPath());
	}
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

void FASMonsterPreloadRequest::LoadPendingPaths()
{
	if (PendingPaths.IsEmpty())
	{
		Finish();
		return;
	}
	TArray<FSoftObjectPath> Paths = MoveTemp(PendingPaths);
	PendingPaths.Reset();
	TSharedPtr<FStreamableHandle> Handle = UAssetManager::GetStreamableManager().RequestAsyncLoad(
		Paths, FStreamableDelegate::CreateSP(AsShared(), &FASMonsterPreloadRequest::HandleLoaded, Paths),
		FStreamableManager::DefaultAsyncLoadPriority, false, true, TEXT("MatchMonsterPreload"));
	if (!Handle)
	{
		Finish(Paths[0].ToString());
		return;
	}
	LoadHandles.Add(Handle);
	Handle->StartStalledHandle();
}

void FASMonsterPreloadRequest::HandleLoaded(TArray<FSoftObjectPath> Paths)
{
	const FStreamableManager& Streamable = UAssetManager::GetStreamableManager();
	for (const FSoftObjectPath& Path : Paths)
	{
		UObject* Object = Streamable.ResolveRedirects(Path).ResolveObject();
		if (!Object)
		{
			Finish(Path.ToString());
			return;
		}
		VisitObject(Object);
	}
	QueueGameplayCues();
	LoadPendingPaths();
}

void FASMonsterPreloadRequest::Finish(const FString& FailedAsset)
{
	bReady = FailedAsset.IsEmpty();
	FOnFinished Callback = MoveTemp(Completion);
	Callback.ExecuteIfBound(FailedAsset);
}
