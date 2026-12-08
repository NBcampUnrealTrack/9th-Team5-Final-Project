#include "ASHumanoidBossVfxAuthoringCommandlet.h"

#include "AssetRegistry/AssetRegistryModule.h"
#include "Engine/Blueprint.h"
#include "GameplayCueNotify_Actor.h"
#include "GAS/Characters/Enemies/Abilities/ASHumanoidBossChargeAbility.h"
#include "GAS/Characters/Enemies/Abilities/ASMonsterPatternAbility.h"
#include "GAS/Characters/Enemies/Abilities/ASHumanoidBossVfxTags.h"
#include "GAS/GameplayCues/ASHumanoidBossGroundImpactCue.h"
#include "GAS/GameplayCues/ASHumanoidBossSwordTrailCue.h"
#include "Kismet2/BlueprintEditorUtils.h"
#include "Kismet2/KismetEditorUtilities.h"
#include "HAL/PlatformFileManager.h"
#include "Misc/Parse.h"
#include "Misc/PackageName.h"
#include "Misc/Paths.h"
#include "NiagaraEmitter.h"
#include "NiagaraEmitterHandle.h"
#include "NiagaraEffectType.h"
#include "NiagaraRendererProperties.h"
#include "NiagaraScript.h"
#include "NiagaraSystem.h"
#include "Distributions/DistributionFloatUniform.h"
#include "Particles/Lifetime/ParticleModuleLifetime.h"
#include "Particles/ParticleEmitter.h"
#include "Particles/ParticleLODLevel.h"
#include "Particles/ParticleModule.h"
#include "Particles/ParticleSystem.h"
#include "Particles/TypeData/ParticleModuleTypeDataMesh.h"
#include "Particles/ParticleModuleRequired.h"
#include "Particles/Spawn/ParticleModuleSpawn.h"
#include "UObject/SavePackage.h"
#include "UObject/UnrealType.h"

