#include "ASHumanoidGiantAuthoring.h"

#include "Animation/AnimBlueprint.h"
#include "Animation/AnimMontage.h"
#include "Animation/AnimSequence.h"
#include "Animation/BlendSpace1D.h"
#include "AnimGraphNode_BlendListByBool.h"
#include "AnimGraphNode_BlendSpacePlayer.h"
#include "AnimGraphNode_Root.h"
#include "AnimGraphNode_Slot.h"
#include "Characters/Enemy/ASMonsterCharacter.h"
#include "Characters/Enemy/Animation/ASHumanoidBossAnimInstance.h"
#include "Characters/Enemy/Components/ASHumanoidBossPhaseComponent.h"
#include "Characters/Enemy/Data/ASHumanoidBossPatternSet.h"
#include "Characters/Enemy/Data/ASMonsterDefinition.h"
#include "GAS/Characters/Enemies/Abilities/ASHumanoidBossComboAbility.h"
#include "Components/SkeletalMeshComponent.h"
#include "EdGraph/EdGraphSchema.h"
#include "Engine/Blueprint.h"
#include "Engine/SkeletalMesh.h"
#include "Engine/SCS_Node.h"
#include "Engine/SimpleConstructionScript.h"
#include "Factories/AnimBlueprintFactory.h"
#include "GAS/Characters/Enemies/Abilities/ASHumanoidBossMeleeAbility.h"
#include "GameplayEffect.h"
#include "GAS/Characters/Enemies/Abilities/ASHumanoidBossChargeAbility.h"
#include "K2Node_VariableGet.h"
#include "Kismet2/BlueprintEditorUtils.h"
#include "Kismet2/KismetEditorUtilities.h"
#include "Misc/PackageName.h"
#include "Skills/ASSkillEventNotify.h"
#include "UObject/SavePackage.h"
#include "AssetRegistry/AssetRegistryModule.h"
#include "Curves/CurveVector.h"
#include "Components/CapsuleComponent.h"
#include "Animation/AnimData/IAnimationDataModel.h"
#include "Animation/AnimData/IAnimationDataController.h"
#include "GAS/Characters/Enemies/Abilities/ASHumanoidBossLeapAbility.h"

int32 ConfigureHumanoidSpiderCharge(const FString& Base, UASHumanoidBossPatternSet* Patterns)
{
	auto* Spider = LoadObject<UASMonsterDefinition>(nullptr, TEXT("/Game/ApocalypseSurvival/Data/Enemy/Definitions/DA_BossSpider"));
	FASMonsterPatternEntry Source;
	if (!Spider || !Spider->PatternSet || !Spider->PatternSet->ResolvePatternConfig(FGameplayTag::RequestGameplayTag(TEXT("Ability.Monster.Attack.Spider.Charge")), Source)) return 1;
	const auto* Native = Source.RuntimeConfig.GetPtr<FASBossSpiderChargeConfig>();
	if (!Native) return 1;
	TArray<FASMonsterPatternEntry> Updated = Patterns->PatternEntries;
	for (auto& Entry : Updated)
	{
		const bool bTwo = Entry.PatternId == ASHumanoidBossTags::GetSpecialPatternTag(TEXT("Charge2H"));
		if (!bTwo && Entry.PatternId != ASHumanoidBossTags::GetSpecialPatternTag(TEXT("Charge1H"))) continue;
		if (Entry.RuntimeConfig.GetPtr<FASHumanoidBossChargeConfig>()) continue;
		const auto* Old = Entry.RuntimeConfig.GetPtr<FASHumanoidBossComboConfig>();
		if (!Old || Old->Steps.Num() != 2) return 1;
		FASHumanoidBossChargeConfig Config;
		static_cast<FASBossSpiderChargeConfig&>(Config) = *Native;
		Config.RequiredPhase = bTwo ? 2 : 1;
		Config.DamageEffectClass = Old->DamageEffectClass;
		Config.BaseDamage = Old->Steps[0].Damage;
		Config.IndicatorWidth = 0;
		Config.OverlapGuardComponentName = NAME_None;
		Config.UppercutMontage = Old->Steps[1].Montage;
		Config.UppercutPlayRate = Config.UppercutMontage->GetPlayLength() / Old->Steps[1].Duration;
		Config.UppercutHitFraction = Old->Steps[1].Windup / Old->Steps[1].Duration;
		Config.UppercutRadius = Old->Steps[1].Radius;
		Config.UppercutAngle = Old->Steps[1].Angle;
		Config.UppercutDamage = Old->Steps[1].Damage;
		Config.UppercutLaunchSpeed = Old->Steps[1].LaunchHeight;
		const FString Grip = bTwo ? TEXT("2H") : TEXT("1H");
		auto SliceMontage = [&](bool bWindup) -> UAnimMontage*
		{
			const FString SlicePath = Base + TEXT("Specials/AM_SpiderCharge_") + Grip + (bWindup ? TEXT("_Windup") : TEXT("_Action"));
			if (auto* Existing = LoadObject<UAnimMontage>(nullptr, *SlicePath, nullptr, LOAD_NoWarn)) return Existing;
			auto* Original = Old->Steps[0].Montage.Get();
			if (!Original || Original->SlotAnimTracks.Num() != 1 || Original->SlotAnimTracks[0].AnimTrack.AnimSegments.Num() != 1) return nullptr;
			auto* Result = NewObject<UAnimMontage>(CreatePackage(*SlicePath), *FPackageName::GetShortName(SlicePath), RF_Public | RF_Standalone);
			Result->SetSkeleton(Original->GetSkeleton());
			Result->SlotAnimTracks = Original->SlotAnimTracks;
			auto& Segment = Result->SlotAnimTracks[0].AnimTrack.AnimSegments[0];
			const float Split = Segment.AnimStartTime + (Segment.AnimEndTime - Segment.AnimStartTime) * 0.45f;
			if (bWindup) Segment.AnimEndTime = Split; else Segment.AnimStartTime = Split;
			Segment.StartPos = 0;
			Result->SetCompositeLength(Segment.AnimEndTime - Segment.AnimStartTime);
			Result->AddAnimCompositeSection(TEXT("Default"), 0);
			Result->PostEditChange();
			FSavePackageArgs Args; Args.TopLevelFlags = RF_Public | RF_Standalone;
			return UPackage::SavePackage(Result->GetOutermost(), Result, *FPackageName::LongPackageNameToFilename(SlicePath, FPackageName::GetAssetPackageExtension()), Args) ? Result : nullptr;
		};
		Config.WindupMontage = SliceMontage(true);
		Config.ActionMontage = SliceMontage(false);
		if (!Config.IsValid()) return 1;
		const FString Path = Base + TEXT("Specials/GA_SpiderCharge_") + Grip;
		auto* Ability = LoadObject<UBlueprint>(nullptr, *Path, nullptr, LOAD_NoWarn);
		if (!Ability)
			Ability = FKismetEditorUtilities::CreateBlueprint(UASHumanoidBossChargeAbility::StaticClass(), CreatePackage(*Path),
				*FPackageName::GetShortName(Path), BPTYPE_Normal, UBlueprint::StaticClass(), UBlueprintGeneratedClass::StaticClass());
		FKismetEditorUtilities::CompileBlueprint(Ability);
		FSavePackageArgs Args; Args.TopLevelFlags = RF_Public | RF_Standalone;
		if (Ability->Status == BS_Error || !UPackage::SavePackage(Ability->GetOutermost(), Ability,
			*FPackageName::LongPackageNameToFilename(Path, FPackageName::GetAssetPackageExtension()), Args)) return 1;
		Entry.AbilityClass = Ability->GeneratedClass;
		Entry.RuntimeConfig.InitializeAs<FASHumanoidBossChargeConfig>(Config);
	}
	Patterns->PatternEntries = MoveTemp(Updated);
	FSavePackageArgs Args; Args.TopLevelFlags = RF_Public | RF_Standalone;
	return UPackage::SavePackage(Patterns->GetOutermost(), Patterns,
		*FPackageName::LongPackageNameToFilename(Patterns->GetOutermost()->GetName(), FPackageName::GetAssetPackageExtension()), Args) ? 0 : 1;
}

