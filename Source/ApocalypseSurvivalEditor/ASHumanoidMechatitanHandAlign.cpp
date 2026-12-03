#include "ASHumanoidGiantAuthoring.h"

#include "Animation/AnimSequence.h"
#include "Animation/Skeleton.h"
#include "AssetRegistry/AssetRegistryModule.h"
#include "Engine/SkeletalMesh.h"
#include "HAL/FileManager.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Misc/PackageName.h"
#include "UObject/SavePackage.h"

namespace
{
const TCHAR* TargetFolder = TEXT("/Game/FAB/Mechatitan/BossRetarget/Final/Animations");
const TCHAR* BackupRoot = TEXT("/MechatitanHandAlignBackup/");

bool IsHandOrFinger(FName Name)
{
	const FString Bone = Name.ToString();
	return Bone == TEXT("hand_l") || Bone == TEXT("hand_r") || Bone.StartsWith(TEXT("thumb")) ||
		Bone.StartsWith(TEXT("index")) || Bone.StartsWith(TEXT("middle")) || Bone.StartsWith(TEXT("ring")) || Bone.StartsWith(TEXT("pinky"));
}

bool SaveSequence(UAnimSequence* Sequence)
{
	if (!Sequence) return false;
	FSavePackageArgs Args;
	Args.TopLevelFlags = RF_Public | RF_Standalone;
	const FString Filename = FPackageName::LongPackageNameToFilename(Sequence->GetOutermost()->GetName(), FPackageName::GetAssetPackageExtension());
	return UPackage::SavePackage(Sequence->GetOutermost(), Sequence, *Filename, Args);
}

bool GetComponentPose(const UAnimSequence* Sequence, const FReferenceSkeleton& Ref, double Time, TArray<FTransform>& OutPose)
{
	OutPose.SetNum(Ref.GetNum());
	for (int32 Index = 0; Index < Ref.GetNum(); ++Index)
	{
		// GetBoneTransform returns the parent-relative (local) transform; accumulate to component space.
		FTransform Local;
		Sequence->GetBoneTransform(Local, FSkeletonPoseBoneIndex(Index), FAnimExtractContext(Time, false), true);
		const int32 Parent = Ref.GetParentIndex(Index);
		OutPose[Index] = Parent == INDEX_NONE ? Local : Local * OutPose[Parent];
	}
	return true;
}

FQuat MakeHandFrame(const TArray<FTransform>& Pose, int32 Hand, int32 Middle, int32 Index, int32 Pinky)
{
	const FVector Along = (Pose[Middle].GetLocation() - Pose[Hand].GetLocation()).GetSafeNormal();
	const FVector Side = (Pose[Index].GetLocation() - Pose[Pinky].GetLocation()).GetSafeNormal();
	const FVector Normal = FVector::CrossProduct(Along, Side).GetSafeNormal();
	return FRotationMatrix::MakeFromXY(Along, FVector::CrossProduct(Normal, Along).GetSafeNormal()).ToQuat();
}

FTransform ComposeLocal(const FTransform& Local, int32 Parent, const TArray<FTransform>& Component)
{
	return Parent == INDEX_NONE ? Local : Local * Component[Parent];
}

bool ExtractTrackKeys(UAnimSequence* Sequence, FName Bone, TArray<FTransform>& Keys)
{
	if (!Sequence->GetDataModel()->IsValidBoneTrackName(Bone)) return false;
	Sequence->GetDataModel()->GetBoneTrackTransforms(Bone, Keys);
	return Keys.Num() == Sequence->GetDataModel()->GetNumberOfKeys();
}
}

