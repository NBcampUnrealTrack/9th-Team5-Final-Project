#include "ASZombieEliteAuthoringCommandlet.h"

#include "Animation/AnimBlueprint.h"
#include "Animation/AnimData/IAnimationDataController.h"
#include "Animation/AnimData/IAnimationDataModel.h"
#include "Animation/AnimMontage.h"
#include "Animation/AnimSequence.h"
#include "Animation/BlendSpace1D.h"
#include "Animation/Skeleton.h"
#include "AnimGraphNode_BlendSpacePlayer.h"
#include "AnimGraphNode_LayeredBoneBlend.h"
#include "AnimGraphNode_Root.h"
#include "AnimGraphNode_SequencePlayer.h"
#include "AnimGraphNode_Slot.h"
#include "AssetRegistry/AssetRegistryModule.h"
#include "AssetToolsModule.h"
#include "Camera/CameraShakeBase.h"
#include "Characters/Enemy/Data/ASMonsterDefinition.h"
#include "Characters/Enemy/Data/ASMonsterStatDefinition.h"
#include "Characters/Enemy/Data/ASZombieBrutePatternSet.h"
#include "Characters/Enemy/Data/ASZombieElitePatternSet.h"
#include "Characters/Enemy/ZombieElite/ASZombieEliteCharacter.h"
#include "Components/CapsuleComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "EdGraph/EdGraphSchema.h"
#include "Engine/Blueprint.h"
#include "Engine/SkeletalMesh.h"
#include "Factories/AnimBlueprintFactory.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "GameplayEffect.h"
#include "K2Node_VariableGet.h"
#include "Kismet2/BlueprintEditorUtils.h"
#include "Kismet2/KismetEditorUtilities.h"
#include "Math/InterpCurve.h"
#include "Math/RotationMatrix.h"
#include "Mass/Monster/Data/ASMassMonsterAudioProfile.h"
#include "Misc/FileHelper.h"
#include "Misc/PackageName.h"
#include "PhysicsEngine/PhysicsAsset.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"
#include "StateTree.h"
#include "TwoBoneIK.h"
#include "UObject/SavePackage.h"

namespace
{
using FJson = TSharedPtr<FJsonObject>;

template <class T>
T* Load(const FString& Path)
{
	return LoadObject<T>(nullptr, *Path);
}

template <class T>
T* FindOrCreate(const FString& Path, UClass* Type = T::StaticClass())
{
	if (auto* Existing = LoadObject<T>(nullptr, *Path, nullptr, LOAD_NoWarn))
	{
		return Existing;
	}
	return NewObject<T>(CreatePackage(*Path), Type, *FPackageName::GetShortName(Path), RF_Public | RF_Standalone);
}

UBlueprint* Blueprint(const FString& Path, UClass* Parent)
{
	UBlueprint* Result = LoadObject<UBlueprint>(nullptr, *Path, nullptr, LOAD_NoWarn);
	if (!Result)
	{
		Result = FKismetEditorUtilities::CreateBlueprint(Parent, CreatePackage(*Path),
			*FPackageName::GetShortName(Path), BPTYPE_Normal, UBlueprint::StaticClass(), UBlueprintGeneratedClass::StaticClass());
	}
	if (!Result || Result->ParentClass != Parent)
	{
		return nullptr;
	}
	FKismetEditorUtilities::CompileBlueprint(Result);
	return Result->Status == BS_Error ? nullptr : Result;
}

bool SetObject(const UStruct* Type, void* Data, const FName Name, UObject* Value)
{
	const auto* Field = FindFProperty<FObjectPropertyBase>(Type, Name);
	if (!Field || !Value)
	{
		UE_LOG(LogTemp, Error, TEXT("ZombieElite invalid object field %s.%s: %s"),
			*Type->GetName(), *Name.ToString(), *GetNameSafe(Value));
		return false;
	}
	Field->SetObjectPropertyValue_InContainer(Data, Value);
	return true;
}

bool SetTransform(const UStruct* Type, void* Data, const FName Name, const FTransform& Value)
{
	const auto* Field = FindFProperty<FStructProperty>(Type, Name);
	if (!Field || Field->Struct != TBaseStructure<FTransform>::Get())
	{
		return false;
	}
	*Field->ContainerPtrToValuePtr<FTransform>(Data) = Value;
	return true;
}

FVector VectorField(const FJson& Data, const FString& Key)
{
	const auto& Array = Data->GetArrayField(Key);
	check(Array.Num() == 3);
	return FVector(Array[0]->AsNumber(), Array[1]->AsNumber(), Array[2]->AsNumber());
}

FTransform TransformField(const FJson& Data, const FString& Stem)
{
	const FVector Rotation = VectorField(Data, Stem + TEXT("Rotation"));
	return FTransform(FRotator(Rotation.X, Rotation.Y, Rotation.Z), VectorField(Data, Stem + TEXT("Translation")));
}

struct FArmBoneKeys
{
	TArray<FVector> Positions;
	TArray<FQuat> Rotations;
	TArray<FVector> Scales;