namespace
{
bool SavePhaseAsset(UObject* Asset)
{
	FSavePackageArgs Args;
	Args.TopLevelFlags = RF_Public | RF_Standalone;
	return Asset && UPackage::SavePackage(Asset->GetOutermost(), Asset,
		*FPackageName::LongPackageNameToFilename(Asset->GetOutermost()->GetName(), FPackageName::GetAssetPackageExtension()), Args);
}

UAnimSequence* Sequence(const FString& Base, const FString& Name)
{
	return LoadObject<UAnimSequence>(nullptr, *(Base + TEXT("Asset170/Animations/Giant170_") + Name));
}

UCurveVector* JumpCurve(const FString& Base)
{
	const FString Path = Base + TEXT("Specials/C_GiantJumpArc");
	if (auto* Existing = LoadObject<UCurveVector>(nullptr, *Path, nullptr, LOAD_NoWarn)) return Existing;
	auto* Curve = NewObject<UCurveVector>(CreatePackage(*Path), TEXT("C_GiantJumpArc"), RF_Public | RF_Standalone);
	Curve->FloatCurves[2].AddKey(0, 0); Curve->FloatCurves[2].AddKey(0.4f, 500); Curve->FloatCurves[2].AddKey(1, 0);
	return SavePhaseAsset(Curve) ? Curve : nullptr;
}

UAnimMontage* Montage(const FString& Path, const TArray<UAnimSequence*>& Sequences, bool bHit)
{
	if (LoadObject<UObject>(nullptr, *Path, nullptr, LOAD_NoWarn)) return nullptr;
	if (Sequences.IsEmpty() || Sequences.Contains(nullptr)) return nullptr;
	auto* Result = NewObject<UAnimMontage>(CreatePackage(*Path), *FPackageName::GetShortName(Path), RF_Public | RF_Standalone);
	Result->SetSkeleton(Sequences[0]->GetSkeleton());
	Result->SlotAnimTracks.Reset();
	FSlotAnimationTrack& Track = Result->SlotAnimTracks.AddDefaulted_GetRef();
	Track.SlotName = TEXT("DefaultSlot");
	float Offset = 0;
	for (int32 Index = 0; Index < Sequences.Num(); ++Index)
	{
		// Stationary attacks must not travel away from their locked damage telegraph.
		const FString ClipPath = Path + FString::Printf(TEXT("_Clip%d"), Index);
		if (LoadObject<UObject>(nullptr, *ClipPath, nullptr, LOAD_NoWarn)) return nullptr;
		auto* Seq = CastChecked<UAnimSequence>(StaticDuplicateObject(Sequences[Index], CreatePackage(*ClipPath), *FPackageName::GetShortName(ClipPath)));
		Seq->SetFlags(RF_Public | RF_Standalone);
		Seq->bEnableRootMotion = false;
		Seq->bForceRootLock = true;
		Seq->Notifies.Reset();
		Seq->PostEditChange();
		if (!SavePhaseAsset(Seq)) return nullptr;
		FAnimSegment& Segment = Track.AnimTrack.AnimSegments.AddDefaulted_GetRef();
		Segment.SetAnimReference(Seq);
		Segment.StartPos = Offset;
		Segment.AnimStartTime = 0;
		Segment.AnimEndTime = Seq->GetPlayLength();
		Segment.AnimPlayRate = 1;
		Segment.LoopingCount = 1;
		Offset += Seq->GetPlayLength();
	}
	Result->SetCompositeLength(Offset);
	Result->AddAnimCompositeSection(TEXT("Default"), 0);
	if (bHit)
	{
		// Provisional hit timing; adjust this notify after visual review.
		auto& Event = Result->Notifies.AddDefaulted_GetRef();
		Event.Notify = NewObject<UASSkillEventNotify>(Result);
		Event.NotifyName = TEXT("HumanoidHit");
		Event.Link(Result, Offset * 0.45f);
	}
	Result->PostEditChange();
	return SavePhaseAsset(Result) ? Result : nullptr;
}

template<class T> T* Node(UEdGraph* Graph)
{
	auto* Result = NewObject<T>(Graph);
	Graph->AddNode(Result, false, false);
	Result->CreateNewGuid();
	Result->PostPlacedNewNode();
	Result->AllocateDefaultPins();
	return Result;
}

UBlendSpace1D* Locomotion(const FString& Base, bool bTwoHanded)
{
	const FString Path = Base + (bTwoHanded ? TEXT("BS_Giant_2H_B") : TEXT("BS_Giant_1H_B"));
	if (LoadObject<UObject>(nullptr, *Path, nullptr, LOAD_NoWarn)) return nullptr;
	const FString Grip = bTwoHanded ? TEXT("2H-B") : TEXT("1H-B");
	UAnimSequence* Idle = Sequence(Base, Grip + TEXT("_Idle_Seq"));
	UAnimSequence* Walk = Sequence(Base, Grip + TEXT("_Walk_F_Seq"));
	UAnimSequence* Run = Sequence(Base, Grip + TEXT("_Run_Seq"));
	if (!Idle || !Walk || !Run) return nullptr;
	auto* Blend = NewObject<UBlendSpace1D>(CreatePackage(*Path), *FPackageName::GetShortName(Path), RF_Public | RF_Standalone);
	Blend->SetSkeleton(Idle->GetSkeleton());
	auto& Axis = const_cast<FBlendParameter&>(Blend->GetBlendParameter(0));
	Axis.DisplayName = TEXT("Speed"); Axis.Min = 0; Axis.Max = 180;
	Blend->AddSample(Idle, FVector::ZeroVector);
	Blend->AddSample(Walk, FVector(180.0f / 2.2f, 0, 0));
	Blend->AddSample(Run, FVector(300.0f / 2.2f, 0, 0));
	Blend->ValidateSampleData();
	Blend->ResampleData();
	Blend->PostEditChange();
	return SavePhaseAsset(Blend) ? Blend : nullptr;
}

UAnimBlueprint* Animation(const FString& Base, USkeletalMesh* Mesh, UBlendSpace1D* One, UBlendSpace1D* Two)
{
	const FString Path = Base + TEXT("ABP_HumanoidGiant_Phases");
	if (LoadObject<UObject>(nullptr, *Path, nullptr, LOAD_NoWarn)) return nullptr;
	auto* Factory = NewObject<UAnimBlueprintFactory>();
	Factory->ParentClass = UASHumanoidBossAnimInstance::StaticClass();
	Factory->TargetSkeleton = Mesh->GetSkeleton(); Factory->PreviewSkeletalMesh = Mesh;
	auto* BP = Cast<UAnimBlueprint>(Factory->FactoryCreateNew(UAnimBlueprint::StaticClass(), CreatePackage(*Path),
		*FPackageName::GetShortName(Path), RF_Public | RF_Standalone, nullptr, GWarn));
	if (!BP) return nullptr;
	UEdGraph* Graph = nullptr;
	for (UEdGraph* Candidate : BP->FunctionGraphs) if (Candidate->GetFName() == TEXT("AnimGraph")) Graph = Candidate;
	if (!Graph) return nullptr;
	UAnimGraphNode_Root* Root = nullptr;
	for (UEdGraphNode* Candidate : Graph->Nodes) if (auto* Found = Cast<UAnimGraphNode_Root>(Candidate)) Root = Found;
	if (!Root) return nullptr;
	auto* Blend = Node<UAnimGraphNode_BlendListByBool>(Graph);
	const UEdGraphSchema* Schema = Graph->GetSchema();
	auto Connect = [Schema](UEdGraphPin* A, UEdGraphPin* B) { return A && B && Schema->TryCreateConnection(A, B); };
	auto* Phase = Node<UK2Node_VariableGet>(Graph);
	Phase->VariableReference.SetSelfMember(TEXT("bTwoHanded")); Phase->ReconstructNode();
	if (!Connect(Phase->FindPin(TEXT("bTwoHanded")), Blend->FindPin(TEXT("bActiveValue")))) return nullptr;
	for (int32 Index = 0; Index < 2; ++Index)
	{
		auto* Player = Node<UAnimGraphNode_BlendSpacePlayer>(Graph);
		Player->SetAnimationAsset(Index == 0 ? Two : One); Player->ReconstructNode();
		auto* Speed = Node<UK2Node_VariableGet>(Graph);
		Speed->VariableReference.SetSelfMember(TEXT("GroundSpeed")); Speed->ReconstructNode();
		Player->NodePosX = -700; Player->NodePosY = Index * 260;
		Speed->NodePosX = -950; Speed->NodePosY = Index * 260;
		if (!Connect(Speed->FindPin(TEXT("GroundSpeed")), Player->FindPin(TEXT("X")))
			|| !Connect(Player->FindPin(TEXT("Pose")), Blend->FindPin(*FString::Printf(TEXT("BlendPose_%d"), Index)))) return nullptr;
	}
	auto* Slot = Node<UAnimGraphNode_Slot>(Graph); Slot->Node.SlotName = TEXT("DefaultSlot");
	Blend->NodePosX = -420; Slot->NodePosX = -180;
	if (!Connect(Blend->FindPin(TEXT("Pose")), Slot->FindPin(TEXT("Source")))
		|| !Connect(Slot->FindPin(TEXT("Pose")), Root->FindPin(TEXT("Result")))) return nullptr;
	FBlueprintEditorUtils::MarkBlueprintAsStructurallyModified(BP);
	FKismetEditorUtilities::CompileBlueprint(BP);
	return BP->Status != BS_Error && SavePhaseAsset(BP) ? BP : nullptr;
}
}

