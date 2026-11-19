#include "ASHumanoidBossCommandlet.h"
#include "ASHumanoidGiantAuthoring.h"

#include "Characters/Enemy/ASMonsterCharacter.h"
#include "Characters/Enemy/Data/ASMonsterDefinition.h"
#include "Characters/Enemy/Data/ASHumanoidBossPatternSet.h"
#include "Components/SkeletalMeshComponent.h"
#include "Engine/Blueprint.h"
#include "Engine/SkeletalMesh.h"
#include "GameplayEffect.h"
#include "GAS/Characters/Enemies/Abilities/ASHumanoidBossMeleeAbility.h"
#include "Kismet2/BlueprintEditorUtils.h"
#include "Kismet2/KismetEditorUtilities.h"
#include "Misc/PackageName.h"
#include "Misc/Parse.h"
#include "StateTree.h"
#include "UObject/SavePackage.h"
#include "UObject/UnrealType.h"

namespace
{
bool SaveBossAsset(UObject* Asset)
{
	if (!Asset) return false;
	FSavePackageArgs Args;
	Args.TopLevelFlags = RF_Public | RF_Standalone;
	const FString Filename = FPackageName::LongPackageNameToFilename(Asset->GetOutermost()->GetName(), FPackageName::GetAssetPackageExtension());
	return UPackage::SavePackage(Asset->GetOutermost(), Asset, *Filename, Args);
}

UBlueprint* NewBossBlueprint(const FString& Path, UClass* Parent)
{
	return FKismetEditorUtilities::CreateBlueprint(Parent, CreatePackage(*Path), *FPackageName::GetShortName(Path),
		BPTYPE_Normal, UBlueprint::StaticClass(), UBlueprintGeneratedClass::StaticClass());
}
}

UASHumanoidBossCommandlet::UASHumanoidBossCommandlet()
{
	IsEditor = true;
	IsClient = false;
	IsServer = false;
	LogToConsole = true;
}