	void Add(const FTransform& Local)
	{
		Positions.Add(Local.GetLocation());
		Rotations.Add(Local.GetRotation());
		Scales.Add(Local.GetScale3D());
	}
};

bool BakeRightArmContact(UAnimSequence& Destination, const UAnimSequence& Source,
	const FInterpCurveVector& WristOffsets, const FQuat& TargetPalmRotation)
{
	const USkeleton* Skeleton = Source.GetSkeleton();
	const IAnimationDataModel* SourceData = Source.GetDataModel();
	if (!Skeleton || !SourceData || Destination.GetSkeleton() != Skeleton
		|| Destination.GetDataModel()->GetNumberOfKeys() != SourceData->GetNumberOfKeys())
	{
		return false;
	}

	const FReferenceSkeleton& Ref = Skeleton->GetReferenceSkeleton();
	const FName Names[] = {TEXT("upperarm_r"), TEXT("lowerarm_r"), TEXT("hand_r")};
	const int32 Upper = Ref.FindBoneIndex(Names[0]);
	const int32 Lower = Ref.FindBoneIndex(Names[1]);
	const int32 Hand = Ref.FindBoneIndex(Names[2]);
	const int32 Middle = Ref.FindBoneIndex(TEXT("middle_01_r"));
	const int32 IndexFinger = Ref.FindBoneIndex(TEXT("index_01_r"));
	const int32 Pinky = Ref.FindBoneIndex(TEXT("pinky_01_r"));
	if (Upper == INDEX_NONE || Lower == INDEX_NONE || Hand == INDEX_NONE
		|| Middle == INDEX_NONE || IndexFinger == INDEX_NONE || Pinky == INDEX_NONE
		|| Ref.GetParentIndex(Lower) != Upper || Ref.GetParentIndex(Hand) != Lower)
	{
		return false;
	}

	FArmBoneKeys Tracks[3];
	TArray<FTransform> Pose;
	Pose.SetNum(FMath::Max3(Middle, IndexFinger, Pinky) + 1);
	const FFrameRate Rate = SourceData->GetFrameRate();
	for (int32 Key = 0; Key < SourceData->GetNumberOfKeys(); ++Key)
	{
		const double Time = Rate.AsSeconds(FFrameTime(Key));
		const FAnimExtractContext Context(Time, false);
		for (int32 Bone = 0; Bone < Pose.Num(); ++Bone)
		{
			FTransform Local;
			Source.GetBoneTransform(Local, FSkeletonPoseBoneIndex(Bone), Context, true);
			const int32 Parent = Ref.GetParentIndex(Bone);
			Pose[Bone] = Parent == INDEX_NONE ? Local : Local * Pose[Parent];
		}

		FTransform Arm[] = {Pose[Upper], Pose[Lower], Pose[Hand]};
		const FVector Offset = WristOffsets.Eval(Time);
		if (!Offset.IsNearlyZero())
		{
			const FVector WristGoal = Arm[2].GetLocation() + Offset;
			AnimationCore::SolveTwoBoneIK(Arm[0], Arm[1], Arm[2], Arm[1].GetLocation(), WristGoal, false, 1.0, 1.0);
		}
		const FVector AlongPalm = Pose[Middle].GetLocation() - Pose[Hand].GetLocation();
		const FVector AcrossPalm = Pose[IndexFinger].GetLocation() - Pose[Pinky].GetLocation();
		const FQuat SourcePalmRotation = FRotationMatrix::MakeFromXY(AlongPalm, AcrossPalm).ToQuat();
		Arm[2].SetRotation(TargetPalmRotation * SourcePalmRotation.Inverse() * Arm[2].GetRotation());
		Tracks[0].Add(Arm[0].GetRelativeTransform(Pose[Ref.GetParentIndex(Upper)]));
		Tracks[1].Add(Arm[1].GetRelativeTransform(Arm[0]));
		Tracks[2].Add(Arm[2].GetRelativeTransform(Arm[1]));
	}

	IAnimationDataController& Controller = Destination.GetController();
	Controller.OpenBracket(FText::FromString(TEXT("Bake Brute right arm contact")), false);
	bool bWroteAllTracks = true;
	for (int32 Index = 0; Index < UE_ARRAY_COUNT(Names) && bWroteAllTracks; ++Index)
	{
		const FArmBoneKeys& Track = Tracks[Index];
		bWroteAllTracks = (Destination.GetDataModel()->IsValidBoneTrackName(Names[Index]) || Controller.AddBoneCurve(Names[Index], false))
			&& Controller.SetBoneTrackKeys(Names[Index], Track.Positions, Track.Rotations, Track.Scales, false);
	}
	Controller.CloseBracket(false);
	return bWroteAllTracks;
}

bool BakeStandingSupport(UAnimSequence& Destination, const UAnimSequence& Support, const double Time)
{
	const USkeleton* Skeleton = Support.GetSkeleton();
	const IAnimationDataModel* SupportData = Support.GetDataModel();
	const IAnimationDataModel* DestinationData = Destination.GetDataModel();
	if (!Skeleton || Destination.GetSkeleton() != Skeleton || !SupportData || !DestinationData
		|| DestinationData->GetNumberOfKeys() <= 0
		|| Time < 0.0 || Time > Support.GetPlayLength())
	{
		return false;
	}

	const FReferenceSkeleton& Ref = Skeleton->GetReferenceSkeleton();
	const int32 Pelvis = Ref.FindBoneIndex(TEXT("pelvis"));
	const int32 LeftThigh = Ref.FindBoneIndex(TEXT("thigh_l"));
	const int32 RightThigh = Ref.FindBoneIndex(TEXT("thigh_r"));
	if (Pelvis == INDEX_NONE || LeftThigh == INDEX_NONE || RightThigh == INDEX_NONE)
	{
		return false;
	}
	const int32 FootIK = Ref.FindBoneIndex(TEXT("ik_foot_root"));
	const int32 KeyCount = DestinationData->GetNumberOfKeys();
	const FAnimExtractContext Context(Time, false);
	IAnimationDataController& Controller = Destination.GetController();
	Controller.OpenBracket(FText::FromString(TEXT("Bake Brute standing support")), false);
	bool bWroteAllTracks = true;
	for (int32 Bone = 0; Bone < Ref.GetRawBoneNum() && bWroteAllTracks; ++Bone)
	{
		const bool bPelvisOrAncestor = Bone == Pelvis || Ref.BoneIsChildOf(Pelvis, Bone);
		const bool bLeg = Bone == LeftThigh || Bone == RightThigh
			|| Ref.BoneIsChildOf(Bone, LeftThigh) || Ref.BoneIsChildOf(Bone, RightThigh);
		const bool bFootIK = FootIK != INDEX_NONE && (Bone == FootIK || Ref.BoneIsChildOf(Bone, FootIK));
		if (!bPelvisOrAncestor && !bLeg && !bFootIK)
		{
			continue;
		}

		const FName BoneName = Ref.GetBoneName(Bone);
		FTransform Local = Ref.GetRawRefBonePose()[Bone];
		if (SupportData->IsValidBoneTrackName(BoneName))
		{
			Support.GetBoneTransform(Local, FSkeletonPoseBoneIndex(Bone), Context, true);
		}
		TArray<FVector> Positions, Scales;
		TArray<FQuat> Rotations;
		Positions.Init(Local.GetLocation(), KeyCount);
		Rotations.Init(Local.GetRotation(), KeyCount);
		Scales.Init(Local.GetScale3D(), KeyCount);
		bWroteAllTracks = (DestinationData->IsValidBoneTrackName(BoneName) || Controller.AddBoneCurve(BoneName, false))
			&& Controller.SetBoneTrackKeys(BoneName, Positions, Rotations, Scales, false);
	}
	Controller.CloseBracket(false);
	return bWroteAllTracks;
}

template <class T>
T* AddAnimNode(UEdGraph* Graph)
{
	T* Node = NewObject<T>(Graph);
	Graph->AddNode(Node, false, false);
	Node->CreateNewGuid();
	Node->PostPlacedNewNode();
	Node->AllocateDefaultPins();
	return Node;
}

class FZombieEliteAuthor
{
public:
	explicit FZombieEliteAuthor(FJson InManifest)
		: Manifest(MoveTemp(InManifest)), Root(Manifest->GetStringField(TEXT("root"))),
		Slot(*Manifest->GetStringField(TEXT("defaultSlot")))
	{
	}

	bool Run()
	{
		Baseline = Load<UASMonsterDefinition>(Manifest->GetStringField(TEXT("baseline")));
		DamageEffect = LoadClass<UGameplayEffect>(nullptr, *Manifest->GetStringField(TEXT("damageEffect")));
		Indicator = LoadClass<AActor>(nullptr, *Manifest->GetStringField(TEXT("indicator")));
		UStateTree* DefaultCombat = Load<UStateTree>(Manifest->GetStringField(TEXT("defaultCombat")));
		USkeletalMesh* RiotMesh = Load<USkeletalMesh>(Path(TEXT("Riot/SK_ZombieRiot")));
		if (!Root.StartsWith(TEXT("/Game/")) || !Baseline || !DamageEffect || !Indicator || !DefaultCombat || !RiotMesh)
		{
			return false;
		}
		TargetSkeleton = RiotMesh->GetSkeleton();
		for (const auto& Montage : Manifest->GetObjectField(TEXT("montages"))->Values)
		{
			if (!AuthorMontage(*Montage.Key, Montage.Value->AsArray()))
			{
				return false;
			}
		}
		for (const auto& Variant : Manifest->GetArrayField(TEXT("variants")))
		{
			if (!AuthorVariant(Variant->AsObject(), DefaultCombat))
			{
				return false;
			}
		}
		return ApplyBruteGrabFix() && (!Manifest->HasField(TEXT("selectedPack")) || ApplyPackBindings());
	}

