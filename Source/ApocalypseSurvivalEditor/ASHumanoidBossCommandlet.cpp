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
#include "UObject/CoreRedirects.h"
#include "Animation/Skeleton.h"
#include "Animation/AnimBlueprint.h"
#include "Engine/SimpleConstructionScript.h"
#include "Engine/SCS_Node.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/StaticMesh.h"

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
	if (FParse::Param(*Params, TEXT("WallStunMontage"))) return AuthorHumanoidWallStunMontage(Base);
	if (FParse::Param(*Params, TEXT("DeathMontage"))) return ApplyHumanoidDeathMontage(Base);
	if (FParse::Param(*Params, TEXT("MechatitanFingerAnimation"))) return RestoreHumanoidMechatitanFingerAnimation();
	if (FParse::Param(*Params, TEXT("MechatitanHandAlign")))
	{
		float ToleranceDeg = 3.0f;
		FParse::Value(*Params, TEXT("HandAlignToleranceDeg="), ToleranceDeg);
		return AlignHumanoidMechatitanHands(ToleranceDeg);
	}
	if (FParse::Param(*Params, TEXT("MechatitanHandRestore"))) return RestoreHumanoidMechatitanOriginalHands();
	if (FParse::Param(*Params, TEXT("MechatitanFist")))
	{
		float CurlScale = 1.0f;
		FParse::Value(*Params, TEXT("FistCurlScale="), CurlScale);
		return SetHumanoidMechatitanFistPose(CurlScale, FParse::Param(*Params, TEXT("FistLockWrist")));
	}
	if (FParse::Param(*Params, TEXT("MechatitanSkeleton"))) return PrepareHumanoidMechatitanSkeleton();
	if (FParse::Param(*Params, TEXT("MechatitanRetarget"))) return ApplyHumanoidMechatitanRetarget(Base);
	if (FParse::Param(*Params, TEXT("SawSword")))
	{
		auto* Boss = LoadObject<UBlueprint>(nullptr, *(Base + TEXT("BP_HumanoidBoss")));
		auto* Sword = LoadObject<UStaticMesh>(nullptr, TEXT("/Game/FAB/Mechatitan/Weapons/SawSword/SM_BossSawSword.SM_BossSawSword"));
		auto* Node = Boss && Boss->SimpleConstructionScript ? Boss->SimpleConstructionScript->FindSCSNode(TEXT("Greatsword")) : nullptr;
		auto* Component = Node ? Cast<UStaticMeshComponent>(Node->ComponentTemplate) : nullptr;
		if (!Sword || !Component || !Component->GetStaticMesh()) return 1;
		const auto* Defaults = Boss->GeneratedClass->GetDefaultObject<AASMonsterCharacter>();
		const FName GripSocket(TEXT("HandGrip_R"));
		if (!Defaults->GetMesh()->DoesSocketExist(GripSocket)) return 1;
		Node->AttachToName = GripSocket;
		const float TargetLength = Component->GetStaticMesh()->GetBoundingBox().GetSize().GetMax() * Component->GetRelativeScale3D().GetMax();
		const float SourceLength = Sword->GetBoundingBox().GetSize().Z;
		if (SourceLength <= 0) return 1;
		const float Scale = TargetLength / SourceLength;
		const FQuat Rotation = FRotationMatrix::MakeFromZX(FVector::ForwardVector, FVector::RightVector).ToQuat();
		// Use the palm grip socket; the item-specific sword socket includes an offset for another mesh.
		const FVector Grip(7, 0, 15);
		Component->SetStaticMesh(Sword);
		Component->EmptyOverrideMaterials();
		Component->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		Component->SetRelativeScale3D(FVector(Scale));
		Component->SetRelativeRotation(Rotation);
		Component->SetRelativeLocation(-Rotation.RotateVector(Grip * Scale));
		FBlueprintEditorUtils::MarkBlueprintAsStructurallyModified(Boss);
		FKismetEditorUtilities::CompileBlueprint(Boss);
		if (Boss->Status == BS_Error || !SaveBossAsset(Boss)) return 1;
		UE_LOG(LogTemp, Display, TEXT("SAW_SWORD_APPLIED Socket=%s RelativeScale=%f LengthBeforeBodyScale=%f Grip=%s"),
			*Node->AttachToName.ToString(), Scale, TargetLength, *Component->GetRelativeTransform().TransformPosition(Grip).ToString());
		return 0;
	}
	if (FParse::Param(*Params, TEXT("Mechatitan")))
	{
		FCoreRedirects::AddRedirectList({FCoreRedirect(ECoreRedirectFlags::Type_Package | ECoreRedirectFlags::Option_MatchSubstring,
			TEXT("/Game/Mechatitan/"), TEXT("/Game/FAB/Mechatitan/"))}, TEXT("MechatitanImport"));
		auto* Mesh = LoadObject<USkeletalMesh>(nullptr, TEXT("/Game/FAB/Mechatitan/Character/SK_Mechatitan.SK_Mechatitan"));
		auto* TargetSkeleton = LoadObject<USkeleton>(nullptr, TEXT("/Game/FAB/Mechatitan/Character/SKEL_Mechatitan.SKEL_Mechatitan"));
		auto* Animation = LoadObject<UAnimBlueprint>(nullptr, TEXT("/Game/FAB/Mechatitan/BossRetarget/Final/Animations/MT_ABP_HumanoidGiant_Phases.MT_ABP_HumanoidGiant_Phases"));
		auto* Boss = LoadObject<UBlueprint>(nullptr, *(Base + TEXT("BP_HumanoidBoss")));
		if (!Mesh || !TargetSkeleton || !Animation || !Boss) return 1;
		// Use the original bind pose and the dedicated animation copies.
		Mesh->SetSkeleton(TargetSkeleton);
		if (!SaveBossAsset(Mesh)) return 1;
		const TCHAR* Dependencies[] = {
			TEXT("Character/SKEL_Mechatitan"), TEXT("Materials/M_Mechatitan"), TEXT("Materials/MI_Mechatitan"),
			TEXT("Textures/T_MechanicalTitan_low_MechanicalTitan_BaseColor"), TEXT("Textures/T_MechanicalTitan_low_MechanicalTitan_Emissive"),
			TEXT("Textures/T_MechanicalTitan_low_MechanicalTitan_Normal"), TEXT("Textures/T_MechanicalTitan_low_MechanicalTitan_OcclusionRoughnessMetallic")};
		for (const TCHAR* Dependency : Dependencies)
		{
			auto* Asset = LoadObject<UObject>(nullptr, *(FString(TEXT("/Game/FAB/Mechatitan/")) + Dependency));
			if (!SaveBossAsset(Asset)) return 1;
		}
		FKismetEditorUtilities::CompileBlueprint(Boss);
		if (Boss->Status == BS_Error) return 1;
		auto* Defaults = Boss->GeneratedClass->GetDefaultObject<AASMonsterCharacter>();
		Defaults->GetMesh()->SetSkeletalMeshAsset(Mesh);
		Defaults->GetMesh()->SetAnimInstanceClass(Animation->GeneratedClass.Get());
		Defaults->GetMesh()->EmptyOverrideMaterials();
		FBlueprintEditorUtils::MarkBlueprintAsModified(Boss);
		if (!SaveBossAsset(Boss)) return 1;
		UE_LOG(LogTemp, Display, TEXT("MECHATITAN_APPLIED Mesh=%s Skeleton=%s Anim=%s Scale=%s"), *Mesh->GetPathName(),
			*Mesh->GetSkeleton()->GetPathName(), *GetNameSafe(Defaults->GetMesh()->GetAnimClass()), *Defaults->GetMesh()->GetRelativeScale3D().ToString());
		return 0;
	}
	UBlueprint* Ability = LoadObject<UBlueprint>(nullptr, *(Base + TEXT("GA_HumanoidBoss_BasicMelee")), nullptr, LOAD_NoWarn);
	if (!Ability)
	{
		Ability = NewBossBlueprint(Base + TEXT("GA_HumanoidBoss_BasicMelee"), UASHumanoidBossMeleeAbility::StaticClass());
		FKismetEditorUtilities::CompileBlueprint(Ability);
		if (Ability->Status == BS_Error || !SaveBossAsset(Ability)) return 1;
	}
	UASHumanoidBossPatternSet* Patterns = LoadObject<UASHumanoidBossPatternSet>(nullptr, *(FString(TEXT("/Game/ApocalypseSurvival/Data/Enemy/PatternSets/DA_PatternSet_HumanoidBoss"))), nullptr, LOAD_NoWarn);
	if (!Patterns)
	{
		Patterns = NewObject<UASHumanoidBossPatternSet>(CreatePackage(*(FString(TEXT("/Game/ApocalypseSurvival/Data/Enemy/PatternSets/DA_PatternSet_HumanoidBoss")))), TEXT("DA_PatternSet_HumanoidBoss"), RF_Public | RF_Standalone);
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
	UStateTree* Combat = LoadObject<UStateTree>(nullptr, *(FString(TEXT("/Game/ApocalypseSurvival/Characters/Enemy/StateTree/ST_Combat_HumanoidBoss"))), nullptr, LOAD_NoWarn);
	if (!Combat)
	{
		UStateTree* Template = LoadObject<UStateTree>(nullptr, TEXT("/Game/ApocalypseSurvival/Characters/Enemy/StateTree/ST_Combat_Default"));
		if (!Template) return 1;
		Combat = Cast<UStateTree>(StaticDuplicateObject(Template, CreatePackage(*(FString(TEXT("/Game/ApocalypseSurvival/Characters/Enemy/StateTree/ST_Combat_HumanoidBoss")))), TEXT("ST_Combat_HumanoidBoss")));
		Combat->SetFlags(RF_Public | RF_Standalone);
		if (!SaveBossAsset(Combat)) return 1;
	}
	UASMonsterDefinition* Definition = LoadObject<UASMonsterDefinition>(nullptr, *(FString(TEXT("/Game/ApocalypseSurvival/Data/Enemy/Definitions/DA_HumanoidBoss"))), nullptr, LOAD_NoWarn);
	if (!Definition)
	{
		Definition = NewObject<UASMonsterDefinition>(CreatePackage(*(FString(TEXT("/Game/ApocalypseSurvival/Data/Enemy/Definitions/DA_HumanoidBoss")))), TEXT("DA_HumanoidBoss"), RF_Public | RF_Standalone);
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
	if (FParse::Param(*Params, TEXT("CastRanges"))) return ConfigureHumanoidCastRanges(Patterns);
	if (FParse::Param(*Params, TEXT("CombatTuning"))) return ConfigureHumanoidCombatTuning(Boss, Patterns);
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