int32 AlignHumanoidMechatitanHands(float ToleranceDeg)
{
	if (!FMath::IsFinite(ToleranceDeg) || ToleranceDeg <= 0.0f) { UE_LOG(LogTemp, Error, TEXT("MECHATITAN_HAND_ALIGN_ABORT Line=%d"), __LINE__); return 1; }
	const FString BackupDirectory = FPaths::ConvertRelativePathToFull(FPaths::ProjectSavedDir() / TEXT("MechatitanHandAlignBackup"));
	FPackageName::RegisterMountPoint(BackupRoot, BackupDirectory + TEXT("/"));
	IFileManager::Get().MakeDirectory(*BackupDirectory, true);
	auto* Mesh = LoadObject<USkeletalMesh>(nullptr, TEXT("/Game/FAB/Mechatitan/Character/SK_Mechatitan.SK_Mechatitan"));
	if (!Mesh || !Mesh->GetSkeleton()) { UE_LOG(LogTemp, Error, TEXT("MECHATITAN_HAND_ALIGN_ABORT Line=%d"), __LINE__); return 1; }
	const FReferenceSkeleton& TargetRef = Mesh->GetSkeleton()->GetReferenceSkeleton();
	const int32 HandIndices[] = {TargetRef.FindBoneIndex(TEXT("hand_l")), TargetRef.FindBoneIndex(TEXT("hand_r"))};
	if (HandIndices[0] == INDEX_NONE || HandIndices[1] == INDEX_NONE) { UE_LOG(LogTemp, Error, TEXT("MECHATITAN_HAND_ALIGN_ABORT Line=%d"), __LINE__); return 1; }
	const int32 MiddleIndices[] = {TargetRef.FindBoneIndex(TEXT("middle_01_l")), TargetRef.FindBoneIndex(TEXT("middle_01_r"))};
	const int32 IndexIndices[] = {TargetRef.FindBoneIndex(TEXT("index_01_l")), TargetRef.FindBoneIndex(TEXT("index_01_r"))};
	const int32 PinkyIndices[] = {TargetRef.FindBoneIndex(TEXT("pinky_01_l")), TargetRef.FindBoneIndex(TEXT("pinky_01_r"))};
	for (int32 Side = 0; Side < 2; ++Side) if (MiddleIndices[Side] == INDEX_NONE || IndexIndices[Side] == INDEX_NONE || PinkyIndices[Side] == INDEX_NONE) { UE_LOG(LogTemp, Error, TEXT("MECHATITAN_HAND_ALIGN_ABORT Line=%d"), __LINE__); return 1; }

	TMap<FString, FString> SourcePaths;
	TArray<FString> MapLines;
	if (!FFileHelper::LoadFileToStringArray(MapLines, *(FPaths::ProjectSavedDir() / TEXT("MechatitanRetargetMap.txt")))) { UE_LOG(LogTemp, Error, TEXT("MECHATITAN_HAND_ALIGN_ABORT Line=%d"), __LINE__); return 1; }
	for (const FString& Line : MapLines)
	{
		FString SourcePath, TargetPath;
		if (Line.Split(TEXT("\t"), &SourcePath, &TargetPath))
		{
			const FString AssetName = FPackageName::GetShortName(TargetPath);
			SourcePaths.Add(TargetPath + TEXT(".") + AssetName, SourcePath);
		}
	}

	auto& Registry = FModuleManager::LoadModuleChecked<FAssetRegistryModule>(TEXT("AssetRegistry")).Get();
	Registry.SearchAllAssets(true);
	TArray<FAssetData> Assets;
	Registry.GetAssetsByPath(TargetFolder, Assets, true);
	int32 Aligned = 0, Skipped = 0;
	float MaxHandError = 0.0f;
	for (const FAssetData& Asset : Assets)
	{
		auto* Clip = Cast<UAnimSequence>(Asset.GetAsset());
		if (!Clip) continue;
		const FString* SourcePath = SourcePaths.Find(Clip->GetPathName());
		auto* Source = SourcePath ? LoadObject<UAnimSequence>(nullptr, **SourcePath) : nullptr;
		if (!Source) { ++Skipped; continue; }
		if (Clip->GetSkeleton() != Mesh->GetSkeleton() || Source->GetSkeleton() == nullptr || Clip->GetAdditiveAnimType() != AAT_None) { UE_LOG(LogTemp, Error, TEXT("MECHATITAN_HAND_ALIGN_ABORT Line=%d"), __LINE__); return 1; }

		const FString BackupObjectPath = FString(BackupRoot) + Clip->GetName() + TEXT(".") + Clip->GetName();
		auto* Backup = LoadObject<UAnimSequence>(nullptr, *BackupObjectPath);
		if (!Backup)
		{
			const FString BackupPackage = FString(BackupRoot) + Clip->GetName();
			const FString BackupFilename = FPackageName::LongPackageNameToFilename(BackupPackage, FPackageName::GetAssetPackageExtension());
			if (IFileManager::Get().FileExists(*BackupFilename)) { UE_LOG(LogTemp, Error, TEXT("MECHATITAN_HAND_ALIGN_ABORT Line=%d"), __LINE__); return 1; }
			UPackage* Package = CreatePackage(*BackupPackage);
			Backup = Cast<UAnimSequence>(StaticDuplicateObject(Clip, Package, *Clip->GetName()));
			if (!Backup) { UE_LOG(LogTemp, Error, TEXT("MECHATITAN_HAND_ALIGN_ABORT Line=%d"), __LINE__); return 1; }
			Backup->SetFlags(RF_Public | RF_Standalone);
			if (!SaveSequence(Backup)) { UE_LOG(LogTemp, Error, TEXT("MECHATITAN_HAND_ALIGN_ABORT Line=%d"), __LINE__); return 1; }
		}
		if (!FMath::IsNearlyEqual(Backup->GetPlayLength(), Clip->GetPlayLength(), 0.0001f) || Backup->GetDataModel()->GetNumberOfKeys() != Clip->GetDataModel()->GetNumberOfKeys()) { UE_LOG(LogTemp, Error, TEXT("MECHATITAN_HAND_ALIGN_ABORT Line=%d"), __LINE__); return 1; }

		const FReferenceSkeleton& SourceRef = Source->GetSkeleton()->GetReferenceSkeleton();
		const FReferenceSkeleton& ClipRef = Clip->GetSkeleton()->GetReferenceSkeleton();
		const int32 KeyCount = Backup->GetDataModel()->GetNumberOfKeys();
		if (KeyCount < 1 || SourceRef.GetNum() < 1) { UE_LOG(LogTemp, Error, TEXT("MECHATITAN_HAND_ALIGN_ABORT Line=%d"), __LINE__); return 1; }
		const double Length = Backup->GetPlayLength();
		TMap<FName, TArray<FTransform>> Tracks;
		for (int32 Bone = 0; Bone < ClipRef.GetNum(); ++Bone)
		{
			const FName Name = ClipRef.GetBoneName(Bone);
			TArray<FTransform> Keys;
			if (IsHandOrFinger(Name) && ExtractTrackKeys(Backup, Name, Keys)) Tracks.Add(Name, MoveTemp(Keys));
		}
		float ClipMaxError = 0.0f;
		for (int32 Key = 0; Key < KeyCount; ++Key)
		{
			const double Time = KeyCount > 1 ? Length * Key / (KeyCount - 1) : 0.0;
			TArray<FTransform> TargetPose, SourcePose;
			if (!GetComponentPose(Backup, ClipRef, Time, TargetPose) || !GetComponentPose(Source, SourceRef, Time, SourcePose)) { UE_LOG(LogTemp, Error, TEXT("MECHATITAN_HAND_ALIGN_ABORT Line=%d"), __LINE__); return 1; }
			TArray<FTransform> LocalPose;
			LocalPose.SetNum(ClipRef.GetNum());
			for (int32 Bone = 0; Bone < ClipRef.GetNum(); ++Bone)
			{
				const int32 Parent = ClipRef.GetParentIndex(Bone);
				LocalPose[Bone] = Parent == INDEX_NONE ? TargetPose[Bone] : TargetPose[Bone].GetRelativeTransform(TargetPose[Parent]);
			}
			for (int32 Side = 0; Side < 2; ++Side)
			{
				const TCHAR* Suffix = Side == 0 ? TEXT("_l") : TEXT("_r");
				const int32 SourceHand = SourceRef.FindBoneIndex(Side == 0 ? TEXT("hand_l") : TEXT("hand_r"));
				const int32 SourceMiddle = SourceRef.FindBoneIndex(*(FString(TEXT("middle_01")) + Suffix));
				const int32 SourceIndex = SourceRef.FindBoneIndex(*(FString(TEXT("index_01")) + Suffix));
				const int32 SourcePinky = SourceRef.FindBoneIndex(*(FString(TEXT("pinky_01")) + Suffix));
				if (SourceHand == INDEX_NONE || SourceMiddle == INDEX_NONE || SourceIndex == INDEX_NONE || SourcePinky == INDEX_NONE) { UE_LOG(LogTemp, Error, TEXT("MECHATITAN_HAND_ALIGN_ABORT Line=%d"), __LINE__); return 1; }
				TArray<FTransform> SourceAtTime;
				if (!GetComponentPose(Source, SourceRef, Time, SourceAtTime)) { UE_LOG(LogTemp, Error, TEXT("MECHATITAN_HAND_ALIGN_ABORT Line=%d"), __LINE__); return 1; }
				const int32 Hand = HandIndices[Side];
				const int32 Parent = ClipRef.GetParentIndex(Hand);
				const FQuat Delta = MakeHandFrame(SourceAtTime, SourceHand, SourceMiddle, SourceIndex, SourcePinky) *
					MakeHandFrame(TargetPose, Hand, MiddleIndices[Side], IndexIndices[Side], PinkyIndices[Side]).Inverse();
				const FQuat NewHandComponent = Delta * TargetPose[Hand].GetRotation();
				LocalPose[Hand].SetRotation(Parent == INDEX_NONE ? NewHandComponent : TargetPose[Parent].GetRotation().Inverse() * NewHandComponent);

			TArray<FTransform> CurrentPose;
			CurrentPose.SetNum(ClipRef.GetNum());
			for (int32 Bone = 0; Bone < ClipRef.GetNum(); ++Bone) CurrentPose[Bone] = ComposeLocal(LocalPose[Bone], ClipRef.GetParentIndex(Bone), CurrentPose);
				for (int32 Finger = 0; Finger < 5; ++Finger)
				{
					const TCHAR* FingerNames[] = {TEXT("thumb"), TEXT("index"), TEXT("middle"), TEXT("ring"), TEXT("pinky")};
					for (int32 Segment = 1; Segment <= 3; ++Segment)
					{
						const FName BoneName(*(FString(FingerNames[Finger]) + FString::Printf(TEXT("_%02d"), Segment) + Suffix));
						const FName NextName(*(FString(FingerNames[Finger]) + FString::Printf(TEXT("_%02d"), Segment + 1) + Suffix));
						const int32 Bone = ClipRef.FindBoneIndex(BoneName);
						const int32 SourceBone = SourceRef.FindBoneIndex(BoneName);
						if (Bone == INDEX_NONE || SourceBone == INDEX_NONE) continue;
						int32 Next = ClipRef.FindBoneIndex(NextName);
						int32 SourceNext = SourceRef.FindBoneIndex(NextName);
						if (Next == INDEX_NONE || SourceNext == INDEX_NONE) continue;
						const FVector CurrentDirection = (CurrentPose[Next].GetLocation() - CurrentPose[Bone].GetLocation()).GetSafeNormal();
						const FVector SourceDirection = (SourceAtTime[SourceNext].GetLocation() - SourceAtTime[SourceBone].GetLocation()).GetSafeNormal();
						if (CurrentDirection.IsNearlyZero() || SourceDirection.IsNearlyZero()) { UE_LOG(LogTemp, Error, TEXT("MECHATITAN_HAND_ALIGN_ABORT Line=%d"), __LINE__); return 1; }
						const FQuat Swing = FQuat::FindBetweenNormals(CurrentDirection, SourceDirection);
						const FQuat NewComponentRotation = Swing * CurrentPose[Bone].GetRotation();
						const int32 BoneParent = ClipRef.GetParentIndex(Bone);
						LocalPose[Bone].SetRotation(BoneParent == INDEX_NONE ? NewComponentRotation : CurrentPose[BoneParent].GetRotation().Inverse() * NewComponentRotation);
						for (int32 Child = 0; Child < ClipRef.GetNum(); ++Child) CurrentPose[Child] = ComposeLocal(LocalPose[Child], ClipRef.GetParentIndex(Child), CurrentPose);
						const float Error = FMath::RadiansToDegrees(FMath::Acos(FMath::Clamp(FVector::DotProduct(SourceDirection, (CurrentPose[Next].GetLocation() - CurrentPose[Bone].GetLocation()).GetSafeNormal()), -1.0f, 1.0f)));
						ClipMaxError = FMath::Max(ClipMaxError, Error);
					}
				}
				const FQuat CorrectedHandFrame = MakeHandFrame(CurrentPose, Hand, MiddleIndices[Side], IndexIndices[Side], PinkyIndices[Side]);
				const FQuat SourceHandFrame = MakeHandFrame(SourceAtTime, SourceHand, SourceMiddle, SourceIndex, SourcePinky);
				for (int32 Axis = 0; Axis < 3; ++Axis)
					ClipMaxError = FMath::Max(ClipMaxError, FMath::RadiansToDegrees(CorrectedHandFrame.AngularDistance(SourceHandFrame)));
			}
			for (auto& Pair : Tracks)
			{
				const int32 Bone = ClipRef.FindBoneIndex(Pair.Key);
				Pair.Value[Key].SetRotation(LocalPose[Bone].GetRotation());
			}
		}
		if (ClipMaxError > ToleranceDeg) { UE_LOG(LogTemp, Error, TEXT("MECHATITAN_HAND_ALIGN_FAILED Clip=%s MaxErrorDeg=%.3f ToleranceDeg=%.3f"), *Clip->GetName(), ClipMaxError, ToleranceDeg); { UE_LOG(LogTemp, Error, TEXT("MECHATITAN_HAND_ALIGN_ABORT Line=%d"), __LINE__); return 1; } }

		const double OriginalLength = Clip->GetPlayLength();
		TArray<FTransform> BodyBefore;
		for (const double Fraction : {0.0, 0.5}) for (int32 Bone = 0; Bone < ClipRef.GetNum(); ++Bone)
		{
			if (IsHandOrFinger(ClipRef.GetBoneName(Bone))) continue;
			FTransform& Pose = BodyBefore.AddDefaulted_GetRef();
			Backup->GetBoneTransform(Pose, FSkeletonPoseBoneIndex(Bone), FAnimExtractContext(Length * Fraction, false), true);
		}
		auto& Controller = Clip->GetController();
		Controller.OpenBracket(FText::FromString(TEXT("Align Mechatitan hands to Manny")), false);
		for (auto& Pair : Tracks)
		{
			TArray<FVector3f> Positions, Scales;
			TArray<FQuat4f> Rotations;
			for (const FTransform& Key : Pair.Value) { Positions.Add(FVector3f(Key.GetTranslation())); Rotations.Add(FQuat4f(Key.GetRotation())); Scales.Add(FVector3f(Key.GetScale3D())); }
			if (!Controller.SetBoneTrackKeys(Pair.Key, Positions, Rotations, Scales, false)) { Controller.CloseBracket(false); { UE_LOG(LogTemp, Error, TEXT("MECHATITAN_HAND_ALIGN_ABORT Line=%d"), __LINE__); return 1; } }
		}
		Controller.CloseBracket(false);
		int32 Sample = 0;
		for (const double Fraction : {0.0, 0.5}) for (int32 Bone = 0; Bone < ClipRef.GetNum(); ++Bone)
		{
			if (IsHandOrFinger(ClipRef.GetBoneName(Bone))) continue;
			FTransform Pose;
			Clip->GetBoneTransform(Pose, FSkeletonPoseBoneIndex(Bone), FAnimExtractContext(OriginalLength * Fraction, false), true);
			if (!Pose.Equals(BodyBefore[Sample++], 0.001f)) { UE_LOG(LogTemp, Error, TEXT("MECHATITAN_HAND_ALIGN_ABORT Line=%d Bone=%s"), __LINE__, *ClipRef.GetBoneName(Bone).ToString()); return 1; }
		}
		for (int32 Key = 0; Key < KeyCount; ++Key)
		{
			const double Time = KeyCount > 1 ? OriginalLength * Key / (KeyCount - 1) : 0.0;
			TArray<FTransform> TargetPose, SourcePose;
			if (!GetComponentPose(Clip, ClipRef, Time, TargetPose) || !GetComponentPose(Source, SourceRef, Time, SourcePose)) { UE_LOG(LogTemp, Error, TEXT("MECHATITAN_HAND_ALIGN_ABORT Line=%d"), __LINE__); return 1; }
			for (int32 Side = 0; Side < 2; ++Side)
			{
				const TCHAR* Suffix = Side == 0 ? TEXT("_l") : TEXT("_r");
				const int32 SourceHand = SourceRef.FindBoneIndex(Side == 0 ? TEXT("hand_l") : TEXT("hand_r"));
				const int32 SourceMiddle = SourceRef.FindBoneIndex(*(FString(TEXT("middle_01")) + Suffix));
				const int32 SourceIndex = SourceRef.FindBoneIndex(*(FString(TEXT("index_01")) + Suffix));
				const int32 SourcePinky = SourceRef.FindBoneIndex(*(FString(TEXT("pinky_01")) + Suffix));
				const FQuat TargetFrame = MakeHandFrame(TargetPose, HandIndices[Side], MiddleIndices[Side], IndexIndices[Side], PinkyIndices[Side]);
				const FQuat SourceFrame = MakeHandFrame(SourcePose, SourceHand, SourceMiddle, SourceIndex, SourcePinky);
				ClipMaxError = FMath::Max(ClipMaxError, FMath::RadiansToDegrees(TargetFrame.AngularDistance(SourceFrame)));
				for (int32 Finger = 0; Finger < 5; ++Finger)
				{
					const TCHAR* FingerNames[] = {TEXT("thumb"), TEXT("index"), TEXT("middle"), TEXT("ring"), TEXT("pinky")};
					for (int32 Segment = 1; Segment < 3; ++Segment)
					{
						const FName BoneName(*(FString(FingerNames[Finger]) + FString::Printf(TEXT("_%02d"), Segment) + Suffix));
						const FName NextName(*(FString(FingerNames[Finger]) + FString::Printf(TEXT("_%02d"), Segment + 1) + Suffix));
						const int32 Bone = ClipRef.FindBoneIndex(BoneName), Next = ClipRef.FindBoneIndex(NextName);
						const int32 SourceBone = SourceRef.FindBoneIndex(BoneName), SourceNext = SourceRef.FindBoneIndex(NextName);
						if (Bone == INDEX_NONE || Next == INDEX_NONE || SourceBone == INDEX_NONE || SourceNext == INDEX_NONE) continue;
						const FVector TargetDirection = (TargetPose[Next].GetLocation() - TargetPose[Bone].GetLocation()).GetSafeNormal();
						const FVector SourceDirection = (SourcePose[SourceNext].GetLocation() - SourcePose[SourceBone].GetLocation()).GetSafeNormal();
						const float ErrorDeg = FMath::RadiansToDegrees(FMath::Acos(FMath::Clamp(FVector::DotProduct(TargetDirection, SourceDirection), -1.0f, 1.0f)));
						ClipMaxError = FMath::Max(ClipMaxError, ErrorDeg);
					}
				}
			}
		}
		if (ClipMaxError > ToleranceDeg) { UE_LOG(LogTemp, Error, TEXT("MECHATITAN_HAND_ALIGN_FAILED Clip=%s PostApplyMaxErrorDeg=%.3f ToleranceDeg=%.3f"), *Clip->GetName(), ClipMaxError, ToleranceDeg); { UE_LOG(LogTemp, Error, TEXT("MECHATITAN_HAND_ALIGN_ABORT Line=%d"), __LINE__); return 1; } }
		if (Clip->GetDataModel()->GetNumberOfKeys() != KeyCount || !FMath::IsNearlyEqual(Clip->GetPlayLength(), OriginalLength, 0.0001f) || !SaveSequence(Clip)) { UE_LOG(LogTemp, Error, TEXT("MECHATITAN_HAND_ALIGN_ABORT Line=%d"), __LINE__); return 1; }
		Aligned++;
		MaxHandError = FMath::Max(MaxHandError, ClipMaxError);
	}
	UE_LOG(LogTemp, Display, TEXT("MECHATITAN_HAND_ALIGNED Clips=%d Skipped=%d MaxHandErrorDeg=%.3f"), Aligned, Skipped, MaxHandError);
	return Aligned > 0 ? 0 : 1;
}