int32 AuthorHumanoidPhases(const FString& Base, UBlueprint* Boss, UASMonsterDefinition* Definition, UASHumanoidBossPatternSet* Patterns)
{
	// The explicit authoring command refuses collisions rather than replacing designer edits.
	if (Boss->SimpleConstructionScript->FindSCSNode(TEXT("HumanoidPhases"))) return 1;
	UBlendSpace1D* One = Locomotion(Base, false);
	UBlendSpace1D* Two = Locomotion(Base, true);
	if (!One || !Two) return 1;
	UAnimBlueprint* Anim = Animation(Base, Boss->GeneratedClass->GetDefaultObject<AASMonsterCharacter>()->GetMesh()->GetSkeletalMeshAsset(), One, Two);
	if (!Anim) return 1;
	UAnimMontage* Transition = Montage(Base + TEXT("AM_Giant_PhaseTransition"),
		{Sequence(Base, TEXT("1H_Hurt_Light_F_Seq")), Sequence(Base, TEXT("Idle_1H-B_to_2H-B_Seq"))}, false);
	if (!Transition) return 1;
	const FGameplayTag Tags[] = {ASHumanoidBossTags::GetPhaseMeleeTag(false, 1), ASHumanoidBossTags::GetPhaseMeleeTag(false, 2), ASHumanoidBossTags::GetPhaseMeleeTag(false, 3), ASHumanoidBossTags::GetPhaseSweepTag(false), ASHumanoidBossTags::GetPhaseMeleeTag(true, 1), ASHumanoidBossTags::GetPhaseMeleeTag(true, 2), ASHumanoidBossTags::GetPhaseSweepTag(true)};
	const int32 Numbers[] = {1, 2, 3, 14, 1, 2, 3};
	TArray<FASMonsterPatternEntry> Entries;
	for (int32 Index = 0; Index < 7; ++Index)
	{
		const bool bTwo = Index >= 4;
		const bool bSweep = Index == 3 || Index == 6;
		const FString Name = FString::Printf(TEXT("%s_Attack_%02d_Seq"), bTwo ? TEXT("2H") : TEXT("1H"), Numbers[Index]);
		UAnimMontage* Attack = Montage(Base + TEXT("AM_Giant_") + Name.LeftChop(4), {Sequence(Base, Name)}, true);
		if (!Attack) return 1;
		const FString Path = Base + TEXT("GA_Giant_") + Name.LeftChop(4);
		if (LoadObject<UObject>(nullptr, *Path, nullptr, LOAD_NoWarn)) return 1;
		auto* GA = FKismetEditorUtilities::CreateBlueprint(UASHumanoidBossMeleeAbility::StaticClass(), CreatePackage(*Path),
			*FPackageName::GetShortName(Path), BPTYPE_Normal, UBlueprint::StaticClass(), UBlueprintGeneratedClass::StaticClass());
		FKismetEditorUtilities::CompileBlueprint(GA);
		if (GA->Status == BS_Error) return 1;
		auto* MontageProperty = FindFProperty<FObjectProperty>(UASHumanoidBossMeleeAbility::StaticClass(), TEXT("AnimMontage"));
		MontageProperty->SetObjectPropertyValue_InContainer(GA->GeneratedClass->GetDefaultObject(), Attack);
		FBlueprintEditorUtils::MarkBlueprintAsModified(GA);
		if (!SavePhaseAsset(GA)) return 1;
		auto& Entry = Entries.AddDefaulted_GetRef();
		Entry.PatternId = Tags[Index]; Entry.AbilityClass = GA->GeneratedClass;
		Entry.MaxRange = 300; Entry.Cooldown = bSweep ? 6 : 3; Entry.SelectionWeight = bSweep ? 0.5f : 1;
		Entry.RuntimeConfig.InitializeAs<FASHumanoidBossMeleeConfig>();
		auto& Config = Entry.RuntimeConfig.GetMutable<FASHumanoidBossMeleeConfig>();
		Config.RequiredPhase = bTwo ? 2 : 1;
		Config.DamageEffectClass = LoadClass<UGameplayEffect>(nullptr, TEXT("/Game/ApocalypseSurvival/Skills/Effect/GE_Damage.GE_Damage_C"));
		Config.bUseMontageHitTiming = true; Config.MontagePlayRate = 0.8f;
		Config.HitRadius = 450; Config.HitAngleDegrees = bSweep ? 180 : 100;
		Config.BaseDamage = bSweep ? 30 : 20;
		Config.PlayerKnockbackSpeed = bSweep ? 450 : 0;
		Config.RecoveryTime = Attack->GetPlayLength() * 0.55f / Config.MontagePlayRate;
		if (!Config.IsValid()) return 1;
	}
	// Keep unrelated entries; the legacy giant preset owned these two IDs.
	Patterns->PatternEntries.RemoveAll([&](const FASMonsterPatternEntry& Entry) { return MakeArrayView(Tags).Contains(Entry.PatternId); });
	Patterns->PatternEntries.Append(Entries);
	if (!SavePhaseAsset(Patterns)) return 1;
	auto* PhaseNode = Boss->SimpleConstructionScript->CreateNode(UASHumanoidBossPhaseComponent::StaticClass(), TEXT("HumanoidPhases"));
	Boss->SimpleConstructionScript->AddNode(PhaseNode);
	CastChecked<UASHumanoidBossPhaseComponent>(PhaseNode->ComponentTemplate)->TransitionMontage = Transition;
	Boss->GeneratedClass->GetDefaultObject<AASMonsterCharacter>()->GetMesh()->SetAnimInstanceClass(Anim->GeneratedClass);
	FBlueprintEditorUtils::MarkBlueprintAsStructurallyModified(Boss);
	FKismetEditorUtilities::CompileBlueprint(Boss);
	if (Boss->Status == BS_Error || !SavePhaseAsset(Boss)) return 1;
	UE_LOG(LogTemp, Display, TEXT("HUMANOID_PHASES_READY: B locomotion, 70/50 progression, 7 phase-gated attacks; hit timing provisional"));
	return 0;
}