	bool ApplyPackSelection() const
	{
		const FJson Pack = Manifest->GetObjectField(TEXT("selectedPack"));
		const FJson Montages = Manifest->GetObjectField(TEXT("montages"));
		for (const auto& Item : Pack->GetArrayField(TEXT("montages")))
		{
			const FString Name = Item->AsString();
			const TArray<TSharedPtr<FJsonValue>>* Segments = nullptr;
			if (!Montages->TryGetArrayField(Name, Segments) || !AuthorMontage(Name, *Segments, false))
			{
				UE_LOG(LogTemp, Error, TEXT("Could not author selected Zombie Elite montage %s"), *Name);
				return false;
			}
		}
		return ApplyPackBindings();
	}

	bool ApplyBruteGrabFix(const bool bRebuildHoldMontage = false) const
	{
		const FJson Grab = Manifest->GetObjectField(TEXT("bruteGrab"));
		auto* Patterns = Load<UASZombieBrutePatternSet>(Path(Grab->GetStringField(TEXT("patternSet"))));
		auto* FlightMontage = Load<UAnimMontage>(Path(Grab->GetStringField(TEXT("flightMontage"))));
		if (!Patterns || !FlightMontage || !Patterns->GetOutermost()->GetName().StartsWith(Root + TEXT("/"))
			|| !FlightMontage->GetOutermost()->GetName().StartsWith(Root + TEXT("/")))
		{
			return false;
		}

		for (FASMonsterPatternEntry& Entry : Patterns->PatternEntries)
		{
			if (auto* Config = Entry.RuntimeConfig.GetMutablePtr<FASZombieBruteGrabConfig>())
			{
				UAnimMontage* ContactMontage = Config->GrabMontage;
				if (!ContactMontage || !ContactMontage->GetOutermost()->GetName().StartsWith(Root + TEXT("/")))
				{
					return false;
				}
				if (bRebuildHoldMontage && !RebuildBruteGrabMontage(Config->HoldMontage))
				{
					return false;
				}
				Config->GrabFeetOffset = VectorField(Grab, TEXT("feetOffset"));
				Config->ThrowVisualPitchDegrees = Grab->GetNumberField(TEXT("visualPitchDegrees"));
				Config->PlayerThrownMontage = FlightMontage;
				ContactMontage->BlendIn.SetBlendTime(Grab->GetNumberField(TEXT("contactBlendInSeconds")));
				ContactMontage->PostEditChange();
				FlightMontage->BlendIn.SetBlendTime(Grab->GetNumberField(TEXT("flightBlendInSeconds")));
				FlightMontage->PostEditChange();
				UE_LOG(LogTemp, Display, TEXT("ZombieEliteGrabFix Offset=%s Pitch=%.1f ContactBlendIn=%.3f FlightBlendIn=%.3f"),
					*Config->GrabFeetOffset.ToCompactString(), Config->ThrowVisualPitchDegrees,
					ContactMontage->BlendIn.GetBlendTime(), FlightMontage->BlendIn.GetBlendTime());
				return Save(ContactMontage) && Save(FlightMontage) && Save(Patterns);
			}
		}
		return false;
	}

	bool ApplyBruteGrabContact() const
	{
		const FJson Grab = Manifest->GetObjectField(TEXT("bruteGrab"));
		const auto* Patterns = Load<UASZombieBrutePatternSet>(Path(Grab->GetStringField(TEXT("patternSet"))));
		if (!Patterns)
		{
			return false;
		}
		for (const FASMonsterPatternEntry& Entry : Patterns->PatternEntries)
		{
			if (const auto* Config = Entry.RuntimeConfig.GetPtr<FASZombieBruteGrabConfig>())
			{
				return RebuildBruteGrabMontage(Config->GrabMontage) && RebuildBruteGrabMontage(Config->HoldMontage);
			}
		}
		return false;
	}

private:
	FString Path(const FString& Relative) const { return Root / Relative; }

	bool ApplyPackFields(const UStruct* Type, void* Value, const FJson& Fields) const
	{
		for (const auto& Item : Fields->Values)
		{
			const FName Name(*Item.Key);
			const auto& Field = Item.Value;
			if (Field->Type == EJson::String)
			{
				if (const auto* Enum = FindFProperty<FEnumProperty>(Type, Name))
				{
					const int64 EnumValue = Enum->GetEnum()->GetValueByNameString(Field->AsString());
					if (EnumValue == INDEX_NONE)
					{
						UE_LOG(LogTemp, Error, TEXT("Invalid enum field %s.%s"), *Type->GetName(), *Name.ToString());
						return false;
					}
					Enum->GetUnderlyingProperty()->SetIntPropertyValue(Enum->ContainerPtrToValuePtr<void>(Value), EnumValue);
					continue;
				}
				if (auto* Reference = Load<UAnimMontage>(Path(Field->AsString()));
					!Reference || !Reference->GetOutermost()->GetName().StartsWith(Root + TEXT("/"))
					|| !SetObject(Type, Value, Name, Reference))
				{
					UE_LOG(LogTemp, Error, TEXT("Invalid selected montage %s for %s"), *Field->AsString(), *Item.Key);
					return false;
				}
			}
			else if (Field->Type == EJson::Number)
			{
				const auto* Number = FindFProperty<FFloatProperty>(Type, Name);
				if (!Number)
				{
					UE_LOG(LogTemp, Error, TEXT("Invalid numeric field %s.%s"), *Type->GetName(), *Name.ToString());
					return false;
				}
				Number->SetPropertyValue_InContainer(Value, Field->AsNumber());
			}
			else if (Field->Type != EJson::Array || !SetPackVector(Type, Value, Name, Field->AsArray()))
			{
				UE_LOG(LogTemp, Error, TEXT("Invalid vector field %s.%s"), *Type->GetName(), *Name.ToString());
				return false;
			}
		}
		return true;
	}

	static bool SetPackVector(const UStruct* Type, void* Value, FName Name,
		const TArray<TSharedPtr<FJsonValue>>& Components)
	{
		const auto* Vector = FindFProperty<FStructProperty>(Type, Name);
		if (!Vector)
		{
			return false;
		}
		if (Vector->Struct == TBaseStructure<FVector2D>::Get() && Components.Num() == 2)
		{
			*Vector->ContainerPtrToValuePtr<FVector2D>(Value) = FVector2D(Components[0]->AsNumber(), Components[1]->AsNumber());
			return true;
		}
		if (Vector->Struct == TBaseStructure<FVector>::Get() && Components.Num() == 3)
		{
			*Vector->ContainerPtrToValuePtr<FVector>(Value) = FVector(
				Components[0]->AsNumber(), Components[1]->AsNumber(), Components[2]->AsNumber());
			return true;
		}
		return false;
	}

