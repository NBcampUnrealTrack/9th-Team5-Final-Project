#include "ASHumanoidGiantAuthoring.h"

#include "Animation/AnimBlueprint.h"
#include "Animation/AnimMontage.h"
#include "Animation/BlendSpace.h"
#include "AnimGraphNode_BlendSpacePlayer.h"
#include "AnimGraphNode_Root.h"
#include "AnimGraphNode_Slot.h"
#include "Characters/Enemy/ASMonsterCharacter.h"
#include "Characters/Enemy/Animation/ASHumanoidBossAnimInstance.h"
#include "Characters/Enemy/Data/ASMonsterDefinition.h"
#include "Characters/Enemy/Data/ASHumanoidBossPatternSet.h"
#include "Components/CapsuleComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Components/StaticMeshComponent.h"
#include "EdGraph/EdGraphSchema.h"
#include "Engine/Blueprint.h"
#include "Engine/SkeletalMesh.h"
#include "Engine/StaticMesh.h"
#include "Engine/SCS_Node.h"
#include "Engine/SimpleConstructionScript.h"
#include "Factories/AnimBlueprintFactory.h"
#include "GAS/Characters/Enemies/Abilities/ASHumanoidBossMeleeAbility.h"
#include "GameplayEffect.h"
#include "Items/Data/ASItemDefinition.h"
#include "K2Node_VariableGet.h"
#include "Kismet2/BlueprintEditorUtils.h"
#include "Kismet2/KismetEditorUtilities.h"
#include "Misc/PackageName.h"
#include "Skills/ASSkillEventNotify.h"
#include "UObject/SavePackage.h"
#include "UObject/UnrealType.h"

namespace
{
bool SaveGiantAsset(UObject* Asset)
{
	FSavePackageArgs Args;
	Args.TopLevelFlags = RF_Public | RF_Standalone;
	const FString File = FPackageName::LongPackageNameToFilename(Asset->GetOutermost()->GetName(), FPackageName::GetAssetPackageExtension());
	return UPackage::SavePackage(Asset->GetOutermost(), Asset, *File, Args);
}

template<class T> T* AddAnimNode(UEdGraph* Graph)
{
	T* Node = NewObject<T>(Graph);
	Graph->AddNode(Node, false, false);
	Node->CreateNewGuid();
	Node->PostPlacedNewNode();
	Node->AllocateDefaultPins();
	return Node;
}

UAnimBlueprint* CreateGiantAnimation(const FString& Path, USkeletalMeshComponent* Mesh)
{
	if (auto* Existing = LoadObject<UAnimBlueprint>(nullptr, *Path, nullptr, LOAD_NoWarn)) return Existing;
	auto* Factory = NewObject<UAnimBlueprintFactory>();
	Factory->ParentClass = UASHumanoidBossAnimInstance::StaticClass();
	Factory->TargetSkeleton = Mesh->GetSkeletalMeshAsset()->GetSkeleton();
	Factory->PreviewSkeletalMesh = Mesh->GetSkeletalMeshAsset();
	auto* BP = Cast<UAnimBlueprint>(Factory->FactoryCreateNew(UAnimBlueprint::StaticClass(), CreatePackage(*Path),
		*FPackageName::GetShortName(Path), RF_Public | RF_Standalone, nullptr, GWarn));
	UEdGraph* Graph = nullptr;
	for (UEdGraph* Candidate : BP->FunctionGraphs) if (Candidate->GetFName() == TEXT("AnimGraph")) Graph = Candidate;
	if (!Graph) return nullptr;
	UAnimGraphNode_Root* Root = nullptr;
	for (UEdGraphNode* Node : Graph->Nodes) if (auto* Found = Cast<UAnimGraphNode_Root>(Node)) Root = Found;
	if (!Root) return nullptr;
	auto* Player = AddAnimNode<UAnimGraphNode_BlendSpacePlayer>(Graph);
	UBlendSpace* Blend = LoadObject<UBlendSpace>(nullptr, TEXT("/Game/ContentPack/Characters/Mannequins/Anims/Unarmed/BS_Idle_Walk_Run"));
	if (!Blend) return nullptr;
	Player->SetAnimationAsset(Blend);
	Player->ReconstructNode();
	Player->NodePosX = -600;
	auto* Speed = AddAnimNode<UK2Node_VariableGet>(Graph);
	Speed->VariableReference.SetSelfMember(TEXT("GroundSpeed"));
	Speed->ReconstructNode();
	Speed->NodePosX = -850;
	Speed->NodePosY = 160;
	auto* Slot = AddAnimNode<UAnimGraphNode_Slot>(Graph);
	Slot->Node.SlotName = TEXT("DefaultSlot");
	Slot->NodePosX = -260;
	const UEdGraphSchema* Schema = Graph->GetSchema();
	if (!Schema->TryCreateConnection(Speed->FindPin(TEXT("GroundSpeed")), Player->FindPin(TEXT("X")))
		|| !Schema->TryCreateConnection(Player->FindPin(TEXT("Pose")), Slot->FindPin(TEXT("Source")))
		|| !Schema->TryCreateConnection(Slot->FindPin(TEXT("Pose")), Root->FindPin(TEXT("Result")))) return nullptr;
	FBlueprintEditorUtils::MarkBlueprintAsStructurallyModified(BP);
	FKismetEditorUtilities::CompileBlueprint(BP);
	return BP->Status != BS_Error && SaveGiantAsset(BP) ? BP : nullptr;
}

UBlueprint* AuthorAttack(const FString& Path, UAnimMontage* Montage)
{
	UBlueprint* BP = LoadObject<UBlueprint>(nullptr, *Path, nullptr, LOAD_NoWarn);
	if (!BP) BP = FKismetEditorUtilities::CreateBlueprint(UASHumanoidBossMeleeAbility::StaticClass(), CreatePackage(*Path),
		*FPackageName::GetShortName(Path), BPTYPE_Normal, UBlueprint::StaticClass(), UBlueprintGeneratedClass::StaticClass());
	FKismetEditorUtilities::CompileBlueprint(BP);
	if (BP->Status == BS_Error) return nullptr;
	FObjectProperty* Property = FindFProperty<FObjectProperty>(UASHumanoidBossMeleeAbility::StaticClass(), TEXT("AnimMontage"));
	Property->SetObjectPropertyValue_InContainer(BP->GeneratedClass->GetDefaultObject(), Montage);
	FBlueprintEditorUtils::MarkBlueprintAsModified(BP);
	return SaveGiantAsset(BP) ? BP : nullptr;
}
}