int32 SetHumanoidMechatitanFistPose(float CurlScale, bool bLockWrist)
{
	if (!FMath::IsFinite(CurlScale) || CurlScale <= 0.0f || CurlScale > 2.0f) return 1;
	const FString FistRoot(TEXT("/MechatitanFistBackup/"));
	const FString BackupDirectory = FPaths::ConvertRelativePathToFull(FPaths::ProjectSavedDir() / TEXT("MechatitanFistBackup"));
	FPackageName::RegisterMountPoint(FistRoot, BackupDirectory + TEXT("/"));
	IFileManager::Get().MakeDirectory(*BackupDirectory, true);
	auto* Mesh = LoadObject<USkeletalMesh>(nullptr, TEXT("/Game/FAB/Mechatitan/Character/SK_Mechatitan.SK_Mechatitan"));
	if (!Mesh || !Mesh->GetSkeleton()) return 1;
	const FReferenceSkeleton& Ref = Mesh->GetSkeleton()->GetReferenceSkeleton();
	auto IsFingerBone = [](FName Name) { return IsHandOrFinger(Name) && !Name.ToString().StartsWith(TEXT("hand_")); };

	auto& Registry = FModuleManager::LoadModuleChecked<FAssetRegistryModule>(TEXT("AssetRegistry")).Get();
	Registry.SearchAllAssets(true);
	TArray<FAssetData> Assets;
	Registry.GetAssetsByPath(TargetFolder, Assets, true);

	// Pass 1: keep an untouched copy of every sequence (never overwritten), so the command can be re-run.
	TArray<TPair<UAnimSequence*, UAnimSequence*>> Pairs;
	for (const FAssetData& Asset : Assets)
	{
		auto* Clip = Cast<UAnimSequence>(Asset.GetAsset());
		if (!Clip) continue;
		if (Clip->GetSkeleton() != Mesh->GetSkeleton() || Clip->GetAdditiveAnimType() != AAT_None) { UE_LOG(LogTemp, Error, TEXT("MECHATITAN_FIST_ABORT unexpected clip %s"), *Clip->GetName()); return 1; }
		auto* Backup = LoadObject<UAnimSequence>(nullptr, *(FistRoot + Clip->GetName() + TEXT(".") + Clip->GetName()));
		if (!Backup)
		{
			UPackage* Package = CreatePackage(*(FistRoot + Clip->GetName()));
			Backup = Cast<UAnimSequence>(StaticDuplicateObject(Clip, Package, *Clip->GetName()));
			if (!Backup) return 1;
			Backup->SetFlags(RF_Public | RF_Standalone);
			if (!SaveSequence(Backup)) return 1;
		}
		Pairs.Emplace(Clip, Backup);
	}

	// The fist is the existing grip pose scaled about each finger bone's rotation axis (1.0 = the 2H idle grip).
	UAnimSequence* GripClip = nullptr;
	for (const auto& Pair : Pairs) if (Pair.Key->GetName() == TEXT("MT_Giant170_2H-B_Idle_Seq")) GripClip = Pair.Value;
	if (!GripClip) { UE_LOG(LogTemp, Error, TEXT("MECHATITAN_FIST_ABORT grip clip missing")); return 1; }
	TMap<FName, FQuat> FistRotation;
	for (int32 Bone = 0; Bone < Ref.GetNum(); ++Bone)
	{
		const FName Name = Ref.GetBoneName(Bone);
		// Metacarpals shape the palm (and the hand frame); they keep the aligned animation instead of the fist.
		if (!IsFingerBone(Name) || Name.ToString().Contains(TEXT("metacarpal"))) continue;
		FTransform Grip;
		GripClip->GetBoneTransform(Grip, FSkeletonPoseBoneIndex(Bone), FAnimExtractContext(0.0, false), true);
		const FQuat RefRotation = Ref.GetRefBonePose()[Bone].GetRotation();
		const FQuat Delta = (Grip.GetRotation() * RefRotation.Inverse()).GetNormalized();
		FVector Axis;
		float Angle;
		Delta.ToAxisAndAngle(Axis, Angle);
		if (Angle > UE_PI) Angle -= 2.0f * UE_PI;
		FistRotation.Add(Name, (FQuat(Axis, Angle * CurlScale) * RefRotation).GetNormalized());
	}
	if (FistRotation.Num() < 30) { UE_LOG(LogTemp, Error, TEXT("MECHATITAN_FIST_ABORT finger bones=%d"), FistRotation.Num()); return 1; }

	int32 Updated = 0;
	for (const auto& Pair : Pairs)
	{
		UAnimSequence* Clip = Pair.Key;
		UAnimSequence* Source = Pair.Value;
		const int32 KeyCount = Source->GetDataModel()->GetNumberOfKeys();
		const double Length = Source->GetPlayLength();
		if (KeyCount < 1) return 1;
		TArray<FTransform> BodyBefore;
		for (const double Fraction : {0.0, 0.5}) for (int32 Bone = 0; Bone < Ref.GetNum(); ++Bone)
		{
			if (IsFingerBone(Ref.GetBoneName(Bone)) || (bLockWrist && Ref.GetBoneName(Bone).ToString().StartsWith(TEXT("hand_")))) continue;
			FTransform& Pose = BodyBefore.AddDefaulted_GetRef();
			Source->GetBoneTransform(Pose, FSkeletonPoseBoneIndex(Bone), FAnimExtractContext(Length * Fraction, false), true);
		}
		auto& Controller = Clip->GetController();
		Controller.OpenBracket(FText::FromString(TEXT("Fix Mechatitan fingers in a fist pose")), false);
		for (const TPair<FName, FQuat>& Finger : FistRotation)
		{
			TArray<FTransform> Keys;
			const int32 Bone = Ref.FindBoneIndex(Finger.Key);
			if (!ExtractTrackKeys(Source, Finger.Key, Keys)) Keys.Init(Ref.GetRefBonePose()[Bone], KeyCount);
			if (!Clip->GetDataModel()->IsValidBoneTrackName(Finger.Key) && !Controller.AddBoneCurve(Finger.Key, false)) { Controller.CloseBracket(false); return 1; }
			TArray<FVector3f> Positions, Scales;
			TArray<FQuat4f> Rotations;
			for (const FTransform& Key : Keys) { Positions.Add(FVector3f(Key.GetTranslation())); Rotations.Add(FQuat4f(Finger.Value)); Scales.Add(FVector3f(Key.GetScale3D())); }
			if (!Controller.SetBoneTrackKeys(Finger.Key, Positions, Rotations, Scales, false)) { Controller.CloseBracket(false); return 1; }
		}
		// Restore metacarpal tracks from the untouched copy (an earlier run may have overwritten them).
		for (int32 Bone = 0; Bone < Ref.GetNum(); ++Bone)
		{
			const FName Name = Ref.GetBoneName(Bone);
			if (!Name.ToString().Contains(TEXT("metacarpal")) || !IsFingerBone(Name)) continue;
			TArray<FTransform> Keys;
			if (!ExtractTrackKeys(Source, Name, Keys)) continue;
			TArray<FVector3f> Positions, Scales;
			TArray<FQuat4f> Rotations;
			for (const FTransform& Key : Keys) { Positions.Add(FVector3f(Key.GetTranslation())); Rotations.Add(FQuat4f(Key.GetRotation())); Scales.Add(FVector3f(Key.GetScale3D())); }
			if (!Controller.SetBoneTrackKeys(Name, Positions, Rotations, Scales, false)) { Controller.CloseBracket(false); return 1; }
		}
		if (bLockWrist)
		{
			// The wrist follows the forearm: hand rotation is the mesh reference-pose rotation in every key.
			for (const TCHAR* HandName : {TEXT("hand_l"), TEXT("hand_r")})
			{
				const int32 Bone = Ref.FindBoneIndex(HandName);
				if (Bone == INDEX_NONE) { Controller.CloseBracket(false); return 1; }
				TArray<FTransform> Keys;
				if (!ExtractTrackKeys(Source, FName(HandName), Keys)) Keys.Init(Ref.GetRefBonePose()[Bone], KeyCount);
				TArray<FVector3f> Positions, Scales;
				TArray<FQuat4f> Rotations;
				for (const FTransform& Key : Keys) { Positions.Add(FVector3f(Key.GetTranslation())); Rotations.Add(FQuat4f(Ref.GetRefBonePose()[Bone].GetRotation())); Scales.Add(FVector3f(Key.GetScale3D())); }
				if (!Controller.SetBoneTrackKeys(FName(HandName), Positions, Rotations, Scales, false)) { Controller.CloseBracket(false); return 1; }
			}
		}
		else
		{
			// Not locking: put the aligned wrist back from the untouched copy (an earlier locked run may have changed it).
			for (const TCHAR* HandName : {TEXT("hand_l"), TEXT("hand_r")})
			{
				TArray<FTransform> Keys;
				if (!ExtractTrackKeys(Source, FName(HandName), Keys)) continue;
				TArray<FVector3f> Positions, Scales;
				TArray<FQuat4f> Rotations;
				for (const FTransform& Key : Keys) { Positions.Add(FVector3f(Key.GetTranslation())); Rotations.Add(FQuat4f(Key.GetRotation())); Scales.Add(FVector3f(Key.GetScale3D())); }
				if (!Controller.SetBoneTrackKeys(FName(HandName), Positions, Rotations, Scales, false)) { Controller.CloseBracket(false); return 1; }
			}
		}
		Controller.CloseBracket(false);

		int32 Sample = 0;
		for (const double Fraction : {0.0, 0.5}) for (int32 Bone = 0; Bone < Ref.GetNum(); ++Bone)
		{
			if (IsFingerBone(Ref.GetBoneName(Bone)) || (bLockWrist && Ref.GetBoneName(Bone).ToString().StartsWith(TEXT("hand_")))) continue;
			FTransform Pose;
			Clip->GetBoneTransform(Pose, FSkeletonPoseBoneIndex(Bone), FAnimExtractContext(Length * Fraction, false), true);
			if (!Pose.Equals(BodyBefore[Sample++], 0.001f)) { UE_LOG(LogTemp, Error, TEXT("MECHATITAN_FIST_ABORT body changed Clip=%s Bone=%s"), *Clip->GetName(), *Ref.GetBoneName(Bone).ToString()); return 1; }
		}
		for (const TPair<FName, FQuat>& Finger : FistRotation)
		{
			FTransform Pose;
			Clip->GetBoneTransform(Pose, FSkeletonPoseBoneIndex(Ref.FindBoneIndex(Finger.Key)), FAnimExtractContext(Length * 0.5, false), true);
			if (Pose.GetRotation().AngularDistance(Finger.Value) > FMath::DegreesToRadians(0.1f)) { UE_LOG(LogTemp, Error, TEXT("MECHATITAN_FIST_ABORT finger mismatch Clip=%s Bone=%s"), *Clip->GetName(), *Finger.Key.ToString()); return 1; }
		}
		if (Clip->GetDataModel()->GetNumberOfKeys() != KeyCount || !FMath::IsNearlyEqual(Clip->GetPlayLength(), Length, 0.0001f) || !SaveSequence(Clip)) return 1;
		++Updated;
	}
	UE_LOG(LogTemp, Display, TEXT("MECHATITAN_FIST_APPLIED Clips=%d FingerBones=%d CurlScale=%.2f LockWrist=%d"), Updated, FistRotation.Num(), CurlScale, bLockWrist ? 1 : 0);
	return Updated > 0 ? 0 : 1;
}