	bool ApplyPackBindings() const
	{
		const FJson Pack = Manifest->GetObjectField(TEXT("selectedPack"));
		for (const auto& Item : Pack->GetObjectField(TEXT("patterns"))->Values)
		{
			auto* PatternSet = Load<UASZombieElitePatternSet>(Path(FString(*Item.Key)));
			if (!PatternSet)
			{
				return false;
			}
			for (const auto& Pattern : Item.Value->AsObject()->Values)
			{
				const FString Suffix = FString(TEXT(".")) + *Pattern.Key;
				FASMonsterPatternEntry* Entry = PatternSet->PatternEntries.FindByPredicate([&Suffix](const FASMonsterPatternEntry& Candidate)
				{
					return Candidate.PatternId.ToString().EndsWith(Suffix);
				});
				if (!Entry || !Entry->RuntimeConfig.IsValid()
					|| !ApplyPackFields(Entry->RuntimeConfig.GetScriptStruct(), Entry->RuntimeConfig.GetMutableMemory(), Pattern.Value->AsObject()))
				{
					UE_LOG(LogTemp, Error, TEXT("Could not bind selected Zombie Elite clips for %s"), *Pattern.Key);
					return false;
				}
			}
			PatternSet->PostEditChange();
			if (!Save(PatternSet))
			{
				return false;
			}
		}

		const FJson Guard = Pack->GetObjectField(TEXT("guard"));
		auto* Character = Load<UBlueprint>(Path(Guard->GetStringField(TEXT("blueprint"))));
		auto* Defaults = Character && Character->GeneratedClass ? Character->GeneratedClass->GetDefaultObject() : nullptr;
		const auto* Config = Defaults ? FindFProperty<FStructProperty>(Defaults->GetClass(), TEXT("GuardConfig")) : nullptr;
		if (!Config || !ApplyPackFields(Config->Struct, Config->ContainerPtrToValuePtr<void>(Defaults),
			Guard->GetObjectField(TEXT("fields"))))
		{
			return false;
		}
		FBlueprintEditorUtils::MarkBlueprintAsModified(Character);
		return Save(Character) && AuthorPackGuardLayer(Guard)
			&& (!Pack->HasField(TEXT("feedback")) || AuthorPackFeedback(Pack->GetObjectField(TEXT("feedback"))));
	}

	UClass* AuthorShakePreset(const FJson& Spec) const
	{
		const FString Source = Spec->GetStringField(TEXT("source"));
		FString Output;
		if (!Spec->TryGetStringField(TEXT("output"), Output))
		{
			return LoadClass<UCameraShakeBase>(nullptr, *Source);
		}

		const FString Destination = Path(Output);
		if (!Destination.StartsWith(Root + TEXT("/")))
		{
			return nullptr;
		}
		auto* Blueprint = LoadObject<UBlueprint>(nullptr, *Destination, nullptr, LOAD_NoWarn);
		if (!Blueprint)
		{
			if (auto* Original = Load<UBlueprint>(Source))
			{
				Blueprint = Cast<UBlueprint>(FAssetToolsModule::GetModule().Get().DuplicateAsset(
					FPackageName::GetShortName(Destination), FPackageName::GetLongPackagePath(Destination), Original));
			}
		}
		auto* Shake = Blueprint && Blueprint->GeneratedClass
			? Cast<UCameraShakeBase>(Blueprint->GeneratedClass->GetDefaultObject()) : nullptr;
		UCameraShakePattern* Pattern = Shake ? Shake->GetRootShakePattern() : nullptr;
		if (!Pattern || Pattern->GetOuter() != Shake
			|| !ApplyPackFields(Pattern->GetClass(), Pattern, Spec->GetObjectField(TEXT("pattern"))))
		{
			return nullptr;
		}
		FBlueprintEditorUtils::MarkBlueprintAsModified(Blueprint);
		return Save(Blueprint) ? Blueprint->GeneratedClass : nullptr;
	}

	bool AuthorPackFeedback(const FJson& Feedback) const
	{
		for (const auto& ProfileSpec : Feedback->GetObjectField(TEXT("profiles"))->Values)
		{
			const FString Destination = Path(FString(*ProfileSpec.Key));
			if (!Destination.StartsWith(Root + TEXT("/")))
			{
				return false;
			}
			auto* Profile = FindOrCreate<UASMassMonsterAudioProfile>(Destination);
			for (const auto& Event : ProfileSpec.Value->AsObject()->Values)
			{
				const FGameplayTag Tag = FGameplayTag::RequestGameplayTag(FName(*Event.Key), false);
				const FJson Spec = Event.Value->AsObject();
				FASMonsterCameraShakeEntry Entry;
				Entry.ShakeClass = AuthorShakePreset(Spec);
				if (!Tag.IsValid() || !Entry.ShakeClass)
				{
					UE_LOG(LogTemp, Error, TEXT("Invalid elite camera shake %s"), *Event.Key);
					return false;
				}
				Entry.Scale = Spec->GetNumberField(TEXT("scale"));
				Entry.InnerRadius = Spec->GetNumberField(TEXT("innerRadius"));
				Entry.OuterRadius = Spec->GetNumberField(TEXT("outerRadius"));
				Entry.MinInterval = Feedback->GetNumberField(TEXT("minInterval"));
				Entry.bShareIntervalAcrossSources = true;
				Profile->CameraShakes.Add(Tag, Entry);
			}
			Profile->PostEditChange();
			if (!Save(Profile))
			{
				return false;
			}
		}

		const FJson Impact = Feedback->GetObjectField(TEXT("grabImpact"));
		auto* Brute = Load<UBlueprint>(Path(Impact->GetStringField(TEXT("blueprint"))));
		auto* Defaults = Brute && Brute->GeneratedClass ? Brute->GeneratedClass->GetDefaultObject() : nullptr;
		if (!Defaults || !SetObject(Defaults->GetClass(), Defaults, TEXT("GrabSlamDust"),
			Load<UObject>(Impact->GetStringField(TEXT("dust"))))
			|| !ApplyPackFields(Defaults->GetClass(), Defaults, Impact->GetObjectField(TEXT("fields"))))
		{
			return false;
		}
		FBlueprintEditorUtils::MarkBlueprintAsModified(Brute);
		return Save(Brute);
	}

	bool AuthorPackGuardLayer(const FJson& Guard) const
	{
		auto* Anim = Load<UAnimBlueprint>(Path(Guard->GetStringField(TEXT("animBlueprint"))));
		auto* Sequence = Load<UAnimSequence>(Path(Guard->GetStringField(TEXT("idle"))));
		const FName Branch(*Guard->GetStringField(TEXT("branchBone")));
		if (!Anim || !Sequence || Anim->TargetSkeleton != Sequence->GetSkeleton()
			|| Anim->TargetSkeleton->GetReferenceSkeleton().FindBoneIndex(Branch) == INDEX_NONE)
		{
			UE_LOG(LogTemp, Error, TEXT("Invalid guard animation blueprint, sequence or branch bone %s"), *Branch.ToString());
			return false;
		}
		for (UEdGraph* Graph : Anim->FunctionGraphs)
		{
			for (UEdGraphNode* GraphNode : Graph->Nodes)
			{
				const auto* SlotNode = Cast<UAnimGraphNode_Slot>(GraphNode);
				if (!SlotNode || SlotNode->Node.SlotName != Slot)
				{
					continue;
				}
				auto* Input = SlotNode->FindPin(TEXT("Source"));
				if (!Input || Input->LinkedTo.Num() != 1)
				{
					UE_LOG(LogTemp, Error, TEXT("The guard montage slot must have one incoming locomotion pose"));
					return false;
				}
				auto* Base = Input->LinkedTo[0];
				auto* Layer = Cast<UAnimGraphNode_LayeredBoneBlend>(Base->GetOwningNode());
				if (!Layer)
				{
					Layer = AddAnimNode<UAnimGraphNode_LayeredBoneBlend>(Graph);
					Layer->NodePosX = SlotNode->NodePosX - 330;
					Layer->NodePosY = SlotNode->NodePosY;
					Input->BreakLinkTo(Base);
					const UEdGraphSchema* Schema = Graph->GetSchema();
					if (!Schema->TryCreateConnection(Base, Layer->FindPin(TEXT("BasePose")))
						|| !Schema->TryCreateConnection(Layer->FindPin(TEXT("Pose")), Input))
					{
						UE_LOG(LogTemp, Error, TEXT("Could not connect the guard layer to the locomotion and montage nodes"));
						return false;
					}
				}
				if (!Layer->Node.LayerSetup.IsValidIndex(0))
				{
					return false;
				}
				FBranchFilter Filter;
				Filter.BoneName = Branch;
				Filter.BlendDepth = 1;
				Layer->Node.LayerSetup[0].BranchFilters = {Filter};
				Layer->Node.InvalidatePerBoneBlendWeights();
				auto* UpperBody = Layer->FindPin(TEXT("BlendPoses_0"));
				if (!UpperBody)
				{
					return false;
				}
				auto* Player = UpperBody->LinkedTo.Num() == 1
					? Cast<UAnimGraphNode_SequencePlayer>(UpperBody->LinkedTo[0]->GetOwningNode()) : nullptr;
				if (!Player)
				{
					Player = AddAnimNode<UAnimGraphNode_SequencePlayer>(Graph);
					Player->NodePosX = Layer->NodePosX - 250;
					Player->NodePosY = Layer->NodePosY + 240;
					if (!Graph->GetSchema()->TryCreateConnection(Player->FindPin(TEXT("Pose")), UpperBody))
					{
						UE_LOG(LogTemp, Error, TEXT("Could not connect the guard idle sequence player to the upper-body layer"));
						return false;
					}
				}
				Player->SetAnimationAsset(Sequence);
				Player->ReconstructNode();
				FBlueprintEditorUtils::MarkBlueprintAsStructurallyModified(Anim);
				FKismetEditorUtilities::CompileBlueprint(Anim);
				return Anim->Status != BS_Error && Save(Anim);
			}
		}
		UE_LOG(LogTemp, Error, TEXT("The guard animation blueprint has no montage slot named %s"), *Slot.ToString());
		return false;
	}