int32 UASHumanoidBossCommandlet::Main(const FString& Params)
{
	const FString Base(TEXT("/Game/ApocalypseSurvival/Characters/Enemy/HumanoidBoss/"));

	UBlueprint* Ability = LoadObject<UBlueprint>(nullptr, *(Base + TEXT("GA_HumanoidBoss_BasicMelee")), nullptr, LOAD_NoWarn);
	if (!Ability)
	{
		Ability = NewBossBlueprint(Base + TEXT("GA_HumanoidBoss_BasicMelee"), UASHumanoidBossMeleeAbility::StaticClass());
		FKismetEditorUtilities::CompileBlueprint(Ability);
		if (Ability->Status == BS_Error || !SaveBossAsset(Ability)) return 1;
	}
	UASHumanoidBossPatternSet* Patterns = LoadObject<UASHumanoidBossPatternSet>(nullptr, *(Base + TEXT("DA_PatternSet_HumanoidBoss")), nullptr, LOAD_NoWarn);
	if (!Patterns)
	{
		Patterns = NewObject<UASHumanoidBossPatternSet>(CreatePackage(*(Base + TEXT("DA_PatternSet_HumanoidBoss"))), TEXT("DA_PatternSet_HumanoidBoss"), RF_Public | RF_Standalone);
		FASMonsterPatternEntry& Entry = Patterns->PatternEntries.AddDefaulted_GetRef();
		Entry.PatternId = ASHumanoidBossTags::GetBasicMeleeTag();
		Entry.AbilityClass = Ability->GeneratedClass.Get();
		Entry.MaxRange = 150.0f;
		Entry.Cooldown = 2.0f;
		Entry.RuntimeConfig.InitializeAs<FASHumanoidBossMeleeConfig>();
		Entry.RuntimeConfig.GetMutable<FASHumanoidBossMeleeConfig>().DamageEffectClass = LoadClass<UGameplayEffect>(nullptr,
			TEXT("/Game/ApocalypseSurvival/Skills/Effect/GE_Damage.GE_Damage_C"));
		if (!Entry.RuntimeConfig.Get<FASHumanoidBossMeleeConfig>().IsValid() || !SaveBossAsset(Patterns)) return 1;
	}
	UStateTree* Combat = LoadObject<UStateTree>(nullptr, *(Base + TEXT("ST_Combat_HumanoidBoss")), nullptr, LOAD_NoWarn);
	if (!Combat)
	{
		UStateTree* Template = LoadObject<UStateTree>(nullptr, TEXT("/Game/ApocalypseSurvival/Characters/Enemy/StateTree/ST_Combat_Default"));
		if (!Template) return 1;
		Combat = Cast<UStateTree>(StaticDuplicateObject(Template, CreatePackage(*(Base + TEXT("ST_Combat_HumanoidBoss"))), TEXT("ST_Combat_HumanoidBoss")));
		Combat->SetFlags(RF_Public | RF_Standalone);
		if (!SaveBossAsset(Combat)) return 1;
	}
	UASMonsterDefinition* Definition = LoadObject<UASMonsterDefinition>(nullptr, *(Base + TEXT("DA_HumanoidBoss")), nullptr, LOAD_NoWarn);
	if (!Definition)
	{
		Definition = NewObject<UASMonsterDefinition>(CreatePackage(*(Base + TEXT("DA_HumanoidBoss"))), TEXT("DA_HumanoidBoss"), RF_Public | RF_Standalone);
		Definition->DisplayName = FText::FromString(TEXT("인간형 보스"));
		Definition->InitialAttributes.MaxHealth = 3000.0f;
		Definition->InitialAttributes.MoveSpeed = 180.0f;
		Definition->InitialAttributes.AttackPower = 15.0f;
		Definition->AttackRange = 150.0f;
		Definition->PatternSet = Patterns;
		Definition->StateTree = LoadObject<UStateTree>(nullptr, TEXT("/Game/ApocalypseSurvival/Characters/Enemy/StateTree/ST_Monster_Main"));
		Definition->CombatStateTree.SetStateTree(Combat);
		Definition->bUseWorldHealthBar = false;
		if (!Definition->StateTree || !SaveBossAsset(Definition)) return 1;
	}
	UBlueprint* Boss = LoadObject<UBlueprint>(nullptr, *(Base + TEXT("BP_HumanoidBoss")), nullptr, LOAD_NoWarn);
	if (!Boss)
	{
		Boss = NewBossBlueprint(Base + TEXT("BP_HumanoidBoss"), AASMonsterCharacter::StaticClass());
		FKismetEditorUtilities::CompileBlueprint(Boss);
		if (Boss->Status == BS_Error) return 1;
		AASMonsterCharacter* Defaults = Boss->GeneratedClass->GetDefaultObject<AASMonsterCharacter>();
		FObjectProperty* DefinitionProperty = FindFProperty<FObjectProperty>(AASMonsterCharacter::StaticClass(), TEXT("MonsterDefinition"));
		if (!DefinitionProperty) return 1;
		DefinitionProperty->SetObjectPropertyValue_InContainer(Defaults, Definition);
		USkeletalMesh* Mesh = LoadObject<USkeletalMesh>(nullptr, TEXT("/Game/ContentPack/Characters/Mannequins/Meshes/SKM_Manny_Simple.SKM_Manny_Simple"));
		if (!Mesh) return 1;
		Defaults->GetMesh()->SetSkeletalMeshAsset(Mesh);
		Defaults->GetMesh()->SetRelativeLocation(FVector(0.0f, 0.0f, -90.0f));
		Defaults->GetMesh()->SetRelativeRotation(FRotator(0.0f, -90.0f, 0.0f));
		FBlueprintEditorUtils::MarkBlueprintAsModified(Boss);
		if (!SaveBossAsset(Boss)) return 1;
	}
	if (FParse::Param(*Params, TEXT("RepairGiantSlots"))) return RepairHumanoidMontageSlots(Base);
	if (FParse::Param(*Params, TEXT("PrepareJumpCurve"))) return ConfigureHumanoidJumpCurve(Base, Patterns);
	if (FParse::Param(*Params, TEXT("DistanceTuning"))) return ConfigureHumanoidDistanceTuning(Base, Patterns);
	if (FParse::Param(*Params, TEXT("LowLeap"))) return ConfigureHumanoidLowLeap(Base, Patterns);
	if (FParse::Param(*Params, TEXT("BasicTempo"))) return ConfigureHumanoidBasicTempo(Patterns);
	if (FParse::Param(*Params, TEXT("LeapApproach"))) return ConfigureHumanoidLeapApproach(Patterns);
	if (FParse::Param(*Params, TEXT("FrameTiming"))) return ConfigureHumanoidFrameTiming(Base, Patterns);
	if (FParse::Param(*Params, TEXT("PendingChanges"))) return ConfigureHumanoidPending(Base, Boss, Patterns);
	if (FParse::Param(*Params, TEXT("BasicCenterRange"))) return ConfigureHumanoidBasicCenterRange(Patterns);
	if (FParse::Param(*Params, TEXT("MeleePressure"))) return ConfigureHumanoidMeleePressure(Patterns);
	if (FParse::Param(*Params, TEXT("PhaseOneTuning"))) return ConfigureHumanoidPhaseOneTuning(Base, Patterns);
	if (FParse::Param(*Params, TEXT("ChargedLeap"))) return ConfigureHumanoidChargedLeap(Base, Patterns);
	if (FParse::Param(*Params, TEXT("UppercutCircle"))) return ConfigureHumanoidUppercutCircle(Patterns);
	if (FParse::Param(*Params, TEXT("ChargePlaybackFix"))) return ConfigureHumanoidChargePlayback(Patterns);
	if (FParse::Param(*Params, TEXT("ChargeRange"))) return ConfigureHumanoidChargeRange(Patterns);
	if (FParse::Param(*Params, TEXT("SpiderChargePreset"))) return ConfigureHumanoidSpiderCharge(Base, Patterns);
	if (FParse::Param(*Params, TEXT("MovementFix"))) return ConfigureHumanoidFacingAndCharge(Base, Boss, Patterns);
	if (FParse::Param(*Params, TEXT("SpecialPreset"))) return AuthorHumanoidSpecials(Base, Boss, Patterns);
	if (FParse::Param(*Params, TEXT("PhasePreset"))) return AuthorHumanoidPhases(Base, Boss, Definition, Patterns);
	if (FParse::Param(*Params, TEXT("GiantPreset"))) return AuthorHumanoidGiant(Base, Boss, Definition, Patterns);
	UE_LOG(LogTemp, Display, TEXT("HUMANOID_BOSS_READY: created missing foundation assets; existing boss schedule unchanged"));
	return 0;
}