int32 AuthorHumanoidSpecials(const FString& Base, UBlueprint* Boss, UASHumanoidBossPatternSet* Patterns)
{
	const FString Folder = Base + TEXT("Specials/");
	if (Patterns->PatternEntries.ContainsByPredicate([](const FASMonsterPatternEntry& Entry) { return Entry.PatternId == ASHumanoidBossTags::GetSpecialPatternTag(TEXT("Guard2H")); })) return 1;
	auto LoadMontage = [&](const FString& Name) -> UAnimMontage*
	{
		const FString Path = Folder + TEXT("AM_") + Name;
		if (auto* Existing = LoadObject<UAnimMontage>(nullptr, *Path, nullptr, LOAD_NoWarn)) return Existing;
		return Montage(Path, {Sequence(Base, Name)}, false);
	};
	auto Attack = [&](const FString& Name, float Radius = 450, float Angle = 100, float Travel = 0) -> FASHumanoidBossComboStep
	{
		FASHumanoidBossComboStep Step;
		Step.Montage = LoadMontage(Name);
		if (Step.Montage) { Step.Duration = Step.Montage->GetPlayLength() / 0.8f; Step.Windup = Step.Duration * 0.45f; }
		Step.Radius = Radius; Step.Angle = Angle; Step.TravelDistance = Travel;
		return Step;
	};
	const auto DamageClass = LoadClass<UGameplayEffect>(nullptr, TEXT("/Game/ApocalypseSurvival/Skills/Effect/GE_Damage.GE_Damage_C"));
	TArray<FASMonsterPatternEntry> Entries;
	auto Add = [&](FName Name, FASHumanoidBossComboConfig Config, float Cooldown, float MinRange, float MaxRange, float Weight = 1.0f) -> bool
	{
		Config.DamageEffectClass = DamageClass;
		if (!Config.IsValid()) { UE_LOG(LogTemp, Error, TEXT("Invalid giant special %s"), *Name.ToString()); return false; }
		const FString Path = Folder + TEXT("GA_") + Name.ToString();
		if (LoadObject<UObject>(nullptr, *Path, nullptr, LOAD_NoWarn)) return false;
		auto* GA = FKismetEditorUtilities::CreateBlueprint(UASHumanoidBossComboAbility::StaticClass(), CreatePackage(*Path),
			*FPackageName::GetShortName(Path), BPTYPE_Normal, UBlueprint::StaticClass(), UBlueprintGeneratedClass::StaticClass());
		FKismetEditorUtilities::CompileBlueprint(GA);
		if (GA->Status == BS_Error || !SavePhaseAsset(GA)) return false;
		auto& Entry = Entries.AddDefaulted_GetRef();
		Entry.PatternId = ASHumanoidBossTags::GetSpecialPatternTag(Name); Entry.AbilityClass = GA->GeneratedClass;
		Entry.MinRange = MinRange; Entry.MaxRange = MaxRange; Entry.Cooldown = Cooldown; Entry.SelectionWeight = Weight;
		if (Config.Mode == EASHumanoidBossComboMode::Dodge) { Entry.FacingPolicy = EASMonsterPatternFacingPolicy::None; Entry.bCanStartDuringInterPatternDelay = true; }
		Entry.RuntimeConfig.InitializeAs<FASHumanoidBossComboConfig>(Config);
		return true;
	};
	for (const bool bTwo : {false, true})
	{
		FASHumanoidBossComboConfig Config; Config.RequiredPhase = bTwo ? 2 : 1;
		const FString Grip = bTwo ? TEXT("2H") : TEXT("1H");
		auto Shoulder = Attack(Grip + TEXT("_Attack_13_Seq"), 160, 360, 800); Shoulder.bMovingDamage = true; Shoulder.Damage = 15;
		auto Upper = Attack(Grip + TEXT("_Attack_06_Seq"), 450, 90); Upper.LaunchHeight = 600; Upper.Damage = 30;
		Upper.bRequirePreviousHit = true;
		Config.Steps = {Shoulder, Upper};
		if (!Add(bTwo ? TEXT("Charge2H") : TEXT("Charge1H"), Config, 8, 250, 1100)) return 1;
	}
	{
		FASHumanoidBossComboConfig Config;
		Config.Steps = {Attack(TEXT("1H_Attack_01_Seq"), 450, 110, 180), Attack(TEXT("1H_Attack_03_Seq"), 450, 110, 180)};
		if (!Add(TEXT("Approach1H"), Config, 6, 100, 650)) return 1;
		Config.Steps = {Attack(TEXT("1H_Attack_08_Seq"), 600, 100)};
		Config.Steps[0].EnragedMontage = LoadMontage(TEXT("1H_Attack_09_Seq")); Config.Steps[0].Damage = 40;
		if (!Add(TEXT("Slam1H"), Config, 6, 0, 500)) return 1;
		Config.bEnragedOnly = true;
		Config.Steps = {Attack(TEXT("1H_Attack_04_Seq"), 500, 360, 700)}; Config.Steps[0].bMovingDamage = true; Config.Steps[0].Damage = 35;
		if (!Add(TEXT("Spin1H"), Config, 11, 200, 1000)) return 1;
	}
	{
		FASHumanoidBossComboConfig Config; Config.RequiredPhase = 2;
		Config.Steps = {Attack(TEXT("2H_Attack_12_Seq"), 250, 70), Attack(TEXT("2H_Attack_05_Seq"), 600, 35)};
		Config.Steps[0].BoxLength = 250; Config.Steps[0].BoxWidth = 150;
		Config.Steps[0].HitKnockbackDistance = 250; Config.Steps[0].HitGroggyDuration = 1.0f; Config.Steps[0].bChainWithoutIdle = true; Config.Steps[0].ChainDelayAfterHit = 0.4f;
		Config.Steps[1].BoxLength = 600; Config.Steps[1].BoxWidth = 150;
		Config.Steps[0].Damage = 15; Config.Steps[1].Damage = 35; Config.Steps[1].bRequirePreviousHit = true; Config.Steps[1].bReleaseGroggyOnHit = true;
		if (!Add(TEXT("Kick2H"), Config, 7, 0, 250)) return 1;
		Config.Steps = {Attack(TEXT("2H_Attack_01_Seq"), 450, 110, 160), Attack(TEXT("2H_Attack_02_Seq"), 450, 110, 160), Attack(TEXT("2H_Attack_03_Seq"), 500, 110, 160)};
		if (!Add(TEXT("Combo2H"), Config, 10, 0, 650)) return 1;
		Config.Steps = {Attack(TEXT("2H_Attack_08_Seq"), 600, 100), Attack(TEXT("2H_Attack_09_Seq"), 600, 100)};
		for (auto& Step : Config.Steps) Step.Damage = 35;
		if (!Add(TEXT("Slam2H"), Config, 10, 0, 500)) return 1;
		Config.Mode = EASHumanoidBossComboMode::Guard;
		Config.JumpPathCurve = JumpCurve(Base);
		Config.GuardBegin = LoadMontage(TEXT("2H_Guard_Begin_Seq")); Config.GuardEnd = LoadMontage(TEXT("2H_Guard_End_Seq"));
		Config.GuardBreak = LoadMontage(TEXT("Guard_Break_Stun_Seq")); Config.StunLoop = LoadMontage(TEXT("Stun_Loop_Seq"));
		Config.StunEnd = LoadMontage(TEXT("Stun_End_2H-B_Seq")); Config.GuardHit = LoadMontage(TEXT("Guard_Hit_01_Seq"));
		Config.JumpBegin = LoadMontage(TEXT("2H_Attack_Plunge_01_Begin_Seq")); Config.JumpLoop = LoadMontage(TEXT("2H_Attack_Plunge_01_Loop_Seq"));
		Config.Steps = {Attack(TEXT("2H_Attack_Plunge_01_Landing_Seq"), 750, 360)}; Config.Steps[0].Damage = 60;
		if (!Add(TEXT("Guard2H"), Config, 20, 0, 2000, 0.7f)) return 1;
	}
	{
		FASHumanoidBossComboConfig Config; Config.Mode = EASHumanoidBossComboMode::Dodge; Config.bEnragedOnly = true;
		for (const FString Direction : {TEXT("L"), TEXT("R"), TEXT("BL"), TEXT("BR")}) Config.DodgeMontages.Add(LoadMontage(TEXT("1H-B_Dodge_01_") + Direction + TEXT("_Seq")));
		if (!Add(TEXT("Dodge1H"), Config, 6, 0, 2000, 0)) return 1;
	}
	// A directional guard blend preserves the selected forward/side/backward movement poses.
	const FString BlendPath = Base + TEXT("BS_Giant_Guard");
	if (LoadObject<UObject>(nullptr, *BlendPath, nullptr, LOAD_NoWarn)) return 1;
	auto* Guard = NewObject<UBlendSpace>(CreatePackage(*BlendPath), TEXT("BS_Giant_Guard"), RF_Public | RF_Standalone);
	UAnimSequence* Idle = Sequence(Base, TEXT("Guard_Idle_Seq")); if (!Idle) return 1;
	Guard->SetSkeleton(Idle->GetSkeleton());
	auto& Dir = const_cast<FBlendParameter&>(Guard->GetBlendParameter(0)); Dir.DisplayName = TEXT("Direction"); Dir.Min = -180; Dir.Max = 180; Dir.bWrapInput = true;
	auto& Speed = const_cast<FBlendParameter&>(Guard->GetBlendParameter(1)); Speed.DisplayName = TEXT("Speed"); Speed.Min = 0; Speed.Max = 150;
	for (float Angle : {-180.0f, 0.0f, 180.0f}) Guard->AddSample(Idle, FVector(Angle, 0, 0));
	const TCHAR* Directions[] = {TEXT("B"), TEXT("BL"), TEXT("L"), TEXT("F"), TEXT("R"), TEXT("BR"), TEXT("B")};
	const float Angles[] = {-180, -135, -90, 0, 90, 135, 180};
	for (bool bJog : {false, true})
		for (int32 Index = 0; Index < 7; ++Index)
		{
			UAnimSequence* Seq = Sequence(Base, FString(bJog ? TEXT("Guard_Jog_") : TEXT("Guard_Walk_")) + Directions[Index] + TEXT("_Seq"));
			if (!Seq) return 1;
			Guard->AddSample(Seq, FVector(Angles[Index], (bJog ? 225.0f : 135.0f) / 2.2f, 0));
		}
	Guard->ValidateSampleData(); Guard->ResampleData(); Guard->PostEditChange();
	if (!SavePhaseAsset(Guard)) return 1;
	UAnimBlueprint* BP = LoadObject<UAnimBlueprint>(nullptr, *(Base + TEXT("ABP_HumanoidGiant_Phases")));
	if (!BP) return 1;
	UEdGraph* Graph = nullptr; UAnimGraphNode_Slot* Slot = nullptr;
	for (UEdGraph* Candidate : BP->FunctionGraphs) if (Candidate->GetFName() == TEXT("AnimGraph")) Graph = Candidate;
	if (!Graph) return 1;
	for (UEdGraphNode* Candidate : Graph->Nodes) if (auto* Found = Cast<UAnimGraphNode_Slot>(Candidate)) Slot = Found;
	if (!Slot || Slot->FindPin(TEXT("Source"))->LinkedTo.Num() != 1) return 1;
	auto* Previous = Slot->FindPin(TEXT("Source"))->LinkedTo[0]; Slot->FindPin(TEXT("Source"))->BreakAllPinLinks();
	auto* Branch = Node<UAnimGraphNode_BlendListByBool>(Graph);
	auto* Player = Node<UAnimGraphNode_BlendSpacePlayer>(Graph); Player->SetAnimationAsset(Guard); Player->ReconstructNode();
	const auto* Schema = Graph->GetSchema();
	auto Connect = [Schema](UEdGraphPin* A, UEdGraphPin* B) { return A && B && Schema->TryCreateConnection(A, B); };
	for (const auto& Pair : TArray<TPair<FName, FName>>{{TEXT("bGuarding"), TEXT("bActiveValue")}, {TEXT("MoveDirection"), TEXT("X")}, {TEXT("GroundSpeed"), TEXT("Y")}})
	{
		auto* Value = Node<UK2Node_VariableGet>(Graph); Value->VariableReference.SetSelfMember(Pair.Key); Value->ReconstructNode();
		if (!Connect(Value->FindPin(Pair.Key), Pair.Key == TEXT("bGuarding") ? Branch->FindPin(Pair.Value) : Player->FindPin(Pair.Value))) return 1;
	}
	if (!Connect(Player->FindPin(TEXT("Pose")), Branch->FindPin(TEXT("BlendPose_0")))
		|| !Connect(Previous, Branch->FindPin(TEXT("BlendPose_1"))) || !Connect(Branch->FindPin(TEXT("Pose")), Slot->FindPin(TEXT("Source")))) return 1;
	FBlueprintEditorUtils::MarkBlueprintAsStructurallyModified(BP); FKismetEditorUtilities::CompileBlueprint(BP);
	if (BP->Status == BS_Error || !SavePhaseAsset(BP)) return 1;
	Patterns->PatternEntries.Append(Entries);
	if (!SavePhaseAsset(Patterns) || !SavePhaseAsset(Boss)) return 1;
	UE_LOG(LogTemp, Display, TEXT("HUMANOID_SPECIALS_READY: 10 patterns, directional guard locomotion, server hit/branch execution"));
	return 0;
}

int32 RepairHumanoidMontageSlots(const FString& Base)
{
	TArray<FAssetData> Assets;
	FModuleManager::LoadModuleChecked<FAssetRegistryModule>(TEXT("AssetRegistry")).Get().GetAssetsByPath(FName(*Base.LeftChop(1)), Assets, true);
	int32 Repaired = 0;
	for (const auto& Asset : Assets)
	{
		if (Asset.AssetClassPath.GetAssetName() != TEXT("AnimMontage")) continue;
		if (!Asset.AssetName.ToString().StartsWith(TEXT("AM_Giant_")) && !Asset.PackageName.ToString().StartsWith(Base + TEXT("Specials/"))) continue;
		auto* Value = Cast<UAnimMontage>(Asset.GetAsset());
		if (!Value || Value->SlotAnimTracks.Num() != 2) continue;
		if (Value->SlotAnimTracks[0].SlotName != Value->SlotAnimTracks[1].SlotName) continue;
		if (!Value->SlotAnimTracks[0].AnimTrack.AnimSegments.IsEmpty() || Value->SlotAnimTracks[1].AnimTrack.AnimSegments.IsEmpty()) continue;
		Value->SlotAnimTracks.RemoveAt(0);
		Value->PostEditChange();
		if (!SavePhaseAsset(Value)) return 1;
		++Repaired;
	}
	UE_LOG(LogTemp, Display, TEXT("HUMANOID_MONTAGE_SLOTS_REPAIRED %d"), Repaired);
	return 0;
}

int32 ConfigureHumanoidJumpCurve(const FString& Base, UASHumanoidBossPatternSet* Patterns)
{
	UCurveVector* Curve = JumpCurve(Base);
	if (!Curve) return 1;
	for (auto& Entry : Patterns->PatternEntries)
		if (auto* Config = Entry.RuntimeConfig.GetMutablePtr<FASHumanoidBossComboConfig>(); Config && Config->Mode == EASHumanoidBossComboMode::Guard)
			if (!Config->JumpPathCurve) Config->JumpPathCurve = Curve;
	return SavePhaseAsset(Patterns) ? 0 : 1;
}

