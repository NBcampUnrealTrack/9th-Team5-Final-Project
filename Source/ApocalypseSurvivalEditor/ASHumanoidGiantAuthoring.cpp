#include "ASHumanoidGiantAuthoring.h"

#include "Animation/AnimBlueprint.h"
#include "Animation/Skeleton.h"
#include "Animation/AnimSequence.h"
#include "Animation/AnimData/AnimDataModel.h"
#include "Animation/AnimData/IAnimationDataController.h"
#include "Engine/SkeletalMeshSocket.h"
#include "AssetRegistry/AssetRegistryModule.h"
#include "Serialization/ArchiveReplaceObjectRef.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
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


int32 PrepareHumanoidMechatitanSkeleton()
{
	auto* Mesh = LoadObject<USkeletalMesh>(nullptr, TEXT("/Game/FAB/Mechatitan/Character/SK_Mechatitan.SK_Mechatitan"));
	auto* Skeleton = LoadObject<USkeleton>(nullptr, TEXT("/Game/FAB/Mechatitan/Character/SKEL_Mechatitan.SKEL_Mechatitan"));
	auto* Manny = LoadObject<USkeletalMesh>(nullptr, TEXT("/Game/ContentPack/Characters/Mannequins/Meshes/SKM_Manny_Simple.SKM_Manny_Simple"));
	if (!Mesh || !Skeleton || !Manny) return 1;
	if (!Skeleton->FindSocket(TEXT("HandGrip_R")))
	{
		const auto* SourceSocket = Manny->GetSkeleton()->FindSocket(TEXT("HandGrip_R"));
		if (!SourceSocket) return 1;
		auto ComponentPose = [](const FReferenceSkeleton& Ref)
		{
			TArray<FTransform> Pose; Pose.SetNum(Ref.GetNum());
			for (int32 Index = 0; Index < Ref.GetNum(); ++Index)
			{
				Pose[Index] = Ref.GetRefBonePose()[Index];
				if (Ref.GetParentIndex(Index) != INDEX_NONE) Pose[Index] *= Pose[Ref.GetParentIndex(Index)];
			}
			return Pose;
		};
		const auto Source = ComponentPose(Manny->GetRefSkeleton()); const auto Target = ComponentPose(Mesh->GetRefSkeleton());
		const int32 SH = Manny->GetRefSkeleton().FindBoneIndex(TEXT("hand_r")), TH = Mesh->GetRefSkeleton().FindBoneIndex(TEXT("hand_r"));
		const int32 SF = Manny->GetRefSkeleton().FindBoneIndex(TEXT("middle_01_r")), TF = Mesh->GetRefSkeleton().FindBoneIndex(TEXT("middle_01_r"));
		if (SH == INDEX_NONE || TH == INDEX_NONE || SF == INDEX_NONE || TF == INDEX_NONE) return 1;
		const float PalmScale = Target[TF].GetRelativeTransform(Target[TH]).GetTranslation().Size() / FMath::Max(0.01f, Source[SF].GetRelativeTransform(Source[SH]).GetTranslation().Size());
		const FQuat Frame = Target[TH].GetRotation().Inverse() * Source[SH].GetRotation();
		auto* Socket = NewObject<USkeletalMeshSocket>(Skeleton); Socket->SocketName = TEXT("HandGrip_R"); Socket->BoneName = TEXT("hand_r");
		Socket->RelativeLocation = Frame.RotateVector(SourceSocket->RelativeLocation * PalmScale);
		Socket->RelativeRotation = (Frame * SourceSocket->RelativeRotation.Quaternion()).Rotator();
		Skeleton->Sockets.Add(Socket);
		UE_LOG(LogTemp, Display, TEXT("MECHATITAN_PALM Scale=%f Location=%s Rotation=%s"), PalmScale, *Socket->RelativeLocation.ToString(), *Socket->RelativeRotation.ToString());
	}
	Skeleton->RegisterSlotNode(TEXT("DefaultSlot"));
	Mesh->SetSkeleton(Skeleton);
	return SaveGiantAsset(Skeleton) && SaveGiantAsset(Mesh) ? 0 : 1;
}