int32 RestoreHumanoidMechatitanOriginalHands()
{
	const FString BackupDirectory = FPaths::ConvertRelativePathToFull(FPaths::ProjectSavedDir() / TEXT("MechatitanHandAlignBackup"));
	FPackageName::RegisterMountPoint(BackupRoot, BackupDirectory + TEXT("/"));
	auto* Mesh = LoadObject<USkeletalMesh>(nullptr, TEXT("/Game/FAB/Mechatitan/Character/SK_Mechatitan.SK_Mechatitan"));
	if (!Mesh || !Mesh->GetSkeleton()) return 1;
	const FReferenceSkeleton& Ref = Mesh->GetSkeleton()->GetReferenceSkeleton();
	auto& Registry = FModuleManager::LoadModuleChecked<FAssetRegistryModule>(TEXT("AssetRegistry")).Get();
	Registry.SearchAllAssets(true);
	TArray<FAssetData> Assets;
	Registry.GetAssetsByPath(TargetFolder, Assets, true);
	int32 Restored = 0, NoBackup = 0;
	for (const FAssetData& Asset : Assets)
	{
		auto* Clip = Cast<UAnimSequence>(Asset.GetAsset());
		if (!Clip) continue;
		auto* Backup = LoadObject<UAnimSequence>(nullptr, *(FString(BackupRoot) + Clip->GetName() + TEXT(".") + Clip->GetName()));
		if (!Backup) { ++NoBackup; continue; }
		const int32 KeyCount = Backup->GetDataModel()->GetNumberOfKeys();
		const double Length = Backup->GetPlayLength();
		if (KeyCount != Clip->GetDataModel()->GetNumberOfKeys() || !FMath::IsNearlyEqual(Clip->GetPlayLength(), Length, 0.0001f)) { UE_LOG(LogTemp, Error, TEXT("MECHATITAN_RESTORE_ABORT length mismatch Clip=%s"), *Clip->GetName()); return 1; }
		auto& Controller = Clip->GetController();
		Controller.OpenBracket(FText::FromString(TEXT("Restore original Mechatitan hand animation")), false);
		for (int32 Bone = 0; Bone < Ref.GetNum(); ++Bone)
		{
			const FName Name = Ref.GetBoneName(Bone);
			TArray<FTransform> Keys;
			if (!ExtractTrackKeys(Backup, Name, Keys)) continue;
			if (!Clip->GetDataModel()->IsValidBoneTrackName(Name) && !Controller.AddBoneCurve(Name, false)) { Controller.CloseBracket(false); return 1; }
			TArray<FVector3f> Positions, Scales;
			TArray<FQuat4f> Rotations;
			for (const FTransform& Key : Keys) { Positions.Add(FVector3f(Key.GetTranslation())); Rotations.Add(FQuat4f(Key.GetRotation())); Scales.Add(FVector3f(Key.GetScale3D())); }
			if (!Controller.SetBoneTrackKeys(Name, Positions, Rotations, Scales, false)) { Controller.CloseBracket(false); return 1; }
		}
		Controller.CloseBracket(false);
		for (const double Fraction : {0.0, 0.5}) for (int32 Bone = 0; Bone < Ref.GetNum(); ++Bone)
		{
			FTransform Actual, Expected;
			Clip->GetBoneTransform(Actual, FSkeletonPoseBoneIndex(Bone), FAnimExtractContext(Length * Fraction, false), true);
			Backup->GetBoneTransform(Expected, FSkeletonPoseBoneIndex(Bone), FAnimExtractContext(Length * Fraction, false), true);
			if (!Actual.Equals(Expected, 0.001f)) { UE_LOG(LogTemp, Error, TEXT("MECHATITAN_RESTORE_ABORT mismatch Clip=%s Bone=%s"), *Clip->GetName(), *Ref.GetBoneName(Bone).ToString()); return 1; }
		}
		if (!SaveSequence(Clip)) return 1;
		++Restored;
	}
	UE_LOG(LogTemp, Display, TEXT("MECHATITAN_HANDS_RESTORED Clips=%d NoBackup=%d"), Restored, NoBackup);
	return Restored > 0 ? 0 : 1;
}