int32 ConfigureHumanoidFacingAndCharge(const FString& Base, UBlueprint* Boss, UASHumanoidBossPatternSet* Patterns)
{
	UBlendSpace* Blends[2] = {};
	for (int32 Phase = 0; Phase < 2; ++Phase)
	{
		const FString Grip = Phase == 0 ? TEXT("1H-B") : TEXT("2H-B");
		const FString Name = Phase == 0 ? TEXT("BS_Giant_1H_B_Directional") : TEXT("BS_Giant_2H_B_Directional");
		const FString Path = Base + Name;
		auto* Blend = LoadObject<UBlendSpace>(nullptr, *Path, nullptr, LOAD_NoWarn);
		if (!Blend)
		{
			Blend = NewObject<UBlendSpace>(CreatePackage(*Path), *Name, RF_Public | RF_Standalone);
			auto* Idle = Sequence(Base, Grip + TEXT("_Idle_Seq")); if (!Idle) return 1;
			Blend->SetSkeleton(Idle->GetSkeleton());
			auto& Dir = const_cast<FBlendParameter&>(Blend->GetBlendParameter(0)); Dir.DisplayName = TEXT("Direction"); Dir.Min = -180; Dir.Max = 180; Dir.bWrapInput = true;
			auto& Speed = const_cast<FBlendParameter&>(Blend->GetBlendParameter(1)); Speed.DisplayName = TEXT("Speed"); Speed.Min = 0; Speed.Max = 180;
			for (const float Angle : {-180.0f, 0.0f, 180.0f}) Blend->AddSample(Idle, FVector(Angle, 0, 0));
			const TCHAR* Directions[] = {TEXT("B"), TEXT("BL"), TEXT("L"), TEXT("F"), TEXT("R"), TEXT("BR"), TEXT("B")};
			const float Angles[] = {-180, -135, -90, 0, 90, 135, 180};
			for (const bool bFast : {false, true})
				for (int32 Index = 0; Index < 7; ++Index)
				{
					const FString Clip = bFast && Index == 3 ? Grip + TEXT("_Run_Seq") : Grip + (bFast ? TEXT("_Jog_") : TEXT("_Walk_")) + Directions[Index] + TEXT("_Seq");
					auto* Seq = Sequence(Base, Clip); if (!Seq) return 1;
					Blend->AddSample(Seq, FVector(Angles[Index], (bFast ? 300.0f : 180.0f) / 2.2f, 0));
				}
			Blend->ValidateSampleData(); Blend->ResampleData(); Blend->PostEditChange();
			if (!SavePhaseAsset(Blend)) return 1;
		}
		Blends[Phase] = Blend;
	}
	auto* BP = LoadObject<UAnimBlueprint>(nullptr, *(Base + TEXT("ABP_HumanoidGiant_Phases"))); if (!BP) return 1;
	UEdGraph* Graph = nullptr;
	for (UEdGraph* Candidate : BP->FunctionGraphs) if (Candidate->GetFName() == TEXT("AnimGraph")) Graph = Candidate;
	if (!Graph) return 1;
	const auto* Schema = Graph->GetSchema();
	const auto Nodes = Graph->Nodes;
	for (UEdGraphNode* Candidate : Nodes)
	{
		auto* Player = Cast<UAnimGraphNode_BlendSpacePlayer>(Candidate);
		if (!Player || !Player->GetAnimationAsset()) continue;
		const FString Name = Player->GetAnimationAsset()->GetName();
		const int32 Phase = Name == TEXT("BS_Giant_1H_B") ? 0 : Name == TEXT("BS_Giant_2H_B") ? 1 : -1;
		if (Phase < 0) continue;
		auto* X = Player->FindPin(TEXT("X"));
		if (!X || X->LinkedTo.Num() != 1) return 1;
		auto* SpeedPin = X->LinkedTo[0]; X->BreakAllPinLinks();
		Player->SetAnimationAsset(Blends[Phase]); Player->ReconstructNode();
		auto* Direction = Node<UK2Node_VariableGet>(Graph); Direction->VariableReference.SetSelfMember(TEXT("MoveDirection")); Direction->ReconstructNode();
		if (!Schema->TryCreateConnection(SpeedPin, Player->FindPin(TEXT("Y")))
			|| !Schema->TryCreateConnection(Direction->FindPin(TEXT("MoveDirection")), Player->FindPin(TEXT("X")))) return 1;
	}
	FBlueprintEditorUtils::MarkBlueprintAsStructurallyModified(BP); FKismetEditorUtilities::CompileBlueprint(BP);
	if (BP->Status == BS_Error || !SavePhaseAsset(BP)) return 1;
	for (auto& Entry : Patterns->PatternEntries)
	{
		if (Entry.PatternId != ASHumanoidBossTags::GetSpecialPatternTag(TEXT("Charge1H")) && Entry.PatternId != ASHumanoidBossTags::GetSpecialPatternTag(TEXT("Charge2H"))) continue;
		auto* Config = Entry.RuntimeConfig.GetMutablePtr<FASHumanoidBossComboConfig>();
		if (!Config || Config->Steps.Num() != 2) return 1;
		Config->Steps[1].bRequirePreviousHit = true;
	}
	if (!SavePhaseAsset(Patterns) || !SavePhaseAsset(Boss)) return 1;
	UE_LOG(LogTemp, Display, TEXT("HUMANOID_MOVEMENT_FIXED: directional locomotion, contact-only uppercut"));
	return 0;
}


int32 ConfigureHumanoidChargeRange(UASHumanoidBossPatternSet* Patterns)
{
	TArray<FASMonsterPatternEntry> Updated = Patterns->PatternEntries;
	int32 Count = 0;
	for (auto& Entry : Updated)
	{
		if (Entry.PatternId != ASHumanoidBossTags::GetSpecialPatternTag(TEXT("Charge1H")) && Entry.PatternId != ASHumanoidBossTags::GetSpecialPatternTag(TEXT("Charge2H"))) continue;
		auto* Config = Entry.RuntimeConfig.GetMutablePtr<FASHumanoidBossChargeConfig>();
		if (!Config) return 1;
		Entry.MinRange = 600; Entry.MaxRange = 1500;
		Entry.MaxGuaranteedTargetSurfaceDistance = 0;
		Config->TargetOvershootDistance = 700;
		Config->MinTravelDistance = 1; Config->MaxTravelDistance = MAX_flt;
		if (!Config->IsValid()) return 1;
		++Count;
	}
	if (Count != 2) return 1;
	Patterns->PatternEntries = MoveTemp(Updated);
	return SavePhaseAsset(Patterns) ? 0 : 1;
}


int32 ConfigureHumanoidChargePlayback(UASHumanoidBossPatternSet* Patterns)
{
	TArray<FASMonsterPatternEntry> Updated = Patterns->PatternEntries;
	int32 Count = 0;
	for (auto& Entry : Updated)
	{
		if (Entry.PatternId != ASHumanoidBossTags::GetSpecialPatternTag(TEXT("Charge1H")) && Entry.PatternId != ASHumanoidBossTags::GetSpecialPatternTag(TEXT("Charge2H"))) continue;
		auto* Config = Entry.RuntimeConfig.GetMutablePtr<FASHumanoidBossChargeConfig>();
		if (!Config) return 1;
		Config->MoveSpeed = 3600;
		Config->MovementStartDelay = 0;
		for (const bool bWindup : {true, false})
		{
			auto* Montage = bWindup ? Config->WindupMontage.Get() : Config->ActionMontage.Get();
			if (!Montage || Montage->SlotAnimTracks.Num() != 1 || Montage->SlotAnimTracks[0].AnimTrack.AnimSegments.Num() != 1) return 1;
			auto& Segment = Montage->SlotAnimTracks[0].AnimTrack.AnimSegments[0];
			const float Length = Segment.GetAnimReference()->GetPlayLength();
			// Keep the preparation at the beginning and the moving shoulder pose in the action segment.
			Segment.AnimStartTime = bWindup ? 0 : Length * 0.15f;
			Segment.AnimEndTime = Length * (bWindup ? 0.15f : 0.55f);
			Montage->SetCompositeLength(Segment.AnimEndTime - Segment.AnimStartTime);
			Montage->bEnableAutoBlendOut = false;
			Montage->BlendIn.SetBlendTime(0.05f);
			Montage->BlendOut.SetBlendTime(0.05f);
			Montage->PostEditChange();
			if (!SavePhaseAsset(Montage)) return 1;
		}
		if (!Config->IsValid()) return 1;
		++Count;
	}
	if (Count != 2) return 1;
	Patterns->PatternEntries = MoveTemp(Updated);
	return SavePhaseAsset(Patterns) ? 0 : 1;
}


int32 ConfigureHumanoidUppercutCircle(UASHumanoidBossPatternSet* Patterns)
{
	int32 Count = 0;
	for (auto& Entry : Patterns->PatternEntries)
	{
		if (Entry.PatternId != ASHumanoidBossTags::GetSpecialPatternTag(TEXT("Charge1H")) && Entry.PatternId != ASHumanoidBossTags::GetSpecialPatternTag(TEXT("Charge2H"))) continue;
		auto* Config = Entry.RuntimeConfig.GetMutablePtr<FASHumanoidBossChargeConfig>();
		if (!Config) return 1;
		Config->UppercutRadius = 200; Config->UppercutAngle = 360;
		++Count;
	}
	return Count == 2 && SavePhaseAsset(Patterns) ? 0 : 1;
}