	bool RebuildBruteGrabMontage(const UAnimMontage* Montage) const
	{
		if (!Montage || !Montage->GetOutermost()->GetName().StartsWith(Root + TEXT("/")))
		{
			return false;
		}
		const FString Name = Montage->GetOutermost()->GetName().RightChop(Root.Len() + 1);
		const TArray<TSharedPtr<FJsonValue>>* Segments = nullptr;
		return Manifest->GetObjectField(TEXT("montages"))->TryGetArrayField(Name, Segments)
			&& AuthorMontage(Name, *Segments, false);
	}

	UAnimSequence* AuthorRightArmContact(const FJson& Spec, UAnimSequence& Source) const
	{
		const FString Destination = Path(Spec->GetStringField(TEXT("clip")));
		if (!Destination.StartsWith(Root + TEXT("/")) || Source.GetOutermost()->GetName() == Destination)
		{
			return nullptr;
		}
		FInterpCurveVector WristOffsets;
		for (const auto& Value : Spec->GetArrayField(TEXT("keys")))
		{
			const FJson Key = Value->AsObject();
			WristOffsets.AddPoint(Key->GetNumberField(TEXT("time")), VectorField(Key, TEXT("wristOffset")));
		}
		auto* Clip = LoadObject<UAnimSequence>(nullptr, *Destination, nullptr, LOAD_NoWarn);
		if (!Clip)
		{
			const FName Name(*FPackageName::GetShortName(Destination));
			Clip = DuplicateObject<UAnimSequence>(&Source, CreatePackage(*Destination), Name);
			Clip->SetFlags(RF_Public | RF_Standalone);
		}
		const FVector PalmDirection = VectorField(Spec, TEXT("palmDirection"));
		const FVector AcrossPalm = VectorField(Spec, TEXT("acrossPalm"));
		const FQuat PalmRotation = FRotationMatrix::MakeFromXY(PalmDirection, AcrossPalm).ToQuat();
		if (!BakeRightArmContact(*Clip, Source, WristOffsets, PalmRotation))
		{
			UE_LOG(LogTemp, Error, TEXT("ZombieElite failed to bake right arm contact: %s"), *Destination);
			return nullptr;
		}
		Clip->PostEditChange();
		return Save(Clip) ? Clip : nullptr;
	}

	bool Save(UObject* Asset) const
	{
		if (!Asset || !Asset->GetOutermost()->GetName().StartsWith(Root + TEXT("/")))
		{
			return false;
		}
		UPackage* Package = Asset->GetOutermost();
		const FString Filename = FPackageName::LongPackageNameToFilename(Package->GetName(), FPackageName::GetAssetPackageExtension());
		FSavePackageArgs Args;
		Args.TopLevelFlags = RF_Public | RF_Standalone;
		FAssetRegistryModule::AssetCreated(Asset);
		return UPackage::SavePackage(Package, Asset, *Filename, Args);
	}

	UAnimSequence* PrepareSequence(UAnimSequence* Sequence, const bool bPlayer, const bool bLockFirstFrame = false) const
	{
		if (!Sequence || !Sequence->GetOutermost()->GetName().StartsWith(Root + TEXT("/")))
		{
			return nullptr;
		}
		if (!bPlayer && Sequence->GetSkeleton() != TargetSkeleton && !Sequence->ReplaceSkeleton(TargetSkeleton, false))
		{
			UE_LOG(LogTemp, Error, TEXT("ZombieElite could not assign skeleton to %s"), *Sequence->GetPathName());
			return nullptr;
		}
		Sequence->bEnableRootMotion = false;
		Sequence->bForceRootLock = true;
		if (bLockFirstFrame)
		{
			Sequence->RootMotionRootLock = ERootMotionRootLock::AnimFirstFrame;
		}
		Sequence->Notifies.Reset();
		Sequence->PostEditChange();
		return Save(Sequence) ? Sequence : nullptr;
	}

	UAnimSequence* AuthorStandingSupport(const FString& MontageName, const int32 SegmentIndex, UAnimSequence& Source,
		const FString& SupportClip, const double SupportTime) const
	{
		const FString SourcePackage = Source.GetOutermost()->GetName();
		const FString Folder = FPackageName::GetLongPackagePath(SourcePackage);
		const FString Name = FPackageName::GetShortName(MontageName) + FString::Printf(TEXT("_SupportPose%d"), SegmentIndex);
		const FString Destination = Folder / Name;
		auto* Support = Load<UAnimSequence>(Path(SupportClip));
		if (!SourcePackage.StartsWith(Root + TEXT("/")) || SourcePackage == Destination || !Support
			|| Support->GetOutermost()->GetName() == Destination || Support->GetSkeleton() != Source.GetSkeleton()
			|| FPackageName::GetLongPackagePath(Support->GetOutermost()->GetName()) != Folder)
		{
			return nullptr;
		}

		auto* Clip = LoadObject<UAnimSequence>(nullptr, *Destination, nullptr, LOAD_NoWarn);
		if (!Clip)
		{
			Clip = DuplicateObject<UAnimSequence>(&Source, CreatePackage(*Destination), FName(*Name));
			Clip->SetFlags(RF_Public | RF_Standalone);
		}
		if (!BakeStandingSupport(*Clip, *Support, SupportTime))
		{
			UE_LOG(LogTemp, Error, TEXT("ZombieElite failed to bake standing support: %s"), *Destination);
			return nullptr;
		}
		Clip->bEnableRootMotion = false;
		Clip->bForceRootLock = true;
		Clip->RootMotionRootLock = ERootMotionRootLock::AnimFirstFrame;
		Clip->Notifies.Reset();
		Clip->PostEditChange();
		return Save(Clip) ? Clip : nullptr;
	}