int32 AuthorHumanoidGiant(const FString& Base, UBlueprint* Boss, UASMonsterDefinition* Definition, UASHumanoidBossPatternSet* Patterns)
{
	auto* Defaults = Boss->GeneratedClass->GetDefaultObject<AASMonsterCharacter>();
	UAnimBlueprint* Animation = CreateGiantAnimation(Base + TEXT("ABP_HumanoidGiant"), Defaults->GetMesh());
	if (!Animation) return 1;
	const FString MontagePath = Base + TEXT("AM_GiantGreatsword_Slash");
	UAnimMontage* Montage = LoadObject<UAnimMontage>(nullptr, *MontagePath, nullptr, LOAD_NoWarn);
	if (!Montage)
	{
		UAnimMontage* Source = LoadObject<UAnimMontage>(nullptr, TEXT("/Game/ApocalypseSurvival/Skills/Animations/AM_Slash"));
		if (!Source) return 1;
		Montage = Cast<UAnimMontage>(StaticDuplicateObject(Source, CreatePackage(*MontagePath), TEXT("AM_GiantGreatsword_Slash")));
		Montage->SetFlags(RF_Public | RF_Standalone);
		Montage->Notifies.Reset();
		FAnimNotifyEvent& Event = Montage->Notifies.AddDefaulted_GetRef();
		Event.Notify = NewObject<UASSkillEventNotify>(Montage);
		Event.NotifyName = TEXT("GiantGreatswordHit");
		Event.Link(Montage, 0.75f);
	}
	Montage->RateScale = 1.0f;
	if (!SaveGiantAsset(Montage)) return 1;
	UBlueprint* Basic = AuthorAttack(Base + TEXT("GA_HumanoidBoss_BasicMelee"), Montage);
	UBlueprint* Heavy = AuthorAttack(Base + TEXT("GA_GiantGreatsword_Heavy"), Montage);
	if (!Basic || !Heavy) return 1;
	// This explicit preset only replaces its two owned patterns.
	Patterns->PatternEntries.RemoveAll([](const FASMonsterPatternEntry& Entry)
	{
		return Entry.PatternId == ASHumanoidBossTags::GetBasicMeleeTag() || Entry.PatternId == ASHumanoidBossTags::GetHeavyMeleeTag();
	});
	for (bool bHeavy : {false, true})
	{
		FASMonsterPatternEntry& Entry = Patterns->PatternEntries.AddDefaulted_GetRef();
		Entry.PatternId = bHeavy ? ASHumanoidBossTags::GetHeavyMeleeTag() : ASHumanoidBossTags::GetBasicMeleeTag();
		Entry.AbilityClass = bHeavy ? Heavy->GeneratedClass.Get() : Basic->GeneratedClass.Get();
		Entry.MaxRange = bHeavy ? 350.0f : 300.0f;
		Entry.Cooldown = bHeavy ? 7.0f : 3.0f;
		Entry.SelectionWeight = bHeavy ? 0.6f : 1.0f;
		Entry.RuntimeConfig.InitializeAs<FASHumanoidBossMeleeConfig>();
		auto& Config = Entry.RuntimeConfig.GetMutable<FASHumanoidBossMeleeConfig>();
		Config.DamageEffectClass = LoadClass<UGameplayEffect>(nullptr, TEXT("/Game/ApocalypseSurvival/Skills/Effect/GE_Damage.GE_Damage_C"));
		Config.bUseMontageHitTiming = true;
		Config.MontagePlayRate = bHeavy ? 0.6f : 0.8f;
		Config.RecoveryTime = bHeavy ? 1.75f : 1.35f;
		Config.HitRadius = bHeavy ? 500.0f : 450.0f;
		Config.HitAngleDegrees = bHeavy ? 70.0f : 110.0f;
		Config.BaseDamage = bHeavy ? 40.0f : 20.0f;
		Config.ImpactPreset = bHeavy ? EASImpactPreset::Heavy : EASImpactPreset::Standard;
		if (!Config.IsValid()) return 1;
	}
	if (!SaveGiantAsset(Patterns)) return 1;
	Definition->DisplayName = FText::FromString(TEXT("대검 거인"));
	Definition->InitialAttributes.MoveSpeed = 180.0f;
	Definition->AttackRange = 300.0f;
	if (!SaveGiantAsset(Definition)) return 1;

	USCS_Node* Weapon = Boss->SimpleConstructionScript->FindSCSNode(TEXT("Greatsword"));
	if (!Weapon)
	{
		Weapon = Boss->SimpleConstructionScript->CreateNode(UStaticMeshComponent::StaticClass(), TEXT("Greatsword"));
		Boss->SimpleConstructionScript->AddNode(Weapon);
		Weapon->SetParent(Defaults->GetMesh());
	}
	const UASItemDefinition* SwordItem = LoadObject<UASItemDefinition>(nullptr, TEXT("/Game/ApocalypseSurvival/Items/Definitions/PDA_Item_LongSword"));
	const FName SwordSocket = SwordItem ? SwordItem->EquippedSocketName : NAME_None;
	Weapon->AttachToName = !SwordSocket.IsNone() && Defaults->GetMesh()->DoesSocketExist(SwordSocket) ? SwordSocket : FName(TEXT("hand_r"));
	auto* WeaponMesh = CastChecked<UStaticMeshComponent>(Weapon->ComponentTemplate);
	WeaponMesh->SetStaticMesh(LoadObject<UStaticMesh>(nullptr, TEXT("/Game/Resources/Items/Mesh/Weapons/SM_Item_LongSword")));
	WeaponMesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	WeaponMesh->SetRelativeScale3D(FVector(1.25f));
	Defaults->GetCapsuleComponent()->SetCapsuleSize(70.0f, 200.0f);
	Defaults->GetMesh()->SetRelativeScale3D(FVector(2.2f));
	Defaults->GetMesh()->SetRelativeLocation(FVector(0.0f, 0.0f, -200.0f));
	Defaults->GetMesh()->SetAnimInstanceClass(Animation->GeneratedClass.Get());
	Defaults->GetMesh()->VisibilityBasedAnimTickOption = EVisibilityBasedAnimTickOption::AlwaysTickPoseAndRefreshBones;
	FBlueprintEditorUtils::MarkBlueprintAsStructurallyModified(Boss);
	FKismetEditorUtilities::CompileBlueprint(Boss);
	if (Boss->Status == BS_Error || !SaveGiantAsset(Boss)) return 1;
	UE_LOG(LogTemp, Display, TEXT("GIANT_PRESET_READY: 2.2x mannequin, greatsword, locomotion, two attacks"));
	return 0;
}