int32 ConfigureHumanoidChargedLeap(const FString& Base, UASHumanoidBossPatternSet* Patterns)
{
	auto LoadMontage = [&](const FString& Name) -> UAnimMontage*
	{
		const FString Path = Base + TEXT("Specials/AM_") + Name;
		if (auto* Existing = LoadObject<UAnimMontage>(nullptr, *Path, nullptr, LOAD_NoWarn)) return Existing;
		return Montage(Path, {Sequence(Base, Name)}, false);
	};
	for (auto& Entry : Patterns->PatternEntries)
	{
		const bool bTwo = Entry.PatternId == ASHumanoidBossTags::GetPhaseSweepTag(true);
		if (!bTwo && Entry.PatternId != ASHumanoidBossTags::GetPhaseSweepTag(false)) continue;
		if (Entry.RuntimeConfig.GetPtr<FASHumanoidBossLeapConfig>()) continue;
		const auto* Old = Entry.RuntimeConfig.GetPtr<FASHumanoidBossMeleeConfig>();
		if (!Old) return 1;
		const FString Grip = bTwo ? TEXT("2H") : TEXT("1H");
		FASHumanoidBossLeapConfig Config; Config.RequiredPhase = bTwo ? 2 : 1;
		Config.ChargeBegin = LoadMontage(Grip + TEXT("_Attack_Charge_Begin_Seq"));
		Config.ChargeLoop = LoadMontage(Grip + TEXT("_Attack_Charge_Loop_Seq"));
		Config.Attack = LoadMontage(Grip + TEXT("_Attack_Charge_03_Seq"));
		Config.JumpPath = JumpCurve(Base); Config.DamageEffect = Old->DamageEffectClass; Config.Damage = Old->BaseDamage;
		if (!Config.IsValid()) return 1;
		Config.ChargeLoop->CompositeSections[0].NextSectionName = TEXT("Default");
		Config.ChargeBegin->bEnableAutoBlendOut = false;
		if (!SavePhaseAsset(Config.ChargeBegin) || !SavePhaseAsset(Config.ChargeLoop)) return 1;
		const FString Path = Base + TEXT("Specials/GA_ChargedLeap_") + Grip;
		auto* Ability = LoadObject<UBlueprint>(nullptr, *Path, nullptr, LOAD_NoWarn);
		if (!Ability) Ability = FKismetEditorUtilities::CreateBlueprint(UASHumanoidBossLeapAbility::StaticClass(), CreatePackage(*Path),
			*FPackageName::GetShortName(Path), BPTYPE_Normal, UBlueprint::StaticClass(), UBlueprintGeneratedClass::StaticClass());
		FKismetEditorUtilities::CompileBlueprint(Ability);
		if (Ability->Status == BS_Error || !SavePhaseAsset(Ability)) return 1;
		Entry.AbilityClass = Ability->GeneratedClass;
		Entry.RuntimeConfig.InitializeAs<FASHumanoidBossLeapConfig>(Config);
	}
	for (auto& Entry : Patterns->PatternEntries)
	{
		if (Entry.PatternId != ASHumanoidBossTags::GetSpecialPatternTag(TEXT("Charge1H"))) continue;
		auto* Config = Entry.RuntimeConfig.GetMutablePtr<FASHumanoidBossChargeConfig>();
		auto* Sequence13 = Sequence(Base, TEXT("1H_Attack_13_Seq"));
		auto* Sequence6 = Sequence(Base, TEXT("1H_Attack_06_Seq"));
		if (!Config || !Sequence13 || !Sequence6) return 1;
		auto Slice = [&](const FString& Name, float Start, float End, bool bHold) -> UAnimMontage*
		{
			const FString Path = Base + TEXT("Specials/") + Name;
			auto* Result = LoadObject<UAnimMontage>(nullptr, *Path, nullptr, LOAD_NoWarn);
			if (!Result) Result = Montage(Path, {Sequence13}, false);
			if (!Result) return nullptr;
			auto& Segment = Result->SlotAnimTracks[0].AnimTrack.AnimSegments[0];
			Segment.AnimStartTime = Start; Segment.AnimEndTime = End;
			Result->SetCompositeLength(End - Start); Result->bEnableAutoBlendOut = !bHold;
			Result->BlendIn.SetBlendTime(0.03f); Result->BlendOut.SetBlendTime(0.03f);
			Result->PostEditChange();
			return SavePhaseAsset(Result) ? Result : nullptr;
		};
		Config->WindupMontage = Slice(TEXT("AM_Charge1H_Hold"), 0, Sequence13->GetTimeAtFrame(1), true);
		Config->ActionMontage = Slice(TEXT("AM_Charge1H_Frames0_40"), 0, Sequence13->GetTimeAtFrame(40), true);
		Config->MissRecoveryMontage = Slice(TEXT("AM_Charge1H_Recovery40_End"), Sequence13->GetTimeAtFrame(40), Sequence13->GetPlayLength(), false);
		Config->UppercutHitFraction = Sequence6->GetTimeAtFrame(25) / Config->UppercutMontage->GetPlayLength();
		if (!Config->IsValid() || !Config->MissRecoveryMontage) return 1;
	}
	return SavePhaseAsset(Patterns) ? 0 : 1;
}


int32 ConfigureHumanoidPhaseOneTuning(const FString& Base, UASHumanoidBossPatternSet* Patterns)
{
	for (auto& Entry : Patterns->PatternEntries)
	{
		if (Entry.PatternId == ASHumanoidBossTags::GetPhaseSweepTag(true)) { Entry.bEnabled = false; continue; }
		if (Entry.PatternId == ASHumanoidBossTags::GetPhaseSweepTag(false))
		{
			auto* Config = Entry.RuntimeConfig.GetMutablePtr<FASHumanoidBossLeapConfig>();
			if (!Config) return 1;
			Entry.MinRange = 300; Entry.MaxRange = 1200; Entry.MaxGuaranteedTargetSurfaceDistance = 0;
			Config->RequiredPhase = 1; Config->MaxJumpDistance = 1300;
		}
		if (auto* Charge = Entry.RuntimeConfig.GetMutablePtr<FASHumanoidBossChargeConfig>())
		{
			const FString Grip = Charge->RequiredPhase == 2 ? TEXT("2H") : TEXT("1H");
			const FString Name = Grip + TEXT("_Attack_Charge_Begin_Seq");
			const FString Path = Base + TEXT("Specials/AM_") + Name;
			auto* Begin = LoadObject<UAnimMontage>(nullptr, *Path, nullptr, LOAD_NoWarn);
			if (!Begin) Begin = Montage(Path, {Sequence(Base, Name)}, false);
			if (!Begin) return 1;
			Begin->bEnableAutoBlendOut = false;
			if (!SavePhaseAsset(Begin)) return 1;
			Charge->WindupMontage = Begin;
		}
	}
	return SavePhaseAsset(Patterns) ? 0 : 1;
}


int32 ConfigureHumanoidMeleePressure(UASHumanoidBossPatternSet* Patterns)
{
	for (auto& Entry : Patterns->PatternEntries)
	{
		if (UASHumanoidBossPhaseComponent::IsBasicMelee(Entry.PatternId))
		{
			auto* Config = Entry.RuntimeConfig.GetMutablePtr<FASHumanoidBossMeleeConfig>();
			if (!Config) return 1;
			Entry.Cooldown = 0; Config->HitRadius = 500; Config->RecoveryTime = 0.3f;
		}
		if (Entry.PatternId == ASHumanoidBossTags::GetSpecialPatternTag(TEXT("Approach1H"))) Entry.MinRange = 0;
		if (Entry.PatternId == ASHumanoidBossTags::GetSpecialPatternTag(TEXT("Slam1H")))
		{
			auto* Config = Entry.RuntimeConfig.GetMutablePtr<FASHumanoidBossComboConfig>();
			if (!Config || Config->Steps.Num() != 1) return 1;
			auto& Step = Config->Steps[0]; Step.BoxLength = 500; Step.BoxWidth = 300;
			Step.EnragedBoxLength = 650; Step.EnragedBoxWidth = 400; Step.EnragedDamageMultiplier = 1.3f;
		}
	}
	return SavePhaseAsset(Patterns) ? 0 : 1;
}


int32 ConfigureHumanoidBasicCenterRange(UASHumanoidBossPatternSet* Patterns)
{
	int32 Count = 0;
	for (auto& Entry : Patterns->PatternEntries)
	{
		if (!UASHumanoidBossPhaseComponent::IsBasicMelee(Entry.PatternId)) continue;
		auto* Config = Entry.RuntimeConfig.GetMutablePtr<FASHumanoidBossMeleeConfig>();
		if (!Config) return 1;
		Entry.MinRange = 0; Entry.MaxRange = 500; Entry.MaxGuaranteedTargetSurfaceDistance = 0;
		Config->HitRadius = 650;
		++Count;
	}
	return Count == 5 && SavePhaseAsset(Patterns) ? 0 : 1;
}


int32 ConfigureHumanoidPending(const FString& Base, UBlueprint* Boss, UASHumanoidBossPatternSet* Patterns)
{
	for (auto& Entry : Patterns->PatternEntries)
	{
		Entry.MaxGuaranteedTargetSurfaceDistance = 0;
		if (auto* Leap = Entry.RuntimeConfig.GetMutablePtr<FASHumanoidBossLeapConfig>())
		{
			auto* Source = Sequence(Base, Leap->RequiredPhase == 1 ? TEXT("1H_Attack_Charge_03_Seq") : TEXT("2H_Attack_Charge_03_Seq"));
			if (!Source) return 1;
			Leap->FlightDuration = Source->GetTimeAtFrame(50); Leap->AttackPlayRate = 1;
		}
		if (Entry.PatternId == ASHumanoidBossTags::GetSpecialPatternTag(TEXT("Slam1H")))
		{
			auto* Config = Entry.RuntimeConfig.GetMutablePtr<FASHumanoidBossComboConfig>();
			if (!Config || Config->Steps.Num() != 1) return 1;
			auto& Step = Config->Steps[0]; Step.BoxLength = 1000; Step.BoxWidth = 390;
			Step.EnragedBoxLength = 1300; Step.EnragedBoxWidth = 520;
		}
	}
	auto Turn = [&](const FString& Name) -> UAnimMontage*
	{
		const FString Path = Base + TEXT("Specials/AM_") + Name;
		auto* Result = LoadObject<UAnimMontage>(nullptr, *Path, nullptr, LOAD_NoWarn);
		if (!Result) Result = Montage(Path, {Sequence(Base, Name)}, false);
		if (!Result) return nullptr;
		auto* Clip = Cast<UAnimSequence>(Result->SlotAnimTracks[0].AnimTrack.AnimSegments[0].GetAnimReference());
		if (!Clip) return nullptr;
		TArray<FTransform> Keys; Clip->GetDataModel()->GetBoneTrackTransforms(TEXT("root"), Keys);
		if (Keys.IsEmpty()) return nullptr;
		TArray<FVector3f> Positions, Scales; TArray<FQuat4f> Rotations;
		for (int32 Index = 0; Index < Keys.Num(); ++Index)
		{
			Positions.Add(FVector3f(Keys[0].GetTranslation())); Rotations.Add(FQuat4f(Keys[0].GetRotation())); Scales.Add(FVector3f(Keys[Index].GetScale3D()));
		}
		if (!Clip->GetController().SetBoneTrackKeys(TEXT("root"), Positions, Rotations, Scales, false)) return nullptr;
		Clip->PostEditChange();
		Result->BlendIn.SetBlendTime(0.05f); Result->BlendOut.SetBlendTime(0.05f);
		return SavePhaseAsset(Clip) && SavePhaseAsset(Result) ? Result : nullptr;
	};
	UASHumanoidBossPhaseComponent* Template = nullptr;
	for (auto* Node : Boss->SimpleConstructionScript->GetAllNodes())
		if (auto* Phase = Cast<UASHumanoidBossPhaseComponent>(Node->ComponentTemplate)) Template = Phase;
	if (!Template) return 1;
	Template->TurnOneHandLeft = Turn(TEXT("1H-B_Turn-in-place_L_Seq")); Template->TurnOneHandRight = Turn(TEXT("1H-B_Turn-in-place_R_Seq"));
	Template->TurnTwoHandLeft = Turn(TEXT("2H-B_Turn-in-place_L_Seq")); Template->TurnTwoHandRight = Turn(TEXT("2H-B_Turn-in-place_R_Seq"));
	if (!Template->TurnOneHandLeft || !Template->TurnOneHandRight || !Template->TurnTwoHandLeft || !Template->TurnTwoHandRight) return 1;
	FKismetEditorUtilities::CompileBlueprint(Boss);
	if (Boss->Status == BS_Error) return 1;
	auto* Defaults = Boss->GeneratedClass->GetDefaultObject<AASMonsterCharacter>();
	Defaults->GetCapsuleComponent()->SetCapsuleSize(140, 400);
	Defaults->GetMesh()->SetRelativeScale3D(FVector(4.4)); Defaults->GetMesh()->SetRelativeLocation(FVector(0, 0, -400));
	FBlueprintEditorUtils::MarkBlueprintAsModified(Boss);
	return SavePhaseAsset(Boss) && SavePhaseAsset(Patterns) ? 0 : 1;
}


