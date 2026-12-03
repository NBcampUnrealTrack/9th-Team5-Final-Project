#include "ASSpiderPoisonStatusTagAuthoringCommandlet.h"

#include "Engine/Blueprint.h"
#include "GameplayEffect.h"
#include "GameplayTagContainer.h"
#include "GameplayEffectComponents/TargetTagsGameplayEffectComponent.h"
#include "UObject/SavePackage.h"

namespace
{
const TCHAR* PoisonEffectPath = TEXT("/Game/ApocalypseSurvival/GAS/Characters/Enemy/Effects/BossSpider/GE_SpiderPoison.GE_SpiderPoison");
}

UASSpiderPoisonStatusTagAuthoringCommandlet::UASSpiderPoisonStatusTagAuthoringCommandlet()
{
	IsClient = false;
	IsServer = false;
	IsEditor = true;
	LogToConsole = true;
}

int32 UASSpiderPoisonStatusTagAuthoringCommandlet::Main(const FString& Params)
{
	UBlueprint* Blueprint = LoadObject<UBlueprint>(nullptr, PoisonEffectPath);
	UGameplayEffect* Effect = Blueprint && Blueprint->GeneratedClass
		? Cast<UGameplayEffect>(Blueprint->GeneratedClass->GetDefaultObject()) : nullptr;
	if (!Effect)
	{
		UE_LOG(LogTemp, Error, TEXT("Could not load %s"), PoisonEffectPath);
		return 1;
	}

	UTargetTagsGameplayEffectComponent& TagsComponent = Effect->FindOrAddComponent<UTargetTagsGameplayEffectComponent>();
	FInheritedTagContainer Changes = TagsComponent.GetConfiguredTargetTagChanges();
	Changes.Added.AddTag(FGameplayTag::RequestGameplayTag(TEXT("Debuff.Poison")));
	TagsComponent.SetAndApplyTargetTagChanges(Changes);
	Effect->MarkPackageDirty();
	Blueprint->MarkPackageDirty();

	FSavePackageArgs Args;
	Args.TopLevelFlags = RF_Public | RF_Standalone;
	Args.SaveFlags = SAVE_NoError;
	const FString Filename = FPackageName::LongPackageNameToFilename(Blueprint->GetOutermost()->GetName(), FPackageName::GetAssetPackageExtension());
	if (!UPackage::SavePackage(Blueprint->GetOutermost(), Blueprint, *Filename, Args))
	{
		UE_LOG(LogTemp, Error, TEXT("Save failed: %s"), *Filename);
		return 1;
	}
	UE_LOG(LogTemp, Display, TEXT("SPIDER_POISON_TAG_READY: %s"), *Blueprint->GetPathName());
	return 0;
}