	bool AuthorMontage(const FString& Name, const TArray<TSharedPtr<FJsonValue>>& Segments,
		const bool bPrepareSequences = true) const
	{
		auto* Montage = FindOrCreate<UAnimMontage>(Path(Name));
		Montage->SlotAnimTracks.Reset();
		Montage->CompositeSections.Reset();
		FSlotAnimationTrack& Track = Montage->SlotAnimTracks.AddDefaulted_GetRef();
		Track.SlotName = Slot;
		float Time = 0.0f;
		bool bLoop = false;
		for (const auto& Value : Segments)
		{
			const FJson SegmentSpec = Value->AsObject();
			const FString ClipPath = Path(SegmentSpec->GetStringField(TEXT("clip")));
			FString SupportClip;
			const bool bStandingSupport = SegmentSpec->TryGetStringField(TEXT("supportPoseClip"), SupportClip);
			const bool bPlayer = Name.EndsWith(TEXT("_PlayerThrown")) || Name.StartsWith(TEXT("Player/"));
			UAnimationAsset* Clip = Load<UAnimationAsset>(ClipPath);
			UAnimSequence* Sequence = Cast<UAnimSequence>(Clip);
			if (const auto* SourceMontage = Cast<UAnimMontage>(Clip);
				SourceMontage && !SourceMontage->SlotAnimTracks.IsEmpty() && !SourceMontage->SlotAnimTracks[0].AnimTrack.AnimSegments.IsEmpty())
			{
				Sequence = Cast<UAnimSequence>(SourceMontage->SlotAnimTracks[0].AnimTrack.AnimSegments[0].GetAnimReference());
			}
			if (bPrepareSequences && !bStandingSupport)
			{
				Sequence = PrepareSequence(Sequence, bPlayer);
			}
			if (!Sequence)
			{
				return false;
			}
			if (bStandingSupport)
			{
				double SupportTime = 0.0;
				SegmentSpec->TryGetNumberField(TEXT("supportPoseTime"), SupportTime);
				Sequence = AuthorStandingSupport(Name, Track.AnimTrack.AnimSegments.Num(), *Sequence, SupportClip, SupportTime);
				if (!Sequence)
				{
					return false;
				}
			}
			const FJson* RightArmContact = nullptr;
			if (SegmentSpec->TryGetObjectField(TEXT("rightArmContact"), RightArmContact))
			{
				Sequence = AuthorRightArmContact(*RightArmContact, *Sequence);
				if (!Sequence)
				{
					return false;
				}
			}
			if (Time == 0.0f)
			{
				Montage->SetSkeleton(Sequence->GetSkeleton());
				SegmentSpec->TryGetBoolField(TEXT("autoBlendOut"), Montage->bEnableAutoBlendOut);
				double BlendIn = 0.0;
				double BlendOut = 0.0;
				if (SegmentSpec->TryGetNumberField(TEXT("blendIn"), BlendIn))
				{
					Montage->BlendIn.SetBlendTime(BlendIn);
				}
				if (SegmentSpec->TryGetNumberField(TEXT("blendOut"), BlendOut))
				{
					Montage->BlendOut.SetBlendTime(BlendOut);
				}
			}
			double Start = 0.0;
			double End = Sequence->GetPlayLength();
			double Duration = 0.0;
			SegmentSpec->TryGetNumberField(TEXT("start"), Start);
			SegmentSpec->TryGetNumberField(TEXT("end"), End);
			SegmentSpec->TryGetNumberField(TEXT("duration"), Duration);
			SegmentSpec->TryGetBoolField(TEXT("loop"), bLoop);
			if (Start < 0.0 || End <= Start || End > Sequence->GetPlayLength() + UE_KINDA_SMALL_NUMBER)
			{
				UE_LOG(LogTemp, Error, TEXT("ZombieElite invalid segment %s [%.3f, %.3f] length %.3f"),
					*ClipPath, Start, End, Sequence->GetPlayLength());
				return false;
			}
			Duration = Duration > 0.0 ? Duration : End - Start;
			FAnimSegment& Segment = Track.AnimTrack.AnimSegments.AddDefaulted_GetRef();
			Segment.SetAnimReference(Sequence);
			Segment.StartPos = Time;
			Segment.AnimStartTime = Start;
			Segment.AnimEndTime = End;
			Segment.AnimPlayRate = (End - Start) / Duration;
			Segment.LoopingCount = 1;
			Time += Duration;
		}
		if (Time <= 0.0f)
		{
			return false;
		}
		Montage->SetCompositeLength(Time);
		const int32 SectionIndex = Montage->AddAnimCompositeSection(TEXT("Default"), 0.0f);
		if (bLoop && Montage->CompositeSections.IsValidIndex(SectionIndex))
		{
			Montage->CompositeSections[SectionIndex].NextSectionName = TEXT("Default");
		}
		Montage->PostEditChange();
		return Save(Montage);
	}

	UAnimBlueprint* AuthorAnimation(const FString& Folder, const FString& Name, USkeletalMesh* Mesh, const FJson& Spec) const
	{
		UAnimSequence* Idle = PrepareSequence(Load<UAnimSequence>(Path(Spec->GetStringField(TEXT("idle")))), false);
		UAnimSequence* Walk = PrepareSequence(Load<UAnimSequence>(Path(Spec->GetStringField(TEXT("walk")))), false, true);
		const float BlendSpeed = Manifest->GetNumberField(TEXT("locomotionBlendSpeed"));
		const float GaitSpeed = Spec->GetNumberField(TEXT("gaitGroundSpeed"));
		if (!Idle || !Walk || BlendSpeed <= 0.0f || GaitSpeed <= 0.0f || Walk->RateScale <= 0.0f)
		{
			return nullptr;
		}
		auto* Blend = FindOrCreate<UBlendSpace1D>(Folder / (TEXT("BS_Zombie") + Name));
		Blend->SetSkeleton(Mesh->GetSkeleton());
		while (Blend->GetNumberOfBlendSamples())
		{
			Blend->DeleteSample(Blend->GetNumberOfBlendSamples() - 1);
		}
		auto& Axis = const_cast<FBlendParameter&>(Blend->GetBlendParameter(0));
		Axis.DisplayName = TEXT("Speed");
		Axis.Min = 0.0f;
		Axis.Max = BlendSpeed;
		Blend->bScaleAnimation = true;
		const int32 IdleSample = Blend->AddSample(Idle, FVector::ZeroVector);
		const int32 WalkSample = Blend->AddSample(Walk, FVector(BlendSpeed, 0.0, 0.0));
		if (IdleSample == INDEX_NONE || WalkSample == INDEX_NONE)
		{
			return nullptr;
		}
		// Above the blend endpoint the gait keeps full weight and UE scales its rate by actual speed.
		const_cast<FBlendSample&>(Blend->GetBlendSample(WalkSample)).RateScale = BlendSpeed / (GaitSpeed * Walk->RateScale);
		Blend->ValidateSampleData();
		Blend->ResampleData();
		Blend->PostEditChange();
		if (!Save(Blend))
		{
			return nullptr;
		}

		const FString AnimPath = Folder / (TEXT("ABP_Zombie") + Name);
		if (auto* Existing = LoadObject<UAnimBlueprint>(nullptr, *AnimPath, nullptr, LOAD_NoWarn))
		{
			return Existing;
		}
		auto* Factory = NewObject<UAnimBlueprintFactory>();
		Factory->ParentClass = UASZombieEliteAnimInstance::StaticClass();
		Factory->TargetSkeleton = Mesh->GetSkeleton();
		Factory->PreviewSkeletalMesh = Mesh;
		auto* Anim = Cast<UAnimBlueprint>(Factory->FactoryCreateNew(UAnimBlueprint::StaticClass(), CreatePackage(*AnimPath),
			*FPackageName::GetShortName(AnimPath), RF_Public | RF_Standalone, nullptr, GWarn));
		if (!Anim)
		{
			return nullptr;
		}
		for (UEdGraph* Graph : Anim->FunctionGraphs)
		{
			for (UEdGraphNode* Node : Graph->Nodes)
			{
				if (auto* Output = Cast<UAnimGraphNode_Root>(Node))
				{
					auto* Player = AddAnimNode<UAnimGraphNode_BlendSpacePlayer>(Graph);
					Player->SetAnimationAsset(Blend);
					Player->ReconstructNode();
					Player->NodePosX = -540;
					auto* Speed = AddAnimNode<UK2Node_VariableGet>(Graph);
					Speed->VariableReference.SetSelfMember(TEXT("GroundSpeed"));
					Speed->ReconstructNode();
					Speed->NodePosX = -760;
					Speed->NodePosY = 120;
					auto* SlotNode = AddAnimNode<UAnimGraphNode_Slot>(Graph);
					SlotNode->Node.SlotName = Slot;
					SlotNode->NodePosX = -260;
					const UEdGraphSchema* Schema = Graph->GetSchema();
					if (!Schema->TryCreateConnection(Speed->FindPin(TEXT("GroundSpeed")), Player->FindPin(TEXT("X")))
						|| !Schema->TryCreateConnection(Player->FindPin(TEXT("Pose")), SlotNode->FindPin(TEXT("Source")))
						|| !Schema->TryCreateConnection(SlotNode->FindPin(TEXT("Pose")), Output->FindPin(TEXT("Result"))))
					{
						return nullptr;
					}
					FBlueprintEditorUtils::MarkBlueprintAsStructurallyModified(Anim);
					FKismetEditorUtilities::CompileBlueprint(Anim);
					return Anim->Status != BS_Error && Save(Anim) ? Anim : nullptr;
				}
			}
		}
		return nullptr;
	}