namespace
{
const TCHAR* const SwordTrailBlueprintPath = TEXT("/Game/ApocalypseSurvival/GAS/GameplayCues/HumanoidBoss/GCN_HumanoidBoss_SwordTrail");
const TCHAR* const DefaultTrailSystemPath = TEXT("/Game/Resources/Skills/SlashTrail_SoftTofu/Niagara/Distortion_Only/NS_SlashTrail_Distortion_Only.NS_SlashTrail_Distortion_Only");

bool SaveVfxAsset(UObject* Asset)
{
	if (!Asset) return false;
	FSavePackageArgs Args;
	Args.TopLevelFlags = RF_Public | RF_Standalone;
	const FString Filename = FPackageName::LongPackageNameToFilename(Asset->GetOutermost()->GetName(), FPackageName::GetAssetPackageExtension());
	return UPackage::SavePackage(Asset->GetOutermost(), Asset, *Filename, Args);
}

FGameplayTag ReadCueTag(const TCHAR* AssetPath)
{
	UBlueprint* Blueprint = LoadObject<UBlueprint>(nullptr, AssetPath, nullptr, LOAD_NoWarn);
	const UClass* Class = Blueprint ? Blueprint->GeneratedClass.Get() : nullptr;
	const AGameplayCueNotify_Actor* Defaults = Class ? Cast<AGameplayCueNotify_Actor>(Class->GetDefaultObject()) : nullptr;
	const FStructProperty* Property = Defaults ? FindFProperty<FStructProperty>(Defaults->GetClass(), TEXT("GameplayCueTag")) : nullptr;
	const FGameplayTag* Tag = Property ? Property->ContainerPtrToValuePtr<FGameplayTag>(Defaults) : nullptr;
	return Tag ? *Tag : FGameplayTag();
}

void AssignCueTag(UBlueprint* Blueprint, const FGameplayTag& Tag)
{
	if (!Blueprint || !Blueprint->GeneratedClass || !Tag.IsValid()) return;
	AGameplayCueNotify_Actor* Defaults = Cast<AGameplayCueNotify_Actor>(Blueprint->GeneratedClass->GetDefaultObject());
	FStructProperty* Property = Defaults ? FindFProperty<FStructProperty>(Defaults->GetClass(), TEXT("GameplayCueTag")) : nullptr;
	if (Property)
	{
		if (FGameplayTag* Value = Property->ContainerPtrToValuePtr<FGameplayTag>(Defaults)) *Value = Tag;
	}
}

void AssignTrailSystem(UBlueprint* Blueprint, UNiagaraSystem* System)
{
	if (!Blueprint || !Blueprint->GeneratedClass || !System) return;
	UObject* Defaults = Blueprint->GeneratedClass->GetDefaultObject();
	FObjectProperty* Property = FindFProperty<FObjectProperty>(Defaults->GetClass(), TEXT("TrailSystem"));
	if (Property) Property->SetObjectPropertyValue_InContainer(Defaults, System);
}

bool AuthorSwordTrailCue(const FString& TrailPath)
{
	UBlueprint* Blueprint = LoadObject<UBlueprint>(nullptr, SwordTrailBlueprintPath, nullptr, LOAD_NoWarn);
	if (!Blueprint)
	{
		const FString AssetFilename = FPackageName::LongPackageNameToFilename(SwordTrailBlueprintPath, FPackageName::GetAssetPackageExtension());
		FPlatformFileManager::Get().GetPlatformFile().CreateDirectoryTree(*FPaths::GetPath(AssetFilename));
		Blueprint = FKismetEditorUtilities::CreateBlueprint(AASHumanoidBossSwordTrailCue::StaticClass(), CreatePackage(SwordTrailBlueprintPath),
			TEXT("GCN_HumanoidBoss_SwordTrail"), BPTYPE_Normal, UBlueprint::StaticClass(), UBlueprintGeneratedClass::StaticClass());
		if (!Blueprint) return false;
		FKismetEditorUtilities::CompileBlueprint(Blueprint);
		if (Blueprint->Status == BS_Error) return false;
	}
	UNiagaraSystem* System = LoadObject<UNiagaraSystem>(nullptr, *TrailPath, nullptr, LOAD_NoWarn);
	if (!System)
	{
		UE_LOG(LogTemp, Warning, TEXT("[HumanoidBossVFX] TrailSystem not found: %s"), *TrailPath);
		return false;
	}
	AssignTrailSystem(Blueprint, System);
	AssignCueTag(Blueprint, FGameplayTag::RequestGameplayTag(TEXT("GameplayCue.HumanoidBoss.SwordTrail")));
	FBlueprintEditorUtils::MarkBlueprintAsModified(Blueprint);
	if (!SaveVfxAsset(Blueprint)) return false;
	UE_LOG(LogTemp, Display, TEXT("[HumanoidBossVFX] SwordTrailCue=%s TrailSystem=%s"), SwordTrailBlueprintPath, *System->GetPathName());
	return true;
}

/** Sets ChargeTrailCueTag on a charge ability when it is still empty. */
void AssignChargeTrail(UASMonsterPatternAbility* Defaults, const FGameplayTag& Tag)
{
	FStructProperty* TagProperty = FindFProperty<FStructProperty>(Defaults->GetClass(), TEXT("ChargeTrailCueTag"));
	FGameplayTag* Value = TagProperty ? TagProperty->ContainerPtrToValuePtr<FGameplayTag>(Defaults) : nullptr;
	if (Value && !Value->IsValid()) *Value = Tag;
}

/** Sets ChargeDustCueTag on a charge ability when it is still empty. */
void AssignChargeDust(UASMonsterPatternAbility* Defaults, const FGameplayTag& Tag)
{
	FStructProperty* TagProperty = FindFProperty<FStructProperty>(Defaults->GetClass(), TEXT("ChargeDustCueTag"));
	FGameplayTag* Value = TagProperty ? TagProperty->ContainerPtrToValuePtr<FGameplayTag>(Defaults) : nullptr;
	if (Value && !Value->IsValid()) *Value = Tag;
}

/** Creates (or updates) a ground cue that plays a Cascade particle system. */
bool AuthorCascadeGroundCue(const FString& BlueprintPath, const FString& SystemPath, const TCHAR* TagName,
	const TArray<TPair<FName, FString>>& Overrides = {})
{
	UBlueprint* Blueprint = LoadObject<UBlueprint>(nullptr, *BlueprintPath, nullptr, LOAD_NoWarn);
	if (!Blueprint)
	{
		const FString AssetFilename = FPackageName::LongPackageNameToFilename(BlueprintPath, FPackageName::GetAssetPackageExtension());
		FPlatformFileManager::Get().GetPlatformFile().CreateDirectoryTree(*FPaths::GetPath(AssetFilename));
		Blueprint = FKismetEditorUtilities::CreateBlueprint(UASHumanoidBossGroundImpactCue::StaticClass(), CreatePackage(*BlueprintPath),
			*FPackageName::GetShortName(BlueprintPath), BPTYPE_Normal, UBlueprint::StaticClass(), UBlueprintGeneratedClass::StaticClass());
		if (!Blueprint) return false;
		FKismetEditorUtilities::CompileBlueprint(Blueprint);
		if (Blueprint->Status == BS_Error) return false;
	}
	UParticleSystem* System = LoadObject<UParticleSystem>(nullptr, *SystemPath, nullptr, LOAD_NoWarn);
	if (!System)
	{
		UE_LOG(LogTemp, Warning, TEXT("[HumanoidBossVFX] Cascade system not found: %s"), *SystemPath);
		return false;
	}
	UObject* Defaults = Blueprint->GeneratedClass->GetDefaultObject();
	if (FObjectProperty* Property = FindFProperty<FObjectProperty>(Defaults->GetClass(), TEXT("CascadeSystem"))) Property->SetObjectPropertyValue_InContainer(Defaults, System);
	if (FStructProperty* TagProperty = FindFProperty<FStructProperty>(Defaults->GetClass(), TEXT("GameplayCueTag")))
	{
		if (FGameplayTag* Value = TagProperty->ContainerPtrToValuePtr<FGameplayTag>(Defaults)) *Value = FGameplayTag::RequestGameplayTag(TagName);
	}
	if (FNameProperty* NameProperty = FindFProperty<FNameProperty>(Defaults->GetClass(), TEXT("GameplayCueName"))) NameProperty->SetPropertyValue_InContainer(Defaults, FName(TagName));
	for (const TPair<FName, FString>& Override : Overrides)
	{
		FProperty* Property = FindFProperty<FProperty>(Defaults->GetClass(), Override.Key);
		if (!Property || !Property->ImportText_Direct(*Override.Value, Property->ContainerPtrToValuePtr<void>(Defaults), Defaults, PPF_None))
			UE_LOG(LogTemp, Warning, TEXT("[HumanoidBossVFX] Could not set %s=%s on %s"), *Override.Key.ToString(), *Override.Value, *BlueprintPath);
	}
	FBlueprintEditorUtils::MarkBlueprintAsModified(Blueprint);
	if (!SaveVfxAsset(Blueprint)) return false;
	UE_LOG(LogTemp, Display, TEXT("[HumanoidBossVFX] CascadeCue=%s System=%s"), *BlueprintPath, *System->GetPathName());
	return true;
}

bool AuthorGroundImpactCue(const FString& BlueprintPath, const FString& SystemPath, const TCHAR* TagName, int32 SpawnCount, float InstanceScale)
{
	UBlueprint* Blueprint = LoadObject<UBlueprint>(nullptr, *BlueprintPath, nullptr, LOAD_NoWarn);
	if (!Blueprint)
	{
		const FString AssetFilename = FPackageName::LongPackageNameToFilename(BlueprintPath, FPackageName::GetAssetPackageExtension());
		FPlatformFileManager::Get().GetPlatformFile().CreateDirectoryTree(*FPaths::GetPath(AssetFilename));
		Blueprint = FKismetEditorUtilities::CreateBlueprint(UASHumanoidBossGroundImpactCue::StaticClass(), CreatePackage(*BlueprintPath),
			*FPackageName::GetShortName(BlueprintPath), BPTYPE_Normal, UBlueprint::StaticClass(), UBlueprintGeneratedClass::StaticClass());
		if (!Blueprint) return false;
		FKismetEditorUtilities::CompileBlueprint(Blueprint);
		if (Blueprint->Status == BS_Error) return false;
	}
	UNiagaraSystem* System = LoadObject<UNiagaraSystem>(nullptr, *SystemPath, nullptr, LOAD_NoWarn);
	if (!System)
	{
		UE_LOG(LogTemp, Warning, TEXT("[HumanoidBossVFX] Ground impact system not found: %s"), *SystemPath);
		return false;
	}
	UObject* Defaults = Blueprint->GeneratedClass->GetDefaultObject();
	if (FObjectProperty* Property = FindFProperty<FObjectProperty>(Defaults->GetClass(), TEXT("ImpactSystem"))) Property->SetObjectPropertyValue_InContainer(Defaults, System);
	if (FStructProperty* TagProperty = FindFProperty<FStructProperty>(Defaults->GetClass(), TEXT("GameplayCueTag")))
	{
		if (FGameplayTag* Value = TagProperty->ContainerPtrToValuePtr<FGameplayTag>(Defaults)) *Value = FGameplayTag::RequestGameplayTag(TagName);
	}
	if (SpawnCount > 1)
	{
		FIntProperty* CountProperty = FindFProperty<FIntProperty>(Defaults->GetClass(), TEXT("SpawnCount"));
		int32 Current = 1;
		if (CountProperty) CountProperty->GetValue_InContainer(Defaults, &Current);
		// 1 is the class default; 6 and 20 are values earlier runs of this commandlet wrote. Anything else was tuned by hand.
		if (CountProperty && (Current <= 1 || Current == 6 || Current == 20))
		{
			CountProperty->SetPropertyValue_InContainer(Defaults, SpawnCount);
			if (FFloatProperty* Scale = FindFProperty<FFloatProperty>(Defaults->GetClass(), TEXT("SpreadInstanceScale"))) Scale->SetPropertyValue_InContainer(Defaults, InstanceScale);
			const TPair<const TCHAR*, int32> Counts[] = {{TEXT("MinPiecesPerCopy"), 2}, {TEXT("MaxPiecesPerCopy"), 3},
				{TEXT("PuffCount"), 0}, {TEXT("SparkCount"), 0}, {TEXT("LightCount"), 0}};
			for (const TPair<const TCHAR*, int32>& Entry : Counts)
			{
				if (FIntProperty* Property = FindFProperty<FIntProperty>(Defaults->GetClass(), Entry.Key)) Property->SetPropertyValue_InContainer(Defaults, Entry.Value);
			}
		}
	}
	if (FNameProperty* NameProperty = FindFProperty<FNameProperty>(Defaults->GetClass(), TEXT("GameplayCueName"))) NameProperty->SetPropertyValue_InContainer(Defaults, FName(TagName));
	FBlueprintEditorUtils::MarkBlueprintAsModified(Blueprint);
	if (!SaveVfxAsset(Blueprint)) return false;
	UE_LOG(LogTemp, Display, TEXT("[HumanoidBossVFX] GroundCue=%s System=%s"), *BlueprintPath, *System->GetPathName());
	return true;
}

/** The debris system loops forever, so it is removed from attacks that earlier runs added it to. */
void RemoveCueTag(UASMonsterPatternAbility* Defaults, const FGameplayTag& Tag)
{
	FArrayProperty* Array = FindFProperty<FArrayProperty>(Defaults->GetClass(), TEXT("HitCues"));
	FStructProperty* EntryProperty = Array ? CastField<FStructProperty>(Array->Inner) : nullptr;
	FStructProperty* TagProperty = EntryProperty ? FindFProperty<FStructProperty>(EntryProperty->Struct, TEXT("CueTag")) : nullptr;
	if (!Array || !EntryProperty || !TagProperty || !Tag.IsValid()) return;
	FScriptArrayHelper Helper(Array, Array->ContainerPtrToValuePtr<void>(Defaults));
	for (int32 Index = Helper.Num() - 1; Index >= 0; --Index)
	{
		const FGameplayTag* Value = TagProperty->ContainerPtrToValuePtr<FGameplayTag>(Helper.GetRawPtr(Index));
		if (Value && *Value == Tag) Helper.RemoveValues(Index, 1);
	}
}

bool AssignCueArray(UASMonsterPatternAbility* Defaults, const TArray<FGameplayTag>& Tags)
{
	FArrayProperty* Array = FindFProperty<FArrayProperty>(Defaults->GetClass(), TEXT("HitCues"));
	FStructProperty* EntryProperty = Array ? CastField<FStructProperty>(Array->Inner) : nullptr;
	FStructProperty* TagProperty = EntryProperty ? FindFProperty<FStructProperty>(EntryProperty->Struct, TEXT("CueTag")) : nullptr;
	if (!Array || !EntryProperty || !TagProperty) return false;
	FScriptArrayHelper Helper(Array, Array->ContainerPtrToValuePtr<void>(Defaults));
	TSet<FGameplayTag> Existing;
	for (int32 Index = 0; Index < Helper.Num(); ++Index)
	{
		if (const FGameplayTag* Value = TagProperty->ContainerPtrToValuePtr<FGameplayTag>(Helper.GetRawPtr(Index))) Existing.Add(*Value);
	}
	for (const FGameplayTag& Tag : Tags)
	{
		if (!Tag.IsValid() || Existing.Contains(Tag)) continue;
		const int32 Index = Helper.AddValue();
		void* Entry = Helper.GetRawPtr(Index);
		if (FGameplayTag* Value = TagProperty->ContainerPtrToValuePtr<FGameplayTag>(Entry)) *Value = Tag;
	}
	return true;
}

void ClearSwingTrail(UASMonsterPatternAbility* Defaults)
{
	FStructProperty* TagProperty = FindFProperty<FStructProperty>(Defaults->GetClass(), TEXT("SwingTrailCueTag"));
	FGameplayTag* Tag = TagProperty ? TagProperty->ContainerPtrToValuePtr<FGameplayTag>(Defaults) : nullptr;
	if (!Tag || *Tag != FGameplayTag::RequestGameplayTag(TEXT("GameplayCue.HumanoidBoss.SwordTrail"))) return;
	*Tag = FGameplayTag();
	if (FFloatProperty* Lead = FindFProperty<FFloatProperty>(Defaults->GetClass(), TEXT("SwingTrailLeadTime"))) Lead->SetPropertyValue_InContainer(Defaults, 0.0f);
	if (FFloatProperty* Duration = FindFProperty<FFloatProperty>(Defaults->GetClass(), TEXT("SwingTrailDuration"))) Duration->SetPropertyValue_InContainer(Defaults, 0.0f);
}

void AssignSwingTrail(UASMonsterPatternAbility* Defaults)
{
	FStructProperty* TagProperty = FindFProperty<FStructProperty>(Defaults->GetClass(), TEXT("SwingTrailCueTag"));
	FGameplayTag* Tag = TagProperty ? TagProperty->ContainerPtrToValuePtr<FGameplayTag>(Defaults) : nullptr;
	if (!Tag || Tag->IsValid()) return;
	*Tag = FGameplayTag::RequestGameplayTag(TEXT("GameplayCue.HumanoidBoss.SwordTrail"));
	if (FFloatProperty* Lead = FindFProperty<FFloatProperty>(Defaults->GetClass(), TEXT("SwingTrailLeadTime"))) Lead->SetPropertyValue_InContainer(Defaults, 0.15f);
	if (FFloatProperty* Duration = FindFProperty<FFloatProperty>(Defaults->GetClass(), TEXT("SwingTrailDuration"))) Duration->SetPropertyValue_InContainer(Defaults, 0.35f);
}

bool IsTrailAbilityName(const FString& Name)
{
	return Name == TEXT("GA_Spin1H") || Name.StartsWith(TEXT("GA_Giant_1H_Attack_"))
		|| Name.StartsWith(TEXT("GA_Giant_2H_Attack_")) || Name == TEXT("GA_Combo2H") || Name == TEXT("GA_Kick2H");
}
}