int32 ConfigureHumanoidFrameTiming(const FString& Base, UASHumanoidBossPatternSet* Patterns)
{
	auto Time = [&](const FString& Name, int32 Frame) -> float
	{
		auto* Seq = Sequence(Base, Name); return Seq ? Seq->GetTimeAtFrame(Frame) : -1;
	};
	for (auto& Entry : Patterns->PatternEntries)
	{
		for (int32 Variant = 1; Variant <= 3; ++Variant)
		{
			if (Entry.PatternId != ASHumanoidBossTags::GetPhaseMeleeTag(false, Variant)) continue;
			const int32 Frame = Variant == 1 ? 50 : Variant == 2 ? 30 : 45;
			const float HitTime = Time(FString::Printf(TEXT("1H_Attack_%02d_Seq"), Variant), Frame);
			auto* Ability = Entry.AbilityClass ? Cast<UASHumanoidBossMeleeAbility>(Entry.AbilityClass->GetDefaultObject()) : nullptr;
			auto* Property = FindFProperty<FObjectProperty>(UASHumanoidBossMeleeAbility::StaticClass(), TEXT("AnimMontage"));
			auto* MontageAsset = Ability && Property ? Cast<UAnimMontage>(Property->GetObjectPropertyValue_InContainer(Ability)) : nullptr;
			if (!MontageAsset || HitTime <= 0) return 1;
			bool bFound = false;
			for (auto& Event : MontageAsset->Notifies)
				if (Cast<UASSkillEventNotify>(Event.Notify)) { Event.Link(MontageAsset, HitTime); bFound = true; }
			if (!bFound) return 1;
			MontageAsset->PostEditChange(); if (!SavePhaseAsset(MontageAsset)) return 1;
		}
		if (auto* Combo = Entry.RuntimeConfig.GetMutablePtr<FASHumanoidBossComboConfig>())
		{
			if (Entry.PatternId == ASHumanoidBossTags::GetSpecialPatternTag(TEXT("Approach1H")))
			{
				Combo->Steps[0].Windup = Time(TEXT("1H_Attack_01_Seq"), 50) / 0.8f;
				Combo->Steps[1].Windup = Time(TEXT("1H_Attack_03_Seq"), 45) / 0.8f;
			}
			if (Entry.PatternId == ASHumanoidBossTags::GetSpecialPatternTag(TEXT("Slam1H")))
			{
				auto& Step = Combo->Steps[0]; Step.Windup = Time(TEXT("1H_Attack_08_Seq"), 50) / 0.8f;
				Step.EnragedWindup = Time(TEXT("1H_Attack_09_Seq"), 60) / 0.8f;
				Step.EnragedDuration = Step.EnragedMontage->GetPlayLength() / 0.8f;
			}
			if (Entry.PatternId == ASHumanoidBossTags::GetSpecialPatternTag(TEXT("Spin1H")))
			{
				auto& Step = Combo->Steps[0]; Step.Windup = Time(TEXT("1H_Attack_04_Seq"), 40) / 0.8f;
				Step.SecondHitDelay = (Time(TEXT("1H_Attack_04_Seq"), 60) - Time(TEXT("1H_Attack_04_Seq"), 40)) / 0.8f;
			}
			if (!Combo->IsValid()) return 1;
		}
		if (Entry.PatternId == ASHumanoidBossTags::GetSpecialPatternTag(TEXT("Charge1H")))
		{
			auto& Charge = Entry.RuntimeConfig.GetMutable<FASHumanoidBossChargeConfig>();
			Charge.UppercutHitFraction = Time(TEXT("1H_Attack_06_Seq"), 35) / Charge.UppercutMontage->GetPlayLength();
		}
		if (auto* Leap = Entry.RuntimeConfig.GetMutablePtr<FASHumanoidBossLeapConfig>(); Leap && Leap->RequiredPhase == 1)
		{ Leap->AttackPlayRate = 2; Leap->FlightDuration = Time(TEXT("1H_Attack_Charge_03_Seq"), 50) / 2; }
	}
	return SavePhaseAsset(Patterns) ? 0 : 1;
}


int32 ConfigureHumanoidLeapApproach(UASHumanoidBossPatternSet* Patterns)
{
	int32 Updated = 0;
	for (auto& Entry : Patterns->PatternEntries)
	{
		if (auto* Leap = Entry.RuntimeConfig.GetMutablePtr<FASHumanoidBossLeapConfig>(); Leap && Leap->RequiredPhase == 1)
		{
			Entry.MinRange = 500; Entry.MaxRange = 1500; Leap->MaxJumpDistance = 1500;
			++Updated;
		}
		if (Entry.PatternId == ASHumanoidBossTags::GetSpecialPatternTag(TEXT("Approach1H")))
		{
			auto* Config = Entry.RuntimeConfig.GetMutablePtr<FASHumanoidBossComboConfig>();
			if (!Config || Config->Steps.Num() != 2) return 1;
			Config->Steps[1].bMoveUntilHit = true;
			++Updated;
		}
	}
	return Updated == 2 && SavePhaseAsset(Patterns) ? 0 : 1;
}


int32 ConfigureHumanoidBasicTempo(UASHumanoidBossPatternSet* Patterns)
{
	int32 Count = 0;
	for (auto& Entry : Patterns->PatternEntries)
	{
		for (int32 Variant = 1; Variant <= 3; ++Variant)
		{
			if (Entry.PatternId != ASHumanoidBossTags::GetPhaseMeleeTag(false, Variant)) continue;
			auto* Config = Entry.RuntimeConfig.GetMutablePtr<FASHumanoidBossMeleeConfig>();
			if (!Config) return 1;
			Config->MontagePlayRate = 1; Config->WindupTimeScaleOverride = 0.7f; Config->RecoveryTime = 0.4f; Config->bFitRecoveryMontageToTime = true;
			auto* Property = FindFProperty<FObjectProperty>(UASHumanoidBossMeleeAbility::StaticClass(), TEXT("AnimMontage"));
			auto* MontageAsset = Cast<UAnimMontage>(Property->GetObjectPropertyValue_InContainer(Entry.AbilityClass->GetDefaultObject()));
			if (!MontageAsset || !Config->IsValid()) return 1;
			MontageAsset->bEnableAutoBlendOut = false;
			if (!SavePhaseAsset(MontageAsset)) return 1;
			++Count;
		}
		if (auto* Leap = Entry.RuntimeConfig.GetMutablePtr<FASHumanoidBossLeapConfig>(); Leap && Leap->RequiredPhase == 1) Leap->Radius = 420;
	}
	return Count == 3 && SavePhaseAsset(Patterns) ? 0 : 1;
}


int32 ConfigureHumanoidLowLeap(const FString& Base, UASHumanoidBossPatternSet* Patterns)
{
	const FString Path = Base + TEXT("Specials/C_GiantChargedLeapArc" );
	auto* Arc = LoadObject<UCurveVector>(nullptr, *Path, nullptr, LOAD_NoWarn);
	if (!Arc)
	{
		auto* Original = JumpCurve(Base); if (!Original) return 1;
		Arc = Cast<UCurveVector>(StaticDuplicateObject(Original, CreatePackage(*Path), *FPackageName::GetShortName(Path)));
		Arc->SetFlags(RF_Public | RF_Standalone);
	}
	Arc->FloatCurves[2].Reset();
	Arc->FloatCurves[2].AddKey(0, 0); Arc->FloatCurves[2].AddKey(0.4f, 100); Arc->FloatCurves[2].AddKey(1, 0);
	if (!SavePhaseAsset(Arc)) return 1;
	int32 Count = 0;
	for (auto& Entry : Patterns->PatternEntries)
		if (auto* Leap = Entry.RuntimeConfig.GetMutablePtr<FASHumanoidBossLeapConfig>(); Leap && Leap->RequiredPhase == 1)
		{
			Leap->MinChargeTime = 2; Leap->MaxChargeTime = 3.5f; Leap->Radius = 650; Leap->MaxRadius = 1500; Leap->JumpPath = Arc;
			if (!Leap->IsValid()) return 1;
			++Count;
		}
	return Count == 1 && SavePhaseAsset(Patterns) ? 0 : 1;
}