int32 ApplyHumanoidMechatitanRetarget(const FString& Base)
{
	TArray<FString> Lines;
	if (!FFileHelper::LoadFileToStringArray(Lines, *(FPaths::ProjectSavedDir() / TEXT("MechatitanRetargetMap.txt")))) return 1;
	TMap<UObject*, UObject*> Replacements;
	TArray<TPair<UAnimBlueprint*, UAnimBlueprint*>> AnimationBlueprints;
	for (const auto& Line : Lines)
	{
		FString OldPath, NewPath;
		if (!Line.Split(TEXT("\t"), &OldPath, &NewPath) || !OldPath.StartsWith(Base) || !NewPath.StartsWith(TEXT("/Game/FAB/Mechatitan/BossRetarget/"))) return 1;
		auto* Old = LoadObject<UObject>(nullptr, *OldPath); auto* New = LoadObject<UObject>(nullptr, *NewPath);
		if (!Old || !New) return 1;
		Replacements.Add(Old, New);
		if (auto* OldBP = Cast<UAnimBlueprint>(Old))
		{
			auto* NewBP = Cast<UAnimBlueprint>(New);
			if (!NewBP || !OldBP->GeneratedClass || !NewBP->GeneratedClass) return 1;
			AnimationBlueprints.Emplace(OldBP, NewBP);
		}
	}
	auto* TargetSkeleton = LoadObject<USkeleton>(nullptr, TEXT("/Game/FAB/Mechatitan/Character/SKEL_Mechatitan.SKEL_Mechatitan"));
	if (!TargetSkeleton) return 1;
	for (const auto& Pair : AnimationBlueprints)
	{
		auto* NewBP = Pair.Value;
		NewBP->TargetSkeleton = TargetSkeleton;
		FArchiveReplaceObjectRef<UObject> Archive(NewBP, Replacements, EArchiveReplaceObjectFlags::IgnoreOuterRef | EArchiveReplaceObjectFlags::IgnoreArchetypeRef);
		FBlueprintEditorUtils::MarkBlueprintAsStructurallyModified(NewBP);
		FKismetEditorUtilities::CompileBlueprint(NewBP);
		if (NewBP->Status == BS_Error || !SaveGiantAsset(NewBP)) return 1;
		Replacements.Add(Pair.Key->GeneratedClass, NewBP->GeneratedClass);
	}
	auto& Registry = FModuleManager::LoadModuleChecked<FAssetRegistryModule>(TEXT("AssetRegistry")).Get();
	Registry.SearchAllAssets(true);
	TArray<FAssetData> Assets; Registry.GetAssetsByPath(*Base.LeftChop(1), Assets, true);
	int32 Updated = 0;
	for (const auto& Data : Assets)
	{
		auto* Asset = Data.GetAsset();
		if (!Asset || Asset->IsA<UAnimationAsset>() || Asset->IsA<UAnimBlueprint>()) continue;
		int64 Count = 0;
		auto Replace = [&](UObject* Object)
		{
			if (!Object) return;
			FArchiveReplaceObjectRef<UObject> Archive(Object, Replacements, EArchiveReplaceObjectFlags::IgnoreOuterRef | EArchiveReplaceObjectFlags::IgnoreArchetypeRef);
			Count += Archive.GetCount();
		};
		Replace(Asset);
		if (auto* BP = Cast<UBlueprint>(Asset))
		{
			if (BP->GeneratedClass) Replace(BP->GeneratedClass->GetDefaultObject());
			if (BP->SimpleConstructionScript) for (USCS_Node* Node : BP->SimpleConstructionScript->GetAllNodes()) Replace(Node->ComponentTemplate);
			if (Count > 0) FBlueprintEditorUtils::MarkBlueprintAsModified(BP);
		}
		if (Count <= 0) continue;
		if (!SaveGiantAsset(Asset)) return 1;
		++Updated;
	}
	UE_LOG(LogTemp, Display, TEXT("MECHATITAN_RETARGET_APPLIED Animations=%d UpdatedAssets=%d"), Lines.Num(), Updated);
	return Updated > 0 ? 0 : 1;
}