	bool AuthorPatterns(UASZombieElitePatternSet& Patterns, const FString& Folder, const FString& Name,
		const FJson& Spec) const
	{
		Patterns.PatternEntries = Patterns.GetClass()->GetDefaultObject<UASZombieElitePatternSet>()->PatternEntries;
		Patterns.Behavior.MoveSpeedMultiplier = Spec->GetNumberField(TEXT("speed"));
		const FJson MontageMap = Spec->GetObjectField(TEXT("patternMontages"));
		for (FASMonsterPatternEntry& Entry : Patterns.PatternEntries)
		{
			FString Prefix, Suffix;
			Entry.PatternId.ToString().Split(TEXT("."), &Prefix, &Suffix, ESearchCase::CaseSensitive, ESearchDir::FromEnd);
			UClass* Parent = Entry.AbilityClass.Get();
			UBlueprint* GA = Parent ? Blueprint(Folder / (TEXT("GA_Zombie") + Name + TEXT("_") + Suffix), Parent) : nullptr;
			const UScriptStruct* Struct = Entry.RuntimeConfig.GetScriptStruct();
			void* Config = Entry.RuntimeConfig.GetMutableMemory();
			const TSharedPtr<FJsonObject>* MontageFields = nullptr;
			if (!GA || !Struct || !Config || !MontageMap->TryGetObjectField(Suffix, MontageFields)
				|| !SetObject(Struct, Config, TEXT("DamageEffectClass"), DamageEffect))
			{
				return false;
			}
			for (const auto& Field : (*MontageFields)->Values)
			{
				if (!SetObject(Struct, Config, FName(*Field.Key), Load<UAnimMontage>(Path(Field.Value->AsString()))))
				{
					return false;
				}
			}
			if (FindFProperty<FObjectPropertyBase>(Struct, TEXT("IndicatorClass")))
			{
				SetObject(Struct, Config, TEXT("IndicatorClass"), Indicator);
			}
			auto* Defaults = GA->GeneratedClass->GetDefaultObject();
			if (FindFProperty<FObjectPropertyBase>(Defaults->GetClass(), TEXT("AttackIndicatorClass")))
			{
				SetObject(Defaults->GetClass(), Defaults, TEXT("AttackIndicatorClass"), Indicator);
			}
			FBlueprintEditorUtils::MarkBlueprintAsModified(GA);
			if (!Save(GA))
			{
				return false;
			}
			Entry.AbilityClass = GA->GeneratedClass.Get();
		}
		return Save(&Patterns);
	}