UASHumanoidBossVfxAuthoringCommandlet::UASHumanoidBossVfxAuthoringCommandlet()
{
	IsEditor = true;
	IsClient = false;
	IsServer = false;
	LogToConsole = true;
}

int32 UASHumanoidBossVfxAuthoringCommandlet::Main(const FString& Params)
{
	// Diagnostic: -DumpParams=<niagara asset path> logs the user parameters (name and type) the system exposes, then exits.
	FString DumpPath;
	if (FParse::Value(*Params, TEXT("DumpParams="), DumpPath))
	{
		if (!DumpPath.Contains(TEXT("."))) DumpPath += TEXT(".") + FPackageName::GetShortName(DumpPath);
		UNiagaraSystem* Dumped = LoadObject<UNiagaraSystem>(nullptr, *DumpPath, nullptr, LOAD_NoWarn);
		if (!Dumped) { UE_LOG(LogTemp, Warning, TEXT("[HumanoidBossVFX] DumpParams: system not found: %s"), *DumpPath); return 1; }
		TArray<FNiagaraVariable> Variables;
		Dumped->GetExposedParameters().GetParameters(Variables);
		for (const FNiagaraVariable& Variable : Variables)
		{
			FString ParamValue = TEXT("?");
			if (const uint8* ParamBytes = Dumped->GetExposedParameters().GetParameterData(Variable))
			{
				if (Variable.GetType() == FNiagaraTypeDefinition::GetFloatDef()) ParamValue = FString::SanitizeFloat(*reinterpret_cast<const float*>(ParamBytes));
				else if (Variable.GetType() == FNiagaraTypeDefinition::GetColorDef()) ParamValue = reinterpret_cast<const FLinearColor*>(ParamBytes)->ToString();
			}
			UE_LOG(LogTemp, Display, TEXT("[HumanoidBossVFX] Param %s : %s = %s"), *Variable.GetName().ToString(), *Variable.GetType().GetName(), *ParamValue);
		}
		// Emitters, their renderers and the rapid iteration parameters (spawn rates, sizes, ...) of each script.
		const bool bDisableMeshes = FParse::Param(*Params, TEXT("DisableMeshRenderers"));
		bool bChanged = false;
		// -DisableEmitter="<name>" turns an emitter off; -SpawnScale=<f> -ScaleEmitters="A|B" scales the spawn count of those emitters.
		FString DisableEmitterName;
		FParse::Value(*Params, TEXT("DisableEmitter="), DisableEmitterName);
		float SpawnScale = 0.0f;
		FString ScaleEmitterList;
		const bool bScaleRequested = FParse::Value(*Params, TEXT("SpawnScale="), SpawnScale) && FParse::Value(*Params, TEXT("ScaleEmitters="), ScaleEmitterList) && SpawnScale > 0.0f;
		FString RapidList;
		FParse::Value(*Params, TEXT("SetRapid="), RapidList);
		TArray<FString> RapidAssignments;
		RapidList.ParseIntoArray(RapidAssignments, TEXT("|"));
		TArray<FString> ScaleEmitters;
		ScaleEmitterList.ParseIntoArray(ScaleEmitters, TEXT("|"));
		for (FNiagaraEmitterHandle& Handle : Dumped->GetEmitterHandles())
		{
			if (!DisableEmitterName.IsEmpty() && Handle.GetName().ToString() == DisableEmitterName && Handle.GetIsEnabled())
			{
				Handle.SetIsEnabled(false, *Dumped, false);
				bChanged = true;
				UE_LOG(LogTemp, Display, TEXT("[HumanoidBossVFX] Emitter %s switched off"), *DisableEmitterName);
			}
			FVersionedNiagaraEmitterData* Data = Handle.GetEmitterData();
			if (Data && bScaleRequested && ScaleEmitters.Contains(Handle.GetName().ToString()))
			{
				Data->ScalabilityOverrides.Overrides.Empty();
				FNiagaraEmitterScalabilityOverride Override;
				Override.bOverrideSpawnCountScale = true;
				Override.bScaleSpawnCount = true;
				Override.SpawnCountScale = SpawnScale;
				Data->ScalabilityOverrides.Overrides.Add(Override);
				bChanged = true;
				UE_LOG(LogTemp, Display, TEXT("[HumanoidBossVFX] Emitter %s spawn count scale %.2f"), *Handle.GetName().ToString(), SpawnScale);
			}
			UE_LOG(LogTemp, Display, TEXT("[HumanoidBossVFX] Emitter %s enabled=%d"), *Handle.GetName().ToString(), Handle.GetIsEnabled());
			if (!Data) continue;
			for (UNiagaraRendererProperties* Renderer : Data->GetRenderers())
			{
				if (!Renderer) continue;
				UE_LOG(LogTemp, Display, TEXT("[HumanoidBossVFX]   Renderer %s enabled=%d"), *Renderer->GetClass()->GetName(), Renderer->GetIsEnabled());
				if (bDisableMeshes && Renderer->GetClass()->GetName().Contains(TEXT("Mesh")) && Renderer->GetIsEnabled())
				{
					Renderer->SetIsEnabled(false);
					bChanged = true;
					UE_LOG(LogTemp, Display, TEXT("[HumanoidBossVFX]   -> disabled"));
				}
			}
			TArray<UNiagaraScript*> Scripts;
			Data->GetScripts(Scripts, true, false);
			for (UNiagaraScript* Script : Scripts)
			{
				if (!Script) continue;
				TArray<FNiagaraVariable> RapidVariables;
				Script->RapidIterationParameters.GetParameters(RapidVariables);
				for (const FNiagaraVariable& Variable : RapidVariables)
				{
					// -SetRapid="<parameter name>=<float>|..." writes float rapid iteration values (lifetimes, sizes, ...).
					for (const FString& Assignment : RapidAssignments)
					{
						FString Name, Number;
						if (Assignment.Split(TEXT("="), &Name, &Number) && Variable.GetType() == FNiagaraTypeDefinition::GetFloatDef() && Variable.GetName().ToString() == Name)
						{
							const float NewValue = FCString::Atof(*Number);
							Script->RapidIterationParameters.SetParameterData(reinterpret_cast<const uint8*>(&NewValue), Variable);
							bChanged = true;
							UE_LOG(LogTemp, Display, TEXT("[HumanoidBossVFX] Set %s = %.3f"), *Name, NewValue);
						}
					}
					const uint8* Bytes = Script->RapidIterationParameters.GetParameterData(Variable);
					FString Value = TEXT("?");
					if (Bytes && Variable.GetType() == FNiagaraTypeDefinition::GetFloatDef()) Value = FString::SanitizeFloat(*reinterpret_cast<const float*>(Bytes));
					else if (Bytes && Variable.GetType() == FNiagaraTypeDefinition::GetIntDef()) Value = FString::FromInt(*reinterpret_cast<const int32*>(Bytes));
					else if (Bytes && Variable.GetType() == FNiagaraTypeDefinition::GetBoolDef()) Value = *reinterpret_cast<const int32*>(Bytes) ? TEXT("true") : TEXT("false");
					UE_LOG(LogTemp, Display, TEXT("[HumanoidBossVFX]   RI %s : %s = %s"), *Variable.GetName().ToString(), *Variable.GetType().GetName(), *Value);
				}
			}
		}
		if (bChanged)
		{
			Dumped->MarkPackageDirty();
			if (!SaveVfxAsset(Dumped)) return 1;
			UE_LOG(LogTemp, Display, TEXT("[HumanoidBossVFX] Saved %s"), *Dumped->GetPathName());
		}
		return 0;
	}
	// Diagnostic: -DumpCascade=<particle system path> logs every emitter, its modules and their property values, then exits.
	FString CascadePath;
	if (FParse::Value(*Params, TEXT("DumpCascade="), CascadePath))
	{
		if (!CascadePath.Contains(TEXT("."))) CascadePath += TEXT(".") + FPackageName::GetShortName(CascadePath);
		UParticleSystem* Cascade = LoadObject<UParticleSystem>(nullptr, *CascadePath, nullptr, LOAD_NoWarn);
		if (!Cascade) { UE_LOG(LogTemp, Warning, TEXT("[HumanoidBossVFX] DumpCascade: system not found: %s"), *CascadePath); return 1; }
		UE_LOG(LogTemp, Display, TEXT("[HumanoidBossVFX] Cascade %s emitters=%d UpdateTime_FPS=%.1f UpdateMode=%d"), *Cascade->GetPathName(), Cascade->Emitters.Num(), Cascade->UpdateTime_FPS, static_cast<int32>(Cascade->SystemUpdateMode));
		// -DisableEmitter="<emitter name>" switches that emitter off on every LOD level and saves the system.
		FString DisableEmitterName;
		const bool bDisableRequested = FParse::Value(*Params, TEXT("DisableEmitter="), DisableEmitterName);
		bool bDisabledAny = false;
		// -SetEmitterDelay=<seconds> -DelayEmitter="<name>" changes the start delay of that emitter on every LOD level.
		float NewEmitterDelay = 0.0f;
		FString DelayEmitterName;
		const bool bDelayRequested = FParse::Value(*Params, TEXT("SetEmitterDelay="), NewEmitterDelay) && FParse::Value(*Params, TEXT("DelayEmitter="), DelayEmitterName);
		// -SetUpdateFps=<fps> changes the fixed simulation step of the system and saves it.
		float NewUpdateFps = 0.0f;
		if (FParse::Value(*Params, TEXT("SetUpdateFps="), NewUpdateFps) && NewUpdateFps > 0.0f)
		{
			Cascade->UpdateTime_FPS = NewUpdateFps;
			Cascade->UpdateTime_Delta = 1.0f / NewUpdateFps;
			bDisabledAny = true;
		}
		// -SetLifetime=<seconds> -LifetimeEmitters="A|B" sets the particle lifetime of those emitters on every LOD level and saves the system.
		float NewLifetime = 0.0f;
		FString LifetimeEmitterList;
		const bool bLifetimeRequested = FParse::Value(*Params, TEXT("SetLifetime="), NewLifetime) && FParse::Value(*Params, TEXT("LifetimeEmitters="), LifetimeEmitterList);
		TArray<FString> LifetimeEmitters;
		LifetimeEmitterList.ParseIntoArray(LifetimeEmitters, TEXT("|"));
		for (int32 EmitterIndex = 0; EmitterIndex < Cascade->Emitters.Num(); ++EmitterIndex)
		{
			UParticleEmitter* Emitter = Cascade->Emitters[EmitterIndex];
			const UParticleLODLevel* Level = Emitter ? Emitter->GetLODLevel(0) : nullptr;
			if (!Level) continue;
			if (bDisableRequested && Emitter->GetEmitterName().ToString().TrimEnd() == DisableEmitterName.TrimEnd())
			{
				// Cascade's enable toggle only affects the LOD level being edited, so every LOD level is switched off here.
				for (UParticleLODLevel* LodLevel : Emitter->LODLevels) { if (LodLevel) LodLevel->bEnabled = false; }
				bDisabledAny = true;
				if (FParse::Param(*Params, TEXT("RemoveDisabled")))
				{
					// Non-base LOD levels do not keep a disabled flag after a save and reload, so the emitter can be removed outright.
					Cascade->Emitters.RemoveAt(EmitterIndex);
					Cascade->PostEditChange();
					--EmitterIndex;
					continue;
				}
			}
			if (bLifetimeRequested && LifetimeEmitters.Contains(Emitter->GetEmitterName().ToString().TrimEnd()))
			{
				for (UParticleLODLevel* LodLevel : Emitter->LODLevels)
				{
					if (!LodLevel) continue;
					for (UParticleModule* Module : LodLevel->Modules)
					{
						UParticleModuleLifetime* LifetimeModule = Cast<UParticleModuleLifetime>(Module);
						UDistributionFloatUniform* Uniform = LifetimeModule ? Cast<UDistributionFloatUniform>(LifetimeModule->Lifetime.Distribution) : nullptr;
						if (!Uniform) continue;
						Uniform->Min = NewLifetime;
						Uniform->Max = NewLifetime;
						Uniform->bIsDirty = true;
						Uniform->MarkPackageDirty();
						bDisabledAny = true;
					}
				}
			}
			if (bDelayRequested && Emitter->GetEmitterName().ToString().TrimEnd() == DelayEmitterName.TrimEnd())
			{
				for (UParticleLODLevel* LodLevel : Emitter->LODLevels)
				{
					if (!LodLevel || !LodLevel->RequiredModule) continue;
					LodLevel->RequiredModule->EmitterDelay = NewEmitterDelay;
					bDisabledAny = true;
				}
			}
			FString LodStates;
			for (const UParticleLODLevel* LodLevel : Emitter->LODLevels) LodStates += LodLevel ? (LodLevel->bEnabled ? TEXT("1") : TEXT("0")) : TEXT("?");
			const UParticleModuleTypeDataMesh* MeshData = Cast<UParticleModuleTypeDataMesh>(Level->TypeDataModule);
			UE_LOG(LogTemp, Display, TEXT("[HumanoidBossVFX] Emitter[%d] %s enabled=%d lods=%s mesh=%s"), EmitterIndex, *Emitter->GetEmitterName().ToString(),
				Level->bEnabled, *LodStates, MeshData ? *GetNameSafe(MeshData->Mesh) : TEXT("-"));
			TArray<const UParticleModule*> Modules;
			Modules.Add(Level->RequiredModule);
			Modules.Add(Level->SpawnModule);
			for (const UParticleModule* Module : Level->Modules) Modules.Add(Module);
			for (const UParticleModule* Module : Modules)
			{
				if (!Module) continue;
				FString Text;
				for (TFieldIterator<FProperty> It(Module->GetClass()); It; ++It)
				{
					if (It->GetOwnerClass() == UObject::StaticClass() || It->GetOwnerClass() == UParticleModule::StaticClass()) continue;
					FString Value;
					It->ExportTextItem_Direct(Value, It->ContainerPtrToValuePtr<void>(Module), nullptr, nullptr, PPF_None);
					// Distribution structs only export an object path, so the object's own values (Constant, Min, Max, ...) are expanded here.
					if (const FStructProperty* StructProperty = CastField<FStructProperty>(*It))
					{
						const FObjectProperty* DistributionProperty = FindFProperty<FObjectProperty>(StructProperty->Struct, TEXT("Distribution"));
						const void* StructPtr = It->ContainerPtrToValuePtr<void>(Module);
						const UObject* Distribution = DistributionProperty ? DistributionProperty->GetObjectPropertyValue_InContainer(StructPtr) : nullptr;
						if (Distribution)
						{
							Value = Distribution->GetClass()->GetName() + TEXT("{");
							for (TFieldIterator<FProperty> DistIt(Distribution->GetClass()); DistIt; ++DistIt)
							{
								if (DistIt->GetOwnerClass() == UObject::StaticClass() || DistIt->IsA<FObjectProperty>()) continue;
								FString DistValue;
								DistIt->ExportTextItem_Direct(DistValue, DistIt->ContainerPtrToValuePtr<void>(Distribution), nullptr, nullptr, PPF_None);
								if (DistValue.Len() > 200) continue; // skips baked lookup tables
								Value += FString::Printf(TEXT("%s=%s,"), *DistIt->GetName(), *DistValue);
							}
							Value += TEXT("}");
						}
					}
					if (Value.Len() > 400) Value = Value.Left(400) + TEXT("...");
					Text += FString::Printf(TEXT("%s=%s; "), *It->GetName(), *Value);
				}
				UE_LOG(LogTemp, Display, TEXT("[HumanoidBossVFX]   Module %s : %s"), *Module->GetClass()->GetName(), *Text);
			}
		}
		if (bDisabledAny)
		{
			Cascade->MarkPackageDirty();
			if (!SaveVfxAsset(Cascade)) return 1;
			UE_LOG(LogTemp, Display, TEXT("[HumanoidBossVFX] Disabled emitter '%s' on all LOD levels and saved %s"), *DisableEmitterName, *Cascade->GetPathName());
		}
		else if (bDisableRequested)
		{
			UE_LOG(LogTemp, Warning, TEXT("[HumanoidBossVFX] Emitter '%s' not found in %s"), *DisableEmitterName, *Cascade->GetPathName());
		}
		return 0;
	}
	FString TrailPath = DefaultTrailSystemPath;
	if (FParse::Value(*Params, TEXT("TrailSystem="), TrailPath) && !TrailPath.Contains(TEXT(".")))
	{
		const FString AssetName = FPackageName::GetShortName(TrailPath);
		TrailPath += TEXT(".") + AssetName;
	}
	if (!AuthorSwordTrailCue(TrailPath)) return 1;
	// The leap landings play the Cascade earth burst. -EarthSystem=<path> overrides it (e.g. after the pack is moved under /Game/FAB).
	FString EarthPath = TEXT("/Game/GroundAttacks/Fx/Earth/P_EarthGroundAttack");
	FParse::Value(*Params, TEXT("EarthSystem="), EarthPath);
	if (!EarthPath.Contains(TEXT("."))) EarthPath += TEXT(".") + FPackageName::GetShortName(EarthPath);
	const TCHAR* const EarthCueTagName = TEXT("GameplayCue.HumanoidBoss.GroundEarth");
	if (!AuthorCascadeGroundCue(TEXT("/Game/ApocalypseSurvival/GAS/GameplayCues/HumanoidBoss/GCN_HumanoidBoss_GroundEarth"), EarthPath, EarthCueTagName)) return 1;
	const FGameplayTag EarthTag = FGameplayTag::RequestGameplayTag(EarthCueTagName);
	// The charge run drags a Cascade dust trail with the boss. -ChargeTrailSystem=<path> overrides it.
	FString ChargeTrailPath = TEXT("/Game/GroundAttacks/Fx/Earth/P_EarthGroundAttack2");
	FParse::Value(*Params, TEXT("ChargeTrailSystem="), ChargeTrailPath);
	if (!ChargeTrailPath.Contains(TEXT("."))) ChargeTrailPath += TEXT(".") + FPackageName::GetShortName(ChargeTrailPath);
	const TCHAR* const ChargeTrailTagName = TEXT("GameplayCue.HumanoidBoss.ChargeTrail");
	// P_EarthGroundAttack2 travels 1000cm along its local +Y in 1s, hence the -90 yaw, the 1000cm reference length and the 1s path time.
	const TArray<TPair<FName, FString>> StreakOverrides = {
		{TEXT("bOrientToDirection"), TEXT("True")}, {TEXT("DirectionYawOffset"), TEXT("-90.0")}, {TEXT("PathDuration"), TEXT("1.0")},
		{TEXT("ReferenceRadius"), TEXT("1000.0")}, {TEXT("MinScale"), TEXT("0.3")}, {TEXT("MaxScale"), TEXT("4.0")}};
	if (!AuthorCascadeGroundCue(TEXT("/Game/ApocalypseSurvival/GAS/GameplayCues/HumanoidBoss/GCN_HumanoidBoss_ChargeTrail"), ChargeTrailPath, ChargeTrailTagName, StreakOverrides)) return 1;
	const FGameplayTag ChargeTrailTag = FGameplayTag::RequestGameplayTag(ChargeTrailTagName);
	const FGameplayTag RockTag = FGameplayTag::RequestGameplayTag(TEXT("GameplayCue.HumanoidBoss.GroundRock"));
	const FGameplayTag DebrisTag = FGameplayTag::RequestGameplayTag(TEXT("GameplayCue.HumanoidBoss.GroundDebris"));

	const FGameplayTag LandTag = FGameplayTag::RequestGameplayTag(TEXT("GameplayCue.BossSpider.CeilingSlam.Land"), false);
	const FGameplayTag FissureTag = FGameplayTag::RequestGameplayTag(TEXT("GameplayCue.Monster.GroundBurst.Fissure"), false);
	const FGameplayTag ShockwaveTag = FGameplayTag::RequestGameplayTag(TEXT("GameplayCue.BossSpider.CeilingSlam.Shockwave"), false);
	if (!LandTag.IsValid() || !FissureTag.IsValid() || !ShockwaveTag.IsValid())
		UE_LOG(LogTemp, Warning, TEXT("[HumanoidBossVFX] One or more existing impact cue assets could not provide GameplayCueTag."));

	FAssetRegistryModule& AssetRegistry = FModuleManager::LoadModuleChecked<FAssetRegistryModule>(TEXT("AssetRegistry"));
	AssetRegistry.Get().SearchAllAssets(true);
	TArray<FAssetData> Assets;
	AssetRegistry.Get().GetAssetsByPath(TEXT("/Game/ApocalypseSurvival/GAS/Characters/Enemy/Abilities/HumanoidBoss"), Assets, true);
	int32 UpdatedAssets = 0;
	TSet<FString> FoundTargets;
	for (const FAssetData& Asset : Assets)
	{
		UBlueprint* Blueprint = Cast<UBlueprint>(Asset.GetAsset());
		if (!Blueprint || !Blueprint->GeneratedClass || !Blueprint->GeneratedClass->IsChildOf(UASMonsterPatternAbility::StaticClass())) continue;
		const FString Name = Blueprint->GetName();
		const bool bCharge = Blueprint->GeneratedClass->IsChildOf(UASHumanoidBossChargeAbility::StaticClass()) && Name.StartsWith(TEXT("GA_SpiderCharge_"));
		const bool bSlam = Name == TEXT("GA_Slam1H") || Name == TEXT("GA_Slam2H");
		const bool bLeap = Name == TEXT("GA_ChargedLeap_1H") || Name == TEXT("GA_ChargedLeap_2H");
		const bool bImpact = bSlam || bLeap || bCharge;
		const bool bTrail = IsTrailAbilityName(Name);
		if (!bImpact && !bTrail) continue;
		UASMonsterPatternAbility* Defaults = Cast<UASMonsterPatternAbility>(Blueprint->GeneratedClass->GetDefaultObject());
		if (!Defaults) continue;
		if (bImpact)
		{
			TArray<FGameplayTag> Tags{LandTag};
			if (!bCharge && !bLeap) Tags.Add(FissureTag);
			if (bLeap)
				{
					// Leap landings: dust plus the earth burst. The spider fissure and shockwave cues from earlier runs are removed.
					RemoveCueTag(Defaults, FissureTag);
					RemoveCueTag(Defaults, ShockwaveTag);
					Tags.Add(EarthTag);
				}
			RemoveCueTag(Defaults, RockTag);
			RemoveCueTag(Defaults, DebrisTag);
			AssignCueArray(Defaults, Tags);
			if (bSlam) FoundTargets.Add(Name);
			if (bLeap) FoundTargets.Add(Name);
			if (bCharge) { FoundTargets.Add(Name); AssignChargeTrail(Defaults, ChargeTrailTag); AssignChargeDust(Defaults, LandTag); }
		}
		if (bTrail) AssignSwingTrail(Defaults);
		FBlueprintEditorUtils::MarkBlueprintAsModified(Blueprint);
		if (!SaveVfxAsset(Blueprint)) return 1;
		++UpdatedAssets;
		UE_LOG(LogTemp, Display, TEXT("[HumanoidBossVFX] AuthoredGA=%s Impact=%d Trail=%d"), *Asset.GetSoftObjectPath().ToString(), bImpact, bTrail);
	}

	for (const TCHAR* Required : {TEXT("GA_Slam1H"), TEXT("GA_Slam2H"), TEXT("GA_ChargedLeap_1H"), TEXT("GA_ChargedLeap_2H")})
	{
		if (!FoundTargets.Contains(Required)) UE_LOG(LogTemp, Warning, TEXT("[HumanoidBossVFX] Target GA not found: %s"), Required);
	}
	UE_LOG(LogTemp, Display, TEXT("[HumanoidBossVFX] Complete UpdatedAssets=%d"), UpdatedAssets);
	return 0;
}