int32 ConfigureHumanoidDistanceTuning(const FString& Base, UASHumanoidBossPatternSet* Patterns)
{
	int32 Count = 0;
	for (auto& Entry : Patterns->PatternEntries)
	{
		for (int32 Variant = 1; Variant <= 3; ++Variant)
		{
			if (Entry.PatternId != ASHumanoidBossTags::GetPhaseMeleeTag(false, Variant)) continue;
			auto& Config = Entry.RuntimeConfig.GetMutable<FASHumanoidBossMeleeConfig>();
			Config.RecoveryTime = 1.0f;
			if (!Config.IsValid()) return 1;
			++Count;
		}
		if (Entry.PatternId == ASHumanoidBossTags::GetSpecialPatternTag(TEXT("Approach1H")))
		{
			auto& Config = Entry.RuntimeConfig.GetMutable<FASHumanoidBossComboConfig>();
			if (Config.Steps.Num() != 2) return 1;
			Config.Steps[0].Radius = 650;
			Config.Steps[1].Radius = 650; Config.Steps[1].Angle = 200;
			Config.Steps[0].RecoveryTimeScale = 0.5f;
			Config.Steps[1].WindupTimeScale = 0.5f;
			if (!Config.IsValid()) return 1;
			++Count;
		}
		if (auto* Leap = Entry.RuntimeConfig.GetMutablePtr<FASHumanoidBossLeapConfig>(); Leap && Leap->RequiredPhase == 1)
		{
			Leap->AttackPlayRate = 50.0f / 35.0f;
			Leap->FlightDuration = Sequence(Base, TEXT("1H_Attack_Charge_03_Seq"))->GetTimeAtFrame(50) / Leap->AttackPlayRate;
			if (!Leap->IsValid()) return 1;
			++Count;
		}
	}
	return Count == 5 && SavePhaseAsset(Patterns) ? 0 : 1;
}


int32 ApplyHumanoidDeathMontage(const FString& Base)
{
	auto* Boss = LoadObject<UBlueprint>(nullptr, *(Base + TEXT("BP_HumanoidBoss")));
	auto* DeathMontage = LoadObject<UAnimMontage>(nullptr, *(Base + TEXT("Specials/AM_Giant_Death")));
	auto* Definition = LoadObject<UASMonsterDefinition>(nullptr, TEXT("/Game/ApocalypseSurvival/Data/Enemy/Definitions/DA_HumanoidBoss"));
	auto* Node = Boss && Boss->SimpleConstructionScript ? Boss->SimpleConstructionScript->FindSCSNode(TEXT("HumanoidPhases")) : nullptr;
	auto* Phase = Node ? Cast<UASHumanoidBossPhaseComponent>(Node->ComponentTemplate) : nullptr;
	if (!DeathMontage || !Definition || !Phase) { UE_LOG(LogTemp, Error, TEXT("Death montage: missing boss, phase component, definition or AM_Giant_Death")); return 1; }
	Phase->DeathMontage = DeathMontage;
	// 시체가 사라지기 전에 몽타주가 끝까지 재생되게 한다(마지막 자세 유지 시간 1초 포함).
	const float OldDelay = Definition->DeathDespawnDelay;
	Definition->DeathDespawnDelay = FMath::Max(OldDelay, DeathMontage->GetPlayLength() + 1.0f);
	FBlueprintEditorUtils::MarkBlueprintAsModified(Boss);
	FKismetEditorUtilities::CompileBlueprint(Boss);
	if (Boss->Status == BS_Error || !SavePhaseAsset(Boss) || !SavePhaseAsset(Definition)) return 1;
	UE_LOG(LogTemp, Display, TEXT("HUMANOID_DEATH_MONTAGE_APPLIED Montage=%s Length=%.2f DespawnDelay %.2f -> %.2f"),
		*GetNameSafe(DeathMontage), DeathMontage->GetPlayLength(), OldDelay, Definition->DeathDespawnDelay);
	return 0;
}

int32 AuthorHumanoidWallStunMontage(const FString& Base)
{
	const FString Path = Base + TEXT("Specials/AM_Giant_WallStun");
	if (LoadObject<UObject>(nullptr, *Path, nullptr, LOAD_NoWarn))
	{
		UE_LOG(LogTemp, Display, TEXT("HUMANOID_WALL_STUN_MONTAGE_EXISTS: %s"), *Path);
		return 0;
	}
	UAnimSequence* Hurt = Sequence(Base, TEXT("1H_Hurt_Light_F_Seq"));
	if (!Hurt) { UE_LOG(LogTemp, Error, TEXT("Wall stun: 1H_Hurt_Light_F_Seq not found")); return 1; }
	UAnimMontage* Created = Montage(Path, {Hurt}, false);
	if (!Created) return 1;
	UE_LOG(LogTemp, Display, TEXT("HUMANOID_WALL_STUN_MONTAGE_READY: %s (%.2fs)"), *Path, Created->GetPlayLength());
	return 0;
}

int32 ConfigureHumanoidCombatTuning(UBlueprint* Boss, UASHumanoidBossPatternSet* Patterns)
{
	FASHumanoidBossComboConfig* Approach = nullptr;
	for (auto& Entry : Patterns->PatternEntries)
		if (Entry.PatternId == ASHumanoidBossTags::GetSpecialPatternTag(TEXT("Approach1H")))
			Approach = Entry.RuntimeConfig.GetMutablePtr<FASHumanoidBossComboConfig>();
	if (!Approach || Approach->Steps.Num() != 2 || Approach->Steps[0].Windup <= 0) return 1;
	Approach->Steps[1].WindupTimeScale = 1;
	Approach->Steps[0].Radius = Approach->Steps[1].Radius;
	int32 Count = 0;
	for (auto& Entry : Patterns->PatternEntries)
	{
		auto* Config = Entry.RuntimeConfig.GetMutablePtr<FASHumanoidBossMeleeConfig>();
		if (!Config) continue;
		bool bBasic = false, bOneHanded = false;
		for (int32 Variant = 1; Variant <= 3; ++Variant)
			if (Entry.PatternId == ASHumanoidBossTags::GetPhaseMeleeTag(false, Variant)) { bBasic = true; bOneHanded = true; }
		for (int32 Variant = 1; Variant <= 2; ++Variant)
			bBasic |= Entry.PatternId == ASHumanoidBossTags::GetPhaseMeleeTag(true, Variant);
		if (!bBasic) continue;
		Config->HitRadius = Approach->Steps[1].Radius;
		if (bOneHanded)
		{
			auto* Property = FindFProperty<FObjectProperty>(UASHumanoidBossMeleeAbility::StaticClass(), TEXT("AnimMontage"));
			auto* Montage = Cast<UAnimMontage>(Property->GetObjectPropertyValue_InContainer(Entry.AbilityClass->GetDefaultObject()));
			if (!Montage) return 1;
			float HitTime = MAX_flt;
			for (const auto& Event : Montage->Notifies)
				if (const auto* Notify = Cast<UASSkillEventNotify>(Event.Notify); Notify && Notify->GetEventTag().MatchesTagExact(FGameplayTag::RequestGameplayTag(TEXT("Event.Skill.Hit")))) HitTime = FMath::Min(HitTime, Event.GetTriggerTime());
			if (HitTime == MAX_flt || FMath::IsNearlyZero(Montage->RateScale)) return 1;
			Config->MontagePlayRate = HitTime / (FMath::Abs(Montage->RateScale) * Approach->Steps[0].Windup);
			Config->WindupTimeScaleOverride = 0;
			Config->RecoveryTime = 1; Config->bFitRecoveryMontageToTime = true;
			++Count;
		}
		if (!Config->IsValid()) return 1;
	}
	if (Count != 3 || !Approach->IsValid()) return 1;
	UASHumanoidBossPhaseComponent* Phase = nullptr;
	for (auto* Node : Boss->SimpleConstructionScript->GetAllNodes())
		if (auto* Component = Cast<UASHumanoidBossPhaseComponent>(Node->ComponentTemplate)) Phase = Component;
	if (!Phase) return 1;
	// Multipliers of DA_HumanoidBoss Move Speed (180): walk 360, run 1.8x walk = 648.
	Phase->WalkSpeedMultiplier = 2.0f; Phase->RunSpeedMultiplier = Phase->WalkSpeedMultiplier * 1.8f;
	FBlueprintEditorUtils::MarkBlueprintAsModified(Boss);
	FKismetEditorUtilities::CompileBlueprint(Boss);
	return Boss->Status != BS_Error && SavePhaseAsset(Boss) && SavePhaseAsset(Patterns) ? 0 : 1;
}


int32 ConfigureHumanoidCastRanges(UASHumanoidBossPatternSet* Patterns)
{
	int32 Basics = 0, Charges = 0, Leaps = 0;
	for (auto& Entry : Patterns->PatternEntries)
	{
		if (auto* Config = Entry.RuntimeConfig.GetMutablePtr<FASHumanoidBossMeleeConfig>())
		{
			bool bBasic = false;
			for (bool bTwoHanded : {false, true})
				for (int32 Variant = 1; Variant <= (bTwoHanded ? 2 : 3); ++Variant)
					bBasic |= Entry.PatternId == ASHumanoidBossTags::GetPhaseMeleeTag(bTwoHanded, Variant);
			if (bBasic) { Entry.MinRange = 0; Entry.MaxRange = 600; ++Basics; }
		}
		if (auto* Charge = Entry.RuntimeConfig.GetMutablePtr<FASHumanoidBossChargeConfig>())
		{
			Entry.MinRange = 600; Entry.MaxRange = 3500;
			Charge->MaxTravelDistance = Entry.MaxRange + Charge->TargetOvershootDistance;
			if (!Charge->IsValid()) return 1;
			++Charges;
		}
		if (auto* Leap = Entry.RuntimeConfig.GetMutablePtr<FASHumanoidBossLeapConfig>(); Leap && Leap->RequiredPhase == 1)
		{
			Entry.MinRange = 800; Entry.MaxRange = 1500;
			if (!Leap->IsValid()) return 1;
			++Leaps;
		}
	}
	return Basics == 5 && Charges == 2 && Leaps == 1 && SavePhaseAsset(Patterns) ? 0 : 1;
}