	bool AuthorVariant(const FJson& Spec, UStateTree* DefaultCombat) const
	{
		const FString Name = Spec->GetStringField(TEXT("name"));
		const FString Folder = Path(Name);
		const FString Zombie = TEXT("Zombie") + Name;
		auto* Mesh = Load<USkeletalMesh>(Folder / (TEXT("SK_") + Zombie));
		auto* Physics = Load<UPhysicsAsset>(Folder / (TEXT("PHYS_") + Zombie));
		UClass* CharacterType = LoadClass<AASZombieEliteCharacter>(nullptr, *(TEXT("/Script/ApocalypseSurvival.AS") + Zombie + TEXT("Character")));
		UClass* PatternType = LoadClass<UASZombieElitePatternSet>(nullptr, *(TEXT("/Script/ApocalypseSurvival.AS") + Zombie + TEXT("PatternSet")));
		if (!Mesh || !Physics || !CharacterType || !PatternType || Mesh->GetSkeleton() != TargetSkeleton)
		{
			return false;
		}
		Mesh->SetPhysicsAsset(Physics);
		if (!Save(Mesh))
		{
			return false;
		}

		auto* Patterns = FindOrCreate<UASZombieElitePatternSet>(Folder / (TEXT("DA_PatternSet_") + Zombie), PatternType);
		if (!AuthorPatterns(*Patterns, Folder, Name, Spec))
		{
			return false;
		}
		const FString DefinitionPath = Folder / (TEXT("DA_") + Zombie);
		auto* Definition = LoadObject<UASMonsterDefinition>(nullptr, *DefinitionPath, nullptr, LOAD_NoWarn);
		if (!Definition)
		{
			Definition = DuplicateObject<UASMonsterDefinition>(Baseline, CreatePackage(*DefinitionPath), *FPackageName::GetShortName(DefinitionPath));
			Definition->SetFlags(RF_Public | RF_Standalone);
		}
		Definition->DisplayName = FText::FromString(Spec->GetStringField(TEXT("title")));
		Definition->EncyclopediaDescription = FText::GetEmpty();
		Definition->EncyclopediaIcon.Reset();
		Definition->PatternSet = Patterns;
		Definition->CombatStateTree.SetStateTree(DefaultCombat);
		Definition->GrantedAbilities.Reset();
		Definition->AttackPatterns.Reset();
		Definition->AttackAbilityTag = FGameplayTag();
		Definition->StatDefinition = nullptr;
		Definition->InitialAttributes = Baseline->InitialAttributes;
		if (Baseline->StatDefinition)
		{
			const auto Stats = FASMonsterStatResolver::Resolve(*Baseline->StatDefinition, FASMonsterStatResolveContext());
			const auto Resolve = [&Stats](const FName TagName, const float Fallback)
			{
				const float* Value = Stats.Values.Find(FGameplayTag::RequestGameplayTag(TagName));
				return Value ? *Value : Fallback;
			};
			Definition->InitialAttributes.MaxHealth = Resolve(TEXT("Stat.Monster.MaxHealth"), Definition->InitialAttributes.MaxHealth);
			Definition->InitialAttributes.MoveSpeed = Resolve(TEXT("Stat.Monster.MoveSpeed"), Definition->InitialAttributes.MoveSpeed);
			Definition->InitialAttributes.AttackPower = Resolve(TEXT("Stat.Monster.AttackPower"), Definition->InitialAttributes.AttackPower);
		}
		const float ReferenceSpeed = Definition->InitialAttributes.MoveSpeed * (Baseline->PatternSet ? Baseline->PatternSet->Behavior.MoveSpeedMultiplier : 1.0f);
		Definition->InitialAttributes.MaxHealth *= Spec->GetNumberField(TEXT("health"));
		Definition->InitialAttributes.MoveSpeed = ReferenceSpeed;
		Definition->AttackRange = Patterns->PatternEntries[0].MaxRange;
		auto* Death = Load<UAnimMontage>(Path(TEXT("Shared/AM_ZombieElite_Death")));
		Definition->DeathDespawnDelay = Death ? Death->GetPlayLength() : Definition->DeathDespawnDelay;
		if (!Save(Definition))
		{
			return false;
		}

		const float MoveSpeed = ReferenceSpeed * Patterns->Behavior.MoveSpeedMultiplier;
		UAnimBlueprint* Anim = AuthorAnimation(Folder, Name, Mesh, Spec);
		UBlueprint* BP = Blueprint(Folder / (TEXT("BP_") + Zombie), CharacterType);
		if (!Anim || !BP)
		{
			return false;
		}
		auto* Defaults = BP->GeneratedClass->GetDefaultObject<AASZombieEliteCharacter>();
		if (!SetObject(Defaults->GetClass(), Defaults, TEXT("MonsterDefinition"), Definition)
			|| !SetObject(Defaults->GetClass(), Defaults, TEXT("DeathMontage"), Death)
			|| !SetObject(Defaults->GetClass(), Defaults, TEXT("HitMontage"), Load<UAnimMontage>(Path(TEXT("Shared/AM_ZombieElite_Hit")))))
		{
			return false;
		}
		const float Scale = Spec->GetNumberField(TEXT("scale"));
		const auto* NativeDefaults = CharacterType->GetDefaultObject<AASZombieEliteCharacter>();
		const UCapsuleComponent* DefaultCapsule = NativeDefaults->GetCapsuleComponent();
		UCapsuleComponent* Capsule = Defaults->GetCapsuleComponent();
		Capsule->SetCapsuleSize(DefaultCapsule->GetUnscaledCapsuleRadius() * Scale, DefaultCapsule->GetUnscaledCapsuleHalfHeight() * Scale);
		USkeletalMeshComponent* MeshComponent = Defaults->GetMesh();
		MeshComponent->SetSkeletalMeshAsset(Mesh);
		MeshComponent->SetAnimInstanceClass(Anim->GeneratedClass);
		MeshComponent->SetRelativeScale3D(FVector(Scale));
		MeshComponent->SetRelativeLocation(FVector(0.0, 0.0, -Capsule->GetUnscaledCapsuleHalfHeight()));
		MeshComponent->SetRelativeRotation(FRotator(0.0, Spec->GetNumberField(TEXT("meshYaw")), 0.0));
		MeshComponent->VisibilityBasedAnimTickOption = EVisibilityBasedAnimTickOption::AlwaysTickPoseAndRefreshBones;
		Defaults->AIControllerClass = BaselineController();
		if (Name == TEXT("Riot") && !AuthorShield(Defaults, Folder, Spec))
		{
			return false;
		}
		FBlueprintEditorUtils::MarkBlueprintAsModified(BP);
		UE_LOG(LogTemp, Display, TEXT("ZombieEliteAuthored %s Health=%.2f MoveSpeed=%.2f AttackPower=%.2f Capsule=(%.2f, %.2f) Physics=%s"),
			*Name, Definition->InitialAttributes.MaxHealth, MoveSpeed, Definition->InitialAttributes.AttackPower,
			Capsule->GetUnscaledCapsuleRadius(), Capsule->GetUnscaledCapsuleHalfHeight(), *Physics->GetPathName());
		return Save(BP);
	}

	TSubclassOf<AController> BaselineController() const
	{
		const UClass* BaselineClass = LoadClass<AASMonsterCharacter>(nullptr, *Manifest->GetStringField(TEXT("baselineActor")));
		return BaselineClass
			? BaselineClass->GetDefaultObject<AASMonsterCharacter>()->AIControllerClass : TSubclassOf<AController>();
	}

	bool AuthorShield(AASZombieEliteCharacter* Defaults, const FString& Folder, const FJson& Spec) const
	{
		const auto* Guard = FindFProperty<FStructProperty>(Defaults->GetClass(), TEXT("GuardConfig"));
		if (!Guard)
		{
			return false;
		}
		void* Value = Guard->ContainerPtrToValuePtr<void>(Defaults);
		const auto* Socket = FindFProperty<FNameProperty>(Guard->Struct, TEXT("ShieldSocketName"));
		const FName SocketName(*Spec->GetStringField(TEXT("shieldSocket")));
		if (!Socket || Defaults->GetMesh()->GetSkeletalMeshAsset()->GetRefSkeleton().FindBoneIndex(SocketName) == INDEX_NONE)
		{
			return false;
		}
		Socket->SetPropertyValue_InContainer(Value, SocketName);
		return SetObject(Guard->Struct, Value, TEXT("ShieldAsset"), Load<UObject>(Folder / TEXT("SM_ZombieRiot_Shield")))
			&& SetObject(Guard->Struct, Value, TEXT("GuardBreakMontage"), Load<UAnimMontage>(Folder / TEXT("AM_ZombieRiot_GuardBreak")))
			&& SetObject(Guard->Struct, Value, TEXT("BlockImpactVFX"), Load<UObject>(Manifest->GetStringField(TEXT("blockEffect"))))
			&& SetTransform(Guard->Struct, Value, TEXT("ShieldRelativeTransform"), TransformField(Spec, TEXT("shield")));
	}

	const FJson Manifest;
	const FString Root;
	const FName Slot;
	UASMonsterDefinition* Baseline = nullptr;
	USkeleton* TargetSkeleton = nullptr;
	UClass* DamageEffect = nullptr;
	UClass* Indicator = nullptr;
};
}

int32 UASZombieEliteAuthoringCommandlet::Main(const FString& Params)
{
	FString ManifestPath;
	FString Contents;
	FJson Manifest;
	if (!FParse::Value(*Params, TEXT("ZombieEliteManifest="), ManifestPath)
		|| !FFileHelper::LoadFileToString(Contents, *ManifestPath)
		|| !FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Contents), Manifest) || !Manifest)
	{
		UE_LOG(LogTemp, Error, TEXT("Pass -ZombieEliteManifest=<manifest.json>"));
		return 1;
	}
	FZombieEliteAuthor Author(Manifest);
	if (FParse::Param(*Params, TEXT("ZombieEliteApplyPackSelection")))
	{
		return Author.ApplyPackSelection() ? 0 : 1;
	}
	if (FParse::Param(*Params, TEXT("ZombieEliteGrabContactOnly")))
	{
		return Author.ApplyBruteGrabContact() ? 0 : 1;
	}
	const bool bSuccess = FParse::Param(*Params, TEXT("ZombieEliteGrabFixOnly")) ? Author.ApplyBruteGrabFix(true) : Author.Run();
	return bSuccess ? 0 : 1;
}