int32 RestoreHumanoidMechatitanFingerAnimation()
{
	FPackageName::RegisterMountPoint(TEXT("/MechatitanFingerBackup/"), FPaths::ConvertRelativePathToFull(FPaths::ProjectSavedDir() / TEXT("MechatitanFingerPoseBackup/")));
	auto* Mesh = LoadObject<USkeletalMesh>(nullptr, TEXT("/Game/FAB/Mechatitan/Character/SK_Mechatitan.SK_Mechatitan"));
	if (!Mesh || !Mesh->GetSkeleton()) return 1;
	const auto& Ref = Mesh->GetRefSkeleton(); const auto& SkeletonRef = Mesh->GetSkeleton()->GetReferenceSkeleton();
	auto IsFinger = [](FName Name)
	{
		const FString Bone = Name.ToString();
		return Bone.StartsWith(TEXT("thumb")) || Bone.StartsWith(TEXT("index")) || Bone.StartsWith(TEXT("middle")) || Bone.StartsWith(TEXT("ring")) || Bone.StartsWith(TEXT("pinky"));
	};
	auto& Registry = FModuleManager::LoadModuleChecked<FAssetRegistryModule>(TEXT("AssetRegistry")).Get(); Registry.SearchAllAssets(true);
	TArray<FAssetData> Assets; Registry.GetAssetsByPath(TEXT("/Game/FAB/Mechatitan/BossRetarget/Final/Animations"), Assets, true);
	TArray<UAnimSequence*> Clips;
	for (const auto& Asset : Assets)
	{
		if (auto* Clip = Cast<UAnimSequence>(Asset.GetAsset()))
		{
			if (Clip->GetSkeleton() != Mesh->GetSkeleton() || Clip->GetAdditiveAnimType() != AAT_None) return 1;
			Clips.Add(Clip);
		}
	}
	int32 Updated = 0;
	for (auto* Clip : Clips)
	{
		auto* Backup = LoadObject<UAnimSequence>(nullptr, *(FString(TEXT("/MechatitanFingerBackup/")) + Clip->GetName() + TEXT(".") + Clip->GetName()));
		if (!Backup || Backup->GetDataModel()->GetNumberOfKeys() != Clip->GetDataModel()->GetNumberOfKeys() || !FMath::IsNearlyEqual(Backup->GetPlayLength(), Clip->GetPlayLength(), 0.0001)) return 1;
		const double Length = Clip->GetPlayLength();
		TArray<FTransform> BodyBefore;
		for (int32 Index = 0; Index < SkeletonRef.GetNum(); ++Index)
		{
			if (IsFinger(SkeletonRef.GetBoneName(Index))) continue;
			for (const double Fraction : {0.0, 0.5})
			{
				FTransform& Pose = BodyBefore.AddDefaulted_GetRef();
				Clip->GetBoneTransform(Pose, FSkeletonPoseBoneIndex(Index), FAnimExtractContext(Length * Fraction, false), true);
			}
		}
		auto& Controller = Clip->GetController(); Controller.OpenBracket(FText::FromString(TEXT("Restore original Mechatitan finger animation")), false);
		for (int32 Index = 0; Index < Ref.GetNum(); ++Index)
		{
			const FName Name = Ref.GetBoneName(Index); if (!IsFinger(Name)) continue;
			if (!Backup->GetDataModel()->IsValidBoneTrackName(Name))
			{
				if (Clip->GetDataModel()->IsValidBoneTrackName(Name) && !Controller.RemoveBoneTrack(Name, false)) { Controller.CloseBracket(false); return 1; }
				continue;
			}
			if (!Clip->GetDataModel()->IsValidBoneTrackName(Name) && !Controller.AddBoneCurve(Name, false)) { Controller.CloseBracket(false); return 1; }
			TArray<FTransform> OriginalKeys; Backup->GetDataModel()->GetBoneTrackTransforms(Name, OriginalKeys);
			TArray<FVector3f> Positions, Scales; TArray<FQuat4f> Rotations;
			for (const auto& Pose : OriginalKeys) { Positions.Add(FVector3f(Pose.GetTranslation())); Rotations.Add(FQuat4f(Pose.GetRotation())); Scales.Add(FVector3f(Pose.GetScale3D())); }
			if (!Controller.SetBoneTrackKeys(Name, Positions, Rotations, Scales, false)) { Controller.CloseBracket(false); return 1; }
		}
		Controller.CloseBracket(false);
		int32 Sample = 0;
		for (int32 Index = 0; Index < SkeletonRef.GetNum(); ++Index)
		{
			if (IsFinger(SkeletonRef.GetBoneName(Index))) continue;
			for (const double Fraction : {0.0, 0.5})
			{
				FTransform Pose; Clip->GetBoneTransform(Pose, FSkeletonPoseBoneIndex(Index), FAnimExtractContext(Length * Fraction, false), true);
				if (!Pose.Equals(BodyBefore[Sample++], 0.001f)) return 1;
			}
		}
		for (int32 Index = 0; Index < SkeletonRef.GetNum(); ++Index)
		{
			if (!IsFinger(SkeletonRef.GetBoneName(Index))) continue;
			for (const double Fraction : {0.0, 0.5})
			{
				FTransform Actual, Expected;
				Clip->GetBoneTransform(Actual, FSkeletonPoseBoneIndex(Index), FAnimExtractContext(Length * Fraction, false), true);
				Backup->GetBoneTransform(Expected, FSkeletonPoseBoneIndex(Index), FAnimExtractContext(Length * Fraction, false), true);
				if (!Actual.Equals(Expected, 0.001f)) return 1;
			}
		}
		if (!FMath::IsNearlyEqual(Clip->GetPlayLength(), Length, 0.0001) || !SaveGiantAsset(Clip)) return 1;
		++Updated;
		if (Updated % 20 == 0) UE_LOG(LogTemp, Display, TEXT("MECHATITAN_FINGER_ANIMATION Progress=%d/%d"), Updated, Clips.Num());
	}
	UE_LOG(LogTemp, Display, TEXT("MECHATITAN_FINGER_ANIMATION_RESTORED Clips=%d NonFingerMotionPreserved=1"), Updated);
	return Updated > 0 ? 0 : 1;
}
